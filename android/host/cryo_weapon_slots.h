/* Portable decoder of the player's weapons from the guest script table (names of 32 bytes,
 * float values). The guest keeps names as written in the scripts ("PlayerAvailableWeapon6");
 * cryo_input_name() folds only the guest side, so every name asked for here is lower case. */
#ifndef CRYO_WEAPON_SLOTS_H
#define CRYO_WEAPON_SLOTS_H
#include <math.h>
#include <stdio.h>
#include "cryo_input_mode.h"

#define CRYO_WEAPON_NONE  63
#define CRYO_WEAPON_EMPTY (15u << 16 | (uint32_t)CRYO_WEAPON_NONE << 10)
#define CRYO_WEAPON_TYPES_EMPTY UINT64_C(0x0FFFFFFFFFFFFFFF)
enum { CRYO_WEAPON_NAMES = 110 };

typedef struct {
    int cache[CRYO_WEAPON_NAMES]; /* index in the table, -1 not looked up, -2 not in this table */
    int ready, map;
    uint32_t count;
} cryo_weapon_reader;

static inline void cryo_weapon_forget(cryo_weapon_reader *r)
{
    for (unsigned i = 0; i < CRYO_WEAPON_NAMES; ++i) r->cache[i] = -1;
    r->ready = 1;
}

static inline int cryo_weapon_value(cryo_weapon_reader *r, const char *names, const void *values, uint32_t count,
                                    const char *name, unsigned slot, float *out)
{
    int *cached = &r->cache[slot];
    if (*cached == -2) return 0;
    *cached = cryo_input_variable_index(names, count, name, *cached);
    if (*cached < 0) { *cached = -2; return 0; }
    memcpy(out, (const char *)values + (uint32_t)*cached * 4, 4);
    return isfinite(*out);
}

/* selection: bits 0-9 owned slots, 10-15 current type (63 none), 16-19 current slot (15 none).
 * types: six bits per slot, 63 none. Returns 0 (and the empty values) outside a level. */
static inline uint32_t cryo_weapon_ammo_decode(const char *names, const void *values, uint32_t count,
                                               uint32_t selection)
{
    int weapon=(int)((selection>>10)&63u);
    if(!names||!values||!count||count>4096||weapon<0||weapon>=60)return 0;
    char key[32];float ammo_type,total,magazine;
    snprintf(key,sizeof key,"weaponusedammotype%d",weapon);
    int type_index=cryo_input_variable_index(names,count,key,-1);
    if(type_index<0)return 0;
    memcpy(&ammo_type,(const char *)values+(uint32_t)type_index*4,4);
    /* stab, axe, and burner are melee/context tools, not ammunition displays. */
    if(!isfinite(ammo_type)||ammo_type<1||ammo_type>6||ammo_type!=(float)(int)ammo_type)return 0;
    snprintf(key,sizeof key,"playercurrentammo%d",(int)ammo_type);
    int total_index=cryo_input_variable_index(names,count,key,-1);
    snprintf(key,sizeof key,"playerchargerammo%d",weapon);
    int magazine_index=cryo_input_variable_index(names,count,key,-1);
    if(total_index<0||magazine_index<0)return 0;
    memcpy(&total,(const char *)values+(uint32_t)total_index*4,4);
    memcpy(&magazine,(const char *)values+(uint32_t)magazine_index*4,4);
    if(!isfinite(total)||!isfinite(magazine)||total<0||magazine<0||total>511||magazine>511||
       total!=(float)(int)total||magazine!=(float)(int)magazine)return 0;
    int reserve=(int)total-(int)magazine;
    if(reserve<0)reserve=0;
    return (1u<<18)|(uint32_t)(int)magazine|((uint32_t)reserve<<9);
}

