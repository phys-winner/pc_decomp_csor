#include <stdio.h>
#include "../android/host/cryo_weapon_slots.h"

#include <assert.h>
#include <stdint.h>
#include <string.h>

static void put_name(char *names, unsigned index, const char *name)
{
    memset(names + index * 32, 0, 32);
    strncpy(names + index * 32, name, 31);
}

/* The cached lookup against the full search on a table that grows, gets new values and is rebuilt. */
static void test_cached_names(void)
{
    static const char *const pool[] = { "map_loaded", "Weapon_Initialized", "menu_active", "show_mouse", "PickupLighter", "port_hide_cursor", "port_touch_input",
                                        "menu_activ", "map_loaded2", "player_health", "speed", "wind", "x", "" };
    static char names[4096 * 32]; static float values[4096];
    cryo_input_names cache = { 0 };
    uint32_t count = 0, rng = 12345;
    #define RND() (rng ^= rng << 13, rng ^= rng >> 17, rng ^= rng << 5)
    for (unsigned step = 0; step < 200000; ++step) {
        unsigned what = RND() % 64;
        if (what == 0 || count > 300) count = RND() % 4;                 /* a rebuilt table starts short */
        else if (what < 12) {
            for (unsigned k = RND() % 5; k; --k, ++count) {
                char *slot = names + count * 32;
                memset(slot, 0, 32);
                if (RND() % 3) snprintf(slot, 32, "%c_var%u", 'a' + RND() % 26, RND() % 1000);
                else strcpy(slot, pool[RND() % (sizeof pool / sizeof pool[0])]);
            }
        }
        if (count) values[RND() % count] = RND() & 1 ? 1.0f : RND() & 1 ? 0.0f : 0.5f;
        cryo_input_signals a = cryo_input_decode(names, values, count), b = cryo_input_decode_cached(&cache, names, values, count);
        assert(a.loaded == b.loaded && a.initialized == b.initialized && a.menu == b.menu && a.pointer == b.pointer && a.lighter == b.lighter);
        if (count) assert(cache.index[CRYO_NAME_HIDE] == cryo_input_variable_index(names, count, "port_hide_cursor", -1) &&
                          cache.index[CRYO_NAME_TOUCH] == cryo_input_variable_index(names, count, "port_touch_input", -1));
    }
}

