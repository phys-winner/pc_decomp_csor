/* Right-angled frames of three rows, as the engine makes them. */
#ifndef CRYO_NATIVE_FRAMES_H
#define CRYO_NATIVE_FRAMES_H

#include "engine_math.h"

/* each component a double difference of exact products, rounded once */
MATH float32x4_t cross(float32x4_t a, float32x4_t b)
{
    float32x4_t a1 = vextq_f32(a, a, 1), b1 = vextq_f32(b, b, 1);
    a1 = vsetq_lane_f32(vgetq_lane_f32(a, 0), a1, 2);   /* y z x */
    b1 = vsetq_lane_f32(vgetq_lane_f32(b, 0), b1, 2);
    float64x2_t low = vsubq_f64(vmulq_f64(vcvt_f64_f32(vget_low_f32(a)), vcvt_f64_f32(vget_low_f32(b1))), vmulq_f64(vcvt_f64_f32(vget_low_f32(a1)), vcvt_f64_f32(vget_low_f32(b))));
    float64x2_t high = vsubq_f64(vmulq_f64(vcvt_high_f64_f32(a), vcvt_high_f64_f32(b1)), vmulq_f64(vcvt_high_f64_f32(a1), vcvt_high_f64_f32(b)));
    float32x4_t zxy = vcvt_high_f32_f64(vcvt_f32_f64(low), high), r = vextq_f32(zxy, zxy, 1);   /* z x y . -> x y . z */
    return vsetq_lane_f32(vgetq_lane_f32(zxy, 0), r, 2);
}

/* _CIsqrt of a sum of squares, rounded to a float. Too large a sum is infinite: that happens to the frames of large quads, whose rows are
 * products of up to 8 sides, and gives a row of zeros. No number at all goes to the guest's function, which reports the error. */
void sub_0060E030(void);
static __attribute__((noinline, unused)) float reported_root(float square)
{
    fp_push((double)square);
    g_esp -= 4;
    MEM32(g_esp) = 0xDEAD0000u;
    sub_0060E030();
    return (float)fp_pop();
}
MATH float root_of(float square) { return __builtin_expect(square == square, 1) ? sqrtf(square) : reported_root(square); }
MATH float32x4_t unit_of(float32x4_t v) { return vmulq_n_f32(v, (float)(1.0 / ((double)root_of(dot_xyz(v, v)) + 1.1920928955078125e-07))); }

struct frame { float32x4_t a, b, c; };

/* 0x4195E0, 0x424870: rows made right-angled around c or b. The 0.01 is 0x67A230. */
MATH void frame_around_c(struct frame *f)
{
    float32x4_t a = cross(f->c, f->a), b;
    if (dot_xyz(a, a) < 0.01) return;
    b = cross(f->c, a);
    f->c = unit_of(cross(a, b));
    f->b = unit_of(b);
    f->a = unit_of(a);
}

MATH void frame_around_b(struct frame *f)
{
    float32x4_t a = cross(f->b, f->c), c;
    if (dot_xyz(a, a) < 0.01) {
        c = cross(f->a, f->b);
        a = cross(f->b, c);
    } else c = cross(a, f->b);
    f->c = unit_of(c);
    f->b = unit_of(cross(c, a));
    f->a = unit_of(a);
}

MATH struct frame load_frame(const float *m) { return (struct frame){load_xyz(m), load_xyz(m + 3), load_xyz(m + 6)}; }
MATH void store_frame(float *m, const struct frame *f) { store_xyz(m, f->a); store_xyz(m + 3, f->b); store_xyz(m + 6, f->c); }

#endif
