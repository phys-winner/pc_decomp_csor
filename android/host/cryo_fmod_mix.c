/* Native MPEG synthesis window, sub_0A04E656 (FMOD Ex 4.18).
 * The lifted body has no calls: four arguments, the window table pointer at
 * 0A0F5D30, scale at 0A0931F8 and the current x87 rounding word are its only
 * inputs. It writes 32 strided PCM16 samples. Keep double intermediates,
 * each explicit float store, and the original summation order; no fast math.
 * CRYO_FMOD_NATIVE=0 selects
 * the original. CRYO_FMOD_VERIFY=1 compares 4096 real input blocks against
 * the original, retaining the original's output and registers on those calls.
 */
#include "host.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "cryo_fmod_reverb.inc"

/* Stereo frames. Dependent double chain is ~8 ops/channel; A76 FADD latency
 * ~4 cycles at 2 GHz is ~8 us for 256 frames. Uncontended begin/end is two
 * pthread_mutex round-trips (~0.3 us), under 5% of that kernel. */
#define FMOD_UNLOCK_FRAMES 256u

static float read_float(uint32_t at);
extern int void_cryo_fmod_mp3_synth(const float *a, uint32_t phase, const float *w, float scale, uint16_t cw, int16_t out[32]);

extern void sub_0A04E656(void);
extern void sub_0A04DC08(void);
static int mode = -1, verify;
static unsigned checked, mismatches, max_diff;
static __thread int checking;

static void native_config(void)
{
    if (mode >= 0) return;
    const char *env = getenv("CRYO_FMOD_NATIVE");
    mode = !(env && !strcmp(env, "0"));
    env = getenv("CRYO_FMOD_VERIFY");
    verify = env && !strcmp(env, "1");
    void_log("[fmod-native] synthesis/DCT=%d verify=%d", mode, verify);
}

/* Reverb's eight-way butterfly, 0A0214C9..0A021689: no branches, calls,
 * globals, or object writes. Inputs are eight floats plus one double gain;
 * output is 24 floats in a separate scratch buffer. This is the repeated
 * inner kernel of the producer's hottest function, sub_0A020CE9. */
static __thread float butterfly_expected[24];
static __thread uint32_t butterfly_pending;
static unsigned butterfly_checked;

int void_cryo_fmod_butterfly(uint32_t state)
{
    native_config();
    if (!mode) return 0;
    uint32_t input = MEM32(state + 0x1F0u), output = MEM32(state + 0x1F4u);
    /* Preserve the original for unusual overlapping buffers. */
    if ((uint64_t)input < (uint64_t)output + 96u && (uint64_t)output < (uint64_t)input + 32u) return 0;
    float result[24];
    const float *in = (const float *)GPTR(input);
    double gain = g_st[1];
    for (unsigned i = 0; i < 8; i += 2) {
        result[i] = (float)(gain * (double)in[i + 1] + (double)in[i]);
        result[i + 1] = (float)((double)in[i + 1] - gain * (double)in[i]);
    }
    for (unsigned i = 0; i < 8; i += 4) {
        result[8 + i] = (float)(gain * (double)result[i + 2] + (double)result[i]);
        result[9 + i] = (float)(gain * (double)result[i + 3] + (double)result[i + 1]);
        result[10 + i] = (float)((double)result[i + 2] - gain * (double)result[i]);
        result[11 + i] = (float)((double)result[i + 3] - gain * (double)result[i + 1]);
    }
    for (unsigned i = 0; i < 4; ++i) {
        result[16 + i] = (float)(gain * (double)result[12 + i] + (double)result[8 + i]);
        result[20 + i] = (float)((double)result[12 + i] - gain * (double)result[8 + i]);
    }
    if (verify && butterfly_checked < 4096) {
        memcpy(butterfly_expected, result, sizeof result);
        butterfly_pending = output;
        return 0;
    }
    memcpy(GPTR(output), result, sizeof result);
    /* The original drops its top operand, then consumes the gain below it. */
    fp_pop(); fp_pop();
    g_eax = output;
    return 1;
}

void void_cryo_fmod_butterfly_check(void)
{
    if (!butterfly_pending) return;
    if (memcmp(butterfly_expected, GPTR(butterfly_pending), sizeof butterfly_expected))
        void_fatal("native FMOD reverb butterfly differs from guest");
    butterfly_pending = 0;
    ++butterfly_checked;
    if (!(butterfly_checked & (butterfly_checked - 1)))
        void_log("[fmod-native] butterfly checked=%u byte_exact=1", butterfly_checked);
}

