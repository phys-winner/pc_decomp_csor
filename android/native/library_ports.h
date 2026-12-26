/* Shared guards and differential runner for the proven library leaves. */
#ifndef CRYO_LIBRARY_PORTS_H
#define CRYO_LIBRARY_PORTS_H
#include "native_rt.h"
#include <stdlib.h>
#include <string.h>

int void_vm_readable(uint32_t address, uint32_t size);
int void_vm_writable(uint32_t address, uint32_t size);

static int port_range(uint32_t p, uint32_t n, int write) {
    if (!n) return 1;
    if (!p || (uint64_t)p + n > UINT32_MAX) return 0;
    return write ? void_vm_writable(p, n) : void_vm_readable(p, n);
}

static int port_stack_overlap(uint32_t p, uint32_t n) {
    return n && (uint64_t)p < (uint64_t)g_esp + 32 &&
           (uint64_t)p + n > (uint64_t)g_esp - 64;
}

static void port_flags(uint32_t k, uint32_t a, uint32_t b, uint32_t cf) {
    g_flag_k = k; g_flag_a = a; g_flag_b = b; g_flag_cf = cf;
}

/* Snapshot the complete write set, including dead prologue slots and Adler's
 * length argument. Allocation failure runs only the original. Guards run before
 * this helper, so neither verification nor libc touches an invalid guest span. */
static void port_run(uint32_t va, void (*impl)(void), void (*lifted)(void),
                     uint32_t dst, uint32_t n, unsigned *calls, unsigned *bad) {
    CryoNativeState in, native, oracle;
    uint8_t before[96], after[96];
    uint8_t *old = NULL, *out = NULL;
    uint32_t sp = g_esp;
    const char *diff;
    if (!cryo_native_verify(va)) { impl(); return; }
    if (n) {
        old = malloc(n); out = malloc(n);
        if (!old || !out) { free(old); free(out); lifted(); return; }
        memcpy(old, (void *)ADDR(dst), n);
    }
    memcpy(before, (void *)ADDR(sp - 64), sizeof before);
    cryo_native_state_save(&in);
    impl();
    cryo_native_state_save(&native);
    memcpy(after, (void *)ADDR(sp - 64), sizeof after);
    if (n) memcpy(out, (void *)ADDR(dst), n);
    cryo_native_state_restore(&in);
    memcpy((void *)ADDR(sp - 64), before, sizeof before);
    if (n) memcpy((void *)ADDR(dst), old, n);
    lifted();
    cryo_native_state_save(&oracle);
    diff = cryo_native_state_diff(&native, &oracle);
    if (!diff && memcmp(after, (void *)ADDR(sp - 64), sizeof after)) diff = "stack/args";
    if (!diff && n && memcmp(out, (void *)ADDR(dst), n)) diff = "dest";
    ++*calls; if (diff) ++*bad;
    cryo_native_report(va, *calls, *bad, diff);
    cryo_native_state_restore(&native);
    memcpy((void *)ADDR(sp - 64), after, sizeof after);
    if (n) memcpy((void *)ADDR(dst), out, n);
    free(old); free(out);
}

static int port_stack_valid(void) {
    return g_esp >= 64 && g_esp <= UINT32_MAX - 32 &&
           port_range(g_esp - 64, 96, 1);
}
#endif
