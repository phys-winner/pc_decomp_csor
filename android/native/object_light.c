/* Light of the objects around the camera, every frame:
 *   0x5249C0 cdecl ()                       the objects in the 3 x 3 sectors around the camera
 *   0x5198E0 (thunk 0x40B2DF) thiscall (goal, time)   one light state goes on towards its goal
 *
 * light state, 0x48 bytes: two ids of light sets (i16) +0 and +2, time left +4, 8 values +8, their number +0x28, 5 more +0x2C.
 * objects, 0x104 bytes at [0xB90068]: type +4, state +8, flags +0xC, place +0x10, position +0x18, body id +0x3C, zone +0x4C, timer runs +0x84,
 * light record +0xB8, light state +0xBC. sectors, 16 x 16 at 0x4ACF420, 0x20 bytes: indices of objects (u16) {array +0x10, count +0x18}.
 * places, 0x564 bytes at [0x76218C0]: flags +0x54, light record +0x14C. zones, 0xC8 bytes at [0x76218B0]: light record +0x54.
 * light records, 0xB8 bytes at [0x4AD1450]: light state +0x70. types, 0xA4 bytes at [0xB90058]: icicles +0x48, script +0x54.
 *
 * The original filled a light state on the stack with the defaults and copied the record over it; the values are read in place here. */
#include "engine_math.h"
#include "bodies.h"

