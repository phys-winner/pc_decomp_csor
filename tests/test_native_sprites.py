"""android/native/sprites.c (0x492800 add a sprite, 0x492140 sprites of a frame) against the lifted bodies with their callees, aarch64
under qemu.

The harness plays the render script (it logs the values that the original publishes for it, adds sprites through 0x492800 of the same
side, changes object counts and render states), the sorting helpers and the growth of the arrays. Compared: the log, the globals, the
list, the objects, esp, the callee-saved registers and the x87 stack.

Haze of the weather off (cryo_haze_value() 3): the lifted body gets the same frame with the place of the weather's sprites switched off, the engine's own
way to leave a sprite out. Values 0 to 2: nothing is left out. WEATHER and OTHER are all names that emitters of gfx_snowyhaze have in the levels."""
from native_case import run

NAMES = ["sub_0040798C", "sub_00409039"]
WEATHER = """blizzard snow_blizzard wind01 wind01_haze wind_snow_dust haze haze_beyond name_haze snow_haze snow_haze_flow vent_snow_haze snowdust snow_dust 
    side_snow canion_snow01 canion_snow02 canion_snow03_ emitter12 emitter13 emitter14 emitter15""".split()
OTHER = """b_window_snow big_splashes breath crack1_dust crack2_dust crack31_dust crack32_dust crack_01_cold crack_01_cold_destroy crack_02_cold 
    crack_02_cold_destroy crack_03_cold crack_03_cold_destroy door_snow emitter07 emitter3 fence_snow glass_dust grb1 hero_snow hit_splinters hole2_up 
    hole_1 hole_2 hole_haze hose_steam ice_block_fall_fx ice_hole_snow ice_plate_dust ice_rock_snow iceberg01_dust iceberg02_dust iceberg_snow 
    iceberg_snowhaze journal_snow lamp_expl mantis_hole rod_steam roof_snow snow snow2 snow_door snow_dust_gate snow_expl snow_flakes snow_rad 
    snow_rad2 snowhaze snowhaze1 snowhaze2 snowhaze_active snowhaze_active1 snowhaze_active2 snowhaze_perimetr spider_paint_3 splinters steam 
    tr_mantis_snow vent water welder_megafrost window_snow ws""".split()