#include "cryo_fmod_simd.inc"

/* Stereo biquad, 0A029861..0A029987. Coefficient updates, channel-mask
 * handling and all other channel layouts stay in the original function.
 * These arguments fully describe the loop, including its denormal bias.
 * The two channels deliberately use different addition orders, as x86 did. */
static void biquad(uint32_t state, uint32_t input, uint32_t output, uint32_t frames, uint32_t bias_at)
{
    float *dst = (float *)GPTR(output);
    const float *src = (const float *)GPTR(input);
    float x1[2], x2[2], y1[2], y2[2];
    for (unsigned c = 0; c < 2; ++c) {
        x1[c] = read_float(state + 0x128 + c * 4);
        x2[c] = read_float(state + 0x168 + c * 4);
        y1[c] = read_float(state + 0x1A8 + c * 4);
        y2[c] = read_float(state + 0x1E8 + c * 4);
    }
    double inv = 1.0 / (double)read_float(state + 0x228);
    double a1 = read_float(state + 0x22C), a2 = read_float(state + 0x230);
    double b0 = read_float(state + 0x234), b1 = read_float(state + 0x238), b2 = read_float(state + 0x23C);
    float bias = read_float(bias_at);
    int unlock = frames >= FMOD_UNLOCK_FRAMES;
    if (unlock) void_machine_unlocked_begin();
    uint32_t i = 0;
#if defined(__aarch64__)
    if (fmod_simd()) {
        float history[4][2] = { { x1[0], x1[1] }, { x2[0], x2[1] }, { y1[0], y1[1] }, { y2[0], y2[1] } };
        bias = biquad_simd(src, dst, frames, history, inv, (const double[2]){ a1, a2 }, (const double[3]){ b0, b1, b2 }, bias);
        for (unsigned c = 0; c < 2; ++c) { x1[c] = history[0][c]; x2[c] = history[1][c]; y1[c] = history[2][c]; y2[c] = history[3][c]; }
        i = frames;
    }
#endif
    for (; i < frames; ++i) {
        double l = (double)bias + (double)src[2 * i];
        double r = (double)bias + (double)src[2 * i + 1];
        double left = l * b0;
        left += b1 * (double)x1[0];
        left += (double)x2[0] * b2;
        left -= (double)y1[0] * a1;
        left -= (double)y2[0] * a2;
        double right = r * b0;
        right += (double)x2[1] * b2;
        right += b1 * (double)x1[1];
        right -= a1 * (double)y1[1];
        right -= (double)y2[1] * a2;
        float yl = (float)(left * inv), yr = (float)(right * inv);
        for (unsigned c = 0; c < 2; ++c) { x2[c] = x1[c]; y2[c] = y1[c]; }
        x1[0] = (float)l; x1[1] = (float)r;
        y1[0] = yl; y1[1] = yr;
        dst[2 * i] = yl; dst[2 * i + 1] = yr;
        bias = -bias;
    }
    for (unsigned c = 0; c < 2; ++c) {
        memcpy(GPTR(state + 0x128 + c * 4), &x1[c], 4);
        memcpy(GPTR(state + 0x168 + c * 4), &x2[c], 4);
        memcpy(GPTR(state + 0x1A8 + c * 4), &y1[c], 4);
        memcpy(GPTR(state + 0x1E8 + c * 4), &y2[c], 4);
    }
    memcpy(GPTR(bias_at), &bias, 4);
    if (unlock) void_machine_unlocked_end();
}

static __thread struct {
    uint32_t state, output, frames, bias;
    unsigned char history[224];
    float pcm[8192];
} biquad_expected;
static unsigned biquad_checked;

