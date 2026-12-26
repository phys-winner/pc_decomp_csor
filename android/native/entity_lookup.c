/* Records of 172 bytes, sorted by number, found by their number (bodies.h):
 *   0x571D20 (thunk 0x40B258) thiscall (number)   in the table at this + 4
 *   0x582D30 (thunk 0x409D68) thiscall (number)   in this table: list +14h {records, -, count}; the search is 0x582080
 *   0x5E01E0 (own symbol) cdecl ()                looks up the owner of every particle emitter and copies two of its values
 * eax is the record or 0; its callers read nothing else. */
#include "engine_math.h"
#include "bodies.h"

void sub_0040B258__lifted(void);
void sub_00409D68__lifted(void);
void sub_005E01E0__lifted(void);

void sub_0040B258(void)
{
    if (!cryo_native_on(0x0040B258u)) { sub_0040B258__lifted(); return; }
    g_eax = find_body(MEM32(g_ecx + 4) + 20, (int32_t)MEM32(g_esp + 4));
    g_esp += 8;
}

void sub_00409D68(void)
{
    if (!cryo_native_on(0x00409D68u)) { sub_00409D68__lifted(); return; }
    g_eax = find_body(g_ecx + 20, (int32_t)MEM32(g_esp + 4));
    g_esp += 8;
}

/* Two tables of 276 byte entries: number at the start, its two values behind it. Neighbours often have the same owner. */
static void owners(uint32_t entry, int32_t count, uint32_t list, uint32_t kinds)
{
    uint32_t last = 0, found = 0;
    for (; count > 0; --count, entry += 0x114) {
        uint32_t number = MEM32(entry);
        if (!number) continue;
        if (number != last) {
            last = number;
            found = find_body(list, (int32_t)number);
        }
        if (!found) continue;
        MEM32(entry + 4) = MEM32(found + 0x5C);
        MEM32(entry + 8) = MEM32(kinds + 200 * MEM32(found + 0x60) + 0x44);
    }
}

void sub_005E01E0(void)
{
    if (!cryo_native_on(0x005E01E0u)) { sub_005E01E0__lifted(); return; }
    uint32_t list = MEM32(0x87B8D7C) + 20, kinds = MEM32(0x76218B0);
    owners(MEM32(0x1BC0E7C) + 0xD0, (int32_t)MEM32(0x1BC0E84), list, kinds);
    owners(0x1BC0F70, (int32_t)MEM32(0x1BB214C), list, kinds);
    g_esp += 4;
}
