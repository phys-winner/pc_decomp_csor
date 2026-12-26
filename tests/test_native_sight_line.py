"""android/native/sight_line.c (0x5E8090, 0x5E7B20) against the lifted bodies, aarch64 under an emulator. The line against all kinds of things: its
callees are stand-ins that log, answer from the log and change the state under it (models, the hit so far, the number of triggers). The line
against the triggers: 40 of them, points, balls and turned boxes around the line, with the lifted bodies of the geometry."""
from native_case import run

NAMES = ["sub_005E8090", "sub_005E7B20"]
HARNESS = r"""
#define SELF 0x20000000u
#define MODELS 0x20100000u
#define MODEL 0x1F8Cu
#define KINDS 0x20200000u
#define KIND 0x2E78u
#define PLACES 0x20300000u
#define PLACE 0x564u
#define TRIGGERS 0x20400000u
#define TRIGGER 0x648u
#define OBJECTS 0x20500000u
#define POINTS 0x20600000u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t said[4000], first_said[4000], logged, mix, cost, odd, asked, struck;
static void note(uint32_t v) { if (logged < 4000) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void note_floats(uint32_t at, int n) { for (int i = 0; i < n; ++i) { float f = float_of(MEM32(at + 4 * i)); note(f == f ? bits_of(f) : 0x7FC00000u); } }
static void done(uint32_t arguments) { g_eax = g_ecx = g_edx = mix; g_esp += 4 + 4 * arguments; }
static void meddle(void) {
    uint32_t at = MODELS + MODEL * ((mix >> 8) % 40);
    if (cost || mix % 5) return;
    switch (mix >> 20 & 7) {
        case 0: MEM32(at + 0xC6C) = mix >> 24 & 3; break; case 1: MEM32(at + 0xC7C) = (mix >> 24 & 7) - 1; break; case 2: MEM32(at + 0x17C) ^= mix; break;
        case 3: MEM32(0x8782C2C) = (mix >> 22) % 41; break; case 4: MEM32(0x6BD8A4) = (mix >> 22) % 41; break; case 5: MEM32(0x877D0E0) = mix >> 24 & 3; break;
        default: MEM32(SELF + 0x488) = mix >> 24 & 1 ? 0x100 : 0x80;
    }
}
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }                    /* _CIsqrt */
static void plain(uint32_t number, int arguments) { note(number); note(g_ecx); note(g_esp); for (int i = 1; i <= arguments; ++i) note(MEM32(g_esp + 4 * i)); meddle(); done(arguments); }
void sub_00405925(void) { note(1); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); note(MEM32(g_ecx + 0x20)); done(1); fp_push((double)(int32_t)mix * 0.0001); }
void sub_00407EB9(void) { note_floats(MEM32(g_esp + 4), 3); note_floats(MEM32(g_esp + 8), 3); for (int i = 0; i < 14; ++i) note(MEM32(g_ecx + 4 * i)); for (int i = 0; i < 3; ++i) note(MEM32(g_ecx + 0x50 + 4 * i)); note(MEM8(g_ecx + 0x5C)); plain(2, 3); }
void sub_0040A04C(void) {
    uint32_t line = g_ecx;
    note(MEM32(line + 0x50));
    plain(3, 1);
    MEM32(line) = mix & 3 ? 8 : mix >> 4 & 15;
    MEM32(line + 8) = (mix >> 8) % 12 - 2;
    for (int i = 0; i < 3; ++i) MEM32(line + 0x20 + 4 * i) = bits_of((float)(int32_t)(mix << i) * 0.001f);
}
void sub_00407E9B(void) { note_floats(0x6C19D0, 3); plain(4, 2); }
void sub_0040985E(void) { plain(5, 1); }
/* 0x5E2F40 and 0x5E27A0 look at the model first and return without a trace */
static int leaves(void) {
    uint32_t i = MEM32(g_esp + 4), model = MODELS + MODEL * i, state = MEM32(model + 0xC6C), place = MEM32(model + 0xC7C);
    if (((int32_t)place < 0 || !MEM8(PLACES + PLACE * place + 0x10D)) && state != 0 && state != 2 && state != 3 && MEM32(model + 0x17C) >> 12 & 1) return 0;
    g_eax = g_ecx = g_edx = 0x5555u; g_esp += 8;
    return 1;
}
void sub_00406096(void) { if (leaves()) return; ++asked; plain(6, 1); }
void sub_00403CC4(void) { if (leaves()) return; ++asked; plain(7, 1); }
void sub_004095E3(void) { plain(8, 4); }
void sub_0040A015(void) { plain(9, 4); }
void sub_004076E9(void) { note_floats(MEM32(g_esp + 4), 3); note_floats(MEM32(g_esp + 8), 3); plain(10, 3); g_eax = (mix >> 9) % 60 - 12; }
enum { WORDS = 0x720 / 4 + 40 * 3 + 40 + 16 };
static uint32_t before[WORDS], after[WORDS];
static void keep(uint32_t *to, int back) {
    uint32_t n = 0;
#define WORD(at) do { if (back) MEM32(at) = to[n]; else to[n] = MEM32(at); ++n; } while (0)
    for (uint32_t i = 0; i < 0x720; i += 4) WORD(SELF + i);
    for (uint32_t i = 0; i < 40; ++i) { WORD(MODELS + MODEL * i + 0xC6C); WORD(MODELS + MODEL * i + 0xC7C); WORD(MODELS + MODEL * i + 0x17C); WORD(TRIGGERS + TRIGGER * i + 0x1E8); }
    for (uint32_t i = 0; i < 12; i += 4) WORD(0x6C19D0 + i);
    WORD(0x877C68C); WORD(0x877C548); WORD(0x8782C2C); WORD(0x6BD8A4); WORD(0x877D0E0);
    while (n < WORDS) to[n++] = 0;
}
static float turn(void) { return (float)(int)(below(2001) - 1000u) * 0.001f; }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    static const uint32_t kinds[] = {0, 8, 0x10, 0x20, 0x40, 0x48, 0x80, 0x100, 0x200, 0x200000, 0x7FF, 0x2007FF};
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x88633F4) = 1;
    MEM32(0x8782C24) = MODELS; MEM32(0x8782C14) = KINDS; MEM32(0x76218C0) = PLACES; MEM32(0x6BD89C) = TRIGGERS; MEM32(0x76218B0) = OBJECTS;
    for (uint32_t c = 0; c < cases; ++c) {
        if (cost ? c == 0 : c % 8 == 0) {
            odd = !cost && below(4) == 0 ? 9 : 0;
            for (uint32_t i = 0; i < 12; ++i) MEM32(KINDS + KIND * i + 0x2E68) = rnd() & (below(3) ? ~0x10u : ~0u);
            for (uint32_t i = 0; i < 8; ++i) MEM32(PLACES + PLACE * i + 0x10C) = below(3) ? rnd() & 0xFFFF00FFu : rnd();
            for (uint32_t i = 0; i < 12; ++i) MEM32(OBJECTS + 0xC8 * i + 0x48) = below(44) - 2;
            for (uint32_t i = 0; i < 40; ++i) {
                uint32_t at = MODELS + MODEL * i, trigger = TRIGGERS + TRIGGER * i, shape = cost ? 0 : below(3);
                MEM32(at + 0x17C) = rnd() | (below(3) ? 0x1000 : 0); MEM32(at + 0x164) = below(12);
                MEM32(at + 0xC6C) = cost ? below(8) == 0 : below(6); MEM32(at + 0xC7C) = below(5) ? below(8) : ~0u - below(3);
                MEM32(trigger + 0x1E4) = (rnd() & ~0x1200u) | (shape ? 0x200 : 0) | (below(5) ? 0 : 0x1000); MEM32(trigger + 0x1EC) = below(8) - 1; MEM32(trigger + 0x1E8) = rnd();
                MEM32(trigger + 0x23C) = shape == 1 ? bits_of((float)below(400) - 5.0f) : below(20) ? 0 : 0x80000000u;
                if (odd && below(6) == 0) MEM32(trigger + 0x23C) = bits_of(coordinate(1));
                for (int k = 0; k < 9; ++k) MEM32(trigger + 0x1C + 4 * k) = bits_of(odd ? coordinate(odd) : below(4) ? turn() : (float)(k % 4 == 0));
                for (int k = 0; k < 3; ++k) { MEM32(trigger + 0x10 + 4 * k) = bits_of(below(9) || !odd ? turn() * 1000.0f : coordinate(odd)); MEM32(trigger + 0x214 + 4 * k) = bits_of((float)below(900)); }
            }
        }
        for (int f = 0; f < 2; ++f) {
            nc_regs in, a, b;
            const char *why;
            for (uint32_t i = 1; i < 3; ++i) MEM32(TRIGGERS - TRIGGER * i + 0x1E4) = below(2) ? 8 : rnd();      /* in front of the first: is never to be read */
            uint32_t all, start = rnd(), wanted = cost ? 0x7FF : kinds[below(12)], mask = below(3) ? 8 : rnd();
            if (!cost && below(4) == 0) wanted = rnd() & 0x2007FF;
            MEM32(0x8782C2C) = cost ? 40 : below(41); MEM32(0x6BD8A4) = cost ? 40 : below(41); MEM32(0x877D0E0) = below(4);
            for (int i = 0; i < 4; ++i) MEM32(0x87E1998 + 4 * i) = bits_of(below(6) ? (float)below(40) : odd ? NAN : -1.0f);
            for (uint32_t i = 0; i < 0x720; i += 4) MEM32(SELF + i) = rnd();
            MEM32(0x877C68C) = bits_of(coordinate(odd)); MEM32(0x877C548) = rnd();
            for (int i = 0; i < 3; ++i) {
                MEM32(SELF + 8 + 4 * i) = bits_of(odd && below(5) == 0 ? coordinate(odd) : below(9) ? turn() * 9000.0f : turn() * 3e12f); MEM32(SELF + 0xC8 + 4 * i) = below(12) ? bits_of(turn() * 9000.0f) : MEM32(SELF + 8 + 4 * i);
                MEM32(0x6D9068 + 4 * i) = rnd() & 0x7FFFFFFF; MEM32(0x6D9068 + 4 * i) &= 0x7F7FFFFFu;
                MEM32(POINTS + 4 * i) = bits_of(odd && below(9) == 0 ? coordinate(odd) : turn() * 2000.0f); MEM32(POINTS + 16 + 4 * i) = below(12) ? bits_of(turn() * 2000.0f) : MEM32(POINTS + 4 * i);
            }
            if (!cost && below(25) == 0) memcpy(GPTR(POINTS + 16), GPTR(POINTS), 12);       /* a line of no length */
            keep(before, 0);
            g_eax = rnd(); g_ecx = SELF; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
            nc_save(&in);
            for (int side = 0; side < 2; ++side) {
                keep(before, 1);
                nc_load(&in);
                MEM32(SP) = 0xDEAD0000u; logged = 0; mix = start;
                MEM32(SP + 4) = f ? POINTS : wanted; MEM32(SP + 8) = POINTS + 16; MEM32(SP + 12) = mask;
                if (f) { if (side) { BEGIN(3); sub_005E7B20(); END(3); } else { BEGIN(2); sub_005E7B20__lifted(); END(2); } }
                else { if (side) { BEGIN(1); sub_005E8090(); END(1); } else { BEGIN(0); sub_005E8090__lifted(); END(0); } }
                if (side) { nc_save(&b); break; }
                nc_save(&a);
                all = logged; memcpy(first_said, said, sizeof said);
                keep(after, 0);
                if (f) struck += a.eax != ~0u; else a.eax = 0;
            }
            if (!f) b.eax = 0;
            why = nc_differs(&a, &b);
            if (!why && (all != logged || memcmp(first_said, said, 4 * (all < 4000 ? all : 4000)))) why = "log";
            keep(before, 0);
            for (int i = 0; i < WORDS && !why; ++i) if (!same_float(before[i], after[i]) && before[i] != after[i]) why = "memory";
            if (why && !bad) for (uint32_t i = 0, n = 0; i < all && n < 6; ++i) if (first_said[i] != said[i]) { ++n; printf("log %u: %x %x\n", i, first_said[i], said[i]); }
            if (why && ++bad < 9) printf("case %u of %d: %s, kinds %x\n", c, f, why, wanted);
        }
    }
    printf("%u cases of 2, %u models asked, %u lines meet a trigger, %u mismatches\n", cases, asked, struck, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("sight_line", HARNESS, NAMES, ["sight_line.c"], ["a line against everything, 40 models, 5 of them there", "a line against 40 triggers that are points"], cases=40000, cost_cases=1000,
        plain=["sub_0060E4A0", "sub_00406EC9", "sub_00409728", "sub_004068E8", "sub_00403F94", "sub_00409750", "sub_0040AE16", "sub_00406D4D", "sub_005E2390", "sub_0040BDA2", "sub_004037AB",
               "sub_00408E18", "sub_0040369D", "sub_0040AC18", "sub_00404A11"])
