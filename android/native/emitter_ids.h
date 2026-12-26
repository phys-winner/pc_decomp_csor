/* The place of an id in a sorted list of ids {data, -, count}, as the binary search 0x50A380 finds it; -1 without it.
 * The ids of all emitters, the list that is asked for most, are sorted once when a level is loaded, without equal ones (0x4F04E0); after that the
 * list stays as it is. So the last place of an id is tried first: when its neighbours in a sorted list are different, the search can only end there. */
#ifndef CRYO_EMITTER_IDS_H
#define CRYO_EMITTER_IDS_H
#include <stdint.h>

static inline int32_t place_of_id(const int32_t *ids, int32_t count, int32_t id)
{
    static uint16_t place[2048];
    uint16_t *last = &place[id & 2047];
    int32_t low = 0, high = count - 1, at = *last;
    if (id <= 0) return -1;
    if (at <= high && ids[at] == id && (!at || ids[at - 1] < id) && (at == high || ids[at + 1] > id)) return at;
    while (low <= high) {
        int32_t middle = (high + low) >> 1, found = ids[middle];
        if (found == id) {
            *last = (uint16_t)middle;
            return middle;
        }
        if (id > found) low = middle + 1;
        else high = middle - 1;
    }
    return -1;
}

#endif
