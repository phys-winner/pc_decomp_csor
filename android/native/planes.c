/* View volumes: 0x473CF0 (thunk 0x405BF0) thiscall (a, b, c) plane through three points, 0x474130 (thunk 0x4042D7) thiscall (points)
 * the six planes of a pyramid from its tip and four corners, 0x491380 (thunk 0x409C55) thiscall (box) box against six planes, in al.
 * A plane is {normal, distance}. What engine_math.h does not handle runs in the lifted body before anything was written. */
#include "planes.h"

void sub_00405BF0__lifted(void);
void sub_004042D7__lifted(void);
void sub_00409C55__lifted(void);

#define FLOATS(va) ((float *)GPTR(va))

void sub_00405BF0(void)
{
    struct plane p;
    uint32_t sp = g_esp;
    if (!cryo_native_on(0x00405BF0u) || !plane_through(load_xyz(FLOATS(MEM32(sp + 4))), load_xyz(FLOATS(MEM32(sp + 8))), load_xyz(FLOATS(MEM32(sp + 12))), &p)) {
        sub_00405BF0__lifted();
        return;
    }
    store_plane(FLOATS(g_ecx), &p);
    g_eax = sp - 0x18;
    g_esp = sp + 16;
}

void sub_004042D7(void)
{
    uint32_t sp = g_esp, at = g_ecx, points = MEM32(sp + 4);
    const float *p = FLOATS(points);
    float32x4_t corner[4] = {load_xyz(p + 3), load_xyz(p + 6), load_xyz(p + 9), load_xyz(p + 12)};
    struct plane planes[6];
    if (!cryo_native_on(0x004042D7u) || (points + 60 > at && at + 96 > points) || !pyramid_planes(load_xyz(p), corner, planes)) { sub_004042D7__lifted(); return; }
    for (int i = 0; i < 6; ++i) store_plane(FLOATS(at) + 4 * i, &planes[i]);
    g_eax = sp - 0x44;
    g_esp = sp + 8;
}

void sub_00409C55(void)
{
    const float *box = FLOATS(MEM32(g_esp + 4)), *plane = FLOATS(g_ecx);
    int meets;
    if (!cryo_native_on(0x00409C55u)) { sub_00409C55__lifted(); return; }
    meets = !box_outside(plane, load_xyz(box), load_xyz(box + 3));
    SET_LO8(g_eax, meets);
    g_esp += 8;
}
