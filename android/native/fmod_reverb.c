/* Native sub_0A020CE9 (fmodex): one block of FMOD's reverb, for the state it is in nearly all the time: no parameter was
 * changed since the previous block, stereo, both channels wet, eight delay lines. A block that moves a parameter runs the
 * lifted body with its translated loop (android/host/cryo_fmod_revfull.inc).
 *
 * The delay line positions, filter memories and coefficients stay in locals, and the loop is cut where a position wraps, so
 * that no access needs a mask. Every float and double rounding of the original is kept: sums and products are double, stored
 * values are float. A fused operation is only used where the product is exact, that is where both factors were floats
 * (24 + 24 bits fit in 53). The first steps, a tiny offset and the mono sum, are one addition per float: there a float addition
 * rounds to the same value as a double one stored as float.
 * Not kept: the dead frame of the function, eax, ecx, edx, flags (the only caller sets eax) and NaN payloads. The buffers of the
 * object are taken as separate allocations, as FMOD makes them. */
#include "native_rt.h"
#include <arm_neon.h>

extern void sub_0A020CE9__lifted(void);
void void_machine_unlocked_begin(void);
void void_machine_unlocked_end(void);

#define F32(p) (*(float *)ADDR(p))
#define FRAMES_UNLOCKED 256u            /* as in cryo_fmod_mix.c: a block of this size runs without the machine */
#define LINES 46
enum { L_MAIN, L_DIRECT, L_TAP, L_AP_IN = L_TAP + 8, L_AP_OUT = L_AP_IN + 2, L_EARLY = L_AP_OUT + 2, L_EARLY_TAP,
       L_READ = L_EARLY_TAP + 7, L_WRITE = L_READ + 8, L_OUT = L_WRITE + 8 };
_Static_assert(L_OUT + 8 == LINES, "reverb positions");
#ifdef REVERB_COUNT                     /* tests/test_native_fmod_reverb.py */
int reverb_fast_blocks;
#endif

static inline float32x4_t four(float *const *p, intptr_t t)
{
    float32x4_t v = vld1q_dup_f32(p[0] + t);
    v = vld1q_lane_f32(p[1] + t, v, 1); v = vld1q_lane_f32(p[2] + t, v, 2); return vld1q_lane_f32(p[3] + t, v, 3);
}
static inline float32x4_t narrow(float64x2_t a, float64x2_t b) { return vcvt_high_f32_f64(vcvt_f32_f64(a), b); }
static inline float64x2_t widen(float32x4_t v) { return vcvt_f64_f32(vget_low_f32(v)); }

static int overlap(uint32_t a, uint32_t na, uint32_t b, uint32_t nb) { return a < b + nb && b < a + na; }

/* nothing moves: each parameter equals the one of the previous block */
static int settled(uint32_t s)
{
    int same = F32(s + 12) == F32(s + 28) && F32(s + 632) == F32(s + 648) && F32(s + 652) == F32(s + 688) && F32(s + 656) == F32(s + 672) && F32(s + 692) == F32(s + 708);
    for (uint32_t k = 0; k < 9; ++k) same &= MEM32(s + 1124 + 4 * k) == MEM32(s + 1160 + 4 * k);
    for (uint32_t k = 0; k < 32; k += 4) same &= MEM32(s + 784 + k) == MEM32(s + 816 + k) && F32(s + 504 + k) == F32(s + 568 + k) && F32(s + 72 + k) == F32(s + 208 + k);
    return same;
}