int void_cryo_fmod_biquad(uint32_t state, uint32_t input, uint32_t output, uint32_t frames)
{
    native_config();
    if (!mode || !frames || frames > 4096) return 0;
    uint64_t bytes = (uint64_t)frames * 8;
    if (input != output && (uint64_t)input < (uint64_t)output + bytes && (uint64_t)output < (uint64_t)input + bytes) return 0;
    if (verify && biquad_checked < 128) {
        unsigned char history[224];
        float before[8192];
        uint32_t bias = MEM32(0x0A0A1708u);
        memcpy(history, GPTR(state + 0x128), sizeof history);
        memcpy(before, GPTR(output), (size_t)bytes);
        biquad(state, input, output, frames, 0x0A0A1708u);
        memcpy(biquad_expected.pcm, GPTR(output), (size_t)bytes);
        memcpy(biquad_expected.history, GPTR(state + 0x128), sizeof history);
        biquad_expected.bias = MEM32(0x0A0A1708u);
        memcpy(GPTR(output), before, (size_t)bytes);
        memcpy(GPTR(state + 0x128), history, sizeof history);
        MEM32(0x0A0A1708u) = bias;
        biquad_expected.state = state; biquad_expected.output = output; biquad_expected.frames = frames;
        return 0;
    }
    biquad(state, input, output, frames, 0x0A0A1708u);
    return 1;
}

void void_cryo_fmod_biquad_check(void)
{
    if (!biquad_expected.frames) return;
    if (memcmp(biquad_expected.pcm, GPTR(biquad_expected.output), biquad_expected.frames * 8u) ||
        memcmp(biquad_expected.history, GPTR(biquad_expected.state + 0x128), sizeof biquad_expected.history) ||
        biquad_expected.bias != MEM32(0x0A0A1708u))
        void_fatal("native FMOD biquad differs from guest");
    biquad_expected.frames = 0;
    ++biquad_checked;
    if (!(biquad_checked & (biquad_checked - 1)))
        void_log("[fmod-native] biquad checked=%u byte_exact=1", biquad_checked);
}

/* Cascaded stereo one-pole filter, 0A02D044..0A02D128. The left
 * first-stage accumulator stays double between frames in x87; all three
 * other histories round to float each frame. Retain that asymmetry. */
static void lowpass(uint32_t state, uint32_t input, uint32_t output, uint32_t frames, uint32_t bias_at)
{
    const float *src = (const float *)GPTR(input);
    float *dst = (float *)GPTR(output);
    double first_l = read_float(state + 0x120);
    float second_l = read_float(state + 0x124), first_r = read_float(state + 0x128), second_r = read_float(state + 0x12C);
    double c = read_float(state + 0x1A0), d = read_float(state + 0x1A4);
    float bias = read_float(bias_at);
    int unlock = frames >= FMOD_UNLOCK_FRAMES;
    if (unlock) void_machine_unlocked_begin();
    uint32_t i = 0;
#if defined(__aarch64__)
    if (fmod_simd()) {
        float ends[4] = { (float)first_l, second_l, first_r, second_r };
        bias = lowpass_simd(src, dst, frames, ends, c, d, bias);
        first_l = ends[0]; second_l = ends[1]; first_r = ends[2]; second_r = ends[3];
        i = frames;
    }
#endif
    for (; i < frames; ++i) {
        double l = ((double)bias + (double)src[i * 2]) * c;
        l += first_l * d;
        double r = ((double)bias + (double)src[i * 2 + 1]) * c;
        r += (double)first_r * d;
        float stored_l = (float)l, stored_r = (float)r;
        double yl = (double)second_l * d;
        yl += (double)stored_l * c;
        double yr = (double)second_r * d;
        yr += (double)stored_r * c;
        first_l = l; first_r = stored_r;
        second_l = (float)yl; second_r = (float)yr;
        dst[i * 2] = second_l; dst[i * 2 + 1] = second_r;
        bias = -bias;
    }
    float history[4] = { (float)first_l, second_l, first_r, second_r };
    memcpy(GPTR(state + 0x120), history, sizeof history);
    memcpy(GPTR(bias_at), &bias, 4);
    if (unlock) void_machine_unlocked_end();
}

static __thread struct {
    uint32_t state, output, frames, bias;
    unsigned char history[16];
    float pcm[8192];
} lowpass_expected;
static unsigned lowpass_checked;

