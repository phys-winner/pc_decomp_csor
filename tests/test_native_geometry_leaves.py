"""android/native/geometry_leaves.c (18 float bodies) against the lifted bodies, aarch64 under qemu.
Half of the cases are on small whole numbers, so that points touch planes, spheres and boxes exactly. eax is compared where it is a
result, al where the result is a boolean; no caller reads it elsewhere. Results may be one of the arguments."""
import os

from native_case import run

NAMES = ["sub_00404A2A", "sub_00405B69", "sub_00405CDB", "sub_00408EFE", "sub_0040B893", "sub_00403A6C", "sub_0040BE8D", "sub_004094DA", "sub_0040619A",
         "sub_0040B44C", "sub_00407EF0", "sub_004077DE", "sub_004023E2", "sub_004058DF", "sub_004037AB", "sub_00404A11", "sub_004038FF", "sub_00401AAF"]
LABELS = ["3x3 product", "inverse times matrix", "product into a third", "product in place", "vector times matrix", "vector to a length", "planes of a view",
          "point against planes", "sphere against planes", "point in a sphere", "box and sphere", "turned box and sphere", "turned box against planes",
          "corners of a turned box", "copy of a box", "box grows", "distance to a capsule", "20 positions of a pose"]
HARNESS = r"""
#include <math.h>
#define A 0x20000000u
#define B (A + 0x100u)
#define C (A + 0x200u)
#define POSE (A + 0x400u)
#define END_OF_WORLD (A + 0x1000u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static void run_one(int which, int cost) {
    switch (which) {
""" + "".join(f"    case {2 * i + k}: if (cost) BEGIN({2 * (i % 6) + k}); {n + ('' if k else '__lifted')}(); if (cost) END({2 * (i % 6) + k}); break;\n" for i, n in enumerate(NAMES) for k in (0, 1)) + r"""
    }
}
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; } /* _CIsqrt */
static int plain;
static float number(unsigned odd) { return plain ? (float)(int)below(9) - 4.0f : coordinate(odd); }
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
static float get(uint32_t va) { return float_of(MEM32(va)); }
static void axes(uint32_t va) { int k = (int)below(3), s = below(2) ? 1 : -1; for (int i = 0; i < 9; ++i) put(va + 4 * i, i % 3 == (i / 3 + k) % 3 ? (float)s : 0.0f); }
static void box(uint32_t va) { if (below(8)) for (int i = 0; i < 3; ++i) if (get(va + 4 * i) > get(va + 12 + 4 * i)) { uint32_t t = MEM32(va + 4 * i); MEM32(va + 4 * i) = MEM32(va + 12 + 4 * i); MEM32(va + 12 + 4 * i) = t; } }
static void planes(uint32_t va) { for (int i = 0; i < 6; ++i) { if (below(3)) for (int k = 0; k < 3; ++k) put(va + 16 * i + 4 * k, k == i / 2 ? (i & 1 ? -1.0f : 1.0f) : 0.0f); put(va + 16 * i + 12, plain ? -(float)below(7) : -fabsf(coordinate(0)) - 50.0f * (float)below(4)); } }
int main(int argc, char **argv) {
    enum { SIZE = END_OF_WORLD - A, KINDS = 18, COUNT = 20 };
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, yes[KINDS] = {0};
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = FIRST; f < FIRST + 6; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[17] = {0xDEAD0000u, A, B, C, C}, determinant;
        unsigned odd = cost ? 0 : below(3) ? 0 : 50;
        plain = !cost && below(2);
        for (uint32_t i = 0; i < SIZE; i += 4) put(A + i, number(odd));
        g_eax = rnd(); g_ecx = B; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        int same = !cost && below(3) == 0;
        switch (f) {
        case 0: if (same) arguments[3] = below(5) == 0 ? A + 4 * below(9) : below(2) ? A : B; break;
        case 1: if (same) arguments[3] = below(5) == 0 ? B + 4 * below(9) : below(2) ? A : B; if (plain && below(2)) axes(A); break;
        case 2: arguments[1] = C; arguments[2] = A; if (same) { if (below(2)) arguments[1] = below(2) ? A : B; else g_ecx = A; } break;
        case 3: if (same) g_ecx = A; break;
        case 4: arguments[1] = C; arguments[2] = A; if (same) arguments[1] = below(2) ? A : B + 12 * below(3); break;
        case 5: arguments[1] = bits_of(number(odd)); break;
        case 6: for (int i = 0; i < 16; ++i) arguments[1 + i] = bits_of(number(odd)); break;
        case 7: case 8: planes(B); if (f == 8) put(A, fabsf(get(A))); break;
        case 9: put(B, fabsf(get(B)) * (float)(1 + below(4))); if (plain) { MEM32(A + 8) = MEM32(B + 12); if (below(2)) MEM32(A + 4) = MEM32(B + 8); } break;
        case 10: box(A); put(B, fabsf(get(B)) * (float)(1 + below(4))); break;
        case 11: box(C); if (plain || below(2)) axes(B); arguments[4] = bits_of(fabsf(number(odd)) * (float)(1 + below(4))); for (int i = 0; i < 3; ++i) arguments[5 + i] = bits_of(number(odd)); break;
        case 12: case 13: { uint32_t turned = f == 12 ? A : B; box(turned); if (plain || below(2)) axes(turned + 24); if (f == 12) planes(B); else { arguments[1] = C; if (same && below(3) == 0) arguments[1] = B + 4 * below(18); } break; }
        case 14: if (same) arguments[1] = B + 4 * (below(9) - 4); break;
        case 15: box(B); if (same) arguments[1] = B + 4 * below(6); break;
        case 16: put(B + 12, fabsf(get(B + 12)) * (float)(1 + below(5)) * 0.5f); put(B + 16, fabsf(get(B + 16))); if (below(4) == 0) { MEM32(A) = MEM32(B); if (below(2)) MEM32(A + 8) = MEM32(B + 8); } break;
        case 17: MEM32(B + 0x108) = cost ? COUNT : below(COUNT + 1); arguments[1] = A; arguments[2] = same ? A : B; arguments[3] = C; MEM32(A + 4) = POSE; MEM32(B + 4) = POSE + 28 * COUNT; MEM32(C + 4) = POSE + 56 * COUNT; arguments[4] = bits_of(below(9) ? (float)below(101) * 0.01f : number(60)); break;
        default: break;
        }
        determinant = MEM32(0x6D6FC8) = rnd();
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        memcpy(before, GPTR(A), SIZE);
        run_one(2 * f, cost);
        nc_save(&a);
        uint32_t determinant_a = MEM32(0x6D6FC8);
        MEM32(0x6D6FC8) = determinant;
        memcpy(want, GPTR(A), SIZE); memcpy(GPTR(A), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        run_one(2 * f + 1, cost);
        nc_save(&b);
        if (f >= 8 && f <= 12) { a.eax &= 255; b.eax &= 255; yes[f] += a.eax; }
        else if (f == 7) yes[f] += a.eax != 0;
        else if (f != 0 && f != 2 && f != 4 && f != 14) a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && !same_float(determinant_a, MEM32(0x6D6FC8))) why = "determinant";
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(A + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(A + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s, eax %x %x\n", c, f, why, a.eax, b.eax);
    }
    printf("%u cases of 18, positive answers %u %u %u %u %u %u, %u mismatches\n", cases, yes[7], yes[8], yes[9], yes[10], yes[11], yes[12], bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    for first in (0, 6, 12):        # six at a time: the counters have 16 slots
        if os.environ.get("NC_GROUP", str(first)) == str(first):
            run(f"geometry_leaves_{first}", HARNESS, NAMES, ["geometry_leaves.c"], LABELS[first:first + 6], cases=60000, cost_cases=500, plain=["sub_00401D25", "sub_00408FA3", "sub_00408E2C"],
                defines=[f"-DFIRST={first}"])
