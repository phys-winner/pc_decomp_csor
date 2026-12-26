/* 0x5B2920 (thunk 0x404DEF) cdecl (request): GetObjectData of the scripts writes the fields of an object into consecutive script
 * variables; the slot of the first one is returned, their number goes to 0x87BDF0C.
 *
 * request: kind +4 (0 until its name +0x1C was looked up). Handled here are the kinds that the scripts of the particles ask for one
 * particle after the other, and the camera and the object; everything else runs in the lifted function:
 *   1 camera, 2 character, 19 and 20 particle (two arrays), 22 object, 28 the ten user values of a particle, 30 its speed. */
#include "engine_math.h"

void sub_005B2920__lifted(void);

enum { VARIABLES = 0x87E1998, PARTICLE = 0x114, OBJECT = 0x104 };
#define FLOATS(va) ((float *)GPTR(va))

static inline float number(uint32_t at) { return (float)(int32_t)MEM32(at); }

static int particle(float *to, uint32_t at)
{
    to[0] = number(at + 4);
    memcpy(to + 1, FLOATS(at + 0x18), 36);
    memcpy(to + 10, FLOATS(at + 0x48), 24);
    to[16] = number(at + 0x68);
    to[17] = (float)(int16_t)MEM16(at + 0x70);
    to[18] = number(at + 8);
    to[19] = number(at + 0x64);
    to[20] = number(at + 0xE8);
    return 21;
}

static int object(float *to, uint32_t at)
{
    to[0] = number(at + 4);
    to[1] = number(at + 8);
    memcpy(to + 2, FLOATS(at + 0x18), 24);
    to[8] = number(at + 0x3C);
    memcpy(to + 9, FLOATS(at + 0x30), 12);
    return 12;
}

static int camera(float *to)
{
    memcpy(to, FLOATS(0x6D69E0), 12);
    memcpy(to + 3, FLOATS(0x6D6A50), 16);
    to[7] = 0.0f;
    return 8;
}

/* 8076 bytes a character, 11896 a kind of character */
static int character(float *to, int32_t index)
{
    if (index < 0 || index >= (int32_t)MEM32(0x8782C2C)) { to[0] = to[1] = to[2] = -1.0f; return 3; }
    uint32_t at = MEM32(0x8782C24) + 8076 * (uint32_t)index, kind = MEM32(0x8782C14) + 11896 * MEM32(at + 0x164);
    to[0] = number(at + 0x164);
    to[1] = *FLOATS(at + 0x10);
    to[2] = number(at + 0xDC);
    to[3] = number(at + 0xC78);
    to[4] = 0.0f;
    to[5] = number(at + 0xC6C);
    to[6] = 0.0f;
    to[7] = *FLOATS(at + 0x1AC);
    to[8] = *FLOATS(kind + 0x2C);
    memcpy(to + 9, FLOATS(at + 0x1DFC), 12);
    to[12] = *FLOATS(at + 0x1D5C);
    to[13] = *FLOATS(at + 0x1D64);
    memcpy(to + 14, FLOATS(at + 0x1E5C), 12);
    to[17] = *FLOATS(at + 0x40);
    to[18] = number(at + 0xC74);
    to[19] = *FLOATS(kind + 0xDF0);
    to[20] = number(at + 0xE0);
    to[21] = *FLOATS(at + 0x1E78);
    memcpy(to + 22, FLOATS(at + 0x1D44), 12);
    to[25] = *FLOATS(at + 0x1A8);
    to[26] = *FLOATS(at + 0x1A4);
    to[27] = *FLOATS(at + 0x194);
    to[28] = number(at + 0xD24);
    to[29] = *FLOATS(kind + 0xE04);
    memcpy(to + 30, FLOATS(at + 0x1E70), 8);
    memcpy(to + 32, FLOATS(at + 0xB7C), 12);
    memcpy(to + 35, FLOATS(at + 0xBDC), 12);
    to[38] = *FLOATS(at + 0x180);
    to[39] = number(at + 0xC84);
    to[40] = (MEM32(at + 0xD0) & 1) && (int32_t)MEM32(at + 0x68) >= 0 ? 1.0f : 0.0f;
    to[41] = *FLOATS(at + 0x188);
    to[42] = *FLOATS(at + 0x184);
    to[43] = number(kind + 0x2E60);
    return 44;
}

/* The number of values, 0 for what is not handled. */
static int get_data(uint32_t kind, float *to)
{
    float wanted = *FLOATS(VARIABLES + 4 * MEM32(0x877D21C));
    if (!(fabsf(wanted) < 2.0e9f)) return 0;
    int32_t index = (int32_t)wanted;
    uint32_t in_array = PARTICLE * (uint32_t)index + MEM32(0x1BC0E7C);
    switch (kind) {
    case 1: return camera(to);
    case 2: return character(to, index);
    case 19: return index < 0 || index > 0x2000 ? 0 : particle(to, in_array);
    case 20: return index < 0 || index > 0x80 ? 0 : particle(to, PARTICLE * (uint32_t)index + 0x1BC0EA0);
    case 22: return object(to, OBJECT * (uint32_t)index + MEM32(0xB90068));
    case 28: memcpy(to, FLOATS(in_array + 0xEC), 40); return 10;
    case 30: memcpy(to, FLOATS(in_array + 0x24), 12); return 3;
    default: return 0;
    }
}

void sub_005B2920(void)
{
    uint32_t slot = MEM32(0x877D2B8);
    int n = cryo_native_on(0x005B2920u) ? get_data(MEM32(MEM32(g_esp + 4) + 4), FLOATS(VARIABLES + 4 * slot)) : 0;
    if (!n) { sub_005B2920__lifted(); return; }
    MEM32(0x87BDF0C) = (uint32_t)n;
    g_eax = slot;
    g_esp += 4;
}