int void_cryo_fmod_lowpass(uint32_t state, uint32_t input, uint32_t output, uint32_t frames)
{
    native_config();
    if (!mode || !frames || frames > 4096) return 0;
    uint64_t bytes = (uint64_t)frames * 8;
    if (input != output && (uint64_t)input < (uint64_t)output + bytes && (uint64_t)output < (uint64_t)input + bytes) return 0;
    if (verify && lowpass_checked < 128) {
        unsigned char history[16];
        float before[8192];
        uint32_t bias = MEM32(0x0A0A1DCCu);
        memcpy(history, GPTR(state + 0x120), sizeof history);
        memcpy(before, GPTR(output), (size_t)bytes);
        lowpass(state, input, output, frames, 0x0A0A1DCCu);
        memcpy(lowpass_expected.pcm, GPTR(output), (size_t)bytes);
        memcpy(lowpass_expected.history, GPTR(state + 0x120), sizeof history);
        lowpass_expected.bias = MEM32(0x0A0A1DCCu);
        memcpy(GPTR(output), before, (size_t)bytes);
        memcpy(GPTR(state + 0x120), history, sizeof history);
        MEM32(0x0A0A1DCCu) = bias;
        lowpass_expected.state = state; lowpass_expected.output = output; lowpass_expected.frames = frames;
        return 0;
    }
    lowpass(state, input, output, frames, 0x0A0A1DCCu);
    return 1;
}

void void_cryo_fmod_lowpass_check(void)
{
    if (!lowpass_expected.frames) return;
    if (memcmp(lowpass_expected.pcm, GPTR(lowpass_expected.output), lowpass_expected.frames * 8u) ||
        memcmp(lowpass_expected.history, GPTR(lowpass_expected.state + 0x120), sizeof lowpass_expected.history) ||
        lowpass_expected.bias != MEM32(0x0A0A1DCCu))
        void_fatal("native FMOD lowpass differs from guest");
    lowpass_expected.frames = 0;
    ++lowpass_checked;
    if (!(lowpass_checked & (lowpass_checked - 1)))
        void_log("[fmod-native] lowpass checked=%u byte_exact=1", lowpass_checked);
}

/* 0A04DC08 is a straight-line, call-free DCT. Its three buffer arguments
 * and five coefficient-table pointers at 0A0A4A10..20 are the only memory
 * inputs. The generator proves no incoming x87 operands and zero net stack depth and
 * keeps its stack spills as native float temporaries. */
#include "cryo_fmod_dct.inc"

int void_cryo_fmod_dct(void)
{
    static unsigned checked_dct;
    if (checking) return 0;
    native_config();
    if (!mode) return 0;
    if (verify && checked_dct < 1024) {
        uint32_t a = ARG(0), b = ARG(1), input = ARG(2);
        unsigned char before_a[1024], before_b[1024], after_a[1024], after_b[1024], before_input[128];
        void_regs regs;
        void_regs_save(&regs);
        memcpy(before_a, GPTR(a), sizeof before_a);
        memcpy(before_b, GPTR(b), sizeof before_b);
        memcpy(before_input, GPTR(input), sizeof before_input);
        native_dct();
        memcpy(after_a, GPTR(a), sizeof after_a);
        memcpy(after_b, GPTR(b), sizeof after_b);
        memcpy(GPTR(a), before_a, sizeof before_a);
        memcpy(GPTR(b), before_b, sizeof before_b);
        memcpy(GPTR(input), before_input, sizeof before_input);
        void_regs_load(&regs);
        checking = 1;
        sub_0A04DC08();
        checking = 0;
        if (memcmp(after_a, GPTR(a), sizeof after_a) || memcmp(after_b, GPTR(b), sizeof after_b))
            void_fatal("native FMOD DCT differs from guest");
        ++checked_dct;
        if (!(checked_dct & (checked_dct - 1)))
            void_log("[fmod-native] DCT checked=%u byte_exact=1", checked_dct);
        return 1;
    }
    native_dct();
    return 1;
}

static float read_float(uint32_t at)
{
    float value;
    memcpy(&value, GPTR(at), sizeof value);
    return value;
}

static int16_t pcm16(double value, uint16_t cw)
{
    /* fstp float; fld float; fistp int32, then signed saturation. */
    float stored = (float)value;
    int32_t sample = (int32_t)fp_round_i32((double)stored, cw);
    if (sample > 32767) sample = 32767;
    if (sample < -32768) sample = -32768;
    return (int16_t)sample;
}

