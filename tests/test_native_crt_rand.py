"""android/native/crt_rand.c (rand 0x60E558 and eight functions around it) against the lifted bodies, aarch64 under qemu.
The harness plays __getptd: it reads the slots of the thread the way kernel32 does. eax of the functions with a float result (left over
from rand) is not compared."""
from native_case import run

NAMES = ["sub_0060E558", "sub_004078DD", "sub_00405538", "sub_0040706D", "sub_00407928", "sub_00406EBF", "sub_00405966", "sub_005E9CE0", "sub_005EAFB0"]
HARNESS = r"""
#define SP 0x90000u
#define TEB 0x7FFD0000u
#define BLOCK 0x20000000u
#define GETTER 0x20001020u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t asked;
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }                                      /* _CIsqrt */
void sub_0061560B(void) { ++asked; g_eax = BLOCK; g_ecx ^= 5; g_esp += 4; }                              /* __getptd; a missing block gets made */
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, without = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(0x88649AC) = GETTER; MEM32(0x6C3454) = 3; MEM32(0x6C3450) = 5;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 9; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t state = rnd() * 65537 + rnd(), state_a, argument;
        if (f < 1 || f > 3 && f < 7) argument = below(4) ? below(200) : below(3) ? rnd() : (uint32_t)-(int)below(40);
        else argument = bits_of(below(4) ? (float)(int)below(20001) * 0.01f : coordinate(c % 3 ? 0 : 9));
        uint32_t vector[6], moved[3];
        for (int i = 0; i < 6; ++i) vector[i] = bits_of(below(cost ? 1 : 3) == 0 ? coordinate(cost ? 0 : 9) : (float)below(300) * 0.01f);
        int overlap = !cost && below(5) == 0 ? 4 * (int)below(3) : 12;
        MEM32(0x6C3450) = !cost && below(40) == 0 ? 0xFFFFFFFFu : 5;
        MEM32(TEB + 0xE10 + 12) = !cost && below(40) == 0 ? (below(2) ? 0 : GETTER + 16) : GETTER;
        MEM32(TEB + 0xE10 + 20) = !cost && below(40) == 0 ? 0 : BLOCK;
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = below(4); g_fs_base = TEB;
        for (int i = 0; i < g_fp_top; ++i) g_st[i] = i + 0.5;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = f < 7 ? argument : BLOCK + 0x100; MEM32(SP + 8) = f == 7 ? BLOCK + 0x100 + overlap : argument; memcpy(GPTR(BLOCK + 0x100), vector, 24); MEM32(BLOCK + 0x14) = state;
        nc_save(&in);
#define RUN(n, name, which) case n: if (cost && n) BEGIN(2 * n % 16 + which); name(); if (cost && n) END(2 * n % 16 + which); break      /* 16 slots: the last one instead of rand */
        switch (f) { RUN(0, sub_0060E558__lifted, 0); RUN(1, sub_004078DD__lifted, 0); RUN(2, sub_00405538__lifted, 0); RUN(3, sub_0040706D__lifted, 0);
                     RUN(4, sub_00407928__lifted, 0); RUN(5, sub_00406EBF__lifted, 0); RUN(6, sub_00405966__lifted, 0); RUN(7, sub_005E9CE0__lifted, 0); RUN(8, sub_005EAFB0__lifted, 0); }
        memcpy(moved, GPTR(BLOCK + 0x100), 12);
        nc_save(&a);
        state_a = MEM32(BLOCK + 0x14);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = f < 7 ? argument : BLOCK + 0x100; MEM32(SP + 8) = f == 7 ? BLOCK + 0x100 + overlap : argument; memcpy(GPTR(BLOCK + 0x100), vector, 24); MEM32(BLOCK + 0x14) = state;
        asked = 0;
        switch (f) { RUN(0, sub_0060E558, 1); RUN(1, sub_004078DD, 1); RUN(2, sub_00405538, 1); RUN(3, sub_0040706D, 1); RUN(4, sub_00407928, 1); RUN(5, sub_00406EBF, 1); RUN(6, sub_00405966, 1); RUN(7, sub_005E9CE0, 1); RUN(8, sub_005EAFB0, 1); }
        without += asked;
        nc_save(&b);
        if (f >= 1 && f <= 3 || f > 6) a.eax = b.eax = 0;
        for (int i = 0; i < 8; ++i) if (a.st[i] != a.st[i] && b.st[i] != b.st[i]) a.st[i] = b.st[i] = 0;
        why = nc_differs(&a, &b);
        if (!why && state_a != MEM32(BLOCK + 0x14)) why = "state";
        for (int i = 0; i < 3 && f > 6 && !why; ++i) if (!same_float(moved[i], MEM32(BLOCK + 0x100 + 4 * i))) why = "vector";
        if (why && ++bad < 9) printf("case %u of %d: %s (argument %x: %x, lifted %x)\n", c, f, why, argument, g_eax, a.eax);
    }
    printf("%u cases of 9, %u asked the lifted function, %u mismatches\n", cases, without, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("crt_rand", HARNESS, NAMES, ["crt_rand.c"], ["in a random direction", "from -a to a", "from 0 to a", "from 0 to a + 1", "int from -n to n", "int from 0 to n", "int below n", "to a vector"], cases=100000, cost_cases=2000,
        plain=["sub_0060E4A0", "sub_00403A6C"])
