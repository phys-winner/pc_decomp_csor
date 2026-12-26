#ifndef R10_FPS_GRID_H
#define R10_FPS_GRID_H

#include <stdint.h>

typedef struct r10_fps_grid {
    uint64_t deadline_ns;
    uint64_t period_ns;
    int valid;
} r10_fps_grid;

/* The moment to hand over a frame that shall stay for 'divisor' refreshes: always the middle between two edges of the
 * display. The edges come from the newest observed vsync in every frame, never from counting on with the reported
 * period: the panel of the realme RMX3851 runs 2% slower than it reports (8.51 instead of 8.33 ms), and counting
 * crossed a whole refresh once a second. A missed moment is not caught up, the next free one starts the cadence anew. */
static inline uint64_t r10_fps_grid_deadline(r10_fps_grid *grid, uint64_t now_ns, uint64_t observed_vsync_ns,
                                               uint64_t period_ns, unsigned divisor)
{
    if (!grid || !period_ns || !divisor || !observed_vsync_ns) return now_ns;
    int64_t period = (int64_t)period_ns, change = period - (int64_t)grid->period_ns, middle = (int64_t)observed_vsync_ns + period / 2, now = (int64_t)now_ns, target = 0;
    if (grid->valid && change < period / 8 && change > -period / 8) {
        int64_t away = (int64_t)grid->deadline_ns + (int64_t)divisor * period - middle;
        target = middle + (away >= 0 ? (away + period / 2) / period : -((period / 2 - away) / period)) * period;
    }
    if (target <= now) target = middle + (now >= middle ? (now - middle) / period + 1 : 0) * period;
    grid->deadline_ns = (uint64_t)target;
    grid->period_ns = period_ns;
    grid->valid = 1;
    return (uint64_t)target;
}

/* The refresh period as the vsync callbacks show it: nominal until 32 refreshes are counted, then their mean. */
typedef struct r10_vsync_meter {
    uint64_t nominal_ns, last_ns, sum_ns, period_ns;
    unsigned refreshes;
} r10_vsync_meter;

static inline uint64_t r10_vsync_measure(r10_vsync_meter *meter, uint64_t vsync_ns, uint64_t nominal_ns)
{
    if (meter->nominal_ns != nominal_ns) {
        r10_vsync_meter fresh = { nominal_ns, vsync_ns, 0, nominal_ns, 0 };
        *meter = fresh;
        return nominal_ns;
    }
    uint64_t gap = vsync_ns > meter->last_ns ? vsync_ns - meter->last_ns : 0;
    uint64_t n = nominal_ns ? (gap + nominal_ns / 2) / nominal_ns : 0;
    meter->last_ns = vsync_ns;
    if (n < 1 || n > 4) return meter->period_ns;      /* a pause says nothing about the period */
    meter->sum_ns += gap;
    meter->refreshes += (unsigned)n;
    if (meter->refreshes >= 32) {
        uint64_t mean = meter->sum_ns / meter->refreshes;
        if (mean > nominal_ns - nominal_ns / 16 && mean < nominal_ns + nominal_ns / 16) meter->period_ns = mean;
        meter->sum_ns = meter->refreshes = 0;
    }
    return meter->period_ns;
}

/* Whether a frame is presented once per refresh that it stays. That keeps the panel awake and the frames even, but it takes
 * GPU time: only after the game left 15 percent of its frames free for a while. Two late frames close together end it.
 * The time of the GPU does not show here before the repeats are on, so an attempt that fails soon doubles the pause
 * before the next one (1 to 64 s). */
typedef struct r10_fps_repeat {
    uint64_t handed_ns, since_ns, pause_ns;
    unsigned late;
    int on;
} r10_fps_repeat;

static inline int r10_fps_repeat_step(r10_fps_repeat *r, uint64_t now_ns, uint64_t target_ns, uint64_t frame_ns)
{
    const uint64_t second = UINT64_C(1000000000);
    uint64_t work = r->handed_ns && now_ns > r->handed_ns ? now_ns - r->handed_ns : 0;
    r->handed_ns = target_ns;
    if (!r->pause_ns) r->pause_ns = second;
    if (!work || work > 8 * frame_ns) {                /* first frame, or a load */
        r->on = 0;
        r->late = 0;
        r->since_ns = now_ns;
        return 0;
    }
    if (work > frame_ns - frame_ns * (r->on ? 10 : 15) / 100) r->late += 8;
    else if (r->late) --r->late;
    if (r->late > 8) {
        if (r->on) r->pause_ns = now_ns - r->since_ns > 10 * second ? second : r->pause_ns < 64 * second ? 2 * r->pause_ns : r->pause_ns;
        r->on = 0;
        r->late = 0;
        r->since_ns = now_ns;
    } else if (!r->on && now_ns - r->since_ns >= r->pause_ns) {
        r->on = 1;
        r->late = 0;
        r->since_ns = now_ns;
    }
    return r->on;
}

#endif
