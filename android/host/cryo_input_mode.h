/* Portable detector: unknown signals are -1. No guest memory or Android API. */
#ifndef CRYO_INPUT_MODE_H
#define CRYO_INPUT_MODE_H
#include <stdint.h>
#include <string.h>

typedef struct { int loaded, initialized, menu, pointer, lighter; } cryo_input_signals;
typedef struct {
    int mode, pending;
    uint64_t since, last;
    const char *reason;
} cryo_input_detector;
typedef struct { int valid, value; } cryo_input_edge;

static inline int cryo_input_name(const char *slot, const char *name)
{
    for (unsigned i = 0; i < 32; ++i) {
        unsigned char c = (unsigned char)slot[i];
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if (c != (unsigned char)name[i]) return 0;
        if (!c) return 1;
    }
    return 0;
}

static inline int cryo_input_variable_index(const char *names, uint32_t count, const char *wanted, int cached)
{
    if (!names || !wanted || !count || count > 4096) return -1;
    if (cached >= 0 && (uint32_t)cached < count && cryo_input_name(names + (uint32_t)cached * 32, wanted))
        return cached;
    for (uint32_t i = 0; i < count; ++i)
        if (cryo_input_name(names + i * 32, wanted)) return (int)i;
    return -1;
}

/* The first usable sample after load is a baseline, never a pickup edge. */
static inline int cryo_input_edge_step(cryo_input_edge *edge, int loaded, int value)
{
    if (!edge) return 0;
    if (loaded != 1) { edge->valid = 0; return 0; }
    if (value != 0 && value != 1) return 0;
    if (!edge->valid) { edge->valid = 1; edge->value = value; return 0; }
    int rising = edge->value == 0 && value == 1;
    edge->value = value;
    return rising;
}

/* Script flags are floats: reject NaN, infinity and intermediate values. */
static inline int cryo_input_flag(const void *values, uint32_t i)
{
    uint32_t bits;
    memcpy(&bits, (const char *)values + i * 4, 4);
    return bits == 0x3f800000u ? 1 : (bits & 0x7fffffffu) == 0 ? 0 : -1;
}

/* Where the wanted names are in the script's variable table. The engine only appends to the table; a level load or a
 * saved game builds it again. A lookup reads the names it already knows and the entries that are new, a full search
 * runs when one of them moved, when the table got shorter and every 16th time (the table has up to 4096 names of 32 bytes). */
enum { CRYO_NAME_LOADED, CRYO_NAME_INITIALIZED, CRYO_NAME_MENU, CRYO_NAME_POINTER, CRYO_NAME_LIGHTER, CRYO_NAME_HIDE, CRYO_NAME_TOUCH, CRYO_NAMES };
typedef struct { uint32_t count, age; int index[CRYO_NAMES]; } cryo_input_names;

static inline const int *cryo_input_find(cryo_input_names *cache, const char *names, uint32_t count)
{
    static const char *const wanted[CRYO_NAMES] = { "map_loaded", "weapon_initialized", "menu_active", "show_mouse", "pickuplighter",
                                                    "port_hide_cursor", "port_touch_input" };
    uint32_t from = cache->count;
    if (!from || count < from || ++cache->age >= 16) from = 0;
    for (int k = 0; from && k < CRYO_NAMES; ++k)
        if (cache->index[k] >= 0 && !cryo_input_name(names + (uint32_t)cache->index[k] * 32, wanted[k])) from = 0;
    if (!from) {
        cache->age = 0;
        for (int k = 0; k < CRYO_NAMES; ++k) cache->index[k] = -1;
    }
    for (uint32_t i = from; i < count; ++i) {
        const char *name = names + i * 32;
        char first = (char)(name[0] | 0x20);
        if (first != 'm' && first != 'p' && first != 's' && first != 'w') continue;
        for (int k = 0; k < CRYO_NAMES; ++k)
            if (cryo_input_name(name, wanted[k]) && (k < CRYO_NAME_HIDE || cache->index[k] < 0)) cache->index[k] = (int)i;
    }
    cache->count = count;
    return cache->index;
}

