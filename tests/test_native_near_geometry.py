"""android/native/near_geometry.c (0x5DC930) against the lifted body, aarch64 under qemu: small worlds of rooms, objects with zones, bones and
faces, characters, and map cells with bodies in some. The lists start with little room, so that they grow. What is called for moving things,
characters and shapes is a stand-in that writes its arguments into a log; the logs are compared with everything else."""
from native_case import run

NAMES = ["sub_005DC930"]
HARNESS = r"""
#define WORLD 0x20000000u
#define TO WORLD                                        /* 0xB10 bytes */
#define LOG (WORLD + 0x1000u)
#define NOTE (WORLD + 0x1800u)
#define HEAP (WORLD + 0x2000u)                          /* lists that grew */
#define LISTS (WORLD + 0x10000u)
#define PEOPLE (WORLD + 0x18000u)
#define COMPARED 0x28000u
#define OBJECTS (WORLD + 0x30000u)
#define BONES (WORLD + 0x34000u)
#define FACES (WORLD + 0x38000u)
#define SPHERES (WORLD + 0x40000u)
#define VERTICES (WORLD + 0x44000u)
#define INDICES (WORLD + 0x48000u)
#define ZONES (WORLD + 0x4C000u)
#define PARTS (WORLD + 0x50000u)
#define MATERIALS (WORLD + 0x54000u)
#define ENTRIES (WORLD + 0x5C000u)
#define KINDS (WORLD + 0x60000u)
#define MODELS (WORLD + 0x70000u)
#define PLACE (WORLD + 0x80000u)
#define SP 0x90000u
#define MAP 0x2501020u
#define CELLS 0x4ACF420u
void sub_005DC930(void);
void sub_005DC930__lifted(void);
static uint32_t logged, heap;
static void note(uint32_t a, uint32_t b) { if (logged < 200) { MEM32(LOG + 8 * logged) = a; MEM32(LOG + 8 * logged + 4) = b; } ++logged; }
static double elapsed;
void sub_00405925(void) { note(1, MEM32(g_ecx + 32)); MEM32(g_ecx + 32) += 1; fp_push(elapsed); elapsed += 0.25; g_esp += 8; }           /* stopwatch */
void sub_0040B258(void) { note(2, MEM32(g_esp + 4) ^ g_ecx); g_eax = 0x1234; g_esp += 8; }
void sub_004074F5(void) { note(3, g_ecx); for (int i = 1; i < 7; ++i) note(30, MEM32(g_esp + 4 * i)); MEM32(TO + 0x50) ^= MEM32(TO) + 3 * MEM32(TO + 8); g_esp += 28; }
void sub_0040BECE(void) { memcpy(GPTR(MEM32(g_esp + 4)), GPTR(g_ecx + 0x100), 20); g_eax = rnd(); g_esp += 8; }                        /* shape */
void sub_00404E94(void) { note(4, g_ecx); g_eax = 0x77; g_esp += 4; }
void sub_0040B73A(void) { note(5, MEM32(g_esp + 4) + 7 * MEM32(g_esp + 8)); g_esp += 4; }
void sub_004020A4(void) { note(6, MEM32(g_esp + 4) + g_ecx); g_esp += 8; }
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }                                                                        /* _CIsqrt */
static void grow(uint32_t size) { uint32_t list = g_ecx, want = MEM32(g_esp + 4); if (want > MEM32(list + 4)) { memcpy(GPTR(HEAP + heap), GPTR(MEM32(list)), size * MEM32(list + 4)); MEM32(list) = HEAP + heap; MEM32(list + 4) = want; heap += size * want; } g_esp += 12; }
void sub_0040B442(void) { grow(12); }
void sub_00402A81(void) { grow(32); }
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
static int plain;
static float number(void) { return plain ? (float)((int)below(9) - 4) * 64.0f : (float)((int)below(40001) - 20000) * 0.01f; }
static int terrain;
static void world(int cost, uint32_t what, uint32_t ignored) {
    enum { COUNT = 4, PER_OBJECT = 60 };
    float at[3] = {8192.0f + (float)below(cost ? 1000 : 247000), (float)below(1000), 8192.0f + (float)below(cost ? 1000 : 247000)};
    int32_t x, z;
    if (!cost && below(10) == 0) at[0] = below(2) ? 100.0f : 300000.0f;
    if (!cost && below(10) == 0) at[2] = below(2) ? -100.0f : 300000.0f;
    for (int i = 0; i < 3; ++i) put(PLACE + 4 * i, at[i]);
    at[1] += 140.0f;
    x = (int32_t)((at[0] < 8192.0f ? 8192.0f : at[0] > 256000.0f ? 256000.0f : at[0]) * 0.00390625f);
    z = (int32_t)((at[2] < 8192.0f ? 8192.0f : at[2] > 256000.0f ? 256000.0f : at[2]) * 0.00390625f);
    memset(GPTR(WORLD), 0, COMPARED);
    for (uint32_t i = 0; i < 0xB10; i += 4) MEM32(TO + i) = rnd();
    MEM32(TO + 0xAA0) = LISTS; MEM32(TO + 0xAA4) = cost ? 400 : 1 + below(40); MEM32(TO + 0xAB0) = LISTS + 0x4000; MEM32(TO + 0xAB4) = cost ? 100 : 1 + below(9);
    put(TO + 0xA9C, 20.0f); MEM32(TO + 0xAC4) = below(3) ? below(5) : ~0u;
    /* the map around the place */
    for (int32_t r = z - 8; r <= z + 8; ++r) for (int32_t c = x - 8; c <= x + 8; ++c) MEM16(MAP + 2 * (uint32_t)(1024 * r + c)) = 0xFFFF;
    terrain = !cost && below(3) == 0;
    MEM32(0x1BC0E6C) = MODELS;
    for (uint32_t i = 0; i < 20; ++i) {
        uint32_t m = MODELS + 72 * i;
        MEM32(m) = below(12); MEM32(m + 4) = below(100); MEM32(m + 8) = below(200); MEM32(m + 28) = below(2) * 8 + (below(3) == 0) * 16;
        put(m + 48, 100.0f); MEM32(m + 64) = MODELS + 0x1000;                 /* a model without vertices and faces */
    }
    if (terrain) for (uint32_t i = 1 + below(3); i; --i) {
        int32_t r = z + (int32_t)below(15) - 7, c = x + (int32_t)below(15) - 7;
        MEM16(MAP + 2 * (uint32_t)(1024 * r + c)) = (uint16_t)(below(9) ? below(20) : 0x4000);
    }
    /* rooms: at most 3 entries in the cells around */
    memset(GPTR(CELLS), 0, 32 * 256);
    MEM32(0x76218C0) = OBJECTS; MEM32(0x76218B0) = PARTS; MEM32(0x6BD89C) = MATERIALS; MEM32(0x6BD8A4) = 6;
    for (uint32_t i = 0, entry = 0; i < 3; ++i) {
        int32_t cx = x / 64 + (cost ? 0 : (int32_t)below(7) - 3), cz = z / 64 + (cost ? 0 : (int32_t)below(7) - 3);
        if (cx < 0 || cz < 0 || cx > 15 || cz > 15 || MEM32(CELLS + 32 * (16 * cz + cx))) continue;
        uint32_t cell = CELLS + 32 * (uint32_t)(16 * cz + cx), n = cost ? 1 : 1 + below(2);
        MEM32(cell) = ENTRIES + 44 * entry; MEM32(cell + 8) = n;
        for (; n; --n, ++entry) {
            uint32_t e = ENTRIES + 44 * entry;
            MEM16(e) = (uint16_t)(cost || below(8) ? 1 : 2); MEM16(e + 2) = (uint16_t)(3 + below(3));
            for (int k = 0; k < 3; ++k) put(e + 28 + 4 * k, plain ? at[k] + (float)((int)below(5) - 2) * 64.0f : at[k] + (float)((int)below(20001) - 10000) * 0.01f);
        }
    }
    for (uint32_t i = 3; i < 6; ++i) { MEM32(0x1BBF654 + 4 * i) = i - 3; MEM32(0x1BBFA50 + 4 * i) = cost ? 1 : below(3); }
    for (uint32_t i = 0; i < 30; ++i) {
        uint32_t p = PARTS + 200 * i;
        MEM32(p + 72) = below(3) ? below(8) : ~0u; MEM8(p + 76) = (uint8_t)rnd(); MEM32(p + 88) = below(4) == 0;
    }
    for (uint32_t i = 0; i < 6; ++i) MEM8(MATERIALS + 1608 * i + 484) = (uint8_t)rnd();
    MEM8(484) = (uint8_t)rnd();                         /* what a missing material reads */
    for (uint32_t i = 0; i < COUNT + 1; ++i) {
        uint32_t o = OBJECTS + 1380 * i, faces = PER_OBJECT;
        MEM8(o + 269) = !cost && below(8) == 0; MEM8(o + 270) = below(5) == 0; MEM32(o + 84) = below(4) ? rnd() & ~0x10000u : rnd();
        for (int k = 0; k < 3; ++k) { float a = number(), b = number(); if (cost || below(3)) { a = -500.0f; b = 500.0f; } put(o + 0x8C + 4 * k, a < b ? a : b); put(o + 0x98 + 4 * k, a < b ? b : a); }
        MEM32(o + 0x188) = VERTICES + 12 * 60 * i; MEM32(o + 0x190) = FACES + 52 * PER_OBJECT * i; MEM32(o + 0x1E4) = SPHERES + 16 * PER_OBJECT * i;
        MEM32(o + 0x238) = BONES + 616 * 5 * i; MEM32(o + 0x240) = below(5); MEM32(o + 0x268) = ZONES + 76 * 4 * i; MEM32(o + 0x270) = below(4);
        for (uint32_t v = 0; v < 60; ++v) for (int k = 0; k < 3; ++k) put(VERTICES + 12 * (60 * i + v) + 4 * k, number());
        for (uint32_t f = 0; f < faces; ++f) {
            uint32_t face = FACES + 52 * (PER_OBJECT * i + f), sphere = SPHERES + 16 * (PER_OBJECT * i + f);
            for (int k = 0; k < 4; ++k) MEM16(face + 2 * k) = (uint16_t)below(60);
            if (below(3) == 0) MEM16(face + 6) = MEM16(face + 4);
            for (int k = 0; k < 3; ++k) { put(face + 24 + 4 * k, plain ? (float)((int)below(3) - 1) : (float)((int)below(2001) - 1000) * 0.001f); put(sphere + 4 * k, number()); }
            put(sphere + 12, plain ? (float)below(4) * 32.0f : (float)below(cost ? 5000 : 20000) * 0.01f);
            MEM32(face + 36) = (rnd() & 0x8000001Fu & (below(4) ? 0x1Fu : ~0u)) | (below(6) == 0 ? 0x20u : 0) | (below(9) == 0 ? 0x40000000u : 0) | below(5) << 24;
        }
        for (uint32_t k = 0; k < 5; ++k) { uint32_t b = BONES + 616 * (5 * i + k); MEM32(b + 100) = below(12); MEM32(b + 108) = INDICES + 2 * below(300); MEM32(b + 112) = below(30); }
        for (uint32_t k = 0; k < 4; ++k) {
            uint32_t q = ZONES + 76 * (4 * i + k);
            MEM32(q) = cost ? 50 : below(60); MEM32(q + 68) = INDICES + 2 * below(300);
            for (int j = 0; j < 3; ++j) { float a = number(), b = number(); put(q + 20 + 4 * j, a < b ? a : b); put(q + 32 + 4 * j, a < b ? b : a); }
        }
    }
    for (uint32_t i = 0; i < 400; ++i) MEM16(INDICES + 2 * i) = (uint16_t)below(PER_OBJECT);
    /* characters */
    MEM32(0x8782C24) = PEOPLE; MEM32(0x8782C2C) = cost ? 3 : below(6); MEM32(0x8782C14) = KINDS;
    for (uint32_t i = 0; i < 5; ++i) {
        uint32_t w = PEOPLE + 8076 * i, k = KINDS + 0x2E78 * i;
        put(w + 16, below(5) ? 1.0f : below(2) ? 0.0f : -1.0f); MEM32(w + 0x164) = below(5); MEM32(w + 3196) = below(3) ? ~0u : below(4); MEM32(w + 3180) = below(4);
        MEM32(w + 208) = rnd(); MEM32(w + 216) = rnd() & (below(2) ? 0x7u : ~0u); MEM32(w + 0x68) = below(3) ? 0 : ~0u; MEM8(w + 8049) = below(2); MEM8(w + 505) = below(2); MEM32(w + 508) = rnd(); MEM32(w + 584) = below(2) ? rnd() : 0;
        for (int j = 0; j < 3; ++j) put(w + 0x100 + 4 * j, at[j] + number() * (below(3) ? 1.0f : 4.0f));
        put(w + 0x10C, (float)below(100)); put(w + 0x110, (float)below(200));
        put(k + 3588, number()); MEM32(k + 11880) = rnd() & (below(2) ? 0x100u : 0x118u);
    }
    put(0x877C64C, (float)below(100));
    (void)what; (void)ignored;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, faces = 0, bodies = 0, looked = 0, grown = 0, calls = 0, splits = 0;
    static uint8_t before[COMPARED], want[COMPARED];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x88633F4) = 1;                                /* the CRT found SSE2 */
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t what = cost ? 0x7FF : below(3) == 0 ? 0 : below(3) == 0 ? 0x7FF : below(40) == 0 ? 0x10000 : (rnd() & 0x7FF) | (below(5) ? 8 : 0), ignored = cost ? 0 : below(3) ? rnd() & 0x1B : rnd() & 0x8000001F;
        uint32_t arguments[5] = {0xDEAD0000u, PLACE, what, 0, ignored}, spent;
        plain = !cost && below(3) == 0;
        world(cost, what, ignored);
        arguments[3] = bits_of(plain ? (float)below(5) * 32.0f : cost ? 60.0f : (float)below(30000) * 0.01f);
        g_eax = rnd(); g_ecx = TO; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), COMPARED); spent = MEM32(0x877C64C);
        logged = heap = 0; elapsed = 0.0;
        BEGIN(0); sub_005DC930__lifted(); END(0);
        nc_save(&a);
        grown += heap != 0; calls += logged;
        if (what != 0x10000) faces += MEM32(TO + 8), bodies += MEM32(TO + 4), looked += MEM32(TO + 12), splits += terrain && !(ignored & 4) && (!what || (what & 12) == 12);
        MEM32(NOTE) = logged; MEM32(NOTE + 4) = MEM32(0x877C64C); MEM32(0x877C64C) = spent;
        memcpy(want, GPTR(WORLD), COMPARED); memcpy(GPTR(WORLD), before, COMPARED);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        logged = heap = 0; elapsed = 0.0;
        int split = terrain && !(ignored & 4) && (!what || (what & 12) == 12);
        if (split) { logged = 0; }
        BEGIN(1); sub_005DC930(); END(1);
        nc_save(&b);
        MEM32(NOTE) = logged; MEM32(NOTE + 4) = MEM32(0x877C64C);
        if (split) {                                     /* the stopwatch may have run twice: leave it out */
            uint32_t skip = logged - ((uint32_t *)(want + 0x1800))[0];
            if (skip != 0 && skip != 2) printf("%u calls more\n", skip);
            else { memmove(GPTR(LOG), GPTR(LOG + 8 * skip), 1600 - 8 * skip); if (skip) memset(GPTR(LOG + 8 * (logged - skip)), 0, 8 * skip); }
            MEM32(NOTE) -= skip;
            memcpy(want + 0x1804, GPTR(NOTE + 4), 4);
        }
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < COMPARED && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u: %s, what %x ignored %x terrain %d plain %d\n", c, why, what, ignored, terrain, plain);
    }
    printf("%u cases: %u of %u faces near, %u bodies, lists grew in %u, %u calls out, %u with map bodies, %u mismatches\n", cases, faces, looked, bodies, grown, calls, splits, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("near_geometry", HARNESS, NAMES, ["near_geometry.c"], ["3 rooms, 150 faces, 3 characters"], cases=20000, cost_cases=300,
        plain=["sub_0060E408", "sub_0060E3B0", "sub_0060E2D8", "sub_006145C8", "sub_0060E280", "sub_0060E4A0", "sub_0040A583", "sub_004081BB", "sub_0040BBFE", "sub_00406EC9", "sub_004030FD", "sub_0040A6B9"])
