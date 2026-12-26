/* Matrices of what is drawn next, 4x4 with row vectors: world, world * view, world * view * projection, world * texture.
 *   0x472C70 (thunk 0x40A330) cdecl (part)     from the bone that a part of the scene hangs on; part 0: unturned at the current object
 *   0x495250 (thunk 0x406168) cdecl (place)    from a place and the turned axes at 0x6D9010 */
#include "engine_math.h"

void sub_0040A330__lifted(void);
void sub_00406168__lifted(void);

#define FLOATS(va) ((float *)GPTR(va))
#define ARG(n) MEM32(g_esp + 4 * (n))
enum { WORLD = 0xB85DE8, VIEW = 0xB85DA8, PROJECTION = 0xB85D68, WORLD_VIEW = 0xB85EE8, ALL = 0xB85E68, TEXTURE = 0xB860A8, WORLD_TEXTURE = 0xB86128,
       PLACE = 0x6DC9A4, AXES = 0x6D9010, PARTS = 0x76218B0, OBJECTS = 0x76218C0, CURRENT = 0x1F81010, NO_PLACE = 0x6D9068 };

static void products(void)
{
    multiply_4x4(FLOATS(WORLD_VIEW), FLOATS(WORLD), FLOATS(VIEW));
    multiply_4x4(FLOATS(ALL), FLOATS(WORLD_VIEW), FLOATS(PROJECTION));
    multiply_4x4(FLOATS(WORLD_TEXTURE), FLOATS(WORLD), FLOATS(TEXTURE));
}

static void world_at(uint32_t place)
{
    const float *m = FLOATS(AXES), *p = FLOATS(place);
    float turned[16] = {m[0], m[3], m[6], 0, m[1], m[4], m[7], 0, m[2], m[5], m[8], 0, 0, 0, 0, 1};
    float moved[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, p[0] + 0.0f, p[1] + 0.0f, p[2] + 0.0f, 1};
    memcpy(GPTR(PLACE), p, 12);
    multiply_4x4(FLOATS(WORLD), turned, moved);
    products();
}

void sub_00406168(void)
{
    if (!cryo_native_on(0x00406168u)) { sub_00406168__lifted(); return; }
    world_at(ARG(1));
    g_esp += 4;
}

void sub_0040A330(void)
{
    if (!cryo_native_on(0x0040A330u)) { sub_0040A330__lifted(); return; }
    uint32_t part = ARG(1);
    if (part) {
        part = MEM32(PARTS) + 200 * part;
        uint32_t object = MEM32(OBJECTS) + 1380 * MEM32(part + 64), bone = MEM32(object + 568) + 616 * MEM32(part + 68);
        const float *turn = FLOATS(bone + 396);
        float32x4_t place = vaddq_f32(load_xyz(FLOATS(object + 236)), load_xyz(FLOATS(bone + 336)));
        float *to = FLOATS(WORLD);
        for (int i = 0; i < 3; ++i) vst1q_f32(to + 4 * i, load_xyz(turn + 3 * i));
        store_xyz(FLOATS(PLACE), place);
        vst1q_f32(to + 12, vsetq_lane_f32(1.0f, place, 3));
        products();
    } else {
        static const float unturned[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        memcpy(GPTR(AXES), unturned, sizeof unturned);
        world_at(MEM32(CURRENT) ? MEM32(CURRENT) + 236 : NO_PLACE);
    }
    g_esp += 4;
}
