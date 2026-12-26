/* Native CRT: sub_0060F53A (_stricmp) and sub_0060EA70 (memcpy/memmove).
 * cdecl. eax is the return value. ebx/esi/edi/ebp stay as the lift leaves
 * them (the prologue pushes them and the epilogue pops the slots, so a
 * copy onto those slots can change them). esp += 4. x87 is untouched.
 * _stricmp lowers only 'A'..'Z' by +0x20. A nonzero dword at 0x8861754
 * is the CRT locale path and stays on the lifted body, as do null pointers.
 * memcpy's ecx/edx/flags are the integer-path tail (0x88633F4 == 0). The
 * SSE tail selected when that dword is set and both pointers share their
 * alignment mod 16 for n >= 256 still gets a native byte copy; verify then
 * compares the ABI and the destination, not that tail's scratch. */
#include "native_rt.h"

void void_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#include <stdlib.h>
#include <string.h>

extern void sub_0060F53A__lifted(void);
extern void sub_0060EA70__lifted(void);

static unsigned icmp_calls, icmp_mismatches, mov_calls, mov_mismatches;

static void guest_memmove(uint32_t dst, uint32_t src, uint32_t n) {
    uint32_t i;
    if (n == 0) return;
    if (src + n >= src && dst + n >= dst) {
        memmove((void *)ADDR(dst), (void *)ADDR(src), n);
        return;
    }
    if (dst <= src || dst - src >= n) {
        for (i = 0; i < n; i++) MEM8(dst + i) = MEM8(src + i);
    } else {
        for (i = n; i != 0; i--) MEM8(dst + i - 1) = MEM8(src + i - 1);
    }
}

/* Finish the dword loop's flags. dwords >= 8 is `rep movsd` then the
 * `cmp ecx, 8` that decided it (ecx ends 0). dwords == 0 falls into the
 * empty slot of the same compare. dwords 1..7 is the unrolled mov chain,
 * whose last flag write is `add edi, eax` with eax = dwords*4 (forward,
 * edi_base = dest after the aligning bytes) or eax = -dwords*4 (backward,
 * edi_base = the high dword, ecx ends as the negated count). */
static void memcpy_dwords_flags(uint32_t dwords, uint32_t rem, uint32_t edi_base, int backward) {
    g_edx = rem;
    if (dwords >= 8u) {
        g_ecx = 0;
        g_flag_k = FK_CMP;
        g_flag_a = dwords;
        g_flag_b = 8;
        g_flag_cf = 0;
    } else if (dwords == 0) {
        g_ecx = 0;
        g_flag_k = FK_CMP;
        if (backward) {
            /* `neg ecx` with ecx already 0, then the empty medium slot.
             * The neg replaces the `cmp ecx, 8` flags. */
            g_flag_a = 0;
            g_flag_b = 0;
            g_flag_cf = 0;
        } else {
            g_flag_a = 0;
            g_flag_b = 8;
            g_flag_cf = 1;
        }
    } else if (!backward) {
        uint32_t span = dwords << 2;
        g_ecx = dwords;
        g_flag_k = FK_ADD;
        g_flag_a = edi_base;
        g_flag_b = span;
        g_flag_cf = (uint32_t)(edi_base + span) < edi_base;
    } else {
        uint32_t span = (uint32_t)(-(int32_t)dwords) << 2;
        g_ecx = (uint32_t)(-(int32_t)dwords);
        g_flag_k = FK_ADD;
        g_flag_a = edi_base;
        g_flag_b = span;
        g_flag_cf = (uint32_t)(edi_base + span) < edi_base;
    }
}

/* Integer memcpy/memmove tail. Forward aligns dest up; backward (dest in
 * (src, src+n)) aligns the end pointer dest+n-4 down. The byte tail does
 * not rewrite flags. One RECOMP_BACKEDGE runs only for an unaligned n >= 4. */
