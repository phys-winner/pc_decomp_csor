/* NEON bodies of FMOD Ex 4.18's layer 3 decoder (mpglib): dequantisation (sub_0A0506B0), antialias
 * (sub_0A0520F6), hybrid filter bank (sub_0A052B79) and the synthesis window of cryo_fmod_mix.c.
 * About sixteen ambience voices decode at once in the game, and their thread shares the core of the
 * main thread, so this time is frame time.
 *
 * Dequantisation is exact: every coefficient is one product of two floats. The filters use single
 * precision where x87 kept 53 bits, so a PCM sample may differ from the original by one unit.
 *
 * CRYO_FMOD_MP3=0 selects the lifted code. Any stream state that the original reports as an error is
 * left untouched and decoded by the lifted body.
 */
#include "host.h"
#include <arm_neon.h>
#include <stdlib.h>
#include <string.h>

#ifdef __arm__
/* ARMv7 NEON has paired unzip/zip and non-fused multiply-accumulate.
 * The final conversion must still round to nearest, not truncate. */
#define vfmaq_f32 vmlaq_f32
#define vfmsq_f32 vmlsq_f32
#define vuzp1q_f32(a,b) vuzpq_f32(a,b).val[0]
#define vuzp2q_f32(a,b) vuzpq_f32(a,b).val[1]
#define vzip1q_f32(a,b) vzipq_f32(a,b).val[0]
#define vzip2q_f32(a,b) vzipq_f32(a,b).val[1]
static inline float32x4_t vpaddq_f32(float32x4_t a, float32x4_t b)
{
    return vcombine_f32(vpadd_f32(vget_low_f32(a), vget_high_f32(a)),
                        vpadd_f32(vget_low_f32(b), vget_high_f32(b)));
}
static inline int32x4_t vcvtnq_s32_f32(float32x4_t v)
{
    float32x4_t bias = vdupq_n_f32(12582912.0f);
    v = vmaxq_f32(vdupq_n_f32(-32768.0f), vminq_f32(v, vdupq_n_f32(32767.0f)));
    return vcvtq_s32_f32(vsubq_f32(vaddq_f32(v, bias), bias));
}
#endif

/* codec object + 0xF4: decoder state */
#define STATE 0xF4u
#define OVERLAP 9284u         /* float [2 buffers][2 channels][32][18] */
#define BIT_INDEX 18612u
#define WORD_POINTER 18616u
#define BUFFER_INDEX 18620u

/* tables of the image; the ones above 0x0A0F5000 are filled in when the codec library starts */
#define HUFFMAN 0x0A0A7FA0u   /* {linbits, int16 *tree} [32] */
#define QUADS 0x0A0A80A0u     /* same, [2] */
#define PRETAB_ON 0x0A0A8148u
#define PRETAB_OFF 0x0A1057F8u
#define LONG_LIMIT 0x0A0F86B0u
#define SHORT_LIMIT 0x0A103400u
#define MAPS 0x0A0F8BE0u      /* [rate][3]: mixed, short, long */
#define MAP_ENDS 0x0A0F8640u
#define ISPOW 0x0A0F92D0u
#define WINDOWS 0x0A1031A0u   /* float [4][36] */
#define WINDOWS_ODD 0x0A0F9050u
#define ANTIALIAS_CS 0x0A102900u
#define ANTIALIAS_CA 0x0A1033E0u

static int mp3_mode = -1;

static int enabled(void)
{
    if (mp3_mode < 0) {
        const char *env = getenv("CRYO_FMOD_MP3");
        mp3_mode = !(env && !strcmp(env, "0"));
        void_log("[fmod-native] mp3=%d", mp3_mode);
    }
    return mp3_mode;
}

/* ---- Huffman ---- */

/* Codes of up to LOOKUP bits take one step; longer ones go on in the tree of the image. */
#define LOOKUP 9
typedef struct { int16_t value; uint8_t length, done; } Code;    /* !done: value = tree position after LOOKUP bits */
static Code codes[34][1 << LOOKUP];
static const int16_t *trees[34];
static uint32_t linbits[34];
static uint32_t tables_ready;

