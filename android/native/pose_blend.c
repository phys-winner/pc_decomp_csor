/* Blending of two poses. A pose has 28 bytes per bone, a position and a quaternion {x, y, z, w}, and extra tracks of 3 floats.
 *   0x454190 (thunk 0x401C30) thiscall (to, a, b, weight)     b + (a - b) * weight for positions and tracks (0x420D90); the quaternions
 *             go from b to a along the sphere (0x421670), or straight when they are close, and are normalised (0x452C10)
 *   0x452E00 (thunk 0x40367A) thiscall (pose, matrices, positions)    a 3x3 matrix (0x41C4C0) and the position of every bone
 *   0x41C4C0 (thunk 0x402D01) cdecl (quaternion, matrix)
 * The arc cosine stays a guest call, it is needed for quaternions further apart than 8 degrees only. */
#include "engine_math.h"
#include "crt_trig.h"

void sub_00401C30__lifted(void);
void sub_0040367A__lifted(void);
void sub_00402D01__lifted(void);
void sub_0060E130(void);
void sub_0060E030(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { BONES = 0x108, TRACKS = 0x10C, HAS_TRACKS = 0x11B, BONE = 28 };
#define FLOATS(va) ((float *)GPTR(va))

MATH double dot_4(float32x4_t a, float32x4_t b)
{
    float64x2_t low = vmulq_f64(vcvt_f64_f32(vget_low_f32(a)), vcvt_f64_f32(vget_low_f32(b))), high = vmulq_f64(vcvt_high_f64_f32(a), vcvt_high_f64_f32(b));
    return (vaddvq_f64(low) + vgetq_lane_f64(high, 0)) + vgetq_lane_f64(high, 1);
}

/* 0x421670; frame is an unused place on the guest's stack */
MATH float32x4_t between(float32x4_t from, float32x4_t to, float weight, uint32_t frame)
{
    float together = (float)dot_4(from, to), first, second;
    if (together < 0.0f) { together = -together; to = vnegq_f32(to); }
    if (1.0 - together > *(const double *)GPTR(0x67A328)) {
        g_esp = frame;
        fp_push((double)together);
        RECOMP_CALL(sub_0060E130);
        float angle = (float)fp_pop(), whole = (float)crt_sine(angle);
        first = (float)crt_sine((float)((1.0 - weight) * angle)) / whole;
        second = (float)crt_sine(angle * weight) / whole;
    } else {
        first = (float)(1.0 - weight);
        second = weight;
    }
    return vaddq_f32(vmulq_n_f32(from, first), vmulq_n_f32(to, second));
}

void sub_00401C30(void)
{
    uint32_t entry = g_esp, self = g_ecx, to = MEM32(entry + 4), a = MEM32(entry + 8), b = MEM32(entry + 12), bones = MEM32(self + BONES);
    float weight = *FLOATS(entry + 16);
    if (!cryo_native_on(0x00401C30u) || !(fabsf(weight) <= 1000.0f) || !crt_trig_sse2()) { sub_00401C30__lifted(); return; }
    for (uint32_t i = 0; i < bones; ++i) {
        float *out = FLOATS(MEM32(to + 4) + BONE * i);
        const float *pa = FLOATS(MEM32(a + 4) + BONE * i), *pb = FLOATS(MEM32(b + 4) + BONE * i);
        float32x4_t start = load_xyz(pb), turn = vld1q_f32(pb + 3), end = vld1q_f32(pa + 3);
        store_xyz(out, vaddq_f32(start, vmulq_n_f32(vsubq_f32(load_xyz(pa), start), weight)));
        turn = between(turn, end, weight, entry - 0xA0);
        float length = (float)dot_4(turn, turn);
        if (length <= 3.4028234663852886e38f) length = sqrtf(length);
        else {
            /* the original's error path; the values before it are in place already */
            vst1q_f32(out + 3, turn);
            g_esp = entry - 0x60;
            fp_push((double)length);
            RECOMP_CALL(sub_0060E030);
            length = (float)fp_pop();
        }
        vst1q_f32(out + 3, vmulq_n_f32(turn, (float)(1.0 / (length + 0x1p-23))));
    }
    if (MEM8(self + HAS_TRACKS) && MEM32(to + 8) && MEM32(b + 8) && MEM32(a + 8)) {
        uint32_t tracks = MEM32(self + TRACKS);
        float *out = FLOATS(MEM32(to + 8));
        const float *pa = FLOATS(MEM32(a + 8)), *pb = FLOATS(MEM32(b + 8));
        for (uint32_t i = 0; i < tracks; ++i, out += 3, pa += 3, pb += 3) {
            float32x4_t start = load_xyz(pb);
            store_xyz(out, vaddq_f32(start, vmulq_n_f32(vsubq_f32(load_xyz(pa), start), weight)));
        }
    }
    g_esp = entry + 20;
}

/* 0x41C4C0 */
MATH void matrix_of(const float *q, float *m)
{
    float x = q[0], y = q[1], z = q[2], w = q[3], x2 = x + x, y2 = y + y, z2 = z + z;
    float xx = x * x2, xy = x * y2, xz = x * z2, yy = y * y2, yz = y * z2, zz = z * z2, wx = x2 * w, wy = y2 * w, wz = z2 * w;
    m[0] = (float)(1.0 - ((double)zz + yy)); m[1] = xy - wz; m[2] = wy + xz;
    m[3] = xy + wz; m[4] = (float)(1.0 - ((double)zz + xx)); m[5] = yz - wx;
    m[6] = xz - wy; m[7] = wx + yz; m[8] = (float)(1.0 - ((double)xx + yy));
}

void sub_00402D01(void)
{
    if (!cryo_native_on(0x00402D01u)) { sub_00402D01__lifted(); return; }
    uint32_t to = MEM32(g_esp + 8);
    matrix_of(FLOATS(MEM32(g_esp + 4)), FLOATS(to));
    g_eax = to;
    g_esp += 4;
}

void sub_0040367A(void)
{
    if (!cryo_native_on(0x0040367Au)) { sub_0040367A__lifted(); return; }
    uint32_t bones = MEM32(g_ecx + BONES), matrix = MEM32(g_esp + 8), place = MEM32(g_esp + 12);
    if (bones) {
        const float *bone = FLOATS(MEM32(MEM32(g_esp + 4) + 4));
        for (uint32_t i = 0; i < bones; ++i, bone += BONE / 4) {
            matrix_of(bone + 3, FLOATS(matrix + 36 * i));
            store_xyz(FLOATS(place + 12 * i), load_xyz(bone));
        }
    }
    g_esp += 16;
}