# and names that only look like the weather's
OTHER += ["snowdust_yama", "wind0", "wind011", "hazel", "snow_dus", "emitter1", "emitter16", "", "a_name_of_thirty_one_characters"]
HARNESS = r"""
#define OBJECTS 0x20000000u
#define PLACES 0x20020000u
#define KINDS 0x20030000u
#define SCRIPTS 0x20040000u
#define MEMORY 0x20100000u
#define SP 0x90000u
#define EMITTERS 0x20200000u
#define IDS 0x20300000u
#define LIST 0x8FAAB0u
#define ORDER 0x6DE278u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t record[4000000], recorded, salt, free_at;
static int cost, native, quality;
int cryo_haze_value(void) { return quality; }
static const char *const emitter_names[] = { """ + ", ".join(f'"{n}"' for n in WEATHER + OTHER) + r""" };
enum { WEATHER = """ + str(len(WEATHER)) + r""", EMITTER_COUNT = sizeof emitter_names / sizeof *emitter_names, KIND_NAMES = 10 };
static const char *const kind_names[KIND_NAMES] = {"gfx_snowyhaze_around", "GFX_SnowyHaze_Around", "gfx_snowyhaze", "GFX_SnowyHaze", "gfx_snowyhaze_in", "gfx_snowstorm", "gfx_snowflakes_around",
                                                   "gfx_steam", "gfx_snowyhaze_aroun", "gfx_snowyhaze_around_"};
static uint8_t is_weather[256];
static uint32_t left_out, drawn_haze;
static void name(uint32_t at, const char *text, int upper) {
    for (;; ++text) { MEM8(at++) = upper && *text >= 'a' && *text <= 'z' ? *text - 32 : *text; if (!*text) break; }
}
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static void note(uint32_t v) { if (!cost) { if (recorded >= 4000000) abort(); record[recorded++] = v; } }
static void step(uint32_t which, int arguments) {
    note(which); note(g_esp);
    for (int i = 1; i <= arguments; ++i) note(MEM32(g_esp + 4 * i));
    g_eax = salt; g_ecx = g_edx = salt * 7;
    g_esp += 4;
}
void sub_0040134D(void) { step(1, 0); }
void sub_0040883C(void) { step(2, 4); }
void sub_004064E7(void) { note(g_ecx); step(3, 0); }
void sub_004092A0(void) { note(g_ecx); step(4, 0); }
void sub_0040A772(void) { step(5, 0); }
void sub_00409DA9(void) { note(g_ecx); step(6, 0); }
void sub_004063ED(void) {                                  /* 0x473630: only acts for a flag that is set */
    for (int i = 0; i < 4; ++i) if (i != 2 && MEM8(0x6DCB50u + i)) { note(70 + i); note(g_esp); MEM8(0x6DCB50u + i) = 0; }
    g_eax = salt; g_ecx = g_edx = salt * 7;
    g_esp += 4;
}
void sub_004029F0(void) {                                  /* resize of an array of indices, to new memory */
    uint32_t list = g_ecx, count = MEM32(g_esp + 4), old = MEM32(list + 4), to = free_at;
    free_at += 4 * count;
    for (uint32_t i = 0; i < old; ++i) MEM32(to + 4 * i) = MEM32(MEM32(list) + 4 * i);
    MEM32(list) = to; MEM32(list + 4) = MEM32(list + 8) = count;
    note(8); note(count);
    g_esp += 12;
}
static uint32_t arguments[8];
static void sprite_arguments(uint32_t position) {
    arguments[0] = 0xDEAD0000u; arguments[1] = position;
    for (int i = 0; i < 3; ++i) put(position + 4 * i, coordinate(cost ? 0 : 60));
    for (int i = 2; i < 4; ++i) arguments[i] = bits_of(coordinate(cost ? 0 : 60) + (below(6) ? 200.0f : 0.0f));
    for (int i = 4; i < 8; ++i) arguments[i] = bits_of(cost || below(12) ? (float)below(1000) * 0.001f : coordinate(3) * 1e17f);
}
static void add(void) { native ? sub_0040798C() : sub_0040798C__lifted(); }
void sub_00409DEF(void) {                                  /* the render script */
    static const uint32_t published[] = {0x6DCB78, 0x6DCB90, 0x6DCB6C, 0x6DCB70, 0x6DCB74, 0x6DCB60, 0x6DCB64, 0x6DCB68, 0x6DCB80, 0x6DCB88, 0x6DCB8C, 0x6DCB54,
        0x6DCB58, 0x6DCB5C, 0x6DCBA0, 0x6DCBA4, 0x6DCBA8, 0x6DCB94, 0x6DCB98, 0x6DCB9C, 0x877C518, 0x6DCB7C, 0x6DC987};
    if (!cost) {
        uint64_t keep = nc_seed;
        uint32_t sp = g_esp;
        nc_seed = 0x9E3779B97F4A7C15ull ^ ((uint64_t)salt << 20) ^ MEM32(0x6DCB90);
        for (int i = 0; i < 3; ++i) rnd();
        step(9, 3);
        for (unsigned i = 0; i < sizeof published / 4; ++i) { uint32_t v = MEM32(published[i]); note((v & 0x7FFFFFFF) > 0x7F800000 ? 0x7FC00000 : v); }
        for (int i = 0; i < 60; ++i) note(MEM32(0x87E1998u + 4 * i));
        if (below(4) == 0) MEM8(0x6DCB50u + below(4)) = 1;
        MEM8(0x6DC987) = 1;
        if (below(30) == 0) MEM32(0x1BC0E84) = below(20);
        MEM32(0x6DC994) = below(12) ? below(40) : rnd();
        for (int n = below(3); n > 0; --n) { sprite_arguments(SP - 0x400); memcpy(GPTR(SP - 0x600), arguments, 32); g_esp = SP - 0x600; add(); note(g_esp); }
        nc_seed = keep;
        g_esp = sp;
    }
    g_eax = salt; g_ecx = g_edx = salt * 7;
    g_esp += 4;
}
static void frame(unsigned odd) {
    uint32_t objects = cost ? 40 : below(20);
    for (uint32_t i = 0; i < 0x4830; i += 4) MEM32(LIST + i) = 0;
    MEM32(LIST) = below(40) ? below(50) : 0x7FFEu + below(4); MEM32(LIST + 4) = below(3); MEM32(LIST + 8) = rnd(); MEM32(LIST + 0xC) = rnd(); MEM32(LIST + 0x4830) = below(30);
    for (int i = 0; i < 40; ++i) MEM32(LIST + 0x810 + 4 * i) = below(3);
    free_at = MEMORY;
    for (int k = 0; k < 2; ++k) {
        uint32_t list = LIST + 0x4810 + 0x10 * k, room = 1 + below(5);
        MEM32(list) = free_at; MEM32(list + 4) = room; MEM32(list + 8) = below(room + 1);
        for (uint32_t i = 0; i < room; ++i) MEM32(free_at + 4 * i) = rnd();
        free_at += 4 * room;
    }
    MEM32(0x1BC0E7C) = OBJECTS; MEM32(0x1BC0E84) = objects; MEM32(0x76218C0) = PLACES; MEM32(0x1BC0E5C) = KINDS; MEM32(0x877E168) = SCRIPTS; MEM32(0x877E148) = SCRIPTS + 0x8000;
    MEM32(0x877E0A4) = 0; MEM32(0x877D21C) = 1; MEM32(0x877D0A4) = 2; MEM32(0x877D0A8) = 3; MEM32(0x877D1D4) = 4;
    for (int i = 0; i < 60; ++i) put(0x87E1998u + 4 * i, i ? (float)i : below(40) ? 0.0f : 1.0f);
    MEM8(0x6BAFE0) = below(3) == 0;
    for (int i = 0; i < 3; ++i) { put(0x6D69E0 + 4 * i, coordinate(odd)); MEM8(0x6DCB50u + i) = 0; }
    MEM8(0x6DCB53u) = 0;
    for (int i = 0; i < 9; ++i) put(0x8860AC0 + 4 * i, i % 4 == 0 && cost ? 1.0f : coordinate(odd) * 0.01f);
    put(0x6D6A68, below(10) ? 0.7f : coordinate(odd)); put(0x6D6A6C, below(10) ? 1.1f : coordinate(odd));
    for (uint32_t i = 0; i < 0x4000; i += 4) MEM32(0x6DCB54u + i % 0x60) = rnd();
    MEM32(0x6DC994) = below(12) ? below(40) : rnd();
    for (int p = 0; p < 10; ++p) MEM32(PLACES + 0x564 * p + 0x54) = below(3) ? 0 : 0x10000;
    MEM32(PLACES + 0x564 * 10 + 0x54) = 0x10000;
    MEM32(0x4AD1460) = EMITTERS; MEM32(0x4AD1470) = IDS; MEM32(0x4AD1478) = EMITTER_COUNT;
    for (uint32_t e = 0, id = 0; e < EMITTER_COUNT; ++e) { MEM32(IDS + 4 * e) = id += 1 + below(3); name(EMITTERS + 0x484 * e + 0xB0, emitter_names[e], below(4) == 0); }
    for (int k = 0; k < 40; ++k) name(KINDS + 0x70 * k, kind_names[k % KIND_NAMES], 0);
    for (int k = 0; k < 40; ++k) { MEM32(KINDS + 0x70 * k + 0x48) = below(40); MEM32(SCRIPTS + 0x8000 + 0x2CC * k + 0x298) = rnd(); }
    for (uint32_t i = 0; i < 20 || i < objects; ++i) {
        uint32_t at = OBJECTS + 0x114 * i;
        for (uint32_t k = 0; k < 0x114; k += 4) MEM32(at + k) = rnd();
        MEM32(at) = below(40); MEM32(at + 4) = rnd() & (below(3) ? ~0x1000008u : ~0u);
        for (uint32_t k = 0x18; k < 0x60; k += 4) put(at + k, coordinate(odd));
        put(at + 0x60, below(5) ? 100.0f + 2 * fabsf(coordinate(odd)) : below(2) ? 0.0f : coordinate(2));
        for (uint32_t k = 0x94; k < 0xA4; k += 4) put(at + k, below(1000) * 0.001f);
        put(at + 0xA4, below(3) ? 0.0f : below(3) ? below(1000) * 0.001f : coordinate(2));
        MEM32(at + 0xD4) = cost ? ~0u : below(10) - 1;
        uint32_t kind = MEM32(at) % KIND_NAMES, e = below(2) ? below(WEATHER) : below(EMITTER_COUNT), known = below(5);
        MEM32(at + 0xA8) = known ? MEM32(IDS + 4 * e) : below(2) ? ~0u : 100000 + below(9);       /* without an emitter: breath, hits; or the emitter is gone */
        is_weather[i] = kind < 2 || (kind < 4 && known && e < WEATHER);
    }
    for (uint32_t i = 0; i < 0x2000; i += 4) MEM32(ORDER + i) = 0;
    MEM32(ORDER) = below(30); MEM32(ORDER + 4) = below(8);
    for (int i = 0; i < 40; ++i) { MEM32(ORDER + 0x10 + 4 * i) = below(12); MEM32(ORDER + 0x810 + 4 * i) = below(9); MEM32(ORDER + 0xC834 + 0x108 * i) = below(12); }
}
/* what the two sides may differ in: the globals and the list as far as it is used, the objects, the arrays */
static const uint32_t part[][2] = {{0x6DC978, 0x300}, {ORDER, 0x5000}, {LIST, 0x4840}, {LIST + 0x24834, 0x34 * 100}, {LIST + 0x24834 + 0x34 * 0x7FF0, 0x34 * 0x20}, {0x87E1998, 0x100},
                                   {0x1BC0E50, 0x40}, {0x877C518, 4}, {OBJECTS, 0x114 * 21}, {MEMORY, 0x4000}};
enum { PARTS = sizeof part / sizeof *part };
static uint8_t kept[2][PARTS][0x5000];
static void keep(int which) { for (int i = 0; i < PARTS; ++i) memcpy(kept[which][i], GPTR(part[i][0]), part[i][1]); }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, scripts = 0, sprites = 0;
    static uint32_t want[4000000];
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why, *shown = NULL;
        uint32_t made, n;
        frame(cost || c % 3 ? 0 : 60);
        salt = rnd();
        quality = f && !cost ? (int)(c % 4) : 1;
        if (f == 0) { sprite_arguments(0x80000u); MEM32(0x6DCB78) = OBJECTS + 0x114 * below(20); MEM32(0x6DCB90) = rnd(); if (cost) MEM32(LIST) = below(100), MEM32(OBJECTS + 0xA4) = 0, arguments[2] = arguments[3] = 0x43FA0000; }
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 32);
        nc_save(&in);
        made = free_at;
        keep(0);
        recorded = 0; native = 0;
        if (quality == 3) for (int i = 0; i < 20; ++i) if (is_weather[i]) { MEM32(OBJECTS + 0x114 * i + 4) &= ~8u; MEM32(OBJECTS + 0x114 * i + 0xD4) = 10; }
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_0040798C__lifted, 0); RUN(1, sub_00409039__lifted, 0); }
        nc_save(&a);
        n = recorded;
        memcpy(want, record, 4 * n);
        if (quality == 3) for (int i = 0; i < 20; ++i) if (is_weather[i]) {          /* only the two fields that hid it */
            if (MEM32(OBJECTS + 0x114 * i + 4) & 0x100 & ~((uint32_t *)kept[0][8])[0x114 / 4 * i + 1]) abort();
            for (int k = 4; k <= 0xD4; k += 0xD0) MEM32(OBJECTS + 0x114 * i + k) = ((uint32_t *)kept[0][8])[(0x114 * i + k) / 4];
        }
        keep(1);
        for (int i = 0; i < PARTS; ++i) memcpy(GPTR(part[i][0]), kept[0][i], part[i][1]);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 32);
        free_at = made; recorded = 0; native = 1;
        switch (f) { RUN(0, sub_0040798C, 1); RUN(1, sub_00409039, 1); }
        nc_save(&b);
        if (f && !cost) for (int i = 0; i < 20; ++i) {
            const uint32_t before = ((uint32_t *)kept[0][8])[0x114 / 4 * i + 1], now = MEM32(OBJECTS + 0x114 * i + 4);
            if (is_weather[i] && !(before & 0x100)) { if (quality == 3) left_out += 1; else drawn_haze += now >> 8 & 1; if (quality == 3 && now & 0x100) shown = "haze of the weather was drawn"; }
        }
        a.eax = b.eax = 0;
        why = shown ? shown : nc_differs(&a, &b);
        if (!why && (n != recorded || memcmp(want, record, 4 * n))) why = "log";
        for (int i = 0; i < PARTS && !why; ++i) for (uint32_t k = 0; k < part[i][1] && !why; k += 4) {
            uint32_t w;
            memcpy(&w, kept[1][i] + k, 4);
            if (!same_float(w, MEM32(part[i][0] + k))) { why = "memory"; printf("at %x: %x, lifted %x\n", part[i][0] + k, MEM32(part[i][0] + k), w); }
        }
        if (f) scripts += n > 400; else sprites += MEM32(LIST) != *(uint32_t *)kept[0][2];
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 2, %u sprites added, %u frames with several scripts, %u mismatches; haze of the weather: %u sprites drawn with 0 to 2, %u not drawn with 3\n", cases, sprites, scripts, bad, drawn_haze, left_out);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("sprites", HARNESS, NAMES, ["sprites.c"], ["add a sprite", "sprites of a frame"], cases=40000, cost_cases=500,
        plain=["sub_00408DBE", "sub_00403FA3", "sub_00402FDB", "sub_004021CB", "sub_0040B578", "sub_0040654B", "sub_00404E08", "sub_0060E4A0"])
