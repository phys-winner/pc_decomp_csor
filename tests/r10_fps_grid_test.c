#include "../android/render10/r10_fps_grid.h"
#include "../android/render10/r10_fps_policy.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

static void check(int ok, const char *message)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", message); exit(1); }
}

/* Runs the switch for 'seconds' at 45 of 90 Hz: 'work' is the share of the frame the game needs, 'with' the share with
 * repeats on, both plus up to 'noise'. Gives back the share of frames that were repeated and counts the changes. */
static double repeat_share(double work, double with, double noise, int seconds, int *changes)
{
    r10_fps_repeat r = {0};
    const uint64_t frame = UINT64_C(22222222);
    uint64_t now = UINT64_C(5000000000), end = now + (uint64_t)seconds * UINT64_C(1000000000);
    unsigned seed = 7, frames = 0, repeated = 0;
    int on = 0;
    *changes = 0;
    while (now < end) {
        uint64_t due = r.handed_ns + frame, target = r.handed_ns && due > now ? due : now;
        int next = r10_fps_repeat_step(&r, now, target, frame);
        *changes += next != on;
        on = next;
        ++frames;
        repeated += (unsigned)on;
        seed = seed * 1103515245u + 12345u;
        now = target + (uint64_t)((double)frame * ((on ? with : work) + noise * ((seed >> 16) % 1000u) / 1000.0));
    }
    return (double)repeated / frames;
}

int main(void)
{
    check(r10_fps_divisor_policy(120.f, 30.f, 0, 0) == 4, "120 Hz / 30 fps uses exact divisor 4");
    check(r10_fps_divisor_policy(120.f, 40.f, 0, 0) == 3, "short exact 120/3 pair");
    check(r10_fps_divisor_policy(60.f, 30.f, 0, 0) == 2, "short exact 60/2 pair");
    check(r10_fps_divisor_policy(60.f, 40.f, 0, 0) == 2, "nearest whole divisor when no exact rate");
    check(r10_fps_divisor_policy(120.f, 10.f, 0, 0) == 12, "last-resort divisor reaches 12");
    check(r10_fps_divisor_policy(120.f, 30.f, 120, 4) == 4, "exact mode override");

    r10_fps_grid grid = {0};
    uint64_t t0 = UINT64_C(1000000000), p60 = UINT64_C(16666667);
    uint64_t d = r10_fps_grid_deadline(&grid, t0, t0, p60, 2);
    check(d == t0 + p60 / 2, "60 Hz first deadline is half a period before the next edge");
    uint64_t d2 = r10_fps_grid_deadline(&grid, d, t0 + p60, p60, 2);
    check(d2 - d == 2 * p60, "60 Hz exact two-refresh spacing");
    uint64_t d3 = r10_fps_grid_deadline(&grid, d2 + 1000, t0 + 3 * p60 + UINT64_C(300000), p60, 2);
    check(d3 - d2 == 2 * p60 + UINT64_C(300000), "0.3 ms callback jitter moves the deadline by 0.3 ms, not by a refresh");

    r10_fps_grid high = {0};
    uint64_t p120 = UINT64_C(8333100), v120 = UINT64_C(2000000000);
    uint64_t h1 = r10_fps_grid_deadline(&high, v120, v120, p120, 4);
    uint64_t h2 = r10_fps_grid_deadline(&high, h1, v120 + p120, p120, 4);
    check(h2 - h1 == 4 * p120, "120 Hz period 8.3331 ms keeps four-refresh spacing");
    uint64_t late_now = h2 + UINT64_C(40000000);
    uint64_t late = r10_fps_grid_deadline(&high, late_now, v120 + 6 * p120, p120, 4);
    check(late > late_now && late - late_now <= p120, "late frame takes the next free middle");
    uint64_t next = r10_fps_grid_deadline(&high, late, v120 + 7 * p120, p120, 4);
    check(next - late == 4 * p120, "cadence resumes after a late frame");
    uint64_t changed_vsync = UINT64_C(3000000000), changed_period = UINT64_C(16666667);
    check(r10_fps_grid_deadline(&high, changed_vsync, changed_vsync, changed_period, 3) == changed_vsync + changed_period / 2,
          "mode change resets phase and period immediately");

    /* A display whose real refresh differs from the reported one: every frame has to stay for exactly 'divisor' real
     * refreshes. The frame is handed over at the deadline, is ready 0.5..3 ms later and appears at the next real edge. */
    static const struct { double hz; unsigned divisor; } pair[] = { { 60, 2 }, { 60, 3 }, { 90, 2 }, { 90, 3 }, { 120, 2 }, { 120, 3 }, { 120, 4 }, { 120, 6 } };
    static const double real[] = { 1.0, 1.0212, 0.98, 1.001 };
    for (size_t i = 0; i < sizeof pair / sizeof pair[0]; ++i)
        for (size_t k = 0; k < 2 * sizeof real / sizeof real[0]; ++k) {
            int measured = k >= sizeof real / sizeof real[0];
            double factor = real[k % (sizeof real / sizeof real[0])];
            if (!measured && pair[i].divisor > 4) continue;     /* the reported period is used for the first half second only */
            r10_fps_grid g = {0};
            uint64_t period = (uint64_t)(1e9 / pair[i].hz), start = UINT64_C(5000000000), now = start + 1234567, shown = 0;
            double edge = 1e9 / pair[i].hz * factor;
            if (measured) {
                r10_vsync_meter meter = {0};
                uint64_t nominal = period;
                for (int n = 0; n < 200; ++n) period = r10_vsync_measure(&meter, start + (uint64_t)((n + n / 50) * edge), nominal);
                double off = (double)period / edge - 1;
                check(off < .0005 && off > -.0005, "the measured period is the real one");
            }
            unsigned seed = 1;
            for (int n = 0; n < 3000; ++n) {
                uint64_t last = (uint64_t)((double)(now - start) / edge);
                seed = seed * 1103515245u + 12345u;
                uint64_t vsync = start + (uint64_t)((double)last * edge) + (seed >> 16) % 300000u;
                if (vsync > now) vsync = now;
                uint64_t at = r10_fps_grid_deadline(&g, now, vsync, period, pair[i].divisor);
                uint64_t ready = at + 500000 + (seed >> 8) % 2500000u;
                uint64_t on = (uint64_t)((double)(ready - start) / edge) + 1;
                if (n > 1 && on - shown != pair[i].divisor) {
                    fprintf(stderr, "FAIL: %.0f Hz / %u, real refresh x%.4f: frame %d stayed %u refreshes\n", pair[i].hz, pair[i].divisor,
                            factor, n, (unsigned)(on - shown));
                    return 1;
                }
                shown = on;
                now = ready + 1000000;
            }
        }
    int changes;
    check(repeat_share(.55, .60, .10, 60, &changes) > .97 && changes == 1, "a game with time to spare gets repeats and keeps them");
    check(repeat_share(.98, 1.2, .10, 60, &changes) == 0 && changes == 0, "a game at its limit never gets them");
    double hidden = repeat_share(.60, 1.1, .05, 120, &changes);
    printf("time of the GPU not visible before: %.1f%% of the frames repeated, %d changes in 120 s\n", hidden * 100, changes);
    check(hidden < .02 && changes <= 14, "failing attempts become rare");
    double around = repeat_share(.62, .72, .45, 120, &changes);
    printf("back and forth around the limit: %.1f%% repeated, %d changes in 120 s\n", around * 100, changes);
    check(changes <= 14, "no flutter around the limit");
    puts("PASS FPS fallback divisors and 60/120 Hz vsync grid cases, displays 2% slower and faster than reported");
    return 0;
}
