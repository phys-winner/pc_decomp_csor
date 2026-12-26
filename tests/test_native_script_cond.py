"""Compare android/native/script_cond.c with the lifted sub_005AF100 on random conditions (PC, WSL gcc)."""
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

void sub_005AF100(void);
void sub_005AF100__lifted(void);
uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw = 0x027F, g_fpu_sw, g_fpu_tw = 0x0FFF;
unsigned g_fpu_top_bias;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);
void void_log(const char *fmt, ...) { (void)fmt; }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) { (void)site; (void)va; abort(); }

void sub_0060EA60(void) { g_esp += 4; }
static unsigned errors;
void sub_004045D4(void) { ++errors; g_esp += 4; }
#define NEVER(name) void name(void) { fprintf(stderr, #name " called\n"); abort(); }
NEVER(sub_00401DF2) NEVER(sub_004039E5) NEVER(sub_00407793) NEVER(sub_00407DAB) NEVER(sub_00409A9D) NEVER(sub_0040B244) NEVER(sub_0060E580) NEVER(sub_0060F8C3) NEVER(sub_006121DF)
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
#define OP 0x110000u
#define TEXT 0x880D9A4u
#define SP 0x50000u
static void start(void) {
    g_ebx = 0xB1; g_esi = 0x51; g_edi = 0xD1; g_ebp = 0xEB;
    g_fp_sp = 128; g_fp_top = 2; g_st[0] = 1.5; g_st[1] = -2.5; g_esp = SP;
    MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = OP; MEM32(0x877D2E0) = PARAM;
}
int main(int argc, char **argv) {
    unsigned long rounds = strtoul(argv[1], 0, 10), seen[24][2] = { { 0 } };
    uint8_t *m = mmap((void *)ADDR(0), 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
    if (m != (void *)ADDR(0)) { perror("mmap"); return 2; }
    FILE *image = fopen(argv[2], "rb");
    if (!image) { perror(argv[2]); return 2; }
    for (int i = 0; i < 2; ++i) {
        static const uint32_t at[2][2] = { { 0x5AF826, 0x100 }, { 0x67A200, 0x100 } };
        if (fseek(image, at[i][0] - 0x400000, SEEK_SET) || fread((void *)ADDR(at[i][0]), 1, at[i][1], image) != at[i][1]) return 2;
    }
    fclose(image);
    MEM32(0x6C32A0) = 0xBB40E64Eu;
    for (unsigned long r = 0; r < rounds; ++r) {
        static const uint32_t kinds[] = { 1, 1, 3, 4, 4, 5, 6, 8 };
        uint32_t code = 1 + rnd() % (r % 16 ? 8 : 20), what[2], g[2][9];
        if (r % 9 == 0) code = 11 + rnd() % 2;
        MEM32(0x88633F4) = r % 16 != 0;
        for (int i = 0; i < 24; ++i) MEM32(REGS + i * 4) = value();
        for (int i = 0; i < 16; ++i) MEM32(PARAM + 0x50 + i * 4) = value();
        for (int i = 0; i < 8; ++i) { MEM8(TEXT + i * 100) = "ab\x80\xff"[rnd() % 4]; MEM8(TEXT + i * 100 + 1) = "ab"[rnd() % 2]; MEM8(TEXT + i * 100 + 2 + rnd() % 2) = 0; }
        for (int i = 0; i < 2; ++i) what[i] = (rnd() % 50 == 0 ? rnd() % 12 - 2 : kinds[rnd() % (7 + !i)]) << 16 | (rnd() % 20 == 0 ? rnd() & 0xFFFF : rnd() % 8);
        for (int pass = 0; pass < 2; ++pass) {
            if (!pass) for (int i = 0; i < 12; ++i) MEM32(OP + i * 4) = value();
            MEM32(OP + 4) = code; MEM32(OP + 0x14) = what[0]; MEM32(OP + 0x18) = what[1]; MEM32(OP + 0x2C) = r % 100 == 0 ? 0x80 : 0x10;
            /* close operands for the 0.01 comparisons */
            if (r % 3 == 0 && !pass) { float f = (float)(int)(rnd() % 100), g; MEM32(REGS + (what[1] & 7) * 4) = 0; memcpy((void *)ADDR(REGS + (what[1] & 7) * 4), &f, 4); g = f + (int)(rnd() % 5 - 2) * 0.005f; memcpy((void *)ADDR(OP + 0x10), &g, 4); }
            start(); errors = 0;
            if (pass) sub_005AF100(); else sub_005AF100__lifted();
            uint32_t now[9] = { g_eax, g_esp, g_ebx, g_esi, g_edi, g_ebp, MEM32(OP + 0x2C), errors, g_fp_sp * 1000 + g_fp_top };
            memcpy(g[pass], now, sizeof now);
        }
        if (memcmp(g[0], g[1], sizeof g[0]) || g_st[0] != 1.5 || g_st[1] != -2.5) {
            fprintf(stderr, "round %lu code %u a %08x b %08x\n", r, code, what[0], what[1]);
            for (int i = 0; i < 9; ++i) fprintf(stderr, "  %08x %08x\n", g[0][i], g[1][i]);
            return 1;
        }
        ++seen[code][g[0][0] != 0];
    }
    printf("script_cond: %lu conditions equal; true / false per code:", rounds);
    for (int i = 0; i < 24; ++i) if (seen[i][0] + seen[i][1]) printf(" %d:%lu/%lu", i, seen[i][1], seen[i][0]);
    printf("\n");
    return 0;
}
"""


def main():
    scratch = ROOT / "build" / "native_script_cond"
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT / "android/runtime/recomp_types.h").read_text(encoding="utf-8")
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    if header.count(guard) != 1:
        raise SystemExit("runtime platform guard changed")
    (scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC scalar backend test. */"), encoding="utf-8")
    generated = ROOT / "generated/cryostasis"
    body = extract((generated / "functions_0062.c").read_bytes(), "sub_005AF100", rename=True)
    ftol = next(t for t in ((generated / f).read_bytes() for f in ("functions_0068.c", "functions_0067.c", "functions_0069.c")) if b"void sub_0060E4A0(void) {" in t)
    called = sorted(set(__import__("re").findall(rb"RECOMP_CALL\((sub_[0-9A-F]{8})\)", body)))
    parts = [b'#include <stdio.h>\n#include <stdlib.h>\n#include "recomp_types.h"\n', b"".join(b"void %s(void);\n" % n for n in called),
             extract(ftol, "sub_0060E4A0"), body]
    (scratch / "lifted.c").write_bytes(b"\n".join(parts) + b"\n")
    (scratch / "harness.c").write_text(HARNESS, encoding="utf-8")
    image = next(p for p in sorted((ROOT / "generated/input").glob("*")) if p.name.lower().startswith("cryostasis"))
    prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
    output = scratch / "test"
    subprocess.run(prefix + ["gcc", "-std=gnu11", "-O2", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off", "-fno-math-errno",
                             "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE", "-w", "-I" + linux_path(scratch),
                             "-I" + linux_path(ROOT / "android/native"), "-I" + linux_path(ROOT / "android/runtime"),
                             linux_path(scratch / "lifted.c"), linux_path(scratch / "harness.c"),
                             linux_path(ROOT / "android/native/native_rt.c"), linux_path(ROOT / "android/native/script_cond.c"),
                             "-lm", "-o", linux_path(output)], check=True)
    subprocess.run(prefix + [linux_path(output), sys.argv[1] if len(sys.argv) > 1 else "2000000", linux_path(image)], check=True)


if __name__ == "__main__":
    main()
