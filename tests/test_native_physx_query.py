"""android/native/physx_query.c (PhysXCore 0x1817D840) against the lifted body, aarch64 under an emulator: lists of up to 60 shapes of all kinds,
bounds that touch, that only just do or do not, that are not a number, that are not up to date or missing, and a result that has to grow."""
from native_case import run

NAMES = ["sub_1817D840"]
HARNESS = r"""
#define LIST 0x20000000u
#define SHAPES 0x20001000u
#define POOLS 0x20004000u
#define BOUNDS 0x20005000u
#define FOUND 0x20008000u
#define RESULTS 0x20009000u
#define END_OF_WORLD 0x2000C000u
#define SP 0x90000u
void sub_1817D840(void); void sub_1817D840__lifted(void);
static uint32_t said[2000], first[2000], logged, salt;
static void note(uint32_t v) { if (logged < 2000) said[logged] = v; ++logged; }
static uint32_t corner(unsigned odd) { return bits_of(odd ? coordinate(odd) : (float)below(5)); }
static void refresh(void) {                                 /* the callback: new bounds */
    uint32_t owner = MEM32(g_esp + 4), at = MEM32(g_esp + 8), h = (owner ^ salt) * 0x9E3779B1u;
    note(1); note(g_esp); note(owner); note(at);
    for (int i = 0; i < 3; ++i) { MEM32(at + 4 * i) = bits_of((float)(h >> 4 * i & 7)); MEM32(at + 12 + 4 * i) = bits_of((float)((h >> 4 * i & 7) + (h >> (12 + 2 * i) & 3))); }
    g_eax = g_ecx = g_edx = h; g_esp += 4;
}
static recomp_func_t played(uint32_t va) { return va == 0xF0000001u ? refresh : NULL; }
void sub_18163120(void) {                                   /* room for one more: the array moves */
    uint32_t list = g_ecx, to = MEM32(list + 8) + 0x400;
    note(2); note(g_esp); note(list); note(MEM32(g_esp + 4));
    memcpy(GPTR(to), GPTR(MEM32(list + 8)), 4 * MEM32(list + 4));
    MEM32(list + 8) = to; MEM32(list) += 1 + (salt & 15);
    g_eax = g_ecx = g_edx = salt; g_esp += 8;
}
int main(int argc, char **argv) {
    enum { SIZE = END_OF_WORLD - LIST };
    static uint8_t before[SIZE], want[SIZE];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, hits = 0, calls = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_resolver = played;
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        unsigned odd = cost || below(3) ? 0 : 1 + below(30);
        uint32_t n = cost ? 60 : below(9) ? below(20) : below(61), all, box = BOUNDS + 24 * 100;
        salt = rnd();
        for (uint32_t i = 0; i < 4; ++i) MEM32(POOLS + 0x40 * i + 0x10) = BOUNDS + 24 * 60 * (i / 2);
        for (uint32_t i = 0; i < 110; ++i) for (int k = 0; k < 3; ++k) {
            uint32_t low = corner(odd); float f; memcpy(&f, &low, 4);
            MEM32(BOUNDS + 24 * i + 4 * k) = low; MEM32(BOUNDS + 24 * i + 12 + 4 * k) = odd && below(4) == 0 ? corner(odd) : bits_of(f + (float)below(i == 100 ? 8 : 4));
        }
        for (uint32_t i = 0; i < 64; ++i) {
            uint32_t shape = SHAPES + 0x60 * i;
            for (int k = 0; k < 0x28; k += 4) MEM32(shape + k) = rnd();
            MEM32(shape + 8) = cost || below(5) ? rnd() | 2 : rnd() & ~2u;
            MEM32(shape + 0x1C) = POOLS + 0x40 * below(4); MEM32(shape + 0x20) = 1u << below(5);
            MEM16(shape + 0x24) = !cost && below(12) == 0 ? 0xFFFF : below(50);
        }
        for (int i = 0; i < 6; ++i) MEM32(4 * i) = corner(odd);     /* bounds without a number are read from address 0 */
        for (uint32_t i = 0; i < 64; ++i) MEM32(LIST + 4 * i) = SHAPES + 0x60 * below(64);
        MEM32(FOUND) = below(12); MEM32(FOUND + 4) = below(MEM32(FOUND) + 1); MEM32(FOUND + 8) = RESULTS;
        for (int i = 0; i < 64; ++i) MEM32(RESULTS + 4 * i) = rnd();
        MEM32(0x182F4D90u) = below(6) ? 0xF0000001u : 0;
        uint32_t arguments[8] = {0xDEAD0000u, LIST, n, rnd(), FOUND, box, rnd() << 8 | (!cost && below(4) == 0), cost ? 3 : below(8) ? rnd() & 31 : 0};
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments); memcpy(before, GPTR(LIST), SIZE);
        logged = 0;
        BEGIN(0); sub_1817D840__lifted(); END(0);
        nc_save(&a);
        all = logged; memcpy(first, said, sizeof said); memcpy(want, GPTR(LIST), SIZE); memcpy(GPTR(LIST), before, SIZE);
        hits += *(uint32_t *)(want + FOUND - LIST + 4) - *(uint32_t *)(before + FOUND - LIST + 4); calls += all != 0;
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        logged = 0;
        BEGIN(1); sub_1817D840(); END(1);
        nc_save(&b);
        a.eax &= 0xFF; b.eax &= 0xFF;
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first, said, 4 * (all < 2000 ? all : 2000)))) why = "calls";
        if (!why && memcmp(want, GPTR(LIST), SIZE)) why = "memory";
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u lists, %u shapes found, %u lists with calls, %u mismatches\n", cases, hits, calls, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("physx_query", HARNESS, NAMES, ["physx_query.c"], ["60 shapes against a box"], cases=30000, cost_cases=500, modules=["physxcore"])
