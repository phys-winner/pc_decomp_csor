"""Runs a static arm64 Linux/Android test program on the PC in Unicorn, with a file system in memory. No WSL, no device.

One process, one thread. fork() runs the child to its end first and then goes on with the parent. Because every change of a
file goes through Files, a test can look at the files after every single system call: that is all a kill -9 can leave behind.
Hooks: `after(proc, name)` after every system call; `kill_at(n)` -> system calls the n-th child may make before it is
killed (None: it runs to its end); `fail(proc, name, path)` -> an errno instead of the call; `full` = errno of a write
beyond RLIMIT_FSIZE."""
import errno as E, os, posixpath, struct, time
from unicorn import Uc, UcError, UC_ARCH_ARM64, UC_HOOK_INTR, UC_MODE_ARM
from unicorn import arm64_const as A

PAGE = 4096
# Link the program with these: the Android allocator keeps a tag in the top byte of an address, which Unicorn takes for a part of the address.
WRAP = ["-Wl,--wrap=" + n for n in ("malloc", "free", "calloc", "realloc", "memalign", "posix_memalign", "aligned_alloc", "malloc_usable_size")]
MALLOC = """
#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <sys/mman.h>
static struct block { size_t class; struct block *next; } *unused[48];
static char *room, *room_end;
void *__wrap_malloc(size_t n) {
    size_t k = 5;
    while (((size_t)1 << k) < n + 16) ++k;
    struct block *b = unused[k];
    if (b) unused[k] = b->next;
    else {
        size_t size = (size_t)1 << k;
        if ((size_t)(room_end - room) < size) {
            size_t more = size > 1 << 20 ? size : 1 << 20;
            room = mmap(0, more, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            if (room == MAP_FAILED) { room = room_end = 0; errno = ENOMEM; return 0; }
            room_end = room + more;
        }
        b = (struct block *)room; room += size; b->class = k;
    }
    return (char *)b + 16;
}
void __wrap_free(void *p) { if (p) { struct block *b = (struct block *)((char *)p - 16); b->next = unused[b->class]; unused[b->class] = b; } }
size_t __wrap_malloc_usable_size(const void *p) { return p ? ((size_t)1 << ((const struct block *)((const char *)p - 16))->class) - 16 : 0; }
void *__wrap_calloc(size_t a, size_t b) { void *p = __wrap_malloc(a * b); return p ? memset(p, 0, a * b) : p; }
void *__wrap_realloc(void *p, size_t n) {
    size_t old = __wrap_malloc_usable_size(p);
    if (p && n <= old) return p;
    void *q = __wrap_malloc(n);
    if (q && p) { memcpy(q, p, old); __wrap_free(p); }
    return q;
}
void *__wrap_memalign(size_t a, size_t n) { if (a <= 16) return __wrap_malloc(n); errno = ENOMEM; return 0; }
void *__wrap_aligned_alloc(size_t a, size_t n) { return __wrap_memalign(a, n); }
int __wrap_posix_memalign(void **p, size_t a, size_t n) { return (*p = __wrap_memalign(a, n)) ? 0 : ENOMEM; }
"""
X = [getattr(A, "UC_ARM64_REG_X%d" % i) for i in range(9)]
up = lambda n: (n + PAGE - 1) & -PAGE


class Node:
    count = 100

    def __init__(self, directory=False):
        Node.count += 1
        self.ino, self.dir, self.data, self.changed = Node.count, directory, bytearray(), 0


class Open:
    def __init__(self, node, path, flags):
        self.node, self.path, self.flags, self.pos = node, path, flags, 0


class Files:
    def __init__(self):
        self.names = {"/": Node(True)}

    def folder(self, path):
        while path not in self.names:
            self.names[path] = Node(True)
            path = posixpath.dirname(path)

    def put(self, path, data):
        self.folder(posixpath.dirname(path))
        self.names[path] = Node()
        self.names[path].data[:] = data

    def get(self, path):
        node = self.names.get(path)
        return None if node is None else bytes(node.data)

    def children(self, path):
        base = path.rstrip("/") + "/"
        return [n[len(base):] for n in self.names if n.startswith(base) and n != base and "/" not in n[len(base):]]


class Killed(Exception):
    pass


