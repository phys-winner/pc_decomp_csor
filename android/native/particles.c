/* New particles:
 *   0x51DD20 (thunk 0x406870) cdecl (kind, x, y, z)   a particle with the defaults, then its creation script; its number, or -1
 *   0x51C9F0 (thunk 0x4074F0) thiscall (particle)     append to a list {array, room, count}, the new place in eax
 *   0x519240 (thunk 0x40B2F3) thiscall (particle)     copy, 0x114 bytes (the two bytes at +0x72 are not part of it)
 * The original writes the particle on the stack and copies it field by field. */
#include "native_rt.h"
#include <string.h>

void sub_0051DD20__lifted(void);
void sub_0051C9F0__lifted(void);
void sub_00519240__lifted(void);
void sub_004074F0(void);
void sub_0040A880(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { PARTICLE = 0x114, LIST = 0x1BC0E7C, KINDS = 0x1BC0E5C, KIND = 0x70, VARIABLES = 0x87E1998 };

static inline void copy_particle(uint8_t *to, const uint8_t *from)
{
    memcpy(to, from, 0x72);
    memcpy(to + 0x74, from + 0x74, PARTICLE - 0x74);
}

void sub_00519240(void)
{
    if (!cryo_native_on(0x00519240u)) { sub_00519240__lifted(); return; }
    copy_particle(GPTR(g_ecx), GPTR(MEM32(g_esp + 4)));
    g_eax = g_ecx;
    g_esp += 8;
}

/* 0 when the array is full */
static inline uint32_t append(uint32_t list, const uint8_t *particle)
{
    uint32_t count = MEM32(list + 8), to = MEM32(list) + PARTICLE * count;
    if ((int32_t)count >= (int32_t)MEM32(list + 4)) return 0;
    MEM32(list + 8) = count + 1;
    copy_particle(GPTR(to), particle);
    return to;
}

void sub_0051C9F0(void)
{
    uint32_t to = cryo_native_on(0x0051C9F0u) ? append(g_ecx, GPTR(MEM32(g_esp + 4))) : 0;
    if (!to) { sub_0051C9F0__lifted(); return; }
    g_eax = to;
    g_esp += 8;
}

void sub_0051DD20(void)
{
    uint32_t entry = g_esp, kind = MEM32(entry + 4), number;
    if (!cryo_native_on(0x0051DD20u)) { sub_0051DD20__lifted(); return; }
    g_eax = ~0u;
    g_esp = entry + 4;
    if ((int32_t)kind <= 0 || *(const float *)GPTR(VARIABLES + 4 * MEM32(0x877DE58)) != 0.0f || (int32_t)MEM32(LIST + 8) >= 0x2000) return;
    uint32_t p[PARTICLE / 4] = {0}, x = MEM32(entry + 8), y = MEM32(entry + 12), z = MEM32(entry + 16);
    const uint32_t one = 0x3F800000;
    p[0] = kind;
    p[0x0C / 4] = p[0x18 / 4] = x;
    p[0x10 / 4] = p[0x1C / 4] = y;
    p[0x14 / 4] = p[0x20 / 4] = z;
    p[0x48 / 4] = p[0x4C / 4] = p[0x50 / 4] = p[0xAC / 4] = p[0xBC / 4] = p[0xCC / 4] = one;
    p[0xA8 / 4] = p[0xD4 / 4] = ~0u;
    p[0x78 / 4] = MEM32(0x885E998);
    if (!append(LIST, (const uint8_t *)p)) {
        memcpy(GPTR(entry - PARTICLE), p, PARTICLE);
        g_esp = entry - 0x11C;
        PUSH32(g_esp, entry - PARTICLE);
        g_ecx = LIST;
        RECOMP_CALL(sub_004074F0);
    }
    number = MEM32(LIST + 8) - 1;
    *(float *)GPTR(VARIABLES + 4 * MEM32(0x877D21C)) = (float)(int32_t)number;
    uint32_t particle = MEM32(LIST) + PARTICLE * number;
    g_esp = entry - 0x11C;
    PUSH32(g_esp, particle);
    PUSH32(g_esp, MEM32(MEM32(KINDS) + KIND * MEM32(particle) + 0x44));
    RECOMP_CALL(sub_0040A880);
    if (LO8(g_eax)) g_eax = MEM32(LIST + 8) - 1;
    else {
        MEM32(LIST + 8) -= 1;
        g_eax = ~0u;
    }
    g_esp = entry + 4;
}
