/* Condition of a script `if`, body 0x5AF100: cdecl (op), result in eax.
 *
 * op+0x04 is the comparison, +0x14 / +0x18 the operands a / b (kind in the high half, index in the low),
 * +0x2C the flags (0x80: the text did not parse, always false). An immediate is read from +0x10 for a too, although the
 * parser stores that of a at +0x0C: a bug of the game that the scripts live with.
 * Not parsed yet (comparison 0) and an operand of an unknown kind (error message) go to the lifted body.
 */
#include "script_core.h"
#include <math.h>
#include <string.h>

#define VA 0x005AF100u

extern void sub_005AF100__lifted(void);

static int impl_005AF100(void)
{
    int result = script_condition(MEM32(g_esp + 4));
    if (result < 0) return 0;
    g_eax = (uint32_t)result;
    g_ecx = MEM32(COOKIE);
    g_esp += 4;
    return 1;
}

static void verify_005AF100(void)
{
    static unsigned calls, mismatches;
    int native = script_condition(MEM32(g_esp + 4));
    sub_005AF100__lifted();
    if (native < 0) return;
    ++calls;
    mismatches += (uint32_t)native != g_eax;
    cryo_native_report(VA, calls, mismatches, (uint32_t)native != g_eax ? "value" : "match");
}

void sub_005AF100(void)
{
    if (!cryo_native_on(VA)) { sub_005AF100__lifted(); return; }
    if (cryo_native_verify(VA)) { verify_005AF100(); return; }
    if (!impl_005AF100()) sub_005AF100__lifted();
}
