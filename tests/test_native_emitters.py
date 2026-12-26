"""android/native/emitters.c (0x525100, 0x5335D0) against the lifted bodies, aarch64 under an emulator: up to 24 emitters with all flags, places, blinking
times, objects and scripts. The small bodies it calls are the lifted ones; the large ones are stand-ins that log their registers and arguments,
answer from the log, and now and then change a field of an emitter, the number of emitters or a script variable. The stopwatch is a stand-in that
counts its calls since the reset and logs nothing: the native does not start it for emitters that are off."""
from native_case import run

NAMES = ["sub_00525100", "sub_005335D0"]
HARNESS = r"""
#define EMITTERS 0x20000000u
#define EMITTER 0x484u
#define PLACES 0x20100000u
#define PLACE 0x564u
#define FRAMES 0x20110000u
#define OBJECTS 0x20120000u
#define OBJECT 0x17FCu
#define THROWN 0x20140000u
#define IDS 0x20150000u
#define SP 0x90000u
#define VARIABLES 0x87E1998u
void sub_00525100(void); void sub_00525100__lifted(void); void sub_005335D0(void); void sub_005335D0__lifted(void);
void sub_0060E030(void) { if (g_st[0] != g_st[0]) ++*(uint32_t *)GPTR(0x20150100u); g_st[0] = sqrt(g_st[0]); g_esp += 4; }      /* _CIsqrt */
static const uint32_t names[13] = {0x877DD44, 0x877DCEC, 0x877DE58, 0x877D18C, 0x877DE98, 0x877D1A8, 0x877D228, 0x877D078, 0x877D210, 0x877D21C, 0x877D25C, 0x877D094, 0x877D090};
static uint32_t said[20000], first_said[20000], logged, mix, cost, made;
static void note(uint32_t v) { if (logged < 20000) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void note_floats(uint32_t at, int n) { for (int i = 0; i < n; ++i) { float f = float_of(MEM32(at + 4 * i)); note(f == f ? bits_of(f) : 0x7FC00000u); } }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static float some(uint32_t shift) { return (float)((int32_t)(mix << shift) >> 20) * 0.125f; }
static uint32_t flags_of(uint32_t r) {     /* mostly on, and what they are for is set */
    static const uint32_t rare[9] = {0x10, 0x20, 0x40, 0x10000000, 0x1000, 0x4000000, 0x100000, 0x80000, 0x4000};
    uint32_t f = r & 0x08FFEF8Fu & ~0x184000u;
    if (r >> 28 & 1) f &= ~0x08000007u;
    if ((r >> 29) == 0) f |= rare[(r >> 8) % 9];
    return f;
}
static void field(uint32_t at, uint32_t which, uint32_t r) {
    switch (which % 16) {
    case 0: MEM32(at + 0xA8) = flags_of(r); break;
    case 1: MEM32(at + 0x400) = r & 7; break;
    case 2: MEM32(at + 0x404) = r & 3; break;
    case 3: MEM32(at + 0x410) = r & 12 ? 0 : r & 3; break;
    case 4: MEM32(at + 0x418) = r % 7; break;
    case 5: MEM32(at + 0x424) = r & 3; break;
    case 6: MEM32(at + 0x344) = r >> 12; break;
    case 7: put(at + 0x348, (float)(r % 10) * 0.25f - 0.5f); break;
    case 8: MEM32(at + 0x464) = r % 5 - 1; break;
    case 9: put(at + 0x330, (float)(r % 6) * 0.25f - 0.25f); break;
    case 10: put(at + 0x33C, (float)(r % 6) * 0.75f - 0.75f); break;
    case 11: MEM32(at + 0x3F8) = r & 3 ? r >> 5 & 15 : 0; break;
    case 12: MEM32(at + 0x420) = r & 1; break;
    case 13: put(at + 0x324, (float)(r % 4) * 0.25f); break;
    case 14: MEM32(at + 0x414) = r & 3 ? 0 : r; break;
    default: put(at + 0x408, (float)(r % 3) - 1.0f); break;
    }
}
static void meddle(void) {
    if (cost || mix % 6) return;
    uint32_t r = mix * 0x9E3779B1u;
    if ((r >> 24) % 20 == 0) MEM32(0x4AD1468) = r % 25;
    else if ((r >> 24) % 20 == 1) put(VARIABLES + 256 * (r % 5), (float)(r >> 8 & 1));
    else field(EMITTERS + EMITTER * (r % 24), r >> 8, mix ^ r >> 5);
}
static void done(uint32_t arguments) { g_ecx = g_edx = mix; g_esp += 4 + 4 * arguments; }
#define SAY(id, n) do { note(id); note(g_esp); for (int i_ = 1; i_ <= (n); ++i_) note(MEM32(g_esp + 4 * i_)); } while (0)
void sub_00405925(void) { uint32_t n = ++MEM32(g_ecx + 0x20); if (g_ecx != SP - 0xB4 || MEM32(g_esp + 4) != 1) note(0x5EC); fp_push(n * 0.25); g_eax = g_ecx = g_edx = 0x57; g_esp += 8; }
void sub_0040BAAA(void) { SAY(1, 0); meddle(); g_eax = mix; done(0); }
void sub_0040A006(void) { SAY(2, 0); meddle(); g_eax = mix; done(0); }
void sub_0040AC5E(void) { SAY(3, 0); note(g_ecx); for (int i = 0; i < 3; ++i) put(g_ecx + 0x58 + 4 * i, some(i)); meddle(); g_eax = mix; done(0); }
void sub_0040706D(void) { note(4); note(g_esp); note_floats(g_esp + 4, 1); meddle(); fp_push((double)(mix >> 12) * 0.001); g_eax = mix; done(0); }
void sub_00406AC3(void) { SAY(5, 2); note_floats(VARIABLES + 256 * 5, 1); note(MEM8(0x883BF00 + 0x269)); meddle(); g_eax = mix; done(0); }
void sub_00401EEC(void) { SAY(6, 1); note(g_ecx); meddle(); g_eax = mix; done(1); }
void sub_00401591(void) { SAY(7, 2); note(MEM8(0x883BF00 + 0x269)); meddle(); g_eax = mix; done(0); }
void sub_00408030(void) { note(8); note(g_esp); note_floats(g_esp + 4, 1); note(g_ecx); meddle(); g_eax = mix; done(1); }
void sub_004068DE(void) { SAY(9, 1); meddle(); g_eax = mix % 5 ? mix >> 20 & 15 : ~0u; done(0); }
void sub_0040876A(void) { SAY(10, 2); meddle(); g_eax = mix; done(0); }
void sub_00401E5B(void) { SAY(11, 2); note(g_ecx); MEM32(MEM32(g_esp + 8)) = mix >> 9 & 7; g_eax = mix; done(2); }
void sub_0040B55A(void) { note(12); note(g_esp); note(g_ecx); for (int i = 0; i < 23; ++i) MEM32(g_ecx + 4 * i) = mix + i; g_eax = g_ecx; done(0); }
void sub_004021A3(void) {
    uint32_t to = MEM32(g_esp + 20);
    note(13); note(g_esp); note(g_ecx); note_floats(g_esp + 4, 4); note(to); note(MEM32(g_esp + 24)); note(MEM32(g_esp + 28));
    for (int i = 0; i < 23; ++i) note(MEM32(to + 4 * i));
    for (int i = 0; i < 3; ++i) put(to + 4 * i, some(i));
    meddle(); g_eax = mix; done(7);
}
void sub_00401780(void) { note(14); note(g_esp); note(MEM32(g_esp + 4)); note_floats(MEM32(g_esp + 4), 3); note_floats(g_esp + 8, 1); for (int i = 0; i < 3; ++i) put(MEM32(g_esp + 4) + 4 * i, some(i)); g_eax = mix; done(0); }
void sub_00404386(void) { SAY(15, 2); note_floats(MEM32(g_esp + 4), 3); note_floats(MEM32(g_esp + 8), 3); for (int i = 0; i < 3; ++i) put(MEM32(g_esp + 4) + 4 * i, some(i)); g_eax = mix; done(0); }
void sub_00406870(void) { SAY(16, 1); note_floats(g_esp + 8, 3); note_floats(VARIABLES + 256 * 6, 3); note(MEM32(VARIABLES + 256 * 9)); meddle(); ++made; g_eax = mix % 7 ? mix % 40 : ~0u; done(0); }
void sub_00407194(void) { SAY(17, 0); note(g_ecx); note_floats(g_ecx + 0x94, 3); meddle(); g_eax = mix; done(0); }
void sub_0040B1C7(void) { SAY(18, 1); note(g_ecx); meddle(); g_eax = mix; done(1); }

/* everything it writes, or the stand-ins do */
static const uint32_t ranges[][2] = {{EMITTERS, 24 * EMITTER}, {VARIABLES, 13 * 256}, {THROWN, 40 * 0x114}, {0x877C600, 0xE4}, {0x883BF00 + 0x268, 4}, {0x4AD1468, 4},
    {OBJECTS + 0xE0, 12}, {OBJECTS + OBJECT + 0xE0, 12}, {OBJECTS + 2 * OBJECT + 0xE0, 12}, {OBJECTS + 3 * OBJECT + 0xE0, 12}, {OBJECTS + 4 * OBJECT + 0xE0, 12},
    {OBJECTS + 5 * OBJECT + 0xE0, 12}, {OBJECTS + 6 * OBJECT + 0xE0, 12}, {OBJECTS + 7 * OBJECT + 0xE0, 12}};
enum { WORDS = (24 * EMITTER + 13 * 256 + 40 * 0x114 + 0xE4 + 8 + 8 * 12) / 4 };
static uint32_t before[WORDS], after[WORDS];
static void keep(uint32_t *to, int back) {
    for (unsigned r = 0; r < sizeof ranges / sizeof *ranges; ++r) {
        if (back) memcpy(GPTR(ranges[r][0]), to, ranges[r][1]); else memcpy(to, GPTR(ranges[r][0]), ranges[r][1]);
        to += ranges[r][1] / 4;
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, on = 0, reported = 0, all_emitters = 0;
    uint64_t calls = 0;
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t count = cost ? 24 : below(25), start = rnd(), all, live = cost ? c & 1 : 1, arguments[3] = {0xDEAD0000u, cost ? 7 : below(2) ? 7 : rnd(), below(3) ? 0 : rnd()};
        unsigned odd = cost || below(3) ? 0 : 40;
        MEM32(0x88633F4) = 1;
        for (int i = 0; i < 13; ++i) MEM32(names[i]) = 64 * i;
        for (int i = 0; i < 13 * 64; ++i) put(VARIABLES + 4 * i, coordinate(0));
        put(VARIABLES, below(6) ? (float)below(5) * 0.25f : -1.0f); put(VARIABLES + 256, (float)below(2)); put(VARIABLES + 512, cost || below(8) ? 0.0f : 1.0f); put(VARIABLES + 1024, below(3) ? 0.0f : 1.0f);
        MEM32(0x4AD1460) = EMITTERS; MEM32(0x4AD1468) = count; MEM32(0x76218C0) = PLACES; MEM32(0x6BA3BC) = OBJECTS; MEM32(0x1BC0E7C) = THROWN; MEM32(0x1F81020u + 0x2B50450u) = IDS;
        MEM32(0x6D9730) = 3 + below(2); MEM32(0x877C520) = 16 + below(20); MEM32(0x877C524) = 100 + below(4); put(0x877C52C, below(9) ? 0.03125f : coordinate(0));
        for (int i = 0; i < 3; ++i) put(0x6D9068 + 4 * i, (float)i);
        for (uint32_t i = 0; i < 0xE4; i += 4) put(0x877C600 + i, (float)below(9)); MEM32(0x883BF00 + 0x268) = rnd();
        for (uint32_t i = 0; i < 24; ++i) MEM32(IDS + 4 * i) = rnd();
        for (uint32_t i = 0; i < 7; ++i) {
            uint32_t at = PLACES + PLACE * i;
            MEM8(at + 0x10D) = below(8) || cost ? 0 : 1; MEM32(at + 0x238) = FRAMES;
            for (int k = 0; k < 3; ++k) put(at + 0xEC + 4 * k, coordinate(odd));
        }
        for (uint32_t i = 0; i < 4; ++i) for (int k = 0; k < 6; ++k) put(FRAMES + 0x268 * i + 0x144 + 4 * k, coordinate(odd));
        for (uint32_t i = 0; i < 8; ++i) { put(OBJECTS + OBJECT * i + 0x17F4, coordinate(0)); for (int k = 0; k < 3; ++k) { put(OBJECTS + OBJECT * i + 0xF4 + 4 * k, coordinate(odd)); put(OBJECTS + OBJECT * i + 0xE0 + 4 * k, 0); } }
        memset(GPTR(THROWN), 0x11, 40 * 0x114);
        for (uint32_t i = 0; i < 24; ++i) {
            uint32_t at = EMITTERS + EMITTER * i;
            for (uint32_t k = 0; k < EMITTER; k += 4) put(at + k, coordinate(odd));
            MEM32(at + 0xA0) = rnd() >> 10; MEM32(at + 0xAC) = 100 + below(4); MEM8(at + 0x190) = below(2) ? 0 : 'a'; MEM32(at + 0x40C) = rnd();
            for (uint32_t k = 0; k < 16; ++k) field(at, k, rnd());
            put(at + 0x320, (float)below(5) * 0.5f); put(at + 0x328, (float)below(5) * 0.5f); put(at + 0x31C, (float)below(5) * 0.5f); put(at + 0x32C, (float)below(3) * 0.25f);
            if (float_of(MEM32(at + 0x324)) + float_of(MEM32(at + 0x32C)) == 0.0f) put(at + 0x32C, 0.5f);
            put(at + 0x338, (float[]){0.0f, 0.001f, 0.002f, 0.05f, 0.5f, 3.0f, 900.0f}[below(7)]); put(at + 0x340, (float)below(2));
            for (int k = 0; k < 6; ++k) if (below(3)) put(at + 0x428 + 4 * k, (float)below(9) * (k < 3 ? 4.01f : 0.0255f) * (below(2) ? 1.0f : -1.0f));
            if (cost) { MEM32(at + 0xA8) = live ? 1 + below(4) : 0; MEM32(at + 0x410) = MEM32(at + 0x414) = 0; }
            if (i < count) { ++all_emitters; on += (MEM32(at + 0xA8) & 0x08000007) != 0; }
        }
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        keep(before, 0);
        memcpy(GPTR(SP), arguments, sizeof arguments); logged = 0; mix = start;
        if (live) BEGIN(0); else BEGIN(2);
        sub_00525100__lifted();
        if (live) END(0); else END(2);
        nc_save(&a);
        all = logged; memcpy(first_said, said, sizeof said); calls += all;
        keep(after, 0); keep(before, 1);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments); logged = 0; mix = start;
        if (live) BEGIN(1); else BEGIN(3);
        sub_00525100();
        if (live) END(1); else END(3);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first_said, said, 4 * (all < 20000 ? all : 20000)))) {
            why = "log";
            for (uint32_t i = 0; i < all && bad < 8; ++i) if (first_said[i] != said[i]) { printf("log at %u of %u: %x, lifted %x; before it %x %x %x %x\n", i, all, said[i], first_said[i], i > 3 ? said[i - 4] : 0, i > 2 ? said[i - 3] : 0, i > 1 ? said[i - 2] : 0, i ? said[i - 1] : 0); break; }
        }
        keep(before, 0);
        for (unsigned i = 0; i < WORDS && !why; ++i) if (!same_float(before[i], after[i]) && before[i] != after[i]) {
            why = "memory";
            if (bad < 8) printf("word %u (emitter field %x): %x, lifted %x\n", i, i * 4 < 24 * EMITTER ? i * 4 % EMITTER : 0, before[i], after[i]);
        }
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    for (uint32_t c = 0; c < cases; ++c) {                  /* 0x5335D0 */
        nc_regs in, a, b;
        const char *why;
        static uint32_t was[EMITTER / 4], want[EMITTER / 4];
        unsigned odd = cost || below(3) ? 0 : 9;
        uint32_t at = EMITTERS + EMITTER * below(24), reports;
        for (uint32_t k = 0; k < EMITTER; k += 4) MEM32(at + k) = bits_of(k >= 0x28 && k < 0x4C || k >= 0x70 && k < 0x94 || k >= 0x440 && k < 0x464 ? cost || below(20) ? (float)((int32_t)below(2001) - 1000) * 0.001f : coordinate(odd) : coordinate(odd));
        if (below(4) == 0) for (uint32_t k = 0; k < 36; k += 4) MEM32(at + 0x440 + k) = k % 16 ? 0 : bits_of(1.0f);
        memcpy(was, GPTR(at), EMITTER);
        g_eax = rnd(); g_ecx = at; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(0x20150100u) = 0;
        BEGIN(4); sub_005335D0__lifted(); END(4);
        nc_save(&a); reports = MEM32(0x20150100u); reported += reports;
        memcpy(want, GPTR(at), EMITTER); memcpy(GPTR(at), was, EMITTER);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(0x20150100u) = 0;
        BEGIN(5); sub_005335D0(); END(5);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && reports != MEM32(0x20150100u)) why = "reports";
        for (uint32_t k = 0; k < EMITTER / 4 && !why; ++k) if (!same_float(want[k], MEM32(at + 4 * k)) && want[k] != MEM32(at + 4 * k)) { why = "emitter"; if (bad < 8) printf("+%x: %x, lifted %x\n", 4 * k, MEM32(at + 4 * k), want[k]); }
        if (why && ++bad < 9) printf("case %u of 5335D0: %s\n", c, why);
    }
    printf("%u cases, %u of %u emitters of some kind, %u objects thrown, %u roots of NaN, %llu words logged, %u mismatches\n", cases, on, all_emitters, made / 2, reported, (unsigned long long)calls, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("emitters", HARNESS, NAMES, ["emitters.c"], ["24 emitters that are on, calls not counted out", "24 emitters that are off", "motion of an emitter"], cases=20000, cost_cases=400,
        plain=["sub_00405B69", "sub_00404A2A", "sub_00401D25", "sub_00403689", "sub_00404584", "sub_0040A885", "sub_00407A6D", "sub_0040829C", "sub_0040AAEC", "sub_004022DE", "sub_00402833", "sub_00408DAF", "sub_0040A6F0",
               "sub_00408E36", "sub_00405CEA", "sub_00405551", "sub_00409511", "sub_0040B893", "sub_00409DE5", "sub_0040A87B", "sub_0060E4A0", "sub_0060EA70"])
