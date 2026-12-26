/* The stripes of r10_etcjobs.h give the same bytes as one conversion of the whole picture, from several producers at once. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <pthread.h>
#include <time.h>
#include "r10_etc2.h"
typedef unsigned GLenum; typedef int GLint, GLsizei;
void r10_bc_decode(int bc, int snorm, const uint8_t *src, uint32_t width, uint32_t height, uint32_t pitch, uint8_t *rgba, uint32_t out_pitch);
static uint64_t r10_now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ull + t.tv_nsec; }
static const uint8_t *expect; static int bad, uploads; static __thread int unused_;
static void check(int bytes, const void *data) { ++uploads; if (memcmp(expect, data, bytes)) ++bad; }
#define glCompressedTexSubImage2D(t, m, x, y, w, h, f, bytes, data) check(bytes, data)
#define glCompressedTexSubImage3D(t, m, x, y, l, w, h, d, f, bytes, data) check(bytes, data)
typedef struct { void (*fn)(void *); char arg[96]; } cmd;
static cmd q[4096]; static int qn;
static void glq_run_async(void (*fn)(void *), const void *arg, uint32_t size) { q[qn].fn = fn; memcpy(q[qn++].arg, arg, size); }
#define pthread_setname_np(a, b) ((void)0)
#define setpriority(a, b, c) ((void)0)
static void void_machine_lend_begin(void) {}
static void void_machine_lend_end(void) {}
static unsigned glq_batch_pause(void) { return 0; }
static void glq_batch_resume(unsigned depth) { (void)depth; }
#include "r10_etcjobs.h"
int main(void)
{
    static const int size[][2] = { {1,1},{2,2},{4,4},{8,4},{5,7},{64,64},{100,68},{256,256},{300,212},{512,1024},{1024,1024},{130,66},{2048,2048} };
    int n = sizeof size / sizeof *size; uint8_t *want[200]; int count = 0; double whole = 0, submit = 0, drain = 0;
    for (int kind = 1; kind <= 3; ++kind) for (int i = 0; i < n; ++i) {
        int w = size[i][0], h = size[i][1], block = kind == 1 ? 8 : 16, bw = (w + 3) / 4, bh = (h + 3) / 4, pitch = bw * block + 32, fmt = kind == 1 ? (i & 1) : 2;
        uint8_t *bc = malloc((size_t)pitch * bh), *rgba = malloc((size_t)w * h * 4); size_t bytes = r10_etc2_size(w, h, fmt);
        uint32_t s = 12345 + i + kind * 77; for (int k = 0; k < pitch * bh; ++k) { s = s * 1664525 + 1013904223; bc[k] = (uint8_t)(s >> 24 & (k & 4 ? 0xff : 0x3f)); }
        want[count] = malloc(bytes); uint64_t t0 = r10_now_ns();
        r10_bc_decode(kind, 0, bc, w, h, pitch, rgba, w * 4); r10_etc2_encode(rgba, w, h, w * 4, fmt, want[count]); whole += (r10_now_ns() - t0) / 1e6;
        ej_upload u = { NULL, 1, 2, 0, 0, 0, 0, w, h, (int)bytes, 1 }; t0 = r10_now_ns();
        if (!ej_submit(&u, kind, fmt, bc, pitch)) return 2;
        submit += (r10_now_ns() - t0) / 1e6; memset(bc, 0xAA, (size_t)pitch * bh); free(bc); free(rgba); ++count;
    }
    uint64_t t0 = r10_now_ns();
    for (int i = 0; i < qn; ++i) { expect = want[i]; q[i].fn(q[i].arg); }
    drain = (r10_now_ns() - t0) / 1e6;
    printf("%d textures, %d uploads, %d different, pending %zu; whole %.1f ms, submit %.1f ms, wait at upload %.1f ms, cpu %.1f\n", count, uploads, bad, ej.pending, whole, submit, drain, ej.cpu_ns / 1e6);
    return bad || uploads != count || ej.pending || ej.first;
}
