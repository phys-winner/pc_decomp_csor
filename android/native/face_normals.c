/* 0x5ED520 (thunk 0x40B73A) cdecl (mesh, normals): the unit normals of all faces of a mesh.
 *   edges = corner 1 - corner 0 and corner 2 - corner 0, normal = second x first, normal *= 1 / (length + 2^-23)
 * Four faces at a time. A product of two floats is exact in double, so the fused operations round as the original's sums do.
 * The normals are an array of their own, apart from the corners and the face list. Switch 0040B73A; 005ED520 belongs to the
 * older version in hot_x87.c, which follows the original instruction by instruction. */
#include "engine_math.h"

void sub_0060E030(void);
void cryo_face_normals(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { FACE = 32 };         /* bytes of a face, its three corners first (u16) */

MATH void edges(const float *corners, const uint8_t *face, float32x4_t *first, float32x4_t *second)
{
    const uint16_t *number = (const uint16_t *)face;
    float32x4_t start = load_xyz(corners + 3 * number[0]);
    *first = vsubq_f32(load_xyz(corners + 3 * number[1]), start);
    *second = vsubq_f32(load_xyz(corners + 3 * number[2]), start);
}

/* a * b - c * d in double, rounded to float */
MATH float32x4_t difference(float32x4_t a, float32x4_t b, float32x4_t c, float32x4_t d)
{
    float64x2_t low = vfmsq_f64(vmulq_f64(vcvt_f64_f32(vget_low_f32(a)), vcvt_f64_f32(vget_low_f32(b))), vcvt_f64_f32(vget_low_f32(c)), vcvt_f64_f32(vget_low_f32(d)));
    float64x2_t high = vfmsq_f64(vmulq_f64(vcvt_high_f64_f32(a), vcvt_high_f64_f32(b)), vcvt_high_f64_f32(c), vcvt_high_f64_f32(d));
    return vcvt_high_f32_f64(vcvt_f32_f64(low), high);
}

/* (a * a + b * b) + c * c */
MATH float32x4_t squares(float32x4_t a, float32x4_t b, float32x4_t c)
{
    float64x2_t al = vcvt_f64_f32(vget_low_f32(a)), ah = vcvt_high_f64_f32(a), bl = vcvt_f64_f32(vget_low_f32(b)), bh = vcvt_high_f64_f32(b);
    float64x2_t cl = vcvt_f64_f32(vget_low_f32(c)), ch = vcvt_high_f64_f32(c);
    float64x2_t low = vfmaq_f64(vfmaq_f64(vmulq_f64(al, al), bl, bl), cl, cl), high = vfmaq_f64(vfmaq_f64(vmulq_f64(ah, ah), bh, bh), ch, ch);
    return vcvt_high_f32_f64(vcvt_f32_f64(low), high);
}

/* 1 / (length + 2^-23) */
MATH float32x4_t inverse(float32x4_t length)
{
    const float64x2_t one = vdupq_n_f64(1.0), tiny = vdupq_n_f64(0x1p-23);
    return vcvt_high_f32_f64(vcvt_f32_f64(vdivq_f64(one, vaddq_f64(vcvt_f64_f32(vget_low_f32(length)), tiny))), vdivq_f64(one, vaddq_f64(vcvt_high_f64_f32(length), tiny)));
}

void cryo_face_normals(void)
{
    uint32_t entry = g_esp, mesh = MEM32(entry + 4), count = MEM32(mesh + 0xE4), i = 0;
    const uint8_t *face = GPTR(MEM32(mesh + 0x274));
    const float *corners = (const float *)GPTR(MEM32(mesh + 0x2A4));
    float *to = (float *)GPTR(MEM32(entry + 8));
    while (i < count) {
        float32x4_t e[4], f[4];
        uint32_t n = count - i < 4 ? count - i : 4;
        for (uint32_t k = 0; k < n; ++k) edges(corners, face + FACE * k, &e[k], &f[k]);
        for (uint32_t k = n; k < 4; ++k) e[k] = f[k] = vdupq_n_f32(0.0f);
        float32x4_t e0 = vzip1q_f32(e[0], e[2]), e1 = vzip1q_f32(e[1], e[3]), e2 = vzip2q_f32(e[0], e[2]), e3 = vzip2q_f32(e[1], e[3]);
        float32x4_t f0 = vzip1q_f32(f[0], f[2]), f1 = vzip1q_f32(f[1], f[3]), f2 = vzip2q_f32(f[0], f[2]), f3 = vzip2q_f32(f[1], f[3]);
        float32x4_t ex = vzip1q_f32(e0, e1), ey = vzip2q_f32(e0, e1), ez = vzip1q_f32(e2, e3), fx = vzip1q_f32(f0, f1), fy = vzip2q_f32(f0, f1), fz = vzip1q_f32(f2, f3);
        float32x4_t x = difference(fz, ey, fy, ez), y = difference(ez, fx, fz, ex), z = difference(ex, fy, fx, ey);
        float32x4_t length = squares(y, x, z);
        if (vminvq_u32(vcleq_f32(length, vdupq_n_f32(3.4028234663852886e38f)))) length = vsqrtq_f32(length);
        else {
            float each[4];
            vst1q_f32(each, length);
            for (uint32_t k = 0; k < 4; ++k) {
                g_esp = entry - 0x38;
                fp_push((double)each[k]);
                RECOMP_CALL(sub_0060E030);
                each[k] = (float)fp_pop();
            }
            length = vld1q_f32(each);
        }
        length = inverse(length);
        x = vmulq_f32(x, length); y = vmulq_f32(y, length); z = vmulq_f32(z, length);
        if (n == 4) vst3q_f32(to, ((float32x4x3_t){{x, y, z}}));
        else {
            float rest[12];
            vst3q_f32(rest, ((float32x4x3_t){{x, y, z}}));
            for (uint32_t k = 0; k < 3 * n; ++k) to[k] = rest[k];
        }
        i += n; face += FACE * 4; to += 12;
    }
    if (count) g_eax = count;
    g_esp = entry + 4;
}
