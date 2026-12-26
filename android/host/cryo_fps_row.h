#ifndef CRYO_FPS_ROW_H
#define CRYO_FPS_ROW_H

#include <math.h>
#include <stdlib.h>

/* The list of the FPS limit row: 0 = off, then the rates of the display in rising order (FpsPolicy.choices). */
static inline int cryo_fps_row_nearest(const int *values, int count, float wanted)
{
    int best = 0;
    float distance = INFINITY;
    if (!(wanted > 0.f)) return 0;
    for (int i = 0; i < count; ++i) {
        float next = fabsf((float)values[i] - wanted);
        if (values[i] > 0 && next < distance) { best = i; distance = next; }
    }
    return best;
}

/* The menu script can only add or take 1. The host turns that into the neighbour in the list, around both ends. */
static inline int cryo_fps_row_step(const int *values, int count, float shown, float now)
{
    int at = cryo_fps_row_nearest(values, count, shown);
    if (now == shown || count < 1) return at;
    if (fabsf(now - shown) > 1.01f) return cryo_fps_row_nearest(values, count, now);
    return now > shown ? (at + 1) % count : (at + count - 1) % count;
}

/* The activity answers with Float.toString ("60.0"), so an integer parse sees a rest and must not be used. */
static inline float cryo_fps_row_saved(const char *text, float fallback)
{
    char *end = NULL;
    float value = strtof(text, &end);
    return end != text && !*end && isfinite(value) && value >= 0.f ? value : fallback;
}

#endif
