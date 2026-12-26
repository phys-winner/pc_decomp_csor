#ifndef CRYO_NATIVE_RT_H
#define CRYO_NATIVE_RT_H

#include <stdint.h>

#ifndef RECOMP_TYPES_H
#include "recomp_types.h"
#endif

/* CRYO_NATIVE: unset = all on; "0" = all off; comma-separated hex VAs = those off.
 * CRYO_NATIVE_VERIFY: unset = off; "1" = all on; comma-separated hex VAs = those on.
 * Both are read once. */
int cryo_native_on_slow(uint32_t va);
int cryo_native_verify_slow(uint32_t va);
/* The options never change after the first query. native_rt.c publishes plain = 1 when nothing is
 * verified and at most one address is off (the shipped default); then no call is needed. */
extern int cryo_native_plain;
extern uint64_t cryo_native_one_off;   /* that address, or ~0 */
static inline int cryo_native_on(uint32_t va) {
    if (__builtin_expect(__atomic_load_n(&cryo_native_plain, __ATOMIC_ACQUIRE), 1)) return va != cryo_native_one_off;
    return cryo_native_on_slow(va);
}
static inline int cryo_native_verify(uint32_t va) {
    if (__builtin_expect(__atomic_load_n(&cryo_native_plain, __ATOMIC_ACQUIRE), 1)) return 0;
    return cryo_native_verify_slow(va);
}
void cryo_native_report(uint32_t va, unsigned calls, unsigned mismatches, const char *detail);

/* Architectural snapshot used by verify mode. Inactive x87 window slots outside
 * the current top eight are not guest-visible and are not saved. */
typedef struct CryoNativeState {
    RECOMP_SAVED_REGS;
    uint32_t flag_k, flag_a, flag_b, flag_cf;
    uint32_t backedges;
    uint64_t mm[8];
    int fp_sp, fp_top, fpu_cmp;
    uint16_t cw, sw, tw, raw_sw, raw_tw;
    uint8_t irregular;
    unsigned top_bias;
    double st[8];
    int64_t sti[8];
    uint8_t below[48];
} CryoNativeState;

void cryo_native_state_save(CryoNativeState *state);
void cryo_native_state_restore(const CryoNativeState *state);
/* NULL when equal. */
const char *cryo_native_state_diff(const CryoNativeState *a, const CryoNativeState *b);

#endif
