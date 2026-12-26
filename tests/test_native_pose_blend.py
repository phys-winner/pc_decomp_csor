"""android/native/pose_blend.c (0x454190, 0x452E00, 0x41C4C0) against the lifted bodies, aarch64 under qemu.
Quaternions are equal, close, opposite or far apart, whole numbers and odd values among them; some poses are blended in place.
Not compared: eax after 0x454190 and 0x452E00, no caller reads it."""
from native_case import run

NAMES = ["sub_00401C30", "sub_0040367A", "sub_00402D01"]
HARNESS = r"""
#include <math.h>
#define WORLD 0x20000000u
#define SELF WORLD
#define POSE(k) (WORLD + 0x200u + 0x10u * (k))
#define BONES(k) (WORLD + 0x300u + 0x300u * (k))
#define TRACKS(k) (WORLD + 0xC00u + 0x100u * (k))
#define MATRICES (WORLD + 0x1000u)
#define PLACES (WORLD + 0x1800u)
#define END_OF_WORLD (WORLD + 0x2000u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; } /* _CIsqrt */
void sub_006144F7(void) { g_eax = 0x77; g_esp += 4; }
static void quaternion(uint32_t to, uint32_t other, unsigned odd) {
    float q[4], length = 0, sign = below(2) ? 1.0f : -1.0f;
    uint32_t kind = below(5);
    for (int i = 0; i < 4; ++i) {
        q[i] = kind == 0 ? coordinate(odd) : kind == 1 ? (float)(int)below(3) - 1.0f : (float)((int)below(2001) - 1000);
        if (kind > 2) q[i] = sign * (float_of(MEM32(other + 4 * i)) + (kind == 3 ? 0.0001f : 0.2f) * ((float)below(1001) - 500.0f) / 500.0f);
        length += q[i] * q[i];
    }
    length = sqrtf(length);
    for (int i = 0; i < 4; ++i) MEM32(to + 4 * i) = bits_of(kind < 2 ? q[i] : length > 0 ? q[i] / length : 0.5f);
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    enum { SIZE = END_OF_WORLD - WORLD };
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x88633E4u) = 1;                                    /* the CRT found SSE2 */
    g_mxcsr = 0x1F80; g_fpu_cw = 0x027F;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[5] = {0xDEAD0000u};
        if (f == 0) {
            unsigned odd = cost ? 0 : below(3) ? 0 : 80;
            for (uint32_t i = 0; i < SIZE; i += 4) MEM32(WORLD + i) = bits_of(coordinate(odd));
            MEM32(SELF + 0x108) = cost ? 20 : below(26); MEM32(SELF + 0x10C) = cost ? 0 : below(20); MEM32(SELF + 0x118) = rnd() & (below(3) ? ~0u : 0x00FFFFFFu);
            for (int k = 0; k < 3; ++k) { MEM32(POSE(k) + 4) = BONES(k); MEM32(POSE(k) + 8) = below(8) ? TRACKS(k) : 0; }
            for (int i = 0; i < 26; ++i) {
                quaternion(BONES(1) + 28 * i + 12, BONES(1) + 28 * (i ? i - 1 : 0) + 12, odd);
                quaternion(BONES(2) + 28 * i + 12, BONES(1) + 28 * i + 12, odd);
                if (cost) for (int j = 0; j < 4; ++j) MEM32(BONES(2) + 28 * i + 12 + 4 * j) = MEM32(BONES(1) + 28 * i + 12 + 4 * j) + (i < 15 ? 1000 : 0x800000);
            }
            arguments[1] = POSE(cost ? 0 : below(3)); arguments[2] = POSE(1); arguments[3] = POSE(2);
            arguments[4] = bits_of(cost || below(20) ? (float)below(1001) * 0.001f : coordinate(2));
        } else if (f == 1) { arguments[1] = POSE(below(3)); arguments[2] = MATRICES; arguments[3] = PLACES; }
        else { arguments[1] = BONES(below(3)) + 28 * below(25) + 12; arguments[2] = MATRICES + 4 * below(50); }
        if (!cost) { MEM32(0x88633E4u) = below(50) != 0; g_mxcsr = below(50) ? 0x1F80 : below(2) ? 0x3F80 : 0x1F00; g_fpu_cw = below(50) ? 0x027F : 0x037F; }
        g_eax = rnd(); g_ecx = SELF; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 20);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), SIZE);
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_00401C30__lifted, 0); RUN(1, sub_0040367A__lifted, 0); RUN(2, sub_00402D01__lifted, 0); }
        nc_save(&a);
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 20);
        switch (f) { RUN(0, sub_00401C30, 1); RUN(1, sub_0040367A, 1); RUN(2, sub_00402D01, 1); }
        nc_save(&b);
        if (f < 2) a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s (weight %g)\n", c, f, why, float_of(arguments[4]));
    }
    printf("%u cases of 3, %u mismatches\n", cases, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("pose_blend", HARNESS, NAMES, ["pose_blend.c"], ["blend of 20 bones", "matrices of 20 bones", "matrix of a quaternion"], cases=40000, cost_cases=500,
        plain=["sub_0060E130", "sub_0060E3B0", "sub_00614A1E", "sub_00614555", "sub_0060E2D8", "sub_0061456C", "sub_00614585", "sub_0060E408", "sub_0060E188", "sub_006145C8", "sub_0061512E", "sub_00614F7E", "sub_0040A06A", "sub_00407C16", "sub_00408ACB", "sub_004053EE"])
