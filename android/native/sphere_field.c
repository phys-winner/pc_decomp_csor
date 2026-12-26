/* 0x538290 (vtable; own symbol) thiscall char (place, float *strength, float *direction, float radius), ret 0x10: is a sphere within the reach of
 * a field of force? this: +4 centre, +0x18 strength, +0x20 reach, +0x24 the same strength everywhere. direction = place - centre in any case;
 * the strength falls to 0 from an eighth of the reach outwards. Asked for each body and each model by 0x537180, 1.4 % of the game thread in
 * bios51. Rounded to float where the original stores floats, in double between that. */
#include "engine_math.h"

void sub_00538290__lifted(void);
unsigned cryo_sphere_hits;              /* for the check of field_scan.c */

void sub_00538290(void)
{
    const uint32_t S = g_esp, self = g_ecx, out = MEM32(S + 8);
    const float32x4_t v = vsubq_f32(load_xyz((const float *)GPTR(MEM32(S + 4))), load_xyz((const float *)GPTR(self + 4)));
    const double x = vgetq_lane_f32(v, 0), y = vgetq_lane_f32(v, 1), z = vgetq_lane_f32(v, 2);
    const float square = (float)(y * y + x * x + z * z);
    if (!cryo_native_on(0x00538290u) || !(square >= 0.0f) || g_fpu_cw != 0x027F) { sub_00538290__lifted(); return; }     /* a NaN: the CRT's error path */
    store_xyz((float *)GPTR(MEM32(S + 12)), v);
    const float distance = (float)((double)sqrtf(square) - (double)MEMF(S + 16)), reach = MEMF(self + 0x20);
    g_esp = S + 20;
    if (reach < distance) { g_eax &= ~0xFFu; return; }
    const float strength = MEMF(self + 0x18), full = MEM8(self + 0x24) ? reach : (float)((double)reach * 0.125);
    MEMF(out) = full < distance ? (float)(((double)reach - (double)distance) * (double)strength / ((double)reach - (double)full)) : strength;
    g_eax = (g_eax & ~0xFFu) | 1;
    ++cryo_sphere_hits;
}