int main(void)
{
    test_cached_names();
    char names[4 * 32] = {0};
    uint32_t values[4] = {0};
    put_name(names, 0, "map_loaded");
    put_name(names, 1, "weapon_initialized");
    put_name(names, 2, "menu_active");
    put_name(names, 3, "pickuplighter");
    values[0] = values[1] = 0x3f800000u;
    values[2] = 0;
    values[3] = 0x3f800000u;

    cryo_input_signals signals = cryo_input_decode(names, values, 4);
    assert(signals.loaded == 1 && signals.initialized == 1 && signals.menu == 0);
    assert(signals.lighter == 1 && signals.pointer == -1);

    cryo_input_detector detector = {0};
    assert(cryo_input_step(&detector, 0, signals));
    signals.lighter = 0;
    assert(!cryo_input_step(&detector, 100, signals));
    assert(!cryo_input_step(&detector, 349, signals));
    assert(cryo_input_step(&detector, 350, signals));
    assert(detector.mode == 2);
    signals.menu = 1;
    assert(!cryo_input_step(&detector, 400, signals));
    assert(!cryo_input_step(&detector, 549, signals));
    assert(cryo_input_step(&detector, 550, signals));
    assert(detector.mode == 3);

    cryo_input_edge edge = {0};
    /* Unload edge: none while booting, one per load however many samples it takes, none for unknown signals. */
    int running = 0;
    assert(!cryo_input_unload_step(&running, (cryo_input_signals){.loaded = 0, .initialized = 0}));
    assert(!cryo_input_unload_step(&running, (cryo_input_signals){.loaded = 1, .initialized = 0}));
    assert(!cryo_input_unload_step(&running, (cryo_input_signals){.loaded = 1, .initialized = 1}));
    assert(!cryo_input_unload_step(&running, (cryo_input_signals){.loaded = -1, .initialized = -1}));
    assert(cryo_input_unload_step(&running, (cryo_input_signals){.loaded = 0, .initialized = 1}));
    assert(!cryo_input_unload_step(&running, (cryo_input_signals){.loaded = 1, .initialized = 0}));
    assert(!cryo_input_unload_step(&running, (cryo_input_signals){.loaded = 1, .initialized = 1}));
    assert(cryo_input_unload_step(&running, (cryo_input_signals){.loaded = 1, .initialized = 0}));
    assert(!cryo_input_edge_step(&edge, 1, 1)); /* Loading an owned save is the baseline. */
    assert(!cryo_input_edge_step(&edge, 1, 1));
    assert(!cryo_input_edge_step(&edge, 1, 0));
    assert(cryo_input_edge_step(&edge, 1, 1));
    assert(!cryo_input_edge_step(&edge, 1, 1));
    assert(!cryo_input_edge_step(&edge, 0, 0));
    assert(!cryo_input_edge_step(&edge, 1, 1)); /* First sample after the next load is baseline. */

    int cached = 2;
    assert(cryo_input_variable_index(names, 4, "menu_active", cached) == 2);
    assert(cryo_input_variable_index(names, 4, "pickuplighter", cached) == 3); /* Revalidate cache by name. */
    char rebuilt[4 * 32] = {0};
    put_name(rebuilt, 0, "pickuplighter");
    put_name(rebuilt, 1, "menu_active");
    put_name(rebuilt, 2, "map_loaded");
    put_name(rebuilt, 3, "weapon_initialized");
    assert(cryo_input_variable_index(rebuilt, 4, "menu_active", 1) == 1);
    assert(cryo_input_variable_index(rebuilt, 4, "menu_active", 0) == 1);
    assert(cryo_input_variable_index(rebuilt, 4, "missing", 1) == -1);
    assert(cryo_input_variable_index(rebuilt, 4097, "menu_active", -1) == -1);
    /* Weapons: guest names keep the capitals of the scripts. */
    enum { WN = 12 };
    char wn[WN * 32] = {0}; float wv[WN]; cryo_weapon_reader reader = {0}; uint32_t sel; uint64_t types;
    static const struct { const char *name; float value; } w[WN] = {
        {"map_loaded", 1}, {"weapon_initialized", 1}, {"PlayerCurrentWeapon", 10}, {"PlayerCurrentWeaponSlot", 10},
        {"PlayerAvailableWeapon6", 1}, {"PlayerAvailableWeapon10", 1}, {"WeaponSlot0_0", 202}, {"WeaponSlot0_Current", 0},
        {"WeaponSlot7_0", -1}, {"WeaponSlot7_1", 198}, {"WeaponSlot7_Current", 0}, {"WeaponSlot3_0", 195}};
    for (unsigned i = 0; i < WN; ++i) { put_name(wn, i, w[i].name); wv[i] = w[i].value; }
    assert(cryo_weapon_decode(&reader, wn, wv, WN, &sel, &types));
    assert((sel & 1023) == 0x81);              /* fists and PPSh; slot 3 holds a rifle the player lacks */
    assert((sel >> 10 & 63) == 10 && (sel >> 16 & 15) == 0); /* in hand: fists, slot 0 although the script says 10 */
    assert((types & 63) == 10 && (types >> 42 & 63) == 6 && (types >> 18 & 63) == CRYO_WEAPON_NONE);
    wv[2] = 6; wv[3] = 7;
    assert(cryo_weapon_decode(&reader, wn, wv, WN, &sel, &types) && (sel >> 10 & 63) == 6 && (sel >> 16 & 15) == 7);
    wv[2] = -1; wv[3] = -1;
    assert(cryo_weapon_decode(&reader, wn, wv, WN, &sel, &types) && (sel >> 10 & 63) == CRYO_WEAPON_NONE && (sel >> 16 & 15) == 15);
    wv[0] = 0;
    assert(!cryo_weapon_decode(&reader, wn, wv, WN, &sel, &types) && sel == CRYO_WEAPON_EMPTY && types == CRYO_WEAPON_TYPES_EMPTY);
    /* Use on the aim button: the game's own flag, off under the script camera and after death. */
    enum { UN = 5 };
    char un[UN * 32] = {0}; float uv[UN] = {1, 1, 1, 1, 0}; cryo_weapon_reader ur = {0};
    static const char *const unames[UN] = {"map_loaded", "weapon_initialized", "weaponShowUse", "use.Show", "extcameramode"};
    for (unsigned i = 0; i < UN; ++i) put_name(un, i, unames[i]);
    assert(cryo_weapon_decode(&ur, un, uv, UN, &sel, &types) && cryo_weapon_usable(&ur, un, uv, UN) == 1);
    uv[4] = 1; assert(cryo_weapon_usable(&ur, un, uv, UN) == 0); uv[4] = 0;
    uv[3] = 0; assert(cryo_weapon_usable(&ur, un, uv, UN) == 0); uv[3] = 1;
    uv[2] = 0; assert(cryo_weapon_usable(&ur, un, uv, UN) == 0); uv[2] = 1;
    cryo_weapon_reader other = {0};
    assert(cryo_weapon_decode(&other, un, uv, UN - 1, &sel, &types) && cryo_weapon_usable(&other, un, uv, UN - 1) == -1);
    /* The aim kept on by a tap: zoom and script camera. */
    char zn[UN * 32] = {0}; float zv[2] = {1, 0}; cryo_weapon_reader zr = {0};
    cryo_weapon_forget(&zr); put_name(zn, 0, "zoom_power"); put_name(zn, 1, "extcameramode");
    assert(cryo_weapon_aim(&zr, zn, zv, 2) == 0); zv[0] = 1.2f; assert(cryo_weapon_aim(&zr, zn, zv, 2) == 1);
    zv[1] = 1; assert(cryo_weapon_aim(&zr, zn, zv, 2) == 3);
    cryo_weapon_forget(&zr); assert(cryo_weapon_aim(&zr, zn + 32, zv + 1, 1) == 3);
    cryo_weapon_forget(&zr); put_name(zn, 0, "weapon_forced_down"); zv[0] = 1; zv[1] = 0;
    assert(cryo_weapon_aim(&zr, zn, zv, 2) == 9);
    cryo_use_hold hold = {0};
    assert(!cryo_use_step(&hold, 1, 0) && cryo_use_step(&hold, 1, 1));
    assert(cryo_use_step(&hold, 1, 0) && cryo_use_step(&hold, 1, 1) && cryo_use_step(&hold, 1, 0)); /* one missed sample */
    assert(!cryo_use_step(&hold, 1, 0) && !cryo_use_step(&hold, 1, -1));
    assert(cryo_use_step(&hold, 1, 1) && !cryo_use_step(&hold, 0, 1)); /* a level unload takes it away at once */
    return 0;
}
