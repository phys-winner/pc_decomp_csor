"""Compare android/native/material_expr.c with the lifted sub_005B6C20 on random expressions.
CRYO_TEST_UNICORN=1 uses NDK clang and Unicorn on Windows, without the PC timing loop."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_host_runtime_test import linux_path
from run_native_diff_game_test import ROOT, extract

HARNESS = r"""
#include "recomp_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

void sub_005B6C20(void);
void sub_005B6C20__lifted(void);
uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw = 0x027F, g_fpu_sw, g_fpu_tw = 0x0FFF;
unsigned g_fpu_top_bias, g_fpu_fast_limit = 8;
uint8_t g_fpu_c1, g_fpu_irregular;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);
void void_log(const char *fmt, ...) { (void)fmt; }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) { (void)site; (void)va; abort(); }

/* The callees: the CRT ones on the x87 top, the engine ones on a stack float. */
#define ON_TOP(name, expr) void name(void) { double x = g_st[0]; g_st[0] = (expr); g_st_i64[0] = 0; g_edx = 0x55AA; g_esp += 4; }
ON_TOP(sub_0060E3B0, sin(x))
ON_TOP(sub_0060E280, cos(x))
ON_TOP(sub_0060E130, acos(x))
ON_TOP(sub_006117C0, tan(x))
ON_TOP(sub_0060E030, sqrt(x))
static double pop(void) { double v = g_st[0]; ++g_fp_sp; --g_fp_top; return v; }
static void push(double v) { --g_fp_sp; ++g_fp_top; g_st[0] = v; g_st_i64[0] = 0; }
void sub_0060E01A(void) { double y = pop(); double x = pop(); push(x * 0.5 + y); g_esp += 4; }
static float farg(int n) { float v; memcpy(&v, (void *)ADDR(g_esp + 4 + 4 * n), 4); return v; }
void sub_0060FF70(void) { double v; memcpy(&v, (void *)ADDR(g_esp + 4), 8); push(floor(v)); g_esp += 4; }
void sub_00404584(void) {
    float v, lo, hi;
    memcpy(&v, (void *)ADDR(MEM32(g_esp + 4)), 4); memcpy(&lo, (void *)ADDR(MEM32(g_esp + 8)), 4); memcpy(&hi, (void *)ADDR(MEM32(g_esp + 12)), 4);
    push(v < lo ? lo : v > hi ? hi : v); g_esp += 4;
}
void sub_0040706D(void) { push(farg(0) + 1.0); MEM32(0x877D2E0) ^= 0x100; g_esp += 4; }   /* moves the parameter block */
void sub_004078DD(void) { push(farg(0) + 2.0); g_esp += 4; }
void sub_00405538(void) { push(farg(0) + 3.0); g_esp += 4; }
void sub_0060EA60(void) { g_esp += 4; }
#define NEVER(name) void name(void) { fprintf(stderr, #name " called\n"); abort(); }
NEVER(sub_0040753B) NEVER(sub_0060EDE0) NEVER(sub_0060EA70) NEVER(sub_00405FEC) NEVER(sub_004064D3) NEVER(sub_0040689D) NEVER(sub_00404692)

