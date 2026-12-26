"""android/native/matrix_memo.c (0x495F60, 0x47A860, 0x476280, 0x495610) against the lifted bodies, aarch64 under an emulator: long rows of calls with
cameras, lenses and lights that come back, change a little, or are odd. Every result is spoilt before each call, the C library's functions are
stand-ins that depend on the control word, everything else is the lifted code."""
from native_case import run

NAMES = ["sub_00405A10", "sub_004012A3", "sub_004034EF", "sub_00409BD3"]
HARNESS = r"""
#define LIGHTS 0x20000000u
#define ITEMS 0x20100000u
#define NUMBERS 0x20200000u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t sums, tangents;
/* the host's share in 0x47A860: the scale in x comes from the one in y and the size of the canvas */
void void_cryo_aspect_viewmodel(void) { if (MEM32(0x6DC890) & 1) *(float *)GPTR(0x6D6A68u) = *(float *)GPTR(0x6D6A6Cu) / 1.6f; }
static double off(double v) { ++sums; return g_fpu_cw == 0x27F ? v : v * 1.5; }
void sub_0060E030(void) { g_st[0] = off(sqrt(g_st[0])); g_esp += 4; }
void sub_0060E3B0(void) { g_st[0] = off(sin(g_st[0])); g_esp += 4; }
void sub_0060E280(void) { g_st[0] = off(cos(g_st[0])); g_esp += 4; }
void sub_006117C0(void) { ++tangents; g_st[0] = off(tan(g_st[0])); g_eax = g_ecx = g_edx = 77; g_esp += 4; }
void sub_0060E01A(void) { double x = fp_pop(), y = fp_pop(); fp_push(off(atan2(y, x))); g_esp += 4; }
void sub_0060E580(void) { memset(GPTR(MEM32(g_esp + 4)), (int)MEM32(g_esp + 8), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }
void sub_00407CE8(void) { int32_t id = (int32_t)MEM32(g_esp + 4); g_eax = id < 30 ? (uint32_t)id : ~0u; g_ecx = g_edx = 78; g_esp += 8; }
enum { WORDS = 16 * 17 + 9 + 8 + 6 + 40 + 24 * 2 };
static uint32_t before[WORDS], after[WORDS], now[WORDS];
static void keep(uint32_t *to, int back) {
    uint32_t n = 0;
#define WORD(at) do { if (back) MEM32(at) = to[n]; else to[n] = MEM32(at); ++n; } while (0)
    for (uint32_t i = 0; i < 16 * 17; ++i) WORD(0xB85D28 + 4 * i);
    for (uint32_t i = 0; i < 9; ++i) WORD(0x8860A9C + 4 * i);
    for (uint32_t i = 0; i < 5; ++i) WORD(0x6D6A5C + 4 * i);
    for (uint32_t i = 0; i < 3; ++i) WORD(0x1BC98F0 + 4 * i);
    for (uint32_t i = 0; i < 40; ++i) WORD(NUMBERS + 4 * i);
    for (uint32_t i = 0; i < 24; ++i) { WORD(LIGHTS + 0x108 * i + 0x48); WORD(LIGHTS + 0x108 * i + 0x4C); }
    while (n < WORDS) to[n++] = 0;
}
static uint32_t some(uint32_t odd) { return bits_of(coordinate(odd)); }
static void variable(uint32_t name, uint32_t slot, float v) { MEM32(name) = slot; MEM32(0x87E1998 + 4 * slot) = bits_of(v); }
static void camera(uint32_t odd) {
    static const float wide[] = {60.0f, 75.0f, 90.0f, 45.5f};
    variable(0x877DEC0, 1, below(9) ? 4.0f : 8.0f); variable(0x877DEBC, 2, wide[below(4)]); variable(0x877D2A0, 3, below(9) ? 1.0f : 1.25f);
    if (odd && below(5) == 0) MEM32(0x87E1998 + 4 * (1 + below(3))) = some(odd);
    for (int i = 0; i < 3; ++i) { MEM32(0x6D69E0 + 4 * i) = some(odd); MEM32(0x6D6A50 + 4 * i) = bits_of((float)(int)below(600) * 0.01f - 3.0f); }
    if (odd && below(5) == 0) MEM32(0x6D6A50 + 4 * below(3)) = some(odd);
}
static void light(uint32_t i, uint32_t odd) {
    uint32_t at = LIGHTS + 0x108 * i;
    for (int k = 0; k < 3; ++k) { MEM32(at + 4 * k) = some(odd); MEM32(at + 0x30 + 4 * k) = bits_of((float)(int)(below(201) - 100u) * 0.01f); }
    MEM32(at + 0x48) = below(5) ? bits_of((float)below(120)) : 0; MEM32(at + 0x4C) = below(5) ? bits_of((float)below(120)) : 0;
    MEM32(at + 0x50) = below(2) ? 0 : some(odd); MEM32(at + 0x54) = bits_of(odd && below(5) == 0 ? coordinate(odd) : (float)(1 + below(2000)));
    MEM32(at + 0x88) = below(3) ? 0 : below(3) ? below(34) : rnd(); MEM32(at + 0x8C) = (rnd() & ~0x44u) | (below(3) ? 0 : 4) | (below(12) ? 0 : 0x40);
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, odd = 0, spent[2] = {0, 0};
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x88633E4) = MEM32(0x88633F4) = 1;
    g_fpu_cw = 0x27F;
    MEM32(0x6BAF08 + 0x0C) = LIGHTS; MEM32(0x4AD1460) = ITEMS; MEM32(0x1BC98F0) = NUMBERS; MEM32(0x1BC98F4) = 40; MEM32(0x1BC98F8) = 0;
    MEM32(0x1BB2074) = rnd();
    for (int i = 0; i < 3; ++i) MEM32(0x87810F8 + 4 * i) = some(0);
    for (uint32_t i = 0; i < 30 * 0x484 / 4; ++i) MEM32(ITEMS + 4 * i) = bits_of((float)(int)(below(201) - 100u) * 0.01f);
    for (uint32_t i = 0; i < 24; ++i) light(i, 0);
    camera(0);
    MEM32(0x6D6A5C) = bits_of(1.309f); MEM32(0x6D6A60) = bits_of(1.3333334f); MEM32(0x6D6A64) = bits_of(1.0f); MEM32(0x6D6A68) = bits_of(1.3f); MEM32(0x6D6A6C) = bits_of(1.74f);
    for (uint32_t c = 0; c < cases; ++c) {
        uint32_t f = cost ? c & 3 : below(5);
        if (!cost) {
            odd = below(40) ? odd : below(4) == 0 ? 9 : 0;
            if (below(12) == 0) camera(odd);
            if (below(8) == 0) {                                        /* one number of the camera, back again the next time */
                static uint32_t was[8];
                static const uint32_t numbers[8] = {0x6D69E0, 0x6D69E4, 0x6D69E8, 0x6D6A50, 0x6D6A54, 0x6D6A58, 0x87E199C, 0x87E19A0};
                uint32_t k = below(8), old = MEM32(numbers[k]);
                MEM32(numbers[k]) = was[k] ? was[k] : bits_of(k == 7 ? 70.0f : k == 6 ? 6.0f : k > 2 ? 0.25f : 17.0f);
                was[k] = old;
            }
            if (below(5) == 0) light(below(24), odd);
            if (below(4) == 0) {                                        /* only one thing of a light changes, perhaps back again */
                uint32_t at = LIGHTS + 0x108 * below(24);
                static uint32_t was[4];
                switch (below(6)) {
                    case 0: MEM32(at + 0x8C) ^= 4; break;
                    case 1: MEM32(at + 0x48) = MEM32(at + 0x4C) = 0; break;
                    case 2: MEM32(at + 0x88) = below(2) ? 0 : 1 + below(29); break;
                    case 3: MEM32(at + 0x54) = bits_of((float)(1 + below(3))); break;
                    default: { uint32_t field = at + (below(2) ? 0x30 : 0) + 4 * below(3), k = below(4), old = MEM32(field); MEM32(field) = was[k]; was[k] = old; }
                }
            }
            if (below(200) == 0) g_fpu_cw = g_fpu_cw == 0x27F ? 0x37F : 0x27F;
            if (below(100) == 0) MEM32(0x6DC890) ^= 1;
            if (below(300) == 0) MEM32(0x88633E4) ^= 1;
            if (below(20) == 0) MEM32(ITEMS + 0x484 * below(30) + 0x28 + 4 * below(9)) = some(odd);
            if (below(60) == 0) MEM32(0x1BC98F4) = below(41);
            if (f == 4) f = below(2) ? 1 : 2;
            if (f == 1 && (int32_t)MEM32(0x1BC98F8) > 34) f = 2;
            if (f == 1 && (int32_t)MEM32(0x1BC98F8) >= (int32_t)MEM32(0x1BC98F4) - 2) f = 0;     /* the lifted body would ask for memory */
            if (f == 2 && (int32_t)MEM32(0x1BC98F8) < 3) f = 1 * ((int32_t)MEM32(0x1BC98F4) > 2);
            for (uint32_t i = 0; i < 16 * 17; ++i) if (f == 3 ? (i < 64 || i >= 80) && (i < 64 || below(2)) : 1) if (!(f == 3 && i >= 64 && i < 80)) MEM32(0xB85D28 + 4 * i) = rnd() & 0xBFFFFFFFu;
            for (uint32_t i = 0; i < 9; ++i) MEM32(0x8860A9C + 4 * i) = rnd();
        }
        MEM32(0x6BAF08 + 0xCC) = cost ? c >> 2 & 15 : below(24);
        nc_regs in, a, b;
        const char *why;
        keep(before, 0);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        MEM32(SP) = 0xDEAD0000u; sums = 0;
        if (f == 0) { BEGIN(0); sub_00405A10__lifted(); END(0); } else if (f == 1) { BEGIN(2); sub_004012A3__lifted(); END(2); } else if (f == 2) { BEGIN(4); sub_004034EF__lifted(); END(4); } else { BEGIN(6); sub_00409BD3__lifted(); END(6); }
        nc_save(&a);
        spent[0] += sums;
        keep(after, 0); keep(before, 1);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; sums = 0;
        if (f == 0) { BEGIN(1); sub_00405A10(); END(1); } else if (f == 1) { BEGIN(3); sub_004012A3(); END(3); } else if (f == 2) { BEGIN(5); sub_004034EF(); END(5); } else { BEGIN(7); sub_00409BD3(); END(7); }
        nc_save(&b);
        spent[1] += sums;
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        keep(now, 0);
        for (int i = 0; i < WORDS && !why; ++i) if (now[i] != after[i] && !same_float(now[i], after[i])) why = "memory";
        if (why && ++bad < 9) printf("case %u of %u: %s\n", c, f, why);
    }
    printf("%u calls, %u functions of the C library in the lifted bodies, %u in the native ones, %u mismatches\n", cases, spent[0], spent[1], bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("matrix_memo", HARNESS, NAMES, ["matrix_memo.c"], ["the camera", "a lens for the hand", "back to the lens of the world", "a light, 16 in turn"], cases=200000, cost_cases=4000,
        plain=["sub_004060C3", "sub_00403689", "sub_00406677", "sub_0040679E", "sub_00404C73", "sub_004016D1", "sub_00401528", "sub_005E96F0", "sub_004076B2", "sub_0040A5B5", "sub_00401299",
               "sub_0040A6EB", "sub_00408107"])
