"""android/native/draw_body.c (0x483B80, 0x476030, 0x498BB0, 0x471980) against the lifted bodies, aarch64 under qemu. What they call
is a stand-in that writes its arguments and a sum of everything it could read (turn, poses, bones, marks, script values) into a log."""
from native_case import run

NAMES = ["sub_0040BC12", "sub_0040A6BE", "sub_0040515A", "sub_00402ADB"]
HARNESS = r"""
#define WORLD 0x20000000u
#define WHO WORLD
#define ENTRY (WORLD + 0x3000u)
#define MATRICES (WORLD + 0x4000u)                      /* bones: 294 turns, then places from +1B90h */
#define LIGHTS (WORLD + 0x8000u)
#define DEVICE (WORLD + 0x9000u)
#define TABLE (WORLD + 0x9100u)
#define OTHER (WORLD + 0xA000u)                         /* the plain target of 0x498BB0 and 0x471980 */
#define KINDS (WORLD + 0x10000u)
#define MODEL (WORLD + 0x20000u)                        /* two of 36444 */
#define SP 0x90000u
#define VARIABLES 0x87E1998u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t logged, mix, kept[4000];
static int calm;
static void note(uint32_t a) { if (logged < 4000) kept[logged] = a; ++logged; mix = (mix ^ a) * 16777619u; mix ^= mix >> 13; }
static void sum(uint32_t at, uint32_t size) {           /* a number that is none may have another sign or payload */
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < size; i += 4) { uint32_t v = MEM32(at + i); h = (h ^ ((v & 0x7FFFFFFFu) > 0x7F800000u && (v >> 16) != 0xFFFF ? 0x7FC00000u : v)) * 16777619u; h ^= h >> 15; }
    note(h);
}
static void state(void) {
    if (calm) return;
    sum(0x6D9010, 36); sum(0x6DC978, 0x164); sum(0x6DCAE8, 4); sum(0x6DCB0C, 36); sum(0xB862E0 + 0x24C0, 4); sum(0xB862E0, 16 * (MEM32(0xB862E0 + 0x24C0) & 511)); sum(VARIABLES, 256);
    note(MEM32(0x1BB2084)); note(MEM32(0x1F81010)); note(MEM32(0x6BAFD0)); sum(MODEL + 0x2AC, 16);
}
static void notes(uint32_t what, int n) { note(what); for (int i = 1; i <= n; ++i) note(MEM32(g_esp + 4 * i)); state(); if (!calm && mix % 11 == 0) MEM32(0x6BAFD0) ^= 1u << (mix >> 8 & 31) & 0x9001088u; }
#define SCRATCHED (g_eax = g_ecx = g_edx = mix)
#define PLAYED(name, number, arguments, popped) void name(void) { notes(number, arguments); SCRATCHED; g_esp += 4 + 4 * (popped); }
PLAYED(sub_00401591, 1, 2, 0)
PLAYED(sub_004012A3, 2, 0, 0)
PLAYED(sub_00401C94, 3, 0, 0)
PLAYED(sub_00402996, 4, 1, 0)
PLAYED(sub_004034EF, 5, 0, 0)
PLAYED(sub_00405C13, 6, 2, 0)
PLAYED(sub_00405D12, 7, 4, 0)
PLAYED(sub_00406168, 8, 1, 0)
void sub_00403B70(void) { note(g_ecx); notes(9, 0); SCRATCHED; g_esp += 4; }
void sub_00405DC1(void) { note(g_ecx); notes(10, 1); SCRATCHED; g_esp += 8; }
void sub_00405628(void) { note(MEM32(g_esp + 4)); note(MEM32(g_esp + 12)); note(MEM32(g_esp + 16)); sum(MEM32(g_esp + 8), 16); notes(11, 0); SCRATCHED; g_esp += 4; }
void sub_0040B799(void) { notes(12, 1); SCRATCHED; g_eax = mix % 9 ? mix | 1 : 0; g_esp += 4; }
void sub_00404E94(void) { note(g_ecx); note(13); SCRATCHED; g_eax = MODEL; g_esp += 4; }
void sub_00405925(void) { note(MEM32(g_ecx + 32)); MEM32(g_ecx + 32) += 1; note(MEM32(g_esp + 4)); note(14); fp_push((double)((float)(mix % 1000) * 0.001f)); SCRATCHED; g_esp += 8; }
void sub_004016D1(void) {
    uint32_t to = MEM32(g_esp + 4), v[3];
    memcpy(v, GPTR(g_esp + 8), 12);
    for (int i = 0; i < 3; ++i) note((v[i] & 0x7FFFFFFFu) > 0x7F800000u ? 0x7FC00000u : v[i]);
    for (int i = 0; i < 9; ++i) MEM32(to + 4 * i) = bits_of((float)((int)(mix >> i & 1023) - 512) * 0.01f);
    SCRATCHED; g_esp += 4;
}
void sub_0060EA60(void) { g_esp += 4; }
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }                    /* _CIsqrt */
void sub_0060EA70(void) { memmove(GPTR(MEM32(g_esp + 4)), GPTR(MEM32(g_esp + 8)), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }
static void depth_of_device(void) { note(g_ecx); note(MEM32(g_esp + 4)); note(MEM32(g_esp + 8)); note(15); g_esp += 12; SCRATCHED; }
static recomp_func_t of_device(uint32_t va) { return va == 0x1000u ? depth_of_device : NULL; }

/* where the bodies write; compared and put back */
static const struct { uint32_t at, size; } places[] = {
    {0x6D9010, 36}, {0x6DC978, 0x164}, {0x6DCAE8, 4}, {0x6DCB0C, 36}, {0xB862E0, 0x24C4}, {VARIABLES, 256}, {0x1BB2084, 4}, {0x1F81010, 4}, {0x6BAFD0, 4}, {0x877C578, 4},
    {MODEL, 0x300}, {MODEL + 36444, 0x300}, {OTHER, 0x24C4}, {0x1BB1FFC, 12}, {DEVICE, 0x40}};
enum { PLACES = sizeof places / sizeof *places };
static uint8_t start[PLACES][0x2500], want[PLACES][0x2500];
static void keep(uint8_t (*to)[0x2500]) { for (int i = 0; i < PLACES; ++i) memcpy(to[i], GPTR(places[i].at), places[i].size); }
static void put(uint8_t (*from)[0x2500]) { for (int i = 0; i < PLACES; ++i) memcpy(GPTR(places[i].at), from[i], places[i].size); }
static void fill(uint32_t at, uint32_t size, unsigned odd) { for (uint32_t i = 0; i < size; i += 4) MEM32(at + i) = bits_of(coordinate(odd)); }
static void pose(uint32_t at) { MEM32(at) = rnd(); MEM32(at + 40) = calm || below(6) ? 8 : below(9); MEM32(at + 68) = calm || below(6) ? 5 : below(7); }
static void model(uint32_t at, uint32_t needed) {
    MEM32(at + 0xE4) = calm || below(9) != 0;
    MEM32(at + 0xEC) = calm ? 0 : rnd() & (below(2) ? ~0u : ~0x4E000u) & ~(below(3) ? 0x40000u : 0);
    MEM32(at + 0x1C8) = calm || below(6) ? ~0u : needed & rnd();
    MEM32(at + 0x1CC) = calm || below(6) ? 0 : rnd();
    MEM32(at + 0x1FC) = bits_of(coordinate(4));
    uint32_t n = calm ? 60 : below(70);
    MEM32(at + 0x2010) = n;
    for (uint32_t i = 0; i < n; ++i) MEM32(at + 0x2014 + 4 * i) = below(120);
}
static void call(int which, int cost) {
    switch (which) {
""" + "".join(f"    case {2 * i + k}: if (cost) BEGIN({2 * i + k}); {n + ('' if k else '__lifted')}(); if (cost) END({2 * i + k}); break;\n" for i, n in enumerate(NAMES) for k in (0, 1)) + r"""
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, calls[4] = {0};
    static const uint32_t slots[] = {0x877D25C, 0x877CFA8, 0x877D03C, 0x877D044, 0x877D040};
    int cost = calm = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = of_device;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(0x6BAF14) = LIGHTS; MEM32(0x6DC890) = DEVICE; MEM32(DEVICE) = TABLE; MEM32(TABLE + 96) = 0x1000; MEM32(0x8782C14) = KINDS; MEM32(0x6BA474) = MODEL;
    for (int i = 0; i < 5; ++i) MEM32(slots[i]) = 5 + 7 * i;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 4; ++f) {
        nc_regs in, a, b;
        const char *why = NULL;
        uint32_t needed = below(4) ? 1u << below(6) : 0, banned = below(4) ? 1u << below(6) : 0, arguments[7] = {0xDEAD0000u, rnd(), rnd(), rnd(), rnd(), rnd(), rnd()}, first_mix;
        unsigned odd = calm ? 0 : c % 3 ? 0 : 20;
        if (c % 50 == 0) fill(KINDS, 11896 * 2, 0), fill(LIGHTS, 264 * 4, 0), fill(MODEL + 0x1F58, 0x40, 0);
        fill(0x6DC978, 0x164, 0); fill(0x6D9010, 36, 0); fill(0x6DCAE8, 4, 0); fill(0x6DCB0C, 36, 0); fill(VARIABLES, 256, odd); fill(0x1BB1FFC, 12, 0); fill(0x877C578, 4, 0);
        MEM32(0x1BB2084) = rnd(); MEM32(0x1F81010) = rnd(); MEM32(0x6BAFD4) = below(4);
        MEM32(KINDS + 11880) = calm ? 0 : rnd(); MEM32(KINDS + 11896 + 11880) = calm ? 0 : rnd();
        for (int i = 0; i < 4; ++i) MEM32(LIGHTS + 264 * i + 0x8C) = rnd();
        /* the bits the bodies ask for: rare ones rare */
        MEM32(0x6BAFD0) = calm ? 0x20 : (below(2) ? 2 : 0) | (below(3) ? 0 : 8) | (below(5) ? 0 : 0x80) | (below(4) ? 0 : 0x100) | (below(8) ? 0 : 0x200) | (below(8) ? 0 : 0x400) | (below(6) ? 0 : 0x1000)
                        | (below(6) ? 0 : 0x4000) | (below(4) ? 0 : 0x1000000) | (below(4) ? 0 : 0x8000000) | (below(12) ? 0 : 0x10000000) | (rnd() & 0x60000040);
        fill(MATRICES, 36 * 120, odd); fill(MATRICES + 0x1B90, 12 * 120, odd);
        model(MODEL, needed); model(MODEL + 36444, needed);
        uint32_t what = MODEL + (below(2) ? 36444 : 0);
        if (f == 0) {
            fill(WHO + 0xC98, 0x200, odd); fill(WHO + 0x1D68, 0x100, odd);
            MEM8(WHO + 0xC98) = below(3) != 0; MEM8(WHO + 0xCF0) = below(3) != 0; MEM8(WHO + 0x208) = below(4) != 0; MEM32(WHO + 0xDC) = rnd();
            if (below(2)) { float all = (float)(1 + below(50)) * 0.1f; MEM32(WHO + 0xCF4) = bits_of(all); MEM32(WHO + 0xCF8) = bits_of(all * (float)below(1100) * 0.001f); }
            MEM32(WHO + 0x164) = below(2); MEM32(WHO + 0x17C) = calm ? 0 : rnd(); MEM32(WHO + 0x1AC) = bits_of(coordinate(odd)); MEM32(WHO + 0x1BC) = MATRICES; MEM32(WHO + 0x248) = below(3) ? what : 0;
            for (int i = 0; i < 4; ++i) MEM32(WHO + 0x1E4 + 4 * i) = rnd();
            MEM32(WHO + 0x1F4) = rnd(); MEM32(WHO + 0x1FC) = rnd();
            pose(WHO + 0xD48); pose(WHO + 0xD90); pose(WHO + 0xDD8);
            arguments[1] = WHO; arguments[2] = needed; arguments[3] = banned; arguments[5] = below(3) ? what : 0;
        } else if (f == 1) {
            fill(ENTRY, 264, odd);
            MEM8(ENTRY + 17) = below(2); MEM32(ENTRY + 0x54) = below(2); MEM32(ENTRY + 0x58) = below(3) ? what : 0; MEM32(ENTRY + 0x68) = 0; MEM32(ENTRY + 0x50) = rnd(); pose(ENTRY + 0x6C);
            MEM32(0x6BAFD0) &= ~0x10000000u;
            arguments[1] = ENTRY; arguments[2] = needed; arguments[3] = banned;
        } else if (f == 2) { arguments[1] = what + 0x2014; arguments[2] = MEM32(what + 0x2010); arguments[3] = MATRICES; }
        else { fill(ENTRY, 264, odd); pose(ENTRY + 0x6C); arguments[1] = ENTRY + 0x6C; }
        g_eax = rnd(); g_ecx = f > 1 ? OTHER : rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        keep(start);
        first_mix = mix = rnd(); logged = 0;
        call(2 * f, cost);
        nc_save(&a);
        keep(want); put(start);
        calls[f] += logged;
        static uint32_t said[4000];
        uint32_t all = logged;
        memcpy(said, kept, sizeof said);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        logged = 0; mix = first_mix;
        call(2 * f + 1, cost);
        nc_save(&b);
        if (f != 3) a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < all && i < 4000 && !why; ++i) if (said[i] != kept[i]) { why = "log"; printf("entry %u of %u: %x, lifted %x\n", i, all, kept[i], said[i]); }
        if (!why && all != logged) why = "number of calls";
        for (int i = 0; i < PLACES && !why; ++i) for (uint32_t k = 0; k < places[i].size && !why; k += 4) {
            uint32_t w;
            memcpy(&w, want[i] + k, 4);
            if (!same_float(w, MEM32(places[i].at + k))) { why = "memory"; printf("%x: %x, lifted %x, before %x\n", places[i].at + k, MEM32(places[i].at + k), w, *(uint32_t *)(start[i] + k)); }
        }
        if (why && ++bad < 9) printf("case %u of %d: %s, flags %x\n", c, f, why, *(uint32_t *)start[8]);
    }
    printf("%u cases of 4, %u %u notes, %u mismatches\n", cases, calls[0], calls[1], bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("draw_body", HARNESS, NAMES, ["draw_body.c"], ["a character with 60 bones", "another body", "60 bones", "a pose"], cases=20000, cost_cases=300,
        plain=["sub_00406EC9", "sub_00403715", "sub_00401E88", "sub_0040A9C5", "sub_004097AF", "sub_00403D82", "sub_0040B843", "sub_0040128F", "sub_00404A2A", "sub_00401B2C", "sub_0040518C", "sub_0040916A", "sub_0040A6EB",
               "sub_0040616D", "sub_00401A41", "sub_0040A15A"])
