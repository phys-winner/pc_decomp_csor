/* The space that a box and its shadow take, as eight corners:
 *   0x4BE670 (thunk 0x402685) cdecl (box, to)              a box along the axes
 *   0x4BE0A0 (thunk 0x4060A5) cdecl (x, y, z, corners)     corners around a middle that is not at the light: the rectangle they cover seen from
 *                                                          the light, and the same moved to where the light ends (0x4BD4D0, 0x4BD130)
 * The light in hand is the record of 0x108 bytes with the number 0x6BAFD4 of the list 0x6BAF14: place, +0x30 direction, +0x54 radius,
 * +0x8C flags (4: all its light goes one way). */
#include "engine_math.h"
#include "frames.h"

void sub_00402685__lifted(void);
void sub_004060A5__lifted(void);

#define FLOATS(va) ((float *)GPTR(va))
#define ARG(n) MEM32(g_esp + 4 * (n))

struct light { float32x4_t place, direction; float radius, reach; int one_way; };

static struct light light_in_hand(void)
{
    uint32_t at = MEM32(0x6BAF14) + 0x108 * MEM32(0x6BAFD4);
    return (struct light){load_xyz(FLOATS(at)), load_xyz(FLOATS(at + 0x30)), *FLOATS(at + 0x54), *FLOATS(0x87E1998 + 4 * MEM32(0x877DFA8)), (MEM8(at + 0x8C) & 4) != 0};
}

/* 0x4BD4D0 */
static float32x4_t moved(const struct light *l, float32x4_t p, float times)
{
    float32x4_t away = vsubq_f32(p, l->place);
    float far = root_of(dot_xyz(away, away));
    if (l->one_way) {
        float left = l->radius - far;
        if (left < 0.0f) left = 0.0f;
        return vaddq_f32(p, vmulq_n_f32(vmulq_n_f32(l->direction, left), l->reach));
    }
    if (l->radius < far) return p;
    return vaddq_f32(l->place, vmulq_n_f32(vmulq_n_f32(vdivq_f32(away, vdupq_n_f32(far)), l->radius), l->reach * times));
}

/* 0x4BE0A0 with 0x4BC9D0 */
static void covered(const struct light *l, float32x4_t middle, uint32_t corners)
{
    float32x4_t b = vsubq_f32(middle, l->place), up, a, c, p[4];
    float x0 = 3.4028234663852886e38f, y = 3.4028234663852886e38f, z0 = 0.0f, x1 = -3.4028234663852886e38f, z1 = 0.0f, times;
    if (0.999 > (double)fabsf(vgetq_lane_f32(b, 2))) up = (float32x4_t){0.0f, 0.0f, 1.0f, 0.0f};
    else if ((double)fabsf(vgetq_lane_f32(b, 0)) < 0.999) up = (float32x4_t){1.0f, 0.0f, 0.0f, 0.0f};
    else up = (float32x4_t){0.0f, 1.0f, 0.0f, 0.0f};
    a = cross(b, up);
    c = cross(a, b);
    c = unit_of(c);
    b = unit_of(b);
    a = unit_of(a);
    for (uint32_t i = 0; i < 8; ++i) {
        float32x4_t q = vsubq_f32(load_xyz(FLOATS(corners + 12 * i)), l->place);
        float x = dot_xyz(a, q), h = dot_xyz(b, q), z = dot_xyz(c, q);
        if (h < y) y = h;
        if (x < x0) x0 = x;
        if (z < z0) z0 = z;
        if (x > x1) x1 = x;
        if (z > z1) z1 = z;
    }
    for (int i = 0; i < 4; ++i) {
        float x = i < 2 ? x0 : x1, z = i == 1 || i == 2 ? z1 : z0;
        float64x2_t low = vaddq_f64(vmulq_n_f64(vcvt_f64_f32(vget_low_f32(a)), x), vmulq_n_f64(vcvt_f64_f32(vget_low_f32(b)), y));
        float64x2_t high = vaddq_f64(vmulq_n_f64(vcvt_high_f64_f32(a), x), vmulq_n_f64(vcvt_high_f64_f32(b), y));
        low = vaddq_f64(low, vmulq_n_f64(vcvt_f64_f32(vget_low_f32(c)), z));
        high = vaddq_f64(high, vmulq_n_f64(vcvt_high_f64_f32(c), z));
        p[i] = vaddq_f32(vcvt_high_f32_f64(vcvt_f32_f64(low), high), l->place);
        store_xyz(FLOATS(corners + 12 * (uint32_t)i), p[i]);
    }
    times = fabsf(root_of((float)(((double)y * y + (double)x1 * x1) + (double)z1 * z1)) / y);
    for (int i = 0; i < 4; ++i) store_xyz(FLOATS(corners + 48 + 12 * (uint32_t)i), moved(l, p[i], times));
}

void sub_004060A5(void)
{
    if (!cryo_native_on(0x004060A5u)) { sub_004060A5__lifted(); return; }
    struct light l = light_in_hand();
    covered(&l, load_xyz(FLOATS(g_esp + 4)), ARG(4));
    g_esp += 4;
}

void sub_00402685(void)
{
    uint32_t box = ARG(1), to = ARG(2);
    if (!cryo_native_on(0x00402685u) || (box + 24 > to && to + 96 > box)) { sub_00402685__lifted(); return; }
    struct light l = light_in_hand();
    float32x4_t low = load_xyz(FLOATS(box)), high = load_xyz(FLOATS(box + 12));
    /* 0x418810: is the light in the box */
    int inside = !vmaxvq_u32(vsetq_lane_u32(0, vorrq_u32(vcgtq_f32(low, l.place), vcltq_f32(high, l.place)), 3));
    float32x4_t middle = vmulq_n_f32(vaddq_f32(low, high), 0.5f);
    for (int i = 0; i < 8; ++i) {
        float32x4_t p = {(i & 3) == 1 || (i & 3) == 2 ? high[0] : low[0], i & 2 ? high[1] : low[1], i & 4 ? high[2] : low[2], 0.0f};
        store_xyz(FLOATS(to + 12 * (uint32_t)i), inside ? moved(&l, p, 1.0f) : p);
    }
    if (!inside) covered(&l, middle, to);
    g_esp += 4;
}
