/* Native mixer leaves of fmodex: sub_0A02352E (adds an input block to an output block through its level matrix) for stereo to
 * stereo, sub_0A080CA0 and sub_0A080D5C (mono and stereo with two plain gains), sub_0A081230 (float to PCM16, one channel),
 * and sub_0A081430 (mono PCM16 resampling). They run under the machine, so every game thread waits for them.
 *
 * Roundings as in the original: the x87 loops add exact products to a double and store a float, which is a fused double
 * multiply-add; the SSE loop rounds product and sum to float. Not kept: dead stack, xmm and mm registers, flags, ecx, edx and
 * NaN payloads. Overlapping blocks and every other channel layout run the lifted body. */
#include "native_rt.h"
#include <arm_neon.h>
#include <math.h>

extern void sub_0A02352E__lifted(void);
extern void sub_0A080CA0__lifted(void);
extern void sub_0A080D5C__lifted(void);
extern void sub_0A081230__lifted(void);
extern void sub_0A081430__lifted(void);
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

/* Mono to stereo, cdecl (input, output, frames, left, right). Like the
 * SSE pairs at 0A080CE3, round each product before adding it. */
void sub_0A080CA0(void)
{
    const uint32_t a = g_esp + 4, in = MEM32(a), out = MEM32(a + 4), frames = MEM32(a + 8);
    if (!cryo_native_on(0x0A080CA0u) || frames > 0x100000u || overlap(in, 4ull * frames, out, 8ull * frames)) {
        sub_0A080CA0__lifted(); return;
    }
    const float *src = (const float *)ADDR(in);
    float *dst = (float *)ADDR(out);
    const float left = F32(a + 12), right = F32(a + 16);
    uint32_t n = frames;
    for (; n >= 4; n -= 4, src += 4, dst += 8) {
        const float32x4_t x = vld1q_f32(src);
        float32x4x2_t y = vld2q_f32(dst);
        y.val[0] = vaddq_f32(y.val[0], vmulq_n_f32(x, left));
        y.val[1] = vaddq_f32(y.val[1], vmulq_n_f32(x, right));
        vst2q_f32(dst, y);
    }
    for (; n; --n, ++src, dst += 2) {
        dst[0] += *src * left;
        dst[1] += *src * right;
    }
    g_esp += 4;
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

/* A pair can be only two-byte aligned. Read exactly the two samples used. */
static inline uint32_t pcm16_pair(const int16_t *src, uint64_t p)
{
    uint32_t pair;
    __builtin_memcpy(&pair, src + (p >> 32), sizeof pair);
    return pair;
}

/* Mono linear resampler, cdecl (output, frames, PCM16, position*, step*).
 * FMOD's 32.32 position advances once per sample. As in the original SSE,
 * discard the bottom fraction bit before converting it to float. The exact
 * power-of-two scales at A081400/10 fold into NEON's fixed-point converts.
 * Keep the two products and the sum separately rounded (-ffp-contract=off). */
void sub_0A081430(void)
{
    const uint32_t a = g_esp + 4, out = MEM32(a), frames = MEM32(a + 4), pos = MEM32(a + 12);
    uint64_t start, step;
    __builtin_memcpy(&start, (const void *)ADDR(pos), sizeof start);
    __builtin_memcpy(&step, (const void *)ADDR(MEM32(a + 16)), sizeof step);
    const uint32_t base = (MEM32(a + 8) & ~1u) + 2u * (uint32_t)(start >> 32);
    /* Bound the last two-sample read. Leave reverse strides, wrapped ranges
     * and in-place conversions to the lifted routine. */
    const uint64_t bytes = 4 + 2 * ((step >> 32) + 1) * frames;
    if (!cryo_native_on(0x0A081430u) || frames > 0x100000u || (step >> 63) || (out & 3u) ||
        base + bytes > UINT32_MAX || out + 4ull * frames > UINT32_MAX || overlap(base, bytes, out, 4ull * frames)) {
        sub_0A081430__lifted(); return;
    }
    const int16_t *src = (const int16_t *)ADDR(base);
    uint64_t p = (uint32_t)start;
    const uint32_t delta = (uint32_t)step;
    uint32x4_t phase = vaddq_u32(vdupq_n_u32((uint32_t)p), (uint32x4_t){ 0, delta, 2u * delta, 3u * delta });
    float *dst = (float *)ADDR(out);
    uint32_t left = frames;
    for (; left >= 4; left -= 4, dst += 4) {
        uint32x4_t pairs;
        for (unsigned i = 0; i < 4; ++i, p += step)
            pairs[i] = pcm16_pair(src, p);
        const int32x4_t samples = vreinterpretq_s32_u32(pairs);
        const float32x4_t first = vcvtq_n_f32_s32(vshlq_n_s32(samples, 16), 31);
        const float32x4_t second = vcvtq_n_f32_s32(vshrq_n_s32(samples, 16), 15);
        const float32x4_t t = vcvtq_n_f32_u32(vshrq_n_u32(phase, 1), 31);
        phase = vaddq_u32(phase, vdupq_n_u32(4u * delta));
        vst1q_f32(dst, vaddq_f32(vmulq_f32(first, vsubq_f32(vdupq_n_f32(1.f), t)), vmulq_f32(second, t)));
    }
    for (; left; --left, p += step) {
        const uint32_t pair = pcm16_pair(src, p);
        const float t = (float)((uint32_t)p >> 1) * 0x1p-31f;
        *dst++ = ((int16_t)pair * 0x1p-15f) * (1.f - t) + ((int16_t)(pair >> 16) * 0x1p-15f) * t;
    }
    start += step * frames;
    __builtin_memcpy((void *)ADDR(pos), &start, sizeof start);
    g_esp += 4;
}
