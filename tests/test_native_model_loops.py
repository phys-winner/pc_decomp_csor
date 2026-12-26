"""android/native/model_loops.c (0x52BBB0, 0x5722D0, 0x5E2F40) against the lifted bodies, aarch64 under an emulator: up to 60 models with all states, flags,
places and healths. The functions they call are stand-ins: they log registers, arguments and boxes, answer from the log, and now and then
change the table under the loop (a state, a place, the number of models)."""
from native_case import run

NAMES = ["sub_0052BBB0", "sub_005722D0", "sub_005E2F40"]
HARNESS = r"""
#define MODELS 0x20000000u
#define MODEL 0x1F8Cu
#define KINDS 0x20100000u
#define KIND 0x2E78u
#define PLACES 0x20200000u
#define PLACE 0x564u
#define WORLD 0x20300000u
#define BODIES 0x20301000u
#define VECTOR 0x20310000u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t said[6000], first_said[6000], logged, mix, count, cost, moved, lines, kind_of_case;
static void note(uint32_t v) { if (logged < 6000) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void note_floats(uint32_t at, int n) { for (int i = 0; i < n; ++i) { float f = float_of(MEM32(at + 4 * i)); note(f == f ? bits_of(f) : 0x7FC00000u); } }
static float some(uint32_t shift) { return kind_of_case && (mix >> shift & 15) == 3 ? NAN : (float)((int32_t)(mix << shift) >> 20) * 0.125f; }
static void done(uint32_t arguments) { g_ecx = g_edx = mix; g_esp += 4 + 4 * arguments; }
static void meddle(void) {
    if (cost || mix % 7) return;
    uint32_t at = MODELS + MODEL * ((mix >> 8) % 60);
    switch (mix >> 20 & 3) { case 0: MEM32(at + 0xC6C) = mix >> 24 & 3; break; case 1: MEM32(at + 0xC7C) = (mix >> 24 & 7) - 1; break; case 2: MEM32(at + 0x17C) ^= mix; break; default: MEM32(0x8782C2C) = (mix >> 22) % 61; }
}
void sub_00406348(void) { uint32_t to = MEM32(g_esp + 4); note(1); note(g_ecx); note(g_esp); note(to); for (int i = 0; i < 6; ++i) MEM32(to + 4 * i) = bits_of(some(i)); g_eax = mix; done(1); }
void sub_00402AEF(void) { uint32_t to = MEM32(g_esp + 4); note(2); note(g_ecx); note(g_esp); note(to); for (int i = 0; i < 6; ++i) MEM32(to + 4 * i) = bits_of(some(i)); meddle(); g_eax = mix; done(1); }
void sub_0040353A(void) { note(3); note(g_ecx); note(g_esp); for (int i = 4; i < 16; i += 4) note(MEM32(g_esp + i)); note_floats(MEM32(g_esp + 4), 6); note(MEM32(0x87E1998 + 4 * MEM32(0x877D0E0))); meddle(); g_eax = mix; done(3); }
void sub_0040465B(void) { note(4); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); meddle(); g_eax = mix; done(1); }
void sub_00404EA3(void) {
    note(5); note(g_ecx); note(g_esp);
    for (int i = 4; i < 28; i += 4) note(MEM32(g_esp + i));
    note_floats(MEM32(g_esp + 8), 3);
    for (int i = 0; i < 3; ++i) MEM32(MEM32(g_esp + 12) + 4 * i) = bits_of(some(i));
    for (int k = 16; k < 28; k += 4) MEM32(MEM32(g_esp + k)) = bits_of(some(k - 12));
    ++moved; meddle(); g_eax = mix; done(6);
}
void sub_0040623F(void) { note(6); note(g_ecx); note(g_esp); note_floats(g_ecx + 0x1DFC, 3); note_floats(g_ecx + 0x1E5C, 1); meddle(); g_eax = mix; done(0); }
void sub_00409D68(void) { note(7); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); g_eax = mix & 7 ? BODIES + 0xAC * 3 : 0; done(1); }
void sub_00403EEA(void) {
    uint32_t to = mix & 1 ? VECTOR : MEM32(g_esp + 4);
    note(8); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4));
    for (int i = 0; i < 3; ++i) MEM32(to + 4 * i) = mix >> 8 & 3 ? MEM32(g_ecx + 0x7C + 4 * i) : mix >> 10 & 1 ? bits_of(float_of(MEM32(g_ecx + 0x7C + 4 * i)) + 1e-24f * (mix >> (12 + i) & 1)) : bits_of(some(i));
    g_eax = to; done(1);
}
/* 0x5E2F40: the line passes far from the model */
void sub_0040BECE(void) { uint32_t to = MEM32(g_esp + 4); note(9); note(g_ecx); note(g_esp); for (int i = 0; i < 5; ++i) MEM32(to + 4 * i) = bits_of((float)i); g_eax = to; done(1); }
void sub_004099E4(void) { note(10); note(g_esp); note_floats(MEM32(g_esp + 12), 3); fp_push(1e30); ++lines; g_eax = mix; done(0); }
enum { FIELDS = 7 };
static const uint32_t fields[FIELDS] = {0xC6C, 0xC7C, 0x17C, 0x1DFC, 0x1E00, 0x1E04, 0x1E5C};
static uint32_t before[60 * FIELDS + 40], after[60 * FIELDS + 40];
static void keep(uint32_t *to, int back) {
    uint32_t n = 0;
#define WORD(at) do { if (back) MEM32(at) = to[n]; else to[n] = MEM32(at); ++n; } while (0)
    for (uint32_t i = 0; i < 60; ++i) for (int k = 0; k < FIELDS; ++k) WORD(MODELS + MODEL * i + fields[k]);
    for (uint32_t i = 0; i < 30; ++i) WORD(BODIES + 0xAC * i + 0x10);
    WORD(0x8782C2C); WORD(0x87BA62C); WORD(0x87E1998 + 20);
    while (n < 60 * FIELDS + 40) to[n++] = 0;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, boxes = 0, watched = 0;
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (uint32_t c = 0; c < cases; ++c) {
        if (cost ? c == 0 : 1) {
            count = cost ? 60 : below(20) ? 1 + below(60) : 0; kind_of_case = !cost && below(3) == 0;
            MEM32(0x8782C24) = MODELS; MEM32(0x8782C14) = KINDS; MEM32(0x76218C0) = PLACES; MEM32(0x877D0E0) = 5;
            for (uint32_t i = 0; i < 12; ++i) MEM32(KINDS + KIND * i + 0x2E68) = rnd() & (below(3) ? ~0x10u : ~0u);
            for (uint32_t i = 0; i < 8; ++i) MEM32(PLACES + PLACE * i + 0x10C) = below(3) ? rnd() & 0xFFFF00FFu : rnd();
            for (uint32_t i = 0; i < 60; ++i) {
                uint32_t at = MODELS + MODEL * i;
                MEM32(at + 0x10) = below(4) ? bits_of((float)below(100)) : below(2) ? 0 : bits_of(below(2) && kind_of_case ? NAN : -5.0f);
                MEM32(at + 0x17C) = rnd() & (below(4) ? ~0x20u : ~0u) & (below(4) ? ~0x1000u : ~0u); MEM32(at + 0x164) = below(12);
                MEM32(at + 0xC6C) = below(6); MEM32(at + 0xC7C) = below(5) ? below(8) : ~0u - below(3);
                MEM32(at + 0xD24) = rnd(); MEM32(at + 0x244) = rnd();
                for (int k = 0; k < 4; ++k) MEM32(at + (k < 3 ? 0x1DFC + 4 * k : 0x1E5C)) = bits_of(coordinate(kind_of_case ? 9 : 0));
            }
            MEM32(WORLD + 4) = WORLD + 0x100; MEM32(WORLD + 0x114) = BODIES; MEM32(WORLD + 0x11C) = cost ? 30 : below(31);
            for (uint32_t i = 0; i < 30; ++i) { MEM32(BODIES + 0xAC * i + 0x10) = rnd(); for (int k = 0; k < 3; ++k) MEM32(BODIES + 0xAC * i + 0x7C + 4 * k) = below(2) ? 0 : bits_of(coordinate(0)); }
        }
        MEM32(0x8781074) = below(3) ? bits_of((float)below(3)) : bits_of(kind_of_case ? NAN : -1.0f);
        for (int f = 0; f < 3; ++f) {
            nc_regs in, a, b;
            const char *why;
            uint32_t index = below(count ? count : 1), all, start = rnd();
            MEM32(0x8782C2C) = count; MEM32(0x8781070) = rnd(); MEM32(0x87BA62C) = below(2) ? rnd() : rnd() & ~255u; MEM32(0x87BA628) = rnd(); MEM32(0x87B8D7C) = rnd(); MEM32(0x87E1998 + 20) = rnd();
            keep(before, 0);
            g_eax = rnd(); g_ecx = WORLD; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
            nc_save(&in);
            MEM32(SP) = 0xDEAD0000u; logged = 0; mix = start;
            MEM32(SP + 4) = index;
            if (f == 2) { BEGIN(4); sub_005E2F40__lifted(); END(4); } else if (f) { BEGIN(2); sub_005722D0__lifted(); END(2); } else { BEGIN(0); sub_0052BBB0__lifted(); END(0); }
            nc_save(&a);
            all = logged; memcpy(first_said, said, sizeof said);
            for (uint32_t i = 0; i < all && i < 6000; ++i) { boxes += said[i] == 0x3; watched += said[i] == 0x8; }
            keep(after, 0); keep(before, 1);
            nc_load(&in);
            MEM32(SP) = 0xDEAD0000u; logged = 0; mix = start;
            MEM32(SP + 4) = index;
            if (f == 2) { BEGIN(5); sub_005E2F40(); END(5); } else if (f) { BEGIN(3); sub_005722D0(); END(3); } else { BEGIN(1); sub_0052BBB0(); END(1); }
            nc_save(&b);
            a.eax = b.eax = 0;
            why = nc_differs(&a, &b);
            if (!why && (all != logged || memcmp(first_said, said, 4 * (all < 6000 ? all : 6000)))) why = "log";
            keep(before, 0);
            for (int i = 0; i < 60 * FIELDS + 40 && !why; ++i) if (!same_float(before[i], after[i]) && before[i] != after[i]) why = "memory";
            if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
        }
    }
    printf("%u cases of 3, %u boxes, %u models moved, %u bodies watched, %u lines, %u mismatches\n", cases, boxes, moved, watched, lines, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("model_loops", HARNESS, NAMES, ["model_loops.c"], ["boxes of 60 models", "60 models before the physics", "a line against one model"], cases=12000, cost_cases=300,
        plain=["sub_0040A6B9", "sub_00406EC9", "sub_0040BBC2"])
