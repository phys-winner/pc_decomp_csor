/* 0x4FAB50 (thunk 0x40484A) thiscall (least xy, most xy, near, far), in al: what a light covers on the screen and in depth.
 *
 * The light is record [this + 0xCC] of 0x108 bytes at [this + 0x0C]: middle +0, radius +0x54. The view is at 0x6D69E0: eye +0, rows +0x94,
 * scale +0x88, size of the screen less one +0xB8. al is 0 when the rectangle lies outside the screen. Sums and products stay double and get
 * rounded where the original stores them.
 *
 * Not as in the original (CRYO_LIGHT_RECT=0 gives the original): there the rectangle goes height * scale of x * radius / depth to each side of the
 * middle. Half a picture is width / 2, so that is 1.5 times the need at 4:3, 1.125 times at 16:9 and only 0.9 times at 20:9, and a ball beside the
 * view axis needs more still: the light ended at a straight line on the ground. The rectangle here also holds the two planes through the eye that
 * touch the ball, for x and for y. It is never smaller than the original one. */
#include "engine_math.h"
#include <stdlib.h>

void sub_0040484A__lifted(void);

#define VIEW 0x6D69E0u
#define FLOATS(va) ((float *)GPTR(va))

/* no number gives 1, as in the original */
static inline float unit_range(float x) { return 0.0f > x ? 0.0f : 1.0f > x ? x : 1.0f; }

static int whole_ball(void)
{
    static int on = -1;
    int now = __atomic_load_n(&on, __ATOMIC_RELAXED);
    if (now < 0) {
        const char *e = getenv("CRYO_LIGHT_RECT");
        now = !e || *e != '0';
        __atomic_store_n(&on, now, __ATOMIC_RELAXED);
    }
    return now;
}

/* tangents of the two directions that touch a ball of this radius, its middle at `side` across and `depth` > 0 ahead */
static inline void touching(double side, double depth, double radius, double *low, double *high)
{
    double rest = side * side + depth * depth - radius * radius;
    *low = -1e9; *high = 1e9;
    if (!(rest > 0.0)) return;                                      /* the eye is between the two planes: no limit */
    double s = sqrt(rest), under = depth * s + side * radius, over = depth * s - side * radius;
    if (under > 0.0) *low = (side * s - depth * radius) / under;
    if (over > 0.0) *high = (side * s + depth * radius) / over;
}

void sub_0040484A(void)
{
    uint32_t entry = g_esp;
    if (!cryo_native_on(0x0040484Au)) { sub_0040484A__lifted(); return; }
    const float *light = FLOATS(MEM32(g_ecx + 0xCC) * 0x108u + MEM32(g_ecx + 0x0C)), *view = FLOATS(VIEW), *m = FLOATS(0xB85D68u);
    float *least = FLOATS(MEM32(entry + 4)), *most = FLOATS(MEM32(entry + 8)), *first = FLOATS(MEM32(entry + 12)), *last = FLOATS(MEM32(entry + 16));
    float radius = light[0x54 / 4], width = view[0xB8 / 4], height = view[0xBC / 4];
    float32x4_t middle = rotate_rows(view + 0x94 / 4, vsubq_f32(load_xyz(light), load_xyz(view)));
    float square = dot_xyz(middle, middle), z = vgetq_lane_f32(middle, 2);
    int seen = 1;
    if (square != square) { sub_0040484A__lifted(); return; }       /* the square root reports an error */
    if (sqrtf(square) > radius) {
        double x = vgetq_lane_f32(middle, 0), y = vgetq_lane_f32(middle, 1), wide = width + 1.0, high = height + 1.0;
        float across = (float)(m[0] * x + m[1] * y + m[2] * (double)z + m[3]), up = (float)(m[4] * x + m[5] * y + m[6] * (double)z + m[7]);
        float w = (float)(m[12] * x + m[13] * y + m[14] * (double)z + m[15]);
        across = (float)((double)(float)((double)across / w) * 8.0);
        up = (float)((double)(float)((double)up / w) * -8.0);
        double size = (float)(high * (-(double)radius / z) * view[0x88 / 4]), u = across * 0.5 + 0.5, v = up * 0.5 + 0.5;
        float left = (float)(wide * u - size), top = (float)(high * v - size), right = (float)(u * wide + size), bottom = (float)(high * v + size);
        if (z < 0.0f && whole_ball()) {
            double low, most_x, under, most_y, half_x = wide * 0.5, half_y = high * 0.5, sx = half_x * view[0x88 / 4], sy = half_y * view[0x8C / 4];
            touching(x, -(double)z, radius, &low, &most_x);
            touching(y, -(double)z, radius, &under, &most_y);
            left = fminf(left, (float)(half_x + sx * low - 1.0));
            right = fmaxf(right, (float)(half_x + sx * most_x + 1.0));
            top = fminf(top, (float)(half_y - sy * most_y - 1.0));
            bottom = fmaxf(bottom, (float)(half_y - sy * under + 1.0));
        }
        seen = !(width < left || height < top || 0.0f > right || 0.0f > bottom);
        least[0] = 0.0f > left ? 0.0f : left;
        least[1] = 0.0f > top ? 0.0f : top;
        most[0] = width < right ? (float)wide : right;
        most[1] = height < bottom ? (float)high : bottom;
    } else {
        least[0] = least[1] = 0.0f;
        most[0] = (float)(width + 1.0);
        most[1] = (float)(height + 1.0);
    }
    double from = *FLOATS(0x87E1998 + 4 * MEM32(0x877DEC0)), depth = (double)(*FLOATS(0x6DC894) * 512.0f) - from;
    float back = (float)(((double)z + radius - from) / depth), front = (float)(((double)z - radius - from) / depth);
    *first = unit_range(front);
    *last = unit_range(back);
    g_eax = (g_eax & ~0xFFu) | (uint32_t)seen;
    g_esp = entry + 20;
}
