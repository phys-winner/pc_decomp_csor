/* Native mixer leaves of fmodex: sub_0A02352E (adds an input block to an output block through its level matrix) for stereo to
 * stereo, sub_0A080D5C (its SSE loop for two plain gains) and sub_0A081230 (float to PCM16, one channel). They run under the
 * machine, so every game thread waits for them.
 *
 * Roundings as in the original: the x87 loops add exact products to a double and store a float, which is a fused double
 * multiply-add; the SSE loop rounds product and sum to float. Not kept: dead stack, xmm and mm registers, flags, ecx, edx and
 * NaN payloads. Overlapping blocks and every other channel layout run the lifted body. */
#include "native_rt.h"
#include <arm_neon.h>
#include <math.h>

extern void sub_0A02352E__lifted(void);
extern void sub_0A080D5C__lifted(void);
extern void sub_0A081230__lifted(void);
extern void sub_0A080C60(void);     /* eax: the processor has SSE */
extern void sub_0A0250B8(void);     /* thiscall (output, input, channels, channels, frames): the frames of a level ramp */

#define F32(p) (*(float *)ADDR(p))
static inline void push(uint32_t v) { g_esp -= 4; MEM32(g_esp) = v; }
static int overlap(uint64_t a, uint64_t na, uint64_t b, uint64_t nb) { return a < b + nb && b < a + na; }

/* output += input * (left, right): sixteen, then two floats at a time */
static void add_scaled(const float *in, float *out, uint32_t frames, float left, float right)
{
    const float32x4_t gain = { left, right, left, right };
    for (; frames >= 8; frames -= 8, in += 16, out += 16) {
        const float32x4x4_t a = vld1q_f32_x4(in), b = vld1q_f32_x4(out);
        const float32x4x4_t sum = { { vaddq_f32(b.val[0], vmulq_f32(a.val[0], gain)), vaddq_f32(b.val[1], vmulq_f32(a.val[1], gain)),
                                      vaddq_f32(b.val[2], vmulq_f32(a.val[2], gain)), vaddq_f32(b.val[3], vmulq_f32(a.val[3], gain)) } };
        vst1q_f32_x4(out, sum);
    }
    for (; frames; --frames, in += 2, out += 2) vst1_f32(out, vadd_f32(vld1_f32(out), vmul_f32(vld1_f32(in), vget_low_f32(gain))));
}

void sub_0A080D5C(void)             /* cdecl (input, output, frames, left, right); keeps every register */
{
    const uint32_t a = g_esp + 4, in = MEM32(a), out = MEM32(a + 4), frames = MEM32(a + 8);
    if (!cryo_native_on(0x0A080D5Cu) || overlap(in, 8ull * frames, out, 8ull * frames)) { sub_0A080D5C__lifted(); return; }
    add_scaled((const float *)ADDR(in), (float *)ADDR(out), frames, F32(a + 12), F32(a + 16));
    g_esp += 4;
}

static inline float64x2_t matrix_frame(float64x2_t sum, float32x2_t in, float64x2_t from_left, float64x2_t from_right)
{
    sum = vfmaq_f64(sum, vcvt_f64_f32(vdup_lane_f32(in, 0)), from_left);
    return vfmaq_f64(sum, vcvt_f64_f32(vdup_lane_f32(in, 1)), from_right);
}

