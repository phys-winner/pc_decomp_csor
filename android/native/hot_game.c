/* Native replacements for hot integer game bodies.
 *
 * sub_00402031: ILT thunk plus the body at 0x4472F0. Scans count records of
 *   0x34 bytes (MSVC's dword/byte memcmp) and returns a parallel pointer.
 * sub_004081AC: ILT thunk plus the body at 0x46F500. thiscall named-object
 *   lookup. The compare is an inline ASCII case-fold (locale dword
 *   0x8861754 == 0). A nonzero locale, or a null pointer, goes to the
 *   lifted _stricmp so the CRT error path stays the guest's.
 *
 * sub_00406FA0 / sub_004093B8 are not here: switch dispatch over virtual
 *   calls.
 */
#include "native_rt.h"
#include <string.h>

extern void sub_00402031__lifted(void);
extern void sub_004081AC__lifted(void);
extern void sub_0060F53A__lifted(void);

/* RECOMP_CALL publishes these. Native code keeps them at file scope. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

static void flags_test(uint32_t v) {
    g_flag_k = FK_TEST;
    g_flag_a = v;
    g_flag_b = v;
    g_flag_cf = 0;
}

static uint32_t fold_az(uint32_t c) {
    uint32_t t = c - 0x41u;
    if (t > 0x19u) return c;
    return c + 0x20u;
}

/* Stack image of the lifted fast _stricmp, locale 0 and both pointers live.
 * esp on entry is the record argument; query is at +4. Returns with esp
 * back on the record argument and eax/ecx/edx as the lift leaves them. */
static void stricmp_inline(void) {
    uint32_t sp = g_esp;
    uint32_t idx = g_esi;
    uint32_t saved_edi = g_edi;
    uint32_t saved_ebp = g_ebp;
    uint32_t pa, pb, ca, cb;

    g_esp = sp - 4u;
    MEM32(g_esp) = 0xDEAD0000u;
    g_esp -= 4u;
    MEM32(g_esp) = saved_ebp;
    g_ebp = g_esp;
    g_esp -= 4u;
    MEM32(g_esp) = idx;
    /* record is non-null; the backedge sits on the query null check. */
    RECOMP_BACKEDGE();
    g_esp += 4u;
    g_esp += 4u;
    RECOMP_BACKEDGE();
    g_edx = MEM32(g_esp + 8u);
    g_esp -= 4u;
    MEM32(g_esp) = idx;
    pa = MEM32(g_esp + 8u);
    g_esp -= 4u;
    MEM32(g_esp) = saved_edi;
    pb = g_edx;
    for (;;) {
        ca = MEM8(pa);
        pa += 1u;
        ca = fold_az(ca);
        cb = MEM8(pb);
        pb += 1u;
        cb = fold_az(cb);
        if (ca == 0u) break;
        RECOMP_BACKEDGE();
        if (ca != cb) break;
    }
    g_esp += 4u;
    g_eax = ca - cb;
    g_ecx = cb;
    g_edx = pb;
    g_flag_a = ca;
    g_flag_b = cb;
    g_flag_cf = ca < cb;
    g_flag_k = FK_CMP;
    g_esp += 4u;
    g_esi = idx;
    g_edi = saved_edi;
    g_ebp = saved_ebp;
    g_esp += 4u;
}

static void do_stricmp(uint32_t record, uint32_t query) {
    g_esp -= 4u;
    MEM32(g_esp) = query;
    g_esp -= 4u;
    MEM32(g_esp) = record;
    if (MEM32(0x8861754u) != 0u || record == 0u || query == 0u)
        RECOMP_CALL(sub_0060F53A__lifted);
    else
        stricmp_inline();
    g_flag_a = g_esp;
    g_flag_b = 8u;
    g_flag_cf = (g_esp + 8u) < g_esp;
    g_esp += 8u;
    g_flag_k = FK_ADD;
}

/* ---- sub_00402031 (body 0x4472F0) ------------------------------------- */

static unsigned find_calls, find_mis;

/* One 0x34-byte MSVC memcmp. Returns 0 / 1 / -1 and leaves ecx, edx on the
 * byte the lift stopped at. Dword matches take the loop backedge. */
