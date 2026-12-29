/* Walks through long lists of which little is used:
 *   0x48DED0 (thunk 0x40B7F8) ()                        surfaces (716 bytes) with bit 27 in their flags are drawn into the depth image
 *   0x4840F0 (thunk 0x40B04B) cdecl (needed, not)       the bodies (264 bytes) of the current list are drawn; for a light only those with its bit
 *   0x4B7690 (thunk 0x406E6A) cdecl (body, to, whole, -)   the points of the faces near a light, sorted by face, into one list
 * Drawing itself, the case of 0x4B7690 for a whole body, and what comes before and after stay calls into the engine. */
#include "engine_math.h"

void sub_0040B7F8__lifted(void);
void sub_0040B04B__lifted(void);
void sub_00406E6A__lifted(void);
void sub_00405132(void);
void sub_00483580(void);
void sub_004838F0(void);
void sub_0048DAD0(void);
void sub_004060C3(void);
void sub_0040BC12(void);
void sub_0040A6BE(void);
void sub_0040A2B3(void);
void sub_00611970(void);
void sub_00408AC6(void);

/* RECOMP_CALL and RECOMP_ICALL publish these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

#define FLOATS(va) ((float *)GPTR(va))
#define VARIABLE(slot) MEM32(0x87E1998 + 4 * MEM32(slot))
enum { SCENE = 0x6BAF08, SCENE_FLAGS = 0x6BAFD0, SCENE_LIGHT = 0x6BAFD8, DEVICE = 0x6DC890, SURFACES = 0x877E148, LIST = 0x6DE1FC, CHARACTERS = 0x8782C24, SAVED = 0x1BC98F0 };

void sub_0040B7F8(void)
{
    if (!cryo_native_on(0x0040B7F8u)) { sub_0040B7F8__lifted(); return; }
    if (*FLOATS(0x87E1998 + 4 * MEM32(0x877DFB0)) == 0.0f) { g_esp += 4; return; }
    g_ecx = SCENE;
    PUSH32(g_esp, 0);
    PUSH32(g_esp, 0x8000000);
    RECOMP_CALL(sub_00405132);
    if (!LO8(g_eax)) { g_esp += 4; return; }
    uint32_t device = MEM32(DEVICE);
    MEM32(device + 60) = 0;
    g_ecx = device = MEM32(DEVICE);
    PUSH32(g_esp, 0);
    RECOMP_ICALL(MEM32(MEM32(device) + 228));
    RECOMP_CALL(sub_00483580);
    uint32_t flags = MEM32(SURFACES) + 664;
    int32_t count = (int32_t)MEM32(0x877E150);
    for (int32_t i = 0; i < count; ++i, flags += 716) {
        __builtin_prefetch(GPTR(flags + 8 * 716));
        if (!(MEM32(flags) & 0x8000000)) continue;
        PUSH32(g_esp, (uint32_t)i);
        PUSH32(g_esp, 0x6DDAFC);
        RECOMP_CALL(sub_004838F0);
        g_esp += 8;
        RECOMP_CALL(sub_0048DAD0);
        flags = MEM32(SURFACES) + 664 + 716 * (uint32_t)i;
        count = (int32_t)MEM32(0x877E150);
    }
    g_ecx = device = MEM32(DEVICE);
    RECOMP_ICALL(MEM32(MEM32(device) + 232));
    g_esp += 4;
}

static void save_variable(uint32_t slot)
{
    uint32_t count = MEM32(SAVED + 8), from = 0x87E1998 + 4 * MEM32(slot);
    if ((int32_t)count < (int32_t)MEM32(SAVED + 4)) {
        MEM32(MEM32(SAVED) + 4 * count) = MEM32(from);
        MEM32(SAVED + 8) = count + 1;
        return;
    }
    g_ecx = SAVED;
    PUSH32(g_esp, from);
    RECOMP_CALL(sub_004060C3);
}

static void draw_bodies(uint32_t needed, uint32_t banned)
{
    uint32_t light = MEM32(SCENE_LIGHT), word = 4 * (light >> 5), bit = 1u << (light & 31);
    /* No guest call runs while scanning unlit bodies. After either draw the
     * list, its size and the light-pass flag can all have changed. */
    for (int32_t i = 0; ; ++i) {
        uint32_t list = MEM32(LIST);
        int32_t count = (int32_t)MEM32(list + 20);
        if (i >= count) return;
        uint32_t body = MEM32(list + 12) + 264 * (uint32_t)i;
        if (MEM32(SCENE_FLAGS) & 2) {
            for (;; ++i, body += 264) {
                if (count - i > 4) {
                    __builtin_prefetch(GPTR(body + 8 * 264 + 244));
                    __builtin_prefetch(GPTR(MEM32(body + 4 * 264 + 244) + word));
                }
                if (MEM32(MEM32(body + 244) + word) & bit) break;
                if (i + 1 == count) return;
            }
        }
        int32_t character = (int32_t)MEM32(body + 100);
        if (character < 0) {
            PUSH32(g_esp, banned);
            PUSH32(g_esp, needed);
            PUSH32(g_esp, body);
            RECOMP_CALL(sub_0040A6BE);
            g_esp += 12;
            continue;
        }
        MEM32(0x6DC978) = (uint32_t)character;
        MEM32(0x6DC9A0) = MEM32(body + 184);
        PUSH32(g_esp, MEM32(body + 88));
        PUSH32(g_esp, MEM32(body + 96));
        PUSH32(g_esp, banned);
        PUSH32(g_esp, needed);
        PUSH32(g_esp, MEM32(CHARACTERS) + 8076 * (uint32_t)character);
        RECOMP_CALL(sub_0040BC12);
        g_esp += 20;
    }
}

