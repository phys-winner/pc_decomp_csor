"""android/native/ray_world.c (0x5E52F0, 0x5E5250, 0x41AE10) against the lifted bodies with their callees, aarch64 under qemu.

The triangle test 0x40236F is played by the harness: it logs its arguments and the query, and sometimes moves the query's end.
Compared: that log, the query, the prepared segment, eax (al of the box test), esp, the callee-saved registers, the x87 stack."""
from native_case import run

NAMES = ["sub_005E52F0", "sub_005E5250", "sub_00403445"]
HARNESS = r"""
#define QUERY 0x100000u
#define BOX 0x100100u
#define ITEMS 0x102000u
#define INSTANCES 0x110000u
#define PARTS 0x130000u
#define NODES 0x160000u
#define SEGMENT 0x6D6F50u
#define SP 0x90000u
#define MOST 40
void sub_005E52F0(void);
void sub_005E52F0__lifted(void);
void sub_005E5250(void);
void sub_005E5250__lifted(void);
void sub_00403445(void);
void sub_00403445__lifted(void);
void sub_00408639(void);
void sub_005E00E0(void);
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }          /* _CIsqrt */
void sub_0060EA60(void) { if (g_ecx != MEM32(0x6C32A0)) abort(); g_esp += 4; }      /* __security_check_cookie */
static struct { uint32_t leaf, stack, query[40]; } calls[4000];
static uint32_t called, salt, garbage;
void sub_0040236F(void) {                                                /* the triangles of a leaf */
    uint32_t leaf = MEM32(g_esp + 4), h = (leaf ^ salt) * 2654435761u;
    if (g_ecx != QUERY || called >= 4000) { fprintf(stderr, "triangle test: query %x, %u calls\n", g_ecx, called); abort(); }
    calls[called].leaf = leaf;
    calls[called].stack = g_esp;
    memcpy(calls[called++].query, GPTR(QUERY), 160);
    if (h % 9 == 0) MEM32(QUERY + 0x44 + 4 * (h >> 8) % 12) = bits_of((float)(int)(h >> 20) * 0.01f);
    if (salt % 50 == 0 && h % 40 == 1) MEM32(SEGMENT + 4) = 0x7F800000u;
    g_eax = garbage; g_ecx = garbage * 3; g_edx = garbage * 5;
    g_esp += 8;
}
static recomp_func_t resolve(uint32_t va) { return va == 0x5E5250 ? sub_005E5250__lifted : va == 0x408639 ? sub_00408639 : va == 0x5E00E0 ? sub_005E00E0 : NULL; }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static float get(uint32_t at) { return float_of(MEM32(at)); }
static void vectors(uint32_t at, int n, unsigned odd) { for (int i = 0; i < n; ++i) put(at + 4 * i, coordinate(odd)); }
static void box(uint32_t at, float size, unsigned odd) {
    vectors(at, 6, odd);
    if (below(10)) for (int i = 0; i < 3; ++i) { float m = coordinate(0) * 0.3f; put(at + 4 * i, m - size * (1 + below(4)) * 0.25f); put(at + 12 + 4 * i, m + size * (1 + below(4)) * 0.25f); }
}
static uint32_t nodes;
static uint32_t tree(int depth, unsigned odd) {
    uint32_t n = NODES + 0x90 * nodes++;
    for (int i = 0; i < 0x90; i += 4) MEM32(n + i) = rnd();
    box(n + 0x24, 60.0f, odd);
    for (int i = 0; i < 8; ++i) MEM32(n + 4 * i) = 0;
    MEM32(n + 0x44) = below(8);
    MEM32(n + 0x84) = (rnd() & ~1u) | (depth == 0 || below(4) == 0);
    if (!(MEM32(n + 0x84) & 1) && nodes < 6000) for (int i = 0; i < 8; ++i) if (below(3)) MEM32(n + 4 * i) = tree(depth - 1, odd);
    return n;
}
static void segment(unsigned odd) {
    uint32_t n = 0;
    vectors(SEGMENT + 4, 6, odd);
    if (below(5) == 0) MEM32(SEGMENT + 0x10 + 4 * below(3)) = MEM32(SEGMENT + 4);
    for (int i = 0; i < 6; ++i) if (below(8) == 0) MEM32(SEGMENT + 4 + 4 * i) = MEM32(BOX + 4 * (i % 3) + 12 * below(2));   /* on a face */
    for (int i = 0; i < 3; ++i) {
        float a = get(SEGMENT + 4 + 4 * i), b = get(SEGMENT + 0x10 + 4 * i), d = b - a;
        put(SEGMENT + 0x1C + 4 * i, d);
        put(SEGMENT + 0x48 + 4 * i, a < b ? a : b);
        put(SEGMENT + 0x54 + 4 * i, a < b ? b : a);
        if (d != 0 || below(2)) MEM32(SEGMENT + 0x28 + 4 * n++) = d > 0 ? i : i + 3;
    }
    if (below(20) == 0) { n = below(4); for (uint32_t i = 0; i < 3; ++i) MEM32(SEGMENT + 0x28 + 4 * i) = below(6); }
    MEM32(SEGMENT + 0x34) = n;
    MEM32(SEGMENT + 0x38) = rnd();
}
static void world(unsigned odd) {
    uint32_t types = 1 + below(6), instances = 0, items = 0;
    for (int i = 0; i < 40; ++i) MEM32(QUERY + 4 * i) = rnd();
    vectors(QUERY + 0x38, 6, odd);
    vectors(QUERY + 0x60, 3, odd);
    MEM32(QUERY + 0x58) = below(4) ? below(30) : 24;
    MEM32(QUERY + 0x78) = below(5) - 1; MEM32(QUERY + 0x80) = MEM32(QUERY + 0x78) + below(6) - 1;
    MEM32(QUERY + 0x7C) = below(5) + 11 * (below(3) == 0); MEM32(QUERY + 0x84) = MEM32(QUERY + 0x7C) + below(5) - 1;
    nodes = 0;
    memset(GPTR(0x4ACF420), 0, 256 * 32);
    for (uint32_t t = 0; t < types; ++t) {
        uint32_t id = t == 5 ? -3 : t, n = below(7);
        MEM32(0x1BBF654u + 4 * id) = instances; MEM32(0x1BBFA50u + 4 * id) = n; instances += n;
    }
    for (uint32_t i = 0; i < instances; ++i) {
        uint32_t s = INSTANCES + i * 1380, parts = below(4) ? 1 + below(4) : below(2);
        for (int k = 0; k < 1380; k += 4) MEM32(s + k) = rnd();
        MEM8(s + 0x10D) = below(6) == 0;
        vectors(s + 0xEC, 3, odd);
        MEM32(s + 0x238) = PARTS + i * 6 * 616; MEM32(s + 0x240) = parts;
        box(s + 0x2BC, 100.0f, odd);
        { uint32_t root = tree(1 + (int)below(3), odd); memcpy(GPTR(s + 0x298), GPTR(root), 0x20); memcpy(GPTR(s + 0x298 + 0x44), GPTR(root + 0x44), 0x44); }
        for (uint32_t p = 0; p < parts; ++p) {
            uint32_t at = PARTS + (i * 6 + p) * 616;
            MEM32(at + 0x64) = below(4);
            box(at + 0x9C, 80.0f, odd);
            vectors(at + 0x150, 3, odd);
            for (int k = 0; k < 9; ++k) put(at + 0x18C + 4 * k, below(3) ? (k % 4 ? 0.0f : 1.0f) : coordinate(odd) * 0.01f);
        }
    }
    MEM32(0x76218C0u) = INSTANCES; MEM32(0x76218C8u) = instances + below(3);
    for (uint32_t t = 0; t < types; ++t) {                               /* one cell for each type, a few empty items */
        uint32_t cell = 0x4ACF420u + 32 * (16 * (MEM32(QUERY + 0x7C) + below(2)) + below(5)), n = 1 + below(3), at = ITEMS + 0x2C * items;
        if (cell >= 0x4ACF420u + 256 * 32 || MEM32(cell + 8)) continue;
        items += n;
        MEM32(cell) = at; MEM32(cell + 8) = n;
        for (uint32_t i = 0; i < n; ++i) { MEM16(at + 0x2C * i) = i == n - 1 ? 1 : 2; MEM16(at + 0x2C * i + 2) = (uint16_t)(t == 5 ? -3 : t); }
    }
    segment(odd);
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, total = 0, hits = 0;
    static uint32_t want[40], want_segment[32], before[40], before_segment[32];
    static __typeof__(calls) want_calls;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        world(cost || c % 4 ? 0 : 400);
        for (int k = 0; k < 6; ++k) {
            nc_regs in, a, b;
            const char *why;
            int which = k == 0 ? 0 : k == 1 ? 1 : 2;
            uint32_t argument = which == 0 ? below(2) | rnd() << 8 : which == 1 ? NODES : BOX, want_called;
            if (which == 2) { box(BOX, 100.0f, cost || c % 4 ? 0 : 40); segment(cost || c % 4 ? 0 : 40); }
            salt = rnd(); garbage = rnd();
            g_eax = rnd(); g_ecx = which == 2 ? SEGMENT : QUERY; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
            MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = argument;
            nc_save(&in);
            memcpy(before, GPTR(QUERY), 160); memcpy(before_segment, GPTR(SEGMENT), 128);
            called = 0;
#define RUN(n, f) case n: if (cost) BEGIN(2 * n); f##__lifted(); if (cost) END(2 * n); break
            switch (which) { RUN(0, sub_005E52F0); RUN(1, sub_005E5250); RUN(2, sub_00403445); }
#undef RUN
            nc_save(&a);
            want_called = called; memcpy(want_calls, calls, called * sizeof *calls);
            memcpy(want, GPTR(QUERY), 160); memcpy(want_segment, GPTR(SEGMENT), 128);
            memcpy(GPTR(QUERY), before, 160); memcpy(GPTR(SEGMENT), before_segment, 128);
            nc_load(&in);
            MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = argument;
            called = 0;
#define RUN(n, f) case n: if (cost) BEGIN(2 * n + 1); f(); if (cost) END(2 * n + 1); break
            switch (which) { RUN(0, sub_005E52F0); RUN(1, sub_005E5250); RUN(2, sub_00403445); }
#undef RUN
            nc_save(&b);
            if (which == 2) { a.eax &= 0xFF; b.eax &= 0xFF; hits += a.eax; } else a.eax = b.eax = 0;
            why = nc_differs(&a, &b);
            if (called != want_called) why = "number of triangle tests";
            else if (memcmp(calls, want_calls, called * sizeof *calls)) why = "triangle tests";
            for (int i = 0; i < 32 && !why; ++i) if (!same_float(want_segment[i], MEM32(SEGMENT + 4 * i))) why = "segment";
            for (int i = 0; i < 40 && !why; ++i) if (!same_float(want[i], MEM32(QUERY + 4 * i))) why = "query";
            if (which == 0) total += called;
            if (why && ++bad < 9) printf("case %u, function %d: %s (%u calls, lifted %u)\n", c, which, why, called, want_called);
        }
    }
    printf("%u worlds, %u triangle tests, %u of %u boxes hit, %u mismatches\n", cases, total, hits, cases * 4, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("ray_world", HARNESS, NAMES, ["ray_world.c"], ["world", "tree", "box"], cases=10000, cost_cases=300,
        plain=["sub_004049E9", "sub_004037AB", "sub_004069BA", "sub_0040AE16", "sub_0060EDE0", "sub_00611970", "sub_006118E0",
               "sub_006118B0", "sub_00409615", "sub_0040AC18", "sub_004062EE", "sub_00408639", "sub_005E00E0"])
