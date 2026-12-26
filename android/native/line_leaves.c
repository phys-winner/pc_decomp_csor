/* What is made of a line before anything is asked about it:
 *   0x5E2500 (thunk 0x407EB9) thiscall (from, to, value)   the line, its direction, its cells of the map and an empty hit
 *   0x41AB30 (thunk 0x40BDA2) thiscall (ends)              the line, the sides it goes to and its box, one unit larger
 *   0x420A30 (thunk 0x4068E8) cdecl (point, from, to, length) -> st0: distance of a point from a line, -1 when it lies beyond an end */
#include "engine_math.h"
#include "frames.h"

void sub_00407EB9__lifted(void);
void sub_0040BDA2__lifted(void);
void sub_004068E8__lifted(void);

enum { LINE = 0x6D6F50, SSE2_PRESENT = 0x88633F4 };
#define FLOATS(va) ((float *)GPTR(va))
#define ARG(n) MEM32(g_esp + 4 * (n))

static inline int apart(uint32_t a, uint32_t size, uint32_t b, uint32_t other) { return a + size <= b || b + other <= a; }

/* 0x41AB30. 0 for a direction that is not finite, nothing is written then. */
static int make_line(uint32_t at, float32x4_t from, float32x4_t to)
{
    float32x4_t way = vsubq_f32(to, from), limit = vdupq_n_f32(3.4028234663852886e38f);
    float32x4_t low = vdupq_n_f32(*FLOATS(0x67A208u)), high = vdupq_n_f32(*FLOATS(0x67A204u)), one = vdupq_n_f32(1.0f);
    uint32_t count = 0;
    if (vminvq_u32(vcleq_f32(vabsq_f32(way), limit)) == 0) return 0;
    store_xyz(FLOATS(at + 4), from);
    store_xyz(FLOATS(at + 0x10), to);
    store_xyz(FLOATS(at + 0x1C), way);
    for (uint32_t side = 0; side < 6; ++side) {
        float v = *FLOATS(at + 0x1C + 4 * (side % 3));
        if (side < 3 ? v > 0.0f : v < 0.0f) MEM32(at + 0x28 + 4 * count++) = side;
    }
    MEM32(at + 0x34) = count;
    grow_box(&low, &high, from);
    grow_box(&low, &high, to);
    store_xyz(FLOATS(at + 0x48), vsubq_f32(low, one));
    store_xyz(FLOATS(at + 0x54), vaddq_f32(high, one));
    return 1;
}

void sub_0040BDA2(void)
{
    uint32_t ends = ARG(1);
    if (!cryo_native_on(0x0040BDA2u) || !apart(ends, 24, g_ecx, 0x60) || !make_line(g_ecx, load_xyz(FLOATS(ends)), load_xyz(FLOATS(ends + 12)))) { sub_0040BDA2__lifted(); return; }
    g_esp += 8;
}

static inline int32_t eighth(float v) { return sse_cvt_i32((double)(float)((double)v * 0.00390625), 1); }                   /* 256 wide */

static int start_line(uint32_t at, uint32_t from_, uint32_t to_, uint32_t value)
{
    float32x4_t from = load_xyz(FLOATS(from_)), to = load_xyz(FLOATS(to_)), unit;
    if (!normalise(vsubq_f32(to, from), &unit) || !make_line(LINE, from, to)) return 0;
    int32_t x0 = eighth(vgetq_lane_f32(from, 0)), z0 = eighth(vgetq_lane_f32(from, 2)), x1 = eighth(vgetq_lane_f32(to, 0)), z1 = eighth(vgetq_lane_f32(to, 2));
    int32_t low_x = x0 < x1 ? x0 : x1, high_x = x0 > x1 ? x0 : x1, low_z = z0 < z1 ? z0 : z1, high_z = z0 > z1 ? z0 : z1;
    memset(GPTR(at), 0, 0x38);
    store_xyz(FLOATS(at + 0x38), from);
    store_xyz(FLOATS(at + 0x44), to);
    MEM32(at + 0x54) = value;
    store_xyz(FLOATS(at + 0x6C), unit);
    if (low_x > 0x400) low_x = 0x400;
    if (low_z > 0x400) low_z = 0x400;
    if (high_x < -0x400) high_x = -0x400;
    if (high_z < -0x400) high_z = -0x400;
    MEM32(at + 0x78) = (uint32_t)((int32_t)((uint32_t)low_x - 2) / 2 / 32 - 2);
    MEM32(at + 0x7C) = (uint32_t)((int32_t)((uint32_t)low_z - 2) / 2 / 32 - 2);
    MEM32(at + 0x80) = (uint32_t)((int32_t)((uint32_t)high_x + 2) / 2 / 32 + 2);
    MEM32(at + 0x84) = (uint32_t)((int32_t)((uint32_t)high_z + 2) / 2 / 32 + 2);
    return 1;
}

void sub_00407EB9(void)
{
    uint32_t at = g_ecx;
    if (!cryo_native_on(0x00407EB9u) || !MEM32(SSE2_PRESENT) || !apart(ARG(1), 12, at, 0x88) || !apart(ARG(2), 12, at, 0x88) || !apart(LINE, 0x60, at, 0x88)
        || !start_line(at, ARG(1), ARG(2), ARG(3))) { sub_00407EB9__lifted(); return; }
    g_eax = at;
    g_esp += 16;
}

void sub_004068E8(void)
{
    float distance = -1.0f;
    if (!cryo_native_on(0x004068E8u)) { sub_004068E8__lifted(); return; }
    float32x4_t point = load_xyz(FLOATS(ARG(1))), from = load_xyz(FLOATS(ARG(2))), to = load_xyz(FLOATS(ARG(3)));
    float32x4_t way = vdivq_f32(vsubq_f32(to, from), vdupq_n_f32(*FLOATS(g_esp + 16))), before = vsubq_f32(point, from), behind = vsubq_f32(point, to);
    if (!(dot_xyz(before, way) <= 0.0f) && !(dot_xyz(behind, way) >= 0.0f)) distance = fabsf(dot_xyz(before, unit_of(cross(unit_of(cross(before, way)), way))));
    fp_push((double)distance);
    g_esp += 4;
}
