"""Bit-compare native hot x87 bodies with the lifted C (PC, WSL gcc)."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_host_runtime_test import linux_path

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r"""
#include "recomp_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>

extern void sub_005ED520(void);
extern void sub_005ED520__lifted(void);
void cryo_light_faces(void) {} void cryo_face_normals(void) {}     /* the newer versions, not in this test */
extern void sub_004013C5(void);
extern void sub_004013C5__lifted(void);

void sub_00403ED6(void) { g_eax = 0; g_esp += 8; }
void sub_004065FA(void) { g_eax = 1; g_esp += 20; }
void sub_004078B5(void) {
    uint32_t arg = MEM32(g_esp + 4);
    uint32_t obj = g_ecx;
    uint32_t n = MEM32(obj);
    if (n < 32u) MEM32(obj + 4u + n * 4u) = MEM32(arg);
    MEM32(obj) = n + 1u;
    g_eax = n + 1u;
    g_esp += 8;
}
void sub_006267DF(void) { /* _matherr stub: both sides share it; NaN sqrt delegates here. */ }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) {
    (void)site; (void)va; return 0;
}
void void_log(const char *fmt, ...) { (void)fmt; }

uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);

static uint32_t rng = 0xC0FFEEU;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static int failures;

typedef struct {
    uint32_t gpr[8];
    uint32_t flag[4];
    uint32_t back;
    int fp_sp, fp_top, cmp;
    uint16_t cw;
    double st[8];
    int64_t sti[8];
} Snap;

static void save(Snap *s) {
    memset(s, 0, sizeof *s);
    s->gpr[0]=g_eax; s->gpr[1]=g_ecx; s->gpr[2]=g_edx; s->gpr[3]=g_ebx;
    s->gpr[4]=g_esp; s->gpr[5]=g_esi; s->gpr[6]=g_edi; s->gpr[7]=g_ebp;
    s->flag[0]=g_flag_k; s->flag[1]=g_flag_a; s->flag[2]=g_flag_b; s->flag[3]=g_flag_cf;
    s->back=g_backedges; s->fp_sp=g_fp_sp; s->fp_top=g_fp_top; s->cmp=void_fpu_cmp; s->cw=g_fpu_cw;
    memcpy(s->st, &g_st[0], sizeof s->st);
    memcpy(s->sti, &g_st_i64[0], sizeof s->sti);
}
static void restore(const Snap *s) {
    g_eax=s->gpr[0]; g_ecx=s->gpr[1]; g_edx=s->gpr[2]; g_ebx=s->gpr[3];
    g_esp=s->gpr[4]; g_esi=s->gpr[5]; g_edi=s->gpr[6]; g_ebp=s->gpr[7];
    g_flag_k=s->flag[0]; g_flag_a=s->flag[1]; g_flag_b=s->flag[2]; g_flag_cf=s->flag[3];
    g_backedges=s->back; g_fp_sp=s->fp_sp; g_fp_top=s->fp_top; void_fpu_cmp=s->cmp; g_fpu_cw=s->cw;
    memcpy(&g_st[0], s->st, sizeof s->st);
    memcpy(&g_st_i64[0], s->sti, sizeof s->sti);
}
static void prime(void) {
    memset(g_st_win, 0, sizeof g_st_win);
    memset(g_st_i64_win, 0, sizeof g_st_i64_win);
    g_fp_sp = 128; g_fp_top = 2;
    g_st[0] = 1.25; g_st[1] = -4.5;
    g_st_i64[0] = 0x1111; g_st_i64[1] = 0x2222;
    g_fpu_cw = 0x027F;
    g_eax=0xA1A1A1A1u; g_ecx=0xC1C1C1C1u; g_edx=0xD1D2D3D4u;
    g_ebx=0xB1B1B1B1u; g_esi=0x51515151u; g_edi=0xE1E1E1E1u; g_ebp=0xEBEBEBEBu;
    g_esp=0x50000u; g_backedges=50;
    g_flag_k=3; g_flag_a=9; g_flag_b=8; g_flag_cf=1;
    memset(g_mm, 0x5a, sizeof g_mm);
    void_fpu_cmp = 7;
    MEM32(g_esp) = 0xDEAD0000u;
}
static void stf(uint32_t va, float f) { uint32_t u; memcpy(&u,&f,4); MEM32(va)=u; }
static float ldf(uint32_t va) { float f; uint32_t u=MEM32(va); memcpy(&f,&u,4); return f; }

static void fail(const char *name, const char *why, const Snap *a, const Snap *b) {
    fprintf(stderr, "FAIL %s (%s)\n  lift eax=%08x ecx=%08x edx=%08x esp=%08x fl=%u/%08x/%08x/cf=%u back=%u top=%d cmp=%d st0=%a\n  nat  eax=%08x ecx=%08x edx=%08x esp=%08x fl=%u/%08x/%08x/cf=%u back=%u top=%d cmp=%d st0=%a\n",
        name, why,
        a->gpr[0], a->gpr[1], a->gpr[2], a->gpr[4], a->flag[0], a->flag[1], a->flag[2], a->flag[3], a->back, a->fp_top, a->cmp, a->st[0],
        b->gpr[0], b->gpr[1], b->gpr[2], b->gpr[4], b->flag[0], b->flag[1], b->flag[2], b->flag[3], b->back, b->fp_top, b->cmp, b->st[0]);
    failures++;
}

static void check(void (*nat)(void), void (*lift)(void), const char *name,
                  uint32_t *vas, uint32_t *ns, int nreg) {
    Snap in, a, b;
    uint8_t *pre[8], *mid[8];
    const char *why = NULL;
    int i;
    uint8_t args[32];
    uint8_t stack[0x120];
    memcpy(args, (void *)ADDR(g_esp), 32);
    memcpy(stack, (void *)ADDR(g_esp - 0x100), 0x100);
    for (i = 0; i < nreg; i++) {
        pre[i] = malloc(ns[i]); mid[i] = malloc(ns[i]);
        memcpy(pre[i], (void *)ADDR(vas[i]), ns[i]);
    }
    save(&in);
    lift();
    save(&a);
    for (i = 0; i < nreg; i++) memcpy(mid[i], (void *)ADDR(vas[i]), ns[i]);
    uint8_t stack_l[0x100];
    memcpy(stack_l, (void *)ADDR(in.gpr[4] - 0x100), 0x100);
    restore(&in);
    memcpy((void *)ADDR(g_esp), args, 32);
    memcpy((void *)ADDR(g_esp - 0x100), stack, 0x100);
    for (i = 0; i < nreg; i++) memcpy((void *)ADDR(vas[i]), pre[i], ns[i]);
    nat();
    save(&b);
    if (memcmp(a.gpr, b.gpr, sizeof a.gpr)) why = "gpr";
    else if (memcmp(a.flag, b.flag, sizeof a.flag)) why = "flags";
    else if (a.back != b.back) why = "backedges";
    else if (a.fp_sp != b.fp_sp || a.fp_top != b.fp_top || a.cmp != b.cmp || a.cw != b.cw) why = "x87ctl";
    else if (memcmp(a.st, b.st, sizeof a.st) || memcmp(a.sti, b.sti, sizeof a.sti)) why = "x87";
    if (!why && memcmp(stack_l, (void *)ADDR(in.gpr[4] - 0x100), 0x100) != 0) why = "stack";
    for (i = 0; i < nreg && !why; i++) {
        if (memcmp(mid[i], (void *)ADDR(vas[i]), ns[i]) != 0) {
            why = "mem";
            uint32_t k;
            fprintf(stderr, "  region %08x\n", vas[i]);
            for (k = 0; k < ns[i] && k < 64; k += 4) {
                uint32_t lv, nv;
                memcpy(&lv, mid[i] + k, 4);
                memcpy(&nv, (void *)ADDR(vas[i] + k), 4);
                if (lv != nv) fprintf(stderr, "    +%u lift %08x nat %08x\n", k, lv, nv);
            }
        }
    }
    if (why) fail(name, why, &a, &b);
    for (i = 0; i < nreg; i++) { free(pre[i]); free(mid[i]); }
}

