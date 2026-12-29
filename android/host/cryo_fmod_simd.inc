/* NEON forms of the biquad, low-pass and interpolation loops of cryo_fmod_mix.c / cryo_fmod_ssemix.inc: both channels (for
 * the interpolation two frames) at once, every rounding in the same place. A double product of two floats is exact, so there
 * a fused multiply-add gives the bits of multiply and add. NaN payloads are not kept.
 * CRYO_FMOD_SIMD=0 runs the scalar loops. */
int cryo_fmod_simd_mode = -1;               /* tests/test_fmod_simd.py sets it */
static int fmod_simd(void)
{
#if defined(__aarch64__)
    if (cryo_fmod_simd_mode < 0) { const char *v = getenv("CRYO_FMOD_SIMD"); cryo_fmod_simd_mode = !(v && !strcmp(v, "0")); }
    return cryo_fmod_simd_mode;
#else
    return 0;
#endif
}

#if defined(__aarch64__)
#include <arm_neon.h>

/* history: x1, x2, y1, y2 of both channels */
static float biquad_simd(const float *src, float *dst, uint32_t frames, float history[4][2], double inv, const double a[2], const double b[3], float bias_now)
{
    /* the channels add b1 x1 and b2 x2 in opposite orders: first and second hold { x1 left, x2 right } and { x2 left, x1 right } */
    const float64x2_t b0 = vdupq_n_f64(b[0]), b_first = { b[1], b[2] }, b_second = { b[2], b[1] }, a1 = vdupq_n_f64(a[0]), a2 = vdupq_n_f64(a[1]), scale = vdupq_n_f64(inv);
    float64x2_t first = { history[0][0], history[1][1] }, second = { history[1][0], history[0][1] }, y1 = vcvt_f64_f32(vld1_f32(history[2])), y2 = vcvt_f64_f32(vld1_f32(history[3]));
    float64x2_t bias = vdupq_n_f64(bias_now);
    /* Four stereo frames let Clang rotate the history registers and pair
     * opposite bias signs without changing the order of the recurrence. */
#pragma clang loop unroll_count(4)
    for (; frames; --frames, src += 2, dst += 2) {
        const float64x2_t in = vaddq_f64(bias, vcvt_f64_f32(vld1_f32(src)));
        float64x2_t sum = vmulq_f64(in, b0);
        sum = vfmaq_f64(sum, b_first, first);
        sum = vfmaq_f64(sum, b_second, second);
        sum = vfmsq_f64(sum, a1, y1);
        sum = vfmsq_f64(sum, a2, y2);
        const float32x2_t out = vcvt_f32_f64(vmulq_f64(sum, scale));
        const float64x2_t x = vcvt_f64_f32(vcvt_f32_f64(in));
        vst1_f32(dst, out);
        y2 = y1;
        y1 = vcvt_f64_f32(out);
        const float64x2_t old = first;                      /* left: x2 = x1, x1 = x; right the same in the other pair */
        first = vcopyq_laneq_f64(x, 1, second, 1);
        second = vcopyq_laneq_f64(x, 0, old, 0);
        bias = vnegq_f64(bias);
    }
    const float ends[4][2] = { { (float)first[0], (float)second[1] }, { (float)second[0], (float)first[1] }, { (float)y1[0], (float)y1[1] }, { (float)y2[0], (float)y2[1] } };
    memcpy(history, ends, sizeof ends);
    return (float)bias[0];
}

/* history: first and second stage left, first and second stage right. The left first stage stays double between frames. */
static float lowpass_simd(const float *src, float *dst, uint32_t frames, float history[4], double c_, double d_, float bias_now)
{
    const float64x2_t c = vdupq_n_f64(c_), d = vdupq_n_f64(d_);
    float64x2_t first = { history[0], history[2] }, second = { history[1], history[3] }, bias = vdupq_n_f64(bias_now);
    for (; frames; --frames, src += 2, dst += 2) {
        const float64x2_t now = vaddq_f64(vmulq_f64(vaddq_f64(bias, vcvt_f64_f32(vld1_f32(src))), c), vmulq_f64(first, d));
        const float64x2_t stored = vcvt_f64_f32(vcvt_f32_f64(now));
        const float32x2_t out = vcvt_f32_f64(vfmaq_f64(vmulq_f64(second, d), stored, c));
        vst1_f32(dst, out);
        first = vcopyq_laneq_f64(stored, 0, now, 0);
        second = vcvt_f64_f32(out);
        bias = vnegq_f64(bias);
    }
    history[0] = (float)first[0]; history[1] = (float)second[0]; history[2] = (float)first[1]; history[3] = (float)second[1];
    return (float)bias[0];
}

/* n groups of two output frames; positions as in void_cryo_fmod_ssemix */
static void ssemix_simd(uint32_t *phase, uint32_t *source, uint32_t *output, uint32_t n, uint32_t step, uint32_t stride, const float scale_[4], const float fraction_[4], const float one_[4])
{
    const float32x4_t scale = vld1q_f32(scale_), fraction = vld1q_f32(fraction_), one = vld1q_f32(one_);
    uint32_t p = *phase, s = *source;
    float *out = (float *)GPTR(*output);
    for (uint32_t i = 0; i < n; ++i, out += 4) {
        uint32x2_t at = vdup_n_u32(p);
        const int32x2_t here = vld1_s32((const int32_t *)GPTR(s * 4u));             /* this frame and the next one */
        uint32_t old = p; p += step; s += stride + (p < old);
        at = vset_lane_u32(p, at, 1);
        const int32x2_t next = vld1_s32((const int32_t *)GPTR(s * 4u));
        old = p; p += step; s += stride + (p < old);
        const float32x4_t a = vcvtq_f32_s32(vmovl_s16(vreinterpret_s16_s32(vzip1_s32(here, next)))), b = vcvtq_f32_s32(vmovl_s16(vreinterpret_s16_s32(vzip2_s32(here, next))));
        const uint32x4_t half = vshrq_n_u32(vcombine_u32(at, at), 1);
        const float32x4_t f = vmulq_f32(vcvtq_f32_u32(vzip1q_u32(half, half)), fraction);
        vst1q_f32(out, vaddq_f32(vmulq_f32(vmulq_f32(a, scale), vsubq_f32(one, f)), vmulq_f32(vmulq_f32(b, scale), f)));
    }
    *phase = p; *source = s; *output += 16u * n;
}
#endif
