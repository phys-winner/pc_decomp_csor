/* 0x5B1490 (thunk 0x4033F0) cdecl (): what a particle looks like when its script says nothing. */
#include "native_rt.h"
#include <string.h>

void sub_004033F0__lifted(void);

#define FLOATS(va) ((float *)GPTR(va))
enum { ONE = 0x3F800000 };

/* an address that the compiler does not put together again for each access */
static inline uint32_t *words(uint32_t va) { uint32_t *p = GPTR(va); __asm__("" : "+r"(p)); return p; }

void sub_004033F0(void)
{
    if (!cryo_native_on(0x004033F0u)) { sub_004033F0__lifted(); return; }
    static const uint32_t to_80[7] = {0, 0, 0, ONE, 0, 0, ONE}, to_b4[12] = {0, 0, 0, ONE, ONE, ONE, 0, 0, 0, 0, ONE, ONE}, to_dc[8] = {ONE, ONE, ONE, ONE, 0, 0, 0, ONE};
    const uint32_t *slot = words(0x877D07C);
    uint32_t *variable = words(0x87E1998);
    for (int i = 0; i < 4; ++i) variable[slot[i]] = 0x437F0000u;        /* 255 */
    float eighth, x = *FLOATS(0x6DCB08), eight;
    uint32_t all = variable[slot[(0xFBC - 0x7C) / 4]], size = variable[slot[(0xF08 - 0x7C) / 4]], last = variable[slot[(0x104C - 0x7C) / 4]];
    memcpy(&eight, &variable[slot[(0xF0C - 0x7C) / 4]], 4);
    memcpy(&eighth, &variable[slot[(0xFD4 - 0x7C) / 4]], 4);
    eight *= 8.0f;
    eighth *= 0.0625f;
    uint32_t *to = words(0x88269A8);                                     /* 0x1BC bytes, with gaps that stay */
    memset(to, 0, 24 * 4);
    to[32] = 0;
    to[36] = 0;
    memcpy(to + 48, to_80, sizeof to_80);
    memcpy(to + 56, to_b4, sizeof to_b4);
    memcpy(to + 70, to_dc, sizeof to_dc);
    to[79] = x < 0.0f ? MEM32(0x877C530) : MEM32(0x6DCB08);
    to[80] = ONE;
    to[81] = to[82] = size;
    memcpy(to + 83, &eight, 4);
    to[84] = 0;
    memcpy(to + 85, &eighth, 4);
    uint32_t rest[10] = {ONE, ONE, ONE, ONE, all, all, ONE, ONE, MEM32(0x6DCB34), MEM32(0x6DCB38)};
    memcpy(to + 86, rest, sizeof rest);
    memset(to + 100, 0, 5 * 4);
    memset(to + 106, 0, 4 * 4);
    to[110] = last;
    g_esp += 4;
}
