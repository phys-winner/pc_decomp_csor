/* Material expression evaluator, body 0x5B6C20: cdecl (expression, int *parsed, float *value).
 *
 * expression+0x04 is the op count, +0x1C the ops, 16 bytes each:
 *   word 0  opcode (low half), destination (high half: 1 = *value, else register & 0xFFF)
 *   word 1  operand a (low half), operand b (high half): sign bit 15, kind bits 12-14, index below
 *   word 2, 3  immediate of a, of b
 * Every operand kind but the two indexed ones is a base pointer plus a masked index, so an operand is
 * fetched without a branch and one jump per op is left. The lift keeps the values in doubles and rounds
 * them to float after each step; for + - * / and sqrt of floats that equals the float operation.
 *
 * Count 0 (the text is parsed first) goes to the lifted body. So does every op that calls the CRT math
 * or the engine: as an expression of that one op, built on the guest stack.
 */
#include "script_core.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define VA 0x005B6C20u

void void_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void impl_005B6C20(void)
{
    uint32_t expression = MEM32(g_esp + 4);
    uint32_t backedges = script_evaluate(expression, MEM32(g_esp + 8), MEM32(g_esp + 12));
    g_eax = MEM32(expression + COUNT);
    g_ecx = MEM32(COOKIE);
    g_esp += 4;
    /* One per op in the lift; the hand-over to another guest thread may wait for the end of the expression. */
    g_backedges += backedges;
    if (__builtin_expect(g_backedges >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
}

/* Lifted first, then natively from the same values: every destination of the expression must match.
 * Expressions with engine calls (30, 33-35) are not run twice. */
static void verify_005B6C20(void)
{
    enum { MOST = 64 };
    static unsigned calls, mismatches, skipped;
    static uint64_t ops, opcode[37], kinds[8];
    uint32_t expression = MEM32(g_esp + 4), value = MEM32(g_esp + 12);
    int32_t n = (int32_t)MEM32(expression + COUNT);
    uint32_t to[MOST], before[MOST], expected[MOST], args[4], returned;
    CryoNativeState in;
    const char *bad = NULL;
    int pure = n <= MOST;

    for (int32_t i = 0; i < n; ++i) {
        uint32_t at = MEM32(expression + OPS) + (uint32_t)i * 16u, head = MEM32(at), code = head & 0xFFFFu;
        if (code == 30 || (code >= 33 && code <= 35)) pure = 0;
        ++ops;
        ++opcode[code < 36 ? code : 36];
        ++kinds[(MEM32(at + 4) >> 12) & 7];
        ++kinds[(MEM32(at + 4) >> 28) & 7];
        if (i < MOST) {
            to[i] = head >> 16 == 1 ? value : REGISTERS + ((head >> 16) & 0xFFF) * 4;
            before[i] = MEM32(to[i]);
        }
    }
    if (!pure) { ++skipped; impl_005B6C20(); return; }
    memcpy(args, GPTR(g_esp), sizeof args);
    cryo_native_state_save(&in);
    sub_005B6C20__lifted();
    returned = g_eax;
    for (int32_t i = 0; i < n; ++i) expected[i] = MEM32(to[i]);
    for (int32_t i = n; i-- > 0;) MEM32(to[i]) = before[i];
    cryo_native_state_restore(&in);
    memcpy(GPTR(g_esp), args, sizeof args);
    impl_005B6C20();
    if (g_eax != returned || g_esp != in.esp + 4 || g_ebx != in.ebx || g_esi != in.esi || g_edi != in.edi ||
        g_ebp != in.ebp || g_fp_sp != in.fp_sp || g_fp_top != in.fp_top) bad = "registers";
    for (int32_t i = 0; i < n; ++i) if (MEM32(to[i]) != expected[i]) bad = "value";
    ++calls;
    mismatches += bad != NULL;
    cryo_native_report(VA, calls, mismatches, bad ? bad : "match");
    if (calls % 500000u == 0) {
        void_log("[native] 5B6C20 calls=%u skipped=%u ops=%llu kinds=%llu,%llu,%llu,%llu,%llu,%llu,%llu,%llu", calls, skipped,
                 (unsigned long long)ops, (unsigned long long)kinds[0], (unsigned long long)kinds[1], (unsigned long long)kinds[2],
                 (unsigned long long)kinds[3], (unsigned long long)kinds[4], (unsigned long long)kinds[5],
                 (unsigned long long)kinds[6], (unsigned long long)kinds[7]);
        for (int i = 0; i < 37; ++i)
            if (opcode[i]) void_log("[native] 5B6C20 opcode %d: %llu", i, (unsigned long long)opcode[i]);
    }
}

void sub_005B6C20(void)
{
    if (!cryo_native_on(VA) || MEM32(MEM32(g_esp + 4) + COUNT) == 0) { sub_005B6C20__lifted(); return; }
    if (cryo_native_verify(VA)) { verify_005B6C20(); return; }
    impl_005B6C20();
}