static uint64_t seed = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)(seed >> 16); }
static uint32_t value(void) {
    static const uint32_t odd[] = { 0, 0x80000000u, 0x3F800000u, 0xBF800000u, 0x3F000000u, 0xBF000000u, 0x3EFFFFFFu, 0x7F800000u, 0xFF800000u,
        0x7FC00000u, 0xFFC12345u, 1u, 0x80000001u, 0x007FFFFFu, 0x7F7FFFFFu, 0x4F000000u, 0xCF000000u, 0x4EFFFFFFu, 0x4F800000u, 0x5F000000u };
    float f;
    uint32_t u, k = rnd() % 10;
    if (k < 2) return odd[rnd() % (sizeof odd / sizeof *odd)];
    if (k == 2) { u = rnd(); return (u & 0x7F800000u) == 0x7F800000u ? u | 0x00400000u : u; }
    f = k < 6 ? (float)(int)(rnd() % 4200) - 50.0f : ((int)rnd() / 2147483648.0f) * 8.0f;
    memcpy(&u, &f, 4);
    return u;
}
#define REGS 0x87E1998u
#define PARAM 0x100000u
#define EXPR 0x110000u
#define CODE 0x120000u
#define VALUE 0x130000u
#define SP 0x50000u
static uint32_t regs[2][4096], mem[2][64], out[2][16];
static int same(uint32_t a, uint32_t b) { return a == b || ((a & 0x7FFFFFFFu) > 0x7F800000u && (b & 0x7FFFFFFFu) > 0x7F800000u); }
static void start(int n, uint32_t v) {
    g_ebx = 0xB1; g_esi = 0x51; g_edi = 0xD1; g_ebp = 0xEB; g_backedges = 7;
    g_fp_sp = 128; g_fp_top = 2; g_st[0] = 1.5; g_st[1] = -2.5; g_esp = SP;
    MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = EXPR; MEM32(SP + 8) = VALUE + 0x40; MEM32(SP + 12) = v;
    MEM32(EXPR + 4) = (uint32_t)n; MEM32(EXPR + 0x1C) = CODE; MEM32(0x877D2E0) = PARAM;
}
int main(int argc, char **argv) {
    unsigned long rounds = strtoul(argv[1], 0, 10), nan = 0, ops = 0;
    uint8_t *m = mmap((void *)ADDR(0), 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
    double k = -1.0; float half = 0.5f, minus = -1.0f;
    static const uint32_t ta[7] = { 0x5B6CB9, 0x5B6CC0, 0x5B6D08, 0x5B6CC5, 0x5B6CE6, 0x5B6CD4, 0x5B6CED };
    static const uint32_t tb[7] = { 0x5B6D32, 0x5B6D39, 0x5B6D81, 0x5B6D3E, 0x5B6D5F, 0x5B6D4D, 0x5B6D66 };
    if (m != (void *)ADDR(0)) { perror("mmap"); return 2; }
    /* constants and jump tables of the image */
    FILE *image = fopen(argv[2], "rb");
    if (!image) { perror(argv[2]); return 2; }
    for (int i = 0; i < 2; ++i) {
        static const uint32_t at[2][2] = { { 0x5B71B8, 0x100 }, { 0x67A200, 0x100 } };
        if (fseek(image, at[i][0] - 0x400000, SEEK_SET) || fread((void *)ADDR(at[i][0]), 1, at[i][1], image) != at[i][1]) return 2;
    }
    fclose(image);
    if (memcmp((void *)ADDR(0x5B71B8), ta, 28) || memcmp((void *)ADDR(0x5B71D4), tb, 28) || memcmp((void *)ADDR(0x67A2F8), &k, 8) ||
        memcmp((void *)ADDR(0x67A25C), &half, 4) || memcmp((void *)ADDR(0x67A21C), &minus, 4)) { fprintf(stderr, "image constants differ\n"); return 2; }
    MEM32(0x6C32A0) = 0xBB40E64Eu;
    for (unsigned long r = 0; r < rounds; ++r) {
        int n = r % 1000 == 0 ? -(int)(r / 1000 % 3) - 1 : 1 + (int)(rnd() % 12), rare = r % 4 == 0;
        uint32_t v = r % 64 == 1 ? REGS + (rnd() % 16) * 4 : VALUE;
        MEM32(0x88633F4) = r % 16 != 0;
        MEM32(0x886101C) = r % 5 == 0 ? 0x0101u << (r % 3 * 8) : 0;
        for (int i = 0; i < 4096; ++i) if (r == 0 || i < 24) regs[0][i] = value();
        for (int i = 0; i < 64 * 4; ++i) MEM32(PARAM + 0x50 + i * 4) = value();
        for (int i = 0; i < n; ++i, ++ops) {
            static const uint8_t common[] = { 1, 1, 2, 3, 4, 4, 5, 6, 6, 7, 8, 9, 10, 21, 27, 28, 31, 31 };
            uint32_t code = rare ? rnd() % 40 : common[rnd() % sizeof common], op = CODE + i * 16;
            uint32_t to = rnd() % 5 == 0 ? 1 : rnd() % 9 == 0 ? rnd() & 0xFFFF : rnd() % 24;
            MEM32(op) = code | to << 16;
            uint32_t pair = 0;
            for (int s = 0; s < 32; s += 16) pair |= ((rnd() % 3 == 0) << 15 | (rnd() % 8) << 12 | (rnd() % 11 == 0 ? rnd() & 0xFFF : rnd() % 24)) << s;
            MEM32(op + 4) = pair;
            MEM32(op + 8) = value(); MEM32(op + 12) = value();
        }
        uint32_t first = value(), gpr[2][8], back[2];
        int fp[2][2];
        for (int pass = 0; pass < 2; ++pass) {
            memcpy((void *)ADDR(REGS), regs[0], sizeof regs[0]);
            MEM32(VALUE) = first;
            start(n, v);
            if (pass) sub_005B6C20(); else sub_005B6C20__lifted();
            uint32_t g[8] = { g_eax, g_ecx, g_esp, g_ebx, g_esi, g_edi, g_ebp, MEM32(0x877D2E0) };
            memcpy(gpr[pass], g, sizeof g);
            back[pass] = g_backedges; fp[pass][0] = g_fp_sp; fp[pass][1] = g_fp_top;
            memcpy(out[pass], (void *)ADDR(VALUE), sizeof out[0]);
            memcpy(regs[1 - 0], (void *)ADDR(REGS), sizeof regs[1]);
            if (!pass) { static uint32_t keep[4096]; memcpy(keep, regs[1], sizeof keep); memcpy((void *)ADDR(0x140000), keep, sizeof keep); }
        }
        const char *why = 0;
        if (memcmp(gpr[0], gpr[1], sizeof gpr[0])) why = "registers";
        if (back[0] != back[1]) why = "backedges";
        if (fp[0][0] != fp[1][0] || fp[0][1] != fp[1][1] || g_st[0] != 1.5 || g_st[1] != -2.5) why = "x87 stack";
        for (int i = 0; i < 16; ++i) { if (!same(out[0][i], out[1][i])) why = "value"; else nan += out[0][i] != out[1][i]; }
        for (int i = 0; i < 4096; ++i) { uint32_t l = MEM32(0x140000 + i * 4); if (!same(l, regs[1][i])) why = "register file"; else nan += l != regs[1][i]; }
        if (why) {
            fprintf(stderr, "round %lu n=%d: %s\n", r, n, why);
            for (int i = 0; i < 8; ++i) fprintf(stderr, "  %08x %08x\n", gpr[0][i], gpr[1][i]);
            for (int i = 0; i < n; ++i) fprintf(stderr, "  op %08x %08x %08x %08x\n", MEM32(CODE + i * 16), MEM32(CODE + i * 16 + 4), MEM32(CODE + i * 16 + 8), MEM32(CODE + i * 16 + 12));
            fprintf(stderr, "  value lift %08x native %08x\n", out[0][0], out[1][0]);
            for (int i = 0; i < 4096; ++i) if (!same(MEM32(0x140000 + i * 4), regs[1][i])) fprintf(stderr, "  register %x lift %08x native %08x before %08x\n", i, MEM32(0x140000 + i * 4), regs[1][i], regs[0][i]);
            return 1;
        }
    }
    printf("material_expr: %lu expressions, %lu ops equal (%lu NaN payloads differ)\n", rounds, ops, nan);
#ifndef CRYO_TEST_UNICORN
    /* speed: plain arithmetic, the shape of the shipped materials */
    MEM32(0x88633F4) = 1;
    for (int i = 0; i < 8; ++i) {
        static const uint8_t code[8] = { 6, 4, 1, 31, 6, 5, 27, 4 };
        MEM32(CODE + i * 16) = code[i] | (uint32_t)(i == 7 ? 1 : 2 + i) << 16;
        MEM32(CODE + i * 16 + 4) = 0x10004000u + i * 3 + (i % 3 == 0 ? 0x3000u << 16 : 0);
        MEM32(CODE + i * 16 + 8) = MEM32(CODE + i * 16 + 12) = 0x3FA00000u;
    }
    for (int pass = 0; pass < 2; ++pass) {
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        for (int i = 0; i < 2000000; ++i) { g_esp = SP; start(8, VALUE); if (pass) sub_005B6C20(); else sub_005B6C20__lifted(); }
        clock_gettime(CLOCK_MONOTONIC, &b);
        printf("%s %.1f ns per op (PC)\n", pass ? "native" : "lifted", ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec)) / 16e6);
    }
