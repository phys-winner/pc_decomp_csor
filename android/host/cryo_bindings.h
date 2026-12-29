/* The player's own key bindings for the buttons that the port presses itself (touch, gamepad).
 * The game reads get_keystate(controls.*), script variables that config.cfg fills. That file comes from the player's PC
 * copy, so a button which always sends W or the right mouse button does nothing for a player with other bindings. The
 * game's own "defaults" (key_default.cfg) already differ: Use is E there and the right mouse button only aims. Without
 * config.cfg every binding is 0 and the player cannot even walk. */
#ifndef CRYO_BINDINGS_H
#define CRYO_BINDINGS_H
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "cryo_input_mode.h"

/* Codes of the game: rows of its own table at 0x08868000, not scan codes. Rows 1-144 are keys, then the mouse, then a
 * joystick (150-181), which the port does not have: a binding to it counts as none. */
enum { CRYO_KEY_LMB = 145, CRYO_KEY_RMB = 146, CRYO_KEY_MMB = 147, CRYO_KEY_WHEEL_UP = 148, CRYO_KEY_WHEEL_DOWN = 149,
       CRYO_KEY_WAITING = 255 /* a menu row that waits for the new key */ };

/* The DirectInput scan code of a key's row, 0 for the mouse and for no key. Rows and scan codes agree up to 83 only. */
static inline uint8_t cryo_key_dik(uint8_t code)
{
    static const uint8_t high[61] = {
        0x56, 0x57, 0x58, 0x64, 0x65, 0x66, 0x70, 0x73, 0x79, 0x7B, 0x7D, 0x7E, 0x8D, 0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96,
        0x97, 0x99, 0x9C, 0x9D, 0xA0, 0xA1, 0xA2, 0xA4, 0xAE, 0xB0, 0xB2, 0xB3, 0xB5, 0xB7, 0xB8, 0xC5, 0xC7, 0xC8, 0xC9, 0xCB,
        0xCD, 0xCF, 0xD0, 0xD1, 0xD2, 0xD3, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF, 0xE3, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC,
        0xED };
    return code < 84 ? code : code < CRYO_KEY_LMB ? high[code - 84] : 0;
}

/* F13 and F14 are the two mouse side buttons in the game's binding menu.
 * Keep them out of automatic repairs. F15 and the regional keys remain spare. */
enum { CRYO_KEY_SPARE = 89, CRYO_KEY_SPARE_LAST = 97 };

enum {
    CRYO_ACT_FORWARD, CRYO_ACT_BACKWARD, CRYO_ACT_LEFT, CRYO_ACT_RIGHT, CRYO_ACT_JUMP, CRYO_ACT_RUN, CRYO_ACT_CROUCH,
    CRYO_ACT_USE, CRYO_ACT_FIRE, CRYO_ACT_RELOAD, CRYO_ACT_LIGHT, CRYO_ACT_NEXT, CRYO_ACT_PREVIOUS, CRYO_ACT_QSAVE,
    CRYO_ACT_QLOAD, CRYO_ACT_WEAPON0, CRYO_ACT_WEAPON9 = CRYO_ACT_WEAPON0 + 9,
    CRYO_ACT_ZOOM,          /* 0 is right for it while zoom_as_use is on */
    CRYO_ACT_COUNT,
    /* Read only so that a repaired binding does not take their key. */
    CRYO_BIND_OTHERS = CRYO_ACT_COUNT, CRYO_BIND_COUNT = CRYO_BIND_OTHERS + 8
};

typedef struct {
    int known;                          /* the table has the bindings; otherwise the port's own set below is used */
    int zoom_as_use;                    /* one button aims and uses */
    uint8_t code[CRYO_BIND_COUNT];      /* 0 = nothing bound */
} cryo_bindings;

typedef struct { int index[CRYO_BIND_COUNT + 1]; uint32_t count; } cryo_bindings_reader;

/* The bindings of the config.cfg that the GOG release installs; the port was built on them. */
static inline uint8_t cryo_bind_stock(int act)
{
    static const uint8_t stock[CRYO_BIND_COUNT] = {
        17, 31, 30, 32, 57, 42, 29, CRYO_KEY_RMB, CRYO_KEY_LMB, 19, 33, CRYO_KEY_WHEEL_DOWN, CRYO_KEY_WHEEL_UP, 63, 67,
        2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 0,
        58, 16, 86, 0, 0, 0, 0, 0
    };
    return act >= 0 && act < CRYO_BIND_COUNT ? stock[act] : 0;
}

static inline const char *cryo_bind_name(int act, char out[32])
{
    static const char *const name[CRYO_BIND_COUNT] = {
        "forward", "backward", "sleft", "sright", "jump", "run", "crouch", "use", "fire", "reload", "light", "wnext", "wprev",
        "qsave", "qload", "weapon0", "weapon1", "weapon2", "weapon3", "weapon4", "weapon5", "weapon6", "weapon7", "weapon8",
        "weapon9", "zoom",
        "switchrun", "lastused", "screenshot", "turnleft", "turnright", "zoomin", "zoomout", "pause"
    };
    snprintf(out, 32, "controls.%s", name[act]);
    return out;
}