static void put_tri(uint32_t idx, uint32_t stride, int n, uint16_t a, uint16_t b, uint16_t c) {
    MEM16(idx + (uint32_t)n * stride) = a;
    MEM16(idx + (uint32_t)n * stride + 2u) = b;
    MEM16(idx + (uint32_t)n * stride + 4u) = c;
}
static void put_v(uint32_t base, int i, float x, float y, float z) {
    stf(base + (uint32_t)i * 12u, x);
    stf(base + (uint32_t)i * 12u + 4u, y);
    stf(base + (uint32_t)i * 12u + 8u, z);
}

static void check_face(int ntri, const char *name) {
    const uint32_t mesh = 0x21000u, ib = 0x22000u, vb = 0x23000u, out = 0x24000u;
    uint32_t vas[1], ns[1];
    memset((void *)ADDR(mesh), 0, 0x400);
    memset((void *)ADDR(ib), 0, 0x400);
    memset((void *)ADDR(out), 0xcd, (size_t)ntri * 12u + 16u);
    MEM32(mesh + 0xE4) = (uint32_t)ntri;
    MEM32(mesh + 0x274) = ib;
    MEM32(mesh + 0x2A4) = vb;
    prime();
    g_esp = 0x50000u; MEM32(g_esp) = 0xDEAD0000u;
    MEM32(g_esp + 4) = mesh;
    MEM32(g_esp + 8) = out;
    vas[0] = out; ns[0] = (uint32_t)ntri * 12u + 4u;
    check(sub_005ED520, sub_005ED520__lifted, name, vas, ns, ntri ? 1 : 1);
}

static void check_cull(int nidx, const char *name) {
    const uint32_t self = 0x30000u, mesh = 0x31000u, scene = 0x32000u;
    const uint32_t rec = 0x33000u, ib = 0x34000u, pool = 0x35000u, v16 = 0x36000u;
    const uint32_t box = 0x37000u, bits = 0x40000u;
    uint32_t vas[3], ns[3];
    memset((void *)ADDR(self), 0, 0x8000);
    memset((void *)ADDR(bits), 0, 256);
    MEM32(0xB90020) = bits;
    MEM32(mesh) = ib;
    MEM32(mesh + 8) = (uint32_t)nidx;
    MEM32(mesh + 0x44) = scene;
    MEM8(mesh + 0x48) = 2;
    MEM32(scene + 0x188) = pool;
    MEM32(scene + 0x190) = rec;
    MEM32(scene + 0x1E4) = v16;
    prime();
    g_esp = 0x50000u; MEM32(g_esp) = 0xDEAD0000u;
    g_ecx = self;
    MEM32(g_esp + 4) = mesh;
    MEM32(g_esp + 8) = box;
    vas[0] = self; ns[0] = 0x400;
    vas[1] = rec; ns[1] = 0x34u * 8u;
    vas[2] = box; ns[2] = 128;
    check(sub_004013C5, sub_004013C5__lifted, name, vas, ns, 3);
}

int main(void) {
    void *page;
    static const uint8_t eps[8] = {0,0,0,0,0,0,0x80,0x3e};
    int i;
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x10000u), 0x80000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x670000u), 0x3000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap const"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0xB90000u), 0x1000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap bits"); return 2; }
    memcpy((void *)ADDR(0x67A210), eps, 8);
    stf(0x681714, -0.4f);

    check_face(0, "face-empty");
    put_v(0x23000u, 0, 0, 0, 0);
    put_v(0x23000u, 1, 1, 0, 0);
    put_v(0x23000u, 2, 0, 1, 0);
    put_tri(0x22000u, 0x20, 0, 0, 1, 2);
    check_face(1, "face-unit");
    put_v(0x23000u, 0, 0, 0, 0);
    put_v(0x23000u, 1, 0, 0, 0);
    put_v(0x23000u, 2, 1, 0, 0);
    check_face(1, "face-degenerate");
    put_v(0x23000u, 0, -2, -3, -4);
    put_v(0x23000u, 1, 5, -1, 0.5f);
    put_v(0x23000u, 2, 0.25f, 8, -6);
    check_face(1, "face-neg");
    put_v(0x23000u, 0, 1e-40f, 0, 0);
    put_v(0x23000u, 1, 1e20f, -1e20f, 1e-20f);
    put_v(0x23000u, 2, -0.0f, 3, 4);
    check_face(1, "face-huge");
    {
        float nan;
        uint32_t bits = 0x7fc00000u;
        memcpy(&nan, &bits, 4);
        put_v(0x23000u, 0, nan, 1, 2);
        put_v(0x23000u, 1, 0, nan, 4);
        put_v(0x23000u, 2, 1,0f, 2, 3);
        check_face(1, "face-nan");
    }
    for (i = 0; i < 3; i++) {
        put_v(0x23000u, i, (float)(i + 1), (float)(i - 2), 0.5f * (float)i);
        put_tri(0x22000u, 0x20, i, (uint16_t)i, (uint16_t)((i + 1) % 3), (uint16_t)((i + 2) % 3));
    }
    check_face(3, "face-three");
    for (i = 0; i < 8; i++) {
        uint32_t u = rnd();
        float x, y, z;
        memcpy(&x, &u, 4); u = rnd(); memcpy(&y, &u, 4); u = rnd(); memcpy(&z, &u, 4);
        /* Keep exponents in a finite range so sqrt stays on the lifted fast path. */
        x = (float)((int)(u & 255) - 128) * 0.25f;
        y = (float)((int)((u >> 8) & 255) - 128) * 0.5f;
        z = (float)((int)((u >> 16) & 255) - 40);
        put_v(0x23000u, i % 5, x, y, z);
        put_tri(0x22000u, 0x20, i, (uint16_t)(i % 5), (uint16_t)((i + 1) % 5), (uint16_t)((i + 2) % 5));
    }
    check_face(8, "face-rand");

    /* Cull: no indices. */
    stf(0x32000u + 0xEC, 0, );
    check_cull(0, "cull-empty");
    return failures ? 1 : 0;
}
"""

# The harness above has a syntax error I will not ship. Built below in write_harness.


def extract(text, name, rename=False):
    token = f"void {name}(void) {{".encode()
    start = text.find(token)
    if start < 0:
        raise SystemExit(f"missing {name}")
    depth = 0
    for index in range(start, len(text)):
        byte = text[index]
        if byte == ord("{"):
            depth += 1
        elif byte == ord("}"):
            depth -= 1
            if depth == 0:
                body = text[start:index + 1]
                if rename:
                    body = body.replace(
                        f"void {name}(void)".encode(),
                        f"void {name}__lifted(void)".encode(), 1)
                return body
    raise SystemExit(f"unclosed {name}")


def write_harness(path):
    path.write_text(HARNESS_OK, encoding="utf-8")


HARNESS_OK = r"""
#include "recomp_types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>

