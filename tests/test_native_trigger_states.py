"""android/native/trigger_states.c (0x529C90) against the lifted body, aarch64 under an emulator: up to 16 triggers in open, closed and missing places,
fixed and on moving parts, with all flags, items, texts and sounds. The scripts (0x5AA710) and the question for an item (0x50EF60) are stand-ins:
they log their arguments and now and then change a trigger, a sound or the number of triggers."""
from native_case import run

NAMES = ["sub_00529C90"]
HARNESS = r"""
#define LIST 0x20000000u
#define TRIGGERS 0x20000100u
#define TRIGGER 0x648u
#define SOUNDS 0x20010208u          /* number -1 is played too: a trigger without a sound of its own that is told to run */
#define SOUND 0x208u
#define PLACES 0x20020000u
#define PLACE 0x564u
#define FRAMES 0x20030000u
#define ITEMS 0x20040000u
#define SP 0x90000u
void sub_00529C90(void); void sub_00529C90__lifted(void);
static uint32_t said[4000], first_said[4000], logged, mix, cost, texts;
static void note(uint32_t v) { if (logged < 4000) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static void field(uint32_t at, uint32_t which, uint32_t r) {
    switch (which % 11) {
    case 0: MEM32(at + 0x1E4) = r & 0x3FFF & ~(r >> 14 & 3 ? 0x800u : 0u); break;
    case 1: MEM32(at + 0x1E8) = r & 3 ? r >> 4 & 0x9F : 0; break;
    case 2: MEM32(at + 0x1EC) = r % 9 - 1; break;
    case 3: MEM32(at + 0x1F0) = r & 3 ? 0 : r >> 2 & 3; break;
    case 4: MEM32(at + 0x1F4) = r & 1 ? ~0u : r >> 1 & 3; break;
    case 5: MEM32(at + 0x1F8) = r & 1; break;
    case 6: MEM32(at + 0x1FC) = r % 3 - 1; break;
    case 7: MEM32(at + 0x200) = r % 3; break;
    case 8: MEM32(at + 0x204) = r & 1; break;
    case 9: MEM32(at + 0x208) = r % 3 ? r >> 4 & 7 : ~0u; break;
    default: MEM8(at + 0x240) = (uint8_t)(r & 1); MEM8(at + 0x241) = (uint8_t)(r >> 1 & 1); break;
    }
}
static void meddle(void) {
    uint32_t r = mix * 0x9E3779B1u;
    if (cost || mix % 5) return;
    if (r >> 28 == 0) MEM32(LIST + 8) = r % 17;
    else if (r >> 28 == 1) MEM32(SOUNDS + SOUND * (r & 7) + 0x200) = r >> 3 & 1;
    else if (r >> 28 == 2) put(0x8781080 + 4 * (r % 3), (float)(r >> 8 & 63));
    else field(TRIGGERS + TRIGGER * (r % 16), r >> 8, mix ^ r >> 5);
}
void sub_00406B7C(void) { note(1); note(g_esp); note(MEM32(g_esp + 4)); note(MEM32(g_esp + 8)); ++texts; meddle(); g_eax = g_ecx = g_edx = mix; g_esp += 4; }
void sub_00406D75(void) { note(2); note(g_esp); for (int i = 4; i < 20; i += 4) note(MEM32(g_esp + i)); meddle(); g_eax = mix; g_ecx = g_edx = mix; g_esp += 4; }
int main(int argc, char **argv) {
    enum { SIZE = 0x100 + 16 * TRIGGER, OUT = 9 * SOUND };
    static uint8_t before[SIZE], after[SIZE], sounds[OUT], sounds_after[OUT];
    static uint32_t variables[14 * 16], variables_after[14 * 16];
    static const uint32_t names[8] = {0x877D18C, 0x877D228, 0x877D078, 0x877D074, 0x877D070, 0x877D21C, 0x877D0E0, 0x877D17C};
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, player[3];
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        unsigned odd = cost || below(3) ? 0 : 40;
        uint32_t all, start = rnd();
        for (int i = 0; i < 8; ++i) MEM32(names[i]) = i == 7 ? below(4) : 16 * i;
        MEM32(LIST) = TRIGGERS; MEM32(LIST + 8) = cost ? 16 : below(17); MEM32(LIST + 0x10) = SOUNDS;
        MEM32(0x76218C0) = PLACES; MEM32(0x76218C8) = 6; MEM32(0x8776614) = ITEMS;
        for (int i = 0; i < 3; ++i) put(0x8781080 + 4 * i, coordinate(odd));
        for (uint32_t i = 0; i < 6; ++i) { MEM8(PLACES + PLACE * i + 0x10D) = below(6) == 0; MEM32(PLACES + PLACE * i + 0x238) = FRAMES; for (int k = 0; k < 3; ++k) put(PLACES + PLACE * i + 0xEC + 4 * k, coordinate(odd)); }
        for (uint32_t i = 0; i < 4 * 0x268; i += 4) put(FRAMES + i, below(4) ? (float)((int32_t)below(2001) - 1000) * 0.001f : coordinate(odd));
        for (uint32_t i = 0; i < 4; ++i) MEM32(ITEMS + 0x830 * i + 0x724) = below(2);
        for (uint32_t i = 0; i < 8; ++i) { MEM32(SOUNDS + SOUND * i + 0x200) = below(2); put(SOUNDS + SOUND * i + 0x204, below(9) ? below(2) ? 1.0f : -1.0f : coordinate(odd)); }
        for (uint32_t i = 0; i < 16; ++i) {
            uint32_t at = TRIGGERS + TRIGGER * i;
            for (uint32_t k = 0; k < TRIGGER; k += 4) put(at + k, coordinate(odd));
            for (uint32_t k = 0; k < 40; ++k) MEM8(at + 0x64 + k) = (uint8_t)(1 + below(255));
            MEM8(at + 0x64 + below(40)) = 0; MEM8(at + 0x8C) = 0; MEM8(at + 0x448) = (uint8_t)below(2); MEM8(at + 0x548) = (uint8_t)below(2); MEM32(at + 0x238) = rnd() >> 8;
            for (uint32_t k = 0; k < 11; ++k) field(at, k, rnd());
            if (cost) MEM32(at + 0x1E8) = 0, MEM32(at + 0x1F0) = 0, MEM32(at + 0x240) = 0;
        }
        g_eax = rnd(); g_ecx = LIST; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        for (int i = 0; i < 3; ++i) player[i] = MEM32(0x8781080 + 4 * i);
        memcpy(before, GPTR(LIST), SIZE); memcpy(sounds, GPTR(SOUNDS - SOUND), OUT); memcpy(variables, GPTR(0x87E1998), sizeof variables); memset(GPTR(0x880D9A4), 7, 400);
        MEM32(SP) = 0xDEAD0000u; logged = 0; mix = start;
        BEGIN(0); sub_00529C90__lifted(); END(0);
        nc_save(&a);
        all = logged; memcpy(first_said, said, sizeof said);
        memcpy(after, GPTR(LIST), SIZE); memcpy(sounds_after, GPTR(SOUNDS - SOUND), OUT); memcpy(variables_after, GPTR(0x87E1998), sizeof variables);
        static uint8_t texts_after[400]; memcpy(texts_after, GPTR(0x880D9A4), 400); memset(GPTR(0x880D9A4), 7, 400);
        memcpy(GPTR(LIST), before, SIZE); memcpy(GPTR(SOUNDS - SOUND), sounds, OUT); memcpy(GPTR(0x87E1998), variables, sizeof variables);
        for (int i = 0; i < 3; ++i) MEM32(0x8781080 + 4 * i) = player[i];
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; logged = 0; mix = start;
        BEGIN(1); sub_00529C90(); END(1);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first_said, said, 4 * (all < 4000 ? all : 4000)))) {
            why = "log";
            for (uint32_t i = 0; i < (all > logged ? all : logged) && bad < 3; ++i) if (i >= all || i >= logged || first_said[i] != said[i]) { printf("at %u, lifted %u words, native %u: %x, lifted %x; count %u, before it %x\n", i, all, logged, said[i], first_said[i], MEM32(LIST + 8), i > 1 ? said[i - 2] : 0); break; }
        }
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, after + i, 4); if (!same_float(w, MEM32(LIST + i)) && w != MEM32(LIST + i)) { why = "trigger"; if (bad < 8) printf("+%x: %x, lifted %x\n", i < 0x100 ? i : (i - 0x100) % TRIGGER, MEM32(LIST + i), w); } }
        for (uint32_t i = 0; i < OUT && !why; i += 4) { uint32_t w; memcpy(&w, sounds_after + i, 4); if (!same_float(w, MEM32(SOUNDS - SOUND + i)) && w != MEM32(SOUNDS - SOUND + i)) why = "sound"; }
        for (uint32_t i = 0; i < sizeof variables / 4 && !why; ++i) if (!same_float(variables_after[i], MEM32(0x87E1998 + 4 * i)) && variables_after[i] != MEM32(0x87E1998 + 4 * i)) why = "variables";
        if (!why && memcmp(texts_after, GPTR(0x880D9A4), 400)) why = "string";
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u texts run, %u mismatches\n", cases, texts / 2, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("trigger_states", HARNESS, NAMES, ["trigger_states.c"], ["16 triggers without a touch"], cases=40000, cost_cases=500,
        plain=["sub_004058FD", "sub_00408EA4", "sub_0040B893", "sub_00405CDB", "sub_0040401B"])
