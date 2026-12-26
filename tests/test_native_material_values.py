"""android/native/material_values.c (0x480370, 0x4986C0) against the lifted bodies with their matrix leaves, aarch64 under qemu. The variables of
the effect are stand-ins that log the method, the arguments and the numbers behind the pointers."""
from native_case import run

NAMES = ["sub_00407E46", "sub_004071A3"]
HARNESS = r"""
#define WORLD 0x20000000u
#define EFFECT WORLD
#define LIST (WORLD + 0x200u)
#define OBJECTS (WORLD + 0x1000u)
#define TABLE (WORLD + 0x2000u)
#define LIGHTS (WORLD + 0x3000u)
#define SP 0x90000u
#define VARIABLES 0x87E1998u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t logged, kept[2000], mix, reports;
static int calm;
static void note(uint32_t a) { if (logged < 2000) kept[logged] = a; ++logged; mix = (mix ^ a) * 16777619u; mix ^= mix >> 13; }
static void number(uint32_t at) { uint32_t v = MEM32(at); note((v & 0x7FFFFFFFu) > 0x7F800000u ? 0x7FC00000u : v); }
#define SCRATCHED (g_eax = g_ecx = g_edx = mix)
static void unrest(void) { if (!calm && mix % 7 == 0) MEM32(0x6BAFD0) ^= 2; if (!calm && mix % 11 == 0) MEM32(0xB85DE8 + 4 * (mix >> 8 & 15)) = bits_of((float)(mix >> 16 & 7)); }
static void set_floats(void) { note(16); note(g_ecx); for (int i = 0; i < 3; ++i) number(MEM32(g_esp + 4) + 4 * i); number(g_esp + 8); g_esp += 12; unrest(); SCRATCHED; }
static void set_four(void) { note(24); note(g_ecx); for (int i = 0; i < 4; ++i) number(g_esp + 4 + 4 * i); g_esp += 20; unrest(); SCRATCHED; }
static void set_matrix(void) { note(32); note(g_ecx); for (int i = 0; i < 16; ++i) number(MEM32(g_esp + 4) + 4 * i); g_esp += 8; unrest(); SCRATCHED; }
static void set_array(void) { note(44); note(g_ecx); note(MEM32(g_esp + 4)); note(MEM32(g_esp + 8)); note(MEM32(g_esp + 12)); for (int i = 0; i < 8; ++i) number(MEM32(g_esp + 4) + 4 * i); g_esp += 16; SCRATCHED; }
static recomp_func_t of_object(uint32_t va) { return va == 0x1000u ? set_floats : va == 0x2000u ? set_four : va == 0x3000u ? set_matrix : va == 0x4000u ? set_array : NULL; }
#define PLAYED(name, n) void name(void) { note(n); note(MEM32(g_esp + 4)); SCRATCHED; g_esp += 4; }
PLAYED(sub_00406456, 1)
PLAYED(sub_004051D2, 2)
PLAYED(sub_00405AE7, 3)
void sub_00404DDB(void) { uint32_t to = MEM32(g_esp + 4); note(4); note(g_ecx); for (int i = 0; i < 4; ++i) MEM32(to + 4 * i) = bits_of((float)((mix >> i & 255) - 100) * 0.1f); SCRATCHED; g_eax = to; g_esp += 8; }
void sub_0060E030(void) { reports += g_st[0] != g_st[0]; g_st[0] = sqrt(g_st[0]); g_esp += 4; }
static void fill(uint32_t at, uint32_t count, unsigned odd) { for (uint32_t i = 0; i < count; ++i) MEM32(at + 4 * i) = bits_of(coordinate(odd)); }
static void call(int which, int cost) {
    switch (which) {
""" + "".join(f"    case {2 * i + k}: if (cost) BEGIN({2 * i + k}); {n + ('' if k else '__lifted')}(); if (cost) END({2 * i + k}); break;\n" for i, n in enumerate(NAMES) for k in (0, 1)) + r"""
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, all_notes[2] = {0};
    static const uint32_t names[] = {0, 3, 5, 2, 7, 14, 19, 18, 43, 21, 44, 30, 29, 25};
    static const uint32_t places[][2] = {{0xB85DE8, 16}, {0xB85E28, 16}, {0xB85E68, 16}, {0xB85EE8, 16}, {0xB86128, 16}, {0x6D69E0, 3}, {0x6D6A3C, 4}, {0x6DC9A4, 3}, {0x6DC894, 1}, {0x8826A88, 6}, {0x6B5584, 3}, {0xB887A4, 8}};
    int cost = calm = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = of_object;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(TABLE + 16) = 0x1000; MEM32(TABLE + 24) = 0x2000; MEM32(TABLE + 32) = 0x3000; MEM32(TABLE + 44) = 0x4000;
    MEM32(0x88633F4) = 1; MEM32(0x877DFE8) = 9; MEM32(0x6BAF14) = LIGHTS; MEM32(EFFECT + 0x9C) = LIST;
    for (uint32_t i = 0; i < 64; ++i) { MEM32(LIST + 4 * i) = OBJECTS + 16 * i; MEM32(OBJECTS + 16 * i) = TABLE; }
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why = NULL;
        uint32_t arguments[2] = {0xDEAD0000u, f ? rnd() : below(40) || cost ? EFFECT : 0}, first, flags, view[16], rows[9], want[9], said[2000], all, reported, marked;
        unsigned odd = cost || c % 3 ? 0 : 25;
        for (unsigned i = 0; i < sizeof places / sizeof *places; ++i) fill(places[i][0], places[i][1], odd);
        fill(LIGHTS, 264, odd);
        if (!cost && below(3) == 0) for (int i = 0; i < 16; ++i) MEM32(0xB85DE8 + 4 * i) = i % 5 ? below(4) << 31 : 0x3F800000u;
        if (!cost && below(6) == 0) MEM32(0xB85DE8 + 4 * below(16)) = bits_of(coordinate(3));
        MEM32(EFFECT + 0xAC) = 0x100 | (below(50) != 0 || 1); MEM32(EFFECT + 0x3C) = below(2); MEM32(EFFECT + 0x38) = marked = rnd();
        for (int i = 0; i < 64; ++i) MEM8(EFFECT + 0x40 + i) = 0;
        for (unsigned i = 0; i < sizeof names / 4; ++i) MEM8(EFFECT + 0x40 + names[i]) = (uint8_t)(cost ? (i < 7 || i == 8 ? i + 1 : 0) : below(2) ? 1 + below(60) : 0);
        MEM32(0x6BAFD4) = below(4); MEM32(0x6BAFD0) = flags = cost ? 2 : below(4) ? rnd() & (below(2) ? ~1u : ~0u) & (below(2) ? ~0x40u : ~0u) : 0;
        MEM32(0x6D9734) = below(3); MEM32(0x6D9730) = below(5); MEM32(VARIABLES + 36) = below(3) ? MEM32(0x67A14C) : bits_of((float)below(5));
        for (int i = 0; i < 9; ++i) MEM32(0xB862E0 + (i < 8 ? 0x24C4 + 4 * i : 0x34C4)) = rows[i] = rnd();
        memcpy(view, GPTR(0xB85DE8), 64);
        g_eax = rnd(); g_ecx = f ? 0xB862E0u : rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        first = mix = rnd(); logged = reports = 0;
        call(2 * f, cost);
        nc_save(&a);
        all = logged; all_notes[f] += all; reported = reports;
        memcpy(said, kept, sizeof said);
        for (int i = 0; i < 9; ++i) { uint32_t at = 0xB862E0 + (i < 8 ? 0x24C4 + 4 * i : 0x34C4); want[i] = MEM32(at); MEM32(at) = rows[i]; }
        uint32_t mark = MEM32(EFFECT + 0x38), then = MEM32(0x6BAFD0);
        MEM32(EFFECT + 0x38) = marked; MEM32(0x6BAFD0) = flags;
        memcpy(GPTR(0xB85DE8), view, 64);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        logged = reports = 0; mix = first;
        call(2 * f + 1, cost);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < all && i < 2000 && !why; ++i) if (said[i] != kept[i]) { why = "log"; printf("entry %u of %u: %x, lifted %x\n", i, all, kept[i], said[i]); }
        if (!why && all != logged) why = "number of calls";
        if (!why && reported != reports) why = "errors of the square root";
        if (!why && (mark != MEM32(EFFECT + 0x38) || then != MEM32(0x6BAFD0))) why = "mark";
        for (int i = 0; i < 9 && !why; ++i) if (!same_float(want[i], MEM32(0xB862E0 + (i < 8 ? 0x24C4 + 4 * i : 0x34C4)))) why = "rows";
        if (why && ++bad < 9) printf("case %u of %d: %s, flags %x\n", c, f, why, flags);
    }
    printf("%u cases of 2, %u %u notes, %u mismatches\n", cases, all_notes[0], all_notes[1], bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("material_values", HARNESS, NAMES, ["material_values.c"], ["an effect with 8 of the values", "rows of the light"], cases=20000, cost_cases=1000,
        plain=["sub_004040B1", "sub_0040718F", "sub_0040A9D4", "sub_00401528", "sub_004076B2", "sub_0040A209", "sub_0040A6EB", "sub_004032C9", "sub_00402C66", "sub_004048B3", "sub_00405B50", "sub_0060E4A0"])
