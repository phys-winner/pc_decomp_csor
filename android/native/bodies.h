/* Physics bodies, sorted by id: {array, -, count} at this +0x14 of their container; 0xAC bytes each, id +0. New ones get the next number of a
 * counter and come last (0x5865C0), a removal closes the gap (0x57DBE0): the ids always rise. The same few hundred bodies are asked for in every
 * frame, so the last place of an id is tried first; a body that has the id is the one. */
#ifndef CRYO_BODIES_H
#define CRYO_BODIES_H
#include <stdint.h>

enum { BODY = 0xAC };

/* 0x582080. 0 when there is none. */
static inline uint32_t find_body(uint32_t bodies, int32_t id)
{
    uint32_t array = MEM32(bodies);
    int32_t low = 0, high = (int32_t)MEM32(bodies + 8) - 1;
    const uint8_t *base = GPTR(array);
    static uint16_t place[2048];
    uint16_t *last = &place[id & 2047];
    if (id <= 0) return 0;
    if (*last <= high && *(const int32_t *)(base + (int64_t)*last * BODY) == id) return array + *last * (uint32_t)BODY;
    while (low <= high) {
        int32_t middle = (high + low) >> 1, at = *(const int32_t *)(base + (int64_t)middle * BODY);
        if (at == id) {
            *last = (uint16_t)middle;
            return array + (uint32_t)middle * BODY;
        }
        if (id > at) low = middle + 1;
        else high = middle - 1;
    }
    return 0;
}

#endif
