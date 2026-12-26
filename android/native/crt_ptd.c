/* Native sub_0061560B (__getptd of the EXE's CRT): the per-thread block behind rand, errno and every locale-aware
 * CRT call. The original asks kernel32 four times (GetLastError, TlsGetValue for the getter, the getter for the block,
 * SetLastError). Both slots are also in the TEB, which TlsSetValue and TlsFree keep equal to the host's table
 * (threads.c), so the usual case is two loads.
 * Effects kept: eax, esp, the flags of the last `test esi, esi`; ecx and edx stay as they were, and the last error
 * ends as it began. Not reproduced: the dead stack slots below esp. Everything else (no block yet, a real FlsGetValue,
 * an index outside the TEB's 64 slots) goes to the lifted body as a whole. */
#include "native_rt.h"

extern void sub_0061560B__lifted(void);

#define PTD_FLS_INDEX 0x006C3450u
#define PTD_TLS_INDEX 0x006C3454u
#define IAT_TLS_GET_VALUE 0x088649ACu
#define TEB_TLS_SLOTS 0xE10u

static unsigned ptd_calls, ptd_bad;

static inline uint32_t ptd_block(void) {
    uint32_t get = MEM32(PTD_TLS_INDEX), slot = MEM32(PTD_FLS_INDEX), teb = g_fs_base;
    if (!teb || get >= 64u || slot >= 64u) return 0;
    uint32_t getter = MEM32(teb + TEB_TLS_SLOTS + 4u * get);
    if (!getter || getter != MEM32(IAT_TLS_GET_VALUE)) return 0;
    return MEM32(teb + TEB_TLS_SLOTS + 4u * slot);
}

static __attribute__((noinline, cold)) void ptd_verify(uint32_t block) {
    uint32_t sp = g_esp, c = g_ecx, d = g_edx;
    sub_0061560B__lifted();
    ++ptd_calls;
    const char *diff = g_eax != block ? "eax" : g_esp != sp + 4u ? "esp" : g_ecx != c || g_edx != d ? "ecx/edx" :
        g_flag_k != FK_TEST || g_flag_a != block || g_flag_b != block || g_flag_cf ? "flags" : NULL;
    if (diff) ++ptd_bad;
    cryo_native_report(0x0061560B, ptd_calls, ptd_bad, diff);
}

void sub_0061560B(void) {
    uint32_t block = cryo_native_on(0x0061560B) ? ptd_block() : 0;
    if (!block) { sub_0061560B__lifted(); return; }
    if (cryo_native_verify(0x0061560B)) { ptd_verify(block); return; }
    g_eax = block;
    g_flag_k = FK_TEST; g_flag_a = g_flag_b = block; g_flag_cf = 0;
    g_esp += 4u;
}
