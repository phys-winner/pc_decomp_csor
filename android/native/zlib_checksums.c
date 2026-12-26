/* D3DX9 zlib 1.1.4 CRC/Adler, stdcall ret 12. The build skips this file while config/modules.json keeps d3dx9 out.
 * Input overlapping prologue/argument writes, invalid spans, or a modified
 * guest CRC table run the lifted body. All x87/MMX state is untouched. */
#include "library_ports.h"
#include "crc_ieee_table.h"

extern void sub_302F4125__lifted(void);
extern void sub_302F5FD9__lifted(void);
static unsigned crc_calls, crc_bad, adler_calls, adler_bad;

static void crc_impl(void) {
    uint32_t sp = g_esp, p = MEM32(sp + 8), n = MEM32(sp + 12);
    MEM32(sp - 4) = g_ebp;
    g_edx = p;
    if (!p) {
        g_eax = 0;
        port_flags(FK_TEST, 0, 0, 0);
    } else {
        MEM32(sp - 8) = g_esi; MEM32(sp - 12) = g_edi;
        if (n >= 8) MEM32(sp - 16) = g_ebx;
        g_eax = ~raw_crc(~MEM32(sp + 4), p, n);
        g_ecx = 255; g_edx = p + n;
        /* Final edi test for multiples of eight, otherwise final dec edi.
         * The preceding XOR clears CF, INC/DEC preserve it. */
        if (n & 7) port_flags(FK_DEC, 1, 1, 0);
        else port_flags(FK_TEST, 0, 0, 0);
    }
    g_esp = sp + 16;
}

void sub_302F4125(void) {
    uint32_t p;
    if (!cryo_native_on(0x302F4125) || !port_stack_valid()) goto fallback;
    p = MEM32(g_esp + 8);
    if (p && !checksum_valid(p, MEM32(g_esp + 12), 0x3001ADA0)) goto fallback;
    port_run(0x302F4125, crc_impl, sub_302F4125__lifted, 0, 0, &crc_calls, &crc_bad);
    return;
fallback:
    sub_302F4125__lifted();
}

static void adler_impl(void) {
    uint32_t sp = g_esp, p = MEM32(sp + 8), left = MEM32(sp + 12);
    uint32_t seed = MEM32(sp + 4), a = seed & 65535, b = seed >> 16;
    MEM32(sp - 4) = g_ebp; MEM32(sp - 8) = g_esi; MEM32(sp - 12) = g_edi;
    g_ecx = p;
    if (!p) {
        g_eax = 1;
        port_flags(FK_INC, 0, 1, 0);
    } else {
        if (left) {
            MEM32(sp - 16) = g_ebx;
            while (left) {
                uint32_t k = left < 5552 ? left : 5552;
                left -= k;
                MEM32(sp + 12) = left;
                for (uint32_t i = 0; i < k; ++i) { a += MEM8(p++); b += a; }
                a %= 65521; b %= 65521;
            }
            g_edx = b; g_ecx = p;
        }
        g_eax = (b << 16) | a;
        port_flags(FK_TEST, g_eax, g_eax, 0);
    }
    g_esp = sp + 16;
}

void sub_302F5FD9(void) {
    uint32_t p;
    if (!cryo_native_on(0x302F5FD9) || !port_stack_valid()) goto fallback;
    p = MEM32(g_esp + 8);
    if (p && !checksum_valid(p, MEM32(g_esp + 12), 0)) goto fallback;
    port_run(0x302F5FD9, adler_impl, sub_302F5FD9__lifted, 0, 0, &adler_calls, &adler_bad);
    return;
fallback:
    sub_302F5FD9__lifted();
}