static uint32_t cmp34(uint32_t key, uint32_t rec) {
    uint32_t left = 0x34u;
    uint32_t c = key;
    uint32_t d = rec;
    g_ecx = c;
    g_edx = d;
    for (;;) {
        uint32_t a = MEM32(d);
        uint32_t b = MEM32(c);
        if (a != b) break;
        left -= 4u;
        c += 4u;
        d += 4u;
        g_ecx = c;
        g_edx = d;
        RECOMP_BACKEDGE();
        if (left < 4u) {
            if (left == 0u) return 0u;
            break;
        }
    }
    for (;;) {
        int step;
        for (step = 0; step < 3; step++) {
            uint32_t sb = MEM8(d);
            uint32_t pb = MEM8(c);
            if (sb != pb) {
                g_ecx = c;
                g_edx = d;
                return ((int32_t)(sb - pb) > 0) ? 1u : 0xFFFFFFFFu;
            }
            left -= 1u;
            c += 1u;
            d += 1u;
            g_ecx = c;
            g_edx = d;
            if (left == 0u) return 0u;
        }
        {
            uint32_t sb = MEM8(d);
            uint32_t pb = MEM8(c);
            g_ecx = c;
            g_edx = d;
            if (sb == pb) return 0u;
            return ((int32_t)(sb - pb) > 0) ? 1u : 0xFFFFFFFFu;
        }
    }
}

static void impl_00402031(void) {
    uint32_t entry = g_esp;
    uint32_t cont = MEM32(entry + 4u);
    uint32_t count = MEM32(cont + 8u);
    uint32_t saved_ebx = g_ebx, saved_ebp = g_ebp, saved_esi = g_esi, saved_edi = g_edi;

    g_cur_func = 0x00402031u;
    g_ecx = count;
    g_esp -= 4u; MEM32(g_esp) = saved_ebx;
    g_esp -= 4u; MEM32(g_esp) = saved_ebp;
    g_esp -= 4u; MEM32(g_esp) = saved_esi;
    g_ebx = 0;
    g_esp -= 4u; MEM32(g_esp) = saved_edi;
    MEM32(entry + 4u) = count;
    if ((int32_t)count <= 0) goto none;
    g_edi = MEM32(cont);
    for (;;) {
        uint32_t key = MEM32(entry + 12u);
        uint32_t cmp = cmp34(key, g_edi);
        flags_test(cmp);
        if (cmp == 0u) {
            g_ecx = MEM32(entry + 8u);
            g_edx = MEM32(g_ecx);
            g_eax = MEM32(g_edx + g_ebx * 4u);
            flags_test(0);
            goto pop_all;
        }
        g_ebx += 1u;
        g_edi += 0x34u;
        RECOMP_BACKEDGE();
        if ((int32_t)g_ebx >= (int32_t)count) break;
    }
none:
    g_eax = 0;
    flags_test(0);
pop_all:
    g_edi = saved_edi;
    g_esi = saved_esi;
    g_ebp = saved_ebp;
    g_ebx = saved_ebx;
    g_esp = entry + 4u;
}

static void verify_word(uint32_t va, uint32_t *saved, int *have) {
    *saved = MEM32(va);
    *have = 1;
}

void sub_00402031(void) {
    CryoNativeState in, got, want;
    const char *why;
    uint32_t entry, arg_before, arg_nat;
    int have_arg = 0;
    if (!cryo_native_on(0x00402031u)) { sub_00402031__lifted(); return; }
    if (!cryo_native_verify(0x00402031u)) { impl_00402031(); return; }
    entry = g_esp;
    verify_word(entry + 4u, &arg_before, &have_arg);
    cryo_native_state_save(&in);
    impl_00402031();
    cryo_native_state_save(&got);
    arg_nat = MEM32(entry + 4u);
    cryo_native_state_restore(&in);
    if (have_arg) MEM32(entry + 4u) = arg_before;
    sub_00402031__lifted();
    cryo_native_state_save(&want);
    why = cryo_native_state_diff(&got, &want);
    if (!why && MEM32(entry + 4u) != arg_nat) why = "arg0";
    find_calls++;
    if (why) find_mis++;
    cryo_native_report(0x00402031u, find_calls, find_mis, why);
    cryo_native_state_restore(&got);
    if (have_arg) MEM32(entry + 4u) = arg_nat;
}

/* ---- sub_004081AC (body 0x46F500) ------------------------------------- */

static unsigned look_calls, look_mis;

/* The first eight characters of a name, lower case, as one number. The tables have thousands of names and most searches run to the end of
 * one (a name that is not there); where these eight differ, _stricmp would say "different" too, so only the others are compared in full. */
static uint64_t head_fold(uint64_t x) {
    const uint64_t low = x & UINT64_C(0x7F7F7F7F7F7F7F7F);
    const uint64_t up = (low + UINT64_C(0x3F3F3F3F3F3F3F3F)) & ~(low + UINT64_C(0x2525252525252525)) & ~x & UINT64_C(0x8080808080808080);
    return x | up >> 2;
}
static uint64_t head_of(uint32_t name, uint64_t *mask) {
    uint64_t head = 0, on = 0;
    for (unsigned i = 0; i < 8; ++i) {
        const uint64_t c = MEM8(name + i);
        head |= c << 8 * i;
        on |= UINT64_C(0xFF) << 8 * i;
        if (!c) break;
    }
    *mask = on;
    return head_fold(head);
}

