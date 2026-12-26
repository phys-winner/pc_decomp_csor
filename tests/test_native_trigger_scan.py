"""android/native/trigger_scan.c (0x52B7B0) against the lifted body with all its callees, aarch64 under qemu.
Worlds of triggers around one body box: spheres and oriented boxes, half of the worlds on whole numbers, all states of the flags."""
from native_case import run

NAMES = ["sub_0052B7B0"]
HARNESS = r"""
#include <math.h>
#define WORLD 0x20000000u
#define LIST WORLD
#define BOX (WORLD + 0x40u)
#define TRIGGERS (WORLD + 0x100u)
#define OBJECTS (WORLD + 0x8000u)
#define END_OF_WORLD (WORLD + 0xB000u)
#define SP 0x90000u
void sub_0052B7B0(void);
void sub_0052B7B0__lifted(void);
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; } /* _CIsqrt */
static int plain;
static float number(unsigned odd) { return plain ? (float)(int)below(9) - 4.0f : coordinate(odd); }
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, touched = 0, all = 0;
    enum { SIZE = END_OF_WORLD - WORLD, COUNT = 16 };
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        unsigned odd = cost ? 0 : below(3) ? 0 : 60;
        uint32_t arguments[4] = {0xDEAD0000u, BOX, cost ? 4 : 1u << below(4), below(2) ? 4 : rnd() & 7}, count = cost ? COUNT : below(COUNT + 1);
        plain = !cost && below(2);
        for (uint32_t i = 0; i < SIZE; i += 4) MEM32(WORLD + i) = rnd();
        MEM32(LIST) = TRIGGERS; MEM32(LIST + 8) = below(30) ? count : (uint32_t)-1;
        for (int i = 0; i < 3; ++i) { float v = number(odd), w = v + (plain ? (float)below(4) : (float)below(300) * 0.1f); put(BOX + 4 * i, v); put(BOX + 12 + 4 * i, below(30) ? w : number(odd)); }
        for (uint32_t i = 0; i < COUNT; ++i) {
            uint32_t t = TRIGGERS + 1608 * i;
            float angle = (float)below(700) * 0.01f, s = sinf(angle), k = cosf(angle);
            float turn[9] = {k, 0, s, 0, 1, 0, -s, 0, k}, whole[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
            for (int j = 0; j < 9; ++j) put(t + 0x1C + 4 * j, below(odd ? 40 : 1u << 30) == 0 ? number(odd) : plain ? whole[j] : turn[j]);
            for (int j = 0; j < 3; ++j) { put(t + 0x10 + 4 * j, below(3) ? float_of(MEM32(BOX + 4 * j)) + (float)(int)below(7) - 3.0f : number(odd)); put(t + 532 + 4 * j, plain ? (float)below(7) : below(20) ? (float)below(200) : number(odd)); }
            put(t + 572, below(2) ? 0.0f : plain ? (float)below(6) : below(8) ? (float)below(60) : number(odd));
            MEM32(t + 484) = cost ? (i < 6 ? 0x204u : below(2) ? 4u : 0x208u) : (rnd() & 15) | (below(5) ? 0x200 : 0) | (below(8) ? 0 : 0x800) | (below(8) ? 0 : 0x1000) | (rnd() & 0xF0000000u);
            if (below(6) == 0) MEM32(t + 488) = 159;
            MEM32(t + 492) = below(3) ? (uint32_t)-1 : below(9) - 1;
            MEM32(t + 516) = below(2) ? 0 : rnd() & 7;
        }
        MEM32(0x76218C0) = OBJECTS; MEM32(0x76218C8) = 7;
        for (int i = 0; i < 8; ++i) *(volatile uint8_t *)GPTR(OBJECTS + 1380 * i + 269) = below(3) == 0;
        MEM32(0x877D0E0) = 5; put(0x87E1998 + 20, (float)(int)below(3000) * 0.7f - 100.0f);
        g_eax = rnd(); g_ecx = LIST; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 16);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), SIZE);
        if (cost) BEGIN(0);
        sub_0052B7B0__lifted();
        if (cost) END(0);
        nc_save(&a);
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE);
        for (uint32_t i = 0; i < COUNT; ++i) touched += memcmp(before + 0x100 + 1608 * i + 544, want + 0x100 + 1608 * i + 544, 12) != 0;
        all += count;
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 16);
        if (cost) BEGIN(1);
        sub_0052B7B0();
        if (cost) END(1);
        nc_save(&b);
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u scans, %u triggers, %u touched, %u mismatches\n", cases, all, touched, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("trigger_scan", HARNESS, NAMES, ["trigger_scan.c"], ["16 triggers, 6 of the kind"], cases=60000, cost_cases=1000,
        plain=["sub_00405D85", "sub_0060E4A0", "sub_0040AC18", "sub_00404A11", "sub_00401104", "sub_00408549", "sub_004050C4", "sub_0040369D", "sub_00403F94", "sub_00408E18", "sub_0040BDA2", "sub_00409750", "sub_004037AB", "sub_0040AE16", "sub_00407EF0"])
