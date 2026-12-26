/* Boxes of a frame against the view or a light:
 *   0x4FBA70 (thunk 0x403D14) stdcall (list)     every draw entry (108 bytes) gets bit 0x400 when its box is outside of the view's planes at
 *             0x6D69EC, otherwise its distance (0x4B1290). An entry that hangs on a bone has a turned box (0x4F97E0).
 *   0x4F81B0 (thunk 0x4061B3) stdcall (object)   every bone (616 bytes) gets bit 0x20000 when its oriented box is out of the light's sphere
 *             (0x41C130, 0x41A030) */
#include "planes.h"

void sub_00403D14__lifted(void);
void sub_004061B3__lifted(void);
void sub_00407270(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { ENTRY = 108, VIEW_PLANES = 0x6D69EC, VIEW_PLACE = 0x6D69E0, SEEN_COUNT = 0x877C6F0, CULLED_COUNT = 0x877C6EC, MATERIALS = 0x877E148,
       PARTS = 0x76218B0, OBJECTS = 0x76218C0, BONE = 616, LIGHTS = 0x6BAF14, LIGHT_NUMBER = 0x6BAFD4 };
#define FLOATS(va) ((float *)GPTR(va))

/* the turned box of the bone that a part hangs on (0x4F97E0) */
static int bone_seen(uint32_t part)
{
    uint32_t object = MEM32(OBJECTS) + 1380 * MEM32(part + 64), bone = MEM32(object + 568) + BONE * MEM32(part + 68);
    float place[4];
    struct corners corner;
    vst1q_f32(place, vaddq_f32(load_xyz(FLOATS(object + 236)), load_xyz(FLOATS(bone + 336))));
    oriented_corners(FLOATS(bone + 156), FLOATS(bone + 396), place, &corner);
    return !oriented_outside(&corner, FLOATS(VIEW_PLANES));
}

void sub_00403D14(void)
{
    if (!cryo_native_on(0x00403D14u)) { sub_00403D14__lifted(); return; }
    uint32_t entry = g_esp, list = MEM32(entry + 4);
    for (int32_t i = 0; i < (int32_t)MEM32(list + 8); ++i) {
        uint32_t it = MEM32(list) + ENTRY * (uint32_t)i, part = MEM32(it + 80);
        int seen;
        if (!part) part = MEM32(it + 76);
        MEM32(SEEN_COUNT) += 1;
        MEM32(it + 96) |= 0x400;
        if (MEM8(MEM32(MATERIALS) + 716 * MEM32(it + 68) + 664) & 0x10) continue;
        const float *box = FLOATS(it + 16);
        if (part && MEM32(MEM32(PARTS) + 200 * part + 76) & 0x80000) seen = bone_seen(MEM32(PARTS) + 200 * part);
        else seen = !box_outside(FLOATS(VIEW_PLANES), load_xyz(box), load_xyz(box + 3));
        if (!seen) { MEM32(CULLED_COUNT) += 1; continue; }
        MEM32(it + 96) &= ~0x400u;
        float distance;
        if (!nearest_corner(box, FLOATS(VIEW_PLACE), &distance)) {
            g_esp = entry - 0x68;
            PUSH32(g_esp, VIEW_PLACE);
            g_ecx = it + 16;
            RECOMP_CALL(sub_00407270);
            distance = (float)fp_pop();
        }
        *FLOATS(it + 40) = distance;
    }
    g_esp = entry + 8;
}

void sub_004061B3(void)
{
    if (!cryo_native_on(0x004061B3u)) { sub_004061B3__lifted(); return; }
    uint32_t object = MEM32(g_esp + 4), bones = MEM32(object + 568), light = MEM32(LIGHTS) + 264 * MEM32(LIGHT_NUMBER), parts = MEM32(PARTS);
    int32_t count = (int32_t)MEM32(object + 576);
    float32x4_t place = load_xyz(FLOATS(object + 236)), from = load_xyz(FLOATS(light));
    float radius = *FLOATS(light + 84);
    int every = MEM8(light + 140) & 4;
    for (int32_t i = 1; i < count; ++i) {
        uint32_t bone = bones + BONE * (uint32_t)i, state = MEM32(bone + 64) & ~0x20000u;
        if (!every && MEM32(parts + 200 * MEM32(bone + 112) + 76) & 0x80000 &&
            !box_meets_sphere(FLOATS(bone + 544), rotate_rows(FLOATS(bone + 396), vsubq_f32(from, vaddq_f32(load_xyz(FLOATS(bone + 336)), place))), radius)) state |= 0x20000;
        MEM32(bone + 64) = state;
    }
    g_esp += 8;
}