static void build_tables(void)
{
    for (unsigned t = 0; t < 34; ++t) {
        uint32_t entry = t < 32 ? HUFFMAN + t * 8u : QUADS + (t - 32u) * 8u;
        const int16_t *tree = (const int16_t *)GPTR(MEM32(entry + 4));
        linbits[t] = MEM32(entry);
        trees[t] = tree;
        for (unsigned bits = 0; bits < 1u << LOOKUP; ++bits) {
            int at = 0, length = 0;
            while (tree[at] < 0 && length < LOOKUP) {
                int jump = tree[at++];
                if (bits >> (LOOKUP - 1 - length) & 1u) at -= jump;
                ++length;
            }
            codes[t][bits].done = tree[at] >= 0;
            codes[t][bits].value = (int16_t)(tree[at] >= 0 ? tree[at] : at);
            codes[t][bits].length = (uint8_t)length;
        }
    }
    tables_ready = 1;
}

/* Bits from position `at`, left-aligned; at least 57 are valid. */
static inline uint64_t peek(const uint8_t *base, int32_t at)
{
    uint64_t v;
    memcpy(&v, base + (at >> 3), 8);
    return __builtin_bswap64(v) << (at & 7);
}

static inline int decode(unsigned table, uint64_t *bits, int32_t *at)
{
    Code c = codes[table][*bits >> (64 - LOOKUP)];
    int value = c.value;
    *bits <<= c.length;
    *at += c.length;
    if (__builtin_expect(!c.done, 0)) {
        const int16_t *tree = trees[table];
        int node = value;
        while ((value = tree[node]) < 0) {
            ++node;
            if ((int64_t)*bits < 0) node -= value;
            *bits <<= 1;
            ++*at;
        }
    }
    return value;
}

static inline float signed_value(float v, uint32_t negative)
{
    uint32_t u;
    memcpy(&u, &v, 4);
    u ^= negative << 31;
    memcpy(&v, &u, 4);
    return v;
}

typedef struct {
    const uint8_t *base;
    int32_t at, end;
    const float *ispow;
} Reader;

/* One value of a pair; returns 1 when it is not zero. */
static inline uint32_t coefficient(Reader *in, uint64_t *bits, unsigned x, uint32_t lin, float v, float *out)
{
    if (__builtin_expect(x == 15 && lin, 0)) {
        x += (unsigned)(*bits >> (64 - lin));
        *bits <<= lin;
        in->at += (int32_t)lin;
        *out = signed_value(v * in->ispow[x], (uint32_t)(*bits >> 63));
        *bits <<= 1;
        ++in->at;
        return 1;
    }
    uint32_t some = x != 0;
    *out = signed_value(v * in->ispow[x], (uint32_t)(*bits >> 63) & some);
    *bits <<= some;
    in->at += (int32_t)some;
    return some;
}

/* gr_info words */
enum { PART_LENGTH = 1, BIG_VALUES, SCALEFAC, BLOCK_TYPE, MIXED, TABLE_SELECT, MAXBAND = 12, MAXBAND_LONG = 15, MAXB,
       REGION1, REGION2, PREFLAG, SCALE, QUAD_TABLE, FULL_GAIN, POW2GAIN = 25 };

