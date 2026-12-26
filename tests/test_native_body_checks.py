"""android/native/body_checks.c (0x574310, 0x5748B0) against the lifted bodies with their small callees, aarch64 under qemu.

The harness plays the actors (three virtual functions) and the guest functions that change something: new place of a body, move to
another sector (the list gets shorter), removal of a body and of a joint. Every such call is logged with its arguments. For 0x5748B0
the calls of the position function are not compared: the native one reads and then hands over to the lifted function.
The worlds 2 and 3 have actors of PhysXCore with its lifted getters, and the lifted 0x574180 for the bodies that may have left their sector."""
from native_case import run

NAMES = ["sub_00574310", "sub_005748B0"]
HARNESS = r"""
#define WORLD 0x20000000u
#define SELF WORLD
#define SPACE (WORLD + 0x100u)
#define VTABLE (WORLD + 0x200u)
#define LISTED (WORLD + 0x400u)
#define JOINTS (WORLD + 0x1000u)
#define LISTS (WORLD + 0x4000u)
#define BODIES (WORLD + 0x10000u)
#define ACTORS (WORLD + 0x30000u)
#define OBJECTS (WORLD + 0x40000u)
#define END_OF_WORLD (WORLD + 0x80000u)
#define SECTORS 0x4ACF420u
#define SP 0x90000u
#define REAL_ACTORS 0x21000000u
#define REAL_CORES 0x21100000u
#define OTHER_CORE 0x20F00000u
#define ACTOR_TABLE 0x182B1FD4u
#define CORE_TABLE 0x182A5E1Cu
void sub_00574180(void);
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t record[1 << 16], recorded, salt, changes;
static int cost, quiet, real, fresh;                          /* fresh: all bytes are new, and all are compared */
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static void note(uint32_t v) { if (recorded < 1 << 16) record[recorded++] = v; }
static void step(uint32_t which, int arguments) {
    note(which); note(g_ecx);
    for (int i = 1; i <= arguments; ++i) note(MEM32(g_esp + 4 * i));
    g_esp += 4 + 4 * arguments;
    ++changes;
    g_eax = g_ecx = g_edx = salt * 77 + changes;
}
static uint32_t mix(uint32_t v) { v = (v ^ salt) * 0x9E3779B1u; return v ^ v >> 15; }
/* actor: vtable, is it dynamic, position +8, velocity +0x14 */
static void actor_position(void) { uint32_t out = MEM32(g_esp + 4), actor = g_ecx; if (!quiet) { note(1); note(actor); } memcpy(GPTR(out), GPTR(actor + 8), 12); g_esp += 8; g_eax = out; g_ecx = g_edx = salt; }
static void actor_dynamic(void) { uint32_t actor = g_ecx; note(2); note(actor); g_esp += 4; g_eax = (salt & ~0xFFu) | MEM8(actor + 4); g_ecx = g_edx = salt; }
static void actor_velocity(void) {
    uint32_t out = MEM32(g_esp + 4), actor = g_ecx;
    note(3); note(actor);
    g_esp += 8;
    if (actor & 0x20) g_eax = actor + 0x14;                    /* a result somewhere else */
    else { memcpy(GPTR(out), GPTR(actor + 0x14), 12); g_eax = out; }
    g_ecx = g_edx = salt;
}
static void heap_size(void) { step(4, 3); g_eax = 48; }
static void heap_free(void) { step(5, 3); }
static recomp_func_t played(uint32_t va) {
    switch (va) {
    case 0xF0000028u: return actor_position;
    case 0xF0000074u: return actor_dynamic;
    case 0xF00000E8u: return actor_velocity;
    case 0xF0000001u: return heap_size;
    case 0xF0000002u: return heap_free;
    default: return NULL;
    }
}
void sub_0060EA60(void) { g_esp += 4; }
void sub_0040ABC3(void) {
    uint32_t body = MEM32(g_esp + 4);
    step(6, 1);
    MEM32(body + 0x5C) = mix(body) & 0xFFF; MEM32(body + 0x60) = mix(body + 1);
    memcpy(GPTR(body + 0x7C), GPTR(ACTORS + 8), 12);
    if (mix(body + 2) % 4 == 0) MEM32(body + 0x10) ^= 0x10;
    if (mix(body + 3) % 16 == 0) MEM32(SPACE + 0x1C) -= MEM32(SPACE + 0x1C) > 1;
}
void sub_004097E1(void) { step(10, 1); }                   /* 0x58B180: the body is taken out */
void sub_004078B5(void) { step(11, 1); }                   /* 0x4737C0: the object goes into another list */
void sub_00408BB1(void) {                                   /* 0x5715B0: and out of this one */
    uint32_t list = MEM32(g_ecx), n = MEM32(g_ecx + 8), i = MEM32(g_esp + 4), at = g_ecx + 8;
    step(12, 2);
    if (i < n) { for (uint32_t k = i; k + 1 < n; ++k) MEM16(list + 2 * k) = MEM16(list + 2 * k + 2); MEM32(at) = n - 1; }
}
static uint32_t asked;
void sub_00402D2E(void) {
    if (real) { ++asked; sub_00574180(); return; }
    uint32_t i = MEM32(g_esp + 8), sector = SECTORS + 0x20 * (16 * MEM32(g_esp + 16) + MEM32(g_esp + 12)), list = MEM32(sector + 0x10), n = MEM32(sector + 0x18);
    step(7, 4);
    if (mix(changes) % 3 == 0 && i < n) { for (uint32_t k = i; k + 1 < n; ++k) MEM16(list + 2 * k) = MEM16(list + 2 * k + 2); MEM32(sector + 0x18) = n - 1; }
}
void sub_00404E08(void) {
    uint32_t list = g_ecx, id = MEM32(MEM32(g_esp + 4)), n = MEM32(list + 8);
    note(MEM32(g_esp + 4)); g_esp += 8; ++changes;
    MEM32(list) = LISTED; MEM32(list + 4) = 256; MEM32(LISTED + 4 * n) = id; MEM32(list + 8) = n + 1;
    g_eax = g_ecx = g_edx = salt;
}
void sub_00406104(void) {
    uint32_t id = MEM32(g_esp + 4), n = MEM32(SPACE + 0x1C), i = 0;
    step(8, 1);
    while (i < n && MEM32(BODIES + 0xAC * i) != id) ++i;
    if (i < n) { memmove(GPTR(BODIES + 0xAC * i), GPTR(BODIES + 0xAC * (i + 1)), 0xAC * (n - i - 1)); MEM32(SPACE + 0x1C) = n - 1; }
}
void sub_00409A0C(void) {
    uint32_t id = MEM32(g_esp + 4), n = MEM32(SPACE + 0x2C), i = 0;
    step(9, 1);
    while (i < n && MEM32(JOINTS + 92 * i) != id) ++i;
    if (i < n) { memmove(GPTR(JOINTS + 92 * i), GPTR(JOINTS + 92 * (i + 1)), 92 * (n - i - 1)); MEM32(SPACE + 0x2C) = n - 1; }
}
static float place(unsigned odd) { return odd && below(odd) == 0 ? coordinate(3) : (float)(int)below(40000) * 0.01f; }
static uint32_t place_of(uint32_t body) { uint32_t actor = MEM32(body + 8); return MEM32(actor) == VTABLE ? actor + 8 : MEM32(actor + 0x20) ? MEM32(actor + 0x20) + 0x19C : actor + 0x64; }
static void make_real(uint32_t i, uint32_t body, uint32_t played_actor) {
    uint32_t actor = REAL_ACTORS + 0x80 * i, core = REAL_CORES + 0x200 * i, still = !cost && below(4) == 0;
    MEM32(actor) = ACTOR_TABLE; MEM32(actor + 0x20) = still ? 0 : core;
    MEM32(core) = cost || below(6) ? CORE_TABLE : OTHER_CORE;
    memcpy(GPTR(still ? actor + 0x64 : core + 0x19C), GPTR(played_actor + 8), 12);
    memcpy(GPTR(core + 0x170), GPTR(played_actor + 0x14), 12);
    MEM32(body + 8) = actor;
}
static void world(unsigned odd, int bad_body) {
    uint32_t bodies = cost ? 300 : below(10) ? below(40) : below(700), objects = cost ? 600 : 1 + below(900), id = 1 + below(3), joints = below(60);
    for (uint32_t i = 0; i < 0x4000; i += 4) MEM32(WORLD + i) = 0x3F000000u + i;
    MEM32(SELF + 4) = SPACE;
    MEM32(SPACE + 0x14) = BODIES; MEM32(SPACE + 0x18) = 1024; MEM32(SPACE + 0x1C) = bodies;
    MEM32(SPACE + 0x24) = JOINTS; MEM32(SPACE + 0x28) = 128; MEM32(SPACE + 0x2C) = joints;
    MEM32(VTABLE + 0x28) = 0xF0000028u; MEM32(VTABLE + 0x74) = 0xF0000074u; MEM32(VTABLE + 0xE8) = 0xF00000E8u;
    for (uint32_t i = 0; i < bodies; ++i) {
        uint32_t body = BODIES + 0xAC * i, actor = ACTORS + 0x20 * i;
        if (fresh) for (int k = 0; k < 0xAC; k += 4) MEM32(body + k) = rnd();
        MEM32(body + 0x10) = rnd(); MEM32(body + 0x60) = rnd();
        MEM32(body) = id; id += 1 + below(3);
        MEM32(body + 8) = cost || below(12) ? actor : 0;
        MEM32(body + 0x10) &= bad_body && below(40) == 0 ? ~0u : ~0x1000u;
        if (cost || below(3)) MEM32(body + 0x10) &= ~0x10u;
        MEM32(body + 0x5C) = below(cost ? 1000 : 10) ? rnd() & 0xFFFF : 0xFFFFFF80u;
        MEM32(actor) = VTABLE; MEM32(actor + 4) = below(4) ? rnd() | 1 : rnd() & ~0xFFu;
        for (int k = 0; k < 3; ++k) {
            float at = place(odd);
            put(actor + 8 + 4 * k, bad_body && below(150) == 0 ? (below(2) ? NAN : below(2) ? INFINITY : -INFINITY) : at);
            put(body + 0x7C + 4 * k, cost || below(3) ? at : below(3) ? at + (float)(int)below(100) * 0.004f : place(odd));
            put(actor + 0x14 + 4 * k, cost || below(4) ? (float)((int)below(101) - 50) * 0.001f : place(odd));
        }
    }
    if (real) for (uint32_t i = 0; i < bodies; ++i) if (MEM32(BODIES + 0xAC * i + 8) && (cost || below(8))) make_real(i, BODIES + 0xAC * i, ACTORS + 0x20 * i);
    for (uint32_t t = 0; t < 2; ++t) { uint32_t at = t ? OTHER_CORE : CORE_TABLE; MEM32(at + 4) = 0x180264C0u; MEM32(at + 0x18) = 0x18026AD0u; }
    MEM32(ACTOR_TABLE + 0x28) = 0x18113E90u; MEM32(ACTOR_TABLE + 0x74) = 0x18114630u; MEM32(ACTOR_TABLE + 0xE8) = 0x18114300u;
    for (uint32_t i = 0; i < joints; ++i) { MEM32(JOINTS + 92 * i) = 5000 + i; MEM32(JOINTS + 92 * i + 4) = below(id + 1); MEM32(JOINTS + 92 * i + 8) = below(id + 1); }
    MEM32(0xB90068) = OBJECTS;
    for (uint32_t i = 0; i < objects; ++i) {
        if (fresh) for (int k = 0; k < 0x104; k += 4) MEM32(OBJECTS + 0x104 * i + k) = rnd();
        MEM32(OBJECTS + 0x104 * i + 0x0C) = rnd();
        MEM32(OBJECTS + 0x104 * i + 0x3C) = below(cost ? 2 : 6) ? 1 + below(id + 2) : (uint32_t)-(int)below(3);
        if (below(8)) MEM32(OBJECTS + 0x104 * i + 0x0C) &= ~8u;
    }
    for (uint32_t i = 0, at = LISTS; i < 272; ++i) {            /* one row too many, it must not be read */
        uint32_t n = cost ? 30 : below(3) ? below(12) : 0;
        MEM32(SECTORS + 0x20 * i + 0x10) = at; MEM32(SECTORS + 0x20 * i + 0x18) = below(40) ? n : (uint32_t)-1;
        for (uint32_t k = 0; k < n; ++k) MEM16(at + 2 * k) = below(objects);
        at += 2 * n;
    }
    put(0x6D69E0, cost ? 100000.0f : below(30) ? (float)((int)below(320000) - 25000) : coordinate(2));
    put(0x6D69E8, cost ? 100000.0f : below(30) ? (float)((int)below(320000) - 25000) : coordinate(2));
    int32_t column = (int32_t)*(float *)GPTR(0x6D69E0) / 16384, row = (int32_t)*(float *)GPTR(0x6D69E8) / 16384;
    for (int32_t s = 0; s < 9 && real && column > 0 && row > 0 && column < 15 && row < 15; ++s) {
        uint32_t i = 16 * (row - 1 + s / 3) + column - 1 + s % 3, at = MEM32(SECTORS + 0x20 * i + 0x10), n = MEM32(SECTORS + 0x20 * i + 0x18);
        for (int32_t k = 0; k < (int32_t)n; ++k) {      /* most bodies are where their object is listed */
            uint32_t id = MEM32(OBJECTS + 0x104 * MEM16(at + 2 * k) + 0x3C), b = 0;
            while (b < bodies && MEM32(BODIES + 0xAC * b) != id) ++b;
            if (b == bodies || !MEM32(BODIES + 0xAC * b + 8) || (!cost && below(8) == 0)) continue;
            uint32_t to = place_of(BODIES + 0xAC * b);
            put(to, ((float)(i % 16) + (float)below(1000) * 0.001f) * 128.0f); put(to + 8, ((float)(i / 16) + (float)below(1000) * 0.001f) * 128.0f);
            if (cost || below(3)) memcpy(GPTR(BODIES + 0xAC * b + 0x7C), GPTR(to), 12);
        }
    }
    MEM32(0x1BC0E9C) = below(8) ? 0x1234 : 0; MEM32(0x1BC0E98) = rnd(); MEM32(0x1BC0E90) = rnd();
    MEM32(0x8864A24) = 0xF0000001u; MEM32(0x8864A2C) = 0xF0000002u;
}
static uint32_t used[4][2];
static void sizes(void) { uint32_t s[4][2] = {{0, 0x4000 + 2 * 12 * 272}, {BODIES - WORLD, 0xAC * (MEM32(SPACE + 0x1C) + 1)}, {OBJECTS - WORLD, 0x104 * 901}, {0, 0}}; if (fresh) s[0][1] = END_OF_WORLD - WORLD, s[1][1] = s[2][1] = 0; memcpy(used, s, sizeof s); }
static void copy(uint8_t *to, const uint8_t *from) { for (int i = 0; i < 3; ++i) memcpy(to + used[i][0], from + used[i][0], used[i][1]); }
static int differs(const uint8_t *a, const uint8_t *b) { for (int i = 0; i < 3; ++i) if (memcmp(a + used[i][0], b + used[i][0], used[i][1])) return 1; return 0; }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, moved = 0, removed = 0, asked_a = 0, asked_b = 0, plain = 0;
    enum { SIZE = END_OF_WORLD - WORLD, GRID = 0x2000 };
    static uint8_t before[SIZE], want[SIZE], grid[GRID], grid_a[GRID];
    static uint32_t log_a[1 << 16];
    cost = atoi(argv[3]) == 99;
    nc_resolver = played;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 4; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t n, counts[3], counts_a[3];
        real = f >= 2; fresh = cost || c % 16 == 0;
        world(cost || c % 3 ? 0 : 60, !cost && f & 1 && below(2));
        salt = rnd();
        quiet = f & 1;
        g_eax = rnd(); g_ecx = SELF; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(g_fs_base) = 0x12345678u;
        nc_save(&in);
        for (int i = 0; i < 3; ++i) counts[i] = MEM32(0x1BC0E90 + 4 * i);
        sizes(); copy(before, GPTR(WORLD)); memcpy(grid, GPTR(SECTORS), GRID);
        recorded = changes = 0;
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_00574310__lifted, 0); RUN(1, sub_005748B0__lifted, 0); RUN(2, sub_00574310__lifted, 0); RUN(3, sub_005748B0__lifted, 0); }
        nc_save(&a);
        asked_a += asked; asked = 0;
        n = recorded; memcpy(log_a, record, 4 * n);
        if (f & 1) { removed += changes != 0; plain += changes == 0; } else moved += changes != 0;
        for (int i = 0; i < 3; ++i) { counts_a[i] = MEM32(0x1BC0E90 + 4 * i); MEM32(0x1BC0E90 + 4 * i) = counts[i]; }
        copy(want, GPTR(WORLD)); memcpy(grid_a, GPTR(SECTORS), GRID);
        copy(GPTR(WORLD), before); memcpy(GPTR(SECTORS), grid, GRID);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u;
        recorded = changes = 0;
        switch (f) { RUN(0, sub_00574310, 1); RUN(1, sub_005748B0, 1); RUN(2, sub_00574310, 1); RUN(3, sub_005748B0, 1); }
        nc_save(&b);
        asked_b += asked; asked = 0;
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && n != recorded) why = "number of calls";
        if (!why && memcmp(log_a, record, 4 * n)) why = "calls";
        if (!why && differs(want, GPTR(WORLD))) why = "memory";
        if (!why && memcmp(grid_a, GPTR(SECTORS), GRID)) why = "sectors";
        if (!why && MEM32(g_fs_base) != 0x12345678u) why = "exception list";
        for (int i = 0; i < 3 && !why; ++i) if (counts_a[i] != MEM32(0x1BC0E90 + 4 * i)) why = "heap counters";
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 4, sectors asked %u times, native %u, %u with a moved body, %u with a removed or marked one, %u without, %u mismatches\n", cases, asked_a, asked_b, moved, removed, plain, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("body_checks", HARNESS, NAMES, ["body_checks.c"], ["objects around the camera", "bodies with a finite position", "objects around the camera, actors of PhysXCore", "bodies with a finite position, actors of PhysXCore"], cases=1500, cost_cases=20,
        plain=["sub_0060E4A0", "sub_00409D68", "sub_00408EBD", "sub_0040A68C", "sub_00405551", "sub_00408C1F", "sub_00403EEA", "sub_00612AAD", "sub_00574180", "sub_0040A0DD",
               "sub_18113E90", "sub_180264C0", "sub_18114630", "sub_18114300", "sub_18026AD0"], modules=["physxcore"])
