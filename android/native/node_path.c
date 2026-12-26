/* 0x425BD0 (thunk 0x4021A3) thiscall (offset x, y, z, time, to, stretch, -): place, angles and frame on a closed path of nodes at a time.
 * path: +0ECh count, +17F4h duration of a round, nodes of 92 bytes from +0F4h (place, two angles, duration, tension, eased, 3x3, speed).
 * to: place, two angles, two zeros at +28h, 3x3 at +30h.
 * Contains 0x420EC0 (cubic through two places with their tangents), 0x425320 (its derivative), 0x424560 (the cubic of one angle),
 * 0x41CAE0 (difference of angles), 0x421B90 (blend of two 3x3) and 0x424870. Every step is rounded to a float where the engine stores one. */
#include "frames.h"

void sub_004021A3__lifted(void);

#define FLOATS(va) ((float *)GPTR(va))
#define ARG(n) MEM32(g_esp + 4 * (n))
enum { NODE = 92 };
enum { PLACE = 0, ANGLES = 3, TIME = 5, TENSION = 7, EASED = 8, TURN = 12, TANGENT = 15, SPEED = 21 };    /* floats from +0F4h */

MATH float angle_between(float to, float from)
{
    float d = to - from;
    if (d > 3.1415927410125732) d = (float)-(6.2831854820251465 - (double)d);
    if (d < -3.1415927410125732) d = (float)-(-6.2831854820251465 - (double)d);
    return d;
}

/* 0x424560: from a by the slopes b and d to c */
MATH float angle_on_curve(float a, float b, float c, float d, float at)
{
    double t = (double)at, square = t * t;
    float third = (float)((((double)d + b) + (double)a * 2.0) - (double)c * 2.0);
    float second = (float)((((double)c * 3.0 - (double)b * 2.0) - (double)d) - (double)a * 3.0);
    return (float)(((square * second + t * square * third) + t * b) + (double)a);
}

static void along(const float *path, const float *offset, float time, float stretch, float *to)
{
    int32_t count = (int32_t)*(const uint32_t *)(const void *)(path + 59), i = 0;
    const float *nodes = path + 61;
    double round = (double)path[1533], rounds = (double)time / round;
    float before = 0.0f;
    /* a path that takes no time: the conversion gives the smallest number then */
    if (rounds >= 1.0 && rounds < 2147483648.0) time = (float)((double)time - (double)(int32_t)rounds * round);
    for (; i < count; ++i) {
        double part = (double)nodes[NODE / 4 * i + TIME] * stretch;
        float after = (float)(before + part);
        if (after > time) { before = (float)((double)after - part); break; }
        before = after;
    }
    int32_t j = i + 1 < count ? i + 1 : 0;
    const float *node = nodes + NODE / 4 * i, *next = nodes + NODE / 4 * j;
    double into = (double)time - before;
    float at = (float)(into / ((double)node[TIME] * stretch));
    float32x4_t move = load_xyz(offset), a = vaddq_f32(load_xyz(node + PLACE), move), c = vaddq_f32(load_xyz(next + PLACE), move), way = vsubq_f32(c, a);
    float square = dot_xyz(way, way);
    float pull = (float)((1.0 - (double)node[TENSION]) * root_of(square));
    float32x4_t b = vmulq_n_f32(load_xyz(node + TANGENT), pull), d = vmulq_n_f32(load_xyz(next + TANGENT), pull);
    if (!(node[EASED] == 0.0f)) {
        float in = 0.0f, out = 0.0f, w = (float)into, speed = node[SPEED];
        if (i >= 1) in = (float)((double)node[SPEED - NODE / 4] / ((double)node[TIME - NODE / 4] * stretch));
        if (j + 1 < count) out = (float)((double)next[SPEED] / ((double)next[TIME] * stretch));
        float takes = (float)(((double)speed + speed) / ((double)out + in));
        float gain = (float)(((double)out - in) / takes);
        float reached = (float)((double)gain * w * w * 0.5 + (double)w * in);
        at = (float)((double)reached / speed);
    }

    /* the two cubics share their coefficients */
    float32x4_t second = vsubq_f32(vsubq_f32(vsubq_f32(vmulq_n_f32(c, 3.0f), vaddq_f32(b, b)), d), vmulq_n_f32(a, 3.0f));
    float32x4_t third = vsubq_f32(vaddq_f32(vaddq_f32(d, b), vaddq_f32(a, a)), vaddq_f32(c, c));
    double t = (double)at;
    float square_t = (float)(t * t), cube_t = (float)(t * (t * t));
    float32x4_t place = vaddq_f32(vaddq_f32(vaddq_f32(vmulq_n_f32(third, cube_t), vmulq_n_f32(second, square_t)), vmulq_n_f32(b, at)), a);
    float32x4_t slope = vaddq_f32(vaddq_f32(vmulq_n_f32(third, (float)(t * 3.0 * t)), vmulq_n_f32(second, at + at)), b);

    float angles[2];
    for (int k = 0; k < 2; ++k) {
        float from = node[ANGLES + k], turn = angle_between(next[ANGLES + k], from), then = turn;
        if (j + 1 < count) then = angle_between(next[ANGLES + NODE / 4 + k], next[ANGLES + k]);
        angles[k] = angle_on_curve(from, turn, from + turn, then, at);
    }

    float back = (float)(1.0 - t), rest = (float)(1.0 - (double)back);
    struct frame f, n = load_frame(node + TURN), m = load_frame(next + TURN);
    f.a = vaddq_f32(vmulq_n_f32(n.a, rest), vmulq_n_f32(m.a, back));
    f.c = vaddq_f32(vmulq_n_f32(n.c, rest), vmulq_n_f32(m.c, back));
    f.b = unit_of(slope);
    frame_around_b(&f);
    store_xyz(to, place);
    memcpy(to + 3, angles, 8);
    to[10] = to[11] = 0.0f;
    store_frame(to + 12, &f);
}

void sub_004021A3(void)
{
    uint32_t path = g_ecx, to = ARG(5);
    /* the place inside of the path; without SSE2 the CRT converts in another way */
    if (!cryo_native_on(0x004021A3u) || to - path + 84 < 0x17F8 + 84 || !MEM32(0x88633F4)) { sub_004021A3__lifted(); return; }
    along(FLOATS(path), FLOATS(g_esp + 4), *FLOATS(g_esp + 16), *FLOATS(g_esp + 24), FLOATS(to));
    g_esp += 32;
}
