/* 0x52B7B0 (thunk 0x40353A) thiscall (box, kinds, from): which triggers the box of a body touches; each one gets the middle of the box by
 * 0x528860. The list has 1608 bytes per trigger. A trigger is a sphere when it has a radius, otherwise an oriented box, tested
 * against the vertical middle line of the body's box (0x4198B0, 0x4FD620, 0x41AB30, 0x4BD0C0, 0x41B030).
 * The kinds are asked before the object of the trigger, which only costs a cache miss for most of them. */
#include "engine_math.h"
#include <string.h>

void sub_0052B7B0__lifted(void);
void sub_00405D85(void);
void sub_0040BDA2(void);
void sub_00409750(void);
void sub_0040AE16(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { TRIGGER = 1608, OBJECTS = 0x76218C0, OBJECT = 1380 };
#define FLOATS(va) ((float *)GPTR(va))

/* With numbers the native test does not take: the original's objects at their places in its frame. */
static int lifted_meets(uint32_t entry, uint32_t trigger, const float *line, const float *extent)
{
    memcpy(GPTR(entry - 0x120), line, 24);
    memcpy(GPTR(entry - 0xFC), extent, 24);
    memcpy(GPTR(entry - 0x108), GPTR(trigger + 0x10), 12);
    memcpy(GPTR(entry - 0x6C), GPTR(trigger + 0x1C), 36);
    g_esp = entry - 0x184;
    PUSH32(g_esp, entry - 0x120);
    g_ecx = entry - 0xD8;
    RECOMP_CALL(sub_0040BDA2);
    PUSH32(g_esp, entry - 0x6C);
    PUSH32(g_esp, entry - 0x108);
    PUSH32(g_esp, entry - 0xFC);
    g_ecx = entry - 0x48;
    RECOMP_CALL(sub_00409750);
    PUSH32(g_esp, g_eax);
    g_ecx = entry - 0xD8;
    RECOMP_CALL(sub_0040AE16);
    return LO8(g_eax) != 0;
}

void sub_0052B7B0(void)
{
    if (!cryo_native_on(0x0052B7B0u)) { sub_0052B7B0__lifted(); return; }
    uint32_t entry = g_esp, list = g_ecx, kinds = MEM32(entry + 8);
    const float *box = FLOATS(MEM32(entry + 4));
    float32x4_t middle = vmulq_n_f32(vaddq_f32(load_xyz(box), load_xyz(box + 3)), 0.5f);
    float half = fabsf(box[4] - box[1]) * 0.5f, line[6];
    store_xyz(line, middle);
    store_xyz(line + 3, middle);
    line[1] -= half;
    line[4] += half;
    for (int32_t i = 0; i < (int32_t)MEM32(list + 8); ++i) {
        uint32_t trigger = MEM32(list) + TRIGGER * (uint32_t)i, flags = MEM32(trigger + 484);
        if (!(flags & 0x1800) && (!(flags & 0x200) || !(flags & kinds) || MEM32(trigger + 488) == 159)) continue;
        int32_t object = (int32_t)MEM32(trigger + 492);
        if (object >= 0 && object < (int32_t)MEM32(OBJECTS + 8) && MEM8(MEM32(OBJECTS) + OBJECT * (uint32_t)object + 269)) continue;
        if (flags & 0x1800) { MEM32(trigger + 488) = 0; continue; }
        float radius = *FLOATS(trigger + 572);
        if (radius > 0.0f) {
            if (!box_meets_sphere(box, load_xyz(FLOATS(trigger + 16)), radius)) continue;
        } else {
            float extent[6];
            float32x4_t size = vmulq_n_f32(load_xyz(FLOATS(trigger + 532)), 0.5f);
            store_xyz(extent, vnegq_f32(size));
            store_xyz(extent + 3, size);
            int meets = segment_meets_oriented(extent, FLOATS(trigger + 0x1C), load_xyz(FLOATS(trigger + 0x10)), line, line + 3);
            if (meets < 0) meets = lifted_meets(entry, trigger, line, extent);
            if (!meets) continue;
        }
        store_xyz(FLOATS(entry - 0x160), middle);
        g_esp = entry - 0x184;
        PUSH32(g_esp, MEM32(entry + 12));
        PUSH32(g_esp, kinds);
        PUSH32(g_esp, entry - 0x160);
        g_ecx = trigger;
        RECOMP_CALL(sub_00405D85);
    }
    g_eax = MEM32(list + 8);
    g_esp = entry + 16;
}
