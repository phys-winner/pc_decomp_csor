/* Closed float bodies of the engine as inline functions over host pointers, for float_leaves.c and the loops that call them.
 *
 * The lift computes in double and rounds at every fstp dword. For one + - * / or sqrt of floats that equals the float operation;
 * where the original keeps a longer expression on the x87 stack, the doubles and their order stay. No fused operations: clang
 * gets -ffp-contract=off. Comparisons are written as the flag tests of the original, an unordered one included.
 * No function here handles an input for which the original leaves the straight path (a CRT error in sqrt, uninitialised
 * locals): it returns "not done", and the caller runs the lifted body. */
#ifndef CRYO_ENGINE_MATH_H
#define CRYO_ENGINE_MATH_H

#include "native_rt.h"
#include <arm_neon.h>
#include <math.h>

#define MATH static inline __attribute__((always_inline))

/* loads of three floats at 4-byte alignment, without touching the fourth */
MATH float32x4_t load_xyz(const float *p) { return vcombine_f32(vld1_f32(p), vld1_lane_f32(p + 2, vdup_n_f32(0), 0)); }
MATH void store_xyz(float *p, float32x4_t v) { vst1_f32(p, vget_low_f32(v)); vst1q_lane_f32(p + 2, v, 2); }

/* (a.x * b.x + a.y * b.y) + a.z * b.z in double, rounded once */
MATH float dot_xyz(float32x4_t a, float32x4_t b)
{
    float64x2_t low = vmulq_f64(vcvt_f64_f32(vget_low_f32(a)), vcvt_f64_f32(vget_low_f32(b)));
    return (float)(vaddvq_f64(low) + (double)vgetq_lane_f32(a, 2) * (double)vgetq_lane_f32(b, 2));
}

/* 0x418320: the box grows to a point; an unordered comparison or an equal value keeps the old one. */
MATH void grow_box(float32x4_t *low, float32x4_t *high, float32x4_t point)
{
    *low = vbslq_f32(vcgtq_f32(*low, point), point, *low);
    *high = vbslq_f32(vcltq_f32(*high, point), point, *high);
}

/* Row-major 3x3 at m times v: each component is a dot_xyz with a row. */
MATH float32x4_t rotate_rows(const float *m, float32x4_t v)
{
    float32x4x3_t c = {{load_xyz(m), load_xyz(m + 3), load_xyz(m + 6)}};
    float x = dot_xyz(c.val[0], v), y = dot_xyz(c.val[1], v), z = dot_xyz(c.val[2], v);
    return (float32x4_t){x, y, z, 0.0f};
}

/* 0x46B310: to = a * b, 4x4, row vectors. The sums run over the rows of b in order. */
MATH void multiply_4x4(float *to, const float *a, const float *b)
{
    float32x4_t b0 = vld1q_f32(b), b1 = vld1q_f32(b + 4), b2 = vld1q_f32(b + 8), b3 = vld1q_f32(b + 12), r[4];
    float64x2_t l0 = vcvt_f64_f32(vget_low_f32(b0)), h0 = vcvt_high_f64_f32(b0), l1 = vcvt_f64_f32(vget_low_f32(b1)), h1 = vcvt_high_f64_f32(b1);
    float64x2_t l2 = vcvt_f64_f32(vget_low_f32(b2)), h2 = vcvt_high_f64_f32(b2), l3 = vcvt_f64_f32(vget_low_f32(b3)), h3 = vcvt_high_f64_f32(b3);
    for (int i = 0; i < 4; ++i) {
        float32x4_t v = vld1q_f32(a + 4 * i);
        float64x2_t xy = vcvt_f64_f32(vget_low_f32(v)), zw = vcvt_high_f64_f32(v);
        float64x2_t low = vaddq_f64(vmulq_laneq_f64(l0, xy, 0), vmulq_laneq_f64(l1, xy, 1));
        float64x2_t high = vaddq_f64(vmulq_laneq_f64(h0, xy, 0), vmulq_laneq_f64(h1, xy, 1));
        low = vaddq_f64(low, vmulq_laneq_f64(l2, zw, 0)); high = vaddq_f64(high, vmulq_laneq_f64(h2, zw, 0));
        low = vaddq_f64(low, vmulq_laneq_f64(l3, zw, 1)); high = vaddq_f64(high, vmulq_laneq_f64(h3, zw, 1));
        r[i] = vcvt_high_f32_f64(vcvt_f32_f64(low), high);
    }
    for (int i = 0; i < 4; ++i) vst1q_f32(to + 4 * i, r[i]);
}

/* 0x4266C0: v / (|v| + 2^-23). Not done for a length that is not finite. */
MATH int normalise(float32x4_t v, float32x4_t *to)
{
    float square = dot_xyz(v, v);
    if (!(square <= 3.4028234663852886e38f)) return 0;
    *to = vmulq_n_f32(v, (float)(1.0 / ((double)sqrtf(square) + 1.1920928955078125e-07)));
    return 1;
}

