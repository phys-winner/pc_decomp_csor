/* memset (sub_18288B00) and memcpy (sub_182886D0, which copies overlapping blocks like memmove) of PhysXCore.dll. The lifted loops
 * store four floats per SSE register. eax is the destination; ecx, edx, xmm and flags are scratch after a cdecl call and are not kept. */
#include "native_rt.h"
#include <string.h>

extern void sub_18288B00__lifted(void);
extern void sub_182886D0__lifted(void);

static int inside(uint32_t p, uint32_t n) { return (uint64_t)p + n <= 0x100000000ull; }

void sub_18288B00(void)             /* cdecl (destination, value, size) */
{
    const uint32_t to = MEM32(g_esp + 4), size = MEM32(g_esp + 12);
    if (!cryo_native_on(0x18288B00u) || !inside(to, size)) { sub_18288B00__lifted(); return; }
    memset((void *)ADDR(to), MEM8(g_esp + 8), size);
    g_eax = to;
    g_esp += 4;
}

void sub_182886D0(void)             /* cdecl (destination, source, size) */
{
    const uint32_t to = MEM32(g_esp + 4), from = MEM32(g_esp + 8), size = MEM32(g_esp + 12);
    if (!cryo_native_on(0x182886D0u) || !inside(to, size) || !inside(from, size)) { sub_182886D0__lifted(); return; }
    memmove((void *)ADDR(to), (const void *)ADDR(from), size);
    g_eax = to;
    g_esp += 4;
}
