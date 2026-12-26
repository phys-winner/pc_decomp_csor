/* P2d: skip unequal integer keys in the hot lookup called by 004DBD50.
 * Every matching key and all floating-point operations remain lifted.
 * The build-copy seam does not create a guest call or return-address write. */
#include "library_ports.h"

void sub_00408134__lifted(void);
void sub_00408134(void) { sub_00408134__lifted(); }

/* The original mismatch tail is executable-token checked by the build tool. */
static void scan_oracle(void) {
    uint32_t _cf = g_flag_cf, _flag_k = g_flag_k;
    uint32_t _flag_a = g_flag_a, _flag_b = g_flag_b;
    RECOMP_REGS_LOCALS
L_004CEDD4:
    if (MEM32(edx * 4 + 0x1B91F38) == edi) goto L_004CEE23;
/* P2D_ORACLE_BEGIN */
L_004CEE1C:
    _flag_a = (uint32_t)(edx); _flag_b = (uint32_t)(1);
    _cf = (uint32_t)((uint32_t)(_flag_a + _flag_b) < (uint32_t)_flag_a);
    edx = edx + 1; /* 0x004CEE1C: add edx, 1 */
    _flag_k = FK_ADD;
    /* cmp edx, esi */ /* 0x004CEE1F: cmp edx, esi */
    _flag_a = (uint32_t)(edx); _flag_b = (uint32_t)(esi);
    _cf = (uint32_t)CMP_B(_flag_a, _flag_b);
    _flag_k = FK_CMP;
    RECOMP_BACKEDGE();
    if (CMP_B(_flag_a, _flag_b)) goto L_004CEDD4; /* 0x004CEE21: jb 0x4cedd4 */
/* P2D_ORACLE_END */
L_004CEE23:
    g_flag_k = _flag_k; g_flag_a = _flag_a;
    g_flag_b = _flag_b; g_flag_cf = _cf;
    RECOMP_REGS_OUT();
}

static void scan_native(void) {
    uint32_t cursor = g_edx, count = g_esi, key = g_edi;
    const uint32_t *ids = (const uint32_t *)ADDR(0x1b91f38);
    while (cursor < count && ids[cursor] != key) ++cursor;
    g_edx = cursor;
    port_flags(FK_CMP, cursor, count, cursor < count);
}

int cryo_load_point_scan(void) {
    enum { VA = 0x004DBD50u, THUNK = 0x00406E15u, HELPER = 0x00408134u,
           IDS = 0x01B91F38u, MAX_COUNT = 1048576 };
    static unsigned calls, bad;
    uint32_t start = g_edx, count = g_esi;
    if (!cryo_native_on(VA) || !cryo_native_on(THUNK) || !cryo_native_on(HELPER) ||
        start >= count || count > MAX_COUNT || !port_stack_valid() ||
        !port_range(IDS + start * 4, (count - start) * 4, 0) ||
        MEM32(IDS + start * 4) == g_edi) return 0;
    /* The only writes are EDX and lazy flags. No destination buffer, stack
     * scratch, FPU slot, MMX slot, or guest object is written by this kernel. */
    if (!cryo_native_verify(VA) && !cryo_native_verify(THUNK) &&
        !cryo_native_verify(HELPER)) { scan_native(); return 1; }
    CryoNativeState in, fast, slow;
    uint8_t before[96], after[96];
    const char *diff;
    memcpy(before, (void *)ADDR(g_esp - 64), sizeof before);
    cryo_native_state_save(&in);
    scan_native(); cryo_native_state_save(&fast);
    memcpy(after, (void *)ADDR(in.esp - 64), sizeof after);
    cryo_native_state_restore(&in);
    memcpy((void *)ADDR(in.esp - 64), before, sizeof before);
    scan_oracle(); cryo_native_state_save(&slow);
    diff = cryo_native_state_diff(&fast, &slow);
    if (!diff && memcmp(after, (void *)ADDR(in.esp - 64), sizeof after)) diff = "stack/args";
    ++calls; if (diff) ++bad;
    cryo_native_report(VA, calls, bad, diff);
    cryo_native_state_restore(&fast);
    memcpy((void *)ADDR(in.esp - 64), after, sizeof after);
    return 1;
}
