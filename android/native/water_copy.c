/* 0x5D3E10 (own symbol) thiscall float *(from), ret 4: copies one state of a water surface, 196 records of 9 floats, 28 of 21, 196 bytes and
 * one. 1.2 % of the game thread in bios51. The original goes through the x87, which makes a signalling NaN a quiet one; so does this. */
#include "native_rt.h"
#include <arm_neon.h>
#include <string.h>

void sub_005D3E10__lifted(void);

enum { FLOATS = 196 * 9 + 28 * 21, BYTES = 4 * FLOATS + 197 };
_Static_assert(FLOATS % 4 == 0 && 4 * FLOATS == 0x24C0, "size of a state");

void sub_005D3E10(void)
{
    const uint32_t S = g_esp, to = g_ecx, from = MEM32(S + 4);
    if (!cryo_native_on(0x005D3E10u) || to - from < BYTES || from - to < BYTES) { sub_005D3E10__lifted(); return; }
    const float *a = (const float *)GPTR(from);
    float *b = (float *)GPTR(to);
    for (int i = 0; i < FLOATS; i += 4) {
        const float32x4_t v = vld1q_f32(a + i);
        vst1q_u32((uint32_t *)(b + i), vorrq_u32(vreinterpretq_u32_f32(v), vbicq_u32(vdupq_n_u32(0x00400000u), vceqq_f32(v, v))));
    }
    memcpy(b + FLOATS, a + FLOATS, BYTES - 4 * FLOATS);
    g_eax = to;
    g_esp = S + 8;
}
