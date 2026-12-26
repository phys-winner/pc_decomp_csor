/* 0x4FD3D0 (thunk 0x407D6A) cdecl (model, unused): the box of all vertices of a model whose vertices moved in this frame.
 * Nothing when the box is there already (+0x41C) or the model did not move (+0x41A). +0x44 number, +0x188 vertices (three floats),
 * +0x8C box. The original calls 0x4FCED0 for each vertex; 3 % of the game thread in bios51. 0x4012F8 then makes the two larger boxes. */
#include "engine_math.h"

void sub_00407D6A__lifted(void);
void sub_004012F8(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

void sub_00407D6A(void)
{
    const uint32_t S = g_esp, model = MEM32(S + 4), box = model + 0x8C, points = MEM32(model + 0x188);
    const int32_t n = (int32_t)MEM32(model + 0x44);
    /* vertices that are the box itself or the fields above: as in the original, one after the other */
    if (!cryo_native_on(0x00407D6Au) || (n > 0 && points - model < 0x420u) || (n > 0 && model - points < 12ull * (uint32_t)n)) { sub_00407D6A__lifted(); return; }
    if (MEM8(model + 0x41C) || !MEM8(model + 0x41A)) { g_esp = S + 4; return; }
    MEM8(model + 0x41C) = 1;
    float32x4_t low = vdupq_n_f32(1024000.0f), high = vdupq_n_f32(-1024000.0f);
    const uint8_t *p = GPTR(points);
    for (int32_t i = 0; i < n; ++i, p += 12) grow_box(&low, &high, load_xyz((const float *)p));
    store_xyz((float *)GPTR(box), low);
    store_xyz((float *)GPTR(box + 12), high);
    PUSH32(g_esp, model);
    RECOMP_CALL(sub_004012F8);
    g_esp = S + 4;
}
