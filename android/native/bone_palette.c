/* 0x496950 (thunk 0x40A59C) thiscall (-, mesh, part): the bones of a part of a skinned mesh as shader constants.
 * This: up to 256 bones of two rows of 4 floats at +0, the picked rows at +0x24C4, their number at +0x34C4. The mesh lists the bones of
 * part p, one byte each, at +0x1300 + 0x80 p, their number is at +0x1C00 + 4 p. */
#include "native_rt.h"
#include <arm_neon.h>

void sub_0040A59C__lifted(void);

void sub_0040A59C(void)
{
    uint32_t self = g_ecx, mesh = MEM32(g_esp + 8), part = MEM32(g_esp + 12);
    int32_t count = (int32_t)MEM32(mesh + 0x1C00 + 4 * part);
    if (!cryo_native_on(0x0040A59Cu) || count > 128) { sub_0040A59C__lifted(); return; }
    if (count < 0) count = 0;
    const uint8_t *bone = GPTR(mesh + 0x80 * (part + 0x26));
    const float *rows = GPTR(self);
    float *to = GPTR(self + 0x24C4);
    for (int32_t i = 0; i < count; ++i, to += 8) vst1q_f32_x2(to, vld1q_f32_x2(rows + 8 * bone[i]));
    MEM32(self + 0x34C4) = 2 * (uint32_t)count;
    g_esp += 16;
}