/* the state of the shaders as it is without a body */
static void plain_state(void)
{
    enum { one = 0x3F800000 };
    static const uint32_t first[16] = {~0u, 0xBF800000u, one, 0, 0, one, 0, one, 0, 0, 8, 0, 0, 0, one, 0};                    /* 0x6DCA04 */
    static const uint32_t next[17] = {5, ~0u, 0xBF800000u, one, 0, 0, one, 0, one, 0, 0, 8, 0, 0, 0, one, 0};                  /* 0x6DCA48, 0x6DCA90 */
    MEM64(0x6DC978) = ~0ull;
    MEM8(0x6DC986) = 0;
    MEM64(0x6DC998) = 0;
    MEM32(0x6DC9A0) = 0xBF800000u;
    MEM64(0x6DC9B0) = ~0ull;
    MEM32(0x6DC9B8) = ~0u;
    memcpy(GPTR(0x6DCA04), first, sizeof first);
    memcpy(GPTR(0x6DCA48), next, sizeof next);
    memcpy(GPTR(0x6DCA90), next, sizeof next);
    MEM32(0x6DCAD8) = 5;
}

void sub_0040B04B(void)
{
    if (!cryo_native_on(0x0040B04Bu)) { sub_0040B04B__lifted(); return; }
    static const uint32_t slots[7] = {0x877D050, 0x877D04C, 0x877D048, 0x877D044, 0x877D040, 0x877D03C, 0x877D038};
    uint32_t start = g_esp, needed = MEM32(start + 4), banned = MEM32(start + 8), list = MEM32(LIST);
    if (!needed) needed = 64;
    if ((MEM32(list) & needed) != needed || (MEM32(list + 4) & banned)) { g_eax = list; g_esp = start + 4; return; }
    for (int i = 0; i < 7; ++i) save_variable(slots[i]);
    draw_bodies(needed, banned);
    plain_state();
    uint32_t saved = MEM32(SAVED), count = MEM32(SAVED + 8);
    for (int i = 6; i >= 0; --i) VARIABLE(slots[i]) = MEM32(saved + 4 * --count);
    MEM32(SAVED + 8) = count;
    g_eax = MEM32(0x877D050);
    g_esp = start + 4;
}

enum { FACES = 0x1BEDDA0, POINT_AT = 0xB8E760, FACE_OF = 0xB8E750, POINTS = 0xB8E740, FLOAT_COUNT = 0xB8E7B0, POINT_COUNT = 0xB8E7B8 };

void sub_00406E6A(void)
{
    uint32_t start = g_esp, body = MEM32(start + 4);
    if (!cryo_native_on(0x00406E6Au) || MEM8(start + 12)) { sub_00406E6A__lifted(); return; }
    MEM32(FACES + 8) = 0;
    PUSH32(g_esp, MEM32(start + 16));
    PUSH32(g_esp, FACES);
    PUSH32(g_esp, body);
    RECOMP_CALL(sub_0040A2B3);
    g_esp += 12;
    MEM32(0xB8E7B4) = 0;
    MEM32(FLOAT_COUNT) = 0;
    MEM32(POINT_COUNT) = 0;
    if (!g_eax) { g_esp = start + 4; return; }
    const uint16_t *faces = GPTR(MEM32(FACES));
    int32_t count = (int32_t)MEM32(FACES + 8), sorted = 1;
    while (sorted < count && faces[sorted - 1] <= faces[sorted]) ++sorted;
    if (sorted < count) {
        PUSH32(g_esp, 0x40A286);                        /* smaller number first */
        PUSH32(g_esp, 2);
        PUSH32(g_esp, (uint32_t)count);
        PUSH32(g_esp, MEM32(FACES));
        RECOMP_CALL(sub_00611970);
        g_esp += 16;
    }
    const uint32_t *ranges = GPTR(MEM32(body + 0x490)), *places = GPTR(MEM32(body + 0x480));
    uint32_t *point_at = GPTR(MEM32(POINT_AT)), *face_of = GPTR(MEM32(FACE_OF)), *points = GPTR(MEM32(POINTS)), number = 0;
    for (int32_t i = 0; i < count; ++i) {
        uint32_t face = faces[i], first = ranges[2 * face], size = ranges[2 * face + 1];
        uint32_t k = 0;
        for (; size - k >= 4; k += 4, number += 4) {
            const uint32x4_t steps = {0, 3, 6, 9};
            vst1q_u32(point_at + first + k, vaddq_u32(vdupq_n_u32(3 * number), steps));
            vst1q_u32(face_of + number, vdupq_n_u32(face));
            memcpy(points + 3 * number, places + 3 * (first + k), 48);
        }
        for (; k < size; ++k, ++number) {
            point_at[first + k] = 3 * number;
            face_of[number] = face;
            memcpy(points + 3 * number, places + 3 * (first + k), 12);
        }
    }
    MEM32(FLOAT_COUNT) = 3 * number;
    MEM32(POINT_COUNT) = number;
    if (number) {
        PUSH32(g_esp, MEM32(start + 8));
        PUSH32(g_esp, FACES);
        PUSH32(g_esp, body);
        RECOMP_CALL(sub_00408AC6);
    }
    g_esp = start + 4;
}
