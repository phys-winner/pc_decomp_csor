"""android/native/object_grid.c (0x5E77A0) against the lifted body, aarch64 under an emulator. Lists of objects around a line, with and without a body;
0x5E74D0 and its geometry are the lifted ones, the exact test behind the ball (0x5E4490) is a stand-in that logs and shortens the line."""
from native_case import run

HARNESS = r"""
#define SELF 0x20000000u
#define OBJECTS 0x20100000u
#define OBJECT 0x104u
#define TYPES 0x20200000u
#define TYPE 0xA4u
#define MODELS 0x20300000u
#define MODEL 0x8E5Cu
#define CONTAINER 0x20400000u
#define BODIES 0x20410000u
#define NUMBERS 0x20500000u
#define LISTS 0x4ACF430u
#define SP 0x90000u
enum { MANY = 300, WORDS = 0x720 / 4 };
void sub_005E77A0(void);
void sub_005E77A0__lifted(void);
static uint32_t said[4000], first_said[4000], logged, mix, cost, odd, met, asked_before, waits;
static void note(uint32_t v) { if (logged < 4000) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void note_floats(uint32_t at, int n) { for (int i = 0; i < n; ++i) { float f = float_of(MEM32(at + 4 * i)); note(f == f ? bits_of(f) : 0x7FC00000u); } }
static void done(uint32_t arguments) { g_eax = g_ecx = g_edx = mix; g_esp += 4 + 4 * arguments; }
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }                    /* _CIsqrt */
void sub_0040761C(void) { note(1); note(MEM32(g_esp + 4)); note(MEM32(g_esp + 8)); done(2); g_eax = mix % 8; }
void sub_004053F8(void) { note(2); note(g_ecx); done(1); g_eax = SELF + 0x800; for (int i = 0; i < 9; ++i) MEM32(SELF + 0x800 + 4 * i) = bits_of((float)(int32_t)(mix << i)); }
void sub_004022C5(void) { note(3); note_floats(g_ecx, 9); done(0); }
void sub_00407F31(void) { note(4); note_floats(g_ecx, 9); note_floats(g_esp + 4, 3); done(3); }
void sub_00404552(void) {
    ++met;
    note(5); note(g_esp); note(g_ecx); note(MEM32(g_esp + 4)); note_floats(MEM32(g_esp + 8), 9); note(MEM32(g_esp + 12)); note_floats(g_esp + 16, 1); note(MEM32(g_esp + 20)); note(MEM32(g_esp + 24));
    note(MEM32(g_ecx + 0x71C)); note_floats(g_ecx + 0xC8, 3);
    if (!(mix >> 5 & 3)) for (int i = 0; i < 3; ++i) MEM32(SELF + 0xC8 + 4 * i) = bits_of((float_of(MEM32(SELF + 8 + 4 * i)) + float_of(MEM32(SELF + 0xC8 + 4 * i))) * 0.5f);
    done(6);
}
static float turn(void) { return (float)(int)(below(2001) - 1000u) * 0.001f; }
int main(int argc, char **argv) {
    static uint32_t before[WORDS], after[WORDS];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0xB90068) = OBJECTS; MEM32(0xB90058) = TYPES; MEM32(0x87B8D7C) = CONTAINER; MEM32(CONTAINER + 0x14) = BODIES; MEM32(0x6BA474) = MODELS;
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t all, start = rnd(), n = 0, bodies = cost ? 200 : below(200), cells[4];
        float from[3], to[3], way[3], length = 0;
        odd = !cost && below(5) == 0 ? 9 : 0;
        for (uint32_t i = 0; i < 0x900; i += 4) MEM32(SELF + i) = rnd();
        for (int k = 0; k < 3; ++k) { from[k] = turn() * 3000.0f; to[k] = below(20) ? turn() * 3000.0f : from[k]; way[k] = to[k] - from[k]; length += way[k] * way[k]; }
        length = sqrtf(length);
        for (int k = 0; k < 3; ++k) {
            way[k] = cost || below(9) ? length ? way[k] / length : 0 : turn();
            MEM32(SELF + 8 + 4 * k) = bits_of(odd && !below(12) ? coordinate(odd) : from[k]);
            MEM32(SELF + 0xC8 + 4 * k) = bits_of(odd && !below(12) ? coordinate(odd) : to[k]);
            MEM32(SELF + 0x188 + 4 * k) = bits_of(odd && !below(12) ? coordinate(odd) : way[k]);
        }
        for (uint32_t i = 0; i < 12; ++i) MEM32(TYPES + TYPE * i + 0x40) = cost || below(4) ? 1 + below(9) : 0;
        for (uint32_t i = 0; i < 8; ++i) MEM32(MODELS + MODEL * i + 0x224) = bits_of(odd && !below(9) ? coordinate(odd) : (float)(1 + below(300)));
        for (uint32_t i = 0; i < bodies; ++i) {
            MEM32(BODIES + 0xAC * i) = 1 + 2 * i + (cost ? 0 : below(2));
            MEM32(BODIES + 0xAC * i + 0x10) = cost ? 0 : below(3) ? rnd() & ~0x24000000u : rnd();
        }
        MEM32(CONTAINER + 0x14 + 8) = bodies;
        MEM32(0x8781104) = below(2) ? 1 + below(2 * bodies + 1) : ~0u;
        for (uint32_t i = 0; i < MANY; ++i) {
            uint32_t at = OBJECTS + OBJECT * i;
            float along = turn() * 1.3f, beside = cost ? 900.0f : (float)below(600);
            MEM32(at + 12) = cost ? 0 : rnd() & (below(4) ? ~8u : ~0u); MEM32(at + 4) = below(12);
            MEM32(at + 0x78) = cost || below(9) ? MODELS + MODEL * below(8) : 0;
            MEM32(at + 0x3C) = below(cost ? 2 : 3) ? 1 + below(2 * bodies + 2) : below(5) ? ~0u - below(9) : 0;
            for (int k = 0; k < 3; ++k) {
                float middle = from[k] + (to[k] - from[k]) * along + turn() * beside + (cost ? 1500.0f : 0);
                MEM32(at + 0x18 + 4 * k) = bits_of(odd && !below(12) ? coordinate(odd) : middle);
                MEM32(at + 0x24 + 4 * k) = bits_of(turn() * 6.0f);
            }
        }
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t here = cost ? 12 : below(3) ? below(6) : below(8) ? 0 : 40 + below(20);
            if (n + here > 6000) here = 0;
            MEM32(LISTS + 32 * i) = NUMBERS + 2 * n; MEM32(LISTS + 32 * i + 8) = here || below(4) ? here : ~0u;
            while (here--) MEM16(NUMBERS + 2 * n++) = (uint16_t)below(MANY);
        }
        for (int k = 0; k < 2; ++k) {
            uint32_t first = below(16), size = cost ? 2 : below(4);
            if (cost && first > 13) first = 13;
            cells[2 * k] = cost || below(5) ? first : below(24) - 5; cells[2 * k + 1] = cells[2 * k] + size;
            if (!cost && below(20) == 0) cells[2 * k + 1] = cells[2 * k] - below(5);
        }
        for (uint32_t i = 0; i < WORDS; ++i) before[i] = MEM32(SELF + 4 * i);
        g_eax = rnd(); g_ecx = SELF; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        for (int side = 0; side < 2; ++side) {
            for (uint32_t i = 0; i < WORDS; ++i) MEM32(SELF + 4 * i) = before[i];
            nc_load(&in);
            MEM32(SP) = 0xDEAD0000u; logged = 0; mix = start;
            for (int k = 0; k < 4; ++k) MEM32(SP + 4 + 4 * k) = cells[k];
            if (side) { BEGIN(1); sub_005E77A0(); END(1); nc_save(&b); break; }
            BEGIN(0); sub_005E77A0__lifted(); END(0);
            nc_save(&a);
            all = logged; memcpy(first_said, said, sizeof said);
            for (uint32_t i = 0; i < WORDS; ++i) after[i] = MEM32(SELF + 4 * i);
        }
        waits += after[0x71C / 4] != before[0x71C / 4];
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first_said, said, 4 * (all < 4000 ? all : 4000)))) why = "log";
        for (uint32_t i = 0; i < WORDS && !why; ++i) if (MEM32(SELF + 4 * i) != after[i] && !same_float(MEM32(SELF + 4 * i), after[i])) why = "memory";
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u balls met, %u with a last model, %u mismatches\n", cases, met, waits, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("object_grid", HARNESS, ["sub_005E77A0"], ["object_grid.c"], ["a line past 108 objects in 9 lists, two thirds with a body"], cases=20000, cost_cases=300,
        plain=["sub_004010D7", "sub_00406389", "sub_004099E4", "sub_0040B258", "sub_00405EB1", "sub_00408EBD"])
