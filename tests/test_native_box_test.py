"""android/native/box_test.c (0x495F90) against the lifted body, aarch64: points inside, outside, on the sides, one float beside them, NaN and infinite."""
from native_case import run

NAMES = ["sub_0040BBFE"]
HARNESS = r"""
#define BOX 0x20000000u
#define SP 0x90000u
void sub_0040BBFE(void);
void sub_0040BBFE__lifted(void);
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, inside = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        float *box = (float *)GPTR(BOX), arg[6];
        for (int i = 0; i < 3; ++i) {
            box[i] = coordinate(!cost); box[3 + i] = box[i] + (below(5) ? (float)below(100) / 8 : 0);
            arg[i] = below(4) ? coordinate(!cost) : 0;
            const float lo = box[i] + arg[i], hi = box[3 + i] + arg[i];
            const uint32_t how = below(8);
            arg[3 + i] = how == 0 ? coordinate(!cost) : how == 1 ? lo : how == 2 ? hi : how == 3 ? float_of(bits_of(lo) + below(3) - 1) : how == 4 ? float_of(bits_of(hi) + below(3) - 1) : (lo + hi) / 2;
        }
        g_eax = rnd(); g_ecx = BOX; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        MEM32(SP) = 0xDEAD0000u; memcpy(GPTR(SP + 4), arg, 24);
        BEGIN(0); sub_0040BBFE__lifted(); END(0);
        nc_save(&a);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; memcpy(GPTR(SP + 4), arg, 24);
        BEGIN(1); sub_0040BBFE(); END(1);
        nc_save(&b);
        inside += a.eax;
        const char *why = nc_differs(&a, &b);
        if (why && ++bad < 9) printf("case %u: %s, eax %x %x\n", c, why, a.eax, b.eax);
    }
    printf("%u cases, %u inside, %u mismatches\n", cases, inside, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("box_test", HARNESS, NAMES, ["box_test.c"], ["one point"], cases=200000, cost_cases=2000)
