"""android/native/draw_lists.c (0x48DED0, 0x4840F0, 0x4B7690) against the lifted bodies, aarch64 under qemu. What is called is a stand-in that
writes its arguments and what it can see of the state into a log; now and then it changes a flag, a count or a pointer, as drawing may."""
from native_case import run

NAMES = ["sub_0040B7F8", "sub_0040B04B", "sub_00406E6A"]
HARNESS = r"""
#define WORLD 0x20000000u
#define LOG WORLD                                       /* compared: log, saved values, lists of points */
#define SAVED (WORLD + 0x8000u)
#define SAVED_MORE (WORLD + 0x8400u)
#define POINT_AT (WORLD + 0x9000u)
#define FACE_OF (WORLD + 0xB000u)
#define POINTS (WORLD + 0xD000u)
#define FACES (WORLD + 0x12000u)
#define DEVICE (WORLD + 0x13000u)
#define COMPARED 0x14000u
#define TABLE (WORLD + 0x20000u)
#define SURFACES (WORLD + 0x30000u)
#define LIST (WORLD + 0xA0000u)
#define BODIES (WORLD + 0xA1000u)
#define BITS (WORLD + 0xB0000u)
#define BODY (WORLD + 0xC0000u)
#define RANGES (WORLD + 0xC1000u)
#define PLACES (WORLD + 0xC2000u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t logged, state0, mix;
static void note(uint32_t a) { if (logged < 8000) MEM32(LOG + 4 * logged) = a; ++logged; mix = (mix ^ a) * 16777619u; mix ^= mix >> 13; }
static void notes(uint32_t what, int n) { note(what); for (int i = 1; i <= n; ++i) note(MEM32(g_esp + 4 * i)); }
static int calm;
static void state(void) { note(MEM32(0x6DC978)); uint32_t v = MEM32(0x6DC9A0); note((v & 0x7FFFFFFF) > 0x7F800000 ? v | 0x400000 : v); note(MEM32(0x6BAFD0)); }
static void unrest(void) { if (!calm && mix % 23 == 0) MEM32(0x6BAFD0) ^= 2; if (!calm && mix % 29 == 0 && MEM32(LIST + 20)) --MEM32(LIST + 20); if (!calm && mix % 31 == 0) MEM32(0x6DE1FC) = MEM32(0x6DE1FC) == LIST ? LIST + 0x40 : LIST; }
void sub_00405132(void) { notes(1, 2); note(g_ecx); g_eax = (mix & 0xFFFFFF00u) | (calm || mix % 9 != 0); g_esp += 12; }
void sub_00483580(void) { note(2); g_esp += 4; }
void sub_004838F0(void) { notes(3, 2); if (!calm && mix % 19 == 0) MEM32(0x877E150) -= 1; g_eax = g_ecx = g_edx = mix; g_esp += 4; }
void sub_0048DAD0(void) { note(4); g_eax = g_ecx = g_edx = mix; g_esp += 4; }
void sub_004060C3(void) { uint32_t v = g_ecx, n = MEM32(v + 8); if ((int32_t)n >= (int32_t)MEM32(v + 4)) { memcpy(GPTR(SAVED_MORE), GPTR(MEM32(v)), 4 * n); MEM32(v) = SAVED_MORE; MEM32(v + 4) = n + 100; } MEM32(MEM32(v) + 4 * n) = MEM32(MEM32(g_esp + 4)); MEM32(v + 8) = n + 1; g_esp += 8; }
void sub_0040BC12(void) { notes(6, 5); state(); unrest(); g_eax = g_ecx = g_edx = mix; g_esp += 4; }
void sub_0040A6BE(void) { notes(7, 3); state(); unrest(); g_eax = g_ecx = g_edx = mix; g_esp += 4; }
static uint32_t found, seed;
void sub_0040A2B3(void) {
    notes(8, 3);
    uint32_t to = MEM32(g_esp + 8), n = found, k = seed;
    MEM32(to) = FACES; MEM32(to + 8) = n;
    for (uint32_t i = 0; i < n; ++i) { k = k * 1103515245u + 12345; MEM16(FACES + 2 * i) = (uint16_t)(seed & 1 ? i * 100 / (n + 1) : (k >> 16) % 100); }
    g_eax = n; g_esp += 4;
}
void sub_00611970(void) { uint16_t *f = GPTR(MEM32(g_esp + 4)); uint32_t n = MEM32(g_esp + 8); if (MEM32(g_esp + 12) != 2 || MEM32(g_esp + 16) != 0x40A286) abort(); for (uint32_t i = 1; i < n; ++i) for (uint32_t k = i; k && f[k - 1] > f[k]; --k) { uint16_t t = f[k]; f[k] = f[k - 1]; f[k - 1] = t; } g_esp += 4; }
void sub_00408AC6(void) { notes(9, 3); note(MEM32(0xB8E7B0)); note(MEM32(0xB8E7B8)); g_esp += 4; }
void sub_00408508(void) { abort(); }
void sub_0060EA60(void) { g_esp += 4; }
static void before_surfaces(void) { notes(10, 1); note(g_ecx); note(MEM32(DEVICE + 60)); g_esp += 8; }
static void after_surfaces(void) { note(11); note(g_ecx); g_esp += 4; }
static recomp_func_t of_device(uint32_t va) { return va == 0x1000u ? before_surfaces : va == 0x2000u ? after_surfaces : NULL; }
static void call(int which, int cost) {
    switch (which) {
""" + "".join(f"    case {2 * i + k}: if (cost) BEGIN({2 * i + k}); {n + ('' if k else '__lifted')}(); if (cost) END({2 * i + k}); break;\n" for i, n in enumerate(NAMES) for k in (0, 1)) + r"""
    }
}
static uint32_t slots[8] = {0x877D050, 0x877D04C, 0x877D048, 0x877D044, 0x877D040, 0x877D03C, 0x877D038, 0x877DFB0};
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, calls[3] = {0};
    static uint8_t before[COMPARED], want[COMPARED];
    static uint32_t globals[4][64], shader[2][100];
    int cost = atoi(argv[3]) == 99;
    calm = cost;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = of_device;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t i = 0; i < 8; ++i) MEM32(slots[i]) = 3 + 2 * i;
    MEM32(TABLE + 228) = 0x1000; MEM32(TABLE + 232) = 0x2000;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why = NULL;
        uint32_t arguments[5] = {0xDEAD0000u, rnd(), rnd(), rnd(), rnd()}, variables[32];
        for (uint32_t i = 0; i < 0xE000; i += 4) if (i < 0x100 || i >= 0x8000) MEM32(WORLD + i) = 0;
        memset(GPTR(WORLD), 0, COMPARED);
        MEM32(DEVICE) = TABLE; MEM32(DEVICE + 60) = rnd(); MEM32(0x6DC890) = DEVICE;
        for (int i = 0; i < 32; ++i) variables[i] = MEM32(0x87E1998 + 4 * i) = below(3) ? rnd() : below(2) << 31;
        for (int i = 0; i < 100; ++i) shader[0][i] = MEM32(0x6DC960 + 4 * i) = rnd();
        MEM32(0x1BC98F0) = SAVED; MEM32(0x1BC98F4) = cost ? 100 : 7 + below(30); MEM32(0x1BC98F8) = below(MEM32(0x1BC98F4) + 1);
        MEM32(0x6BAFD0) = cost ? 2 : rnd(); MEM32(0x6BAFD8) = below(96);
        if (f == 0) {
            uint32_t n = cost ? 300 : below(4) ? below(60) : 0;
            MEM32(0x877E148) = SURFACES; MEM32(0x877E150) = n;
            if (cost) MEM32(0x87E1998 + 4 * 17) = variables[17] = 0x3F800000u;
            for (uint32_t i = 0; i < n; ++i) MEM32(SURFACES + 716 * i + 664) = (rnd() & ~0x8000000u) | (below(cost ? 100 : 5) == 0 ? 0x8000000u : 0);
        } else if (f == 1) {
            uint32_t n = cost ? 100 : below(40);
            MEM32(0x6DE1FC) = LIST; MEM32(0x8782C24) = 0x30000000u;
            MEM32(LIST) = cost ? ~0u : below(5) ? rnd() | 0x47 : rnd(); MEM32(LIST + 4) = cost ? 0 : 1u << below(32); MEM32(LIST + 12) = BODIES; MEM32(LIST + 20) = n;
            memcpy(GPTR(LIST + 0x40), GPTR(LIST), 0x40); MEM32(LIST + 0x40 + 20) = n / 2; MEM32(LIST + 0x40 + 12) = BODIES + 264 * 3;
            arguments[1] = below(3) ? below(8) : 0; arguments[2] = 1u << below(32);
            /* The timed case uses 100 bodies. Initialise the entire list so
             * that every light mask points into BITS, including the tail. */
            for (uint32_t i = 0; i < (cost ? n : 50); ++i) {
                uint32_t b0 = BODIES + 264 * i;
                for (uint32_t k = 0; k < 264; k += 4) MEM32(b0 + k) = rnd();
                MEM32(b0 + 100) = below(3) ? ~0u : below(20); MEM32(b0 + 244) = BITS + 12 * below(30);
            }
            for (uint32_t i = 0; i < 100; ++i) MEM32(BITS + 4 * i) = cost ? rnd() & rnd() & rnd() : rnd();
        } else {
            uint32_t at = 0;
            found = cost ? 60 : below(5) ? below(60) : 0; seed = rnd();
            MEM32(0xB8E760) = POINT_AT; MEM32(0xB8E750) = FACE_OF; MEM32(0xB8E740) = POINTS;
            MEM32(BODY + 0x490) = RANGES; MEM32(BODY + 0x480) = PLACES;
            for (uint32_t i = 0; i < 100; ++i) { uint32_t n = cost ? 6 : below(8); MEM32(RANGES + 8 * i) = at; MEM32(RANGES + 8 * i + 4) = n; at += n; }
            for (uint32_t i = 0; i < 3 * at; ++i) MEM32(PLACES + 4 * i) = rnd();
            MEM32(0xB8E7B0) = rnd(); MEM32(0xB8E7B4) = rnd(); MEM32(0xB8E7B8) = rnd(); MEM32(0x1BEDDA8) = rnd();
            arguments[1] = BODY; arguments[3] &= ~255u;
        }
        static const uint32_t kept[] = {0x1BC98F0, 0x1BC98F4, 0x1BC98F8, 0x6BAFD0, 0x877E150, 0x6DE1FC, 0xB8E7B0, 0xB8E7B4, 0xB8E7B8, 0x1BEDDA0, 0x1BEDDA8, LIST + 20, LIST + 0x40 + 20};
        for (unsigned i = 0; i < sizeof kept / 4; ++i) globals[0][i] = MEM32(kept[i]);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), COMPARED);
        logged = 0; mix = state0 = rnd();
        call(2 * f, cost);
        nc_save(&a);
        calls[f] += logged;
        for (unsigned i = 0; i < sizeof kept / 4; ++i) { globals[1][i] = MEM32(kept[i]); MEM32(kept[i]) = globals[0][i]; }
        for (int i = 0; i < 32; ++i) { globals[2][i] = MEM32(0x87E1998 + 4 * i); MEM32(0x87E1998 + 4 * i) = variables[i]; }
        for (int i = 0; i < 100; ++i) { shader[1][i] = MEM32(0x6DC960 + 4 * i); MEM32(0x6DC960 + 4 * i) = shader[0][i]; }
        memcpy(want, GPTR(WORLD), COMPARED); memcpy(GPTR(WORLD), before, COMPARED);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        uint32_t all = logged;
        logged = 0; mix = state0;
        call(2 * f + 1, cost);
        nc_save(&b);
        if (f != 1) a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && all != logged) why = "number of calls";
        for (unsigned i = 0; i < sizeof kept / 4 && !why; ++i) if (globals[1][i] != MEM32(kept[i])) { why = "global"; printf("%x: %x, lifted %x\n", kept[i], MEM32(kept[i]), globals[1][i]); }
        for (int i = 0; i < 32 && !why; ++i) if (!same_float(globals[2][i], MEM32(0x87E1998 + 4 * i))) why = "variable";
        for (int i = 0; i < 100 && !why; ++i) if (shader[1][i] != MEM32(0x6DC960 + 4 * i)) { why = "shader state"; printf("%x: %x, lifted %x\n", 0x6DC960 + 4 * i, MEM32(0x6DC960 + 4 * i), shader[1][i]); }
        for (uint32_t i = 0; i < COMPARED && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 3, %u %u %u calls out, %u mismatches\n", cases, calls[0], calls[1], calls[2], bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("draw_lists", HARNESS, NAMES, ["draw_lists.c"], ["300 surfaces, 3 drawn", "100 bodies, 12 lit", "360 points of 60 faces"], cases=8000, cost_cases=300, plain=["sub_004073E2"])