static void impl_004081AC(void) {
    uint32_t entry = g_esp;
    uint32_t query = MEM32(entry + 4u);
    uint32_t saved_ebp = g_ebp, saved_ebx = g_ebx, saved_esi = g_esi, saved_edi = g_edi;

    g_cur_func = 0x004081ACu;
    /* Nonzero locale: the whole body, so _stricmp's CRT path stays lifted. */
    if (MEM32(0x8861754u) != 0u) {
        sub_004081AC__lifted();
        return;
    }
    g_eax = query;
    g_esp -= 4u; MEM32(g_esp) = saved_ebp;
    g_ebp = g_ecx;
    if (query == 0u) {
        g_eax = 0xFFFFFFFFu;
        flags_test(g_eax);
        g_ebp = saved_ebp;
        g_esp = entry + 16u;
        return;
    }
    g_esp -= 4u; MEM32(g_esp) = saved_ebx;
    g_ebx = MEM32(g_ebp + 8u);
    g_esp -= 4u; MEM32(g_esp) = saved_esi;
    g_esi = MEM32(entry + 8u);
    if ((int32_t)g_esi >= 0 && (int32_t)g_esi < (int32_t)g_ebx) {
        uint32_t rec = MEM32(g_ebp) + (uint32_t)((int32_t)g_esi * (int32_t)0x2CC);
        do_stricmp(rec, query);
        flags_test(g_eax);
        if (g_eax == 0u) {
            g_eax = g_esi;
            g_esi = saved_esi;
            g_ebx = saved_ebx;
            g_ebp = saved_ebp;
            g_esp = entry + 16u;
            return;
        }
    }
    g_esp -= 4u; MEM32(g_esp) = saved_edi;
    g_edi = MEM32(entry + 12u);
    g_esi = g_edi;
    if ((int32_t)g_edi < (int32_t)g_ebx) {
        /* edi is the byte cursor. _stricmp pushes that live value. */
        g_edi = (uint32_t)((int32_t)g_edi * (int32_t)0x2CC);
        for (;;) {
            uint32_t rec = MEM32(g_ebp) + g_edi;
            /* Not the last one: its comparison leaves the scratch registers and flags of the whole search. */
            if (MEM32(g_ebp) != 0u && MEM32(entry + 4u) != 0u) {
                uint64_t mask, head = head_of(MEM32(entry + 4u), &mask), name;
                unsigned some = 64;
                while ((int32_t)(g_esi + 1u) < (int32_t)g_ebx && some--) {
                    memcpy(&name, (const void *)ADDR(rec), 8);
                    if (!((head_fold(name) ^ head) & mask)) break;
                    g_esi += 1u;
                    g_edi += 0x2CCu;
                    rec += 0x2CCu;
                }
                if (some == UINT32_MAX) { RECOMP_BACKEDGE(); continue; }
            }
            do_stricmp(rec, MEM32(entry + 4u));
            flags_test(g_eax);
            if (g_eax == 0u) {
                g_eax = g_esi;
                g_edi = saved_edi;
                g_esi = saved_esi;
                g_ebx = saved_ebx;
                g_ebp = saved_ebp;
                g_esp = entry + 16u;
                return;
            }
            g_esi += 1u;
            g_edi += 0x2CCu;
            RECOMP_BACKEDGE();
            if ((int32_t)g_esi >= (int32_t)g_ebx) break;
        }
    }
    g_edi = saved_edi;
    g_esi = saved_esi;
    g_ebx = saved_ebx;
    g_eax = 0xFFFFFFFFu;
    flags_test(g_eax);
    g_ebp = saved_ebp;
    g_esp = entry + 16u;
}

void sub_004081AC(void) {
    CryoNativeState in, got, want;
    const char *why;
    if (!cryo_native_on(0x004081ACu)) { sub_004081AC__lifted(); return; }
    if (!cryo_native_verify(0x004081ACu)) { impl_004081AC(); return; }
    cryo_native_state_save(&in);
    impl_004081AC();
    cryo_native_state_save(&got);
    cryo_native_state_restore(&in);
    sub_004081AC__lifted();
    cryo_native_state_save(&want);
    why = cryo_native_state_diff(&got, &want);
    look_calls++;
    if (why) look_mis++;
    cryo_native_report(0x004081ACu, look_calls, look_mis, why);
    cryo_native_state_restore(&got);
}
