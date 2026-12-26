"""android/native/place_emitters.c (0x5242E0) against the lifted body with its callees, aarch64 under qemu."""
from native_case import run

NAMES = ["sub_005242E0"]
HARNESS = r"""
#define WORLD 0x20000000u
#define SELF WORLD
#define FRUSTUM (WORLD + 0x100u)
#define PLACES (WORLD + 0x1000u)
#define OWN (WORLD + 0x3000u)
#define ALL (WORLD + 0x5000u)
#define EMITTERS (WORLD + 0x10000u)
#define END_OF_WORLD (WORLD + 0x80000u)
#define SP 0x90000u
void sub_005242E0(void);
void sub_005242E0__lifted(void);
static int cost, plain;                       /* plain: small whole numbers, so that distances are equal to radii */
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static void world(unsigned odd) {
    uint32_t emitters = cost ? 300 : below(20) ? below(350) : 0, id = 1 + below(3);
    plain = !cost && below(3) == 0;
    for (uint32_t i = 0; i < 0x10000; i += 4) MEM32(WORLD + i) = rnd();
    MEM32(0x76218C0) = PLACES; MEM32(0x4AD1460) = EMITTERS + 0x484; MEM32(0x4AD1470) = ALL; MEM32(0x4AD1478) = emitters;
    for (int i = -1; i < (int)emitters; ++i) {
        uint32_t at = EMITTERS + 0x484 * (i + 1);
        if (i >= 0) { MEM32(ALL + 4 * i) = id; id += below(12) ? 1 + below(3) : 0; }
        for (int k = 0; k < 0x484; k += 4) MEM32(at + k) = rnd();
        MEM32(at + 0xA8) = (rnd() & 0xF0000000u) | (below(4) ? 0 : 0x8000000u) | (below(9) ? 0 : 0x10u << below(3)) | below(8);
        for (int k = 0; k < 3; ++k) put(at + 0x64 + 4 * k, coordinate(odd));
        if (plain) for (int k = 0; k < 3; ++k) put(at + 0x64 + 4 * k, (float)((int)below(9) - 4));
        put(at + 0x340, plain ? (float)below(5) : below(20) ? (float)(int)below(500) : coordinate(odd)); put(at + 0x364, plain ? (below(9) ? (float)below(5) : NAN) : below(20) ? (float)(int)below(500) : coordinate(odd));
        MEM32(at + 0x464) = below(3) ? below(6) : below(2) ? (uint32_t)-1 : rnd();
    }
}
static uint32_t place_of(unsigned odd) {
    uint32_t n = cost ? 30 : below(12) ? below(50) : (uint32_t)-(int)below(2), known = MEM32(0x4AD1478), place = below(4);
    MEM32(PLACES + 0x564 * place + 0x1EC) = OWN; MEM32(PLACES + 0x564 * place + 0x1F4) = n;
    for (uint32_t i = 0; (int32_t)i < (int32_t)n; ++i) MEM32(OWN + 4 * i) = known && (cost || below(12)) ? MEM32(ALL + 4 * below(known)) : (uint32_t)(int)below(700) - 2;
    for (int i = 0; i < 6; ++i) {
        float a = (float)((int)below(201) - 100) * 0.01f, b = (float)((int)below(201) - 100) * 0.01f;
        put(FRUSTUM + 16 * i, a); put(FRUSTUM + 16 * i + 4, b); put(FRUSTUM + 16 * i + 8, 1.0f - fabsf(a)); put(FRUSTUM + 16 * i + 12, -fabsf(coordinate(odd)));
        if (plain) { for (int k = 0; k < 3; ++k) put(FRUSTUM + 16 * i + 4 * k, k == i / 2 ? i % 2 ? 1.0f : -1.0f : 0.0f); put(FRUSTUM + 16 * i + 12, -(float)below(4)); }
    }
    MEM32(SELF + 0x1C) = below(6);
    for (int i = 0; i < 3; ++i) MEM8(SELF + 0x5C + i) = below(4);
    return place;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, changed = 0, seen = 0;
    enum { SIZE = END_OF_WORLD - WORLD };
    static uint8_t before[SIZE], want[SIZE];
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        unsigned odd = c / 50 % 3 ? 0 : 40;
        if (c % 50 == 0) world(odd);
        uint32_t place = place_of(odd), frustum = below(5) ? FRUSTUM : 0, count = rnd(), count_a;
        g_eax = rnd(); g_ecx = SELF; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = place; MEM32(SP + 8) = frustum; MEM32(0x877C6D0) = count;
        nc_save(&in);
        memcpy(before, GPTR(WORLD), SIZE);
        if (cost) BEGIN(0);
        sub_005242E0__lifted();
        if (cost) END(0);
        nc_save(&a);
        count_a = MEM32(0x877C6D0); MEM32(0x877C6D0) = count;
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE);
        changed += memcmp(want, before, SIZE) != 0; seen += count != count_a;
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = place; MEM32(SP + 8) = frustum;
        if (cost) BEGIN(1);
        sub_005242E0();
        if (cost) END(1);
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (!why && memcmp(want, GPTR(WORLD), SIZE)) why = "memory";
        if (!why && count_a != MEM32(0x877C6D0)) why = "counter";
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u visits, %u with new distances, %u with a counted emitter, %u mismatches\n", cases, changed, seen, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("place_emitters", HARNESS, NAMES, ["place_emitters.c"], ["one visit"], cases=30000, cost_cases=400,
        plain=["sub_00407CE8", "sub_0040BEDD", "sub_0040619A"])