static int dequantize(uint32_t codec, uint32_t output, uint32_t scalefactors, uint32_t info, uint32_t rate, int32_t used)
{
    uint32_t state = MEM32(codec + STATE);
    const int32_t *gr = (const int32_t *)GPTR(info);
    int32_t bit_index = (int32_t)MEM32(state + BIT_INDEX);
    int32_t total = gr[PART_LENGTH] - used, big = gr[BIG_VALUES], r1 = gr[REGION1], r2 = gr[REGION2];
    int32_t length[3] = { 0, 0, 0 }, shift = gr[SCALE] + 1;
    int32_t quads = (288 - big) >> 1;
    const int32_t *scf = (const int32_t *)GPTR(scalefactors);
    float *const first = (float *)GPTR(output), *const limit = first + 576;
    float *xr = first, v = 0.0f;
    int32_t left = 0;
    Reader in;

    if (r1 > r2 || big > 288 || big < 0 || total < 0 || (uint32_t)bit_index > 7u || rate > 8u) return 0;
    if (!tables_ready) build_tables();
    in.base = (const uint8_t *)GPTR(MEM32(state + WORD_POINTER));
    in.at = bit_index;
    in.end = bit_index + total;
    in.ispow = (const float *)GPTR(ISPOW);
    if (big <= r1) length[0] = big;
    else {
        length[0] = r1;
        if (big <= r2) length[1] = big - r1;
        else { length[1] = r2 - r1; length[2] = big - r2; }
    }
    for (int i = 0; i < 3; ++i) if (length[i] < 0) length[i] = 0;
    if (length[0] + length[1] + length[2] > 288) return 0;

    if (gr[BLOCK_TYPE] != 2) {
        const int32_t *map = (const int32_t *)GPTR(MEM32(MAPS + rate * 12u + 8u));
        const int32_t *pretab = (const int32_t *)GPTR(gr[PREFLAG] ? PRETAB_ON : PRETAB_OFF);
        const float *gain = (const float *)GPTR((uint32_t)gr[POW2GAIN]);
        int32_t band = 0, most = -1;

        for (int i = 0; i < 3; ++i) {
            unsigned table = (unsigned)gr[TABLE_SELECT + i] & 31u;
            uint32_t lin = linbits[table];
            int32_t pairs = length[i];
            while (pairs) {
                int32_t run;
                if (!left) {
                    left = *map++;
                    band = *map++;
                    v = band == 21 ? 0.0f : gain[(*pretab++ + *scf++) << shift];
                }
                run = left < pairs ? left : pairs;
                if (run <= 0) return 0;
                left -= run;
                pairs -= run;
                uint32_t some = 0;
                do {
                    uint64_t bits = peek(in.base, in.at);
                    int pair = decode(table, &bits, &in.at);
                    some |= coefficient(&in, &bits, (unsigned)pair >> 4, lin, v, xr);
                    some |= coefficient(&in, &bits, (unsigned)pair & 15u, lin, v, xr + 1);
                    xr += 2;
                } while (--run);
                if (some) most = band;
            }
        }
        for (; quads && in.at < in.end; --quads) {
            uint64_t bits = peek(in.base, in.at);
            int quad = decode(32 + ((unsigned)gr[QUAD_TABLE] & 1u), &bits, &in.at);
            if (in.at >= in.end) { in.at = in.end; break; }
            for (int i = 0; i < 4; ++i) {
                if (!(i & 1)) {
                    if (!left) {
                        left = *map++;
                        band = *map++;
                        v = band == 21 ? 0.0f : gain[(*pretab++ + *scf++) << shift];
                    }
                    --left;
                }
                if (quad & (8 >> i)) {
                    most = band;
                    if (in.at >= in.end) break;
                    *xr++ = signed_value(v, (uint32_t)(bits >> 63));
                    bits <<= 1;
                    ++in.at;
                } else *xr++ = 0.0f;
            }
        }
        if (in.at > in.end) return 0;
        MEM32(info + MAXBAND_LONG * 4u) = (uint32_t)(most + 1);
        MEM32(info + MAXB * 4u) = MEM32(LONG_LIMIT + (uint32_t)(most + 1 + 23 * (int32_t)rate) * 4u);
    } else {
        uint32_t mixed = gr[MIXED] != 0;
        const int32_t *map = (const int32_t *)GPTR(MEM32(MAPS + rate * 12u + (mixed ? 0u : 4u)));
        const int32_t *map_end = (const int32_t *)GPTR(MEM32(MAP_ENDS + rate * 12u + (mixed ? 0u : 4u)));
        int32_t most[4] = { mixed ? 2 : -1, mixed ? 2 : -1, mixed ? 2 : -1, -1 };
        int32_t band = 0, window = 3, step = 0;

#define NEXT_BAND() do { \
            left = map[0]; xr = first + map[1]; window = map[2]; band = map[3]; map += 4; \
            if (window == 3) { v = ((const float *)GPTR((uint32_t)gr[POW2GAIN]))[*scf++ << shift]; step = 1; } \
            else { v = ((const float *)GPTR((uint32_t)gr[FULL_GAIN + window]))[*scf++ << shift]; step = 3; } \
        } while (0)
        for (int i = 0; i < 2; ++i) {
            unsigned table = (unsigned)gr[TABLE_SELECT + i] & 31u;
            uint32_t lin = linbits[table];
            for (int32_t pairs = length[i]; pairs; --pairs) {
                if (!left) NEXT_BAND();
                uint64_t bits = peek(in.base, in.at);
                int pair = decode(table, &bits, &in.at);
                uint32_t some = coefficient(&in, &bits, (unsigned)pair >> 4, lin, v, xr);
                some |= coefficient(&in, &bits, (unsigned)pair & 15u, lin, v, xr + step);
                if (some) most[window] = band;
                xr += 2 * step;
                --left;
            }
        }
        for (; quads && in.at < in.end; --quads) {
            if (xr >= first + 581) return 0;
            uint64_t bits = peek(in.base, in.at);
            int quad = decode(32 + ((unsigned)gr[QUAD_TABLE] & 1u), &bits, &in.at);
            if (in.at >= in.end) { in.at = in.end; break; }
            for (int i = 0; i < 4; ++i) {
                if (!(i & 1)) {
                    if (!left) NEXT_BAND();
                    --left;
                }
                if (quad & (8 >> i)) {
                    most[window] = band;
                    if (in.at >= in.end) break;
                    *xr = signed_value(v, (uint32_t)(bits >> 63));
                    bits <<= 1;
                    ++in.at;
                } else *xr = 0.0f;
                xr += step;
            }
        }
#undef NEXT_BAND
        if (in.at > in.end) return 0;
        if (window < 3) {
            for (;;) {
                for (; left > 0; --left, xr += 6) xr[0] = xr[3] = 0.0f;
                if (map >= map_end) break;
                left = map[0];
                xr = first + map[1];
                if (map[2] == 0) break;
                map += 4;
            }
        }
        for (int i = 0; i < 4; ++i) MEM32(info + (MAXBAND + (uint32_t)i) * 4u) = (uint32_t)(most[i] + 1);
        int32_t top = most[0] > most[1] ? most[0] : most[1];
        if (most[2] > top) top = most[2];
        ++top;
        MEM32(info + MAXB * 4u) = top ? MEM32(SHORT_LIMIT + (uint32_t)(14 * (int32_t)rate + top) * 4u)
                                      : MEM32(LONG_LIMIT + (uint32_t)(23 * (int32_t)rate + most[3] + 1) * 4u);
    }
    if (xr < limit) memset(xr, 0, (size_t)(limit - xr) * 4u);
    MEM32(state + WORD_POINTER) += (uint32_t)in.end >> 3;
    MEM32(state + BIT_INDEX) = (uint32_t)in.end & 7u;
    return 1;
}

