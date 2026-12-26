"""android/native/planes.c (0x473CF0, 0x474130, 0x491380) against the lifted bodies with their callees, aarch64 under qemu.

Compared: the planes, eax (al of the box test), esp, the callee-saved registers and the x87 stack."""
from native_case import run

NAMES = ["sub_00405BF0", "sub_004042D7", "sub_00409C55"]
HARNESS = r"""
#define PLANES 0x100000u
#define POINTS 0x100100u
#define BOX 0x100200u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }                                      /* _CIsqrt */
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static void vectors(uint32_t at, int n, unsigned odd) { for (int i = 0; i < n; ++i) put(at + 4 * i, coordinate(odd)); }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, seen = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why = NULL;
        unsigned odd = cost || c % 3 ? 0 : 40;
        uint32_t arguments[4] = {0xDEAD0000u, POINTS + 12 * below(5), POINTS + 12 * below(5), POINTS + 12 * below(5)}, before[24], want[24];
        for (int i = 0; i < 24; ++i) MEM32(PLANES + 4 * i) = rnd();
        vectors(POINTS, 15, odd);
        if (f == 1) arguments[1] = POINTS;
        if (f == 2) {
            arguments[1] = BOX;
            vectors(BOX, 6, odd);
            if (below(8)) for (int i = 0; i < 3; ++i) put(BOX + 12 + 4 * i, float_of(MEM32(BOX + 4 * i)) + fabsf(coordinate(0)) * 0.3f);
            for (int p = 0; p < 6; ++p) {
                float x = coordinate(0) * 0.01f, y = coordinate(0) * 0.01f, z = coordinate(0) * 0.01f, w = coordinate(odd);
                if (below(4) == 0) { x = p % 3 == 0 ? 1 : 0; y = p % 3 == 1 ? 1 : 0; z = p % 3 == 2 ? 1 : 0; w = float_of(MEM32(BOX + 4 * (p % 3) + 12 * below(2))); }
                if (cost || below(3)) w = -fabsf(w) * 3;
                put(PLANES + 16 * p, x); put(PLANES + 16 * p + 4, y); put(PLANES + 16 * p + 8, z); put(PLANES + 16 * p + 12, w);
            }
        }
        g_eax = rnd(); g_ecx = PLANES; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 16);
        nc_save(&in);
        memcpy(before, GPTR(PLANES), 96);
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_00405BF0__lifted, 0); RUN(1, sub_004042D7__lifted, 0); RUN(2, sub_00409C55__lifted, 0); }
        nc_save(&a);
        memcpy(want, GPTR(PLANES), 96);
        memcpy(GPTR(PLANES), before, 96);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 16);
        switch (f) { RUN(0, sub_00405BF0, 1); RUN(1, sub_004042D7, 1); RUN(2, sub_00409C55, 1); }
        nc_save(&b);
        if (f == 2) { a.eax &= 0xFF; b.eax &= 0xFF; seen += a.eax; }
        why = nc_differs(&a, &b);
        for (int i = 0; i < 24 && !why; ++i) if (!same_float(want[i], MEM32(PLANES + 4 * i))) why = "planes";
        if (why && ++bad < 9) printf("case %u of %d: %s (eax %x, lifted %x)\n", c, f, why, b.eax, a.eax);
    }
    printf("%u cases of 3, %u boxes seen, %u mismatches\n", cases, seen, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("planes", HARNESS, NAMES, ["planes.c"], ["plane of three points", "planes of a pyramid", "box against six planes"], cases=200000, cost_cases=2000,
        plain=["sub_0040AF47", "sub_00408FA3", "sub_00408E2C"])
