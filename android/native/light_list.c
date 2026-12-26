/* Marks the batches that the current light does not reach, body 0x4FB5E0 (thunk 0x407900): stdcall (list, byte use_groups).
 *
 * list: {batches, -, count}, a batch has 0x6C bytes: own box at +0x10, distance from the camera at +0x28 (out), node at +0x4C,
 * "no node" at +0x50, flags at +0x60 (bit 0x800 = not reached, out). A node (200 bytes) names an instance (1380 bytes) and
 * its part (616 bytes) with a rotation, an origin and a box. For every batch: the light's position in the part's space against
 * the part's box, then the nearest corner of the batch's own box.
 *
 * In the lift one batch runs through copies of the box, 0x41C130, 0x41A030, 0x4B1290, 0x419910, 0x4266C0 and _CIsqrt. */
#include "engine_math.h"

#define VA 0x00407900u
void sub_00407900__lifted(void);
void sub_00409110(void);
void sub_00407270(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { BATCH = 0x6C, NODE = 200, INSTANCE = 1380, PART = 616, NOT_REACHED = 0x800 };
#define FLOATS(va) ((const float *)GPTR(va))

static void impl_004FB5E0(void)
{
    uint32_t entry = g_esp, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    uint32_t list = MEM32(entry + 4), use_groups = MEM8(entry + 8), light = MEM32(0x6BAF14u) + 264 * MEM32(0x6BAFD4u);
    uint32_t own, seen = 0, hidden = 0, done = 0, at = 0;

    g_esp = entry - 0x40;
    g_ebx = light;
    g_ecx = light;
    RECOMP_CALL(sub_00409110);
    own = MEM32(light + 0x8C) & 0x1000 ? g_eax : 0;
    if ((int32_t)MEM32(list + 8) > 0) do {
        uint32_t batch = MEM32(list) + at, node, flags = MEM32(batch + 0x60) & ~(uint32_t)NOT_REACHED;
        const float *rotation = FLOATS(0x6B5000u), *box = FLOATS(batch + 0x10);
        float32x4_t origin;
        float distance;
        __builtin_prefetch(GPTR(batch + 4 * BATCH + 0x10), 1);
        __builtin_prefetch(GPTR(batch + 4 * BATCH + 0x60), 1);
        MEM32(batch + 0x60) = flags;
        node = MEM32(batch + 0x50) ? 0 : MEM32(batch + 0x4C);
        if (node) {
            uint32_t n = MEM32(0x76218B0u) + node * NODE, instance = MEM32(0x76218C0u) + MEM32(n + 0x40) * INSTANCE;
            uint32_t part = MEM32(instance + 0x238) + MEM32(n + 0x44) * PART;
            if (use_groups && own != part && MEM32(n + 0x4C) & 0x80000) {
                ++hidden;
                MEM32(batch + 0x60) = flags | NOT_REACHED;
                continue;
            }
            rotation = FLOATS(part + 0x18C);
            box = FLOATS(part + 0x220);
            origin = vaddq_f32(load_xyz(FLOATS(instance + 0xEC)), load_xyz(FLOATS(part + 0x150)));
        } else {
            origin = load_xyz(FLOATS(0x6D9068u));
        }
        if (MEM32(light + 0x8C) & 4) continue;
        if (box_meets_sphere(box, rotate_rows(rotation, vsubq_f32(load_xyz(FLOATS(light)), origin)), *FLOATS(light + 0x54))) {
            ++seen;
        } else {
            MEM32(batch + 0x60) = flags | NOT_REACHED;
            ++hidden;
        }
        if (__builtin_expect(!nearest_corner(FLOATS(batch + 0x10), FLOATS(0x6D69E0u), &distance), 0)) {
            PUSH32(g_esp, 0x6D69E0u);
            g_ecx = batch + 0x10;
            RECOMP_CALL(sub_00407270);
            distance = (float)fp_pop();
        }
        *(float *)GPTR(batch + 0x28) = distance;
    } while (at += BATCH, (int32_t)++done < (int32_t)MEM32(list + 8));
    MEM32(0x877C6F8u) += done;
    MEM32(0x877C6FCu) += hidden;
    g_eax = seen;
    g_esp = entry + 12;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_backedges += done;
    if (__builtin_expect(g_backedges >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
}

void sub_00407900(void)
{
    if (!cryo_native_on(VA)) { sub_00407900__lifted(); return; }
    impl_004FB5E0();
}
