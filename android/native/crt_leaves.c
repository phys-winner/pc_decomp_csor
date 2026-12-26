/* EXE memset integer path and strlen. cdecl, esp += 4; all GPRs,
 * lazy flag operands and below-ESP writes match the lifted bodies.
 * SSE-zero memset, wrapping/invalid spans and stack aliasing fall back.
 * No x87 or MMX state is touched. */
#include "library_ports.h"

extern void sub_0060E580__lifted(void);
extern void sub_0061C500__lifted(void);
static unsigned set_calls, set_bad, len_calls, len_bad;

static void set_impl(void) {
    uint32_t sp = g_esp, dst = MEM32(sp + 4), n = MEM32(sp + 12);
    uint32_t prefix = n >= 4 ? ((0u - dst) & 3u) : 0;
    uint32_t tail = n >= 4 ? ((n - prefix) & 3u) : n;
    g_ecx = dst; g_edx = 0; g_eax = dst;
    if (n) {
        MEM32(sp - 4) = g_edi;
        memset((void *)ADDR(dst), MEM8(sp + 8), n);
        if (n >= 4) g_ecx = 0;
        if (tail) port_flags(FK_CMP, 1, 1, 0);
        else port_flags(FK_TEST, 0, 0, 0);
    } else port_flags(FK_TEST, 0, 0, 0);
    g_esp = sp + 4;
}

void sub_0060E580(void) {
    uint32_t dst, n;
    if (!cryo_native_on(0x0060E580) || !port_stack_valid()) goto fallback;
    dst = MEM32(g_esp + 4); n = MEM32(g_esp + 12);
    if (!port_range(dst, n, 1) || port_stack_overlap(dst, n)) goto fallback;
    if (n >= 256 && MEM8(g_esp + 8) == 0 && MEM32(0x088633F4)) goto fallback;
    port_run(0x0060E580, set_impl, sub_0060E580__lifted, dst, n, &set_calls, &set_bad);
    return;
fallback:
    sub_0060E580__lifted();
}

/* Bound libc's scan to one validated guest page at a time. The lifted scan
 * reads aligned dwords, so the terminating word is within that same page. */
static int string_length(uint32_t p, uint32_t *length) {
    uint32_t cursor = p;
    if (!p) return 0;
    for (;;) {
        uint32_t bytes = 4096 - (cursor & 4095u);
        size_t found;
        if (!port_range(cursor, bytes, 0)) return 0;
        found = strnlen((const char *)ADDR(cursor), bytes);
        if (found < bytes) { *length = cursor - p + (uint32_t)found; return 1; }
        if (cursor > UINT32_MAX - bytes) return 0;
        cursor += bytes;
    }
}

static void len_impl(void) {
    uint32_t p = MEM32(g_esp + 4), len_value, end;
    if (!string_length(p, &len_value)) { sub_0061C500__lifted(); return; }
    end = p + len_value;
    uint32_t aligned = (p + 3u) & ~3u;
    /* A NUL in the initial alignment bytes never assigns edx. */
    if (end >= aligned) g_edx = MEM32(end & ~3u) + 0x7EFEFEFFu;
    g_ecx = p; g_eax = len_value;
    port_flags(FK_CMP, end, p, end < p);
    g_esp += 4;
}

void sub_0061C500(void) {
    if (!cryo_native_on(0x0061C500) || !port_stack_valid()) {
        sub_0061C500__lifted(); return;
    }
    port_run(0x0061C500, len_impl, sub_0061C500__lifted, 0, 0, &len_calls, &len_bad);
}
