"""android/native/portal_walk.c (0x508310) against the lifted body with its callees, aarch64 under qemu.

The harness plays the callback (logs its arguments, sometimes marks another place as seen) and the growth of the two arrays.
Compared: the log, all objects and arrays, eax, esp, the callee-saved registers and the x87 stack."""
from native_case import run

NAMES = ["sub_0040896D"]
HARNESS = r"""
#define WALKER 0x20000000u
#define TABLE 0x20000100u
#define PLACE_AT 0x20001000u
#define OBJECTS 0x20010000u
#define END_OF_OBJECTS 0x21000000u
#define SP 0x90000u
#define PLACE 0x564u
void sub_0040896D(void); void sub_0040896D__lifted(void);
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }                                      /* _CIsqrt */
static uint32_t calls[4000][6], called, salt, free_at, places, visited;
static int cost;
static uint32_t make(uint32_t bytes) {
    uint32_t at = free_at;
    free_at += (bytes + 3 & ~3u) + 4 * below(4);
    if (free_at >= END_OF_OBJECTS) { fprintf(stderr, "objects full\n"); exit(3); }
    return at;
}
static void callback(void) {
    uint32_t h = (MEM32(g_esp + 4) * 2654435761u ^ salt) >> 8;
    if (++visited > 60 || free_at > END_OF_OBJECTS - 0xA00000u) for (uint32_t p = 0; p < places; ++p) MEM32(PLACE_AT + PLACE * p + 0x54) |= 0x100000;    /* paths grow without end in a random graph */
    if (!cost) {
        uint32_t *c = calls[called++];
        if (called > 4000) abort();
        c[0] = g_ecx; c[1] = g_esp; c[2] = MEM32(g_esp + 4); c[3] = MEM32(g_esp + 8); c[4] = MEM32(WALKER + 0x1C); c[5] = MEM32(WALKER + 0x54);
        if (h % 13 == 0 && visited <= 60 && free_at < END_OF_OBJECTS - 0xA00000u) MEM32(PLACE_AT + PLACE * (h / 13 % places) + 0x54) ^= 0x100000;
    }
    g_eax = h; g_ecx = g_edx = salt;
    g_esp += 12;
}
static recomp_func_t resolve(uint32_t va) { return va == 0x11110004u ? callback : NULL; }
/* resize of an array {pointer, capacity, count}: new memory, as after a realloc that moves */
static void resize(uint32_t size) {
    uint32_t list = g_ecx, count = MEM32(g_esp + 4), to = free_at, old = MEM32(list + 4);
    free_at += size * count;
    if (free_at >= END_OF_OBJECTS) { fprintf(stderr, "objects full\n"); exit(3); }
    for (uint32_t i = 0; i < size * (old < count ? old : count); i += 4) MEM32(to + i) = MEM32(MEM32(list) + i);
    MEM32(list) = to; MEM32(list + 4) = MEM32(list + 8) = count;
    g_eax = to; g_ecx = g_edx = salt;
    g_esp += 12;
}
void sub_00403BF7(void) { resize(0x74); }
void sub_00406F4B(void) { resize(100); }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static void world(unsigned odd) {
    places = cost ? 14 : 1 + below(12);
    free_at = OBJECTS;
    for (uint32_t i = 0; i < 0x100; i += 4) MEM32(WALKER + i) = rnd();
    MEM32(0x76218C0u) = PLACE_AT; MEM32(0x76218C8u) = places;
    MEM32(WALKER) = TABLE; MEM32(TABLE + 4) = 0x11110004u;
    MEM8(WALKER + 0x14) = below(4) != 0; MEM8(WALKER + 0x15) = below(4) != 0;
    MEM32(WALKER + 0x18) = below(2) ? ~0u : below(4); MEM32(WALKER + 0x20) = 1u << below(3);
    put(WALKER + 0x2C, 50 + below(1000)); MEM16(WALKER + 0x28) = below(3) ? 0 : below(3) * 0x101 & rnd();
    for (int i = 0; i < 3; ++i) { put(WALKER + 0x30 + 4 * i, coordinate(odd)); put(WALKER + 0x3C + 4 * i, 0.0f); }
    if (below(cost ? 4 : 2) == 0) for (int i = 0; i < 3; ++i) put(WALKER + 0x3C + 4 * i, below(3) ? coordinate(odd) * 0.01f : -0.0f);
    MEM32(WALKER + 0x48) = 0;
    if (below(3) == 0) {
        uint32_t v = MEM32(WALKER + 0x48) = make(96);
        for (int i = 0; i < 24; ++i) put(v + 4 * i, i % 4 == 3 ? fabsf(coordinate(odd)) * (below(4) ? -3 : 1) : coordinate(odd) * 0.01f);
    }
    MEM32(WALKER + 0x50) = cost ? 400 : 1 + below(12); MEM32(WALKER + 0x54) = cost ? 0 : below(MEM32(WALKER + 0x50) + 1); MEM32(WALKER + 0x4C) = make(0x74 * MEM32(WALKER + 0x50));
    for (uint32_t i = 0; i < 0x74 * MEM32(WALKER + 0x54); i += 4) MEM32(MEM32(WALKER + 0x4C) + i) = rnd();
    MEM32(PLACE_AT - PLACE + 0x54) = 0x100000;             /* the original asks place -1 for portal 255 */
    for (uint32_t p = 0; p < places; ++p) {
        uint32_t at = PLACE_AT + PLACE * p, n = below(100) ? 1 + below(9) : cost ? 9 : 257 + below(3), points = 4 + below(40), v;
        for (uint32_t i = 0; i < PLACE; i += 4) MEM32(at + i) = rnd();
        MEM32(at + 0x54) = rnd() & ~0x100000u; MEM8(at + 0x10D) = below(8) == 0; MEM32(at + 0x144) = below(6) ? 7 : 2;
        MEM32(at + 0x20C) = below(3) ? ~0u : below(5);
        for (int i = 0; i < 3; ++i) put(at + 0xEC + 4 * i, coordinate(odd));
        v = MEM32(at + 0x188) = make(12 * points); for (uint32_t i = 0; i < 3 * points; ++i) put(v + 4 * i, coordinate(odd));
        v = MEM32(at + 0x1E4) = make(16 * n); for (uint32_t i = 0; i < 4 * n; ++i) put(v + 4 * i, coordinate(odd));
        MEM32(at + 0x230) = n;
        MEM32(at + 0x24C) = cost ? 100 : 1 + below(4); MEM32(at + 0x250) = cost ? 0 : below(MEM32(at + 0x24C) + 1); MEM32(at + 0x248) = make(100 * MEM32(at + 0x24C));
        for (uint32_t i = 0; i < 100 * MEM32(at + 0x24C); i += 4) MEM32(MEM32(at + 0x248) + i) = 0x55000000u + i;
        v = MEM32(at + 0x190) = make(0x34 * n);
        for (uint32_t i = 0; i < n; ++i, v += 0x34) {
            float sum = 0;
            for (int k = 0; k < 13; ++k) MEM32(v + 4 * k) = rnd();
            for (int k = 0; k < 4; ++k) MEM16(v + 2 * k) = below(points);
            for (int k = 0; k < 3; ++k) { put(v + 0x18 + 4 * k, coordinate(odd) * 0.01f); sum += float_of(MEM32(v + 0x18 + 4 * k)) * float_of(MEM32(WALKER + 0x30 + 4 * k)); }
            if (sum < 0 && below(3)) for (int k = 0; k < 3; ++k) MEM32(v + 0x18 + 4 * k) ^= 0x80000000u;
            MEM32(v + 0x24) = (rnd() & ~0x20u) | (below(cost ? 50 : 12) || n > 200 ? 0x20 : 0);
            MEM32(v + 0x2C) = below(6) || n > 200 && i < 250 ? below(places) : ~below(3);
        }
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, visits = 0, outside = 0, used = 0;
    static uint8_t before[END_OF_OBJECTS - WALKER], want[END_OF_OBJECTS - WALKER];
    static uint32_t log_a[4000][6];
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t made, called_a, arguments[4] = {0xDEAD0000u, 0, 0, below(4)};
        memset(GPTR(WALKER), 0, used);
        world(cost || c % 4 ? 0 : 60);
        salt = rnd();
        arguments[1] = below(places);
        if (cost) MEM8(PLACE_AT + PLACE * arguments[1] + 0x10D) = 0;
        if (below(3) == 0) { arguments[2] = make(100); for (int i = 0; i < 25; ++i) put(arguments[2] + 4 * i, i % 4 == 3 ? -fabsf(coordinate(0)) : coordinate(0) * 0.01f); }
        made = free_at;
        memcpy(before, GPTR(WALKER), made - WALKER);
        g_eax = rnd(); g_ecx = WALKER; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 16);
        nc_save(&in);
        called = visited = 0;
        if (cost) BEGIN(0);
        sub_0040896D__lifted();
        if (cost) END(0);
        nc_save(&a);
        called_a = called;
        memcpy(log_a, calls, sizeof(uint32_t) * 6 * called);
        used = free_at - WALKER;
        memcpy(want, GPTR(WALKER), used);
        memset(GPTR(WALKER), 0, used);
        memcpy(GPTR(WALKER), before, made - WALKER);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 16);
        free_at = made; called = visited = 0;
        if (cost) BEGIN(1);
        sub_0040896D();
        if (cost) END(1);
        nc_save(&b);
        if (free_at - WALKER > used) used = free_at - WALKER;
        visits += MEM32(WALKER + 0x54); outside += MEM8(WALKER + 0x28) == 1;
        why = nc_differs(&a, &b);
        if (!why && called != called_a) why = "number of callbacks";
        if (!why && memcmp(log_a, calls, sizeof(uint32_t) * 6 * called)) why = "callbacks";
        for (uint32_t i = 0; i < used && !why; i += 4) {
            uint32_t w;
            memcpy(&w, want + i, 4);
            if (!same_float(w, MEM32(WALKER + i))) { why = "memory"; printf("at %x: %x, lifted %x\n", WALKER + i, MEM32(WALKER + i), w); }
        }
        if (why && ++bad < 9) printf("case %u: %s (%u places, %u items)\n", c, why, places, MEM32(WALKER + 0x54));
    }
    printf("%u walks, %u items, %u with a view outside, %u mismatches\n", cases, visits, outside, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("portal_walk", HARNESS, NAMES, ["portal_walk.c"], ["walk through the portals"], cases=20000, cost_cases=500,
        plain=["sub_0040B96A", "sub_004085D0", "sub_004065F0", "sub_00403724", "sub_004094DA", "sub_00407662", "sub_004042D7", "sub_00405BF0", "sub_0040AF47"])