int void_cryo_fmod_mp3_dequantize(void)
{
    if (!enabled() || !dequantize(g_ecx, ARG(0), ARG(1), ARG(2), ARG(3), (int32_t)ARG(4))) return 0;
    g_eax = 0;
    g_esp += 24;
    return 1;
}

/* ---- antialias ---- */

int void_cryo_fmod_mp3_antialias(void)
{
    uint32_t info = ARG(1);
    int32_t bands;
    if (!enabled()) return 0;
    if (MEM32(info + BLOCK_TYPE * 4u) == 2) {
        if (MEM32(info + MIXED * 4u) == 0) return 0;
        bands = 1;
    } else bands = (int32_t)MEM32(info + MAXB * 4u) - 1;
    if (bands < 0 || bands > 31) return 0;
    const float *cs = (const float *)GPTR(ANTIALIAS_CS), *ca = (const float *)GPTR(ANTIALIAS_CA);
    float *x = (float *)GPTR(ARG(0)) + 18;
    for (; bands; --bands, x += 18) {
        for (int i = 0; i < 8; i += 4) {
            float32x4_t s = vld1q_f32(cs + i), a = vld1q_f32(ca + i), down = vld1q_f32(x + i), up = vrev64q_f32(vld1q_f32(x - 4 - i));
            up = vextq_f32(up, up, 2);
            float32x4_t below = vfmsq_f32(vmulq_f32(up, s), down, a);
            below = vrev64q_f32(below);
            vst1q_f32(x + i, vfmaq_f32(vmulq_f32(down, s), up, a));
            vst1q_f32(x - 4 - i, vextq_f32(below, below, 2));
        }
    }
    g_eax = 0;
    g_esp += 12;
    return 1;
}

