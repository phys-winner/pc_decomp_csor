"""Runs a static aarch64 Linux program without WSL, on the Unicorn emulator (pip package unicorn): python arm64_user.py [-count] program arguments...
Only what the test programs of native_case.py need: one thread, files for reading, output, anonymous memory. -count prints what
tests/qemu_icount.c prints: instructions between "hint #(80+k)" and "hint #(96+k)"."""
import os
import struct
import sys
import time

from unicorn import (UC_ARCH_ARM64, UC_HOOK_BLOCK, UC_HOOK_CODE, UC_HOOK_INTR, UC_HOOK_MEM_UNMAPPED, UC_HOOK_TLB_FILL, UC_MODE_ARM,
                     UC_PROT_ALL, UC_TLB_VIRTUAL, Uc, UcError)
from unicorn import arm64_const as A

PIECE = 0x100000                    # unit of mapped memory
STACK, STACK_SIZE = 0x7F0000000000, 0x800000
ENOSYS, ENOENT, EBADF, ENOTTY = 38, 2, 9, 25


class Program:
    def __init__(self, path, arguments, count):
        self.uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
        self.uc.ctl_set_cpu_model(A.UC_CPU_ARM64_MAX)
        self.mapped, self.allowed, self.files, self.status = set(), [], {}, None
        self.next_map, self.counted, self.block, self.slots, self.starts = 0x7000000000, 0, (0, 0), {}, {}
        data = open(path, "rb").read()
        entry, phoff = struct.unpack_from("<QQ", data, 24)
        phsize, phnum = struct.unpack_from("<HH", data, 54)
        end = headers = 0
        for i in range(phnum):
            kind, _, offset, va, _, filesz, memsz, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + i * phsize)
            if kind != 1:
                continue
            self.allow(va, memsz)
            self.touch(va, memsz)
            self.uc.mem_write(va, data[offset:offset + filesz])
            if offset <= phoff < offset + filesz:
                headers = va + phoff - offset
            end = max(end, va + memsz)
            if count:
                for at in range(offset & ~3, offset + filesz - 3, 4):
                    word = struct.unpack_from("<I", data, at)[0]
                    if (word & 0xFFFFF01F) == 0xD503201F and 80 <= (word >> 5 & 127) < 112:
                        where = va + at - offset
                        self.uc.hook_add(UC_HOOK_CODE, self.mark, (word >> 5 & 127) - 80, where, where)
        self.brk = self.brk_start = (end + 0xFFFF) & ~0xFFFF
        self.allow(self.brk, 0x10000000)
        self.allow(STACK, STACK_SIZE)
        self.touch(STACK, STACK_SIZE)
        self.uc.reg_write(A.UC_ARM64_REG_CPACR_EL1, 3 << 20)
        self.uc.ctl_set_tlb_mode(UC_TLB_VIRTUAL)            # the allocator of Android keeps a mark in the top byte of its addresses
        self.uc.hook_add(UC_HOOK_TLB_FILL, self.translate)
        self.stack([path, *arguments], entry, headers, phsize, phnum)
        self.uc.hook_add(UC_HOOK_INTR, self.interrupt)
        self.uc.hook_add(UC_HOOK_MEM_UNMAPPED, self.unmapped)
        if count:
            self.uc.hook_add(UC_HOOK_BLOCK, self.enter)
        self.entry = entry

    def allow(self, start, size):
        self.allowed.append((start, start + size))

    def touch(self, start, size):
        for piece in range(start // PIECE, (start + max(size, 1) - 1) // PIECE + 1):
            if piece not in self.mapped:
                self.uc.mem_map(piece * PIECE, PIECE, UC_PROT_ALL)
                self.mapped.add(piece)

    def translate(self, uc, address, access, entry, data):
        entry.paddr = address & ((1 << 56) - 1)
        entry.perms = UC_PROT_ALL
        return True

    def unmapped(self, uc, access, address, size, value, data):
        address &= (1 << 56) - 1
        for at in (address, address + size - 1):
            if not any(a <= at < b for a, b in self.allowed):
                print(f"arm64_user: access to {address:#x} at {uc.reg_read(A.UC_ARM64_REG_PC):#x}, lr {uc.reg_read(A.UC_ARM64_REG_LR):#x}", flush=True)
                self.status = 139
                return False
        self.touch(address, size)
        return True

    def stack(self, words, entry, headers, phsize, phnum):
        at, places = STACK + STACK_SIZE - 0x1000, []
        for word in words:
            text = word.encode() + b"\0"
            at -= len(text)
            self.uc.mem_write(at, text)
            places.append(at)
        at = (at & ~15) - 16
        self.uc.mem_write(at, os.urandom(16))
        auxiliary = [(3, headers), (4, phsize), (5, phnum), (6, 4096), (7, 0), (9, entry), (11, 0), (12, 0), (13, 0), (14, 0), (16, 0), (23, 0), (25, at), (26, 0), (0, 0)]
        table = [len(words), *places, 0, 0, *(x for pair in auxiliary for x in pair)]
        sp = (at - 8 * len(table)) & ~15
        self.uc.mem_write(sp, struct.pack(f"<{len(table)}Q", *table))
        self.uc.reg_write(A.UC_ARM64_REG_SP, sp)

    def enter(self, uc, address, size, data):
        self.block = (address, size)
        self.counted += size // 4

    def mark(self, uc, address, size, slot):
        now = self.counted - (self.block[0] + self.block[1] - address) // 4
        if slot < 16:
            self.starts[slot] = now + 1
        else:
            runs, total = self.slots.get(slot - 16, (0, 0))
            self.slots[slot - 16] = (runs + 1, total + now - self.starts[slot - 16])

    def text(self, address):
        out = bytearray()
        while not out.endswith(b"\0"):
            out += self.uc.mem_read(address + len(out), 1)
        return out[:-1].decode()

    def interrupt(self, uc, number, data):
        if number != 2:                 # not SVC: brk, undefined instruction
            print(f"arm64_user: exception {number} at {uc.reg_read(A.UC_ARM64_REG_PC):#x}", flush=True)
            self.status = 132
            uc.emu_stop()
            return
        a = [uc.reg_read(r) for r in (A.UC_ARM64_REG_X0, A.UC_ARM64_REG_X1, A.UC_ARM64_REG_X2, A.UC_ARM64_REG_X3, A.UC_ARM64_REG_X4, A.UC_ARM64_REG_X5)]
        result = self.system(uc.reg_read(A.UC_ARM64_REG_X8), a)
        if result is not None:
            uc.reg_write(A.UC_ARM64_REG_X0, result & 0xFFFFFFFFFFFFFFFF)

    def output(self, fd, data):
        stream = sys.stderr if fd == 2 else sys.stdout
        stream.buffer.write(data)
        stream.buffer.flush()
        return len(data)

    def system(self, number, a):
        uc = self.uc
        if number == 64:
            return self.output(a[0], bytes(uc.mem_read(a[1], a[2])))
        if number == 66:
            parts = [struct.unpack("<QQ", uc.mem_read(a[1] + 16 * i, 16)) for i in range(a[2])]
            return self.output(a[0], b"".join(bytes(uc.mem_read(p, n)) for p, n in parts if n))
        if number == 56:
            name = self.text(a[1])
            if a[2] & 3 or not os.path.isfile(name):
                return -ENOENT
            fd = 3 + len(self.files)
            self.files[fd] = open(name, "rb")
            return fd
        if number == 57:
            return 0
        if number in (62, 63) and a[0] not in self.files:
            return -EBADF
        if number == 62:
            offset = a[1] - (1 << 64) if a[1] >> 63 else a[1]
            return self.files[a[0]].seek(offset, a[2] & 3)
        if number == 63:
            data = self.files[a[0]].read(a[2])
            self.touch(a[1], a[2])
            uc.mem_write(a[1], data)
            return len(data)
        if number == 80:                # a regular file or a pipe, 4096 bytes a block
            mode, size = (0o100644, os.fstat(self.files[a[0]].fileno()).st_size) if a[0] in self.files else (0o010600, 0)
            uc.mem_write(a[1], struct.pack("<QQIIIIQQqiiq", 1, a[0], mode, 1, 0, 0, 0, 0, size, 4096, 0, 0) + bytes(48))
            return 0
        if number in (93, 94):
            self.status = a[0] & 255
            uc.emu_stop()
            return None
        if number in (129, 130, 131):   # abort
            self.status = 128 + (a[1] if number == 129 else a[2] if number == 131 else a[1])
            uc.emu_stop()
            return None
        if number == 214:
            if self.brk_start <= a[0] < self.brk_start + 0x10000000:
                self.brk = a[0]
            return self.brk
        if number == 222:
            length = (a[1] + 0xFFF) & ~0xFFF
            at = a[0] if a[3] & 0x10 and a[0] else self.next_map
            if at == self.next_map:
                self.next_map += (length + 2 * PIECE - 1) & ~(PIECE - 1)
            self.allow(at, length)
            if not a[3] & 0x20:         # a file
                self.files[a[4] & 0xFFFFFFFF].seek(a[5])
                self.touch(at, length)
                uc.mem_write(at, self.files[a[4] & 0xFFFFFFFF].read(a[1]))
            return at
        if number == 113:
            now = time.time_ns()
            uc.mem_write(a[1], struct.pack("<QQ", now // 10**9, now % 10**9))
            return 0
        if number == 278:
            uc.mem_write(a[0], os.urandom(a[1]))
            return a[1]
        if number in (172, 178, 96):
            return 1000
        if number == 29:
            return -ENOTTY
        if number == 167 and a[0] in (55, 56):      # tagged addresses: not there
            return -22
        if number in (25, 98, 99, 119, 120, 121, 132, 134, 135, 167, 215, 226, 233):
            return 0
        return -ENOSYS

    def run(self):
        try:
            self.uc.emu_start(self.entry, 0)
        except UcError as error:
            if self.status is None:
                print(f"arm64_user: {error} at {self.uc.reg_read(A.UC_ARM64_REG_PC):#x}", flush=True)
                self.status = 139
        for slot, (runs, total) in sorted(self.slots.items()):
            print(f"icount slot {slot}: runs {runs}, instructions {total}, per run {total / runs:.1f}")
        return self.status


if __name__ == "__main__":
    counting = sys.argv[1] == "-count"
    arguments = sys.argv[2 if counting else 1:]
    raise SystemExit(Program(arguments[0], arguments[1:], counting).run())
