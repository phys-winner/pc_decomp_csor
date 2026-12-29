/* Soft aim for relative look only. No synthetic deltas, no camera writes. */
#ifndef CRYO_AIM_ASSIST_H
#define CRYO_AIM_ASSIST_H
#include <math.h>
#include <stdint.h>

typedef struct {
    float x, y;                 /* right and down, in radii of the assist cone */
    uint64_t stamp;              /* monotonic ns, zero if no target */
    int melee;
    float pitch_per_yaw;         /* signed pitch/yaw per mouse count */
} cryo_aim_target_t;

static inline int cryo_aim_enemy(uint32_t type, uint32_t state, float health)
{
    /* characters.cfg and g_consts.s. Exclude clones, corpses, hands, heads,
     * and story characters. Only the normal, living state can slow a turn. */
    return state == 1 && isfinite(health) && health > 0.f &&
        (type == 54 || (type >= 165 && type <= 189 && type != 166 && type != 183 && type != 185));
}

static inline float cryo_aim_dot(const float *a, const float *b)
{
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

/* Project the torso into the last view. A vertical interval keeps small
 * animation bobs from moving the assistance away from a close opponent. */
static inline void cryo_aim_consider(cryo_aim_target_t *best, uint64_t now,
                                    const float eye[3], const float axes[9], float zoom,
                                    const float box[6])
{
    for (int i=0; i<3; ++i)
        if (!(box[i+3] >= box[i]) || !isfinite(box[i+3] - box[i])) return;
    float height = box[4] - box[1];
    if (height <= 0.f || !isfinite(zoom) || zoom <= 0.f) return;
    float d[] = { (box[0]+box[3])*.5f - eye[0], box[1]+.62f*height - eye[1],
                  (box[2]+box[5])*.5f - eye[2] };
    float depth = -cryo_aim_dot(d, axes+6);
    if (!(depth > 10.f && depth < 3500.f)) return;
    float close = fminf(1.f, fmaxf(0.f, (350.f - depth) / 200.f));
    float radius = depth * (.115f + .225f * close) / fmaxf(1.f, zoom);
    float x = cryo_aim_dot(d, axes) / radius;
    float y = -cryo_aim_dot(d, axes+3);
    float interval = height * (.08f + .12f * close) * fabsf(axes[4]);
    y = (y - fminf(interval, fmaxf(-interval, y))) / radius;
    float score = x*x + y*y;
    if (score < 1.f && (!best->stamp || score < best->x*best->x + best->y*best->y))
        *best = (cryo_aim_target_t){ .x=x, .y=y, .stamp=now, .melee=close > .5f };
}

/* Use one positive multiplier, preserving direction and the axis ratio.
 * Speed up slightly on approach, ease off near the centre.
 * The player can always turn away or flick through at full speed. */
static inline float cryo_aim_gain(cryo_aim_target_t t, uint64_t now,
                                  float dx, float dy, float effort)
{
    if (!t.stamp || now - t.stamp >= UINT64_C(200000000) || !(effort < 1.f) ||
        (dx == 0.f && dy == 0.f) || dx*t.x + dy*t.y < 0.f) return 1.f;
    float r2 = t.x*t.x + t.y*t.y;
    if (!(r2 < 1.f)) return 1.f;
    float r = sqrtf(r2);
    float gain = (t.melee ? .37f : .45f) * (1.f - r) * (2.5f*r - 1.f);
    return 1.f + gain * fminf(1.f, (1.f - effort)*3.f);
}
#endif
