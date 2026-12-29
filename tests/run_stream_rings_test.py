"""Rings that the engine fills with NO_OVERWRITE (CRYO_R10_STREAM_RINGS): the real Map / Unmap of r10_objects.c and the real
stream_buffer of r10_gles.c over stubs. Whatever a draw reads must be the bytes of the last Unmap, before, at and after
the change to streaming.   python tests/run_stream_rings_test.py [rounds]"""
import os, shutil, subprocess, sys, tempfile
from pathlib import Path
from run_host_runtime_test import ROOT, linux_path

text = (ROOT / "android/render10/r10_gles.c").read_text()
ring = text[text.index("#define RING_SEGMENTS 6u"):text.index("/* Zero-filled source for a glBufferSubData tail")]
stream = text[text.index("static uint32_t stream_buffer("):text.index("static void bind_constant_buffers(")]
scratch = Path(tempfile.gettempdir()) / "cryo98/opB/streamrings"
scratch.mkdir(parents=True, exist_ok=True)
header = (ROOT / "android/runtime/recomp_types.h").read_text()
guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert header.count(guard) == 1
(scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC test: existing scalar backend. */"))
shutil.copyfile(ROOT / "android/runtime/instruction_math.h", scratch / "instruction_math.h")
(scratch / "stream_rings_test.c").write_text(r"""
#include "r10.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
typedef unsigned GLuint, GLenum; typedef int GLint; typedef long GLsizeiptr; typedef void *GLsync;
#define GL_COPY_WRITE_BUFFER 0
#define GL_MAP_WRITE_BIT 0
#define GL_MAP_PERSISTENT_BIT_EXT 0
#define GL_MAP_COHERENT_BIT_EXT 0
#define GL_STREAM_DRAW 0
#define GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT 0
#define GL_SYNC_GPU_COMMANDS_COMPLETE 0
#define GL_SYNC_FLUSH_COMMANDS_BIT 0
#define GL_TIMEOUT_EXPIRED 1
#define GL_WAIT_FAILED 2
#define gles_check(a, b) ((void)0)
#define gles_lean_on() 1
#define glGenBuffers(n, p) ((void)(*(p) = 1))
#define glBindBuffer(a, b) ((void)(b))
#define glBufferData(...) ((void)0)
#define glBufferSubData(...) ((void)0)
#define glGetIntegerv(a, p) ((void)(*(p) = 256))
#define glFenceSync(a, b) ((void *)1)
#define glClientWaitSync(a, b, c) 0u
#define glDeleteSync(a) ((void)0)
#define glq_batch_pause() 0u
#define glq_batch_resume(a) ((void)(a))
#define glq_write_ring(...) abort()
#define limited_ram() 0
#define low_memory() 0
#define void_machine_lend_begin() ((void)0)
#define void_machine_lend_end() ((void)0)
static uint8_t *ring_memory;
static struct { int buffer_storage, max_ubo, minor; void (*BufferStorage)(unsigned, long, void *, unsigned); } caps;
static void storage(unsigned a, long size, void *p, unsigned f) { }
static void *glMapBufferRange(unsigned a, long at, long size, unsigned f) { return ring_memory; }
typedef struct { GLuint id; uint8_t *copy; uint64_t slice_version; uint32_t slice_offset, slice_lo, slice_hi, slice_generation; int slice_tight; } gl_res;
static gl_res *res_be(r10_resource *r) { return r->be; }
""" + ring + stream + r"""
ptrdiff_t g_mem_base; uint32_t g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi, g_fs_base, g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_cur_func;
r10_device *r10_dev; struct cryo_effect *r10_effect_pending; int r10_effect_lazy = 3; void r10_effect_flush_slow(void) { }
uint64_t r10_now_ns(void) { return 0; }
int cryo_ls_enabled, cryo_ls_cpu_enabled, cryo_ls_sites_enabled; pthread_t cryo_ls_main_thread;
void void_log(const char *f, ...) { }
static uint32_t heap = 0x10000;
uint32_t void_galloc(uint32_t n) { uint32_t a = heap; heap += (n + 15) & ~15u; return a; }
void void_gfree(uint32_t a) { }
uint32_t r10_object_wrap(r10_object *o, void_com_class *cls, r10_kind kind) { static uint32_t g; o->kind = kind; o->com.cls = cls; o->com.guest = 0x90000000u + 16 * ++g; o->com.refs = 1; return o->com.guest; }
static r10_resource *made;
static int be_create(r10_device *d, r10_resource *r, const uint32_t *init) { r->be = calloc(1, sizeof(gl_res)); made = r; return 1; }
static uint64_t sent;
static void be_update(r10_device *d, r10_resource *r, uint32_t sub, uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h, uint32_t dep, const void *data, uint32_t p, uint32_t s)
{ gl_res *g = r->be; if (!g->copy) g->copy = calloc(1, r->desc.width); g->id = 1; memcpy(g->copy + x, data, w); sent += w; }
static uint32_t rng; static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
#define N 6
int main(int argc, char **argv)
{
    unsigned rounds = atoi(argv[1]);
    void *m = mmap((void *)VOID_GUEST_BASE, 64 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0); assert(m == (void *)VOID_GUEST_BASE); g_mem_base = (ptrdiff_t)m;
    caps.buffer_storage = 1; caps.BufferStorage = storage; ring_memory = malloc(RING_SEGMENTS * (size_t)RING_SEGMENT); ring_init();
    static r10_backend be = { .resource_create = be_create, .resource_update = be_update };
    static r10_device dev = { .be = &be }; r10_dev = &dev;
    for (unsigned seed = 1; seed <= 6; ++seed) {
        rng = seed * 2654435761u; heap = 0x10000; sent = 0; dev.frame = seed == 6 ? 0xFFFFFFF0ull : 0; uint64_t ring_before = ring_stat_copy_bytes;
        r10_resource *b[N]; uint8_t *model[N]; uint32_t size[N], pos[N]; int discarded[N] = { 0 }; unsigned draws = 0, streamed = 0;
        for (unsigned i = 0; i < N; ++i) {
            size[i] = 64 * (100 + rnd() % 3000); uint32_t desc[5] = { size[i], D3D10_USAGE_DYNAMIC, i & 1 ? D3D10_BIND_INDEX_BUFFER : 1, 0x10000, 0 }, g;
            memcpy(GPTR(0x1000), desc, sizeof desc); assert(!r10_create_buffer(&dev, 0x1000, 0, &g)); b[i] = made; model[i] = calloc(1, size[i]); pos[i] = 0;
        }
        for (unsigned n = 0; n < rounds; ++n) {
            unsigned i = rnd() % N; r10_resource *r = b[i]; uint32_t pitch, slice;
            if (!(rnd() & 7)) ++dev.frame;
            unsigned what = rnd() % 8;
            if (what < 4 && (i != 5 || rnd() % 400 == 0)) {     /* buffer 5 is a static mesh: hardly ever written */
                uint32_t len = 4 * (1 + rnd() % 200), at; int type;
                if (discarded[i]) {                             /* the contract of a ring: append, or discard when it is full */
                    type = D3D10_MAP_WRITE_NO_OVERWRITE; if (pos[i] + len > size[i]) { type = D3D10_MAP_WRITE_DISCARD; pos[i] = 0; }
                } else {
                    type = rnd() & 1 ? D3D10_MAP_WRITE_NO_OVERWRITE : D3D10_MAP_WRITE;
                    if (pos[i] + len > size[i]) { pos[i] = 0; if (i < 2) { type = D3D10_MAP_WRITE_DISCARD; discarded[i] = 1; } }
                    if (i > 2 && !(rnd() & 3)) pos[i] = 4 * (rnd() % ((size[i] - len) / 4 + 1));        /* overwrites, too */
                }
                at = pos[i]; pos[i] += len;
                uint32_t va = r10_resource_map(&dev, r, 0, type, 0, &pitch, &slice); assert(va);
                for (uint32_t k = 0; k < len; k += 4) { uint32_t v = rnd(); MEM32(va + at + k) = v; memcpy(model[i] + at + k, &v, 4); }
                r10_resource_unmap(&dev, r, 0);
                if (r->streamed) ++streamed;
            } else {
                gl_res *g = r->be; if (!r->shadow) continue;
                uint32_t hi = discarded[i] ? pos[i] : size[i], lo = 4 * (rnd() % (hi / 4)), top = lo + 4 * (1 + rnd() % 300); if (top > hi) top = hi;
                const uint8_t *seen;
                if (g->id && !r->discards) seen = g->copy + lo;
                else { int tight = rnd() & 1; uint32_t at = stream_buffer(r, lo, top, tight); assert(at != UINT32_MAX); seen = ring_map + at + (tight ? 0 : lo); }
                if (memcmp(seen, model[i] + lo, top - lo)) { printf("seed %u step %u buffer %u [%u, %u) differs, streamed %d\n", seed, n, i, lo, top, r->streamed); return 1; }
                ++draws;
            }
        }
        printf("seed %u: %u draws equal, %u streamed unmaps, whole uploads %.0f MB, ring copies %.0f MB\n", seed, draws, streamed, sent / 1e6, (ring_stat_copy_bytes - ring_before) / 1e6);
        for (unsigned i = 0; i < N; ++i) free(model[i]);
    }
    return 0;
}
""", newline="\n")
prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
exe = linux_path(scratch / "stream_rings_test")
subprocess.run(prefix + ["gcc", "-std=gnu11", "-O1", "-w", "-fno-strict-aliasing", "-I" + linux_path(scratch), "-I" + linux_path(ROOT / "android/host"), "-I" + linux_path(ROOT / "android/runtime"),
    "-I" + linux_path(ROOT / "android/render10"), "-DCRYO_COM_EXTERNAL", "-DRECOMP_X87_WINDOW", "-DVOID_GUEST_BASE=0x2000000000ull", linux_path(scratch / "stream_rings_test.c"),
    linux_path(ROOT / "android/render10/r10_objects.c"), "-no-pie", "-Wl,--unresolved-symbols=ignore-all", "-lm", "-o", exe], check=True)
for on in "01":
    print("CRYO_R10_STREAM_RINGS=" + on, flush=True)
    subprocess.run(prefix + ["env", "CRYO_R10_STREAM_RINGS=" + on, exe, sys.argv[1] if len(sys.argv) > 1 else "200000"], check=True)