static void synth(uint32_t input, uint32_t phase, uint32_t window, double scale, uint16_t cw, int16_t out[32])
{
    uint32_t a = input, w = window;
    for (unsigned i = 0; i < 16; ++i, a += 64, w += 128) {
        double sum = (double)read_float(w) * (double)read_float(a);
        for (unsigned j = 1; j < 16; ++j) {
            double product = (double)read_float(w + j * 4) * (double)read_float(a + j * 4);
            if (j & 1) sum -= product; else sum += product;
        }
        out[i] = pcm16(sum * scale, cw);
    }
    /* The centre starts with term 2, adds term 0, then 4,6,...14. */
    double sum = (double)read_float(w + 8) * (double)read_float(a + 8);
    sum += (double)read_float(w) * (double)read_float(a);
    for (unsigned j = 4; j < 16; j += 2)
        sum += (double)read_float(w + j * 4) * (double)read_float(a + j * 4);
    out[16] = pcm16(sum * scale, cw);
    a -= 64;
    w += phase * 8u - 136u;
    for (unsigned i = 17; i < 32; ++i, a -= 64, w -= 128) {
        sum = -((double)read_float(w + 4) * (double)read_float(a));
        for (unsigned j = 1; j < 16; ++j)
            sum -= (double)read_float(w + 4u - j * 4u) * (double)read_float(a + j * 4);
        out[i] = pcm16(sum * scale, cw);
    }
}

int void_cryo_fmod_synth(void)
{
    if (checking) return 0;
    native_config();
    if (!mode) return 0;
    uint32_t input = ARG(0), phase = ARG(1), stride = ARG(2) * 2u, dest = ARG(3);
    int16_t output[32];
    uint32_t window = MEM32(0x0A0F5D30u) + (16u - phase) * 4u;
    if (!void_cryo_fmod_mp3_synth((const float *)GPTR(input), phase, (const float *)GPTR(window), read_float(0x0A0931F8u), g_fpu_cw, output))
        synth(input, phase, window, (double)read_float(0x0A0931F8u), g_fpu_cw, output);
    if (verify && checked < 4096) {
        /* Optional bounded, replayable snapshots at calls 1,2,4,...4096. */
        struct {
            uint32_t magic, phase, cw, scale;
            float input[272], window[528];
            int16_t native[32], guest[32];
        } record;
        const char *path = getenv("CRYO_FMOD_RECORD");
        int capture = path && *path && !((checked + 1u) & checked);
        if (capture) {
            record.magic = 0x31534D46u; /* FMS1, little endian */
            record.phase = phase; record.cw = g_fpu_cw; record.scale = MEM32(0x0A0931F8u);
            memcpy(record.input, GPTR(input), sizeof record.input);
            memcpy(record.window, GPTR(MEM32(0x0A0F5D30u) + (16u - phase) * 4u), sizeof record.window);
            memcpy(record.native, output, sizeof output);
        }
        checking = 1;
        sub_0A04E656();
        checking = 0;
        if (capture) {
            for (unsigned i = 0; i < 32; ++i) record.guest[i] = (int16_t)MEM16(dest + i * stride);
            FILE *file = fopen(path, "ab");
            if (!file || fwrite(&record, sizeof record, 1, file) != 1)
                void_fatal("cannot write FMOD PCM verification record");
            fclose(file);
        }
        for (unsigned i = 0; i < 32; ++i) {
            int diff = (int)output[i] - (int)(int16_t)MEM16(dest + i * stride);
            if (diff < 0) diff = -diff;
            if (diff) ++mismatches;
            if ((unsigned)diff > max_diff) max_diff = (unsigned)diff;
        }
        ++checked;
        if (!(checked & (checked - 1)))
            void_log("[fmod-native] PCM checked=%u samples=%u mismatches=%u max_abs_diff=%u", checked, checked * 32, mismatches, max_diff);
        if (max_diff > 1) void_fatal("native FMOD synthesis PCM mismatch: %u", max_diff);
        return 1;
    }
    for (unsigned i = 0; i < 32; ++i) MEM16(dest + i * stride) = (uint16_t)output[i];
    g_eax = 0;
    g_ecx = MEM32(0x0A0F5D30u) + (16u - phase) * 4u - 8u + phase * 8u;
    g_edx = dest + 32u * stride;
    g_flag_k = FK_TEST; g_flag_a = 0; g_flag_b = 0; g_flag_cf = 0;
    g_esp += 20;
    return 1;
}

#include "cryo_fmod_ssemix.inc"

#include "cryo_fmod_revfull.inc"

#include "cryo_fmod_gainloop.inc"

#include "cryo_fmod_decodeloop.inc"

#include "cryo_fmod_routeloop.inc"
