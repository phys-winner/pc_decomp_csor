/* The CRT's qsort, 0x611970: cdecl (base, count, width, comparator), for the comparators of the engine that only read a key.
 * Any other comparator, and arguments that the original rejects, run in the lifted body.
 *
 * Numbers of faces (two bytes, all of them the key) look the same in whatever order equal ones end up. Those lists are long and without
 * repetitions, so they go through a set of bits. */
#include "native_rt.h"
#include "engine_sort.h"
#include <string.h>

void sub_00611970__lifted(void);

static void sort_words(uint16_t *data, uint32_t count)
{
    if (count >= 16) {
        uint16x8_t low = vld1q_u16(data + count - 8), high = low;
        for (uint32_t i = 0; i + 8 < count; i += 8) {
            uint16x8_t some = vld1q_u16(data + i);
            low = vminq_u16(low, some);
            high = vmaxq_u16(high, some);
        }
        uint32_t first = vminvq_u16(low) >> 6, words = (vmaxvq_u16(high) >> 6) - first + 1;
        if (words <= 4 * (uint64_t)count) {
            uint64_t set[1024], twice = 0;
            memset(set, 0, 8 * words);
            for (uint32_t i = 0; i < count; ++i) {
                uint64_t *word = &set[(data[i] >> 6) - first], bit = 1ull << (data[i] & 63);
                twice |= *word & bit;
                *word |= bit;
            }
            if (!twice) {
                for (uint32_t w = 0; w < words; ++w)
                    for (uint64_t bits = set[w]; bits; bits &= bits - 1) *data++ = (uint16_t)((first + w) << 6 | (uint32_t)__builtin_ctzll(bits));
                return;
            }
        }
    }
    engine_sort((uint8_t *)data, count, 2, KEY_WORD, 0);
}

#define ARG(n) MEM32(g_esp + 4 * (n))

void sub_00611970(void)
{
    uint32_t base = ARG(1), count = ARG(2), width = ARG(3);
    uint8_t *data;
    if (!cryo_native_on(0x00611970u) || !base || !width || count > 0x7FFFFFFFu / width) { sub_00611970__lifted(); return; }
    data = GPTR(base);
    switch (ARG(4)) {
    case 0x004035A8u: case 0x004051EBu: case 0x004012E4u: case 0x0040990Du: case 0x00407A68u:
        if (width == 4) engine_sort(data, count, 4, KEY_INT, 0);
        else engine_sort(data, count, width, KEY_INT, 0);
        break;
    case 0x00401181u: engine_sort(data, count, width, KEY_INT, 0xA0); break;
    case 0x004047FAu: engine_sort(data, count, width, KEY_INT, 0xC8); break;
    case 0x0040A286u:
        if (width == 2) sort_words((uint16_t *)data, count);
        else engine_sort(data, count, width, KEY_WORD, 0);
        break;
    case 0x00408639u:
        if (width == 8 && sort_floats_fit(data, count, 8, 4)) { engine_sort(data, count, 8, KEY_FLOAT, 4); break; }
        /* fall through */
    default: sub_00611970__lifted(); return;
    }
    g_esp += 4;
}
