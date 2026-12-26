"""android/native/face_batches.c (0x4B4290) against the lifted body with its callees, aarch64 under qemu.

The harness plays the growth of the batch array (it moves it) and the overflow message."""
from native_case import run

NAMES = ["sub_00408AC6"]
HARNESS = r"""
#define WORLD 0x20000000u
#define MODEL WORLD
#define LISTS (WORLD + 0x600u)
#define LIST (WORLD + 0x700u)
#define FACES (WORLD + 0x2000u)
#define LIGHTS (WORLD + 0x8000u)
#define MASKS (WORLD + 0x10000u)
#define RANGES (WORLD + 0x11000u)
#define MATERIALS (WORLD + 0x12000u)
#define TRIANGLES (WORLD + 0x20000u)
#define NUMBERS (WORLD + 0x28000u)
#define POINTS (WORLD + 0x2C000u)
#define FIRST (WORLD + 0x30000u)
#define BATCHES (WORLD + 0x34000u)
#define END_OF_WORLD (WORLD + 0x60000u)
#define SP 0x90000u
void sub_00408AC6(void);
void sub_00408AC6__lifted(void);
static uint32_t grown, warned;
static int cost;
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
void sub_004064D3(void) { warned += MEM32(g_esp + 4); g_esp += 4; g_eax = g_ecx = g_edx = 7; }
void sub_00407AD1(void) {               /* resize: a new place for the array */
    uint32_t list = g_ecx, from = MEM32(list), to = from == BATCHES ? BATCHES + 0x14000 : BATCHES;
    memcpy(GPTR(to), GPTR(from), 0x6C * MEM32(list + 8));
    MEM32(list) = to; MEM32(list + 4) = MEM32(g_esp + 4);
    ++grown; g_esp += 12; g_eax = g_ecx = g_edx = 9;
}
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }     /* _CIsqrt */
void sub_0060E580(void) { memset(GPTR(MEM32(g_esp + 4)), (int)MEM32(g_esp + 8), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }
static void world(unsigned odd) {
    uint32_t faces = 300, corners = 1000, triangle = 0, styles = cost ? 4 : 1 + below(6), rare = below(2) ? 50 : 4, flags[8], texture[8];
    for (uint32_t i = 0; i < 0x34000; i += 4) MEM32(WORLD + i) = 0x3F000000u + i;
    MEM32(MODEL + 0x188) = POINTS; MEM32(MODEL + 0x190) = FACES; MEM32(MODEL + 0x194) = LIGHTS; MEM32(MODEL + 0x1A4) = MASKS; MEM32(MODEL + 0x238) = MATERIALS;
    MEM32(MODEL + 0x470) = NUMBERS; MEM32(MODEL + 0x480) = TRIANGLES; MEM32(MODEL + 0x490) = RANGES; MEM32(0xB8E760) = FIRST;
    for (int k = 0; k < 3; ++k) { put(MODEL + 0xEC + 4 * k, coordinate(odd)); put(0x6D69E0 + 4 * k, coordinate(odd)); }
    for (int i = 0; i < 3 * 1000; ++i) put(POINTS + 4 * i, coordinate(odd));
    for (int i = 0; i < 0x2000; ++i) MEM16(NUMBERS + 2 * i) = below(corners);
    for (int i = 0; i < 64; ++i) { MEM32(MATERIALS + 0x268 * i + 0x40) = rnd() & ~(below(4) ? 0x200u : 0u); MEM32(MATERIALS + 0x268 * i + 0x70) = rnd(); }
    for (int i = 0; i < 8; ++i) { flags[i] = rnd() & (below(3) ? ~0x3F000000u : ~0u); texture[i] = below(20) ? below(100) : ~0u; }
    for (uint32_t i = 0; i < faces; ++i) {
        uint32_t style = i * styles / faces, n = cost ? 1 + below(4) : below(8) ? below(5) : below(30), at = FACES + 0x34 * i;
        if (triangle + n > 2600) n = 0;
        if (below(rare) == 0) style = below(8);
        MEM32(at + 0x24) = flags[style] ^ (below(rare) == 0 ? 1u << below(32) : 0); MEM32(at + 0x28) = texture[style]; MEM32(at + 0x30) = below(rare) ? 5 + style : below(3) ? rnd() : ~0u;
        MEM16(LIGHTS + 0x48 * i) = below(rare) ? style - 1 : rnd(); MEM32(MASKS + 4 * i) = rnd();
        MEM32(RANGES + 8 * i) = triangle; MEM32(RANGES + 8 * i + 4) = n;
        for (uint32_t t = 0; t < n; ++t, ++triangle) {
            MEM32(FIRST + 4 * triangle) = rnd();
            for (int k = 0; k < 3; ++k) MEM32(TRIANGLES + 12 * triangle + 4 * k) = below(0x2000);
        }
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, batches = 0, growths = 0, warnings = 0;
    enum { SIZE = END_OF_WORLD - WORLD };
    static uint8_t before[SIZE], want[SIZE];
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t total = rnd(), total_a, grown_a, warned_a, n, face = 0;
        if (c % 20 == 0) world(c / 20 % 3 ? 0 : 60);
        n = cost ? 100 : below(100) == 0 ? 700 : below(9) ? below(80) : (uint32_t)-(int)below(2);
        for (uint32_t i = 0; (int32_t)i < (int32_t)n; ++i) { MEM16(LIST + 2 * i) = below(12) ? face % 300 : below(300); face += 1 + below(300 / n + 1); }
        MEM32(LISTS) = LIST; MEM32(LISTS + 4) = n; MEM32(LISTS + 8) = n;
        MEM32(LISTS + 16) = BATCHES; MEM32(LISTS + 20) = cost ? 400 : below(3) ? 90 : 1 + below(8); MEM32(LISTS + 24) = rnd();
        MEM32(0x877C524) = c; MEM32(0xB8E6C4) = total;
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        uint32_t arguments[4] = {0xDEAD0000u, MODEL, LISTS, LISTS + 16};
        memcpy(GPTR(SP), arguments, 16);
        nc_save(&in);
        memset(GPTR(BATCHES - 0x6C), 0x55, 0x6C);
        memcpy(before, GPTR(WORLD), SIZE);
        grown = warned = 0;
        if (cost) BEGIN(0);
        sub_00408AC6__lifted();
        if (cost) END(0);
        nc_save(&a);
        total_a = MEM32(0xB8E6C4); grown_a = grown; warned_a = warned; batches += MEM32(LISTS + 24); growths += grown; warnings += warned != 0;
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE); MEM32(0xB8E6C4) = total;
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 16);
        grown = warned = 0;
        if (cost) BEGIN(1);
        sub_00408AC6();
        if (cost) END(1);
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (!why && (grown != grown_a || warned != warned_a)) why = "calls";
        if (!why && total_a != MEM32(0xB8E6C4)) why = "total";
        for (uint32_t i = 0; i < SIZE && !why; i += 4) {
            uint32_t w;
            memcpy(&w, want + i, 4);
            if (!same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); }
        }
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u lists, %u batches, %u growths, %u warnings, %u mismatches\n", cases, batches, growths, warnings, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("face_batches", HARNESS, NAMES, ["face_batches.c"], ["batches of 100 faces"], cases=20000, cost_cases=400,
        plain=["sub_00407270", "sub_00408FA3", "sub_00404A11", "sub_0040BF73", "sub_00408846", "sub_0060EDE0", "sub_0040AF47"])
