/* Which faces of a mesh a light reaches:
 *   0x4C8E20 (thunk 0x4013C5) thiscall (mesh, list)   appends the numbers of the faces to a list, how many in eax
 *   0x490560 (thunk 0x403ED6) thiscall (box)          1 when a box is on the outer side of one of six planes
 * Per face the original asks: not seen yet (a bitset), the flags, the sphere of the face within the light's radius, the side,
 * and with one or two volumes set, whether all four corners are outside of a plane.
 * 0x4C8E20 has its own switch, 004C8E20. 004013C5 belongs to the older version in hot_x87.c, which is off by default. */
#include "planes.h"

void sub_00403ED6__lifted(void);
void sub_0060E030(void);
void sub_004078B5(void);
void cryo_light_faces(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { SEEN = 0xB90020, FACE = 52 };
#define FLOAT(va) (*(const float *)GPTR(va))
#define FLOATS(va) ((const float *)GPTR(va))

void sub_00403ED6(void)
{
    if (!cryo_native_on(0x00403ED6u)) { sub_00403ED6__lifted(); return; }
    const float *box = FLOATS(MEM32(g_esp + 4));
    g_eax = (uint32_t)box_outside(FLOATS(g_ecx), load_xyz(box), load_xyz(box + 3));
    g_esp += 8;
}

struct quad { float64x2_t low[3], high[3]; };        /* x, y, z of the corners 0 and 1, 2 and 3 */

MATH void load_quad(struct quad *q, const float *vertices, const uint8_t *face, float32x4_t offset)
{
    float32x4_t p[4];
    for (int i = 0; i < 4; ++i) p[i] = vaddq_f32(load_xyz(vertices + 3 * ((const uint16_t *)face)[i]), offset);
    float32x4_t a = vzip1q_f32(p[0], p[1]), b = vzip1q_f32(p[2], p[3]), c = vzip2q_f32(p[0], p[1]), d = vzip2q_f32(p[2], p[3]);
    q->low[0] = vcvt_f64_f32(vget_low_f32(a)); q->low[1] = vcvt_high_f64_f32(a); q->low[2] = vcvt_f64_f32(vget_low_f32(c));
    q->high[0] = vcvt_f64_f32(vget_low_f32(b)); q->high[1] = vcvt_high_f64_f32(b); q->high[2] = vcvt_f64_f32(vget_low_f32(d));
}

/* 0x4C7200 inverted: all four corners on or below one of the planes. The products are exact in double, so fused sums round the same. */
MATH int quad_outside(const float *plane, const struct quad *q)
{
    for (int i = 0; i < 6; ++i, plane += 4) {
        float32x4_t n = vld1q_f32(plane);
        float64x2_t xy = vcvt_f64_f32(vget_low_f32(n)), z = vcvt_high_f64_f32(n);
        float64x2_t low = vfmaq_laneq_f64(vfmaq_laneq_f64(vmulq_laneq_f64(q->low[0], xy, 0), q->low[1], xy, 1), q->low[2], z, 0);
        float64x2_t high = vfmaq_laneq_f64(vfmaq_laneq_f64(vmulq_laneq_f64(q->high[0], xy, 0), q->high[1], xy, 1), q->high[2], z, 0);
        float32x4_t distance = vsubq_f32(vcvt_high_f32_f64(vcvt_f32_f64(low), high), vdupq_laneq_f32(n, 3));
        if (vminvq_u32(vcleq_f32(distance, vdupq_n_f32(0.0f)))) return 1;
    }
    return 0;
}

/* thiscall (mesh, list), jumped to by sub_004013C5 in hot_x87.c */
void cryo_light_faces(void)
{
    uint32_t entry = g_esp, light = g_ecx, mesh = MEM32(entry + 4), list = MEM32(entry + 8), found = 0;
    uint32_t model = MEM8(mesh + 0x48) & 2 ? MEM32(mesh + 0x44) : 0;
    uint32_t first = MEM8(mesh + 0x6A) ? MEM32(light + 0x34C) : 0, second = MEM8(mesh + 0x69) ? MEM32(light + 0x354) : 0;
    float32x4_t offset = load_xyz(FLOATS(model + 0xEC));
    g_eax = 0;
    if (first || second) {
        float32x4_t low = vaddq_f32(load_xyz(FLOATS(mesh + 0x50)), offset), high = vaddq_f32(load_xyz(FLOATS(mesh + 0x5C)), offset);
        if ((first && box_outside(FLOATS(first), low, high)) || (second && box_outside(FLOATS(second), low, high))) { g_esp = entry + 12; return; }
    }
    int32_t count = (int32_t)MEM32(mesh + 8);
    if (count > 0) {
        const uint16_t *numbers = (const uint16_t *)GPTR(MEM32(mesh));
        uint32_t *seen = (uint32_t *)GPTR(MEM32(SEEN));
        const uint8_t *faces = GPTR(MEM32(model + 0x190));
        const float *spheres = FLOATS(MEM32(model + 0x1E4)), *vertices = FLOATS(MEM32(model + 0x188));
        uint32_t need = MEM32(light + 0x2EC), look = MEM32(light + 0x2E8) | 0x22, never = look & need;    /* never: no face can pass */
        look |= need;
        float32x4_t position = load_xyz(FLOATS(light + 0x314));
        double radius = FLOAT(light + 0x310);
        enum { AHEAD = 8 };                     /* the records of the faces are the misses of this loop */
        for (int32_t i = 0; i < count && i < AHEAD; ++i) __builtin_prefetch(faces + FACE * numbers[i] + 0x24);
        for (int32_t i = 0; i < count; ++i) {
            if (i < count - AHEAD) __builtin_prefetch(faces + FACE * numbers[i + AHEAD] + 0x24);
            uint32_t number = numbers[i], bit = 1u << (number & 31), flags, room;
            if (seen[number >> 5] & bit) continue;
            seen[number >> 5] |= bit;
            const uint8_t *face = faces + FACE * number;
            flags = *(const uint32_t *)(face + 0x24);
            if ((flags & look) != need || never) continue;
            /* A sphere occupies four floats. Use one load for both the
             * centre and the radius. The dot products use only xyz. */
            float32x4_t sphere = vld1q_f32(spheres + 4 * number);
            float32x4_t way = vsubq_f32(position, vaddq_f32(sphere, offset));
            float length = dot_xyz(way, way);
            if (length <= 3.4028234663852886e38f) length = sqrtf(length);
            else {
                g_esp = entry - 0x9C;
                fp_push((double)length);
                RECOMP_CALL(sub_0060E030);
                length = (float)fp_pop();
            }
            if (vgetq_lane_f32(sphere, 3) + radius < length) continue;
            /* The flags follow the normal within the same face record. */
            if (!(flags & 0x1000) && (flags & 0x700 ? FLOAT(0x681714) : 0.0f) > dot_xyz(vdivq_f32(way, vdupq_n_f32(length)), vld1q_f32((const float *)(face + 0x18)))) continue;
            if (first || second) {
                struct quad q;
                load_quad(&q, vertices, face, offset);
                if ((first && quad_outside(FLOATS(first), &q)) || (second && quad_outside(FLOATS(second), &q))) continue;
            }
            room = MEM32(list + 8);
            if ((int32_t)room < (int32_t)MEM32(list + 4)) {
                MEM32(list + 8) = room + 1;
                MEM16(MEM32(list) + 2 * room) = (uint16_t)number;
            } else {
                MEM32(entry - 0x80) = number;
                g_esp = entry - 0x9C;
                PUSH32(g_esp, entry - 0x80);
                g_ecx = list;
                RECOMP_CALL(sub_004078B5);
            }
            ++found;
        }
    }
    g_eax = found;
    g_esp = entry + 12;
}
