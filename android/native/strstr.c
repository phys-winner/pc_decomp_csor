/* MSVC CRT strstr at 0x0060E610. Preserve scratch GPRs, lazy flags and
 * prologue writes as well as the cdecl result. No guest writes except stack.
 * Page-bounded scans validate strings before handing their bytes to libc. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* memmem */
#endif
#include "library_ports.h"
#include "find_bytes.h"

extern void sub_0060E610__lifted(void);
static unsigned calls, bad;

static int string_end(uint32_t p, uint32_t *end) {
    uint32_t q = p;
    if (!p) return 0;
    for (;;) {
        uint32_t bytes = 4096u - (q & 4095u);
        size_t n;
        if (!port_range(q, bytes, 0)) return 0;
        n = strnlen((const char *)ADDR(q), bytes);
        if (n < bytes) { *end = q + (uint32_t)n; return 1; }
        if (q > UINT32_MAX - bytes) return 0;
        q += bytes;
    }
}

/* First needle (len bytes, no NUL) in the string at h: 1 with *at set, or *at = 0 and *end at the terminator.
 * 0: the string is not readable up to that point or overlaps the stack. The parsers search whole files for a word
 * that is usually near the start, so go page by page and stop at the match. */
static int find_first(uint32_t h, uint32_t n, uint32_t len, uint32_t *at, uint32_t *end) {
    uint32_t q = h;
    *at = *end = 0;
    if (!h) return 0;
    for (;;) {
        uint32_t bytes = 4096u - (q & 4095u), text, back = q - h < len - 1u ? q - h : len - 1u;
        const char *hit;
        if (!port_range(q, bytes, 0)) return 0;
        text = (uint32_t)strnlen((const char *)ADDR(q), bytes);
        if (port_stack_overlap(q, text < bytes ? text + 1u : text)) return 0;
        hit = find_bytes((const char *)ADDR(q - back), back + text, (const char *)ADDR(n), len);
        if (hit) { *at = q - back + (uint32_t)(hit - (const char *)ADDR(q - back)); return 1; }
        if (text < bytes) { *end = q + text; return 1; }
        if (q > UINT32_MAX - bytes) return 0;
        q += bytes;
    }
}

static void strstr_impl(void) {
    uint32_t sp = g_esp, h = MEM32(sp + 4), n = MEM32(sp + 8);
    uint32_t he = 0, at = 0, ne, c, d;
    /* Guard first: failed validation must run the lift from unchanged state.
     * Empty needle does not require the haystack to be readable. */
    if (!string_end(n, &ne) || port_stack_overlap(n, ne - n + 1)) goto fallback;
    if (ne != n && !find_first(h, n, ne - n, &at, &he)) goto fallback;
    MEM32(sp - 4) = g_edi;
    MEM32(sp - 8) = g_ebx;
    MEM32(sp - 12) = g_esi;
    g_ecx = n;
    c = MEM8(n);
    g_edx = (g_edx & 0xFFFFFF00u) | c;
    if (!c) {
        g_eax = h;
        port_flags(FK_NARROW(FK_TEST, 24), 0, 0, 0);
        g_esp = sp + 4;
        return;
    }
    d = MEM8(n + 1);
    g_edx = (g_edx & 0xFFFF00FFu) | (d << 8);
    if (!d) {
        /* The lift tail-jumps to its inlined strchr. Reconstruct the exact
         * terminating word, scratch mask and distinct alignment stack writes. */
        uint32_t end = at ? at : he;
        uint32_t aligned = (h + 3u) & ~3u;
        MEM32(sp - 4) = g_ebx;
        if (end < aligned) {
            g_ecx = (n & 0xFFFFFF00u) | MEM8(end);
            g_edx = end + 1;
        } else {
            uint32_t word = MEM32(end & ~3u), rep = c * 0x01010101u;
            uint32_t x = word ^ rep;
            g_ecx = (~x ^ (0x7EFEFEFFu + x)) & 0x81010100u;
            g_edx = (end & ~3u) + 4;
            MEM32(sp - 8) = g_edi;
        }
        g_eax = at;
        if (at) port_flags(FK_NARROW(FK_CMP, 24), c << 24, c << 24, 0);
        else port_flags(FK_TEST, 0, 0, 0);
        g_esp = sp + 4;
        return;
    }
    /* Each failed candidate restarts at 0x60E628, reloading ecx=n. On a
     * match the pair loop advances ecx by two for each complete pair after
     * the first. Its final offset depends only on the needle length. */
    if (at) {
        g_ecx = n + ((ne - n - 2u) & ~1u);
        g_eax = at;
        port_flags(FK_NARROW(FK_TEST, 24), 0, 0, 0);
        g_esp = sp + 4;
        return;
    }
    g_ecx = n;
    g_eax = 0;
    port_flags(FK_TEST, 0, 0, 0);
    g_esp = sp + 4;
    return;
fallback:
    sub_0060E610__lifted();
}

void sub_0060E610(void) {
    if (!cryo_native_on(0x0060E610) || !port_stack_valid()) {
        sub_0060E610__lifted();
        return;
    }
    port_run(0x0060E610, strstr_impl, sub_0060E610__lifted, 0, 0, &calls, &bad);
}