static int reverb(uint32_t s, uint32_t in, uint32_t out, uint32_t frames, float level)
{
    const uint32_t mono = MEM32(s + 4);
    if (MEM32(s + 716) != 8 || !frames || frames > 0x10000u || !settled(s)) return 0;
    if (MEM32(s + 500) - s - 240u > 16u || MEM32(s + 496) - s - 400u > 16u) return 0;   /* the two scratch areas of the object */
    if ((in != out && overlap(in, frames * 8, out, frames * 8)) || overlap(mono, frames * 4, out, frames * 8)) return 0;
    if (MEM32(s + 1212) & (MEM32(s + 1212) + 1)) return 0;
    for (uint32_t k = 0; k < 32; k += 4) if (MEM32(s + 920 + k) & (MEM32(s + 920 + k) + 1)) return 0;
    if (MEM32(s + 1356) & (MEM32(s + 1356) + 1) || MEM32(s + 1424) & (MEM32(s + 1424) + 1) || MEM32(s + 1428) & (MEM32(s + 1428) + 1)) return 0;

    /* what the original derives from the parameters at the start of a block */
    for (uint32_t k = 0; k < 9; ++k) { MEM8(s + 1196 + k) = 0; MEM32(s + 1220 + 4 * k) = MEM32(s + 1212) & (MEM32(s + 1216) + MEM32(s + 1124 + 4 * k) - 1); }
    for (uint32_t i = 0; i < 8; ++i) {
        const uint32_t k = 4 * i, size = MEM32(s + 920 + k), at = MEM32(s + 952 + k), back = MEM32(s + 504 + k), gain = MEM32(s + 72 + k);
        MEM32(s + 984 + k) = size & (at + MEM32(s + 784 + k) - 1);
        MEM32(s + 1048 + k) = size & (at + MEM32(s + 848 + k) - 1);
        MEM8(s + 912 + i) = 0; MEM8(s + 104 + i) = 0;
        MEM32(s + 536 + k) = back; MEM32(s + 600 + k) = back;
        MEM32(s + 112 + k) = gain; F32(s + 144 + k) = (float)(1.0 - F32(s + 72 + k));
    }
    MEM8(s + 660) = MEM8(s + 676) = MEM8(s + 16) = MEM8(s + 636) = MEM8(s + 696) = 0;
    MEM32(s + 664) = MEM32(s + 656); MEM32(s + 680) = MEM32(s + 652); MEM32(s + 20) = MEM32(s + 12); MEM32(s + 640) = MEM32(s + 632); MEM32(s + 700) = MEM32(s + 692);

    float *line[LINES];
    uint32_t at[LINES], mask[LINES], where[LINES];
#define LINE(k, buffer, size, position) (line[k] = (float *)ADDR(MEM32(s + (buffer))), mask[k] = MEM32(s + (size)), where[k] = s + (position))
    LINE(L_MAIN, 1080, 1212, 1216); LINE(L_DIRECT, 1080, 1212, 1220); LINE(L_EARLY, 1292, 1356, 1360);
    for (uint32_t i = 0; i < 2; ++i) { LINE(L_AP_IN + i, 1392 + 4 * i, 1424 + 4 * i, 1432 + 4 * i); LINE(L_AP_OUT + i, 1392 + 4 * i, 1424 + 4 * i, 1440 + 4 * i); }
    for (uint32_t i = 0; i < 7; ++i) LINE(L_EARLY_TAP + i, 1292, 1356, 1364 + 4 * i);
    for (uint32_t i = 0; i < 8; ++i) {
        LINE(L_TAP + i, 1080, 1212, 1224 + 4 * i);
        LINE(L_READ + i, 720 + 4 * i, 920 + 4 * i, 984 + 4 * i);
        LINE(L_WRITE + i, 720 + 4 * i, 920 + 4 * i, 952 + 4 * i);
        LINE(L_OUT + i, 720 + 4 * i, 920 + 4 * i, 1048 + 4 * i);
    }
#undef LINE
    for (int k = 0; k < LINES; ++k) at[k] = ((MEM32(where[k]) - 1) & mask[k]) + 1;       /* 1 .. size: one above the next access */

    const float *coefficient = (const float *)ADDR(s);
    const double damp = coefficient[20 / 4], keep = 1.0 - damp, spread = coefficient[640 / 4], decay = coefficient[700 / 4],
                 direct = coefficient[680 / 4], tap = coefficient[664 / 4], pass = coefficient[712 / 4],
                 a40 = coefficient[40 / 4], a44 = coefficient[44 / 4], a48 = coefficient[48 / 4], a52 = coefficient[52 / 4], a56 = coefficient[56 / 4];
    const float filter = coefficient[60 / 4];
    float f32_ = coefficient[32 / 4], f36_ = coefficient[36 / 4], f64_ = coefficient[64 / 4], f68_ = coefficient[68 / 4];
    float *memory = (float *)ADDR(MEM32(s + 496)), *mixed = (float *)ADDR(MEM32(s + 500));
    float32x4_t low = vld1q_f32(memory), high = vld1q_f32(memory + 4), m0 = low, m1 = low, m2 = low, m3 = low, m4 = low, m5 = low;
    const float32x4_t back0 = vld1q_f32(coefficient + 536 / 4), back1 = vld1q_f32(coefficient + 552 / 4),
                      gain0 = vld1q_f32(coefficient + 112 / 4), gain1 = vld1q_f32(coefficient + 128 / 4),
                      hold0 = vld1q_f32(coefficient + 144 / 4), hold1 = vld1q_f32(coefficient + 160 / 4);
    const float64x2_t b0 = widen(back0), b1 = vcvt_high_f64_f32(back0), b2 = widen(back1), b3 = vcvt_high_f64_f32(back1),
                      g0 = widen(gain0), g1 = vcvt_high_f64_f32(gain0), g2 = widen(gain1), g3 = vcvt_high_f64_f32(gain1),
                      h0 = widen(hold0), h1 = vcvt_high_f64_f32(hold0), h2 = widen(hold1), h3 = vcvt_high_f64_f32(hold1);
    const float64x2_t turn = vcombine_f64(vdup_n_f64(spread), vdup_n_f64(-spread));
    const float *source = (const float *)ADDR(mono), *dry = (const float *)ADDR(in);
    float *wet = (float *)ADDR(out);
    const int biquad_on = filter != 0.0f, dry_on = level != 0.0f;                       /* fcomp + jp: a NaN counts as different */

    if (frames >= FRAMES_UNLOCKED) void_machine_unlocked_begin();
    {   /* even frames + 1e-15, odd ones - 1e-15 against denormals; mono sum, from +0 */
        const float tiny = F32(0x0A0931D8u);
        const float32x4_t zero = vdupq_n_f32(0.0f), dither = { tiny, tiny, -tiny, -tiny };
        const float *from = dry;
        float *to = wet, *sum = (float *)ADDR(mono);
        uint32_t n = frames;
        for (; n >= 4; n -= 4, from += 8, to += 8, sum += 4) {
            const float32x4_t a = vaddq_f32(vld1q_f32(from), dither), b = vaddq_f32(vld1q_f32(from + 4), dither);
            vst1q_f32(to, a); vst1q_f32(to + 4, b);
            vst1q_f32(sum, vaddq_f32(vaddq_f32(zero, vuzp1q_f32(a, b)), vuzp2q_f32(a, b)));
        }
        for (uint32_t k = 0; k < n; ++k, from += 2, to += 2) {
            const float add = k & 1 ? -tiny : tiny, left = from[0] + add, right = from[1] + add;
            to[0] = left; to[1] = right; sum[k] = 0.0f + left + right;
        }
    }
    for (uint32_t done = 0; done < frames; ) {
        uint32_t run = frames - done;
        float *p[LINES];
        for (int k = 0; k < LINES; ++k) { if (!at[k]) at[k] = mask[k] + 1; if (at[k] < run) run = at[k]; p[k] = line[k] + at[k] - 1; }
        for (int k = 0; k < LINES; ++k) at[k] -= run;
        done += run;
        for (intptr_t t = 0, end = -(intptr_t)run; t > end; --t) {
            /* input filter, main delay */
            double x = __builtin_fma(damp, (double)*source++, keep * f32_);
            f32_ = (float)x;
            x = x * damp + keep * f36_;
            f36_ = (float)x;
            if (biquad_on) {
                double y = x * a40 + f64_, u = f36_;
                f64_ = (float)(__builtin_fma(u, a44, y * a52) + f68_);
                f68_ = (float)__builtin_fma(u, a48, y * a56);
                x = y;
            }
            p[L_MAIN][t] = (float)x;
            double v = direct * p[L_DIRECT][t];
            /* two all-pass filters, early reflections */
            double w = p[L_AP_OUT][t] - v * pass;
            p[L_AP_IN][t] = (float)(w * pass + v);
            v = (float)w;
            w = p[L_AP_OUT + 1][t] - v * pass;
            p[L_AP_IN + 1][t] = (float)(w * pass + v);
            const float early = (float)w;
            p[L_EARLY][t] = early;
            float32x4_t e0 = vdupq_n_f32(early);
            e0 = vld1q_lane_f32(p[L_EARLY_TAP] + t, e0, 1); e0 = vld1q_lane_f32(p[L_EARLY_TAP + 1] + t, e0, 2); e0 = vld1q_lane_f32(p[L_EARLY_TAP + 2] + t, e0, 3);
            const float32x4_t e1 = four(p + L_EARLY_TAP + 3, t);
            /* delay lines: feedback and damping */
            const float32x4_t tap0 = four(p + L_TAP, t), tap1 = four(p + L_TAP + 4, t), old0 = four(p + L_READ, t), old1 = four(p + L_READ + 4, t);
#define PAIR(to_double, tap_, old_, back_, gain_, hold_, memory_) \
            vfmaq_f64(vmulq_f64(vmulq_n_f64(vfmaq_f64(vmulq_n_f64(to_double(tap_), tap), to_double(old_), back_), decay), gain_), hold_, to_double(memory_))
            low = narrow(PAIR(widen, tap0, old0, b0, g0, h0, low), PAIR(vcvt_high_f64_f32, tap0, old0, b1, g1, h1, low));
            high = narrow(PAIR(widen, tap1, old1, b2, g2, h2, high), PAIR(vcvt_high_f64_f32, tap1, old1, b3, g3, h3, high));
#undef PAIR
            /* 8 x 8 mixing matrix in three steps */
            float64x2_t q0 = widen(low), q1 = vcvt_high_f64_f32(low), q2 = widen(high), q3 = vcvt_high_f64_f32(high);
            m0 = narrow(vfmaq_f64(q0, vextq_f64(q0, q0, 1), turn), vfmaq_f64(q1, vextq_f64(q1, q1, 1), turn));
            m1 = narrow(vfmaq_f64(q2, vextq_f64(q2, q2, 1), turn), vfmaq_f64(q3, vextq_f64(q3, q3, 1), turn));
            q0 = widen(m0); q1 = vcvt_high_f64_f32(m0); q2 = widen(m1); q3 = vcvt_high_f64_f32(m1);
            m2 = narrow(vfmaq_n_f64(q0, q1, spread), vfmsq_n_f64(q1, q0, spread));
            m3 = narrow(vfmaq_n_f64(q2, q3, spread), vfmsq_n_f64(q3, q2, spread));
            q0 = widen(m2); q1 = vcvt_high_f64_f32(m2); q2 = widen(m3); q3 = vcvt_high_f64_f32(m3);
            m4 = narrow(vfmaq_n_f64(q0, q2, spread), vfmaq_n_f64(q1, q3, spread));
            m5 = narrow(vfmsq_n_f64(q2, q0, spread), vfmsq_n_f64(q3, q1, spread));
            vst1q_lane_f32(p[L_WRITE] + t, m4, 1); vst1q_lane_f32(p[L_WRITE + 1] + t, m4, 2); vst1q_lane_f32(p[L_WRITE + 2] + t, m4, 3); vst1q_lane_f32(p[L_WRITE + 3] + t, m5, 0);
            vst1q_lane_f32(p[L_WRITE + 4] + t, m5, 1); vst1q_lane_f32(p[L_WRITE + 5] + t, m5, 2); vst1q_lane_f32(p[L_WRITE + 6] + t, m5, 3); vst1q_lane_f32(p[L_WRITE + 7] + t, m4, 0);
            /* output: even lines left, odd lines right */
            const float32x4_t o0 = four(p + L_OUT, t), o1 = four(p + L_OUT + 4, t);
            const float64x2_t zero = vdupq_n_f64(0.0);
            float64x2_t late = vaddq_f64(vaddq_f64(vaddq_f64(vaddq_f64(zero, widen(o0)), vcvt_high_f64_f32(o0)), widen(o1)), vcvt_high_f64_f32(o1));
            float64x2_t first = vaddq_f64(vaddq_f64(vaddq_f64(vaddq_f64(zero, widen(e0)), vcvt_high_f64_f32(e0)), widen(e1)), vcvt_high_f64_f32(e1));
            if (dry_on) first = vfmaq_n_f64(first, vcvt_f64_f32(vld1_f32(dry)), level);
            vst1_f32(wet, vcvt_f32_f64(vaddq_f64(first, late)));
            dry += 2; wet += 2;
        }
    }
    if (frames >= FRAMES_UNLOCKED) void_machine_unlocked_end();

    for (int k = 0; k < LINES; ++k) MEM32(where[k]) = at[k];
    float *state = (float *)ADDR(s);
    state[32 / 4] = f32_; state[36 / 4] = f36_;
    if (biquad_on) { state[64 / 4] = f64_; state[68 / 4] = f68_; }
    vst1q_f32(memory, low); vst1q_f32(memory + 4, high);
    vst1q_f32(mixed, m0); vst1q_f32(mixed + 4, m1); vst1q_f32(mixed + 8, m2); vst1q_f32(mixed + 12, m3); vst1q_f32(mixed + 16, m4); vst1q_f32(mixed + 20, m5);
#ifdef REVERB_COUNT
    ++reverb_fast_blocks;
#endif
    return 1;
}

/* thiscall (in, out, channels, frames, unused, dry level, channel mask), ret 1Ch */
void sub_0A020CE9(void)
{
    const uint32_t a = g_esp + 4;
    if (cryo_native_on(0x0A020CE9u) && g_fp_top == 0 && MEM32(a + 8) == 2 && (MEM32(a + 24) & 3) == 3 &&
        reverb(g_ecx, MEM32(a), MEM32(a + 4), MEM32(a + 12), F32(a + 20))) { g_esp += 32; return; }
    sub_0A020CE9__lifted();
}