static inline cryo_input_signals cryo_input_decode_cached(cryo_input_names *cache, const char *names, const void *values, uint32_t count)
{
    cryo_input_signals out = {-1, -1, -1, -1, -1};
    if (!names || !values || !count || count > 4096) { cache->count = 0; return out; }
    const int *at = cryo_input_find(cache, names, count);
    if (at[CRYO_NAME_LOADED] >= 0) out.loaded = cryo_input_flag(values, (uint32_t)at[CRYO_NAME_LOADED]);
    if (at[CRYO_NAME_INITIALIZED] >= 0) out.initialized = cryo_input_flag(values, (uint32_t)at[CRYO_NAME_INITIALIZED]);
    if (at[CRYO_NAME_MENU] >= 0) out.menu = cryo_input_flag(values, (uint32_t)at[CRYO_NAME_MENU]);
    if (at[CRYO_NAME_POINTER] >= 0) out.pointer = cryo_input_flag(values, (uint32_t)at[CRYO_NAME_POINTER]);
    if (at[CRYO_NAME_LIGHTER] >= 0) out.lighter = cryo_input_flag(values, (uint32_t)at[CRYO_NAME_LIGHTER]);
    return out;
}

static inline cryo_input_signals cryo_input_decode(const char *names, const void *values, uint32_t count)
{
    cryo_input_signals out = {-1, -1, -1, -1, -1};
    if (!names || !values || !count || count > 4096) return out;
    for (uint32_t i = 0; i < count; ++i) {
        const char *name = names + i * 32;
        /* This runs every frame over every script variable: only m, p, s and w can start a match. */
        char first = (char)(name[0] | 0x20);
        if (first != 'm' && first != 'p' && first != 's' && first != 'w') continue;
        uint32_t bits;
        memcpy(&bits, (const char *)values + i * 4, 4);
        /* Script flags are floats: reject NaN, infinity and intermediate values. */
        int value = bits == 0x3f800000u ? 1 : (bits & 0x7fffffffu) == 0 ? 0 : -1;
        if (cryo_input_name(name, "map_loaded")) out.loaded = value;
        else if (cryo_input_name(name, "weapon_initialized")) out.initialized = value;
        else if (cryo_input_name(name, "menu_active")) out.menu = value;
        else if (cryo_input_name(name, "show_mouse")) out.pointer = value;
        else if (cryo_input_name(name, "pickuplighter")) out.lighter = value;
    }
    return out;
}

/* Return 1 only when the effective mode changes (2 FPS, 3 mouse clicks).
 * Require consecutive observations, not a frame count or an expired timer
 * following a single sample. Long stalls restart confirmation. */
/* 1 when a running level goes away (level change, save load, death). */
static inline int cryo_input_unload_step(int *running, cryo_input_signals s)
{
    int low = s.loaded == 0 || s.initialized == 0, unloaded = low && *running;
    if (low) *running = 0;
    else if (s.loaded == 1 && s.initialized == 1) *running = 1;
    return unloaded;
}

static inline int cryo_input_step(cryo_input_detector *d, uint64_t ms, cryo_input_signals s)
{
    int wanted = 3;
    const char *reason = "signals-unavailable";
    uint64_t wait = 800;
    if (s.menu == 1 || s.pointer == 1) {
        reason = s.menu == 1 ? "menu-active" : "script-pointer";
        wait = 150;
    } else if (s.loaded == 0 || s.initialized == 0) {
        reason = s.loaded == 0 ? "map-not-loaded" : "level-initializing";
        wait = 150;
    } else if (s.loaded == 1 && s.initialized == 1 && s.menu == 0) {
        wanted = 2; reason = "level-ready"; wait = 350;
    }
    if (!d->mode) {
        d->mode = 3; d->reason = "boot";
        d->pending = wanted; d->since = d->last = ms;
        return 1;
    }
    if (wanted == d->mode) { d->pending = 0; d->last = ms; return 0; }
    if (wanted != d->pending || ms < d->last || ms - d->last > 350) {
        d->pending = wanted; d->since = ms;
    }
    d->last = ms;
    if (ms - d->since < wait) return 0;
    d->mode = wanted; d->pending = 0; d->reason = reason;
    return 1;
}
#endif
