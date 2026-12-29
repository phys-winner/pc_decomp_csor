"""Ring slots with a remembered zero tail (CRYO_GLES_RING_TAIL): the allocator text of r10_gles.c with GL stubs.
Every padded upload must read as its bytes and zeros, and no upload may touch what a queued generation still reads.
   python tests/run_ring_tail_test.py [rounds]"""
import os, subprocess, sys, tempfile
from pathlib import Path
from run_host_runtime_test import ROOT, linux_path

text = (ROOT / "android/render10/r10_gles.c").read_text()
ring = text[text.index("#define RING_SEGMENTS 6u"):text.index("/* Zero-filled source for a glBufferSubData tail")]
slot = text[text.index("/* `live` bytes and zeros up to RING_SLOT"):text.index("void r10_gles_ring_take(")]
scratch = Path(tempfile.gettempdir()) / "cryo98/opB/ringtail"
scratch.mkdir(parents=True, exist_ok=True)
(scratch / "ring_tail_test.c").write_text(r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
static uint8_t *memory; static int lean; static struct { struct { uint32_t wait_us; } stats; } *r10_dev;
#define R10_LOG(...) ((void)0)
#define gles_check(a, b) ((void)0)
#define gles_lean_on() lean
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
#define r10_now_ns() 0ull
static struct { int buffer_storage, max_ubo, minor; void (*BufferStorage)(unsigned, long, void *, unsigned); } caps;
static void storage(unsigned a, long size, void *p, unsigned f) { }
static void *glMapBufferRange(unsigned a, long at, long size, unsigned f) { return memory; }
""" + ring + slot + r"""
static uint32_t rng;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
typedef struct { uint32_t at, bytes, live, generation; uint8_t *copy; } upload;
#define KEEP 400
static upload kept[KEEP];
static void check(const upload *u)
{
    assert(!memcmp(ring_map + u->at, u->copy, u->live));
    for (uint32_t i = u->live; i < u->bytes; ++i) if (ring_map[u->at + i]) { printf("tail byte %u of %u is not zero\n", i, u->bytes); exit(1); }
}
int main(int argc, char **argv)
{
    unsigned rounds = atoi(argv[1]);
    caps.buffer_storage = 1; caps.BufferStorage = storage;
    for (unsigned seed = 1; seed <= 4; ++seed) {
        rng = seed * 2654435761u;
        lean = seed & 1; free(memory); memory = malloc(RING_SEGMENTS * (size_t)RING_SEGMENT); memset(memory, 0x5A, RING_SEGMENTS * (size_t)RING_SEGMENT);
        ring_map = NULL; ring_segment = ring_used = 0; ring_generation = 1; ring_top = RING_SEGMENT; memset(ring_fence, 0, sizeof ring_fence);
        ring_init(); assert(ring_tail_on());
        for (unsigned i = 0; i < KEEP; ++i) { free(kept[i].copy); kept[i] = (upload){ 0 }; }
        unsigned next = 0, slots = 0, checked = 0; ring_stat_copy_bytes = 0; uint64_t plain = 0;
        for (unsigned n = 0; n < rounds; ++n) {
            upload *u = &kept[next++ % KEEP];
            if (u->copy && u->generation + RING_REUSE >= ring_generation) { check(u); ++checked; }   /* still readable by queued draws */
            free(u->copy);
            static uint8_t data[RING_SEGMENT_MAX];
            unsigned kind = rnd() % 100;
            uint32_t bytes = kind < 40 ? 16 + rnd() % 4096 : kind < 70 ? 1 + rnd() % 60000 : kind < 71 ? 1 + rnd() % (RING_SEGMENT / 4) : 0;
            if (kind == 99 && !(rnd() & 63)) bytes = RING_SEGMENT;
            u->live = bytes ? bytes : (rnd() & 3) ? 3840 : 16 * (1 + rnd() % 4095);
            for (uint32_t i = 0; i < u->live; i += 4) *(uint32_t *)(data + i) = rnd() | 0x01010101u;
            if (bytes) { u->at = ring_alloc(bytes, 256); assert(u->at != UINT32_MAX && !(u->at & 255)); ring_write(u->at, data, bytes); u->bytes = bytes; }
            else { u->at = ring_write_slot(data, u->live); assert(!(u->at & (RING_SLOT - 1))); u->bytes = RING_SLOT; ++slots; plain += RING_SLOT; }
            assert(u->at / RING_SEGMENT == (u->at + u->bytes - 1) / RING_SEGMENT);
            u->copy = malloc(u->live); memcpy(u->copy, data, u->live); u->generation = ring_generation; check(u);
        }
        for (unsigned i = 0; i < KEEP; ++i) if (kept[i].copy && kept[i].generation + RING_REUSE >= ring_generation) { check(&kept[i]); ++checked; }
        printf("seed %u: %u uploads, %u padded slots, %u later checks, %u generations\n", seed, rounds, slots, checked, ring_generation);
    }
    /* cost of the engine's case: 45 skinned uploads and 9 MB of others per frame */
    rng = 99; uint64_t written = 0; static uint8_t data[4096]; unsigned frames = 400;
    for (unsigned f = 0; f < frames; ++f) {
        for (unsigned i = 0; i < 45; ++i) { uint64_t before = ring_stat_copy_bytes; ring_write_slot(data, i & 1 ? 3840 : 3808); written += ring_stat_copy_bytes - before; }
        for (unsigned i = 0; i < 700; ++i) ring_alloc(6000 + rnd() % 4000, 256);
    }
    printf("skinned uploads: %.0f bytes written per upload, 65536 before\n", (double)written / (frames * 45));
    return 0;
}
""", newline="\n")
prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
exe = linux_path(scratch / "ring_tail_test")
subprocess.run(prefix + ["gcc", "-std=gnu11", "-O2", "-w", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", linux_path(scratch / "ring_tail_test.c"), "-o", exe], check=True)
subprocess.run(prefix + [exe, sys.argv[1] if len(sys.argv) > 1 else "60000"], check=True)
