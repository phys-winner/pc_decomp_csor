"""android/native/object_light.c (0x5249C0, 0x5198E0) against the lifted bodies with their small callees, aarch64 under qemu.

The harness plays the timer of the icicles, their creation and the script call; it logs them and lets them change flags and lists.
eax of 0x5198E0 (left over by its last callee) is not compared: no caller reads it."""
from native_case import run

NAMES = ["sub_005249C0", "sub_005198E0"]
HARNESS = r"""
#define WORLD 0x20000000u
#define TYPES WORLD
#define PLACES (WORLD + 0x2000u)
#define ZONES (WORLD + 0x20000u)
#define RECORDS (WORLD + 0x22000u)
#define LISTS (WORLD + 0x28000u)
#define SPACE (WORLD + 0x2F000u)
#define BODIES (WORLD + 0x30000u)
#define STATES (WORLD + 0x3F000u)
#define OBJECTS (WORLD + 0x40000u)
#define END_OF_WORLD (WORLD + 0x60000u)
#define SECTORS 0x4ACF420u
#define VARIABLES 0x87E1998u
#define SP 0x90000u
enum { SETS = 6, N_PLACES = 80, N_ZONES = 30, N_RECORDS = 100, N_TYPES = 20 };
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t record[1 << 16], recorded, salt, changes;
static int cost;
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static void note(uint32_t v) { if (recorded < 1 << 16) record[recorded++] = v; }
static uint32_t mix(uint32_t v) { v = (v ^ salt) * 0x9E3779B1u; return v ^ v >> 15; }
static void step(uint32_t which, uint32_t seen, int arguments) {
    note(which); note(seen);
    for (int i = 1; i <= arguments; ++i) note(MEM32(g_esp + 4 * i));
    g_esp += 4;
    ++changes;
    g_eax = g_ecx = g_edx = salt * 77 + changes;
}
void sub_0060EA70(void) { memcpy(GPTR(MEM32(g_esp + 4)), GPTR(MEM32(g_esp + 8)), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }      /* memcpy */
void sub_00407C84(void) { uint32_t object = g_ecx; step(1, object, 0); MEM8(object + 0x84) = 1; put(object + 0x80, 12.0f); }
void sub_0040A443(void) { uint32_t object = MEM32(g_esp + 4); step(2, 0, 1); MEM32(object + 0x80) += 1; if (mix(changes) % 8 == 0) MEM32(object + 0x3C) = 1 + mix(changes) % 60; }
void sub_00407D4C(void) { uint32_t object = OBJECTS + 0x104 * MEM32(g_esp + 4); step(3, 0, 1); MEM32(object + 0x0C) |= 0x48; }
void sub_00401591(void) {
    uint32_t sector = SECTORS + 0x20 * (mix(changes) % 256);
    step(4, 0, 2);
    for (int i = 0; i < 40; ++i) note(MEM32(VARIABLES + 4 * i));
    if (mix(changes + 1) % 4 == 0 && (int32_t)MEM32(sector + 0x18) > 0) --MEM32(sector + 0x18);
}
static float some(unsigned odd) { return odd && below(odd) == 0 ? coordinate(3) : below(4) ? (float)(int)below(101) * 0.01f : (float)(int)below(3); }
static void light_state(uint32_t at, unsigned odd, int record_too) {
    for (int i = 0; i < 0x48; i += 4) put(at + i, some(odd));
    MEM16(at) = below(3) ? below(SETS) : below(5) ? 0xFFFF : rnd();
    MEM16(at + 2) = below(3) ? below(SETS) : below(5) ? 0xFFFF : rnd();
    put(at + 4, below(3) ? some(odd) : below(2) ? 0.0f : -1.0f);
    if (record_too) { MEM32(at + 0x28) = cost || below(8) ? 8 : below(9); MEM32(at + 0x44) = below(6); }
    put(at + 0x2C, below(4) == 0 ? some(odd) : below(2) ? 1.0f : 0.0f);
}
static void world(unsigned odd) {
    uint32_t objects = cost ? 400 : 1 + below(450), bodies = below(60), id = 1;
    for (uint32_t i = 0; i < END_OF_WORLD - WORLD; i += 4) MEM32(WORLD + i) = rnd();
    MEM32(0xB90058) = TYPES; MEM32(0xB90068) = OBJECTS; MEM32(0x76218C0) = PLACES; MEM32(0x76218B0) = ZONES; MEM32(0x4AD1450) = RECORDS; MEM32(0x76218C8) = N_PLACES - below(3);
    MEM32(0x87B8D7C) = SPACE; MEM32(SPACE + 0x14) = BODIES; MEM32(SPACE + 0x1C) = bodies;
    for (uint32_t i = 0; i < bodies; ++i) { MEM32(BODIES + 0xAC * i) = id; id += 1 + below(3); }
    for (uint32_t i = 0; i < N_TYPES; ++i) { MEM32(TYPES + 0xA4 * i + 0x48) = below(2) ? rnd() : 0; MEM32(TYPES + 0xA4 * i + 0x54) = below(2) ? rnd() : 0; }
    for (uint32_t i = 0; i < N_PLACES; ++i) { MEM32(PLACES + 0x564 * i + 0x14C) = below(12) ? below(N_RECORDS) : (uint32_t)-1; if (cost || below(3)) MEM32(PLACES + 0x564 * i + 0x54) &= ~0x80000u; }
    for (uint32_t i = 0; i < N_ZONES; ++i) MEM32(ZONES + 0xC8 * i + 0x54) = below(2) ? below(N_RECORDS) : (uint32_t)-1;
    for (uint32_t i = 0; i < N_RECORDS; ++i) light_state(RECORDS + 0xB8 * i + 0x70, odd, 1);
    for (uint32_t i = 0; i < objects; ++i) {
        uint32_t at = OBJECTS + 0x104 * i;
        MEM32(at + 4) = below(N_TYPES); MEM32(at + 8) = below(4) ? rnd() : 99999;
        if (below(8)) MEM32(at + 0x0C) &= ~8u;
        MEM32(at + 0x10) = cost || below(12) ? below(N_PLACES) : below(2) ? (uint32_t)-1 : rnd() | 0x80000000u;
        MEM32(at + 0x3C) = below(3) ? 0 : below(id + 3);
        MEM32(at + 0x4C) = below(3) ? (uint32_t)-(int)below(3) : below(N_ZONES);
        MEM8(at + 0x84) = below(2) ? 0 : rnd();
        light_state(at + 0xBC, odd, 0);
    }
    for (uint32_t i = 0, at = LISTS; i < 256; ++i) {
        uint32_t n = cost ? 25 : below(3) ? below(12) : 0;
        MEM32(SECTORS + 0x20 * i + 0x10) = at; MEM32(SECTORS + 0x20 * i + 0x18) = below(40) ? n : (uint32_t)-1;
        for (uint32_t k = 0; k < n; ++k) MEM16(at + 2 * k) = below(objects);
        at += 2 * n;
    }
    for (int i = 0; i < 40; ++i) put(VARIABLES + 4 * i, (float)i);
    MEM32(0x877DEA4) = 3; MEM32(0x877D21C) = 5 + below(4); MEM32(0x877D228) = 10 + below(4);
    put(VARIABLES + 12, cost ? 1.0f : below(4) ? 1.0f : below(3) ? 0.0f : NAN);
    put(0x877C52C, below(6) ? (float)(int)below(50) * 0.001f : some(odd));
    put(0x6D69E0, cost ? 100000.0f : below(30) ? (float)((int)below(320000) - 25000) : coordinate(2));
    put(0x6D69E8, cost ? 100000.0f : below(30) ? (float)((int)below(320000) - 25000) : coordinate(2));
    light_state(STATES, odd, 0); light_state(STATES + 0x48, odd, 1);
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, calls = 0;
    enum { SIZE = END_OF_WORLD - WORLD, GRID = 0x2000 };
    static uint8_t before[SIZE], want[SIZE], grid[GRID], grid_a[GRID];
    static uint32_t log_a[1 << 16];
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        world(cost || c % 3 ? 0 : 40);
        for (int f = 0; f < 2; ++f) for (int again = 0; again < (f && !cost ? 40 : 1); ++again) {
            nc_regs in, a, b;
            const char *why = NULL;
            uint32_t n, values[40], values_a[40], lo = f ? STATES - WORLD : 0, size = f ? 0x90 : SIZE;
            salt = rnd();
            if (f) { light_state(STATES, c % 3 ? 0 : 40, 0); light_state(STATES + 0x48, c % 3 ? 0 : 40, 1); }
            g_eax = rnd(); g_ecx = STATES; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
            MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = STATES + 0x48; put(SP + 8, below(5) ? (float)(int)below(50) * 0.001f : some(9));
            uint32_t time = MEM32(SP + 8);
            nc_save(&in);
            memcpy(before + lo, GPTR(WORLD + lo), size); memcpy(grid, GPTR(SECTORS), GRID); memcpy(values, GPTR(VARIABLES), 160);
            recorded = changes = 0;
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
            switch (f) { RUN(0, sub_005249C0__lifted, 0); RUN(1, sub_005198E0__lifted, 0); }
            nc_save(&a);
            n = recorded; memcpy(log_a, record, 4 * n);
            calls += changes;
            memcpy(want + lo, GPTR(WORLD + lo), size); memcpy(grid_a, GPTR(SECTORS), GRID); memcpy(values_a, GPTR(VARIABLES), 160);
            memcpy(GPTR(WORLD + lo), before + lo, size); memcpy(GPTR(SECTORS), grid, GRID); memcpy(GPTR(VARIABLES), values, 160);
            nc_load(&in);
            MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = STATES + 0x48; MEM32(SP + 8) = time;
            recorded = changes = 0;
            switch (f) { RUN(0, sub_005249C0, 1); RUN(1, sub_005198E0, 1); }
            nc_save(&b);
            a.eax = b.eax = 0;
            why = nc_differs(&a, &b);
            if (!why && n != recorded) why = "number of calls";
            for (uint32_t i = 0; i < n && !why; ++i) if (!same_float(log_a[i], record[i])) why = "calls";
            for (uint32_t i = lo; i < lo + size && !why; i += 4) {
                uint32_t w;
                memcpy(&w, want + i, 4);
                if (!same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); }
            }
            if (!why && memcmp(grid_a, GPTR(SECTORS), GRID)) why = "sectors";
            if (!why && memcmp(values_a, GPTR(VARIABLES), 160)) why = "variables";
            if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
        }
    }
    printf("%u worlds and %u light states, %u guest calls, %u mismatches\n", cases, 40 * cases, calls, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("object_light", HARNESS, NAMES, ["object_light.c"], ["light of the objects around the camera", "one light state"], cases=8000, cost_cases=200,
        plain=["sub_0060E4A0", "sub_00407441", "sub_004011B3", "sub_00402ADB", "sub_0040518C", "sub_0040B2DF", "sub_004095ED", "sub_004075B8", "sub_0040B258", "sub_00409D68", "sub_00408EBD"])
