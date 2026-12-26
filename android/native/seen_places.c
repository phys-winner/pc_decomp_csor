/* 0x508D40 (own symbol) thiscall (first place, sphere {radius, centre}, direction): all places that can be seen from a place.
 *
 * It clears the marks of all places, walks through the portals from the first place (0x508310, see portal_walk.c for the walker), starts
 * again from each outside place (flag 4) near the sphere when one was reached, and lists every place once: list {array, capacity,
 * count} at walker + 4 of queue items of 0x74 bytes. eax is the length of the list. The lifted body goes over the places twice before the
 * walk, here once with a prefetch: the records are 0x564 bytes and seldom in the cache. */
#include "engine_math.h"

void sub_00508D40__lifted(void);
void sub_0040896D(void);
void sub_00409C55(void);
void sub_00402B12(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { PLACE = 0x564, ITEM = 0x74, SEEN = 0x100000, OUTSIDE = 4 };
#define PLACES MEM32(0x76218C0u)
#define PLACE_COUNT ((int32_t)MEM32(0x76218C8u))
#define FLOATS(va) ((float *)GPTR(va))

static void walk(uint32_t self, uint32_t sp, uint32_t place, uint32_t volume, uint32_t depth)
{
    g_esp = sp;
    PUSH32(g_esp, depth);
    PUSH32(g_esp, volume);
    PUSH32(g_esp, place);
    g_ecx = self;
    RECOMP_CALL(sub_0040896D);
}

void sub_00508D40(void)
{
    uint32_t self = g_ecx, entry = g_esp, first = MEM32(entry + 4), sphere = MEM32(entry + 8), direction = MEM32(entry + 12), sp = entry - 0x28;
    uint32_t ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    if (!cryo_native_on(0x00508D40u)) { sub_00508D40__lifted(); return; }
    MEM32(self + 0x54) = 0;
    MEM32(self + 0x0C) = 0;
    MEM8(self + 0x28) = 0;
    MEM8(self + 0x29) = 0;
    int collect = MEM8(self + 0x14) != 0;
    uint8_t *at = GPTR(PLACES);
    for (int32_t i = 0, count = PLACE_COUNT; i < count; ++i, at += PLACE) {
        uint32_t flags;
        __builtin_prefetch(at + 4 * PLACE + 0x54, 1);
        __builtin_prefetch(at + 4 * PLACE + 0x20C, 1);
        memcpy(&flags, at + 0x54, 4);
        flags &= ~(uint32_t)SEEN;
        memcpy(at + 0x54, &flags, 4);
        memset(at + 0x20C, 0xFF, 4);
        if (collect) memset(at + 0x250, 0, 4);
    }
    if ((int32_t)first < 0) {
        g_eax = 0;
        g_esp = entry + 16;
        return;
    }
    for (uint32_t i = 0; i < 16; i += 4) MEM32(self + 0x2C + i) = MEM32(sphere + i);
    for (uint32_t i = 0; i < 12; i += 4) MEM32(self + 0x3C + i) = MEM32(direction + i);
    walk(self, sp, first, 0, 0);

    int32_t least = -1, count = (int32_t)MEM32(self + 0x54), outside = 0;
    uint32_t item = MEM32(self + 0x4C), places = PLACES;
    for (int32_t i = 0; i < count; ++i, item += ITEM) {
        if (!(MEM8(places + PLACE * MEM32(item + 4) + 0x54) & OUTSIDE)) continue;
        int32_t depth = (int32_t)MEM32(item + 8);
        if (least < 0 || depth <= least) least = depth;
        outside = 1;
    }
    for (int32_t p = 0; outside && p < PLACE_COUNT; ++p) {
        uint32_t place = PLACES + PLACE * (uint32_t)p, flags = MEM32(place + 0x54);
        if (!(flags & OUTSIDE)) continue;
        MEM8(self + 0x29) = 1;
        MEM8(self + 0x28) = 1;
        if (flags & SEEN) continue;
        float box[6];
        const float *own = FLOATS(place + 0x74), *origin = FLOATS(place + 0xEC), *ball = FLOATS(sphere);
        for (int i = 0; i < 6; ++i) box[i] = own[i] + origin[i % 3];
        if (!box_meets_sphere(box, load_xyz(ball + 1), ball[0])) continue;
        uint32_t volume = MEM32(self + 0x48);
        if (volume) {
            memcpy(GPTR(entry - 0x18), box, sizeof box);
            g_esp = sp;
            PUSH32(g_esp, entry - 0x18);
            g_ecx = volume;
            RECOMP_CALL(sub_00409C55);
            if (!LO8(g_eax)) continue;
        }
        walk(self, sp, (uint32_t)p, (int32_t)MEM32(place + 0x250) > 0 ? MEM32(place + 0x248) : 0, (uint32_t)least);
    }

    MEM32(self + 0x0C) = 0;
    count = (int32_t)MEM32(self + 0x54);
    item = MEM32(self + 0x4C);
    places = PLACES;
    for (int32_t i = 0; i < count; ++i) MEM32(places + PLACE * MEM32(item + ITEM * (uint32_t)i + 4) + 0x54) &= ~(uint32_t)SEEN;
    for (int32_t i = 0; i < count; ++i, item += ITEM) {
        uint32_t flags = places + PLACE * MEM32(item + 4) + 0x54, listed = MEM32(self + 0x0C);
        if (MEM32(flags) & SEEN) continue;
        MEM32(flags) |= SEEN;
        if ((int32_t)listed < (int32_t)MEM32(self + 8)) {
            memcpy(GPTR(MEM32(self + 4) + ITEM * listed), GPTR(item), 0x71);
            MEM32(self + 0x0C) = listed + 1;
        } else {
            g_esp = sp;
            PUSH32(g_esp, item);
            g_ecx = self + 4;
            RECOMP_CALL(sub_00402B12);
        }
    }
    g_eax = MEM32(self + 0x0C);
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 16;
}
