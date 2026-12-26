/* Cryostasis' quantized DXGI ramp, fitted only when SetGammaControl changes it. */
#ifndef R10_GAMMA_H
#define R10_GAMMA_H
#include <math.h>
#include <stddef.h>

typedef struct r10_gamma {
    float scale, power, offset, error;
    int g, b, exact;
} r10_gamma;

static inline float r10_gamma_clamp(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static inline float r10_gamma_value(r10_gamma c, float x)
{
    return r10_gamma_clamp((x > 0 ? c.scale * powf(x, c.power) : 0) + c.offset);
}

/* x[count], rgb[count][3]: DXGI's x86 FLOAT arrays, no native pointers or padding.
 * Integer candidates are ranked against the quantized ramp, rather than its smooth
 * approximation: adjacent g values can both be within one table step. */
static inline r10_gamma r10_gamma_recover(const float *x, const float *rgb, unsigned count)
{
    r10_gamma identity = { 1, 1, 0, 0, 0, 0, 0 }, best = identity;
    if (!x || !rgb || count < 3 || count > 1025) return identity;
    unsigned anchor = count;
    for (unsigned i = 0; i < count; ++i) {
        if (!isfinite(x[i]) || x[i] < 0 || x[i] > 1 || (i && x[i] <= x[i-1])) return identity;
        for (unsigned ch = 0; ch < 3; ++ch)
            if (!isfinite(rgb[3*i+ch]) || rgb[3*i+ch] < 0 || rgb[3*i+ch] > 1) return identity;
        if (rgb[3*i+1] > 0 && rgb[3*i+1] < 1) anchor = i;
    }
    double best_score = 1e30;
    if (anchor < count) for (int g = -254; g <= 254; ++g) {
        float p = 1.f + g / 1024.f;
        double v = pow(255.0 * x[anchor], p);
        int b = (int)lround((255.0 * rgb[3*anchor+1] - floor(v)) / 128.0);
        r10_gamma c = { powf(255.f, g / 1024.f), p, 128.f * b / 255.f, 0, g, b, 1 };
        int plausible = 1;
        for (unsigned j = 1; j <= 4; ++j) {
            unsigned at = (count - 1) * j / 4;
            if (fabsf(r10_gamma_value(c, x[at]) - rgb[3*at+1]) > 1.01f / 255.f) { plausible = 0; break; }
        }
        if (!plausible) continue;
        double score = 0;
        unsigned i;
        for (i = 0; i < count; ++i) {
            float smooth = r10_gamma_value(c, x[i]);
            float err = fabsf(smooth - rgb[3*i+1]);
            if (err > 1.01f / 255.f) break;
            if (err > c.error) c.error = err;
            double table = r10_gamma_clamp((float)((floor(pow(255.0 * x[i], p)) + 128.0*b) / 255.0));
            double delta = table - rgb[3*i+1];
            score += delta * delta;
            if (score > best_score) break;
        }
        if (i == count && score < best_score) { best = c; best_score = score; }
    }
    if (best_score < 1e30) return best;

    /* Unrecognized ramps: least squares in S*x^P+B, with bounded P and finite
     * coefficients. Endpoints that are clipped do not constrain the linear fit. */
    if (anchor == count) {
        /* Fully clipped ramps carry no recoverable integer g/b. */
        int constant = 1;
        for (unsigned i = 1; i < count; ++i) if (rgb[3*i+1] != rgb[1]) constant = 0;
        if (constant) { best.scale = 0; best.offset = rgb[1]; return best; }
    }
    best_score = 1e30;
    for (int k = 32; k <= 384; ++k) {
        float p = k / 128.f;
        double a = 0, aa = 0, y = 0, ay = 0, n = 0;
        for (unsigned i = 0; i < count; ++i) if (rgb[3*i+1] > 0 && rgb[3*i+1] < 1) {
            double t = pow(x[i], p), v = rgb[3*i+1];
            a += t; aa += t*t; y += v; ay += t*v; n += 1;
        }
        double det = n*aa - a*a;
        if (det < 1e-12) continue;
        double s = (n*ay-a*y)/det, b = (y-s*a)/n;
        if (!isfinite(s) || !isfinite(b) || s < 0 || s > 16 || fabs(b) > 16) continue;
        r10_gamma c = { (float)s, p, (float)b, 0, 0, 0, 0 };
        double score = 0;
        for (unsigned i = 0; i < count; ++i) {
            float e = fabsf(r10_gamma_value(c, x[i])-rgb[3*i+1]);
            score += e*e;
            if (e > c.error) c.error = e;
        }
        if (score < best_score) { best_score = score; best = c; }
    }
    return best;
}
#endif
