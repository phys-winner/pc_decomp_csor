/* The batch of flat triangles that menus, texts and screen passes draw with. Its lists are {data, capacity, count}: indices 0x6D9740,
 * colours 0x6D9750, places 0x6D9760 (3 floats), texture places 0x6D97B0 (2 floats).
 *   0x4A33F0 (thunk 0x4076CB) thiscall (x0, y0, x1, y1, u0, v0, u1, v1)   a rectangle in the colour at this + 4
 *   0x474EC0 (thunk 0x4039D6) thiscall list of indices (a, b, c, d)       its two triangles
 * The original appends each value by a call. Here the four lists are asked once; if one has to grow, the lifted body does everything. */
#include "native_rt.h"
#include <string.h>

void sub_004076CB__lifted(void);
void sub_004039D6__lifted(void);
void sub_00404E03(void);
void sub_004046E2(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { INDICES = 0x6D9740, COLOURS = 0x6D9750, PLACES = 0x6D9760, TEXTURE = 0x6D97B0, MOST = 0xFA00 };
#define DATA(list) MEM32(list)
#define COUNT(list) MEM32((list) + 8)

static inline int room(uint32_t list, int32_t more)
{
    int32_t count = (int32_t)COUNT(list), capacity = (int32_t)MEM32(list + 4);
    return count >= 0 && capacity >= more && count <= capacity - more;
}

static inline void two_triangles(uint32_t list, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t count = COUNT(list), at = DATA(list) + 4 * count, six[6] = {a, b, c, a, c, d};
    memcpy(GPTR(at), six, sizeof six);
    COUNT(list) = count + 6;
    g_eax = at + 20;                    /* the place of the last one */
}

void sub_004039D6(void)
{
    uint32_t list = g_ecx, entry = g_esp;
    if (!cryo_native_on(0x004039D6u) || !room(list, 6)) { sub_004039D6__lifted(); return; }
    two_triangles(list, MEM32(entry + 4), MEM32(entry + 8), MEM32(entry + 12), MEM32(entry + 16));
    g_esp = entry + 20;
}

void sub_004076CB(void)
{
    uint32_t self = g_ecx, entry = g_esp;
    if (!cryo_native_on(0x004076CBu)) { sub_004076CB__lifted(); return; }
    int shifted = MEM32(0x6D972Cu) == 9;
    if ((int32_t)(COUNT(PLACES) + 4) >= MOST) {
        g_esp = entry - 20;
        g_ecx = self;
        RECOMP_CALL(sub_00404E03);      /* draws the batch */
        PUSH32(g_esp, 1);
        g_ecx = self;
        RECOMP_CALL(sub_004046E2);      /* and starts a new one, with all counts at 0 */
        g_esp = entry;
        g_ecx = self;
    }
    if (!(room(PLACES, 4) & room(COLOURS, 4) & room(TEXTURE, 4) & room(INDICES, 6))) { sub_004076CB__lifted(); return; }
    float box[8];
    memcpy(box, GPTR(entry + 4), sizeof box);
    if (shifted) for (int i = 0; i < 4; ++i) box[i] = (float)((double)box[i] - 0.5);
    uint32_t colour = MEM32(self + 4), first = COUNT(PLACES), of_colours = COUNT(COLOURS), of_texture = COUNT(TEXTURE);
    if (MEM32(0x6D972Cu) == 10) colour = (colour & 0xFF00FF00u) | (colour & 0xFF) << 16 | (colour >> 16 & 0xFF);
    const float z = 0.9998999834060669f;
    float places[12] = {box[0], box[1], z, box[2], box[1], z, box[2], box[3], z, box[0], box[3], z};
    float texture[8] = {box[4], box[5], box[6], box[5], box[6], box[7], box[4], box[7]};
    uint32_t colours[4] = {colour, colour, colour, colour};
    memcpy(GPTR(DATA(PLACES) + 12 * first), places, sizeof places);
    memcpy(GPTR(DATA(COLOURS) + 4 * of_colours), colours, sizeof colours);
    memcpy(GPTR(DATA(TEXTURE) + 8 * of_texture), texture, sizeof texture);
    COUNT(PLACES) = first + 4;
    COUNT(COLOURS) = of_colours + 4;
    COUNT(TEXTURE) = of_texture + 4;
    two_triangles(INDICES, first, first + 1, first + 2, first + 3);
    g_esp = entry + 36;
}
