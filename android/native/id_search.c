/* Sorted lists of ids {data, -, count}: the place of an id by binary search, -1 without it.
 *   0x50A380 (thunk 0x40BEDD) thiscall (id)         in this list
 *   0x50AA60 (thunk 0x407CE8) thiscall (id)         in the list of the emitters, this + 0x2B50450
 *   0x52C390 (thunk 0x407603) cdecl (id, second)    1 when the emitter with this id has none of the flags 0x70 and second is 0
 * Callers read eax only. */
#include "native_rt.h"
#include "emitter_ids.h"

void sub_0040BEDD__lifted(void);
void sub_0050AA60__lifted(void);
void sub_0052C390__lifted(void);

static inline int32_t place_of(uint32_t list, int32_t id) { return place_of_id(GPTR(MEM32(list)), (int32_t)MEM32(list + 8), id); }

void sub_0040BEDD(void)
{
    if (!cryo_native_on(0x0040BEDDu)) { sub_0040BEDD__lifted(); return; }
    g_eax = (uint32_t)place_of(g_ecx, (int32_t)MEM32(g_esp + 4));
    g_esp += 8;
}

void sub_0050AA60(void)
{
    if (!cryo_native_on(0x0050AA60u)) { sub_0050AA60__lifted(); return; }
    g_eax = (uint32_t)place_of(g_ecx + 0x2B50450u, (int32_t)MEM32(g_esp + 4));
    g_esp += 8;
}

void sub_0052C390(void)
{
    if (!cryo_native_on(0x0052C390u)) { sub_0052C390__lifted(); return; }
    int32_t place = place_of(0x1F81020u + 0x2B50450u, (int32_t)MEM32(g_esp + 4));
    if (place < 0 || MEM32(g_esp + 8)) g_eax = (uint32_t)place & ~0xFFu;
    else g_eax = !(MEM32(MEM32(0x4AD1460u) + 0x484u * (uint32_t)place + 0xA8) & 0x70);
    g_esp += 4;
}