class Program:
    def __init__(self, elf, argv, env=(), files=None, after=None, kill_at=None, fail=None, full=E.EFBIG, quiet=False):
        self.files, self.after, self.kill_at, self.fail, self.full, self.quiet = files or Files(), after, kill_at, fail, full, quiet
        self.out, self.calls, self.children, self.stack, self.status, self.reaped = b"", 0, 0, [], None, []
        self.fds = {0: Open(Node(), "<in>", 0), 1: Open(None, "<out>", 1), 2: Open(None, "<err>", 1)}
        self.limit, self.pid, self.allowed, self.next, self.error, self.counts = None, 1000, None, 0x5000000000, None, {}
        self.uc = uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        uc.ctl_set_cpu_model(A.UC_CPU_ARM64_A72)
        uc.reg_write(A.UC_ARM64_REG_CPACR_EL1, 3 << 20)
        self.maps, self.last = {}, "start"          # the pages that exist in Unicorn
        blob = open(elf, "rb").read()
        kind, _, _, entry, phoff = struct.unpack_from("<HHIQQ", blob, 16)
        phnum = struct.unpack_from("<H", blob, 56)[0]
        base = 0x5555000000 if kind == 3 else 0
        phdr = 0
        for i in range(phnum):
            t, _, off, va, _, size, mem, _ = struct.unpack_from("<IIQQQQQQ", blob, phoff + 56 * i)
            if t == 1:
                self.map(base + va & -PAGE, up(base + va + mem) - (base + va & -PAGE))
                uc.mem_write(base + va, blob[off:off + size])
                if off <= phoff < off + size:
                    phdr = base + va + phoff - off
        top = 0x7000000000
        self.map(top - (8 << 20), 8 << 20)
        at, where = top - 65536, []
        for s in list(argv) + list(env) + [b"\x5a" * 16]:
            s = s if isinstance(s, bytes) else s.encode() + b"\0"
            uc.mem_write(at, s); where.append(at); at += len(s) + 15 & -16
        n = len(argv)
        aux = [3, phdr, 4, 56, 5, phnum, 6, PAGE, 7, 0, 9, base + entry, 11, 2000, 12, 2000, 13, 2000, 14, 2000, 16, 3, 23, 0, 25, where[-1], 26, 0, 0, 0]
        words = [n] + where[:n] + [0] + where[n:-1] + [0] + aux
        sp = top - 65536 - 8 * len(words) - 256 & -16
        uc.mem_write(sp, struct.pack("<%dQ" % len(words), *words))
        uc.reg_write(A.UC_ARM64_REG_SP, sp)
        self.pc = base + entry
        uc.hook_add(UC_HOOK_INTR, self.interrupt)

    # memory
    def peek(self, a, n):
        return self.uc.mem_read(a, n)

    def poke(self, a, data):
        self.uc.mem_write(a, data)

    def map(self, a, n):
        """Maps what is missing of a..a+n."""
        run = None
        for p in range(a, a + up(n) + PAGE, PAGE):
            free = p < a + up(n) and p not in self.maps
            if free and run is None:
                run = p
            if not free and run is not None:
                self.uc.mem_map(run, p - run)
                for q in range(run, p, PAGE):
                    self.maps[q] = True
                run = None

    def unmap(self, a, n):
        run = None
        for p in range(a, a + up(n) + PAGE, PAGE):
            used = p < a + up(n) and p in self.maps
            if used:
                del self.maps[p]
                run = p if run is None else run
            elif run is not None:
                self.uc.mem_unmap(run, p - run)
                run = None

    def text(self, a):
        s = b""
        while b"\0" not in s:
            s += bytes(self.peek(a + len(s), min(256, PAGE - (a + len(s)) % PAGE)))
        return s[:s.index(b"\0")].decode()

    # processes
    def run(self):
        while self.status is None:
            try:
                self.uc.emu_start(self.pc, 0xFFFFFFFFFFFF0000)
            except UcError as e:
                raise RuntimeError("%s at pc %#x, last call %s" % (e, self.uc.reg_read(A.UC_ARM64_REG_PC), self.last))
            if self.error:
                raise self.error
        return self.status

    def fork(self):
        uc = self.uc
        regions = [(a, bytes(uc.mem_read(a, b - a + 1))) for a, b, _ in uc.mem_regions()]
        self.children += 1
        self.stack.append((uc.context_save(), uc.reg_read(A.UC_ARM64_REG_PC), regions, dict(self.maps), dict(self.fds), self.limit, self.pid, self.allowed, self.next))
        self.pid = 1000 + self.children
        self.allowed = self.kill_at(self.children) if self.kill_at else None
        return 0

    def leave(self, status):
        """The process ends: the parent goes on behind its fork()."""
        self.uc.emu_stop()
        if not self.stack:
            self.status = status
            return
        child = self.pid
        self.reaped.append((child, status))
        context, self.pc, regions, maps, self.fds, self.limit, self.pid, self.allowed, self.next = self.stack.pop()
        uc = self.uc
        for a, b, _ in list(uc.mem_regions()):
            uc.mem_unmap(a, b - a + 1)
        for a, data in regions:
            uc.mem_map(a, len(data))
            uc.mem_write(a, data)
        self.maps = maps
        uc.context_restore(context)
        uc.reg_write(X[0], child)

    def interrupt(self, uc, number, _):
        try:
            a = [uc.reg_read(r) for r in X]
            pc = uc.reg_read(A.UC_ARM64_REG_PC)
            if number != 2:
                raise RuntimeError("exception %d at %#x" % (number, pc))
            f = CALLS.get(a[8])
            self.last = f.__name__[4:] if f else str(a[8])
            self.counts[self.last] = self.counts.get(self.last, 0) + 1
            if f is None:
                r = -E.ENOSYS
                self.unknown = getattr(self, "unknown", set()) | {a[8]}
            else:
                depth = len(self.stack)
                r = f(self, *a[:6])
                if len(self.stack) < depth or self.status is not None:
                    return                          # the process is gone, its parent's registers are in place
            uc.reg_write(X[0], r & 0xFFFFFFFFFFFFFFFF)
            self.pc = pc
            self.calls += 1
            if self.after:
                self.after(self, self.last)
            if self.allowed is not None:
                self.allowed -= 1
                if self.allowed < 0:
                    self.leave(9)
        except UcError:
            uc.reg_write(X[0], -E.EFAULT & 0xFFFFFFFFFFFFFFFF)      # only peek and poke raise it: an address that is not mapped
            self.pc = pc
        except Exception as e:
            self.error = e
            uc.emu_stop()

    # files
    def path(self, at, a):
        name = self.text(a)
        return posixpath.normpath(name if name.startswith("/") else "/" + name)

    def refused(self, name, path):
        return self.fail(self, name, path) if self.fail else 0

    def stat(self, node, out):
        size = 0 if node is None else len(node.data)
        mode = 0o20600 if node is None else 0o40775 if node.dir else 0o100664
        self.poke(out, struct.pack("<QQIIIIQQqiiqQQQQQQII", 1, node.ino if node else 1, mode, 1, 2000, 2000, 0, 0, size, PAGE, 0, up(size) // 512, 1, 0, 1, 0, 1, 0, 0, 0))
        return 0

    def store(self, o, pos, data):
        """The bytes that fit, or an error, as write() does it."""
        if o.node is None:
            self.out += data
            if not self.quiet:
                print(data.decode("utf-8", "replace"), end="", flush=True)
            return len(data)
        e = self.refused("write", o.path)
        if e:
            return -e
        if self.limit is not None and data:
            if pos >= self.limit:
                return -self.full
            data = data[:self.limit - pos]
        d = o.node.data
        if len(d) < pos:
            d.extend(bytes(pos - len(d)))
        d[pos:pos + len(data)] = data
        o.node.changed += 1
        return len(data)


def sys_openat(p, at, name, flags, mode, *_):
    path, files = p.path(at, name), p.files.names
    e = p.refused("open", path)
    if e:
        return -e
    node = files.get(path)
    if node is None:
        if not flags & 0o100:
            return -E.ENOENT
        if posixpath.dirname(path) not in files:
            return -E.ENOENT
        node = files[path] = Node()
    elif flags & 0o100 and flags & 0o200:
        return -E.EEXIST
    if node.dir and flags & 3:
        return -E.EISDIR
    if flags & 0o1000 and not node.dir:
        del node.data[:]
        node.changed += 1
    fd = next(i for i in range(3, 9999) if i not in p.fds)
    p.fds[fd] = Open(node, path, flags)
    return fd
def sys_close(p, fd, *_):
    o = p.fds.pop(fd, None)
    if not o: return -E.EBADF
    return -p.refused("close", o.path) if o.flags & 3 else 0
def sys_sync_file(p, fd, *_):
    o = p.fds.get(fd)
    if not o: return -E.EBADF
    return -p.refused("sync", o.path)
def sys_dup(p, fd, *_):
    n = next(i for i in range(3, 9999) if i not in p.fds)
    p.fds[n] = p.fds[fd]
    return n
def sys_lseek(p, fd, off, how, *_):
    o = p.fds.get(fd)
    if o is None: return -E.EBADF
    if o.node is None: return -E.ESPIPE
    off = off - (1 << 64) if off >> 63 else off
    pos = off + (0, o.pos, len(o.node.data))[how]
    if pos < 0: return -E.EINVAL
    o.pos = pos
    return pos
def sys_read(p, fd, buf, n, *_):
    o = p.fds.get(fd)
    if o is None or o.flags & 3 == 1: return -E.EBADF
    data = o.node.data[o.pos:o.pos + n]
    p.poke(buf, bytes(data)); o.pos += len(data)
    return len(data)
def sys_pread(p, fd, buf, n, pos, *_):
    o = p.fds.get(fd)
    if o is None or o.flags & 3 == 1: return -E.EBADF
    data = o.node.data[pos:pos + n]
    p.poke(buf, bytes(data))
    return len(data)
def sys_write(p, fd, buf, n, *_):
    o = p.fds.get(fd)
    if o is None or not o.flags & 3: return -E.EBADF
    if o.flags & 0o2000: o.pos = len(o.node.data)
    r = p.store(o, o.pos, bytes(p.peek(buf, n)) if n else b"")
    if r > 0: o.pos += r
    return r
def sys_pwrite(p, fd, buf, n, pos, *_):
    o = p.fds.get(fd)
    if o is None or not o.flags & 3: return -E.EBADF
    return p.store(o, pos, bytes(p.peek(buf, n)) if n else b"")
def sys_writev(p, fd, vec, n, *_):
    data = b""
    for i in range(n):
        a, m = struct.unpack("<QQ", p.peek(vec + 16 * i, 16))
        data += bytes(p.peek(a, m)) if m else b""
    o = p.fds.get(fd)
    if o is None or not o.flags & 3: return -E.EBADF
    r = p.store(o, o.pos, data)
    if r > 0: o.pos += r
    return r
def sys_ftruncate(p, fd, n, *_):
    o = p.fds.get(fd)
    if o is None: return -E.EBADF
    if not o.flags & 3: return -E.EINVAL
    d = o.node.data
    if n < len(d): del d[n:]
    else: d.extend(bytes(n - len(d)))
    o.node.changed += 1
    return 0
def sys_fstat(p, fd, out, *_):
    o = p.fds.get(fd)
    return p.stat(o.node, out) if o else -E.EBADF
def sys_newfstatat(p, at, name, out, flags, *_):
    if flags & 0x1000 and not p.text(name): return sys_fstat(p, at, out)
    node = p.files.names.get(p.path(at, name))
    return p.stat(node, out) if node else -E.ENOENT
def sys_faccessat(p, at, name, *_):
    return 0 if p.path(at, name) in p.files.names else -E.ENOENT
def sys_mkdirat(p, at, name, *_):
    path = p.path(at, name)
    if path in p.files.names: return -E.EEXIST
    if posixpath.dirname(path) not in p.files.names: return -E.ENOENT
    p.files.names[path] = Node(True)
    return 0
def sys_unlinkat(p, at, name, *_):
    path = p.path(at, name)
    e = p.refused("unlink", path)
    if e: return -e
    return 0 if p.files.names.pop(path, None) else -E.ENOENT
def sys_renameat(p, a1, old, a2, new, *_):
    a, b, n = p.path(a1, old), p.path(a2, new), p.files.names
    e = p.refused("rename", b)
    if e: return -e
    if a not in n or posixpath.dirname(b) not in n: return -E.ENOENT
    if n[a].dir: return -E.ENOSYS
    if b in n and n[b].dir: return -E.EISDIR
    if a != b: n[b] = n.pop(a)
    return 0
def sys_getdents64(p, fd, buf, n, *_):
    o = p.fds.get(fd)
    if o is None or not o.node.dir: return -E.ENOTDIR
    names, out = p.files.children(o.path), b""
    while o.pos < len(names):
        name = names[o.pos]; node = p.files.names[posixpath.join(o.path, name)]; raw = name.encode() + b"\0"
        size = 19 + len(raw) + 7 & -8
        if len(out) + size > n: break
        o.pos += 1
        out += (struct.pack("<QqHB", node.ino, o.pos, size, 4 if node.dir else 8) + raw).ljust(size, b"\0")
    if out: p.poke(buf, out)
    return len(out)
def sys_readlinkat(p, at, name, *_):
    return -E.EINVAL if p.path(at, name) in p.files.names else -E.ENOENT
def sys_fcntl(p, fd, cmd, *_):
    o = p.fds.get(fd)
    if o is None: return -E.EBADF
    return sys_dup(p, fd) if cmd in (0, 1030) else o.flags if cmd == 3 else 0
def sys_mmap(p, a, n, prot, flags, fd, off):
    if not flags & 0x10 or not a:
        a, p.next = p.next, p.next + up(n) + PAGE
    p.unmap(a, n)
    if prot:
        p.map(a, n)
        if not flags & 0x20: p.poke(a, bytes(p.fds[fd].node.data[off:off + n]))
    return a
def sys_munmap(p, a, n, *_):
    p.unmap(a, n)
    return 0
def sys_mprotect(p, a, n, prot, *_):
    if prot: p.map(a, n)
    return 0
def sys_madvise(p, a, n, advice, *_):
    if advice == 4:
        for q in range(a, a + up(n), PAGE):
            if q in p.maps: p.poke(q, bytes(PAGE))
    return 0
def sys_exit(p, status, *_):
    p.leave((status & 255) << 8)
def sys_wait(p, a, *_):
    p.leave(9)      # it would sleep for ever; the only thing that comes is the kill
def sys_kill(p, pid, *_):
    return 0
def sys_tgkill(p, *_):
    raise RuntimeError("the program aborted: " + p.out[-300:].decode("utf-8", "replace"))
def sys_clone(p, flags, *_):
    return -E.EAGAIN if flags & 0x100 else p.fork()      # no threads
def sys_wait4(p, pid, status, *_):
    child, s = p.reaped.pop(0)
    if status: p.poke(status, struct.pack("<i", s))
    return child
def sys_prlimit64(p, pid, what, new, old, *_):
    if old: p.poke(old, struct.pack("<QQ", *[(1 << 64) - 1] * 2 if what != 3 else (8 << 20, 8 << 20)))
    if new and what == 1: p.limit = struct.unpack("<Q", p.peek(new, 8))[0]
    return 0
def sys_setrlimit(p, what, new, *_):
    return sys_prlimit64(p, 0, what, new, 0)
def sys_clock_gettime(p, clock, out, *_):
    t = time.time_ns(); p.poke(out, struct.pack("<QQ", t // 10**9, t % 10**9))
    return 0
def sys_getrandom(p, buf, n, *_):
    p.poke(buf, b"\x37" * n)
    return n
def sys_getpid(p, *_):
    return p.pid
def sys_getuid(p, *_):
    return 2000
def sys_nothing(p, *_):
    return 0
def sys_ioctl(p, *_):
    return -E.ENOTTY
def sys_invalid(p, *_):
    return -E.EINVAL


CALLS = {118: sys_nothing, 119: sys_nothing, 120: sys_nothing, 121: sys_nothing, 56: sys_openat, 57: sys_close, 23: sys_dup, 62: sys_lseek, 63: sys_read, 64: sys_write, 66: sys_writev, 67: sys_pread, 68: sys_pwrite, 46: sys_ftruncate,
         80: sys_fstat, 79: sys_newfstatat, 48: sys_faccessat, 439: sys_faccessat, 34: sys_mkdirat, 35: sys_unlinkat, 38: sys_renameat, 276: sys_renameat, 61: sys_getdents64,
         78: sys_readlinkat, 25: sys_fcntl, 29: sys_ioctl, 222: sys_mmap, 215: sys_munmap, 226: sys_mprotect, 233: sys_madvise, 93: sys_exit, 94: sys_exit, 133: sys_wait, 73: sys_wait,
         129: sys_kill, 130: sys_tgkill, 131: sys_tgkill, 220: sys_clone, 260: sys_wait4, 261: sys_prlimit64, 164: sys_setrlimit, 113: sys_clock_gettime, 278: sys_getrandom, 172: sys_getpid, 178: sys_getpid,
         96: sys_getpid, 174: sys_getuid, 175: sys_getuid, 176: sys_getuid, 177: sys_getuid, 167: sys_invalid, 82: sys_sync_file, 83: sys_sync_file, 98: sys_nothing, 101: sys_nothing, 115: sys_nothing,
         124: sys_nothing, 132: sys_nothing, 134: sys_nothing, 135: sys_nothing, 213: sys_nothing, 223: sys_nothing, 88: sys_nothing, 32: sys_nothing, 53: sys_nothing}