uint16_t g_fpu_sw, g_fpu_tw;
unsigned g_fpu_top_bias;
uint8_t g_fpu_irregular;

extern void sub_005ED520(void);
extern void sub_005ED520__lifted(void);
void cryo_light_faces(void) {} void cryo_face_normals(void) {}     /* the newer versions, not in this test */
extern void sub_004013C5(void);
extern void sub_004013C5__lifted(void);

void sub_00403ED6(void) { g_eax = 0; g_esp += 8; }
void sub_004065FA(void) { g_eax = 1; g_esp += 20; }
void sub_004078B5(void) {
    uint32_t arg = MEM32(g_esp + 4);
    uint32_t obj = g_ecx;
    uint32_t n = MEM32(obj);
    if (n < 32u) MEM32(obj + 4u + n * 4u) = MEM32(arg);
    MEM32(obj) = n + 1u;
    g_eax = n + 1u;
    g_esp += 8;
}
void sub_006267DF(void) { /* _matherr stub: both sides share it; NaN sqrt delegates here. */ }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) {
    (void)site; (void)va; return 0;
}
void void_log(const char *fmt, ...) { (void)fmt; }

uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);

static uint32_t rng = 0xC0FFEEU;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static int failures;

typedef struct {
    uint32_t gpr[8];
    uint32_t flag[4];
    uint32_t back;
    int fp_sp, fp_top, cmp;
    uint16_t cw;
    double st[8];
    int64_t sti[8];
} Snap;

static void save(Snap *s) {
    memset(s, 0, sizeof *s);
    s->gpr[0]=g_eax; s->gpr[1]=g_ecx; s->gpr[2]=g_edx; s->gpr[3]=g_ebx;
    s->gpr[4]=g_esp; s->gpr[5]=g_esi; s->gpr[6]=g_edi; s->gpr[7]=g_ebp;
    s->flag[0]=g_flag_k; s->flag[1]=g_flag_a; s->flag[2]=g_flag_b; s->flag[3]=g_flag_cf;
    s->back=g_backedges; s->fp_sp=g_fp_sp; s->fp_top=g_fp_top; s->cmp=void_fpu_cmp; s->cw=g_fpu_cw;
    memcpy(s->st, &g_st[0], sizeof s->st);
    memcpy(s->sti, &g_st_i64[0], sizeof s->sti);
}
static void restore(const Snap *s) {
    g_eax=s->gpr[0]; g_ecx=s->gpr[1]; g_edx=s->gpr[2]; g_ebx=s->gpr[3];
    g_esp=s->gpr[4]; g_esi=s->gpr[5]; g_edi=s->gpr[6]; g_ebp=s->gpr[7];
    g_flag_k=s->flag[0]; g_flag_a=s->flag[1]; g_flag_b=s->flag[2]; g_flag_cf=s->flag[3];
    g_backedges=s->back; g_fp_sp=s->fp_sp; g_fp_top=s->fp_top; void_fpu_cmp=s->cmp; g_fpu_cw=s->cw;
    memcpy(&g_st[0], s->st, sizeof s->st);
    memcpy(&g_st_i64[0], s->sti, sizeof s->sti);
}
static void prime(void) {
    memset(g_st_win, 0, sizeof g_st_win);
    memset(g_st_i64_win, 0, sizeof g_st_i64_win);
    g_fp_sp = 128; g_fp_top = 2;
    g_st[0] = 1.25; g_st[1] = -4.5;
    g_st_i64[0] = 0x1111; g_st_i64[1] = 0x2222;
    g_fpu_cw = 0x027F;
    g_eax=0xA1A1A1A1u; g_ecx=0xC1C1C1C1u; g_edx=0xD1D2D3D4u;
    g_ebx=0xB1B1B1B1u; g_esi=0x51515151u; g_edi=0xE1E1E1E1u; g_ebp=0xEBEBEBEBu;
    g_esp=0x50000u; g_backedges=50;
    g_flag_k=3; g_flag_a=9; g_flag_b=8; g_flag_cf=1;
    memset(g_mm, 0x5a, sizeof g_mm);
    void_fpu_cmp = 7;
    MEM32(g_esp) = 0xDEAD0000u;
}
static void stf(uint32_t va, float f) { uint32_t u; memcpy(&u,&f,4); MEM32(va)=u; }

static void fail(const char *name, const char *why, const Snap *a, const Snap *b) {
    fprintf(stderr, "FAIL %s (%s)\n  lift eax=%08x ecx=%08x edx=%08x esp=%08x ebx=%08x esi=%08x edi=%08x ebp=%08x fl=%u/%08x/%08x/cf=%u back=%u top=%d cmp=%d\n  nat  eax=%08x ecx=%08x edx=%08x esp=%08x ebx=%08x esi=%08x edi=%08x ebp=%08x fl=%u/%08x/%08x/cf=%u back=%u top=%d cmp=%d\n",
        name, why,
        a->gpr[0], a->gpr[1], a->gpr[2], a->gpr[4], a->gpr[3], a->gpr[5], a->gpr[6], a->gpr[7], a->flag[0], a->flag[1], a->flag[2], a->flag[3], a->back, a->fp_top, a->cmp,
        b->gpr[0], b->gpr[1], b->gpr[2], b->gpr[4], b->gpr[3], b->gpr[5], b->gpr[6], b->gpr[7], b->flag[0], b->flag[1], b->flag[2], b->flag[3], b->back, b->fp_top, b->cmp);
    failures++;
}

