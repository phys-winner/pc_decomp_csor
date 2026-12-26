/* The CRT's qsort (0x611970) with its comparators inlined. It is not stable, so the comparisons and exchanges follow the
 * original one by one: median of three, then partition; at most 8 elements go to a selection sort that moves the largest to the
 * end; the larger part waits on a stack. */
#ifndef CRYO_ENGINE_SORT_H
#define CRYO_ENGINE_SORT_H

#include <arm_neon.h>
#include <stdint.h>

/* what a comparator (a, b) returns */
enum sort_key { KEY_INT, KEY_WORD, KEY_FLOAT };

#define SORT static inline __attribute__((always_inline))

SORT int32_t sort_key(const uint8_t *element, enum sort_key kind, uint32_t offset)
{
    if (kind == KEY_INT) return *(const int32_t *)(element + offset);
    return *(const uint16_t *)(element + offset);
}

/* The sign of the original's 32-bit result: integers wrap, floats are truncated differences (|x| < 2^30 checked by the caller). */
SORT int sort_compare(const uint8_t *a, const uint8_t *b, enum sort_key kind, uint32_t offset)
{
    if (kind == KEY_FLOAT) {
        double d = (double)*(const float *)(a + offset) - (double)*(const float *)(b + offset);
        return (d >= 1.0) - (d <= -1.0);
    }
    return (int32_t)((uint32_t)sort_key(a, kind, offset) - (uint32_t)sort_key(b, kind, offset));
}

SORT void sort_swap(uint8_t *a, uint8_t *b, uint32_t width)
{
    if (a == b) return;
    for (; width >= 32; width -= 32, a += 32, b += 32) {
        uint8x16x2_t x = vld1q_u8_x2(a), y = vld1q_u8_x2(b);
        vst1q_u8_x2(a, y);
        vst1q_u8_x2(b, x);
    }
    for (; width >= 4; width -= 4, a += 4, b += 4) {
        uint32_t x = *(uint32_t *)a, y = *(uint32_t *)b;
        *(uint32_t *)a = y;
        *(uint32_t *)b = x;
    }
    for (; width; --width, ++a, ++b) {
        uint8_t x = *a;
        *a = *b;
        *b = x;
    }
}

SORT void engine_sort(uint8_t *base, uint32_t count, uint32_t width, enum sort_key kind, uint32_t offset)
{
    struct { uint8_t *low, *high; } wait[32];
    int waiting = 0;
    uint8_t *first = base, *last = base + (uint64_t)width * (count - 1);
#define COMPARE(a, b) sort_compare(a, b, kind, offset)
    if (count < 2) return;
    for (;;) {
        uint32_t size = (uint32_t)((uint64_t)(last - first) / width) + 1;
        if (size <= 8) {
            for (uint8_t *high = last; high > first; high -= width) {
                uint8_t *most = first;
                for (uint8_t *p = first + width; p <= high; p += width) if (COMPARE(p, most) > 0) most = p;
                sort_swap(most, high, width);
            }
        } else {
            uint8_t *middle = first + (uint64_t)width * (size >> 1), *low = first, *high = last;
            if (COMPARE(first, middle) > 0) sort_swap(first, middle, width);
            if (COMPARE(first, last) > 0) sort_swap(first, last, width);
            if (COMPARE(middle, last) > 0) sort_swap(middle, last, width);
            for (;;) {
                if (middle > low) do low += width; while (low < middle && COMPARE(low, middle) <= 0);
                if (middle <= low) do low += width; while (low <= last && COMPARE(low, middle) <= 0);
                do high -= width; while (high > middle && COMPARE(high, middle) > 0);
                if (high < low) break;
                sort_swap(low, high, width);
                if (middle == high) middle = low;
            }
            high += width;
            if (middle < high) do high -= width; while (high > middle && COMPARE(high, middle) == 0);
            if (middle >= high) do high -= width; while (high > first && COMPARE(high, middle) == 0);
            if (high - first >= last - low) {
                if (first < high) { wait[waiting].low = first; wait[waiting++].high = high; }
                if (low < last) { first = low; continue; }
            } else {
                if (low < last) { wait[waiting].low = low; wait[waiting++].high = last; }
                if (first < high) { last = high; continue; }
            }
        }
        if (--waiting < 0) return;
        first = wait[waiting].low;
        last = wait[waiting].high;
    }
#undef COMPARE
}

/* The float comparator: every key is small enough for the truncated difference. */
SORT int sort_floats_fit(const uint8_t *base, uint32_t count, uint32_t width, uint32_t offset)
{
    for (uint32_t i = 0; i < count; ++i) {
        float key = *(const float *)(base + (uint64_t)i * width + offset);
        if (!(key < 0x1p30f && key > -0x1p30f)) return 0;
    }
    return 1;
}

#endif
