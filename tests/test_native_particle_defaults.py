"""android/native/particle_defaults.c (0x5B1490) against the lifted body, aarch64 under an emulator. It is a leaf without arguments."""
from native_case import run

HARNESS = r"""
#define SP 0x90000u
#define VARIABLES 0x87E1998u
void sub_004033F0(void);
void sub_004033F0__lifted(void);
int main(int argc, char **argv) {
    enum { FROM = 0x8826980, SIZE = 0x240 };
    static const uint32_t slots[] = {0x877D07C, 0x877D080, 0x877D084, 0x877D088, 0x877DF08, 0x877DF0C, 0x877DFD4, 0x877DFBC, 0x877E04C}, inputs[] = {0x6DCB08, 0x877C530, 0x6DCB34, 0x6DCB38};
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    static uint32_t before[SIZE / 4], want[SIZE / 4], variables[40], after[40];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        for (int i = 0; i < 9; ++i) MEM32(slots[i]) = cost ? (uint32_t)i : below(below(2) ? 12 : 40);
        for (int i = 0; i < 4; ++i) MEM32(inputs[i]) = below(20) ? bits_of(coordinate(5)) : rnd();
        for (int i = 0; i < 40; ++i) variables[i] = MEM32(VARIABLES + 4 * i) = below(20) ? bits_of(coordinate(cost ? 0 : 9)) : rnd();
        for (int i = 0; i < SIZE / 4; ++i) before[i] = MEM32(FROM + 4 * i) = rnd();
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u;
        nc_save(&in);
        BEGIN(0); sub_004033F0__lifted(); END(0);
        nc_save(&a);
        memcpy(want, GPTR(FROM), SIZE); memcpy(GPTR(FROM), before, SIZE);
        memcpy(after, GPTR(VARIABLES), 160); memcpy(GPTR(VARIABLES), variables, 160);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u;
        BEGIN(1); sub_004033F0(); END(1);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (int i = 0; i < SIZE / 4 && !why; ++i) if (!same_float(want[i], MEM32(FROM + 4 * i))) { why = "value"; printf("%x: %x, lifted %x\n", FROM + 4 * i, MEM32(FROM + 4 * i), want[i]); }
        for (int i = 0; i < 40 && !why; ++i) if (!same_float(after[i], MEM32(VARIABLES + 4 * i))) why = "variable";
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u mismatches\n", cases, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("particle_defaults", HARNESS, ["sub_004033F0"], ["particle_defaults.c"], ["all values"], cases=100000, cost_cases=1000, plain=["sub_0040B942"])
