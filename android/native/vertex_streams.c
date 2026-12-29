/* 0x4B1FE0 (0x403AB2), 0x4B2120 (0x408625), 0x4B23B0 (0x407AA4) cdecl (mesh).
 * Interleave separate arrays into the staging data of a dynamic buffer.
 * The formats are position, colour, UV (24 bytes), with a normal (36), or
 * with three basis vectors and a second UV (68). Lock, growth of the staging
 * array, copy, indices and unlock stay guest calls. */
#include "native_rt.h"
#include <arm_neon.h>

void sub_00403AB2__lifted(void);
void sub_00408625__lifted(void);
void sub_00407AA4__lifted(void);
void sub_0040B852(void);
void sub_00407694(void);
void sub_00409250(void);
void sub_004091EC(void);
void sub_004047D7(void);
void sub_00402BD5(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { COPY = 0x6B5284, BASE_VERTEX = 0xB8E6D0, BASE_INDEX = 0xB8E6CC, CHANGED = 0xB8E6C9 };

static inline uint32x4_t with_fourth(const uint32_t *three, uint32_t fourth)
{
    return vcombine_u32(vld1_u32(three), vset_lane_u32(fourth, vdup_n_u32(three[2]), 1));
}

/* Like the lifted fld/fstp, FMAX(x,x) quiets signalling NaNs. Colour is
 * arbitrary packed data and must bypass floating point altogether. */
static inline uint32x4_t floats(uint32x4_t bits)
{
    float32x4_t v = vreinterpretq_f32_u32(bits);
    return vreinterpretq_u32_f32(vmaxq_f32(v, v));
}

/* The basis order is the order in memory at +40, +50, +60, even though
 * skin_append.c produces the last two axes in the opposite order. */
static void pack_skin(uint32_t mesh, uint32_t *to, int32_t count)
{
    const uint32_t *position = GPTR(MEM32(mesh + 0x20)), *colour = GPTR(MEM32(mesh + 0x10));
    const uint32_t *x = GPTR(MEM32(mesh + 0x40)), *y = GPTR(MEM32(mesh + 0x50)), *z = GPTR(MEM32(mesh + 0x60));
    const uint32_t *uv = GPTR(MEM32(mesh + 0x70)), *uv2 = GPTR(MEM32(mesh + 0x80));
    for (int32_t i = 0; i < count; ++i, to += 17, position += 3, x += 3, y += 3, z += 3, uv += 2, uv2 += 2) {
        uint32x4_t p = floats(with_fourth(position, x[0]));
        uint32x4_t xy = floats(vcombine_u32(vld1_u32(x + 1), vld1_u32(y)));
        uint32x4_t zy = floats(with_fourth(z, y[2]));
        uint32x4_t tex = floats(vcombine_u32(vld1_u32(uv), vld1_u32(uv2)));
        vst1q_u32(to, vsetq_lane_u32(colour[i], p, 3));
        to[4] = vgetq_lane_u32(p, 3);
        vst1q_u32(to + 5, xy);
        vst1q_u32(to + 9, vextq_u32(zy, zy, 3));
        vst1q_u32(to + 13, tex);
    }
}

/* buffer: the dynamic buffer; staging: {array, room, count} */
static inline __attribute__((always_inline)) void draw(uint32_t buffer, uint32_t staging, uint32_t size, void (*reserve)(void))
{
    uint32_t entry = g_esp, mesh = MEM32(entry + 4), indices = MEM32(mesh + 8);
    g_eax = indices;
    if (!indices) { g_esp = entry + 4; return; }
    g_esp = entry - (size == 68 ? 12 : 8);  /* 0x4B23B0 saves ebp as well */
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
    if (count > 0 && size == 68) pack_skin(mesh, GPTR(array), count);
    else if (count > 0) {
        int normals = size == 36;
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
    draw(0xB8EBC8, 0xB8EDA4, 24, sub_00407694);
}

void sub_00408625(void)
{
    if (!cryo_native_on(0x00408625u)) { sub_00408625__lifted(); return; }
    draw(0xB8ECB8, 0xB8EDB4, 36, sub_00409250);
}

void sub_00407AA4(void)
{
    if (!cryo_native_on(0x00407AA4u)) { sub_00407AA4__lifted(); return; }
    draw(0xB8EB50, 0xB8EDD4, 68, sub_004091EC);
}
