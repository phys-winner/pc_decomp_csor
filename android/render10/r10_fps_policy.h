#ifndef R10_FPS_POLICY_H
#define R10_FPS_POLICY_H

#include <math.h>

static inline int r10_fps_divisor_policy(float refresh, float wanted, int override_mode,
                                         int override_divisor)
{
    if (!(refresh > 0.0f) || !(wanted > 0.0f)) return 1;
    int nearest = 1, exact_short = 0, exact_long = 0;
    float best_error = fabsf(refresh - wanted);
    for (int divisor = 1; divisor <= 12; ++divisor) {
        float candidate = refresh / (float)divisor;
        float error = fabsf(candidate - wanted);
        if (error < best_error || (error == best_error && divisor > nearest)) {
            nearest = divisor;
            best_error = error;
        }
        if (error <= fmaxf(0.0001f, wanted * 0.005f)) {
            if (divisor <= 3) { if (!exact_short || divisor < exact_short) exact_short = divisor; }
            else if (!exact_long || divisor < exact_long) exact_long = divisor;
        }
    }
    int best = exact_short ? exact_short : exact_long ? exact_long : nearest;
    if (override_mode > 0 && override_divisor >= 1 && override_divisor <= 12 &&
        fabsf((float)override_mode - refresh) < 0.51f &&
        fabsf(refresh / (float)override_divisor - wanted) <= fmaxf(0.0001f, wanted * 0.005f))
        best = override_divisor;
    return best;
}

#endif
