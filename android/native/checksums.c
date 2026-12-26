/* PhysX raw IEEE CRC (entry 18155FE0 contains body 18157720). cdecl.
 * Input overlapping prologue/argument writes, invalid spans, or a modified
 * guest CRC table run the lifted body. All x87/MMX state is untouched. */
#include "library_ports.h"
#include "crc_ieee_table.h"

extern void sub_18155FE0__lifted(void);
static unsigned raw_calls, raw_bad;

static void raw_impl(void) {
    uint32_t sp = g_esp, p = MEM32(sp + 4), n = MEM32(sp + 8);
    MEM32(sp - 4) = g_ebp;
    MEM32(sp - 8) = g_esi;
    if (n) {
        MEM32(sp - 12) = g_edi;
        g_eax = raw_crc(0, p, n);
        g_edx = MEM8(p + n - 1);
        port_flags(FK_DEC, 1, 1, 0);
    } else {
        g_eax = 0;
        port_flags(FK_TEST, 0, 0, 0);
    }
    g_ecx = 0; g_esp = sp + 4;
}

void sub_18155FE0(void) {
    if (!cryo_native_on(0x18155FE0) || !port_stack_valid() ||
        !checksum_valid(MEM32(g_esp + 4), MEM32(g_esp + 8), 0x182EB2B8)) {
        sub_18155FE0__lifted(); return;
    }
    port_run(0x18155FE0, raw_impl, sub_18155FE0__lifted, 0, 0, &raw_calls, &raw_bad);
}
