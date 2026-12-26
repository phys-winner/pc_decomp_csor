"""android/native/object_data.c (0x5B2920) against the lifted body, aarch64 under qemu. Only the kinds that the native one handles:
the others and the errors run in the lifted function (their callees abort the test when they are reached without being expected)."""
from native_case import run

NAMES = ["sub_005B2920"]
HARNESS = r"""
#define WORLD 0x20000000u
#define REQUEST WORLD
#define PARTICLES (WORLD + 0x1000u)
#define OBJECTS (WORLD + 0x240000u)
#define CHARACTERS (WORLD + 0x260000u)
#define KINDS (WORLD + 0x280000u)
#define VARIABLES 0x87E1998u
#define FIXED 0x1BC0EA0u
#define SP 0x90000u
void sub_005B2920(void);
void sub_005B2920__lifted(void);
static uint32_t errors;
void sub_0060EA60(void) { g_esp += 4; }                    /* __security_check_cookie */
void sub_004035BC(void) { errors += MEM32(g_esp + 8) + MEM32(g_esp + 16); g_esp += 4; g_eax = g_ecx = g_edx = 7; }
static uint32_t some_float(void) { return below(200) == 0 ? 0x7FC00000u | rnd() & 0x3FFFFF : below(300) == 0 ? rnd() : bits_of(coordinate(below(3) ? 0 : 20)); }
static void fill(uint32_t at, uint32_t size) { for (uint32_t i = 0; i < size; i += 4) MEM32(at + i) = below(5) ? some_float() : rnd(); }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, seen[43] = {0}, wrong = 0;
    static const uint32_t kinds[] = {1, 19, 20, 22, 28, 30, 29, 2, 2};
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    fill(PARTICLES, 0x23F000); fill(OBJECTS, 0x10000); fill(FIXED, 0x114 * 0x82); fill(CHARACTERS, 8076 * 12); fill(KINDS, 11896 * 4);
    MEM32(0x8782C24) = CHARACTERS; MEM32(0x8782C2C) = 12; MEM32(0x8782C14) = KINDS;
    for (int i = 0; i < 12; ++i) MEM32(CHARACTERS + 8076 * i + 0x164) = below(4), MEM32(CHARACTERS + 8076 * i + 0x68) = below(2) ? ~0u : below(3), MEM32(CHARACTERS + 8076 * i + 0xD0) = below(4);
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t kind = cost ? (c & 1 ? 2 : 28) : kinds[below(9)], slot = below(300), at = 300 + below(300), before[64], want[64], number;
        float index = cost || kind == 22 ? (float)below(200) : below(30) == 0 ? (float)((int)below(9) - 4) : kind == 20 ? (float)below(140) : (float)below(0x2002);
        if (!cost && below(4) == 0 && index >= 0.0f) index += 0.75f;
        if ((kind == 28 || kind == 30) && index < 0.0f) index = 0.0f;
        if (kind == 1 && below(9) == 0) index = NAN;
        if (kind == 2) index = cost ? (float)below(12) : (float)((int)below(16) - 2) + (below(3) ? 0.0f : 0.5f);
        MEM32(REQUEST + 4) = kind; MEM32(REQUEST + 0x1C) = 0x1234;
        MEM32(0x1BC0E7C) = PARTICLES; MEM32(0xB90068) = OBJECTS; MEM32(0x877D21C) = at; MEM32(0x877D2B8) = slot; MEM32(0x87BDF0C) = rnd();
        for (int i = 0; i < 3; ++i) MEM32(0x6D69E0 + 4 * i) = some_float();
        for (int i = 0; i < 4; ++i) MEM32(0x6D6A50 + 4 * i) = some_float();
        MEM32(VARIABLES + 4 * at) = bits_of(index);
        for (int i = 0; i < 64; ++i) before[i] = MEM32(VARIABLES + 4 * (slot + i)) = i + slot == at ? bits_of(index) : rnd();
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = REQUEST;
        nc_save(&in);
        errors = 0;
        if (cost) { if (kind == 2) BEGIN(2); else BEGIN(0); }
        sub_005B2920__lifted();
        if (cost) { if (kind == 2) END(2); else END(0); }
        nc_save(&a);
        uint32_t errors_a = errors;
        number = MEM32(0x87BDF0C); seen[kind]++; wrong += errors != 0;
        memcpy(want, GPTR(VARIABLES + 4 * slot), 256); memcpy(GPTR(VARIABLES + 4 * slot), before, 256);
        MEM32(0x87BDF0C) = 0xFFFFFFFFu;
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = REQUEST;
        errors = 0;
        if (cost) { if (kind == 2) BEGIN(3); else BEGIN(1); }
        sub_005B2920();
        if (cost) { if (kind == 2) END(3); else END(1); }
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (!why && number != MEM32(0x87BDF0C)) why = "number of values";
        if (!why && errors != errors_a) why = "error report";
        for (int i = 0; i < 64 && !why; ++i) if (!same_float(want[i], MEM32(VARIABLES + 4 * (slot + i)))) why = "value";
        if (why && ++bad < 9) printf("case %u: %s (kind %u)\n", c, why, kind);
    }
    printf("%u requests (camera %u, characters %u, particles %u and %u, objects %u, user values %u, speeds %u, not handled %u), %u errors, %u mismatches\n", cases, seen[1], seen[2], seen[19], seen[20], seen[22], seen[28], seen[30], seen[29], wrong, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("object_data", HARNESS, NAMES, ["object_data.c"], ["user values of a particle", "character"], cases=100000, cost_cases=2000, plain=["sub_0060E4A0", "sub_00408D00", "sub_00406EC9", "sub_00402B94", "sub_004030FD"])
