"""android/native/axes.c (0x418670, 0x4195E0, 0x424870, 0x42ED80) against the lifted bodies, aarch64 under qemu.
eax is not compared: no caller reads it."""
from native_case import run

NAMES = ["sub_00409728", "sub_004082A6", "sub_0040199C", "sub_0040BE9C"]
HARNESS = r"""
#include <math.h>
#define SELF 0x20000000u
#define POINTS (SELF + 0x200u)
#define END_OF_WORLD (SELF + 0x300u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t reports;
void sub_0060E030(void) { reports += g_st[0] != g_st[0]; g_st[0] = sqrt(g_st[0]); g_esp += 4; }     /* _CIsqrt */
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, flat = 0, triangles = 0, endless = 0, missing = 0;
    enum { SIZE = END_OF_WORLD - SELF };
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 4; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[5] = {0xDEAD0000u}, own = f == 3 ? SELF + 0x1C : SELF;
        unsigned odd = cost ? 0 : below(3) ? 0 : 40;
        int small = !cost && below(3) == 0;
        float size = cost || below(2) ? 1.0f : below(2) ? 1000.0f : 300000.0f;      /* the frame of a large quad overflows */
        for (uint32_t i = 0; i < SIZE; i += 4) MEM32(SELF + i) = rnd();
        for (int i = 0; i < 9; ++i) put(own + 4 * i, small ? ((float)below(7) - 3.0f) * 0.125f : coordinate(odd) * size);
        if (!cost && below(5) == 0) for (int i = 0; i < 3; ++i) put(own + 12 + 4 * i, float_of(MEM32(own + 24 + 4 * i)) * (below(2) ? 1.0f : -2.0f));
        if (!cost && below(5) == 0) for (int i = 0; i < 3; ++i) put(own + 4 * i, float_of(MEM32(own + 24 + 4 * i)) * (below(2) ? 1.0f : 0.5f));
        for (int i = 0; i < 4; ++i) { arguments[1 + i] = POINTS + 12 * (uint32_t)i; for (int k = 0; k < 3; ++k) put(POINTS + 12 * i + 4 * k, small ? (float)below(4) : coordinate(odd) * size); }
        if (!cost && below(3) == 0) { memcpy(GPTR(POINTS + 36), GPTR(POINTS + 24), 12); if (below(4) == 0) put(POINTS + 36 + 4 * below(3), coordinate(0)); if (below(9) == 0) put(POINTS + 24, 0.0f), put(POINTS + 36, -0.0f); }
        if (!cost && below(5) == 0) arguments[1 + below(4)] = POINTS + 12 * below(4);
        if (!cost && below(20) == 0) arguments[1 + below(4)] = SELF + 4 * below(80);
        g_eax = rnd(); g_ecx = SELF; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        memcpy(before, GPTR(SELF), SIZE);
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        reports = 0;
        switch (f) { RUN(0, sub_00409728__lifted, 0); RUN(1, sub_004082A6__lifted, 0); RUN(2, sub_0040199C__lifted, 0); RUN(3, sub_0040BE9C__lifted, 0); }
        nc_save(&a);
        uint32_t reported = reports;
        reports = 0; endless += *(uint32_t *)GPTR(own + 24) == 0; missing += reported != 0;
        memcpy(want, GPTR(SELF), SIZE); memcpy(GPTR(SELF), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        switch (f) { RUN(0, sub_00409728, 1); RUN(1, sub_004082A6, 1); RUN(2, sub_0040199C, 1); RUN(3, sub_0040BE9C, 1); }
        nc_save(&b);
        a.eax = b.eax = 0;
        if (f == 1) flat += !memcmp(want, before, SIZE);
        if (f == 3) triangles += *(uint16_t *)(want + 0x18) == 3;
        why = nc_differs(&a, &b);
        if (!why && reported != reports) why = "errors of the square root";
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(SELF + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(SELF + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 4, %u frames left alone, %u triangles, %u rows of zeros, %u without a number, %u mismatches\n", cases, flat, triangles, endless, missing, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("axes", HARNESS, NAMES, ["axes.c"], ["unit length", "frame around the third row", "frame around the second row", "quad"], cases=60000, cost_cases=1000)
