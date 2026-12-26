/* PhysX: sub_181B0760 turns a unit normal into the rotation from the x axis to it, sub_181A9A20 (a virtual getter) moves a point and
 * its normal into the frame of a body and returns position and rotation. Most of the original's time went through the x87 stack in
 * memory and the error exit of _CIasin, which the inexact flag of the status word triggers on every call.
 *
 * Doubles and roundings to float as in the original. Not kept: dead stack, flags, ecx, edx, NaN payloads and the sticky exception
 * bits of the x87 status word (the CRT reads them only to take that exit, the results do not depend on it). */
#include "native_rt.h"
#include <math.h>

extern void sub_181B0760__lifted(void);
extern void sub_181A9A20__lifted(void);
extern void sub_18289970(void);     /* _CIasin: st0 -> st0 */

#define F32(p) (*(float *)ADDR(p))
static inline void push(uint32_t v) { g_esp -= 4; MEM32(g_esp) = v; }

/* arc sine of 0..1. The CRT takes its x87 way unless it found SSE2 and the control words are the usual ones. */
static double arc_sine(double x)
{
    if ((!MEM32(0x18305F68) || (g_mxcsr & 0x7F80) != 0x1F80 || (g_fpu_cw & 0x7F) != 0x7F) && x <= 1)
        return x < 1 ? atan2(x, sqrt((1 + x) * (1 - x))) : 1.57079632679489661923;
    g_esp -= 0x100;
    fp_push(x); push(RECOMP_RETADDR);
    sub_18289970();
    g_esp += 0x100;
    return fp_pop();
}

static void rotation_to(const float *normal, float *q)
{
    if (normal[0] > 0.9999f) { q[0] = q[1] = q[2] = 0; q[3] = 1; return; }
    if (normal[0] < -0.9999f) { q[0] = q[2] = q[3] = 0; q[1] = 1; return; }
    const double y = normal[1], z = -(double)normal[2], length = sqrt(y * y + z * z), scale = 1.0 / length;
    const float zero = (float)(0.0 * scale), ay = (float)(z * scale), az = (float)(y * scale);
    double angle = arc_sine(1.0 < length ? 1.0 : length);
    if (0.0 > normal[0]) angle = 3.1415927410125732421875 - angle;
    angle *= 0.5;
    const double s = sin(angle);
    q[0] = (float)(zero * s); q[1] = (float)(s * ay); q[2] = (float)(s * az); q[3] = (float)cos(angle);
}

void sub_181B0760(void)             /* cdecl (rotation, normal), eax: the rotation */
{
    const uint32_t out = MEM32(g_esp + 4), in = MEM32(g_esp + 8);
    if (!cryo_native_on(0x181B0760u)) { sub_181B0760__lifted(); return; }
    float q[4];
    rotation_to((const float *)ADDR(in), q);
    for (uint32_t k = 0; k < 4; ++k) F32(out + 4 * k) = q[k];
    g_eax = out;
    g_esp += 4;
}

/* thiscall (float position and rotation[7]), ret 4, eax: the argument */
void sub_181A9A20(void)
{
    const uint32_t out = MEM32(g_esp + 4), owner = MEM32(g_ecx + 4), index = MEM32(g_ecx + 12);
    if (!cryo_native_on(0x181A9A20u)) { sub_181A9A20__lifted(); return; }
    const uint32_t normal = MEM32(owner + 32) + (index >> 3 << 7), point = normal + 20 + 12 * (index & 7), body = MEM32(MEM32(owner + 8) + 12);
    const float *n = (const float *)ADDR(normal), *p = (const float *)ADDR(point), *b = (const float *)ADDR(body);
    float q[4];
    if (!body) {
        for (uint32_t k = 0; k < 12; k += 4) MEM32(out + k) = MEM32(point + k);
        rotation_to(n, q);
        for (uint32_t k = 0; k < 4; ++k) F32(out + 12 + 4 * k) = q[k];
    } else {
        const double x = b[28], y = b[29], z = b[30], w = b[31];
        const double rx = (double)p[0] - b[25], ry = (double)p[1] - b[26], rz = (double)p[2] - b[27];
        const double dot = (x * rx + y * ry) + z * rz, k = 2 * w * w - 1;
        const float cx = (float)(y * rz - z * ry), cy = (float)(z * rx - x * rz), cz = (float)(x * ry - y * rx);
        const float sx = (float)((float)(cx * w) * 2.0), sz = (float)(w * cz * 2.0), pz = (float)(z * dot * 2.0);
        F32(out) = (float)((rx * k - sx) + x * dot * 2.0);
        F32(out + 4) = (float)((ry * k - (float)(cy * w) * 2.0) + y * dot * 2.0);
        F32(out + 8) = (float)((rz * k - sz) + pz);
        rotation_to(n, q);
        const double qx = q[0], qy = q[1], qz = q[2], qw = q[3], ix = -x, iy = -y, iz = -z;
        const float ux = (float)((double)(float)(qz * iy - qy * iz) + (float)(qx * w)), uy = (float)((double)(float)(qx * iz - qz * ix) + (float)(qy * w));
        const double uz = (double)(float)(qy * ix - qx * iy) + (float)(qz * w);
        F32(out + 12) = (float)(qw * ix + ux);
        F32(out + 16) = (float)(iy * qw + uy);
        F32(out + 20) = (float)(uz + (float)(qw * iz));
        F32(out + 24) = (float)(w * qw - (iz * qz + (ix * qx + iy * qy)));
    }
    g_eax = out;
    g_esp += 8;
}