/* ---- hybrid filter bank: four subbands at a time ---- */

typedef float32x4_t F;

static inline void transpose(F v[4])
{
    float32x4x2_t ab = vtrnq_f32(v[0], v[1]), cd = vtrnq_f32(v[2], v[3]);
    v[0] = vcombine_f32(vget_low_f32(ab.val[0]), vget_low_f32(cd.val[0]));
    v[1] = vcombine_f32(vget_low_f32(ab.val[1]), vget_low_f32(cd.val[1]));
    v[2] = vcombine_f32(vget_high_f32(ab.val[0]), vget_high_f32(cd.val[0]));
    v[3] = vcombine_f32(vget_high_f32(ab.val[1]), vget_high_f32(cd.val[1]));
}

/* rows of 18 floats, one per subband -> 18 vectors */
static inline void load18(const float *p, F v[20])
{
    for (int i = 0; i < 16; i += 4) {
        for (int k = 0; k < 4; ++k) v[i + k] = vld1q_f32(p + 18 * k + i);
        transpose(v + i);
    }
    float32x4_t a = vcombine_f32(vld1_f32(p + 16), vld1_f32(p + 34)), b = vcombine_f32(vld1_f32(p + 52), vld1_f32(p + 70));
    v[16] = vuzp1q_f32(a, b);
    v[17] = vuzp2q_f32(a, b);
}

static inline void store18(float *p, F v[20])
{
    for (int i = 0; i < 16; i += 4) {
        transpose(v + i);
        for (int k = 0; k < 4; ++k) vst1q_f32(p + 18 * k + i, v[i + k]);
    }
    float32x4_t a = vzip1q_f32(v[16], v[17]), b = vzip2q_f32(v[16], v[17]);
    vst1_f32(p + 16, vget_low_f32(a)); vst1_f32(p + 34, vget_high_f32(a));
    vst1_f32(p + 52, vget_low_f32(b)); vst1_f32(p + 70, vget_high_f32(b));
}

/* lanes: subbands sb .. sb + 3; the odd ones use the window with alternating signs */
static inline void load_window(uint32_t type_even, F w[36])
{
    const float *even = (const float *)GPTR(WINDOWS + type_even * 144u), *odd = (const float *)GPTR(WINDOWS_ODD + type_even * 144u);
    for (int i = 0; i < 36; ++i) {
        float32x2_t p = vld1_lane_f32(odd + i, vld1_dup_f32(even + i), 1);
        w[i] = vcombine_f32(p, p);
    }
}

#define K(va) (*(const float *)GPTR(va))
#define ADD vaddq_f32
#define SUB vsubq_f32
#define MUL(v, k) vmulq_n_f32(v, k)