#endif
    return 0;
}
"""


def main():
    unicorn = os.environ.get("CRYO_TEST_UNICORN") == "1"
    scratch = ROOT / "build" / "native_material_expr"
    if unicorn:
        scratch /= "unicorn"
    scratch.mkdir(parents=True, exist_ok=True)
    if unicorn:
        sdk = Path(os.environ.get("ANDROID_HOME") or os.environ.get("LOCALAPPDATA", "") + "/Android/Sdk")
        clang = sdk / "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
        compiler = [str(clang), "--target=aarch64-linux-android29", "-static", "-DCRYO_TEST_UNICORN"]
        runner = [sys.executable, str(ROOT / "tests/arm64_user.py")]
        path = str
    else:
        header = (ROOT / "android/runtime/recomp_types.h").read_text(encoding="utf-8")
        guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
        if header.count(guard) != 1:
            raise SystemExit("runtime platform guard changed")
        (scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC scalar backend test. */"), encoding="utf-8")
        runner = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
        compiler = runner + ["gcc"]
        path = linux_path
    generated = ROOT / "generated/cryostasis"
    body = extract((generated / "functions_0062.c").read_bytes(), "sub_005B6C20", rename=True)
    ftol = next(t for t in ((generated / f).read_bytes() for f in ("functions_0068.c", "functions_0067.c", "functions_0069.c")) if b"void sub_0060E4A0(void) {" in t)
    called = sorted(set(__import__("re").findall(rb"RECOMP_CALL\((sub_[0-9A-F]{8})\)", body)))
    parts = [b'#include <stdio.h>\n#include <stdlib.h>\n#include "recomp_types.h"\n', b"".join(b"void %s(void);\n" % n for n in called),
             extract(ftol, "sub_0060E4A0"), body]
    (scratch / "lifted.c").write_bytes(b"\n".join(parts) + b"\n")
    (scratch / "harness.c").write_text(HARNESS, encoding="utf-8")
    image = next(p for p in sorted((ROOT / "generated/input").glob("*")) if p.name.lower().startswith("cryostasis"))
    output = scratch / "test"
    subprocess.run(compiler + ["-std=gnu11", "-O2", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off", "-fno-math-errno",
                               "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE", "-w", "-I" + path(scratch),
                               "-I" + path(ROOT / "android/native"), "-I" + path(ROOT / "android/runtime"),
                               path(scratch / "lifted.c"), path(scratch / "harness.c"),
                               path(ROOT / "android/native/native_rt.c"), path(ROOT / "android/native/material_expr.c"),
                               "-lm", "-o", path(output)], check=True)
    subprocess.run(runner + [path(output), sys.argv[1] if len(sys.argv) > 1 else "300000", path(image)], check=True)


if __name__ == "__main__":
    main()