static inline void cryo_bind_stock_set(cryo_bindings *b)
{
    b->known = 0;
    b->zoom_as_use = 1;
    for (int i = 0; i < CRYO_BIND_COUNT; ++i) b->code[i] = cryo_bind_stock(i);
}

/* Reads the bindings; the set of the port when the table does not have the ones that play needs. */
static inline int cryo_bind_decode(cryo_bindings_reader *r, const char *names, const void *values, uint32_t count,
                                   cryo_bindings *out)
{
    char name[32];
    float value;
    if (r->count != count) {
        for (int i = 0; i <= CRYO_BIND_COUNT; ++i) r->index[i] = -1;
        r->count = count;
    }
    cryo_bind_stock_set(out);
    for (int i = 0; i < CRYO_BIND_COUNT; ++i) {
        if (r->index[i] != -2) r->index[i] = cryo_input_variable_index(names, count, cryo_bind_name(i, name), r->index[i]);
        if (r->index[i] < 0) {
            r->index[i] = -2;                       /* looked for once in a table of this size */
            if (i <= CRYO_ACT_RIGHT || i == CRYO_ACT_USE) { cryo_bind_stock_set(out); return 0; }
            continue;
        }
        memcpy(&value, (const char *)values + (uint32_t)r->index[i] * 4, 4);
        out->code[i] = isfinite(value) && value >= 1 && value <= CRYO_KEY_WHEEL_DOWN && value == (float)(int)value ? (uint8_t)value : 0;
    }
    int *zoom = &r->index[CRYO_BIND_COUNT];
    if (*zoom != -2) *zoom = cryo_input_variable_index(names, count, "controls.zoom_as_use", *zoom);
    if (*zoom < 0) *zoom = -2;
    else {
        memcpy(&value, (const char *)values + (uint32_t)*zoom * 4, 4);
        out->zoom_as_use = !(isfinite(value) && value <= 0);
    }
    return out->known = 1;
}

/* The button that aims, and uses what the player looks at: one key in the game, or two. */
static inline uint8_t cryo_bind_aim(const cryo_bindings *b, int use_offered)
{
    if (b->zoom_as_use || use_offered || !b->code[CRYO_ACT_ZOOM]) return b->code[CRYO_ACT_USE];
    return b->code[CRYO_ACT_ZOOM];
}

static inline int cryo_bind_taken(const cryo_bindings *b, uint8_t code)
{
    for (int i = 0; code && i < CRYO_BIND_COUNT; ++i) if (b->code[i] == code) return 1;
    return 0;
}

/* The code for an action that has none: the port's own, else the game's default for Use, else a key no keyboard here has. */
static inline uint8_t cryo_bind_free(const cryo_bindings *b, int act)
{
    uint8_t code = cryo_bind_stock(act);
    if (act == CRYO_ACT_ZOOM) code = CRYO_KEY_RMB;
    if (code && !cryo_bind_taken(b, code)) return code;
    if (act == CRYO_ACT_USE && !cryo_bind_taken(b, 18)) return 18;
    for (code = CRYO_KEY_SPARE; code <= CRYO_KEY_SPARE_LAST; ++code) if (!cryo_bind_taken(b, code)) return code;
    return 0;
}

/* Gives every action of the port a key where the player's set has none. Returns a bit per changed action. */
static inline uint32_t cryo_bind_repair(cryo_bindings *b)
{
    uint32_t changed = 0;
    if (!b->known) return 0;
    for (int act = 0; act < CRYO_ACT_COUNT; ++act) {
        if (b->code[act] || (act == CRYO_ACT_ZOOM && b->zoom_as_use)) continue;
        if ((b->code[act] = cryo_bind_free(b, act)) != 0) changed |= 1u << act;
    }
    return changed;
}

/* The action behind a bit of the touch mask, -1 for the bits that are no binding (0 is Fire, 1 aims or uses). */
static inline int cryo_bind_touch_action(unsigned bit)
{
    static const int8_t action[32] = {
        CRYO_ACT_FIRE, CRYO_ACT_USE, CRYO_ACT_JUMP, CRYO_ACT_CROUCH, CRYO_ACT_RUN, CRYO_ACT_PREVIOUS, CRYO_ACT_NEXT, -1,
        CRYO_ACT_QSAVE, CRYO_ACT_QLOAD, CRYO_ACT_WEAPON0 + 6, CRYO_ACT_WEAPON0 + 8, CRYO_ACT_WEAPON0 + 9, CRYO_ACT_WEAPON0,
        CRYO_ACT_WEAPON0 + 1, CRYO_ACT_WEAPON0 + 2, CRYO_ACT_WEAPON0 + 3, CRYO_ACT_WEAPON0 + 4, CRYO_ACT_WEAPON0 + 5,
        CRYO_ACT_WEAPON0 + 7, -1, -1, CRYO_ACT_CROUCH, CRYO_ACT_RELOAD, CRYO_ACT_LIGHT, -1, -1, -1, -1, -1, -1, -1
    };
    return bit < 32 ? action[bit] : -1;
}
#endif
