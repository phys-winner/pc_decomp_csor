"""PhysX box against mesh query (android/native/physx_obb.c) against the lifted sub_18166840 and sub_181677C0.
usage: [cases] [seeds] [raw]"""
import module_case

HARNESS = r"""
#define OBJ 0x9000000u      /* the query object */
#define CACHE (OBJ + 0x200)
#define HITS (OBJ + 0x280)
#define BOX (OBJ + 0x300)
#define POSE (OBJ + 0x340)
#define POSE2 (OBJ + 0x380)
#define MODEL (OBJ + 0x400)
#define MESH (OBJ + 0x440)
#define TREE (OBJ + 0x480)
#define NODES (OBJ + 0x1000)
#define LEAVES (OBJ + 0x9000)
#define CORNERS (OBJ + 0x10000)
#define VERTICES (OBJ + 0x20000)
#define HEAP (OBJ + 0x30000)
#define STACK (OBJ + 0x7F000)
#define SPAN 0x80000u
#define F(p) (*(float *)ADDR(p))
void sub_18166840(void); void sub_18166840__lifted(void); void sub_181677C0(void); void sub_181677C0__lifted(void);
static recomp_func_t const bodies[2][2] = { { sub_18166840__lifted, sub_18166840 }, { sub_181677C0__lifted, sub_181677C0 } };

/* the allocator of the engine: an object with a method table */
static uint32_t heap_top; static unsigned grown;
static void heap_take(void) { uint32_t n = MEM32(g_esp + 4); g_eax = heap_top; heap_top += (n + 63) & ~63u; ++grown; if (heap_top > STACK - 0x2000) { fprintf(stderr, "heap\n"); abort(); } g_ecx = rnd(); g_edx = 0; g_esp += 12; }
static void heap_give(void) { g_esp += 8; }
void sub_181630C0(void) { g_eax = OBJ + 0x500; g_esp += 4; }
void sub_18288AEB(void) { g_esp += 4; }        /* the stack cookie check */
static recomp_func_t played(uint32_t va) { return va == 0xE0000001u ? heap_take : va == 0xE0000002u ? heap_give : 0; }

static unsigned odd;
static float unit(void) { return (float)((int)below(20001) - 10000) / 10000; }
static float value(float scale) { static const uint32_t some[] = { 0, 0x80000000u, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0x7F7FFFFFu, 1, 0x80000001u }; return odd && below(odd) == 0 ? float_of(some[below(8)]) : below(12) == 0 ? (float)((int)below(3) - 1) * scale : unit() * scale; }
static void rotation(uint32_t p, uint32_t step)        /* a random orthonormal matrix, now and then the unit matrix */
{
    double q[4], n = 0, w, x, y, z; for (int k = 0; k < 4; ++k) { q[k] = unit() + 1e-3; n += q[k] * q[k]; }
    if (below(5) == 0) { q[0] = 1; q[1] = q[2] = q[3] = 0; n = 1; }
    n = sqrt(n); w = q[0] / n; x = q[1] / n; y = q[2] / n; z = q[3] / n;
    const double r[9] = { 1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x), 2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y) };
    for (int k = 0; k < 9; ++k) F(p + step * (k / 3) + 4 * (k % 3)) = (float)r[k];
    if (odd && below(4) == 0) F(p + step * below(3) + 4 * below(3)) = value(1);
}
static void pose(uint32_t p, float far_) { rotation(p, 16); for (int k = 0; k < 3; ++k) { F(p + 16 * k + 12) = 0; F(p + 48 + 4 * k) = value(far_); } F(p + 60) = 1; }
static void container(uint32_t p, uint32_t data, uint32_t capacity, uint32_t count) { MEM32(p) = capacity; MEM32(p + 4) = count; MEM32(p + 8) = data; F(p + 12) = 2.0f; }

/* a depth-first tree over leaves first..first+count-1 with boxes around their triangles; the number of its nodes */
static float boxes[4096][6], center_max[3], extent_max[3];
static uint32_t nodes, flags_of[4096], skip_of[4096], leaves;
static void bounds(uint32_t first, uint32_t count, float *b)
{
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    for (uint32_t l = first; l < first + count; ++l) for (uint32_t t = MEM32(LEAVES + 4 * l) >> 4, e = t + (MEM32(LEAVES + 4 * l) & 15); t <= e; ++t) for (int c = 0; c < 3; ++c)
        for (int k = 0; k < 3; ++k) { float v = F(VERTICES + 12 * MEM32(CORNERS + 12 * t + 4 * c) + 4 * k); if (v < lo[k]) lo[k] = v; if (v > hi[k]) hi[k] = v; }
    for (int k = 0; k < 3; ++k) { b[k] = (lo[k] + hi[k]) / 2; b[3 + k] = (hi[k] - lo[k]) / 2 * 1.001f + 1e-4f; if (fabsf(b[k]) > center_max[k]) center_max[k] = fabsf(b[k]); if (b[3 + k] > extent_max[k]) extent_max[k] = b[3 + k]; }
}
static void build(uint32_t first, uint32_t count)
{
    const uint32_t me = nodes++;
    bounds(first, count, boxes[me]);
    if (count == 1) flags_of[me] = 0x80000000u | first;
    else if (count == 2) flags_of[me] = 0xC0000000u | first;
    else if (count == 3) { flags_of[me] = 0x80000000u | first; build(first + 1, 2); }
    else { flags_of[me] = 0; build(first, count / 2); build(first + count / 2, count - count / 2); }
    skip_of[me] = nodes - me - 1;
}
/* a height field of side x side squares of 1 m, `per` triangles in a leaf, in the order of a space-filling curve */
static void terrain(uint32_t side, uint32_t per, float rough)
{
    uint32_t t = 0, n = 0, order[1024], squares = 0;
    for (uint32_t y = 0; y <= side; ++y) for (uint32_t x = 0; x <= side; ++x, ++n) { F(VERTICES + 12 * n) = (float)x - side / 2.0f; F(VERTICES + 12 * n + 4) = unit() * rough; F(VERTICES + 12 * n + 8) = (float)y - side / 2.0f; }
    for (uint32_t code = 0; squares < side * side; ++code) { uint32_t x = 0, y = 0; for (int b = 0; b < 8; ++b) { x |= (code >> (2 * b) & 1) << b; y |= (code >> (2 * b + 1) & 1) << b; } if (x < side && y < side) order[squares++] = y * (side + 1) + x; }
    for (uint32_t s = 0; s < squares; ++s) { uint32_t a = order[s], c[6] = { a, a + side + 1, a + 1, a + 1, a + side + 1, a + side + 2 }; for (int k = 0; k < 6; ++k) MEM32(CORNERS + 4 * t++) = c[k]; }
    t /= 3; leaves = 0;
    for (uint32_t at = 0; at < t; at += per) MEM32(LEAVES + 4 * leaves++) = at << 4 | ((t - at < per ? t - at : per) - 1);
}
static void random_mesh(float scale)
{
    uint32_t at = 0; leaves = 1 + below(60);
    for (uint32_t k = 0; k < 3 * 64; ++k) F(VERTICES + 4 * k) = value(scale);
    for (uint32_t l = 0; l < leaves; ++l) { uint32_t n = 1 + below(below(3) ? 3 : 16); MEM32(LEAVES + 4 * l) = at << 4 | (n - 1); for (uint32_t k = 0; k < 3 * n; ++k) MEM32(CORNERS + 12 * at + 4 * k) = below(64); at += n; }
}
static void tree(void)
{
    nodes = 0; memset(center_max, 0, 12); memset(extent_max, 0, 12);
    build(0, leaves);
    for (int k = 0; k < 3; ++k) { F(TREE + 12 + 4 * k) = center_max[k] / 32767; F(TREE + 24 + 4 * k) = extent_max[k] / 65535; }
    for (uint32_t n = 0; n < nodes; ++n) {
        for (int k = 0; k < 3; ++k) { float c = F(TREE + 12 + 4 * k), e = F(TREE + 24 + 4 * k); MEM16(NODES + 20 * n + 2 * k) = c > 0 ? (uint16_t)(int16_t)(boxes[n][k] / c) : 0; MEM16(NODES + 20 * n + 6 + 2 * k) = e > 0 ? (uint16_t)(boxes[n][3 + k] / e) : 0; }
        MEM32(NODES + 20 * n + 12) = flags_of[n]; MEM32(NODES + 20 * n + 16) = skip_of[n];
    }
    MEM32(TREE + 4) = nodes; MEM32(TREE + 8) = NODES;
}
static uint8_t before[SPAN], after[SPAN];
/* Moves one float input to the exact place where the original changes its verdict: there every rounding counts. */
static int32_t order(uint32_t u) { return u & 0x80000000u ? (int32_t)(0x80000000u - u) : (int32_t)u; }
static uint32_t disorder(int32_t v) { return v < 0 ? 0x80000000u - (uint32_t)v : (uint32_t)v; }
static int verdict(uint32_t whole)
{
    static uint8_t kept[SPAN]; const nc_regs r = { .ecx = OBJ, .esp = STACK, .fp_sp = 128 };
    memcpy(kept, (void *)ADDR(OBJ), SPAN); nc_load(&r); heap_top = HEAP + 0x4000;
    bodies[whole][0]();
    const int hit = whole ? MEM32(HITS + 4) != 0 && MEM32(OBJ + 312) : MEM32(OBJ + 312) != *(uint32_t *)(kept + 312);
    memcpy((void *)ADDR(OBJ), kept, SPAN); return hit;
}
static int tie(uint32_t whole, uint32_t p, float other)
{
    const int first = verdict(whole); int32_t a = order(MEM32(p)), b; const uint32_t was = MEM32(p);
    F(p) = other; b = order(MEM32(p));
    if (verdict(whole) == first) { MEM32(p) = was; return 0; }
    while (abs(a - b) > 1) { const int32_t m = a + (b - a) / 2; MEM32(p) = disorder(m); if (verdict(whole) == first) a = m; else b = m; }
    MEM32(p) = disorder(below(2) ? a : b); return 1;
}
int main(int argc, char **argv)
{
    unsigned cases = atoi(argv[2]), seed = atoi(argv[3]), hits = 0, tested = 0, visited = 0, found = 0, payloads = 0, back = 0, idle = 0, ties = 0; const int cost = seed == 99;
    nc_map(); nc_image(argv[1]); nc_seed ^= seed * 0x1234567ull * 2654435761ull; nc_resolver = played;
    for (unsigned n = 0; n < cases; ++n) {
        const uint32_t S = STACK, whole = n & 1;
        const float size = cost ? 0.5f : below(4) == 0 ? 0.05f : below(3) == 0 ? 3.0f : 0.7f;
        for (uint32_t p = OBJ; p < OBJ + 0x600; p += 4) F(p) = value(1);
        odd = cost || below(3) ? 0 : 4 + below(200);
        MEM32(OBJ + 0x500) = OBJ + 0x510; MEM32(OBJ + 0x510) = 0xE0000001u; MEM32(OBJ + 0x51C) = 0xE0000002u;
        heap_top = HEAP + 0x4000;
        container(OBJ + 308, HEAP, cost ? 256 : 1 + below(20), 0); container(HITS, HEAP + 0x1000, cost ? 256 : 1 + below(20), 0); MEM32(CACHE) = HITS;
        MEM32(OBJ + 312) = below(2) ? 0 : below(MEM32(OBJ + 308) + 1); MEM32(HITS + 4) = below(MEM32(HITS) + 1);
        MEM8(OBJ + 304) = cost || below(3);
        MEM32(OBJ + 4) = cost ? 0 : below(8) ? below(2) : below(32);
        MEM32(S) = 0xDEAD0000u;
        const int narrow = !cost && below(3) == 0, plain = !narrow && (cost || below(3) == 0);
        if (narrow) { odd = 0; leaves = 1; MEM32(LEAVES) = 0; for (uint32_t k = 0; k < 9; ++k) { F(VERTICES + 4 * k) = value(1.5f * size); MEM32(CORNERS + 4 * k) = k; } }
        else if (plain) terrain(cost ? 30 : 1 + below(12), 2 + below(2) * 2, 0.3f); else random_mesh(size * (1 + below(4)));
        tree();
        if (!whole) {
            const int fitting = below(2);           /* boxes that touch now and then */
            if (cost) goto query;
            for (uint32_t k = 0; k < (fitting ? 3 : 0); ++k) { F(OBJ + 172 + 4 * k) = value(2 * size); F(OBJ + 184 + 4 * k) = fabsf(value(size)); }
            if (fitting) {
                rotation(OBJ + 124, 12);
                for (int k = 0; k < 9; ++k) F(OBJ + 52 + 4 * k) = fabsf(F(OBJ + 124 + 4 * k)) + 1e-6f;
                for (int k = 0; k < 3; ++k) { double s = 0; for (int j = 0; j < 3; ++j) s += F(OBJ + 184 + 4 * j) * F(OBJ + 52 + 12 * j + 4 * k); F(OBJ + 220 + 4 * k) = (float)s; }
                for (int k = 0; k < 9; ++k) F(OBJ + 232 + 4 * k) = fabsf(value(size));
            } else for (uint32_t p = OBJ + 52; p < OBJ + 268; p += 4) F(p) = p < OBJ + 88 || p >= OBJ + 184 ? fabsf(value(size)) : value(size);
            for (uint32_t k = 0; k < 24; k += 4) MEM32(OBJ + 20 + k) = MEM32(TREE + 12 + k);
            MEM32(OBJ + 16) = OBJ + 308; MEM32(OBJ + 44) = below(3) ? 0 : below(3) - 1;
            MEM32(S + 4) = NODES; MEM32(S + 8) = NODES + 20 * nodes;
            for (int k = 0; k < 20 && narrow; ++k) {
                static const uint8_t inputs[] = { 172, 184, 220, 124, 136, 148, 52, 64, 76, 232, 244, 256 };
                const uint32_t p = OBJ + inputs[below(12)] + 4 * below(3);
                if (tie(0, p, p >= OBJ + 184 || p < OBJ + 88 ? fabsf(value(2 * size)) : value(2 * size))) { ++ties; break; }
            }
        } else {
        query:
            F(BOX) = plain ? unit() * 6 : value(2 * size); F(BOX + 4) = plain ? unit() * 0.5f : value(2 * size); F(BOX + 8) = plain ? unit() * 6 : value(2 * size);
            for (int k = 0; k < 3; ++k) F(BOX + 12 + 4 * k) = cost ? 0.5f : fabsf(value(size));
            rotation(BOX + 24, 12);
            pose(POSE, 20); for (int k = 0; k < 16; ++k) MEM32(POSE2 + 4 * k) = MEM32(POSE + 4 * k);
            if (below(4) == 0 && !cost) F(POSE2 + 48 + 4 * below(3)) += unit() * size;
            MEM32(MODEL + 4) = MESH; MEM32(MODEL + 8) = 3 | (rnd() & 0xF8); MEM32(MODEL + 16) = TREE; MEM32(MODEL + 24) = LEAVES; MEM32(MODEL + 32) = 0;
            MEM32(MESH + 16) = CORNERS; MEM32(MESH + 20) = VERTICES; MEM32(MESH + 8) = 0;
            if (!cost && below(60) == 0) MEM32(MODEL + 32) = LEAVES + 0x1000;
            for (uint32_t k = 0; k < 0x100; ++k) MEM32(LEAVES + 0x1000 + 4 * k) = k;
            MEM32(S + 4) = CACHE; MEM32(S + 8) = BOX; MEM32(S + 12) = MODEL; MEM32(S + 16) = cost || below(4) ? POSE : 0; MEM32(S + 20) = cost || below(4) ? POSE2 : 0;
            if (!MEM32(S + 16) || !MEM32(S + 20)) MEM32(S + 16) = MEM32(S + 20) = 0;
            if (!cost && below(40) == 0) MEM32(MODEL + 4) = 0;
            if (narrow) {
                for (int k = 0; k < 3; ++k) F(TREE + 24 + 4 * k) = 1;
                MEM32(OBJ + 4) = 0; MEM32(HITS + 4) = 0;
                for (int k = 0; k < 20; ++k) if (tie(1, below(3) ? BOX + 4 * below(6) : below(2) ? VERTICES + 4 * below(9) : BOX + 24 + 4 * below(9), value(1.5f * size))) { ++ties; break; }
            }
        }
        if (cost && !whole) {       /* the walk of this query alone: its constants come from the lifted code */
            nc_regs q = { .ecx = OBJ, .esp = S - 0x100, .fp_sp = 128 };
            memcpy((void *)ADDR(S - 0x100), (void *)ADDR(S), 32); MEM32(OBJ + 4) = 0;
            nc_load(&q); sub_181677C0__lifted();
            MEM32(OBJ + 312) = 0; MEM32(OBJ + 16) = OBJ + 308; MEM32(OBJ + 44) = 0; MEM32(S + 4) = NODES; MEM32(S + 8) = NODES + 20 * nodes;
        }
        memset((void *)ADDR(S - 0x1000), 0, 0x1000);
        nc_regs r = { .eax = rnd(), .ecx = OBJ, .edx = rnd(), .ebx = rnd(), .esp = S, .esi = rnd(), .edi = rnd(), .ebp = rnd(), .fp_sp = 128 }, got[2];
        memcpy(before, (void *)ADDR(OBJ), SPAN);
        for (int set = 0; set < 2; ++set) {
            if (set) memcpy((void *)ADDR(OBJ), before, SPAN);
            heap_top = HEAP + 0x4000;
            nc_load(&r); recomp_func_t f = bodies[whole][set];
#define CASE(k) case k: if (set) { BEGIN(2 * k + 1); f(); END(2 * k + 1); } else { BEGIN(2 * k); f(); END(2 * k); } break;
            switch (whole) { CASE(0) CASE(1) }
            nc_save(&got[set]); memset((void *)ADDR(S - 0x1000), 0, 0x1040);
            if (!set) memcpy(after, (void *)ADDR(OBJ), SPAN);
        }
        if (whole) got[0].eax &= 0xFF, got[1].eax &= 0xFF; else got[0].eax = got[1].eax = 0;
        const char *bad = nc_differs(&got[0], &got[1]); char why[100];
        for (uint32_t k = 0; k < SPAN && !bad; k += 4) {
            const uint32_t was = *(uint32_t *)(after + k), is = MEM32(OBJ + k);
            if (was != is && !(k >= 16 && k < 308 && same_float(was, is))) { sprintf(why, "+%x: %08x %08x", k, was, is); bad = why; }
            payloads += was != is;
        }
        if (bad) { printf("case %u, %s, odd %u, %u nodes: %s\n", n, whole ? "query" : "walk", odd, nodes, bad); return 1; }
        if (whole && (!MEM32(MODEL + 4) || *(uint32_t *)(before + 4) & 0x10)) { ++idle; continue; }
        visited += MEM32(OBJ + 44) - (whole ? 0 : *(uint32_t *)(before + 44)); found += MEM32(OBJ + 312);
        if (whole) { tested += MEM32(OBJ + 48); hits += MEM32(OBJ + 4) & 4 ? MEM32(HITS + 4) : 0; back += MEM32(MODEL + 32) != 0; }
    }
    printf("%u cases equal: %u nodes visited, %u leaves found, %u triangles tested, %u hits, %u growths, %u with a remap table, %u without a test, %u at the edge, %u NaN payloads differ\n", cases, visited, found, tested, hits, grown / 2, back, idle, ties, payloads);
    return 0;
}
"""

if __name__ == "__main__":
    module_case.run("physx_obb", "physxcore", HARNESS, ["18166840, tree walk, 1 m box on a 30 x 30 m terrain", "181677C0, the whole query"],
                    cases=20000, seeds=6, cost_cases=400, lifted=["sub_18166840", "sub_181677C0"],
                    plain=["sub_18163120", "sub_18163E20", "sub_18165CB0", "sub_182886D0", "sub_1816F940", "sub_1817B800"],
                    sources=[module_case.ROOT / "android/native/physx_obb.c"])
