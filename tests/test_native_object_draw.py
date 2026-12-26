"""android/native/object_draw.c (0x491900, 0x4A0D80) against the lifted bodies, aarch64 under an emulator. Objects of the map around the camera, with
and without a body, places seen through openings; actors of PhysXCore with its lifted getters. What draws an object is played: it logs."""
from native_case import run

NAMES = ["sub_00408EE5", "sub_0040680C"]
HARNESS = r"""
#define WORLD 0x20000000u
#define OBJECTS WORLD
#define OBJECT 0x104u
#define BODIES (WORLD + 0x20000u)
#define TYPES (WORLD + 0x30000u)
#define TYPE 0xA4u
#define PLACES (WORLD + 0x34000u)
#define PLACE 0x564u
#define PARTS (WORLD + 0x38000u)
#define END_OF_WORLD (WORLD + 0x3A000u)
#define NAMES_AT 0x20100000u
#define OPENINGS 0x20110000u
#define SHAPES 0x20120000u
#define CONTAINER 0x20140000u
#define NUMBERS 0x20150000u
#define MODELS 0x20200000u
#define MODEL 0x8E5Cu
#define ACTORS 0x21000000u
#define CORES 0x21100000u
#define LISTS 0x4ACF430u
#define ACTOR_TABLE 0x182B1FD4u
#define CORE_TABLE 0x182A5E1Cu
#define OTHER_CORE 0x20F00000u
#define STATE 0x6DC800u
#define SP 0x90000u
enum { MANY = 300, KINDS = 12, SHAPE = 0x1140, SIZE = 0x3A000, STATE_SIZE = 0x400 };
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t said[20000], first_said[20000], logged, mix, cost, odd, drawn;
static void note(uint32_t v) { if (logged < 20000) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void note_float(uint32_t at) { float f = float_of(MEM32(at)); note(f == f ? bits_of(f) : 0x7FC00000u); }
static void note_floats(uint32_t at, int n) { for (int i = 0; i < n; ++i) note_float(at + 4 * i); }
static void plain(uint32_t which, int arguments, int cleans) {
    note(which); if (cleans) note(g_ecx);                                           /* the others are cdecl */
    for (int i = 1; i <= arguments; ++i) note(MEM32(g_esp + 4 * i));
    g_esp += 4 + (cleans ? 4 * arguments : 0);
    g_eax = g_ecx = g_edx = mix;
}
static void made(void) { g_esp += 8; g_eax = mix % KINDS; }                         /* a model that is not there yet */
static recomp_func_t played(uint32_t va) { return va == 0xF0000001u ? made : NULL; }
void sub_0040293C(void) {                                                           /* 0x46F7F0: number of a name */
    uint32_t name = MEM32(g_esp + 4), i = 0;
    note(20); note(name);
    while (i < KINDS && strcmp(GPTR(MODELS + MODEL * i), GPTR(name))) ++i;
    g_esp += 16; g_eax = i < KINDS ? i : ~0u; g_ecx = g_edx = mix;
}
void sub_00408DBE(void) { uint32_t out = MEM32(g_esp + 4); ++drawn; note(MEM32(0x6DCB80)); note_floats(MEM32(g_esp + 8), 3); note_floats(0x6DCB6C, 3); plain(1, 2, 0); for (int i = 0; i < 3; ++i) MEM32(out + 4 * i) = bits_of((float)(mix >> i & 0xFFF)); }
void sub_0040730B(void) { plain(2, 0, 1); fp_push((double)(mix & 0xFFFF)); }
void sub_0040B3B6(void) { plain(3, 2, 0); }
void sub_0040810C(void) { note_floats(MEM32(g_esp + 4), 9); plain(4, 1, 0); }
void sub_00404B65(void) { plain(5, 2, 1); }
void sub_00402ADB(void) { plain(6, 1, 1); }
void sub_00409CAF(void) { note_floats(0x6DCB54, 6); plain(7, 1, 0); }
void sub_0040A470(void) { plain(8, 0, 1); }
void sub_0040518C(void) { plain(9, 0, 1); }
void sub_00401591(void) { note(MEM8(0x6DE1F8)); note(g_esp); plain(10, 2, 0); }
static float turn(void) { return (float)(int)(below(2001) - 1000u) * 0.001f; }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(odd && !below(40) ? coordinate(3) : f); }
static void planes(uint32_t at, const float *middle, float size) {                  /* six sides of a cube, inward */
    for (int i = 0; i < 6; ++i) {
        float sign = i & 1 ? -1.0f : 1.0f;
        for (int k = 0; k < 3; ++k) put(at + 16 * i + 4 * k, k == i / 2 ? sign : turn() * 0.05f);
        put(at + 16 * i + 12, sign * middle[i / 2] - size);
    }
}
static void world(void) {
    float eye[3] = {turn() * 3000.0f, turn() * 300.0f, turn() * 3000.0f};
    uint32_t bodies = cost ? 200 : below(120), n = 0, columns, rows;
    for (uint32_t i = 0; i < SIZE; i += 4) MEM32(WORLD + i) = rnd();
    for (uint32_t i = 0; i < KINDS; ++i) {
        uint32_t type = TYPES + TYPE * i;
        snprintf(GPTR(NAMES_AT + 32 * i), 32, "objects/thing_%u", i);
        snprintf(GPTR(MODELS + MODEL * i), 32, "objects/thing_%u", cost || below(20) ? i : below(20));
        put(MODELS + MODEL * i + 0x224, (float)(1 + below(300)));
        MEM32(type + 0x40) = cost || below(12) ? NAMES_AT + 32 * i : 0;
        MEM32(type + 0x44) = cost || below(12) ? i : below(20) - 4;
        MEM32(type + 0xA0) = below(cost ? 4 : 2) ? ~0u - below(3) : below(8);
    }
    for (uint32_t i = 0; i < 8; ++i) {
        MEM32(PARTS + 0xF0 * i + 0xE0) = below(6); MEM32(PARTS + 0xF0 * i + 0xE4) = below(4) ? 6 : below(6);
        for (int k = 0; k < 3; ++k) put(SHAPES + SHAPE * i + 0x24 + 4 * k, below(4) ? turn() * 90.0f : below(2) ? 0.0f : -0.0f);
    }
    for (uint32_t i = 0; i < 8; ++i) {
        uint32_t place = PLACES + PLACE * i;
        float middle[3] = {eye[0] + turn() * 900.0f, eye[1] + turn() * 300.0f, eye[2] + turn() * 900.0f};
        MEM32(place + 0x54) = cost || below(4) ? rnd() | 0x80000 : rnd() & ~0x80000u;
        MEM32(place + 0x250) = below(3) ? below(4) : below(9) ? 0 : ~0u; MEM32(place + 0x248) = OPENINGS + 0x200 * i;
        for (uint32_t k = 0; k < 4; ++k) planes(OPENINGS + 0x200 * i + 0x64 * k, middle, (float)below(1500));
    }
    planes(0x6D69EC, eye, 1500.0f);
    for (uint32_t i = 0; i < bodies; ++i) {
        uint32_t body = BODIES + 0xAC * i, actor = ACTORS + 0x80 * i, core = CORES + 0x200 * i, still = below(cost ? 20 : 4) == 0, at = still ? actor + 0x64 : core + 0x19C;
        float q[4], size = 0;
        MEM32(body) = 1 + 2 * i + (cost ? 0 : below(2));
        MEM32(body + 8) = cost || below(12) ? actor : 0;
        MEM32(actor) = ACTOR_TABLE; MEM32(actor + 0x20) = still ? 0 : core;
        MEM32(core) = cost || below(12) ? CORE_TABLE : OTHER_CORE;
        for (int k = 0; k < 4; ++k) { q[k] = below(9) ? turn() : 0; size += q[k] * q[k]; }
        for (int k = 0; k < 4; ++k) put(core + 0x18C + 4 * k, size > 0 ? q[k] / sqrtf(size) : k == 3);
        for (int k = 0; k < 9; ++k) put(actor + 0x40 + 4 * k, below(9) ? turn() : k % 4 == 0);
        for (int k = 0; k < 3; ++k) {
            put(at + 4 * k, below(40) || cost ? (eye[k] + (cost ? 4000.0f : 0.0f) + turn() * 3500.0f) / 128.0f : below(2) ? 0.0f : -0.0f);
            put(core + 0x170 + 4 * k, below(3) ? turn() * 9.0f : 0.0f);
        }
    }
    MEM32(CONTAINER + 0x14) = BODIES; MEM32(CONTAINER + 0x1C) = bodies;
    MEM32(0x8781104) = below(2) ? 1 + below(2 * bodies + 1) : ~0u;
    for (uint32_t i = 0; i < MANY; ++i) {
        uint32_t at = OBJECTS + OBJECT * i;
        MEM32(at + 12) = cost ? 0 : rnd() & (below(4) ? ~8u : ~0u); MEM32(at + 4) = below(KINDS);
        MEM32(at + 0x10) = cost || below(9) ? below(8) : below(2) ? 8 + below(3) : ~0u - below(3);
        MEM32(at + 0x14) = below(2) ? below(40) : 0; MEM32(at + 0x78) = below(2) ? 0 : MODELS + MODEL * below(KINDS); MEM32(at + 0x50) = below(2);
        MEM32(at + 0x3C) = below(cost ? 2 : 3) ? 1 + below(2 * bodies + 2) : below(5) ? ~0u - below(9) : 0;
        for (int k = 0; k < 3; ++k) { put(at + 0x18 + 4 * k, eye[k] + (cost ? 4000.0f : 0.0f) + turn() * 3500.0f); put(at + 0x24 + 4 * k, turn() * 6.0f); }
    }
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t here = cost ? 12 : below(3) ? below(6) : below(8) ? 0 : 20 + below(20);
        if (n + here > 6000) here = 0;
        MEM32(LISTS + 32 * i) = NUMBERS + 2 * n; MEM32(LISTS + 32 * i + 8) = here || below(4) ? here : ~0u;
        while (here--) MEM16(NUMBERS + 2 * n++) = (uint16_t)below(MANY);
    }
    columns = cost ? 5 : below(19) - 2; rows = cost ? 5 : below(19) - 2;
    MEM32(0x6DC8A4) = columns * 32 + below(32); MEM32(0x6DC8A0) = rows * 32 + below(32);
    MEM32(0x1F80DD0) = below(8); MEM32(0x877E098) = 1; MEM32(0x877E020) = 2; MEM32(0x877D25C) = 3;
    for (int i = 0; i < 40; ++i) put(0x87E1998 + 4 * i, below(4) ? (float)below(9) : 0.0f);
    put(0x87E1998 + 4, cost || below(12) ? 1.0f : below(2) ? 0.0f : -0.0f);
    MEM32(0x6DC988) = rnd(); MEM32(0x6D972C) = below(2) ? 10 : below(12); MEM32(0x877CF90) = rnd(); MEM8(0x6DE1F8) = 0x77;
}
static void take(uint8_t *to, int back) {
    static const uint32_t parts[][2] = {{WORLD, SIZE}, {STATE, STATE_SIZE}, {0x6D9010, 36}, {0x87E1998, 160}, {0x6DE1F8, 4}};
    for (int i = 0; i < 5; ++i) { if (back) memcpy(GPTR(parts[i][0]), to, parts[i][1]); else memcpy(to, GPTR(parts[i][0]), parts[i][1]); to += parts[i][1]; }
}
int main(int argc, char **argv) {
    enum { ALL = SIZE + STATE_SIZE + 200 };
    static uint32_t before[ALL / 4], after[ALL / 4], now[ALL / 4];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    cost = atoi(argv[3]) == 99;
    nc_resolver = played;
    nc_map();
    nc_image(argv[1]);
    MEM32(0xB90068) = OBJECTS; MEM32(0xB90058) = TYPES; MEM32(0x87B8D7C) = CONTAINER; MEM32(0x6BEB94) = PARTS; MEM32(0x87B8D54) = SHAPES;
    MEM32(0x6BA460) = NAMES_AT + 0x8000; MEM32(NAMES_AT + 0x8000) = 0xF0000001u; MEM32(0x6BA474) = MODELS; MEM32(0x6BA47C) = KINDS;
    MEM32(0x76218C0) = PLACES; MEM32(0x76218C8) = 8;
    for (uint32_t t = 0; t < 2; ++t) { uint32_t at = t ? OTHER_CORE : CORE_TABLE; MEM32(at + 4) = 0x180264C0u; MEM32(at + 8) = 0x180264F0u; MEM32(at + 0x18) = 0x18026AD0u; }
    MEM32(ACTOR_TABLE + 0x28) = 0x18113E90u; MEM32(ACTOR_TABLE + 0x2C) = 0x18116270u; MEM32(ACTOR_TABLE + 0x74) = 0x18114630u; MEM32(ACTOR_TABLE + 0xE8) = 0x18114300u;
    MEM32(0x182A5538) = bits_of(2.0f);
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t all, start = rnd(), object = OBJECTS + OBJECT * below(MANY);
        odd = !cost && below(5) == 0;
        world();
        take((uint8_t *)before, 0);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        for (int side = 0; side < 2; ++side) {
            take((uint8_t *)before, 1);
            nc_load(&in);
            MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = object; logged = 0; mix = start;
            if (side) {
                if (f) { BEGIN(3); sub_0040680C(); END(3); } else { BEGIN(1); sub_00408EE5(); END(1); }
                nc_save(&b);
                break;
            }
            if (f) { BEGIN(2); sub_0040680C__lifted(); END(2); } else { BEGIN(0); sub_00408EE5__lifted(); END(0); }
            nc_save(&a);
            all = logged; memcpy(first_said, said, sizeof said);
            take((uint8_t *)after, 0);
        }
        take((uint8_t *)now, 0);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first_said, said, 4 * (all < 20000 ? all : 20000)))) why = "log";
        for (uint32_t i = 0; i < ALL / 4 && !why; ++i) if (now[i] != after[i] && !same_float(now[i], after[i])) { why = "memory"; if (bad < 5) printf("word %x: %x, now %x\n", 4 * i, after[i], now[i]); }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 2, %u objects drawn, %u mismatches\n", cases, drawn, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("object_draw", HARNESS, NAMES, ["object_draw.c"], ["108 objects around the camera, few in sight", "one object"], cases=3000, cost_cases=30,
        plain=["sub_0040761C", "sub_0040BAAF", "sub_0040B258", "sub_00408EBD", "sub_00403EEA", "sub_004053F8", "sub_00403F94", "sub_0040B893", "sub_0040A68C", "sub_004058C1", "sub_0040AB4B",
               "sub_0040619A", "sub_00408E18", "sub_0040369D", "sub_0040AC18", "sub_18113E90", "sub_180264C0", "sub_18116270", "sub_180264F0", "sub_18114630", "sub_18114300", "sub_18026AD0"], modules=["physxcore"])