static inline int cryo_weapon_decode(cryo_weapon_reader *r, const char *names, const void *values, uint32_t count,
                                     uint32_t *selection, uint64_t *types)
{
    float loaded = 0, initialized = 0, value;
    char name[32];
    *selection = CRYO_WEAPON_EMPTY; *types = CRYO_WEAPON_TYPES_EMPTY;
    if (count != r->count || !r->ready) { r->count = count; r->map = -2; cryo_weapon_forget(r); }
    if (!cryo_weapon_value(r, names, values, count, "map_loaded", 61, &loaded) ||
        !cryo_weapon_value(r, names, values, count, "weapon_initialized", 62, &initialized)) return 0;
    int map = loaded >= .5f;
    if (map != r->map) { cryo_weapon_forget(r); r->map = map; }
    if (!map || initialized < .5f) return 0;
    unsigned char available[60] = {0};
    for (unsigned i = 0; i < 60; ++i) {
        snprintf(name, sizeof name, "playeravailableweapon%u", i);
        if (cryo_weapon_value(r, names, values, count, name, i, &value) && value >= .5f) available[i] = 1;
    }
    int current = -1, selected = -1, byslot = -1;
    if (cryo_weapon_value(r, names, values, count, "playercurrentweapon", 103, &value) &&
        value >= 0 && value < 60 && value == (float)(int)value) current = (int)value;
    if (cryo_weapon_value(r, names, values, count, "playercurrentweaponslot", 60, &value) &&
        value >= 0 && value < 10 && value == (float)(int)value) byslot = (int)value;
    uint32_t mask = 0;
    for (unsigned slot = 0; slot < 10; ++slot) {
        int type[3] = {-1, -1, -1}, chosen = -1;
        for (unsigned item = 0; item < 3; ++item) {
            snprintf(name, sizeof name, "weaponslot%u_%u", slot, item);
            if (!cryo_weapon_value(r, names, values, count, name, 63 + slot * 3 + item, &value)) continue;
            if (value < 192 || value >= 252 || value != (float)(int)value || !available[(int)value - 192]) continue;
            type[item] = (int)value - 192;
            /* The slot that really holds the weapon in hand wins over the script's slot number:
             * a save can carry number 10 with an ordinary weapon selected. */
            if (type[item] == current && (selected < 0 || (int)slot == byslot)) selected = (int)slot;
        }
        snprintf(name, sizeof name, "weaponslot%u_current", slot);
        if (cryo_weapon_value(r, names, values, count, name, 93 + slot, &value) && value >= 0 && value < 3) chosen = (int)value;
        if (chosen < 0 || type[chosen] < 0) for (chosen = 0; chosen < 3 && type[chosen] < 0; ++chosen) { }
        if (chosen > 2) continue;
        mask |= 1u << slot;
        *types = (*types & ~(UINT64_C(63) << (slot * 6))) | (uint64_t)type[chosen] << (slot * 6);
    }
    *selection = mask | (uint32_t)(current < 0 ? CRYO_WEAPON_NONE : current) << 10 | (uint32_t)(selected < 0 ? 15 : selected) << 16;
    return 1;
}

/* The game's own "the object looked at can be used" (gui.cfg GUI_Render_UsePicture): weaponShowUse makes the
 * hand reach out (server.s StartShowUseGA) and is 0 for a locked object, while aiming and while Use is locked.
 * The procedure is not run under the script camera and leaves weaponShowUse as it was on death, hence the other
 * two. Call only after cryo_weapon_decode() returned 1. -1: one of the variables does not exist. */
static inline int cryo_weapon_usable(cryo_weapon_reader *r, const char *names, const void *values, uint32_t count)
{
    float reach, picture, scripted;
    if (!cryo_weapon_value(r, names, values, count, "weaponshowuse", 104, &reach) ||
        !cryo_weapon_value(r, names, values, count, "use.show", 105, &picture) ||
        !cryo_weapon_value(r, names, values, count, "extcameramode", 106, &scripted)) return -1;
    return reach > 0 && picture > 0 && scripted == 0;
}

/* What an aim kept on by a tap is checked against. Bit 0: the weapon is zoomed in, the game's own aim (it falls back
 * to 1 on death and when the aim is refused). Bit 1: the script camera, which freezes the zoom instead.
 * Bit 2: an object in view takes the button, also a locked one that shows no hand (client.s reads use_picture only).
 * Bit 3: the weapon tracks lower the weapon themselves (bolt after a shot, reload) and the game aims again after it.
 * Bit 4: a picture fills the screen, and only Use closes it.
 * Without the zoom variable bit 0 stays set: the aim then ends by the other rules only. */
static inline unsigned cryo_weapon_aim(cryo_weapon_reader *r, const char *names, const void *values, uint32_t count)
{
    float zoom, scripted, picture, lowered;
    unsigned state = !cryo_weapon_value(r, names, values, count, "zoom_power", 107, &zoom) || zoom > 1.f;
    if (cryo_weapon_value(r, names, values, count, "extcameramode", 106, &scripted) && scripted != 0) state |= 2;
    if (cryo_weapon_value(r, names, values, count, "use.show", 105, &picture) && picture > 0) state |= 4;
    if (cryo_weapon_value(r, names, values, count, "weapon_forced_down", 108, &lowered) && lowered > 0) state |= 8;
    if (cryo_weapon_value(r, names, values, count, "pics_mode", 109, &picture) && picture == 1) state |= 16;
    return state;
}

/* Shown at once, taken away at the second sample in a row without it: no flicker at the edge of an object. */
typedef struct { int shown, misses; } cryo_use_hold;
static inline int cryo_use_step(cryo_use_hold *h, int in_level, int usable)
{
    if (!in_level) h->shown = h->misses = 0;
    else if (usable > 0) { h->shown = 1; h->misses = 0; }
    else if (h->shown && ++h->misses >= 2) h->shown = h->misses = 0;
    return h->shown;
}
#endif
