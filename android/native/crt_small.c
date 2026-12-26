/* Three tiny functions of the C runtime that everything calls:
 *   0x60EA60 (own symbol) fastcall (cookie)          end of a function with a stack cookie: nothing to do when it is intact
 *   0x60E4A0 (own symbol) (number in st0) -> eax     __ftol2_sse: float to integer, toward zero, 0x80000000 when it does not fit
 *   0x615994 (own symbol) cdecl (to, 0, size) -> eax __VEC_memzero, the way of memset for 256 zeros and more
 * Compiled code reads eax only; the flags, ecx and edx are lost by the calling convention. */
#include "native_rt.h"
#include <arm_neon.h>
#include <string.h>

void sub_0060EA60__lifted(void);
void sub_0060E4A0__lifted(void);
void sub_00615994__lifted(void);

void sub_0060EA60(void)
{
    if (__builtin_expect(g_ecx == MEM32(0x006C32A0u) && __atomic_load_n(&cryo_native_plain, __ATOMIC_ACQUIRE) && cryo_native_one_off != 0x0060EA60u, 1)) {
        g_esp += 4;
        return;
    }
    if (g_ecx == MEM32(0x006C32A0u) && cryo_native_on(0x0060EA60u)) { g_esp += 4; return; }
    sub_0060EA60__lifted();
}

static inline void to_integer(void)
{
    double number = g_st[0];
    int64_t wide = vcvtd_s64_f64(number);               /* the nearest 64 bit number when it does not fit, 0 for NaN */
    g_eax = wide == (int32_t)wide && number == number ? (uint32_t)wide : 0x80000000u;
    g_esp += 4;
    (void)fp_pop();
}

static __attribute__((noinline, cold)) void to_integer_rare(void)
{
    if (!MEM32(0x088633F4u) || !cryo_native_on(0x0060E4A0u)) { sub_0060E4A0__lifted(); return; }     /* no SSE2: a 64 bit result */
    to_integer();
}

void sub_0060E4A0(void)
{
    /* what fp_pop() asks is asked first: then nothing here calls, and nothing is saved */
    if (__builtin_expect(!MEM32(0x088633F4u) || !__atomic_load_n(&cryo_native_plain, __ATOMIC_ACQUIRE) || cryo_native_one_off == 0x0060E4A0u
                         || (unsigned)g_fp_top - 1u >= g_fpu_fast_limit || g_fp_sp >= RECOMP_X87_SLOTS - 9, 0)) { to_integer_rare(); return; }
    to_integer();
}

void sub_00615994(void)
{
    uint32_t to = MEM32(g_esp + 4), size = MEM32(g_esp + 12);
    if (!cryo_native_on(0x00615994u) || size < 256 || size > 0x7FFFFFFFu || to > 0xFFFFFFFFu - size) { sub_00615994__lifted(); return; }
    memset(GPTR(to), 0, size);
    g_eax = to;
    g_esp += 4;
}