static void dct36(F in[20], const F w[36], const F previous[20], F next[20], float *ts)
{
    const float c0 = K(0x0A0F8BC0u), c1 = K(0x0A0F8BC4u), c2 = K(0x0A0F8BC8u), c3 = K(0x0A0F8B30u), c4 = K(0x0A0F8B34u), c5 = K(0x0A0F8B38u);
    const float half = K(0x0A0F8B3Cu), c6 = K(0x0A0F8BD8u);
    const float *t = (const float *)GPTR(0x0A0F8618u);      /* tfcos36 [9] */
    F lo[9], hi[9];

    for (int i = 17; i > 0; --i) in[i] = ADD(in[i], in[i - 1]);
    for (int i = 17; i > 1; i -= 2) in[i] = ADD(in[i], in[i - 2]);
    for (int odd = 0; odd < 2; ++odd) {
        const F *x = in + odd;
        F *out = odd ? hi : lo;
        F a = MUL(x[12], half), b = MUL(SUB(ADD(x[8], x[16]), x[4]), half);
        F sum = ADD(x[0], a), rest = SUB(SUB(x[0], a), a);
        F p = MUL(ADD(x[8], x[4]), c0), q = MUL(SUB(x[8], x[16]), c1), r = MUL(ADD(x[4], x[16]), c2);
        F low = SUB(rest, b), wide = ADD(ADD(b, b), rest);
        F e0 = ADD(ADD(sum, p), q), e1 = SUB(SUB(sum, p), r), e2 = ADD(SUB(r, q), sum);
        F m = MUL(x[6], c6), n = MUL(ADD(x[10], x[2]), c3), o = MUL(SUB(x[10], x[14]), c4), s = MUL(ADD(x[14], x[2]), c5);
        F u = MUL(SUB(ADD(x[14], x[10]), x[2]), c6);
        F f0 = ADD(ADD(o, m), n), f1 = SUB(o, ADD(m, s)), f2 = ADD(SUB(s, m), n);
        out[0] = ADD(f0, e0); out[8] = SUB(e0, f0);
        out[1] = SUB(low, u); out[7] = ADD(u, low);
        out[2] = ADD(e1, f1); out[6] = SUB(e1, f1);
        out[3] = ADD(f2, e2); out[5] = SUB(e2, f2);
        out[4] = wide;
    }
    for (int i = 0; i < 9; ++i) {
        F h = MUL(hi[i], t[i]), plus = ADD(h, lo[i]), minus = SUB(lo[i], h);
        next[9 + i] = vmulq_f32(plus, w[27 + i]);
        next[8 - i] = vmulq_f32(plus, w[26 - i]);
        vst1q_f32(ts + 32 * (8 - i), vfmaq_f32(previous[8 - i], minus, w[8 - i]));
        vst1q_f32(ts + 32 * (9 + i), vfmaq_f32(previous[9 + i], minus, w[9 + i]));
    }
}

/* One of the three short transforms: x[0], x[3] .. x[15] -> twelve windowed values. */
static inline void dct12(const F *x, const F w[12], F out[12])
{
    const float half = K(0x0A0F8B3Cu), c6 = K(0x0A0F8BD8u), t1 = K(0x0A0F8BD0u), t0 = K(0x0A0F8BCCu), t2 = K(0x0A0F8BD4u);
    F in5 = ADD(x[15], x[12]), in4 = ADD(x[9], x[12]), in3 = ADD(x[6], x[9]), in2 = ADD(x[3], x[6]), in0 = x[0], in1 = ADD(in0, x[3]);
    F odd = ADD(in3, in5);
    F a = MUL(in2, c6), b = MUL(ADD(in1, in3), c6);
    F mid = MUL(SUB(in1, odd), t1), base = SUB(in0, in4);
    F p = ADD(base, mid), q = SUB(base, mid);
    F even = ADD(MUL(in4, half), in0), r = ADD(even, a), s = SUB(even, a), o = ADD(in1, MUL(odd, half));
    F h = MUL(ADD(o, b), t0), g = MUL(SUB(o, b), t2);
    F u = ADD(r, h), d = SUB(r, h), e = ADD(s, g), f = SUB(s, g);
    out[10] = vmulq_f32(p, w[10]); out[7] = vmulq_f32(p, w[7]);
    out[1] = vmulq_f32(q, w[1]); out[4] = vmulq_f32(q, w[4]);
    out[11] = vmulq_f32(e, w[11]); out[6] = vmulq_f32(e, w[6]);
    out[8] = vmulq_f32(u, w[8]); out[9] = vmulq_f32(u, w[9]);
    out[0] = vmulq_f32(f, w[0]); out[5] = vmulq_f32(f, w[5]);
    out[2] = vmulq_f32(d, w[2]); out[3] = vmulq_f32(d, w[3]);
}