static void memcpy_tail(uint32_t dst, uint32_t src, uint32_t n) {
    int backward = dst > src && dst < src + n;
    if (!backward) {
        uint32_t mis = dst & 3u;
        uint32_t prefix = 0, adj, dwords, rem;
        if (mis != 0 && n < 4u) {
            g_ecx = n - 4u;
            g_edx = 3;
            g_flag_k = FK_CMP;
            g_flag_a = n;
            g_flag_b = 4;
            g_flag_cf = 1;
            return;
        }
        if (mis != 0) {
            prefix = 4u - mis;
            RECOMP_BACKEDGE();
        }
        adj = n - prefix;
        dwords = adj >> 2;
        rem = adj & 3u;
        memcpy_dwords_flags(dwords, rem, dst + prefix, 0);
        return;
    }
    {
        uint32_t end = dst + n - 4u;
        uint32_t mis = end & 3u;
        uint32_t adj, dwords, rem;
        if (mis != 0 && n < 4u) {
            g_ecx = n;
            g_edx = 3;
            g_flag_k = FK_CMP;
            g_flag_a = n;
            g_flag_b = 4;
            g_flag_cf = 1;
            return;
        }
        if (mis != 0) RECOMP_BACKEDGE();
        adj = n - mis;
        dwords = adj >> 2;
        rem = adj & 3u;
        memcpy_dwords_flags(dwords, rem, end - mis, 1);
    }
}

static int memcpy_sse(uint32_t dst, uint32_t src, uint32_t n) {
    return n >= 0x100u && MEM32(0x88633F4u) != 0 && (dst & 15u) == (src & 15u);
}

static void memcpy_impl(void) {
    uint32_t entry = g_esp;
    uint32_t dst = MEM32(entry + 4);
    uint32_t src = MEM32(entry + 8);
    uint32_t n = MEM32(entry + 12);
    int sse = memcpy_sse(dst, src, n);
    MEM32(entry - 4) = g_ebp;
    MEM32(entry - 8) = g_edi;
    MEM32(entry - 12) = g_esi;
    guest_memmove(dst, src, n);
    g_eax = MEM32(entry + 4);
    g_esi = MEM32(entry - 12);
    g_edi = MEM32(entry - 8);
    g_ebp = MEM32(entry - 4);
    if (!sse) memcpy_tail(dst, src, n);
    g_esp = entry + 4;
}

static uint32_t lower_az(uint32_t c) {
    uint32_t t = c - 0x41u;
    if (t <= 0x19u) c += 0x20u;
    return c;
}

static void stricmp_impl(void) {
    uint32_t entry = g_esp;
    uint32_t a = MEM32(entry + 4);
    uint32_t b = MEM32(entry + 8);
    uint32_t pa, pb, ca, cb;
    if (MEM32(0x8861754u) != 0 || a == 0 || b == 0) {
        sub_0060F53A__lifted();
        return;
    }
    /* Both pointers are live: the null check's backedge, then the jump
     * into the compare loop. The loop body backedge sits on the `je`
     * after `cmp`, so a nonzero mismatch counts and the NUL that ends an
     * equal string does not (that exit is the `test eax,eax` / `je`). */
    RECOMP_BACKEDGE();
    MEM32(entry - 4) = g_esi;
    MEM32(entry - 8) = g_edi;
    RECOMP_BACKEDGE();
    pa = a;
    pb = b;
    for (;;) {
        ca = MEM8(pa);
        pa += 1;
        ca = lower_az(ca);
        cb = MEM8(pb);
        pb += 1;
        cb = lower_az(cb);
        if (ca == 0) break;
        RECOMP_BACKEDGE();
        if (ca != cb) break;
    }
    g_flag_a = ca;
    g_flag_b = cb;
    g_flag_cf = ca < cb;
    g_flag_k = FK_CMP;
    g_eax = ca - cb;
    g_ecx = cb;
    g_edx = pb;
    g_esp = entry + 4;
}

