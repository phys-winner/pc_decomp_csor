/* Native sub_0060E030 (_CIsqrt). The lift stores st0 as a double, classifies
 * it, and on the fast path replaces st0 with libm sqrt (double, not 80-bit).
 * cw other than 0x027F, and NaN/negative inputs while dword [0x88613D4] is 0
 * (the CRT matherr chain), fall back to the lifted body. Depth is unchanged.
 * edx's low 16 becomes the control word, matching fnstcw into the saved edx. */
#include "native_rt.h"

#include <string.h>

extern void sub_0060E030__lifted(void);
extern VOID_HIDDEN void (*recomp_yield_hook)(void);

static unsigned sqrt_calls, sqrt_mismatches;

static void backedge(void) {
    if (++g_backedges >= 0x10000u && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
}

static void epilogue(uint32_t hi, int keep_eax) {
    uint16_t cw = g_fpu_cw;
    uint32_t before, sum;
    if (MEM32(0x88613D4) != 0) {
        if (!keep_eax) g_eax = hi;
    } else {
        g_eax = (hi & 0xFFFF0000u) | cw;
        g_ecx = 0x006C3260u;
    }
    g_edx = (g_edx & 0xFFFF0000u) | cw;
    /* sub_0060E030's own `add esp, 0xc` overwrites the inner flags. */
    before = g_esp - 0xCu;
    sum = before + 0xCu;
    g_flag_a = before;
    g_flag_b = 0xCu;
    g_flag_cf = sum < before;
    g_flag_k = FK_ADD;
    g_esp += 4;
}

static void sqrt_impl(void) {
    uint32_t sp = g_esp;
    uint32_t lo, hi, mag;
    uint64_t bits;
    int special, negative, nan, global_off;
    if (g_fpu_cw != 0x027F) {
        sub_0060E030__lifted();
        return;
    }
    memcpy(&bits, &g_st[0], 8);
    lo = (uint32_t)bits;
    hi = (uint32_t)(bits >> 32);
    special = (hi & 0x7FF00000u) == 0x7FF00000u;
    mag = (hi & 0x7FFFFFFFu) | lo;
    negative = (hi & 0x80000000u) && mag;
    nan = special && ((hi & 0x000FFFFFu) || lo);
    global_off = MEM32(0x88613D4) == 0;
    /* matherr (sub_006144F7) runs for NaN and nonzero negatives when the dword is 0. */
    if (global_off && (nan || negative)) {
        sub_0060E030__lifted();
        return;
    }
    /* fst qword [esp] after `sub esp, 0xc`, then the call slot and fnstcw-over-edx. */
    *(uint64_t *)ADDR(sp - 12) = bits;
    *(uint32_t *)ADDR(sp - 16) = 0xDEAD0000u;
    *(uint32_t *)ADDR(sp - 20) = (g_edx & 0xFFFF0000u) | (uint32_t)g_fpu_cw;

    /* -0 takes the sign test, one backedge, then fsqrt. eax stays 0x80000000. */
    if ((hi & 0x80000000u) && mag == 0) {
        backedge();
        g_st[0] = sqrt(g_st[0]);
        epilogue(hi, 0);
        return;
    }
    if (!special && !negative) {
        g_st[0] = sqrt(g_st[0]);
        epilogue(hi, 0);
        return;
    }
    if (!special) {
        /* Finite negative: no backedge before the domain-error fld. */
        fp_pop();
        fp_push(fp_ld80((const uint8_t *)ADDR(0x6C33D0)));
        g_eax = 1;
        epilogue(hi, 1);
        return;
    }
    /* Exponent is all-ones: +inf, -inf, or NaN. The lift's je is taken. */
    backedge();
    if ((hi & 0x000FFFFFu) != 0) {
        /* call sub_0061456C pushes the dummy return under the saved edx. */
        *(uint32_t *)ADDR(sp - 24) = 0xDEAD0000u;
        /* bit 0x80000 set returns eax=7; clear adds the 1.0 qword. */
        if (hi & 0x00080000u) g_eax = 7;
        else {
            g_st[0] += *(double *)ADDR(0x69B4D0);
            g_eax = 1;
        }
        epilogue(hi, 1);
        return;
    }
    backedge();
    if (lo != 0) {
        *(uint32_t *)ADDR(sp - 24) = 0xDEAD0000u;
        g_st[0] += *(double *)ADDR(0x69B4D0);
        g_eax = 1;
        epilogue(hi, 1);
        return;
    }
    backedge();
    if (hi & 0x80000000u) {
        fp_pop();
        fp_push(fp_ld80((const uint8_t *)ADDR(0x6C33D0)));
        g_eax = 1;
        epilogue(hi, 1);
        return;
    }
    /* +inf: the sign test cleared eax before fsqrt. */
    g_st[0] = sqrt(g_st[0]);
    epilogue(0, 0);
}

static __attribute__((noinline)) void any_sqrt(void) {
    CryoNativeState in, native, lifted;
    const char *diff;
    if (!cryo_native_on(0x0060E030u)) {
        sub_0060E030__lifted();
        return;
    }
    if (!cryo_native_verify(0x0060E030u)) {
        sqrt_impl();
        return;
    }
    cryo_native_state_save(&in);
    sqrt_impl();
    cryo_native_state_save(&native);
    cryo_native_state_restore(&in);
    sub_0060E030__lifted();
    cryo_native_state_save(&lifted);
    diff = cryo_native_state_diff(&native, &lifted);
    sqrt_calls++;
    if (diff) sqrt_mismatches++;
    cryo_native_report(0x0060E030u, sqrt_calls, sqrt_mismatches, diff);
    cryo_native_state_restore(&native);
}

void sub_0060E030(void) {
    uint64_t bits;
    memcpy(&bits, &g_st[0], sizeof bits);
    /* A positive finite number at the game's precision. None of the 318 call sites reads eax, ecx, edx or the flags after the call,
     * so they stay as they are. Switch 0060E04D. */
    if (bits < 0x7FF0000000000000ull && g_fpu_cw == 0x027F && cryo_native_on(0x0060E04Du) && cryo_native_on(0x0060E030u) && !cryo_native_verify(0x0060E030u)) {
        g_st[0] = sqrt(g_st[0]);
        g_esp += 4;
        return;
    }
    any_sqrt();
}