void sub_005249C0__lifted(void);
void sub_005198E0__lifted(void);
void sub_00407C84(void);
void sub_0040A443(void);
void sub_00407D4C(void);
void sub_00401591(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { OBJECT = 0x104, SECTORS = 0x4ACF420, GRID = 16, PLACE = 0x564, ZONE = 0xC8, RECORD = 0xB8, TYPE = 0xA4, VARIABLES = 0x87E1998 };
#define FLOATS(va) ((float *)GPTR(va))
#define VARIABLE(slot) FLOATS(VARIABLES + 4 * MEM32(slot))

struct goal { int32_t set, other; float left; float32x4_t a, b; };

/* 0x41E050 for four values; not above the goal and not below it (NaN): down */
MATH float32x4_t go_on(float32x4_t value, float32x4_t goal, float32x4_t step)
{
    uint32x4_t up = vcltq_f32(value, goal);
    float32x4_t next = vbslq_f32(up, vaddq_f32(value, step), vsubq_f32(value, step));
    return vbslq_f32(vbslq_u32(up, vcgtq_f32(next, goal), vcltq_f32(next, goal)), goal, next);
}

/* 0x5198E0. A new set waits until the time left of the old one is over, and that goes four times as fast. */
static inline void light_goes_on(uint32_t state, const struct goal *goal, float time)
{
    float left = goal->left, step = time * 0.5f, now = *FLOATS(state + 4);
    int waits = 0;
    if (goal->set >= 0) {
        int32_t set = (int16_t)MEM16(state);
        if (set >= 0 && set != goal->set && 0.0f < now) { left = 0.0f; step *= 4.0f; }
        else MEM16(state) = (uint16_t)goal->set;
    }
    if (goal->other >= 0) {
        int32_t other = (int16_t)MEM16(state + 2);
        if (other >= 0 && other != goal->other && 0.0f < now) { waits = 1; left = 0.0f; step *= 4.0f; }
        else MEM16(state + 2) = (uint16_t)goal->other;
    }
    if (!waits && (0.0f > left || goal->other < 0)) left = 0.0f;
    float *at = FLOATS(state + 4);
    float32x4_t steps = vdupq_n_f32(step);
    at[0] = vgetq_lane_f32(go_on(vdupq_n_f32(now), vdupq_n_f32(left), steps), 0);
    vst1q_f32(at + 1, go_on(vld1q_f32(at + 1), goal->a, steps));
    vst1q_f32(at + 5, go_on(vld1q_f32(at + 5), goal->b, steps));
}

static inline struct goal goal_at(uint32_t state)
{
    return (struct goal){(int16_t)MEM16(state), (int16_t)MEM16(state + 2), *FLOATS(state + 4), vld1q_f32(FLOATS(state + 8)), vld1q_f32(FLOATS(state + 0x18))};
}

/* 0x50AD10 with 0x471980: the defaults, and over them the values that the record has */
static struct goal goal_of(int32_t record)
{
    float value[8] = {1, 0, 0, 1, 0, 1, 0, 0};
    if (record < 0) return (struct goal){-1, -1, -1.0f, vld1q_f32(value), vld1q_f32(value + 4)};
    uint32_t state = MEM32(0x4AD1450) + RECORD * (uint32_t)record + 0x70, count = MEM32(state + 0x28);
    if (count >= 8) return goal_at(state);
    memcpy(value, GPTR(state + 8), 4 * count);
    return (struct goal){(int16_t)MEM16(state), (int16_t)MEM16(state + 2), *FLOATS(state + 4), vld1q_f32(value), vld1q_f32(value + 4)};
}

void sub_005198E0(void)
{
    uint32_t sp = g_esp;
    if (!cryo_native_on(0x005198E0u)) { sub_005198E0__lifted(); return; }
    struct goal goal = goal_at(MEM32(sp + 4));
    light_goes_on(g_ecx, &goal, *FLOATS(sp + 8));
    g_esp = sp + 12;
}

/* 0x509C50 */
static inline int32_t record_of(int32_t place, int32_t zone)
{
    if (place < 0) return -1;
    if (zone > 0) {
        int32_t own = (int32_t)MEM32(MEM32(0x76218B0) + ZONE * (uint32_t)zone + 0x54);
        if (own >= 0) return own;
    }
    return (int32_t)MEM32(MEM32(0x76218C0) + PLACE * (uint32_t)place + 0x14C);
}

/* 0x509BC0 gives 0 */
static inline int is_dark(uint32_t state)
{
    float kind = *FLOATS(state + 0x2C);
    if (kind != 0.0f && kind != 1.0f) return 1;
    return (float)(((double)*FLOATS(state + 8) - *(const double *)GPTR(0x683728)) / *(const double *)GPTR(0x683718)) <= 0.0f;
}

static inline uint32_t of_type(uint32_t object, uint32_t field) { return MEM32(MEM32(0xB90058) + TYPE * MEM32(object + 4) + field); }

static void light_object(uint32_t sector, uint32_t i, int icicles, uint32_t sp)
{
    uint32_t object = MEM32(0xB90068) + OBJECT * MEM16(MEM32(sector + 0x10) + 2 * i), body;
    if (MEM8(object + 0x0C) & 8) return;
    int32_t place = (int32_t)MEM32(object + 0x10), record = record_of(place, (int32_t)MEM32(object + 0x4C));
    MEM32(object + 0xB8) = (uint32_t)record;
    if (place < 0) return;
    struct goal goal = goal_of(record);
    light_goes_on(object + 0xBC, &goal, *FLOATS(0x877C52C));
    if (icicles && MEM32(object + 8) != 99999 && of_type(object, 0x48)) {
        if (!is_dark(object + 0xBC)) MEM8(object + 0x84) = 0;
        else {
            if (!MEM8(object + 0x84)) {
                g_esp = sp;
                g_ecx = object;
                RECOMP_CALL(sub_00407C84);
            }
            g_esp = sp;
            PUSH32(g_esp, object);
            RECOMP_CALL(sub_0040A443);
        }
    }
    if (place >= (int32_t)MEM32(0x76218C8)) return;
    body = find_body(MEM32(0x87B8D7C) + 0x14, (int32_t)MEM32(object + 0x3C));
    if (body && (MEM32(body + 0x10) & 0x20000) && of_type(object, 0x48)) {
        g_esp = sp;
        PUSH32(g_esp, MEM16(MEM32(sector + 0x10) + 2 * i));
        RECOMP_CALL(sub_00407D4C);
    }
    if (MEM32(MEM32(0x76218C0) + PLACE * (uint32_t)place + 0x54) & 0x80000) {
        *VARIABLE(0x877D21C) = (float)MEM16(MEM32(sector + 0x10) + 2 * i);
        if (of_type(object, 0x54)) {
            memcpy(VARIABLE(0x877D228), GPTR(object + 0x18), 12);
            g_esp = sp;
            PUSH32(g_esp, 1);
            PUSH32(g_esp, of_type(object, 0x54));
            RECOMP_CALL(sub_00401591);
        }
    } else if (body) MEM32(body + 0x10) |= 0x8000000;
}

void sub_005249C0(void)
{
    uint32_t entry = g_esp, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    float at_x = *FLOATS(0x6D69E0), at_z = *FLOATS(0x6D69E8);
    if (!cryo_native_on(0x005249C0u) || !(fabsf(at_x) < 2.0e9f) || !(fabsf(at_z) < 2.0e9f)) { sub_005249C0__lifted(); return; }
    int32_t x = (int32_t)at_x / 512 / 32, z = (int32_t)at_z / 512 / 32;
    int icicles = *VARIABLE(0x877DEA4) > 0.0f;
    for (int32_t row = z - 1; row <= z + 1; ++row)
        for (int32_t column = x - 1; column <= x + 1; ++column) {
            uint32_t sector = SECTORS + 0x20 * (uint32_t)(GRID * row + column);
            if (row < 0 || row >= GRID || column < 0 || column >= GRID) continue;
            for (uint32_t i = 0; (int32_t)i < (int32_t)MEM32(sector + 0x18); ++i) {
                if ((int32_t)(i + 4) < (int32_t)MEM32(sector + 0x18)) {
                    const uint8_t *next = GPTR(MEM32(0xB90068) + OBJECT * MEM16(MEM32(sector + 0x10) + 2 * i + 8));
                    __builtin_prefetch(next + 0x0C);
                    __builtin_prefetch(next + 0xC0);
                }
                light_object(sector, i, icicles, entry - 0x78);
            }
        }
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 4;
}
