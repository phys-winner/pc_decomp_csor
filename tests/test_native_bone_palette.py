"""android/native/bone_palette.c (0x496950) against the lifted body, aarch64 under an emulator: 0 to 128 bones, and counts below 0."""
from native_case import run

NAMES = ["sub_0040A59C"]
HARNESS = r"""
#define SELF 0x20000000u
#define MESH 0x20010000u
#define SP 0x90000u
#define SIZE 0x3600u
void sub_0040A59C(void); void sub_0040A59C__lifted(void);
int main(int argc, char **argv) {
    static uint32_t before[SIZE / 4], want[SIZE / 4];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, bones = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t part = below(18), count = cost ? 40 : below(12) ? below(129) : below(2) ? 128 : 0u - below(3), arguments[4] = {0xDEAD0000u, rnd(), MESH, part};
        if (cost || c % 16 == 0) for (uint32_t i = 0; i < SIZE; i += 4) MEM32(SELF + i) = below(16) ? bits_of(coordinate(0)) : rnd();
        for (uint32_t i = 0; i < 128; i += 4) MEM32(MESH + 0x80 * (part + 0x26) + i) = rnd();
        MEM32(MESH + 0x1C00 + 4 * part) = count;
        MEM32(SELF + 0x34C4) = rnd();
        memcpy(before, GPTR(SELF), SIZE);
        g_eax = rnd(); g_ecx = SELF; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        BEGIN(0); sub_0040A59C__lifted(); END(0);
        nc_save(&a);
        memcpy(want, GPTR(SELF), SIZE); memcpy(GPTR(SELF), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        BEGIN(1); sub_0040A59C(); END(1);
        nc_save(&b);
        a.eax = b.eax = 0;
        bones += MEM32(SELF + 0x34C4);
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < SIZE / 4 && !why; ++i) if (!same_float(want[i], MEM32(SELF + 4 * i)) && want[i] != MEM32(SELF + 4 * i)) { why = "rows"; printf("+%x: %x, lifted %x\n", 4 * i, MEM32(SELF + 4 * i), want[i]); }
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u rows, %u mismatches\n", cases, bones, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("bone_palette", HARNESS, NAMES, ["bone_palette.c"], ["40 bones"], cases=20000, cost_cases=500)
