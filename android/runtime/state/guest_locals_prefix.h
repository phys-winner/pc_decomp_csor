/* Forced include of the sources that tools/state_rewrite.py wrote (build_android.py --state-locals). A file starts in locals mode; a body
 * that keeps the short form is enclosed in guest_mode_globals.h / guest_mode_locals.h. */
#ifndef GUEST_LOCALS_PREFIX_H
#define GUEST_LOCALS_PREFIX_H
#include "../guest_state_prefix.h"
#if !defined(RECOMP_GUEST_CPU) || !defined(RECOMP_GUEST_STATE_SEPARATE) || !defined(RECOMP_NO_C1) || defined(RECOMP_LOCAL_REGS) || defined(RECOMP_TRACE)
#error "tools/state_locals.py needs the short form and replaces the other profiles"
#endif
_Static_assert(VOID_GUEST_BASE == 0x2000000000ull, "a host pointer's low half must be the guest address");

/* Guest memory as ordinary, possibly unaligned objects. The machine changes hands only inside calls, and a call clobbers memory. */
typedef uint8_t  __attribute__((may_alias)) rc_u8;
typedef uint16_t __attribute__((may_alias, aligned(1))) rc_u16;
typedef uint32_t __attribute__((may_alias, aligned(1))) rc_u32;
typedef uint64_t __attribute__((may_alias, aligned(1))) rc_u64;
typedef float    __attribute__((may_alias, aligned(1))) rc_f32;
typedef double   __attribute__((may_alias, aligned(1))) rc_f64;

/* The pointer of a guest address: opaque to the compiler for accesses with a displacement (recomp_pointer, see ADDR_D for the wrap),
 * base + index for one without. */
#define RC_PTR(va)  ((uint8_t *)recomp_pointer((uint32_t)(va)))
#define RC_PTR0(va) ((uint8_t *)recomp_mem_addr((uint32_t)(va)))

/* Macros: a union that crosses a function, even an inlined one, is split into two 64-bit halves. */
#define rc_xmm_ld(p) ({ xmm_t _in; memcpy(&_in, (p), 16); _in; })
#define rc_xmm_st(p, v) ({ xmm_t _out = (v); memcpy((p), &_out, 16); (void)0; })
#include "guest_mode_locals.h"
#endif