/* 0x4B1290: the smallest distance of the 8 corners of a box along the direction from a point to the box's middle. */
MATH int nearest_corner(const float *box, const float *from, float *distance)
{
    float32x4_t low = load_xyz(box), high = load_xyz(box + 3), point = load_xyz(from), to;
    if (!normalise(vsubq_f32(vmulq_n_f32(vaddq_f32(high, low), 0.5f), point), &to)) return 0;
    low = vsubq_f32(low, point);
    high = vsubq_f32(high, point);
    /* With finite inputs the rounded sums stay monotone in each term. Choose
     * each coordinate independently, then do one dot product in the original
     * order. A tie at zero can have either sign, so keep the full traversal
     * for that case and for non-finite offsets. */
    if (vmaxvq_f32(vmaxq_f32(vabsq_f32(low), vabsq_f32(high))) <= 3.4028234663852886e38f) {
        float32x4_t corner = vbslq_f32(vcgeq_f32(to, vdupq_n_f32(0)), vminq_f32(low, high), vmaxq_f32(low, high));
        float d = dot_xyz(corner, to);
        if (d != 0.0f) {
            *distance = d > 3.4028234663852886e38f ? 3.4028234663852886e38f : d;
            return 1;
        }
    }
    float64x2_t tx = vdupq_n_f64((double)vgetq_lane_f32(to, 0)), ty = vdupq_n_f64((double)vgetq_lane_f32(to, 1)), tz = vdupq_n_f64((double)vgetq_lane_f32(to, 2));
    float64x2_t x = vmulq_f64(vcvt_f64_f32(vzip1_f32(vget_low_f32(low), vget_low_f32(high))), tx);
    float64x2_t y = vmulq_f64(vcvt_f64_f32(vzip2_f32(vget_low_f32(low), vget_low_f32(high))), ty);
    float64x2_t z = vmulq_f64(vcvt_f64_f32(vzip1_f32(vget_high_f32(low), vget_high_f32(high))), tz);
    /* corners in the order of 0x419910: 00 10 11 01 of (x, y), first with the low z, then with the high z */
    float64x2_t near01 = vaddq_f64(vdupq_laneq_f64(y, 0), x), far10 = vaddq_f64(vdupq_laneq_f64(y, 1), vextq_f64(x, x, 1));
    float32x4_t first = vcvt_high_f32_f64(vcvt_f32_f64(vaddq_f64(near01, vdupq_laneq_f64(z, 0))), vaddq_f64(far10, vdupq_laneq_f64(z, 0)));
    float32x4_t second = vcvt_high_f32_f64(vcvt_f32_f64(vaddq_f64(near01, vdupq_laneq_f64(z, 1))), vaddq_f64(far10, vdupq_laneq_f64(z, 1)));
    float least = vgetq_lane_f32(first, 0), v;
    least = least > 3.4028234663852886e38f ? 3.4028234663852886e38f : least;
#define NEARER(from, lane) v = vgetq_lane_f32(from, lane); least = v > least ? least : v
    NEARER(first, 1); NEARER(first, 2); NEARER(first, 3);
    NEARER(second, 0); NEARER(second, 1); NEARER(second, 2); NEARER(second, 3);
#undef NEARER
    *distance = least;
    return 1;
}

/* 0x41A030: the sphere touches the box (low xyz, high xyz). */
MATH int box_meets_sphere(const float *box, float32x4_t centre, float radius)
{
    float sum = 0.0f;
    for (int i = 0; i < 3; ++i) {
        float c = i == 0 ? vgetq_lane_f32(centre, 0) : i == 1 ? vgetq_lane_f32(centre, 1) : vgetq_lane_f32(centre, 2), low = box[i], high = box[i + 3], d;
        if (low > c) d = c - low;
        else if (high < c) d = c - high;
        else continue;
        sum = (float)((double)d * (double)d + (double)sum);
    }
    return radius * radius >= sum;
}