static int gpr_abi_diff(const CryoNativeState *a, const CryoNativeState *b) {
    if (a->eax != b->eax || a->ebx != b->ebx || a->esp != b->esp) return 1;
    if (a->esi != b->esi || a->edi != b->edi || a->ebp != b->ebp) return 1;
    if (a->fp_sp != b->fp_sp || a->fp_top != b->fp_top) return 1;
    return 0;
}

void sub_0060F53A(void) {
    CryoNativeState in, native, lifted;
    const char *diff;
    if (!cryo_native_on(0x0060F53Au)) {
        sub_0060F53A__lifted();
        return;
    }
    if (!cryo_native_verify(0x0060F53Au)) {
        stricmp_impl();
        return;
    }
    cryo_native_state_save(&in);
    stricmp_impl();
    cryo_native_state_save(&native);
    cryo_native_state_restore(&in);
    sub_0060F53A__lifted();
    cryo_native_state_save(&lifted);
    diff = cryo_native_state_diff(&native, &lifted);
    icmp_calls++;
    if (diff) icmp_mismatches++;
    cryo_native_report(0x0060F53Au, icmp_calls, icmp_mismatches, diff);
    cryo_native_state_restore(&native);
}

void sub_0060EA70(void) {
    CryoNativeState in, native, lifted;
    uint32_t dst, src, n, entry;
    uint8_t *saved_dst = NULL, *saved_src = NULL, *native_dst = NULL;
    const char *diff = NULL;
    int sse;
    if (!cryo_native_on(0x0060EA70u)) {
        sub_0060EA70__lifted();
        return;
    }
    if (!cryo_native_verify(0x0060EA70u)) {
        memcpy_impl();
        return;
    }
    entry = g_esp;
    dst = MEM32(entry + 4);
    src = MEM32(entry + 8);
    n = MEM32(entry + 12);
    sse = memcpy_sse(dst, src, n);
    cryo_native_state_save(&in);
    if (n) {
        saved_dst = (uint8_t *)malloc(n);
        saved_src = (uint8_t *)malloc(n);
        native_dst = (uint8_t *)malloc(n);
        if (saved_dst) memcpy(saved_dst, (void *)ADDR(dst), n);
        if (saved_src) memcpy(saved_src, (void *)ADDR(src), n);
    }
    memcpy_impl();
    cryo_native_state_save(&native);
    if (n && native_dst) memcpy(native_dst, (void *)ADDR(dst), n);
    cryo_native_state_restore(&in);
    if (n && saved_dst) memcpy((void *)ADDR(dst), saved_dst, n);
    if (n && saved_src) memcpy((void *)ADDR(src), saved_src, n);
    sub_0060EA70__lifted();
    cryo_native_state_save(&lifted);
    if (sse) {
        if (gpr_abi_diff(&native, &lifted)) diff = "gpr";
    } else {
        diff = cryo_native_state_diff(&native, &lifted);
    }
    if (!diff && n && native_dst && memcmp(native_dst, (void *)ADDR(dst), n) != 0) diff = "dest";
    mov_calls++;
    if (diff) mov_mismatches++;
    if (diff && mov_mismatches <= 24) {
        uint32_t at = 0;
        if (n && native_dst) while (at < n && native_dst[at] == ((uint8_t *)ADDR(dst))[at]) at++;
        void_log("[native] memmove mismatch %s dst=%08x src=%08x n=%u sse=%d first=%u nat_eax=%08x lift_eax=%08x nat_ecx=%08x lift_ecx=%08x",
                 diff, dst, src, n, sse, at, native.eax, lifted.eax, native.ecx, lifted.ecx);
    }
    cryo_native_report(0x0060EA70u, mov_calls, mov_mismatches, diff);
    cryo_native_state_restore(&native);
    if (n && native_dst) memcpy((void *)ADDR(dst), native_dst, n);
    free(saved_dst);
    free(saved_src);
    free(native_dst);
}
