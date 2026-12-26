/* PhysXCore 0x1817D840 cdecl (shapes, count, -, found, box, only one, kinds): the shapes whose bounds touch a box, from a list of pointers.
 * shape: owner +4, flags +8 (2: its bounds are up to date), pool +0x1C, kind +0x20, number of its bounds +0x24 (u16, 0xFFFF: none). pool:
 * bounds +0x10, 24 bytes each. found: {capacity, count, array of pointers}. Bounds that are not up to date are made by [0x182F4D90] (owner, bounds).
 * The original waits for every shape and then for its bounds, so both are asked for ahead of time. An unordered comparison counts as touching. */
#include "engine_math.h"

void sub_1817D840__lifted(void);
void sub_18163120(void);

/* RECOMP_CALL and RECOMP_ICALL publish these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

/* x, y, z of a's low corner above b's high corner. The four floats at +8 are low z and the high corner. */
static inline uint32x4_t above(const float *a, const float *b)
{
    float32x4_t high = vld1q_f32(b + 2);
    return vcgtq_f32(vld1q_f32(a), vextq_f32(high, high, 1));
}

void sub_1817D840(void)
{
    uint32_t S = g_esp, list = MEM32(S + 4), count = MEM32(S + 8), found = MEM32(S + 0x10), box = MEM32(S + 0x14), kinds = MEM32(S + 0x1C);
    if (!cryo_native_on(0x1817D840u)) { sub_1817D840__lifted(); return; }
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t *next = GPTR(list + 4 * i);
        uint32_t shape = next[0], number, bounds = 0;
        if (i + 8 < count) {
            __builtin_prefetch(GPTR(next[8]));
            __builtin_prefetch(GPTR(next[8] + 0x24));
        }
        if (i + 4 < count && MEM32(next[4] + 0x20) & kinds && MEM16(next[4] + 0x24) != 0xFFFF)
            __builtin_prefetch(GPTR(MEM32(MEM32(next[4] + 0x1C) + 0x10) + 24u * MEM16(next[4] + 0x24)));
        if (!(MEM32(shape + 0x20) & kinds)) continue;
        number = MEM16(shape + 0x24);
        if (number != 0xFFFF) {
            uint32_t pool = MEM32(shape + 0x1C), flags = MEM32(shape + 8);
            if (!(flags & 2)) {
                MEM32(shape + 8) = flags | 2;
                if (MEM32(0x182F4D90)) {
                    g_esp = S - 0x10;
                    PUSH32(g_esp, MEM32(pool + 0x10) + 24 * number);
                    PUSH32(g_esp, MEM32(shape + 4));
                    RECOMP_ICALL(MEM32(0x182F4D90));
                }
            }
            bounds = MEM32(pool + 0x10) + 24u * MEM16(shape + 0x24);
        }
        uint32x4_t apart = vorrq_u32(above(GPTR(bounds), GPTR(box)), above(GPTR(box), GPTR(bounds)));
        if (vmaxvq_u32(vsetq_lane_u32(0, apart, 3))) continue;
        if (MEM32(found + 4) == MEM32(found)) {
            g_esp = S - 0x10;
            PUSH32(g_esp, 1);
            g_ecx = found;
            RECOMP_CALL(sub_18163120);
        }
        MEM32(MEM32(found + 8) + 4 * MEM32(found + 4)) = shape;
        MEM32(found + 4) += 1;
        if (MEM8(S + 0x18)) break;
    }
    g_eax = (g_eax & ~0xFFu) | 1;
    g_esp = S + 4;
}
