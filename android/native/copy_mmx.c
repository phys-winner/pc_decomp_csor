/* Native sub_00403751: ILT into the MMX movntq copy at 0x00452360.
 * cdecl (dst, src, n). Copies floor(n/64)*64 bytes, 64 at a time, loading a
 * chunk before storing it. n>>6 == 0 is the lifted do-while (dec wraps) and
 * stays on the lifted body. eax/edx/ebx/esi/edi/ebp are preserved; ecx ends
 * at 0; MM0..MM7 hold the last chunk (emms is a comment in the lift). */
#include "native_rt.h"

#include <stdlib.h>
#include <string.h>

extern void sub_00403751__lifted(void);
extern VOID_HIDDEN void (*recomp_yield_hook)(void);

static unsigned copy_calls, copy_mismatches;

static void backedge(void) {
    if (++g_backedges >= 0x10000u && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
}

static void copy_impl(void) {
    uint32_t dst = MEM32(g_esp + 4);
    uint32_t src = MEM32(g_esp + 8);
    uint32_t n = MEM32(g_esp + 12);
    uint32_t chunks = n >> 6;
    uint32_t cf = 0;
    uint64_t last[8];
    uint32_t left;
    if (chunks == 0) {
        sub_00403751__lifted();
        return;
    }
    /* The lift pushes ebp/esi/edi before the copy and pops them after, so a
     * destination that covers those slots changes the restored registers. */
    MEM32(g_esp - 4) = g_ebp;
    MEM32(g_esp - 8) = g_esi;
    MEM32(g_esp - 12) = g_edi;
    memset(last, 0, sizeof last);
    for (left = chunks; left != 0; left--) {
        last[1] = MEM64(src);
        last[2] = MEM64(src + 0x8);
        last[3] = MEM64(src + 0x10);
        last[4] = MEM64(src + 0x18);
        last[5] = MEM64(src + 0x20);
        last[6] = MEM64(src + 0x28);
        last[7] = MEM64(src + 0x30);
        last[0] = MEM64(src + 0x38);
        MEM64(dst) = last[1];
        MEM64(dst + 0x8) = last[2];
        MEM64(dst + 0x10) = last[3];
        MEM64(dst + 0x18) = last[4];
        MEM64(dst + 0x20) = last[5];
        MEM64(dst + 0x28) = last[6];
        MEM64(dst + 0x30) = last[7];
        MEM64(dst + 0x38) = last[0];
        src += 0x40u;
        {
            uint32_t next = dst + 0x40u;
            cf = next < dst;
            dst = next;
        }
        backedge();
    }
    g_edi = MEM32(g_esp - 12);
    g_esi = MEM32(g_esp - 8);
    g_ebp = MEM32(g_esp - 4);
    g_ecx = 0;
    g_flag_k = FK_DEC;
    g_flag_a = 1;
    g_flag_b = 1;
    g_flag_cf = cf;
    memcpy(g_mm, last, sizeof last);
    g_esp += 4;
}

static __attribute__((noinline)) void any_copy(void) {
    CryoNativeState in, native, lifted;
    uint32_t dst, src, n, bytes;
    uint8_t *saved_dst = NULL, *saved_src = NULL, *native_dst = NULL;
    const char *diff;
    if (!cryo_native_on(0x00403751u)) {
        sub_00403751__lifted();
        return;
    }
    if (!cryo_native_verify(0x00403751u)) {
        copy_impl();
        return;
    }
    dst = MEM32(g_esp + 4);
    src = MEM32(g_esp + 8);
    n = MEM32(g_esp + 12);
    bytes = n & ~63u;
    cryo_native_state_save(&in);
    if (bytes) {
        saved_dst = (uint8_t *)malloc(bytes);
        native_dst = (uint8_t *)malloc(bytes);
        saved_src = (uint8_t *)malloc(bytes);
        if (saved_dst) memcpy(saved_dst, (void *)ADDR(dst), bytes);
        if (saved_src) memcpy(saved_src, (void *)ADDR(src), bytes);
    }
    copy_impl();
    cryo_native_state_save(&native);
    if (bytes && native_dst) memcpy(native_dst, (void *)ADDR(dst), bytes);
    cryo_native_state_restore(&in);
    if (bytes && saved_dst) memcpy((void *)ADDR(dst), saved_dst, bytes);
    if (bytes && saved_src) memcpy((void *)ADDR(src), saved_src, bytes);
    sub_00403751__lifted();
    cryo_native_state_save(&lifted);
    diff = cryo_native_state_diff(&native, &lifted);
    if (!diff && bytes && native_dst && memcmp(native_dst, (void *)ADDR(dst), bytes) != 0) diff = "dest";
    copy_calls++;
    if (diff) copy_mismatches++;
    cryo_native_report(0x00403751u, copy_calls, copy_mismatches, diff);
    cryo_native_state_restore(&native);
    if (bytes && native_dst) memcpy((void *)ADDR(dst), native_dst, bytes);
    free(saved_dst);
    free(saved_src);
    free(native_dst);
}

void sub_00403751(void) {
    uint32_t dst = MEM32(g_esp + 4), src = MEM32(g_esp + 8), bytes = MEM32(g_esp + 12) & ~63u;
    /* Source and target apart: one memcpy, and the MMX registers get the last chunk. The saved registers of the original, written below
     * the return address before the copy, are left out. Switch 00452360. */
    if (bytes && dst - src >= bytes && src - dst >= bytes && cryo_native_on(0x00452360u) && cryo_native_on(0x00403751u) && !cryo_native_verify(0x00403751u)) {
        uint8_t *mm = (uint8_t *)g_mm;
        memcpy(mm + 8, GPTR(src + bytes - 64), 56);
        memcpy(mm, GPTR(src + bytes - 8), 8);
        memcpy(GPTR(dst), GPTR(src), bytes);
        g_ecx = 0;
        g_esp += 4;
        return;
    }
    any_copy();
}
