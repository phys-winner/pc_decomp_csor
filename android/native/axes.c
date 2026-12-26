/* Frames and quads:
 *   0x418670 (thunk 0x409728) thiscall ()     a vector to unit length in place
 *   0x4195E0 (thunk 0x4082A6) thiscall ()     3x3 rows {a, b, c} made right-angled around c: a = c x a, b = c x a, c = a x b
 *   0x424870 (thunk 0x40199C) thiscall ()     the same around b: a = b x c, c = a x b, b = c x a
 *   0x42ED80 (thunk 0x40BE9C) thiscall (p0, p1, p2, p3)   a flat triangle or quad: its points, frame, 2D points and lengths of the sides
 * Only a quad made of points inside of itself goes to the lifted body. */
#include "frames.h"

void sub_00409728__lifted(void);
void sub_004082A6__lifted(void);
void sub_0040199C__lifted(void);
void sub_0040BE9C__lifted(void);

#define FLOATS(va) ((float *)GPTR(va))
#define ARG(n) MEM32(g_esp + 4 * (n))

void sub_00409728(void)
{
    uint32_t at = g_ecx;
    if (!cryo_native_on(0x00409728u)) { sub_00409728__lifted(); return; }
    store_xyz(FLOATS(at), unit_of(load_xyz(FLOATS(at))));
    g_esp += 4;
}

void sub_004082A6(void)
{
    uint32_t at = g_ecx;
    if (!cryo_native_on(0x004082A6u)) { sub_004082A6__lifted(); return; }
    struct frame f = load_frame(FLOATS(at));
    frame_around_c(&f);
    store_frame(FLOATS(at), &f);
    g_esp += 4;
}

void sub_0040199C(void)
{
    uint32_t at = g_ecx;
    if (!cryo_native_on(0x0040199Cu)) { sub_0040199C__lifted(); return; }
    struct frame f = load_frame(FLOATS(at));
    frame_around_b(&f);
    store_frame(FLOATS(at), &f);
    g_esp += 4;
}

static int quad(uint32_t at)
{
    float32x4_t p[4], place;
    float flat[8], side[4];
    int count = 3;
    for (int i = 0; i < 4; ++i) {
        uint32_t from = ARG(1 + i);
        if (from - at + 12 < 0x130 + 12) return 0;      /* a point inside of the quad */
        p[i] = load_xyz(FLOATS(from));
    }
    if (vminvq_u32(vsetq_lane_u32(~0u, vceqq_f32(p[2], p[3]), 3)) == 0) count = 4;
    struct frame f = {vsubq_f32(p[2], p[0]), vsubq_f32(p[1], p[0])};
    f.c = cross(f.a, f.b);
    frame_around_c(&f);
    for (int i = 0; i < 4; ++i) {
        place = vsubq_f32(p[i], p[0]);
        flat[2 * i] = dot_xyz(f.a, place);
        flat[2 * i + 1] = dot_xyz(f.b, place);
    }
    for (int i = 0; i < count; ++i) {
        const float *next = flat + 2 * (i + 1 == count ? 0 : i + 1);
        float x = next[0] - flat[2 * i], y = next[1] - flat[2 * i + 1], square = (float)((double)x * x + (double)y * y);
        side[i] = root_of(square);
    }
    float *to = FLOATS(at);
    MEM16(at + 0x18) = (uint16_t)count;
    store_frame(to + 7, &f);
    store_xyz(to + 16, p[0]);
    memcpy(to + 27, flat, sizeof flat);
    memcpy(to + 35, side, 4 * (size_t)count);
    for (int i = 0; i < 4; ++i) store_xyz(to + 63 + 3 * i, p[i]);
    return 1;
}

void sub_0040BE9C(void)
{
    if (!cryo_native_on(0x0040BE9Cu) || !quad(g_ecx)) { sub_0040BE9C__lifted(); return; }
    g_esp += 20;
}
