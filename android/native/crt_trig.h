/* The in-range path of the CRT's SSE2 sine and cosine (0x61512E, 0x614F7E), step by step: double-double reduction by pi/32,
 * a table of 64 entries, a polynomial. The two differ in the offset of the table index and use their own copies of the constants. */
#ifndef CRYO_CRT_TRIG_H
#define CRYO_CRT_TRIG_H

#include "native_rt.h"
#include <arm_neon.h>
#include <math.h>
#include <string.h>

#define TRIG static inline __attribute__((always_inline))
enum { SINE_CONSTANTS = 0x69DE20, SINE_TABLE = 0x69D620, SINE_OFFSET = 0x1C7600, COSINE_CONSTANTS = 0x69D570, COSINE_TABLE = 0x69CD70, COSINE_OFFSET = 0x1C7610 };

/* |x| below 2^16 or so. Larger ones, infinities and NaN go to the x87 code in the original. */
TRIG uint32_t crt_trig_size(double x)
{
    uint64_t bits;
    memcpy(&bits, &x, 8);
    return (uint32_t)(bits >> 48) & 0x7FFF;
}
TRIG int crt_trig_ready(double x) { return crt_trig_size(x) <= 0x40F5u; }

TRIG double crt_trig(double x, uint32_t constants, uint32_t table, uint32_t offset)
{
    const double *c = GPTR(constants), *entry;
    double turns = c[8] * x, t, r1, r, low, error, s, tail, high, sum, total;
    float64x2_t reduced, square, a, b, p2;
    entry = (const double *)GPTR(table) + 4 * (((uint32_t)vcvtnd_s64_f64(turns) + offset) & 63);
    t = (turns + c[9]) - c[9];
    p2 = vmulq_n_f64(vld1q_f64(c + 10), t);
    r1 = x - c[12] * t;
    r = r1 - vgetq_lane_f64(p2, 0);
    error = t * c[13] - ((r1 - r) - vgetq_lane_f64(p2, 0));
    a = vmulq_n_f64(vld1q_f64(c + 6), r1);
    reduced = vsubq_f64(vdupq_n_f64(r1), p2);
    a = vmulq_f64(a, reduced);
    square = vmulq_f64(reduced, reduced);
    s = entry[0] + entry[3];
    tail = error * (entry[1] * r - s);
    b = vmulq_f64(vld1q_f64(c + 2), square);
    p2 = vmulq_f64((float64x2_t){s * r, entry[1]}, square);
    square = vmulq_f64(square, square);
    a = vmulq_f64(vaddq_f64(a, vld1q_f64(c + 4)), square);
    b = vmulq_f64(vaddq_f64(vaddq_f64(b, vld1q_f64(c)), a), p2);
    low = entry[3] * r;
    high = r * entry[0];
    sum = low + entry[1];
    total = high + sum;
    tail = tail + entry[2];
    tail = tail + ((entry[1] - sum) + low);
    tail = tail + ((sum - total) + high);
    tail = tail + vgetq_lane_f64(b, 0);
    tail = tail + vgetq_lane_f64(b, 1);
    return total + tail;
}

TRIG double crt_sine(double x)
{
    uint32_t size = crt_trig_size(x);
    if (__builtin_expect(size < 0x3030, 0)) return size < 0x10 ? x * *(const double *)GPTR(0x69DEA0u) : x;
    return crt_trig(x, SINE_CONSTANTS, SINE_TABLE, SINE_OFFSET);
}
TRIG double crt_cosine(double x)
{
    if (__builtin_expect(crt_trig_size(x) < 0x3030, 0)) return *(const double *)GPTR(0x69D600u) - fabs(x);
    return crt_trig(x, COSINE_CONSTANTS, COSINE_TABLE, COSINE_OFFSET);
}

/* The entry points 0x60E3B0 and 0x60E280 take the SSE2 path when the processor has it and no x87 or SSE
 * exception is unmasked. The rounding of the table index has to be to nearest. */
TRIG int crt_trig_sse2(void) { return MEM32(0x88633E4u) != 0 && (g_mxcsr & 0x7F80) == 0x1F80 && (g_fpu_cw & 0x7F) == 0x7F; }

#endif