static void short_blocks(const F in[20], const F w[36], const F previous[20], F next[20], float *ts)
{
    F a[12], b[12], c[12];
    dct12(in, w, a);
    dct12(in + 1, w, b);
    dct12(in + 2, w, c);
    for (int i = 0; i < 6; ++i) {
        vst1q_f32(ts + 32 * i, previous[i]);
        vst1q_f32(ts + 32 * (6 + i), ADD(previous[6 + i], a[i]));
        vst1q_f32(ts + 32 * (12 + i), ADD(ADD(previous[12 + i], a[6 + i]), b[i]));
        next[i] = ADD(b[6 + i], c[i]);
        next[6 + i] = c[6 + i];
        next[12 + i] = vdupq_n_f32(0.0f);
    }
}

static void hybrid(float *in, float *ts, const float *previous, float *next, uint32_t type, uint32_t mixed, int32_t limit)
{
    F window[36], normal[36];
    int32_t start = mixed ? 2 : 0;
    load_window(type, window);
    if (mixed) {
        load_window(0, normal);
        if (limit < 2) limit = 2;
    }
    limit = (limit + 1) & ~1;       /* the original works in pairs */
    int32_t sb = 0;
    for (; sb < limit; sb += 4) {
        F x[20], old[20], out[20];
        load18(in + 18 * sb, x);
        load18(previous + 18 * sb, old);
        if (limit - sb < 4) {       /* silent lanes: the overlap goes out unchanged */
            const uint32x4_t keep = { ~0u, ~0u, 0, 0 };
            for (int i = 0; i < 18; ++i) x[i] = vreinterpretq_f32_u32(vandq_u32(vreinterpretq_u32_f32(x[i]), keep));
        }
        if (sb < start) {
            if (type == 2) {        /* two normal bands below two short ones */
                float low[18 * 32], high[18 * 32];
                F y[20], other[20];
                memcpy(y, x, sizeof y);
                dct36(y, normal, old, other, low);
                short_blocks(x, window, old, out, high);
                for (int i = 0; i < 18; ++i) {
                    vst1_f32(ts + 32 * i, vld1_f32(low + 32 * i));
                    vst1_f32(ts + 32 * i + 2, vld1_f32(high + 32 * i + 2));
                    out[i] = vcombine_f32(vget_low_f32(other[i]), vget_high_f32(out[i]));
                }
            } else {
                F both[36];
                for (int i = 0; i < 36; ++i) both[i] = vcombine_f32(vget_low_f32(normal[i]), vget_high_f32(window[i]));
                dct36(x, both, old, out, ts);
            }
        } else if (type == 2) short_blocks(x, window, old, out, ts + sb);
        else dct36(x, window, old, out, ts + sb);
        store18(next + 18 * sb, out);
    }
    for (; sb < 32; sb += 4) {
        F old[20];
        load18(previous + 18 * sb, old);
        for (int i = 0; i < 18; ++i) vst1q_f32(ts + 32 * i + sb, old[i]);
    }
    if (limit < 32) memset(next + 18 * limit, 0, (size_t)(32 - limit) * 18u * 4u);
}