/* thiscall (output, input, output channels, input channels, frames), ret 14h, eax: result */
void sub_0A02352E(void)
{
    static int sse = -1;
    const uint32_t a = g_esp + 4, self = g_ecx, input = MEM32(a + 4), rows = (uint32_t)(int32_t)(int16_t)MEM16(self + 28), columns = (uint32_t)(int32_t)(int16_t)MEM16(self + 30);
    uint32_t in = input, out = MEM32(a), frames = MEM32(a + 16);
    if (!cryo_native_on(0x0A02352Eu) || !in || MEM32(a + 8) != 2 || MEM32(a + 12) != 2 || rows - 2 > 14 || columns - 2 > 14 || frames > 0x100000u ||
        overlap(in, 8ull * frames, out, 8ull * frames)) { sub_0A02352E__lifted(); return; }
    if (sse < 0) { g_esp -= 0x450; push(RECOMP_RETADDR); sub_0A080C60(); g_esp += 0x450; g_ecx = self; sse = g_eax != 0; }
    const int32_t ramp = (int16_t)MEM16(self + 232);
    if (!sse || ramp < 0) { sub_0A02352E__lifted(); return; }
    if (ramp) {
        const uint32_t n = (uint32_t)ramp > frames ? frames : (uint32_t)ramp;
        g_esp -= 0x450;
        push(n); push(2); push(2); push(in); push(out); push(RECOMP_RETADDR); g_ecx = self;
        sub_0A0250B8();
        g_esp += 0x450;
        if (g_eax) { g_esp += 24; return; }
        frames -= n; in += 8 * n; out += 8 * n;
    }
    g_eax = 0;
    g_esp += 24;
    if (!frames || F32(self + 236) == 0.0f) return;
    const uint32_t to_left = MEM32(self + 96), to_right = MEM32(self + 100);
    const float ll = to_left ? F32(to_left) : 0, lr = to_left ? F32(to_left + 4) : 0, rl = to_right ? F32(to_right) : 0, rr = to_right ? F32(to_right + 4) : 0;
    const float *from = (const float *)ADDR(in);
    float *to = (float *)ADDR(out);
    if (fabsf(lr) < 0.0001f && fabsf(rl) < 0.0001f) {
        const float64x2_t gain = { ll, rr };
        for (; (out & 15) && frames; --frames, from += 2, to += 2, out += 8)        /* x87 up to the alignment of the SSE loop */
            vst1_f32(to, vcvt_f32_f64(vfmaq_f64(vcvt_f64_f32(vld1_f32(to)), vcvt_f64_f32(vld1_f32(from)), gain)));
        add_scaled(from, to, frames, ll, rr);
        return;
    }
    const float64x2_t from_left = { ll, rl }, from_right = { lr, rr };
    for (; frames >= 2; frames -= 2, from += 4, to += 4) {
        const float32x4_t x = vld1q_f32(from), y = vld1q_f32(to), left = vtrn1q_f32(x, x), right = vtrn2q_f32(x, x);
        float64x2_t first = vcvt_f64_f32(vget_low_f32(y)), second = vcvt_high_f64_f32(y);
        first = vfmaq_f64(first, vcvt_f64_f32(vget_low_f32(left)), from_left); second = vfmaq_f64(second, vcvt_high_f64_f32(left), from_left);
        first = vfmaq_f64(first, vcvt_f64_f32(vget_low_f32(right)), from_right); second = vfmaq_f64(second, vcvt_high_f64_f32(right), from_right);
        vst1q_f32(to, vcvt_high_f32_f64(vcvt_f32_f64(first), second));
    }
    if (frames) vst1_f32(to, vcvt_f32_f64(matrix_frame(vcvt_f64_f32(vld1_f32(to)), vld1_f32(from), from_left, from_right)));
}

/* cvttps2pi, packssdw: what does not fit an int32, and NaN, becomes -32768 */
static inline int16x4_t pcm(float32x4_t x)
{
    const uint32x4_t fits = vcltq_f32(x, vdupq_n_f32(2147483648.0f));
    return vqmovn_s32(vbslq_s32(fits, vcvtq_s32_f32(x), vdupq_n_s32(INT32_MIN)));
}

void sub_0A081230(void)             /* cdecl (output, input, frames, output step, input step, scale); keeps every register */
{
    const uint32_t a = g_esp + 4, to = MEM32(a), from = MEM32(a + 4), n = MEM32(a + 8), out_step = MEM32(a + 12), in_step = MEM32(a + 16);
    if (!cryo_native_on(0x0A081230u) || n > 0x100000u || out_step - 1 > 15 || in_step - 1 > 15 ||
        overlap(to, 2ull * n * out_step, from, 4ull * n * in_step)) { sub_0A081230__lifted(); return; }
    int16_t *out = (int16_t *)ADDR(to);
    const float *in = (const float *)ADDR(from);
    const float32x4_t scale = vdupq_n_f32(F32(a + 20));
    const size_t i = in_step, o = out_step;
    uint32_t left = n;
    for (; left >= 4; left -= 4, in += 4 * i, out += 4 * o) {
        float32x4_t x = vld1q_dup_f32(in);
        x = vld1q_lane_f32(in + i, x, 1); x = vld1q_lane_f32(in + 2 * i, x, 2); x = vld1q_lane_f32(in + 3 * i, x, 3);
        const int16x4_t v = pcm(vmulq_f32(x, scale));
        vst1_lane_s16(out, v, 0); vst1_lane_s16(out + o, v, 1); vst1_lane_s16(out + 2 * o, v, 2); vst1_lane_s16(out + 3 * o, v, 3);
    }
    for (; left; --left, in += i, out += o) vst1_lane_s16(out, pcm(vmulq_f32(vdupq_n_f32(*in), scale)), 0);
    g_esp += 4;
}