/* 0x41B030: a segment (from, to) against an oriented box: low xyz and high xyz, 3x3, origin. -1: not done. */
MATH int segment_meets_oriented(const float *box, const float *rotation, float32x4_t origin, const float *from, const float *to)
{
    float32x4_t low = load_xyz(box), high = load_xyz(box + 3);
    float32x4_t a = rotate_rows(rotation, vsubq_f32(load_xyz(from), origin)), b = rotate_rows(rotation, vsubq_f32(load_xyz(to), origin));
    /* The original multiplies by the zeros of the axis normals: infinities would spread to the other planes. */
    float32x4_t most = vmaxq_f32(vmaxq_f32(vabsq_f32(a), vabsq_f32(b)), vmaxq_f32(vabsq_f32(low), vabsq_f32(high)));
    if (!(vmaxvq_f32(most) < 1.0e37f)) return -1;
    float32x4_t a0 = vsubq_f32(a, low), a1 = vsubq_f32(a, high), b0 = vsubq_f32(b, low), b1 = vsubq_f32(b, high);
    uint32x4_t out0 = vcltzq_f32(a0), out1 = vcgtzq_f32(a1);
    if (vmaxvq_u32(vorrq_u32(vandq_u32(out0, vcltzq_f32(b0)), vandq_u32(out1, vcgtzq_f32(b1))))) return 0;
    float along = 0.0f;
    if (vmaxvq_u32(vorrq_u32(out0, out1))) {
        for (int i = 0; i < 6; ++i) {
            double p = i < 3 ? -(double)a0[i] : (double)a1[i - 3], q = i < 3 ? -(double)b0[i] : (double)b1[i - 3];
            if (!(p > 0.0)) continue;
            float t = (float)(p / (p - q));
            if (!(t < along)) along = t;
        }
    }
    float32x4_t d = vsubq_f32(b, a);
    float32x4_t p = vaddq_f32(a, vmulq_n_f32(d, (float)((double)along + 9.999999747378752e-06)));
    uint32x4_t outside = vorrq_u32(vcgtq_f32(low, p), vcltq_f32(high, p));
    return vmaxvq_u32(outside) == 0;
}

/* 0x41C610: rotation matrix (3x3) to quaternion (x, y, z, w). */
MATH int matrix_to_quaternion(const float *m, float *q)
{
    float trace = (float)((double)m[0] + (double)m[4] + (double)m[8]);
    if (trace > 0.0f) {
        float root = sqrtf((float)((double)trace + 1.0));
        float k = 0.5f / root;
        q[3] = root * 0.5f;
        q[0] = (float)(((double)m[7] - (double)m[5]) * (double)k);
        q[1] = (float)(((double)m[2] - (double)m[6]) * (double)k);
        q[2] = (float)(((double)m[3] - (double)m[1]) * (double)k);
        return trace <= 3.4028234663852886e38f;
    }
    int i = m[0] < m[4];
    if (m[4 * i] < m[8]) i = 2;
    int j = i == 2 ? 0 : i + 1, k = j == 2 ? 0 : j + 1;
    float square = (float)(((double)m[4 * i] - (double)m[4 * j]) - (double)m[4 * k] + 1.0);
    if (!(square >= 0.0f && square <= 3.4028234663852886e38f)) return 0;
    float root = sqrtf(square);
    if (root < 1.1920928955078125e-07f) {
        q[0] = q[1] = q[2] = 0.0f;
        q[3] = 1.0f;
        return 1;
    }
    float s = 0.5f / root;
    q[i] = root * 0.5f;
    q[3] = (float)(((double)m[3 * k + j] - (double)m[3 * j + k]) * (double)s);
    q[j] = (float)(((double)m[3 * i + j] + (double)m[3 * j + i]) * (double)s);
    q[k] = (float)(((double)m[3 * i + k] + (double)m[3 * k + i]) * (double)s);
    return 1;
}

/* 0x426FF0: a segment against a flat quad. hit: start, end, crossing point, -, distances of start and end to the plane. */
MATH int segment_meets_quad(float *hit, const float *a, const float *b, const float *c, const float *d, const float *normal)
{
    float32x4_t n = load_xyz(normal), start = load_xyz(hit), end = load_xyz(hit + 3), corner = load_xyz(a);
    float32x4_t size = vabsq_f32(n);
    if (!vminvq_u32(vceqq_f32(n, n))) return -1;    /* no main axis: the original reads locals it did not set */
    float from = dot_xyz(vsubq_f32(start, corner), n), to = dot_xyz(vsubq_f32(end, corner), n);
    hit[10] = from;
    hit[11] = to;
    if ((double)to * (double)from > 0.0 || (from == 0.0f && to == 0.0f)) return 0;
    float32x4_t p = vaddq_f32(vdivq_f32(vmulq_n_f32(vsubq_f32(end, start), from), vdupq_n_f32(from - to)), start);
    store_xyz(hit + 6, p);
    float x = vgetq_lane_f32(size, 0), y = vgetq_lane_f32(size, 1), z = vgetq_lane_f32(size, 2);
    float most = y < x ? x : y;
    most = z < most ? most : z;
    int u = most == y || most != x ? 0 : 1, v = most == y || most == x ? 2 : 1;
    const float *ring[5] = {a, b, c, d, a};
    float pu = hit[6 + u], pv = hit[6 + v], side[4];
    for (int i = 0; i < 4; ++i) {
        const float *f = ring[i], *g = ring[i + 1];
        float du = pu - f[u], dv = pv - f[v], eu = g[u] - f[u], ev = g[v] - f[v];
        side[i] = (float)((double)dv * (double)eu - (double)ev * (double)du);
        if (i && (double)side[i] * (double)side[i - 1] < 0.0) return 0;
    }
    return !((double)side[3] * (double)side[0] < 0.0);
}

#endif