int void_cryo_fmod_mp3_hybrid(void)
{
    uint32_t state = MEM32(g_ecx + STATE), channel = ARG(2), info = ARG(3), slot = state + BUFFER_INDEX + channel * 4u, buffer = MEM32(slot);
    uint32_t type = MEM32(info + BLOCK_TYPE * 4u);
    int32_t limit = (int32_t)MEM32(info + MAXB * 4u);
    if (!enabled() || buffer > 1 || channel > 1 || type > 3 || limit > 32) return 0;
    if (limit < 0) limit = 0;
    MEM32(slot) = 1 - buffer;
    hybrid((float *)GPTR(ARG(0)), (float *)GPTR(ARG(1)), (const float *)GPTR(state + OVERLAP + 2304u * (channel + 2u * buffer)),
           (float *)GPTR(state + OVERLAP + 2304u * (channel + 2u * (1 - buffer))), type, MEM32(info + MIXED * 4u) != 0, limit);
    g_eax = 0;
    g_esp += 20;
    return 1;
}

/* ---- synthesis window (sub_0A04E656) ---- */

static inline F window_row(const float *w, const float *a)
{
    F s = vmulq_f32(vld1q_f32(w), vld1q_f32(a));
    s = vfmaq_f32(s, vld1q_f32(w + 4), vld1q_f32(a + 4));
    s = vfmaq_f32(s, vld1q_f32(w + 8), vld1q_f32(a + 8));
    return vfmaq_f32(s, vld1q_f32(w + 12), vld1q_f32(a + 12));
}

/* w[1], w[0], w[-1] .. w[-14] against a[0] .. a[15]; lanes come out reversed, only their sum is used */
static inline F window_row_down(const float *w, const float *a)
{
    F s = vdupq_n_f32(0.0f);
    for (int k = 0; k < 16; k += 4) {
        F v = vrev64q_f32(vld1q_f32(a + k));
        s = vfmaq_f32(s, vld1q_f32(w - 2 - k), vextq_f32(v, v, 2));
    }
    return s;
}

/* Returns 0 for a rounding mode other than nearest: the caller then uses its scalar code. */
int void_cryo_fmod_mp3_synth(const float *a, uint32_t phase, const float *w, float scale, uint16_t cw, int16_t out[32])
{
    float sums[32];
    if (!enabled() || (cw & 0x0C00u)) return 0;
    for (int i = 0; i < 16; i += 4) {
        F r0 = window_row(w + 32 * i, a + 16 * i), r1 = window_row(w + 32 * i + 32, a + 16 * i + 16);
        F r2 = window_row(w + 32 * i + 64, a + 16 * i + 32), r3 = window_row(w + 32 * i + 96, a + 16 * i + 48);
        F d0 = vsubq_f32(vuzp1q_f32(r0, r1), vuzp2q_f32(r0, r1)), d1 = vsubq_f32(vuzp1q_f32(r2, r3), vuzp2q_f32(r2, r3));
        vst1q_f32(sums + i, vpaddq_f32(d0, d1));
    }
    F centre = window_row(w + 512, a + 256);
    const float *down = w + 512 + (int32_t)phase * 2 - 34;
    F row[16];
    for (int i = 0; i < 15; ++i) row[i + 1] = window_row_down(down - 32 * i, a + 240 - 16 * i);
    row[0] = vdupq_n_f32(0.0f);
    for (int i = 0; i < 16; i += 4)
        vst1q_f32(sums + 16 + i, vnegq_f32(vpaddq_f32(vpaddq_f32(row[i], row[i + 1]), vpaddq_f32(row[i + 2], row[i + 3]))));
    sums[16] = vgetq_lane_f32(centre, 0) + vgetq_lane_f32(centre, 2);
    for (int i = 0; i < 32; i += 8) {
        int32x4_t lo = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(sums + i), scale)), hi = vcvtnq_s32_f32(vmulq_n_f32(vld1q_f32(sums + i + 4), scale));
        vst1q_s16(out + i, vcombine_s16(vqmovn_s32(lo), vqmovn_s32(hi)));
    }
    return 1;
}
