"""Compare the room query used by projected marks with its lifted x86 body on AArch64.

Vary the map borders, terrain fallback, masks, moving lists and overlapping room boxes.
Compare all output bytes, including the fields the query is meant to leave untouched.
"""
from native_case import run

HARNESS = r"""
#define WORLD 0x20000000u
#define OBJECTS (WORLD + 0x20000u)
#define BONES (WORLD + 0x24000u)
#define FACES (WORLD + 0x28000u)
#define SPHERES (WORLD + 0x30000u)
#define VERTICES (WORLD + 0x34000u)
#define INDICES (WORLD + 0x38000u)
#define ZONES (WORLD + 0x39000u)
#define ENTRIES (WORLD + 0x3A000u)
#define MAP 0x2441020u
#define CELLS 0x4ACF420u
#define TO 0x885F738u
#define SP 0x90000u
void sub_005F1080(void);
void sub_005F1080__lifted(void);
static uint32_t moved;
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }
static void grow(uint32_t size) {
    uint32_t list = g_ecx, want = MEM32(g_esp + 4), from = MEM32(list);
    if (want > MEM32(list + 4)) {
        if (size * want > (size == 12 ? 0x9000 : 0x7000)) abort();
        memcpy(GPTR(from ^ 0x10000), GPTR(from), size * MEM32(list + 4));
        MEM32(list) = from ^ 0x10000; MEM32(list + 4) = want; ++moved;
    }
    g_esp += 12;
}
void sub_0040B442(void) { grow(12); }
void sub_00402A81(void) { grow(32); }
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
static float number(void) { return ((int)below(40001) - 20000) * 0.01f; }
static void bounds(uint32_t p, int wide) {
    for (int j = 0; j < 3; ++j) {
        float a = wide ? -512 : number(), b = wide ? 512 : number();
        put(p + 4*j, fminf(a, b)); put(p + 12 + 4*j, fmaxf(a, b));
    }
}
static void world(int cost, unsigned c, uint32_t *args) {
    float x = below(262144), y = number(), z = below(262144);
    float radius = cost ? 256.0f : c % 5 ? (float)below(40000) * 0.01f : 500 * (float)below(4);
    if (cost) x = z = 132000;
    else if (c % 16 == 0) x = z = c % 32 ? 262143 : 0;
    args[1] = bits_of(x); args[2] = bits_of(y); args[3] = bits_of(z); args[4] = bits_of(radius);
    args[5] = cost ? 1 : (rnd() & ~255u) | below(2);
    y = (float)((double)y + radius * 0.5);
    int tx = (int)x / 512, tz = (int)z / 512;
    tx = tx < 6 ? 6 : tx > 508 ? 508 : tx;
    tz = tz < 6 ? 6 : tz > 508 ? 508 : tz;
    for (int r = tz - 4; r <= tz + 4; ++r)
        memset(GPTR(MAP + 2 * (r * 512 + tx - 4)), 255, 18);
    if (!cost && c % 13 == 0) MEM16(MAP + 2 * (tz * 512 + tx + 1)) = 0;
    memset(GPTR(CELLS), 0, 256 * 32);
    MEM32(0x76218C0) = OBJECTS;
    for (int i = 0, e = 0; i < 3; ++i) {
        int cx = (int)x / 16384 + (cost ? i - 1 : i ? (int)below(7) - 3 : 0);
        int cz = (int)z / 16384 + (cost || !i ? 0 : (int)below(7) - 3);
        if ((unsigned)cx > 15 || (unsigned)cz > 15 || (!cost && c % 17 == 0)) continue;
        uint32_t cell = CELLS + 32 * (cz * 16 + cx), n = cost ? 1 : 1 + below(2);
        MEM32(cell) = ENTRIES + 44 * e; MEM32(cell + 8) = n;
        for (uint32_t j = 0; j < n; ++j, ++e) {
            uint32_t item = ENTRIES + 44 * e;
            MEM16(item) = cost || below(8) ? 1 : 2;
            MEM16(item + 2) = i;
            put(item + 28, x + number() * 0.25f); put(item + 32, y); put(item + 36, z + number() * 0.25f);
        }
    }
    for (int i = 0; i < 3; ++i) {
        MEM32(0x1BBF654 + 4 * i) = i; MEM32(0x1BBFA50 + 4 * i) = cost ? 1 : below(3);
        put(0x877E444 + 4 * i, cost ? (float)(i == 1) : number() * 0.005f);
    }
    if (c % 10 == 0) for (int i = 0; i < 4; ++i) {
        uint32_t o = OBJECTS + 1380 * i;
        MEM8(o + 269) = !cost && below(8) == 0;
        bounds(o + 0xA4, cost || below(3));
        MEM32(o + 0x188) = VERTICES; MEM32(o + 0x190) = FACES; MEM32(o + 0x1E4) = SPHERES;
        MEM32(o + 0x238) = BONES; MEM32(o + 0x268) = ZONES + i * 4 * 76; MEM32(o + 0x270) = below(5);
        for (int k = 0; k < 4; ++k) {
            uint32_t q = MEM32(o + 0x268) + 76*k;
            MEM32(q) = cost ? 48 : below(49); MEM32(q + 68) = INDICES + 2*below(128);
            bounds(q + 20, below(5) == 0);
        }
    }
    if (c % 10 == 0) {
        for (int k = 0; k < 6; ++k) MEM32(BONES + 616*k + 112) = rnd();
        for (int k = 0; k < 176; ++k) MEM16(INDICES + 2*k) = below(48);
        for (int i = 0; i < 48; ++i) {
            uint32_t f = FACES + 52*i, sphere = SPHERES + 16*i;
            for (int j = 0; j < 4; ++j) MEM16(f + 2*j) = below(48);
            if (below(3) == 0) MEM16(f + 6) = MEM16(f + 4);
            for (int j = 0; j < 3; ++j) {
                put(f + 24 + 4*j, number() * 0.005f);
                put(sphere + 4*j, number() * 2); put(VERTICES + i*12 + 4*j, number());
            }
            put(sphere + 12, below(100));
            MEM32(f + 36) = (below(3) ? 0 : below(6) << 24) | (below(4) ? 0 : rnd() & 0x40000030);
        }
    }
    if (!cost && c % 10 == 8) {
        /* Tight cases on both sides of the normal and radius cutoffs. */
        uint32_t cell = CELLS + 32 * (16 * ((int)z / 16384) + (int)x / 16384);
        memset(GPTR(CELLS), 0, 256 * 32);
        MEM32(cell) = ENTRIES; MEM32(cell + 8) = 1;
        MEM16(ENTRIES) = 1; MEM16(ENTRIES + 2) = 0;
        put(ENTRIES + 28, x); put(ENTRIES + 32, y); put(ENTRIES + 36, z);
        MEM32(0x1BBF654) = 0; MEM32(0x1BBFA50) = 1;
        put(0x877E444, 0); put(0x877E448, 1); put(0x877E44C, 0);
        MEM8(OBJECTS + 269) = 0; bounds(OBJECTS + 0xA4, 1);
        MEM32(OBJECTS + 0x270) = 0;
        MEM32(ZONES) = 6; MEM32(ZONES + 68) = INDICES;
        args[4] = bits_of(256); args[2] = bits_of(-128); put(ENTRIES + 32, 0);
        for (int i = 0; i < 6; ++i) {
            uint32_t f = FACES + 52*i, sphere = SPHERES + 16*i;
            MEM16(INDICES + 2*i) = i; MEM32(f + 36) = 0;
            put(f + 24, 0); put(f + 28, i == 0 ? 0.39999997f : 0.4f); put(f + 32, 0);
            put(sphere, 0); put(sphere + 4, i == 1 ? 256.00003f : 256); put(sphere + 8, 0); put(sphere + 12, 0);
        }
        MEM32(FACES + 2 * 52 + 28) = 0x7F800011; /* x87 unordered compare and store */
        put(SPHERES + 3 * 16 + 4, NAN);         /* exceptional _CIsqrt */
    }
    memset(GPTR(TO), 0xB7, 0x13B8);
    MEM32(TO + 0xAA0) = WORLD; MEM32(TO + 0xAA4) = cost ? 720 : 1 + below(60);
    MEM32(TO + 0xAB0) = WORLD + 0x9000; MEM32(TO + 0xAB4) = cost ? 180 : 1 + below(8);
}
int main(int argc, char **argv) {
    uint32_t cases = atoi(argv[2]), bad = 0, faces = 0, resizes = 0;
    static uint8_t before[0x13B8], want[0x13B8], out[0x20000];
    int cost = atoi(argv[3]) == 99;
    if (atoi(argv[3]) == 2) setenv("CRYO_NATIVE", "004013C5,005F1080", 1);
    nc_map(); nc_image(argv[1]); MEM32(0x88633F4) = 1;
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        uint32_t args[6] = {0xDEAD0000u}, moves;
        world(cost, c, args);
        g_eax = rnd(); g_ebx = rnd(); g_ecx = rnd(); g_edx = rnd(); g_esp = SP;
        g_edi = rnd(); g_esi = rnd(); g_ebp = rnd(); g_fp_top = 0;
        memcpy(GPTR(SP), args, sizeof args); nc_save(&in);
        memcpy(before, GPTR(TO), sizeof before);
        memset(GPTR(WORLD), 0x53, sizeof out); moved = 0;
        BEGIN(0); sub_005F1080__lifted(); END(0);
        nc_save(&a); faces += MEM32(TO + 8); moves = moved; resizes += moved;
        memcpy(want, GPTR(TO), sizeof want); memcpy(out, GPTR(WORLD), sizeof out);
        memcpy(GPTR(TO), before, sizeof before); memset(GPTR(WORLD), 0x53, sizeof out);
        nc_load(&in); memcpy(GPTR(SP), args, sizeof args); moved = 0;
        BEGIN(1); sub_005F1080(); END(1);
        nc_save(&b);
        const char *why = nc_differs(&a, &b);
        if (!why && moves != moved) why = "resizes";
        if (!why && memcmp(want, GPTR(TO), sizeof want)) why = "globals";
        if (!why && memcmp(out, GPTR(WORLD), sizeof out)) {
            why = "output";
            if (bad < 7) for (uint32_t i = 0; i < sizeof out; i += 4) {
                uint32_t wanted; memcpy(&wanted, out + i, 4);
                if (wanted != MEM32(WORLD + i)) {
                    printf("word +%x native %x lifted %x\n", i, MEM32(WORLD + i), wanted); break;
                }
            }
        }
        if (why && ++bad < 8)
            printf("case %u: %s eax=%x/%x faces=%u/%u\n", c, why, a.eax, b.eax, *(uint32_t *)(want + 8), MEM32(TO + 8));
    }
    printf("%u queries, %u faces, %u resizes, %u mismatches\n", cases, faces, resizes, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("decal_geometry", HARNESS, ["sub_005F1080"], ["decal_geometry.c"],
        ["3 rooms, 144 faces"], cases=6000, cost_cases=200,
        plain=["sub_0060E408", "sub_0060E3B0", "sub_0060E2D8", "sub_006145C8", "sub_0060E280",
               "sub_0060E4A0", "sub_0040A583", "sub_004081BB", "sub_0040BBFE"])
