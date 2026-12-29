#ifndef R10_INDEX_SCAN_H
#define R10_INDEX_SCAN_H
/* The least and the greatest of count indices; restart: the all-ones index is a mark of a strip, not a vertex. *mn > *mx if there is none.
 * An index buffer of the engine is a ring: a shadow volume (up to 100000 indices) is written to a new place for every draw, so that the draw
 * cannot find its range in the cache of r10_index_range and reads all of it. tests/test_index_scan.py compares it with the plain loop. */
#include <arm_neon.h>
#include <stdint.h>

static inline uint32x4_t r10_scan_load(const uint8_t *p) { return vreinterpretq_u32_u8(vld1q_u8(p)); }

static inline void r10_index_scan(const uint8_t *p, uint32_t count, int wide, int restart, uint32_t *mn, uint32_t *mx)
{
    uint32_t low = 0xFFFFFFFFu, high = 0, i = 0, unit = wide ? 4 : 2, lanes = 16 / unit;
    if (count >= lanes) {
        uint32x4_t none = vdupq_n_u32(restart ? 0xFFFFFFFFu : 0);
        uint32x4_t l0 = vdupq_n_u32(0xFFFFFFFFu), l1 = l0, h0 = vdupq_n_u32(0), h1 = h0;
        const uint8_t *last = p + (uint64_t)(count - lanes) * unit;
        /* min: a mark is the greatest number and never wins; max: a mark counts as 0. The last vector overlaps the one before: that changes nothing. */
#define R10_SCAN(MIN, MAX, EQUAL, AS, BACK)                                                                                              \
        do {                                                                                                                                  \
            for (; i + 4 * lanes <= count; i += 4 * lanes, p += 64) {                                                                         \
                uint32x4_t a = r10_scan_load(p), b = r10_scan_load(p + 16), c = r10_scan_load(p + 32), d = r10_scan_load(p + 48);             \
                l0 = BACK(MIN(MIN(AS(l0), AS(a)), AS(c))); l1 = BACK(MIN(MIN(AS(l1), AS(b)), AS(d)));                                         \
                if (restart) {                                                                                                                \
                    a = vbicq_u32(a, BACK(EQUAL(AS(a), AS(none)))); b = vbicq_u32(b, BACK(EQUAL(AS(b), AS(none))));                           \
                    c = vbicq_u32(c, BACK(EQUAL(AS(c), AS(none)))); d = vbicq_u32(d, BACK(EQUAL(AS(d), AS(none))));                           \
                }                                                                                                                             \
                h0 = BACK(MAX(MAX(AS(h0), AS(a)), AS(c))); h1 = BACK(MAX(MAX(AS(h1), AS(b)), AS(d)));                                         \
            }                                                                                                                                 \
            for (;; p += 16) {                                                                                                                \
                if (p > last) p = last;                                                                                                       \
                uint32x4_t a = r10_scan_load(p);                                                                                              \
                l0 = BACK(MIN(AS(l0), AS(a)));                                                                                                \
                if (restart) a = vbicq_u32(a, BACK(EQUAL(AS(a), AS(none))));                                                                  \
                h0 = BACK(MAX(AS(h0), AS(a)));                                                                                                \
                if (p == last) break;                                                                                                         \
            }                                                                                                                                 \
        } while (0)
#define R10_SAME(v) (v)
        if (wide) {
            R10_SCAN(vminq_u32, vmaxq_u32, vceqq_u32, R10_SAME, R10_SAME);
            low = __builtin_reduce_min(vminq_u32(l0, l1)); high = __builtin_reduce_max(vmaxq_u32(h0, h1));
        } else {
            R10_SCAN(vminq_u16, vmaxq_u16, vceqq_u16, vreinterpretq_u16_u32, vreinterpretq_u32_u16);
            low = __builtin_reduce_min(vminq_u16(vreinterpretq_u16_u32(l0), vreinterpretq_u16_u32(l1)));
            high = __builtin_reduce_max(vmaxq_u16(vreinterpretq_u16_u32(h0), vreinterpretq_u16_u32(h1)));
            if (restart && low == 0xFFFFu) low = 0xFFFFFFFFu;       /* nothing but marks */
        }
#undef R10_SAME
#undef R10_SCAN
    } else {
        for (; i < count; ++i, p += unit) {
            uint32_t v = wide ? *(const uint32_t *)p : *(const uint16_t *)p;
            if (restart && v == (wide ? 0xFFFFFFFFu : 0xFFFFu)) continue;
            if (v < low) low = v;
            if (v > high) high = v;
        }
    }
    *mn = low;
    *mx = high;
}
#endif