static void check(void (*nat)(void), void (*lift)(void), const char *name,
                  uint32_t *vas, uint32_t *ns, int nreg) {
    Snap in, a, b;
    uint8_t *pre[8], *mid[8];
    uint8_t args[32], stack[0x100], stack_l[0x100];
    const char *why = NULL;
    int i;
    memcpy(args, (void *)ADDR(g_esp), 32);
    memcpy(stack, (void *)ADDR(g_esp - 0x100), 0x100);
    for (i = 0; i < nreg; i++) {
        pre[i] = malloc(ns[i]); mid[i] = malloc(ns[i]);
        memcpy(pre[i], (void *)ADDR(vas[i]), ns[i]);
    }
    save(&in);
    lift();
    save(&a);
    for (i = 0; i < nreg; i++) memcpy(mid[i], (void *)ADDR(vas[i]), ns[i]);
    memcpy(stack_l, (void *)ADDR(in.gpr[4] - 0x100), 0x100);
    restore(&in);
    memcpy((void *)ADDR(g_esp), args, 32);
    memcpy((void *)ADDR(g_esp - 0x100), stack, 0x100);
    for (i = 0; i < nreg; i++) memcpy((void *)ADDR(vas[i]), pre[i], ns[i]);
    nat();
    save(&b);
    if (memcmp(a.gpr, b.gpr, sizeof a.gpr)) why = "gpr";
    else if (memcmp(a.flag, b.flag, sizeof a.flag)) why = "flags";
    else if (a.back != b.back) why = "backedges";
    else if (a.fp_sp != b.fp_sp || a.fp_top != b.fp_top || a.cmp != b.cmp || a.cw != b.cw) why = "x87ctl";
    else if (memcmp(a.st, b.st, sizeof a.st) || memcmp(a.sti, b.sti, sizeof a.sti)) why = "x87";
    if (!why && memcmp(stack_l, (void *)ADDR(in.gpr[4] - 0x100), 0x100) != 0) why = "stack";
    for (i = 0; i < nreg && !why; i++) {
        if (memcmp(mid[i], (void *)ADDR(vas[i]), ns[i]) != 0) {
            uint32_t k;
            why = "mem";
            fprintf(stderr, "  region %08x\n", vas[i]);
            for (k = 0; k < ns[i] && k < 96; k += 4) {
                uint32_t lv, nv;
                memcpy(&lv, mid[i] + k, 4);
                memcpy(&nv, (void *)ADDR(vas[i] + k), 4);
                if (lv != nv) fprintf(stderr, "    +%u lift %08x nat %08x\n", k, lv, nv);
            }
        }
    }
    if (why) {
        if (!strcmp(why, "stack")) {
            uint32_t k;
            for (k = 0; k < 0x100; k += 4) {
                uint32_t lv, nv;
                memcpy(&lv, stack_l + k, 4);
                memcpy(&nv, (void *)ADDR(in.gpr[4] - 0x100 + k), 4);
                if (lv != nv) fprintf(stderr, "  stk -%u lift %08x nat %08x\n", 0x100 - k, lv, nv);
            }
        }
        if (!strcmp(why, "x87")) {
            int s;
            for (s = 0; s < 8; s++) if (a.st[s] != b.st[s] || a.sti[s] != b.sti[s])
                fprintf(stderr, "  st%d lift %a/%llx nat %a/%llx\n", s, a.st[s], (unsigned long long)a.sti[s], b.st[s], (unsigned long long)b.sti[s]);
        }
        fail(name, why, &a, &b);
    }
    for (i = 0; i < nreg; i++) { free(pre[i]); free(mid[i]); }
}

static void put_tri(uint32_t idx, int n, uint16_t a, uint16_t b, uint16_t c) {
    MEM16(idx + (uint32_t)n * 0x20u) = a;
    MEM16(idx + (uint32_t)n * 0x20u + 2u) = b;
    MEM16(idx + (uint32_t)n * 0x20u + 4u) = c;
}
static void put_v(uint32_t base, int i, float x, float y, float z) {
    stf(base + (uint32_t)i * 12u, x);
    stf(base + (uint32_t)i * 12u + 4u, y);
    stf(base + (uint32_t)i * 12u + 8u, z);
}

static void check_face(int ntri, const char *name) {
    const uint32_t mesh = 0x21000u, ib = 0x22000u, vb = 0x23000u, out = 0x24000u;
    uint32_t vas[2], ns[2];
    memset((void *)ADDR(mesh), 0, 0x300);
    MEM32(mesh + 0xE4) = (uint32_t)ntri;
    MEM32(mesh + 0x274) = ib;
    MEM32(mesh + 0x2A4) = vb;
    prime();
    MEM32(g_esp + 4) = mesh;
    MEM32(g_esp + 8) = out;
    vas[0] = out; ns[0] = (uint32_t)(ntri * 12 + 16);
    vas[1] = mesh; ns[1] = 0x300;
    check(sub_005ED520, sub_005ED520__lifted, name, vas, ns, 2);
}

static void check_cull(int nidx, const char *name) {
    const uint32_t self = 0x30000u, mesh = 0x31000u, scene = 0x32000u;
    const uint32_t rec = 0x33000u, ib = 0x34000u, pool = 0x35000u, v16 = 0x36000u;
    const uint32_t box = 0x37000u, bits = 0x40000u;
    uint32_t vas[1], ns[1];
    MEM32(0xB90020) = bits;
    test_mesh_va = mesh; test_self_va = self;
    MEM32(box) = 0; MEM32(box + 4u) = 2; MEM32(box + 8u) = 0x38000u;
    memset((void *)ADDR(0x38000u), 0xCD, 0x2000u);
    MEM32(mesh) = ib;
    MEM32(mesh + 8) = (uint32_t)nidx;
    MEM32(mesh + 0x44) = scene;
    MEM8(mesh + 0x48) = 2;
    MEM32(scene + 0x188) = pool;
    MEM32(scene + 0x190) = rec;
    MEM32(scene + 0x1E4) = v16;
    prime();
    g_ecx = self;
    MEM32(g_esp + 4) = mesh;
    MEM32(g_esp + 8) = box;
    vas[0] = self; ns[0] = 0x11000u;
    check(sub_004013C5, sub_004013C5__lifted, name, vas, ns, 1);
    if (callback_ecx_bad) { fprintf(stderr, "FAIL %s (callback register mismatch=%08x)\n", name, callback_ecx_bad); failures++; }
}

