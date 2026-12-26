/* 0x4B1FE0 (thunk 0x403AB2) and 0x4B2120 (thunk 0x408625) cdecl (mesh): the vertices of a mesh go from separate arrays into the interleaved
 * form of a dynamic buffer and are drawn from there. 24 bytes: position, colour, texture coordinates; 36 bytes: with a normal before the
 * last. Lock, growth of the staging array, copy, indices and unlock stay guest calls. */
#include "native_rt.h"
#include <arm_neon.h>

void sub_00403AB2__lifted(void);
void sub_00408625__lifted(void);
void sub_0040B852(void);
void sub_00407694(void);
void sub_00409250(void);
void sub_004047D7(void);
void sub_00402BD5(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { COPY = 0x6B5284, BASE_VERTEX = 0xB8E6D0, BASE_INDEX = 0xB8E6CC, CHANGED = 0xB8E6C9 };

static inline uint32x4_t with_fourth(const uint32_t *three, uint32_t fourth)
{
    return vcombine_u32(vld1_u32(three), vset_lane_u32(fourth, vdup_n_u32(three[2]), 1));
}

/* buffer: the dynamic buffer; staging: {array, room, count} */
static void draw(uint32_t buffer, uint32_t staging, int normals, void (*reserve)(void))
{
    uint32_t entry = g_esp, mesh = MEM32(entry + 4), indices = MEM32(mesh + 8), size = normals ? 36 : 24;
    g_eax = indices;
    if (!indices) { g_esp = entry + 4; return; }
    g_esp = entry - 8;
    PUSH32(g_esp, MEM32(mesh + 0x28));
    PUSH32(g_esp, indices);
    g_ecx = buffer;
    RECOMP_CALL(sub_0040B852);
    MEM32(BASE_VERTEX) = MEM32(buffer + 0x48);
    MEM32(BASE_INDEX) = MEM32(buffer + 0x44);
    MEM8(CHANGED) = 1;
    MEM32(staging + 8) = 0;
    PUSH32(g_esp, MEM32(mesh + 0x28));
    g_ecx = staging;
    RECOMP_CALL(reserve);
    uint32_t array = MEM32(staging);
    int32_t count = (int32_t)MEM32(mesh + 0x28);
    if (count > 0) {
        const uint32_t *place = GPTR(MEM32(mesh + 0x20)), *colour = GPTR(MEM32(mesh + 0x10)), *map = GPTR(MEM32(mesh + 0x70)), *normal = normals ? GPTR(MEM32(mesh + 0x40)) : 0;
        uint32_t *to = GPTR(array);
        for (int32_t i = 0; i < count; ++i, to += size / 4, place += 3, map += 2) {
            vst1q_u32(to, with_fourth(place, colour[i]));
            if (normals) {
                vst1q_u32(to + 4, with_fourth(normal, map[0]));
                to[8] = map[1];
                normal += 3;
            } else vst1_u32(to + 4, vld1_u32(map));
        }
    }
    PUSH32(g_esp, size * (uint32_t)count);
    PUSH32(g_esp, array);
    PUSH32(g_esp, MEM32(MEM32(buffer + 4) + 0x14));
    RECOMP_ICALL(MEM32(COPY));
    PUSH32(g_esp, MEM32(mesh + 8));
    PUSH32(g_esp, MEM32(mesh));
    PUSH32(g_esp, MEM32(buffer + 0x30));
    RECOMP_CALL(sub_004047D7);
    MEM32(buffer + 0x54) += MEM32(mesh + 0x28);
    MEM32(buffer + 0x58) += MEM32(mesh + 8);
    g_esp += 24;
    PUSH32(g_esp, 0);
    g_ecx = buffer;
    RECOMP_CALL(sub_00402BD5);
    g_esp = entry + 4;
}

void sub_00403AB2(void)
{
    if (!cryo_native_on(0x00403AB2u)) { sub_00403AB2__lifted(); return; }
    draw(0xB8EBC8, 0xB8EDA4, 0, sub_00407694);
}

void sub_00408625(void)
{
    if (!cryo_native_on(0x00408625u)) { sub_00408625__lifted(); return; }
    draw(0xB8ECB8, 0xB8EDB4, 1, sub_00409250);
}
