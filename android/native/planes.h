/* Planes {normal, distance} and the view volumes made of six of them, as inline functions over host pointers. */
#ifndef CRYO_PLANES_H
#define CRYO_PLANES_H

#include "engine_math.h"

struct plane { float32x4_t normal; float distance; };

/* 0x473CF0 */
MATH int plane_through(float32x4_t a, float32x4_t b, float32x4_t c, struct plane *to)
{
    float32x4_t u = vsubq_f32(c, a), v = vsubq_f32(b, a);
    double ux = vgetq_lane_f32(u, 0), uy = vgetq_lane_f32(u, 1), uz = vgetq_lane_f32(u, 2);
    double vx = vgetq_lane_f32(v, 0), vy = vgetq_lane_f32(v, 1), vz = vgetq_lane_f32(v, 2);
    float32x4_t n = {(float)(vy * uz - vz * uy), (float)(vz * ux - uz * vx), (float)(uy * vx - vy * ux), 0.0f};
    if (!normalise(n, &to->normal)) return 0;
    to->distance = dot_xyz(to->normal, a);
    return 1;
}

MATH void store_plane(float *to, const struct plane *p) { vst1q_f32(to, vsetq_lane_f32(p->distance, p->normal, 3)); }

/* 0x474130: the sides of a pyramid from its tip and four corners, [5] through the corners, [4] opposite to it at the tip */
MATH int pyramid_planes(float32x4_t tip, const float32x4_t *corner, struct plane *to)
{
    if (!plane_through(tip, corner[0], corner[1], &to[0]) || !plane_through(tip, corner[2], corner[3], &to[1]) ||
        !plane_through(tip, corner[1], corner[2], &to[2]) || !plane_through(tip, corner[3], corner[0], &to[3]) ||
        !plane_through(corner[0], corner[3], corner[2], &to[5])) return 0;
    to[4].normal = vnegq_f32(to[5].normal);
    to[4].distance = dot_xyz(to[4].normal, tip);
    return 1;
}

/* 0x507940: the same for a prism from four corners along direction * length */
MATH int prism_planes(const float32x4_t *corner, float32x4_t direction, float length, struct plane *to)
{
    float32x4_t along = vmulq_n_f32(direction, length), end[4];
    for (int i = 0; i < 4; ++i) end[i] = vaddq_f32(corner[i], along);
    return plane_through(corner[0], corner[2], corner[3], &to[4]) && plane_through(end[0], end[3], end[2], &to[5]) &&
           plane_through(corner[0], end[0], end[1], &to[0]) && plane_through(corner[2], end[2], end[3], &to[1]) &&
           plane_through(corner[3], end[3], end[0], &to[3]) && plane_through(corner[1], end[1], end[2], &to[2]);
}
/* 0x490560: 1 when a box is on the outer side of one of six planes. It is when its farthest corner is: the largest term per axis, summed
 * in the original order. Rounding keeps the order of sums, and an infinite or NaN term makes the sum infinite or NaN, as it does for one
 * of the corners. */
MATH int box_outside(const float *plane, float32x4_t low, float32x4_t high)
{
    float64x2_t low_xy = vcvt_f64_f32(vget_low_f32(low)), low_z = vcvt_high_f64_f32(low);
    float64x2_t high_xy = vcvt_f64_f32(vget_low_f32(high)), high_z = vcvt_high_f64_f32(high);
    for (int i = 0; i < 6; ++i, plane += 4) {
        float32x4_t n = vld1q_f32(plane);
        float64x2_t xy = vcvt_f64_f32(vget_low_f32(n)), z = vcvt_high_f64_f32(n);
        xy = vmaxq_f64(vmulq_f64(low_xy, xy), vmulq_f64(high_xy, xy));
        z = vmaxq_f64(vmulq_f64(low_z, z), vmulq_f64(high_z, z));
        if ((float)(vaddvq_f64(xy) + vgetq_lane_f64(z, 0)) - vgetq_lane_f32(n, 3) < 0.0f) return 1;
    }
    return 0;
}

/* The 8 corners of an oriented box (low xyz, high xyz, 3x3, origin), as 4 pairs per axis in the order of 0x408FA3. Every coordinate is a
 * double sum of three products, rounded, and then the origin is added. */
struct corners { float64x2_t x[4], y[4], z[4]; };
MATH void oriented_corners(const float *box, const float *m, const float *origin, struct corners *to)
{
    float64x2_t x[4], y[4], z[4];
    x[0] = x[2] = vcvt_f64_f32((float32x2_t){box[0], box[3]});
    x[1] = x[3] = vextq_f64(x[0], x[0], 1);
    y[0] = y[2] = vdupq_n_f64((double)box[1]);
    y[1] = y[3] = vdupq_n_f64((double)box[4]);
    z[0] = z[1] = vdupq_n_f64((double)box[2]);
    z[2] = z[3] = vdupq_n_f64((double)box[5]);
    for (int axis = 0; axis < 3; ++axis) {
        float64x2_t *out = axis == 0 ? to->x : axis == 1 ? to->y : to->z;
        double a = (double)m[axis], b = (double)m[3 + axis], c = (double)m[6 + axis];
        float32x2_t from = vdup_n_f32(origin[axis]);
        for (int i = 0; i < 4; ++i)
            out[i] = vcvt_f64_f32(vadd_f32(vcvt_f32_f64(vaddq_f64(vaddq_f64(vmulq_n_f64(x[i], a), vmulq_n_f64(y[i], b)), vmulq_n_f64(z[i], c))), from));
    }
}

/* 0x4F97E0: there is a plane with no corner in front of it */
MATH int oriented_outside(const struct corners *corner, const float *plane)
{
    for (int i = 0; i < 6; ++i, plane += 4) {
        double a = (double)plane[0], b = (double)plane[1], c = (double)plane[2];
        float32x2_t w = vdup_n_f32(plane[3]);
        uint32x2_t front = vdup_n_u32(0);
        for (int k = 0; k < 4; ++k)
            front = vorr_u32(front, vcgt_f32(vcvt_f32_f64(vaddq_f64(vaddq_f64(vmulq_n_f64(corner->x[k], a), vmulq_n_f64(corner->y[k], b)), vmulq_n_f64(corner->z[k], c))), w));
        if (!vmaxv_u32(front)) return 1;
    }
    return 0;
}

#endif