int main(void) {
    void *page;
    static const uint8_t eps[8] = {0,0,0,0,0,0,0x80,0x3e};
    int i;
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x10000u), 0x80000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x670000u), 0x20000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap const"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0xB90000u), 0x1000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap bits"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x6C3000u), 0x2000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap c"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x8861000u), 0x2000u,
                PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap bss"); return 2; }
    MEM32(0x88613D4u) = 0;
    memcpy((void *)ADDR(0x67A210), eps, 8);
    stf(0x681714, -0.4f);
    memset((void *)ADDR(0x21000u), 0, 0x18000u);

    check_face(0, "face-empty");
    put_v(0x23000u, 0, 0, 0, 0);
    put_v(0x23000u, 1, 1, 0, 0);
    put_v(0x23000u, 2, 0, 1, 0);
    put_tri(0x22000u, 0, 0, 1, 2);
    check_face(1, "face-unit");
    put_v(0x23000u, 0, 0, 0, 0);
    put_v(0x23000u, 1, 0, 0, 0);
    put_v(0x23000u, 2, 1.f, 0, 0);
    check_face(1, "face-degenerate");
    put_v(0x23000u, 0, -2, -3, -4);
    put_v(0x23000u, 1, 5, -1, 0.5f);
    put_v(0x23000u, 2, 0.25f, 8, -6);
    check_face(1, "face-neg");
    put_v(0x23000u, 0, 1e-40f, 0, 0);
    put_v(0x23000u, 1, 1e20f, -1e20f, 1e-20f);
    put_v(0x23000u, 2, -0.0f, 3, 4);
    check_face(1, "face-huge");
    {
        float nan;
        uint32_t bits = 0x7fc00000u;
        memcpy(&nan, &bits, 4);
        put_v(0x23000u, 0, nan, 1, 2);
        put_v(0x23000u, 1, 0, nan, 4);
        put_v(0x23000u, 2, 1.0f, 2, 3);
        check_face(1, "face-nan");
    }
    for (i = 0; i < 3; i++) {
        put_v(0x23000u, i, (float)(i + 1), (float)(i - 2), 0.5f * (float)i);
        put_tri(0x22000u, i, (uint16_t)i, (uint16_t)((i + 1) % 3), (uint16_t)((i + 2) % 3));
    }
    check_face(3, "face-three");
    for (i = 0; i < 8; i++) {
        uint32_t u = rnd();
        float x = (float)((int)(u & 255) - 128) * 0.25f;
        float y = (float)((int)((u >> 8) & 255) - 128) * 0.5f;
        float z = (float)((int)((u >> 16) & 255) - 40);
        put_v(0x23000u, i % 5, x, y, z);
        put_tri(0x22000u, i, (uint16_t)(i % 5), (uint16_t)((i + 1) % 5), (uint16_t)((i + 2) % 5));
    }
    check_face(8, "face-rand");

    memset((void *)ADDR(0x30000u), 0, 0x12000u);
    stf(0x32000u + 0xEC, 1.f);
    stf(0x32000u + 0xF0, 2.f);
    stf(0x32000u + 0xF4, 3.f);
    check_cull(0, "cull-empty");

    /* One index, bit already set: loop control only. */
    memset((void *)ADDR(0x30000u), 0, 0x12000u);
    stf(0x32000u + 0xEC, 0.f);
    stf(0x32000u + 0xF0, 0.f);
    stf(0x32000u + 0xF4, 0.f);
    MEM16(0x34000u) = 3;
    MEM32(0x40000u + 0) = 1u << 3;
    check_cull(1, "cull-bitset");

    /* Distance reject: camera at origin, vertex far, radius 0. */
    memset((void *)ADDR(0x30000u), 0, 0x12000u);
    stf(0x32000u + 0xEC, 0.f);
    stf(0x32000u + 0xF0, 0.f);
    stf(0x32000u + 0xF4, 0.f);
    MEM16(0x34000u) = 0;
    stf(0x36000u + 0, 10.f);
    stf(0x36000u + 4, 0.f);
    stf(0x36000u + 8, 0.f);
    stf(0x36000u + 12, 0.f);
    MEM32(0x30000u + 0x2E8) = 0;
    MEM32(0x30000u + 0x2EC) = 0;
    MEM32(0x33000u + 0x24) = 0;
    stf(0x30000u + 0x314, 0.f);
    stf(0x30000u + 0x318, 0.f);
    stf(0x30000u + 0x31C, 0.f);
    stf(0x30000u + 0x310, 0.f);
    check_cull(1, "cull-far");

    /* Accept: vertex at camera, radius 1, flags clear, one pool corner. */
    memset((void *)ADDR(0x30000u), 0, 0x12000u);
    stf(0x32000u + 0xEC, 0.f);
    stf(0x32000u + 0xF0, 0.f);
    stf(0x32000u + 0xF4, 0.f);
    MEM16(0x34000u) = 1;
    stf(0x36010u + 0, 0.f);
    stf(0x36010u + 4, 0.f);
    stf(0x36010u + 8, 0.f);
    stf(0x36010u + 12, 1.f);
    MEM32(0x33000u + 0x34 + 0x24) = 0;
    stf(0x33000u + 0x34 + 0x18, 0.f);
    stf(0x33000u + 0x34 + 0x1C, 1.f);
    stf(0x33000u + 0x34 + 0x20, 0.f);
    stf(0x30000u + 0x310, 0.f);
    stf(0x30000u + 0x314, 0.f);
    stf(0x30000u + 0x318, 0.f);
    stf(0x30000u + 0x31C, 0.f);
    put_v(0x35000u, 0, 1.f, 0.f, 0.f);
    check_cull(1, "cull-hit");

    /* NaN camera component, still must match the lifted compares. */
    memset((void *)ADDR(0x30000u), 0, 0x12000u);
    {
        float nan; uint32_t bits = 0x7fc00000u; memcpy(&nan, &bits, 4);
        stf(0x32000u + 0xEC, nan);
        stf(0x32000u + 0xF0, 0.f);
        stf(0x32000u + 0xF4, 1.f);
        stf(0x30000u + 0x314, nan);
        stf(0x30000u + 0x318, 0.f);
        stf(0x30000u + 0x31C, 0.f);
    }
    MEM16(0x34000u) = 0;
    stf(0x36000u + 12, 5.f);
    check_cull(1, "cull-nan");

    if (failures) fprintf(stderr, "%d failures\n", failures);
    else printf("PASS native x87 diff\n");
    return failures ? 1 : 0;
}
"""


def main():
    scratch = ROOT / "build" / "native_diff_x87"
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT / "android/runtime/recomp_types.h").read_text(encoding="utf-8")
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    if header.count(guard) != 1:
        raise SystemExit("runtime platform guard changed")
    (scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC scalar backend test. */"), encoding="utf-8")
    fn68 = (ROOT / "generated/cryostasis/functions_0068.c").read_bytes()
    fn70 = (ROOT / "generated/cryostasis/functions_0070.c").read_bytes()
    fn62 = (ROOT / "generated/cryostasis/functions_0062.c").read_bytes()
    fn65 = (ROOT / "generated/cryostasis/functions_0065.c").read_bytes()
    fn01 = (ROOT / "generated/cryostasis/functions_0001.c").read_bytes()
    fn14 = (ROOT / "generated/cryostasis/functions_0014.c").read_bytes()
    parts = [b'#include <stdio.h>\n#include <stdlib.h>\n#include "recomp_types.h"\n',
             b"void sub_006267DF(void);\nvoid sub_00403ED6(void);\nvoid sub_004065FA(void);\nvoid sub_004078B5(void);\n"]
    for name in ("sub_00614555", "sub_0061456C", "sub_006144F7", "sub_006145C8"):
        parts.append(extract(fn70, name))
    parts.append(extract(fn68, "sub_0060E04D"))
    parts.append(extract(fn68, "sub_0060E030"))
    parts.append(extract(fn14, "sub_004049E9"))
    parts.append(extract(fn65, "sub_005ED520", rename=True))
    parts.append(extract(fn01, "sub_004013C5", rename=True))
    (scratch / "lifted_x87.c").write_bytes(b"\n".join(parts) + b"\n")
    harness = HARNESS_OK
    harness = harness.replace(
        "    g_fp_sp = 128; g_fp_top = 2;\n",
        "    g_fp_sp = 128; g_fp_top = 2;\n"
        "    g_fpu_top_bias = 0; g_fpu_tw = 0x0FFF; g_fpu_irregular = 0;\n", 1)
    harness = harness.replace(
        "    int fp_sp, fp_top, cmp;\n    uint16_t cw;",
        "    int fp_sp, fp_top, cmp;\n    uint16_t cw, sw, tw; unsigned top_bias; uint8_t irregular, c1;", 1)
    harness = harness.replace(
        "s->cmp=void_fpu_cmp; s->cw=g_fpu_cw;",
        "s->cmp=void_fpu_cmp; s->cw=g_fpu_cw; s->sw=lift32_status(); s->tw=lift32_tw();\n"
        "    s->top_bias=g_fpu_top_bias; s->irregular=g_fpu_irregular; s->c1=g_fpu_c1;", 1)
    harness = harness.replace(
        "void_fpu_cmp=s->cmp; g_fpu_cw=s->cw;",
        "void_fpu_cmp=s->cmp; g_fpu_cw=s->cw; g_fpu_sw=s->sw; g_fpu_tw=s->tw;\n"
        "    g_fpu_top_bias=s->top_bias; g_fpu_irregular=s->irregular; g_fpu_c1=s->c1;", 1)
    harness = harness.replace(
        "a.fp_sp != b.fp_sp || a.fp_top != b.fp_top || a.cmp != b.cmp || a.cw != b.cw",
        "a.fp_sp != b.fp_sp || a.fp_top != b.fp_top || a.cmp != b.cmp || a.cw != b.cw ||\n"
        "        a.sw != b.sw || a.tw != b.tw || a.top_bias != b.top_bias ||\n"
        "        a.irregular != b.irregular || a.c1 != b.c1", 1)
    harness = harness.replace(
        "g_fpu_top_bias = 0; g_fpu_tw = 0x0FFF; g_fpu_irregular = 0;",
        "g_fpu_top_bias = 0; g_fpu_tw = 0x0FFF; g_fpu_irregular = 0; g_fpu_sw = 0; g_fpu_c1 = 0;", 1)
    harness = harness.replace(
        '    else if (memcmp(a.st, b.st, sizeof a.st) || memcmp(a.sti, b.sti, sizeof a.sti)) why = "x87";',
        '    else { int s, active = a.fp_top < 0 ? 0 : (a.fp_top > 8 ? 8 : a.fp_top);\n'
        '        for (s = 0; s < active; ++s) if (a.st[s] != b.st[s] || a.sti[s] != b.sti[s]) { why = "x87"; break; }\n'
        '    }', 1)
    harness = harness.replace(
        "static int failures;\n\ntypedef struct {",
        "static int failures;\n"
        "uint32_t test_mesh_va, test_self_va, filter_result, quad_fail_call, shrink_to_count;\n"
        "int shrink_on_quad;\n"
        "unsigned filter_calls, quad_calls, container_grows, callback_ecx_bad;\n\n"
        "typedef struct {", 1)
    harness = harness.replace(
        "void sub_00403ED6(void) { g_eax = 0; g_esp += 8; }\n"
        "void sub_004065FA(void) { g_eax = 1; g_esp += 20; }\n"
        "void sub_004078B5(void) {\n"
        "    uint32_t arg = MEM32(g_esp + 4);\n"
        "    uint32_t obj = g_ecx;\n"
        "    uint32_t n = MEM32(obj);\n"
        "    if (n < 32u) MEM32(obj + 4u + n * 4u) = MEM32(arg);\n"
        "    MEM32(obj) = n + 1u;\n"
        "    g_eax = n + 1u;\n"
        "    g_esp += 8;\n"
        "}",
        "extern uint32_t test_mesh_va, test_self_va, filter_result, quad_fail_call, shrink_to_count;\n"
        "extern unsigned callback_ecx_bad;\n"
        "extern int shrink_on_quad;\n"
        "extern unsigned filter_calls, quad_calls, container_grows;\n"
        "void sub_00403ED6(void) {\n"
        "    ++filter_calls; g_eax = filter_result;\n"
        "    uint32_t expected = (filter_calls == 1 && MEM32(test_self_va + 0x34Cu) != 0)\n"
        "        ? MEM32(test_self_va + 0x34Cu) : MEM32(test_self_va + 0x354u);\n"
        "    if (g_ecx != expected || g_esi != test_mesh_va || g_edi != test_self_va\n"
        "        || g_ebp != MEM32(test_mesh_va + 0x44u)\n"
        "        || (g_ebx & 0xFFu) != ((filter_calls == 1 || filter_result == 0) ? 1u : 0u)) ++callback_ecx_bad;\n"
        "    g_ecx = 0xC1C1C1C1u; g_edx = 0xD2D2D2D2u; g_esp += 8;\n"
        "}\n"
        "void sub_004065FA(void) {\n"
        "    unsigned call = ++quad_calls;\n"
        "    uint32_t expected = (call == 1 && MEM32(test_self_va + 0x34Cu) != 0)\n"
        "        ? MEM32(test_self_va + 0x34Cu) : MEM32(test_self_va + 0x354u);\n"
        "    { volatile uint32_t probe = MEM32(g_ecx); (void)probe; }\n"
        "    if (g_ecx != expected || g_esi != 0x33000u + g_ebx * 0x34u\n"
        "        || g_edi != test_self_va || g_ebp != MEM32(g_esi + 0x24u)) ++callback_ecx_bad;\n"
        "    if (shrink_on_quad && call == 1) MEM32(test_mesh_va + 8u) = shrink_to_count;\n"
        "    g_eax = (quad_fail_call == call) ? 0u : 1u;\n"
        "    g_ecx = 0xC3C3C3C3u; g_edx = 0xD4D4D4D4u; g_esp += 20;\n"
        "}\n"
        "void sub_004078B5(void) {\n"
        "    uint32_t arg = MEM32(g_esp + 4), obj = g_ecx;\n"
        "    uint32_t data = MEM32(obj), cap = MEM32(obj + 4u), n = MEM32(obj + 8u);\n"
        "    if (g_esi != 0x33000u + g_ebx * 0x34u || g_edi != test_self_va\n"
        "        || g_ebp != MEM32(g_esi + 0x24u)) ++callback_ecx_bad;\n"
        "    if (n >= cap) {\n"
        "        uint32_t grown = 0x39000u + container_grows++ * 0x100u;\n"
        "        memcpy((void *)ADDR(grown), (void *)ADDR(data), n * 2u);\n"
        "        data = grown; cap = cap ? cap + 4u : 4u;\n"
        "        MEM32(obj) = data; MEM32(obj + 4u) = cap;\n"
        "    }\n"
        "    MEM16(data + n * 2u) = MEM16(arg); MEM32(obj + 8u) = n + 1u;\n"
        "    g_eax = data + n * 2u; g_ecx = 0xC5C5C5C5u; g_edx = 0xD6D6D6D6u;\n"
        "    g_esp += 8;\n"
        "}", 1)
    harness = harness.replace(
        "    lift();\n    save(&a);",
        "    filter_calls = quad_calls = container_grows = callback_ecx_bad = 0;\n"
        "    lift();\n    save(&a);", 1)
    harness = harness.replace(
        "    nat();\n    save(&b);",
        "    filter_calls = quad_calls = container_grows = callback_ecx_bad = 0;\n"
        "    nat();\n    save(&b);", 1)
    harness = harness.replace(
        "    for (i = 0; i < nreg; i++) { free(pre[i]); free(mid[i]); }\n}\n",
        "    if (nreg == 1 && !strcmp(name, \"cull-container-growth\"))\n"
        "        benchmark_cull(nat, lift, &in, args, stack, pre[0]);\n"
        "    for (i = 0; i < nreg; i++) { free(pre[i]); free(mid[i]); }\n}\n", 1)
    harness = harness.replace(
        "static void check(void (*nat)(void),",
        "static void benchmark_cull(void (*nat)(void), void (*lift)(void), const Snap *in,\n"
        "                            const uint8_t *args, const uint8_t *stack, const uint8_t *pre);\n"
        "static void check(void (*nat)(void),", 1)
    harness = harness.replace(
        "int main(void) {",
        "static uint64_t host_tsc(void) { uint32_t lo, hi;\n"
        "    __asm__ volatile(\"lfence\\n\\trdtsc\" : \"=a\"(lo), \"=d\"(hi) :: \"memory\");\n"
        "    return ((uint64_t)hi << 32) | lo;\n"
        "}\n"
        "static void benchmark_cull(void (*nat)(void), void (*lift)(void), const Snap *in,\n"
        "                            const uint8_t *args, const uint8_t *stack, const uint8_t *pre) {\n"
        "    const unsigned reps = 1000; unsigned i; uint64_t start, nat_cycles, lift_cycles;\n"
        "    for (i = 0, start = __rdtsc(); i < reps; ++i) {\n"
        "        restore(in); memcpy((void *)ADDR(in->gpr[4]), args, 32);\n"
        "        memcpy((void *)ADDR(in->gpr[4] - 0x100u), stack, 0x100u);\n"
        "        memcpy((void *)ADDR(0x31008u), pre + 0x1008u, 4u);\n"
        "        memcpy((void *)ADDR(0x40000u), pre + 0x10000u, 256u);\n"
        "        memcpy((void *)ADDR(0x37000u), pre + 0x7000u, 12u);\n"
        "        memcpy((void *)ADDR(0x38000u), pre + 0x8000u, 0x2000u);\n"
        "        filter_calls = quad_calls = container_grows = 0; nat();\n"
        "    }\n"
        "    nat_cycles = __rdtsc() - start;\n"
        "    for (i = 0, start = __rdtsc(); i < reps; ++i) {\n"
        "        restore(in); memcpy((void *)ADDR(in->gpr[4]), args, 32);\n"
        "        memcpy((void *)ADDR(in->gpr[4] - 0x100u), stack, 0x100u);\n"
        "        memcpy((void *)ADDR(0x31008u), pre + 0x1008u, 4u);\n"
        "        memcpy((void *)ADDR(0x40000u), pre + 0x10000u, 256u);\n"
        "        memcpy((void *)ADDR(0x37000u), pre + 0x7000u, 12u);\n"
        "        memcpy((void *)ADDR(0x38000u), pre + 0x8000u, 0x2000u);\n"
        "        filter_calls = quad_calls = container_grows = 0; lift();\n"
        "    }\n"
        "    lift_cycles = __rdtsc() - start;\n"
        "    fprintf(stderr, \"BENCH cull-container-growth native=%llu lift=%llu cycles/call\\n\",\n"
        "        (unsigned long long)(nat_cycles / reps), (unsigned long long)(lift_cycles / reps));\n"
        "}\n"
        "int main(void) {", 1)
    harness = harness.replace(
        "int main(void) {",
        "static void cull_fixture(void) {\n"
        "    memset((void *)ADDR(0x30000u), 0, 0x12000u);\n"
        "    stf(0x320ECu, 0.f); stf(0x320F0u, 0.f); stf(0x320F4u, 0.f);\n"
        "    stf(0x300310u, 0.f); stf(0x300314u, 0.f);\n"
        "    stf(0x300318u, 0.f); stf(0x30031Cu, 0.f);\n"
        "    filter_result = quad_fail_call = shrink_to_count = 0; shrink_on_quad = 0;\n"
        "}\n"
        "static void cull_item(unsigned slot, uint16_t idx, uint32_t flags, float x, float radius) {\n"
        "    const uint32_t rec = 0x33000u + (uint32_t)idx * 0x34u;\n"
        "    MEM16(0x34000u + slot * 2u) = idx; MEM32(rec + 0x24u) = flags;\n"
        "    stf(0x36000u + (uint32_t)idx * 16u, x);\n"
        "    stf(0x36004u + (uint32_t)idx * 16u, 0.f);\n"
        "    stf(0x36008u + (uint32_t)idx * 16u, 0.f);\n"
        "    stf(0x3600Cu + (uint32_t)idx * 16u, radius);\n"
        "}\n"
        "int main(void) {", 1)
    harness = harness.replace(
        "    if (failures) fprintf(stderr, \"%d failures\\n\", failures);",
        "    /* Each randomized batch includes bit, flags, distance and cone rejects. */\n"
        "    filter_result = quad_fail_call = shrink_on_quad = 0;\n"
        "    for (i = 0; i < 16; ++i) {\n"
        "        static const uint32_t fl[] = {0, 2, 4, 0x700, 0x1000, 0x22};\n"
        "        int j; uint32_t r = rnd(); cull_fixture();\n"
        "        MEM32(0x3002ECu) = (r & 1u) ? 4u : 0u;\n"
        "        for (j = 0; j < 4; ++j) {\n"
        "            uint16_t idx = (uint16_t)j; cull_item((unsigned)j, idx, fl[(r >> (j * 3)) % 6u],\n"
        "                (r & (1u << j)) ? 0.f : 3.f, (r & (1u << (j + 8))) ? 4.f : 0.f);\n"
        "        }\n"
        "        if (r & 2u) MEM32(0x40000u) = 1u << ((r >> 4) & 3u);\n"
        "        check_cull(4, \"cull-random\");\n"
        "    }\n"
        "    /* Explicit flag-mask, required-flag and ordered cone rejections. */\n"
        "    cull_fixture(); cull_item(0, 0, 2u, 0.f, 1.f); check_cull(1, \"cull-mask\");\n"
        "    cull_fixture(); MEM32(0x3002ECu) = 4u; cull_item(0, 0, 0, 0.f, 1.f);\n"
        "    check_cull(1, \"cull-required-flag\");\n"
        "    cull_fixture(); cull_item(0, 0, 0x700u, 1.f, 2.f);\n"
        "    stf(0x33018u, 1.f); check_cull(1, \"cull-cone\");\n"
        "    /* The filter callbacks clobber caller-saved registers and can reject. */\n"
        "    cull_fixture(); cull_item(0, 0, 0x1000u, 0.f, 1.f);\n"
        "    MEM32(0x30034Cu) = 1u; MEM8(0x3106Au) = 1u; filter_result = 1u;\n"
        "    check_cull(1, \"cull-prefilter-first\"); filter_result = 0;\n"
        "    cull_fixture(); cull_item(0, 0, 0x1000u, 0.f, 1.f);\n"
        "    MEM32(0x300354u) = 1u; MEM8(0x31069u) = 1u; filter_result = 1u;\n"
        "    check_cull(1, \"cull-prefilter-second\"); filter_result = 0;\n"
        "    cull_fixture(); cull_item(0, 0, 0x1000u, 0.f, 1.f);\n"
        "    MEM32(0x30034Cu) = 1u; MEM32(0x300354u) = 1u;\n"
        "    MEM8(0x3106Au) = MEM8(0x31069u) = 1u; filter_result = 1u;\n"
        "    check_cull(1, \"cull-prefilter-reject-both\"); filter_result = 0;\n"
        "    /* Quad callbacks receive stack pointers; exercise both reject branches. */\n"
        "    cull_fixture(); cull_item(0, 0, 0x1000u, 0.f, 1.f);\n"
        "    MEM32(0x30034Cu) = 1u; MEM8(0x3106Au) = 1u; quad_fail_call = 1u;\n"
        "    check_cull(1, \"cull-quad-reject-first\"); quad_fail_call = 0;\n"
        "    cull_fixture(); cull_item(0, 0, 0x1000u, 0.f, 1.f);\n"
        "    MEM32(0x30034Cu) = 1u; MEM32(0x300354u) = 1u;\n"
        "    MEM8(0x3106Au) = MEM8(0x31069u) = 1u; quad_fail_call = 2u;\n"
        "    check_cull(1, \"cull-quad-reject-second\"); quad_fail_call = 0;\n"
        "    /* Five hits force one container growth in the guest callee. */\n"
        "    cull_fixture(); for (i = 0; i < 5; ++i) cull_item((unsigned)i, (uint16_t)i, 0x1000u, 0.f, 1.f);\n"
        "    check_cull(5, \"cull-container-growth\");\n"
        "    /* Callback shrinks [mesh+8]; the lifted backedge must stop after index 0. */\n"
        "    cull_fixture(); for (i = 0; i < 3; ++i) cull_item((unsigned)i, (uint16_t)i, 0x1000u, 0.f, 1.f);\n"
        "    MEM32(0x30034Cu) = 1u; MEM8(0x3106Au) = 1u;\n"
        "    shrink_on_quad = 1; shrink_to_count = 1;\n"
        "    check_cull(3, \"cull-count-mutated-by-callback\");\n"
        "    if (failures) fprintf(stderr, \"%d failures\\n\", failures);", 1)
    harness = harness.replace(
        "MEM32(box) = 0; MEM32(box + 4u) = 2; MEM32(box + 8u) = 0x38000u;",
        "MEM32(box) = 0x38000u; MEM32(box + 4u) = 4; MEM32(box + 8u) = 0;", 1)
    for bad, good in (("0x3002ECu", "0x302ECu"), ("0x30034Cu", "0x3034Cu"),
                      ("0x300354u", "0x30354u"), ("0x300310u", "0x30310u"),
                      ("0x300314u", "0x30314u"), ("0x300318u", "0x30318u"),
                      ("0x30031Cu", "0x3031Cu")):
        harness = harness.replace(bad, good)
    harness = harness.replace("MEM32(0x3034Cu) = 1u", "MEM32(0x3034Cu) = 0x3B000u")
    harness = harness.replace("MEM32(0x30354u) = 1u", "MEM32(0x30354u) = 0x3B100u")
    for debug in ('    fprintf(stderr, "RUN %s\\n", name);\n',
                  '    fprintf(stderr, "AFTER BASE CULLS\\n");\n',
                  'fprintf(stderr, "RND %d\\n", i); ',
                  'fprintf(stderr, "FIXTURE\\n");', 'fprintf(stderr, "CHECK\\n"); ',
                  'fprintf(stderr, "CF0\\n"); ', 'fprintf(stderr, "CF1\\n"); ',
                  'fprintf(stderr, "CF2\\n"); ', 'fprintf(stderr, "CF3\\n"); ',
                  'fprintf(stderr, "CF4\\n");\n'):
        harness = harness.replace(debug, "")
    harness = harness.replace("__rdtsc()", "host_tsc()")
    (scratch / "harness.c").write_text(harness, encoding="utf-8")
    # Silence the unused first draft if a reader diffs the script: HARNESS is not compiled.
    _ = HARNESS
    prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
    output = scratch / "native_diff_x87"
    command = [
        "gcc", "-std=gnu11", "-O2", "-fno-strict-aliasing", "-fwrapv",
        "-ffp-contract=off", "-fno-math-errno", "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE",
        "-Wno-attributes", "-Wno-unused-function", "-Wno-unused-variable",
        "-I" + linux_path(scratch),
        "-I" + linux_path(ROOT / "android/native"),
        "-I" + linux_path(ROOT / "android/runtime"),
        linux_path(scratch / "lifted_x87.c"),
        linux_path(scratch / "harness.c"),
        linux_path(ROOT / "android/native/native_rt.c"),
        linux_path(ROOT / "android/native/hot_x87.c"),
        "-lm", "-o", linux_path(output),
    ]
    subprocess.run(prefix + command, check=True)
    subprocess.run(prefix + ["env", "CRYO_NATIVE=004C8E20,0040B73A", linux_path(output)], check=True)
    clang = Path.home() / "AppData/Local/Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    if clang.is_file():
        obj = scratch / "hot_x87.o"
        cflags = [
            str(clang), "--target=aarch64-linux-android29", "-O2", "-fno-strict-aliasing", "-fwrapv",
            "-ffp-contract=off", "-fno-math-errno", "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE",
            "-DRECOMP_GUEST_STATE_SEPARATE", "-DRECOMP_CALL_DIAG", "-c",
            "-Iandroid/runtime", "-Iandroid/native",
            "-include", "android/runtime/guest_state_prefix.h",
            "-w", "android/native/hot_x87.c", "-o", str(obj),
        ]
        subprocess.run(cflags, check=True, cwd=str(ROOT))
        print("clang -c hot_x87.c ok")


if __name__ == "__main__":
    main()
