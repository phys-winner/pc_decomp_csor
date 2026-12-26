/* Straight float bodies of the engine under their thunks (engine_math.h):
 *   0x4076B2 (body 0x46B310)  thiscall (a, b)          4x4 product
 *   0x408FA3 (body 0x419910)  thiscall (to)            the 8 corners of a box
 *   0x40AF47 (body 0x4266C0)  thiscall (to)            normalise
 *   0x407270 (body 0x4B1290)  thiscall (point)         nearest corner of a box, in st0
 *   0x403224 (body 0x426FF0)  thiscall (a, b, c, d, n) segment against a quad
 *   0x40AE16 (body 0x41B030)  thiscall (box)           segment against an oriented box, in al
 *   0x401B2C (body 0x41C610)  cdecl    (matrix, to)    matrix to quaternion
 * What the helpers do not handle runs in the lifted body, before anything the original reads was written. */
#include "engine_math.h"
#include <string.h>

void sub_004076B2__lifted(void);
void sub_00408FA3__lifted(void);
void sub_0040AF47__lifted(void);
void sub_00407270__lifted(void);
void sub_00403224__lifted(void);
void sub_0040AE16__lifted(void);
void sub_00401B2C__lifted(void);

#define ARG(n) MEM32(g_esp + 4 * (n))
#define FLOATS(va) ((float *)GPTR(va))

void sub_004076B2(void)
{
    if (!cryo_native_on(0x004076B2u)) { sub_004076B2__lifted(); return; }
    uint32_t a = ARG(1);
    multiply_4x4(FLOATS(g_ecx), FLOATS(a), FLOATS(ARG(2)));
    g_eax = a;
    g_esp += 12;
}

void sub_00408FA3(void)
{
    if (!cryo_native_on(0x00408FA3u)) { sub_00408FA3__lifted(); return; }
    const uint32_t *box = GPTR(g_ecx);
    uint32_t at = ARG(1), *to = GPTR(at), x0 = box[0], y0 = box[1], z0 = box[2], x1 = box[3], y1 = box[4], z1 = box[5];
    uint32_t all[24] = {x0, y0, z0, x1, y0, z0, x1, y1, z0, x0, y1, z0, x0, y0, z1, x1, y0, z1, x1, y1, z1, x0, y1, z1};
    memcpy(to, all, sizeof all);
    g_eax = at;
    g_esp += 8;
}

void sub_0040AF47(void)
{
    uint32_t to = ARG(1);
    float32x4_t unit;
    if (!cryo_native_on(0x0040AF47u) || !normalise(load_xyz(FLOATS(g_ecx)), &unit)) { sub_0040AF47__lifted(); return; }
    store_xyz(FLOATS(to), unit);
    g_eax = to;
    g_esp += 8;
}

void sub_00407270(void)
{
    float distance;
    if (!cryo_native_on(0x00407270u) || !nearest_corner(FLOATS(g_ecx), FLOATS(ARG(1)), &distance)) { sub_00407270__lifted(); return; }
    fp_push((double)distance);
    g_esp += 8;
}

void sub_00403224(void)
{
    int meets = -1;
    if (cryo_native_on(0x00403224u))
        meets = segment_meets_quad(FLOATS(g_ecx), FLOATS(ARG(1)), FLOATS(ARG(2)), FLOATS(ARG(3)), FLOATS(ARG(4)), FLOATS(ARG(5)));
    if (meets < 0) { sub_00403224__lifted(); return; }
    g_eax = (uint32_t)meets;
    g_esp += 24;
}

void sub_0040AE16(void)
{
    const float *box = FLOATS(ARG(1));
    int meets = -1;
    if (cryo_native_on(0x0040AE16u)) meets = segment_meets_oriented(box, box + 6, load_xyz(box + 15), FLOATS(g_ecx + 4), FLOATS(g_ecx + 16));
    if (meets < 0) { sub_0040AE16__lifted(); return; }
    SET_LO8(g_eax, meets);
    g_esp += 8;
}

void sub_00401B2C(void)
{
    uint32_t to = ARG(2);
    float q[4];
    if (!cryo_native_on(0x00401B2Cu) || !matrix_to_quaternion(FLOATS(ARG(1)), q)) { sub_00401B2C__lifted(); return; }
    memcpy(GPTR(to), q, sizeof q);
    g_eax = to;
    g_esp += 4;
}
