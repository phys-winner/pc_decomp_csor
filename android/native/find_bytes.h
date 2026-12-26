/* First place of n (nl >= 1 bytes) in h (hl bytes), NULL when there is none; reads nothing outside of both. The game looks for
 * many short words in short lines: bionic's memmem and strstr first fill a table of 2 KB for each such search. */
#ifndef CRYO_FIND_BYTES_H
#define CRYO_FIND_BYTES_H
#include <stdint.h>
#include <string.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

static inline const char *find_bytes(const char *h, size_t hl, const char *n, size_t nl)
{
    if (nl < 2) return nl ? (const char *)memchr(h, *n, hl) : h;
    if (hl < nl) return NULL;
    const size_t last = hl - nl;                /* last place it can start at */
    size_t i = 0;
#ifdef __ARM_NEON
    const uint8x16_t a = vdupq_n_u8((uint8_t)n[0]), b = vdupq_n_u8((uint8_t)n[1]);
    for (; i + 17 <= hl && i <= last; i += 16) {
        const uint8x16_t both = vandq_u8(vceqq_u8(vld1q_u8((const uint8_t *)h + i), a), vceqq_u8(vld1q_u8((const uint8_t *)h + i + 1), b));
        uint64_t m = vget_lane_u64(vreinterpret_u64_u8(vshrn_n_u16(vreinterpretq_u16_u8(both), 4)), 0) & UINT64_C(0x8888888888888888);
        for (; m; m &= m - 1) {
            const size_t at = i + (size_t)(__builtin_ctzll(m) >> 2);
            if (at <= last && !memcmp(h + at + 2, n + 2, nl - 2)) return h + at;
        }
    }
#endif
    for (; i <= last; ++i) if (h[i] == n[0] && h[i + 1] == n[1] && !memcmp(h + i + 2, n + 2, nl - 2)) return h + i;
    return NULL;
}
#endif
