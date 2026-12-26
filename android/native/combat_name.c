/* Cached-hit envelope of sub_0040761C (body 0049BA60).
 * Misses retain the original search/callee path, with unchanged input state. */
#include "library_ports.h"

extern void sub_0040761C__lifted(void);
static unsigned calls, bad;

typedef struct NameHit {
    uint32_t index, name, length;
} NameHit;

static int name_hit(NameHit *hit) {
    uint32_t sp = g_esp, object = g_ecx;
    uint32_t indexp = MEM32(sp + 8), name = MEM32(sp + 4);
    uint32_t index, count, table, a, b, scanned = 0;
    if (!port_range(object, 32, 0) || port_stack_overlap(object, 32) ||
        !port_range(indexp, 4, 0) || port_stack_overlap(indexp, 4)) return 0;
    index = MEM32(indexp);
    count = MEM32(object + 0x1C);
    if ((int32_t)index < 0 || (int32_t)index >= (int32_t)count) return 0;
    table = MEM32(object + 0x14);
    if ((uint64_t)table + (uint64_t)index * 0x8E5C > UINT32_MAX) return 0;
    a = table + index * 0x8E5Cu;
    b = name;
    /* Each libc read stays inside a checked page suffix. 64 KiB is a
     * conservative envelope, not a limit imposed on the lifted fallback. */
    while (scanned < 65536u) {
        uint32_t n = 4096u - (a & 4095u), other = 4096u - (b & 4095u);
        const unsigned char *zero;
        uint32_t used;
        if (n > other) n = other;
        if (n > 65536u - scanned) n = 65536u - scanned;
        if (!port_range(a, n, 0) || !port_range(b, n, 0) ||
            port_stack_overlap(a, n) || port_stack_overlap(b, n)) return 0;
        /* Compare first: early misses do not scan the rest of the page. */
        if (strncmp((const char *)ADDR(a), (const char *)ADDR(b), n)) return 0;
        zero = memchr((const void *)ADDR(a), 0, n);
        used = zero ? (uint32_t)(zero - (const unsigned char *)ADDR(a)) + 1u : n;
        if (zero) {
            hit->index = index;
            hit->name = name;
            hit->length = scanned + used - 1u;
            return 1;
        }
        a += n;
        b += n;
        scanned += n;
    }
    return 0;
}

static void cached_hit(const NameHit *hit) {
    uint32_t sp = g_esp;
    /* These writes survive the lifted push/pop prologue, including EBX. */
    MEM32(sp - 4) = g_ebp;
    MEM32(sp - 8) = g_esi;
    MEM32(sp - 12) = g_edi;
    MEM32(sp - 16) = g_ebx;
    g_eax = hit->index;
    g_ecx = 0;
    /* Odd-position NUL advances both pair cursors before the exit test;
     * even-position NUL exits before that advance. */
    g_edx = hit->name + ((hit->length + 1u) & ~1u);
    port_flags(FK_TEST, 0, 0, 0);
    g_esp = sp + 12;
}

void sub_0040761C(void) {
    NameHit hit;
    uint32_t sp = g_esp;
    if (!cryo_native_on(0x0040761C) || !port_stack_valid() || !name_hit(&hit)) {
        sub_0040761C__lifted();
        return;
    }
    if (!cryo_native_verify(0x0040761C)) {
        cached_hit(&hit);
        return;
    }
    /* Accepted hits have no callee or input writes. Never replay a miss. */
    CryoNativeState in, native, oracle;
    unsigned char before[96], after[96];
    const char *diff;
    memcpy(before, (const void *)ADDR(sp - 64), sizeof before);
    cryo_native_state_save(&in);
    cached_hit(&hit);
    cryo_native_state_save(&native);
    memcpy(after, (const void *)ADDR(sp - 64), sizeof after);
    cryo_native_state_restore(&in);
    memcpy((void *)ADDR(sp - 64), before, sizeof before);
    sub_0040761C__lifted();
    cryo_native_state_save(&oracle);
    diff = cryo_native_state_diff(&native, &oracle);
    if (!diff && memcmp(after, (const void *)ADDR(sp - 64), sizeof after)) diff = "stack/args";
    ++calls;
    if (diff) ++bad;
    cryo_native_report(0x0040761C, calls, bad, diff);
    cryo_native_state_restore(&native);
    memcpy((void *)ADDR(sp - 64), after, sizeof after);
}
