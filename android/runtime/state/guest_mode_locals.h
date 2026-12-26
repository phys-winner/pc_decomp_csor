/* No include guard. Names of the bodies that tools/state_rewrite.py rewrote: l_* locals, l_sp and l_bp host pointers, RC_SELF the address
 * of the body. The macros keep the control flow of the ones in recomp_types.h, so that a PGO profile fits. */
#undef eax
#undef ecx
#undef edx
#undef ebx
#undef esp
#undef ebp
#undef esi
#undef edi
#define eax l_eax
#define ecx l_ecx
#define edx l_edx
#define ebx l_ebx
#define esp ((uint32_t)(uintptr_t)l_sp)
#define ebp l_ebp
#define esi l_esi
#define edi l_edi
#undef FS_BASE
#define FS_BASE g_fs_base          /* fs:[constant] goes through l_fsp */
#undef MEM8
#undef MEM16
#undef MEM32
#undef MEM64
#undef MEMF
#undef MEMD
#define MEM8(addr)   (*(rc_u8  *)RC_PTR0(addr))
#define MEM16(addr)  (*(rc_u16 *)RC_PTR0(addr))
#define MEM32(addr)  (*(rc_u32 *)RC_PTR0(addr))
#define MEM64(addr)  (*(rc_u64 *)RC_PTR0(addr))
#define MEMF(addr)   (*(rc_f32 *)RC_PTR0(addr))
#define MEMD(addr)   (*(rc_f64 *)RC_PTR0(addr))
/* RC_M32(pointer, displacement): the pointer is l_sp, l_bp or RC_PTR(register expression). */
#define RC_M8(p, d)  (*(rc_u8  *)((p) + (d)))
#define RC_M16(p, d) (*(rc_u16 *)((p) + (d)))
#define RC_M32(p, d) (*(rc_u32 *)((p) + (d)))
#define RC_M64(p, d) (*(rc_u64 *)((p) + (d)))
#define RC_MF(p, d)  (*(rc_f32 *)((p) + (d)))
#define RC_MD(p, d)  (*(rc_f64 *)((p) + (d)))

#define RC_PUSH32(val) do { uint32_t _pv = (uint32_t)(val); l_sp -= 4; *(rc_u32 *)l_sp = _pv; } while (0)
#define RC_DROP32() do { l_sp -= 4; } while (0)     /* a push nobody reads */
#define RC_POP32() ({ uint32_t _v = *(rc_u32 *)l_sp; l_sp += 4; _v; })
#define RC_SP_SET(va) (l_sp = RC_PTR(va))
#define RC_BP_SET(va) (l_bp = RC_PTR(va))
#undef RC_EBP
#define RC_EBP ((uint32_t)(uintptr_t)l_bp)

/* A yield: other guest threads run and every global comes back as it was. The locals need no publication; the stack pointer does, because
 * the hook may run a guest call-back of this thread below it, and the body's address, by which the host decides what it may do here. */
#undef RECOMP_BACKEDGE
#define RECOMP_BACKEDGE() do { \
    if (++RECOMP_BACKEDGE_COUNTER >= RECOMP_YIELD_EVERY && recomp_yield_hook) { \
        RECOMP_BACKEDGE_COUNTER = 0; g_esp = esp; g_cur_func = RC_SELF; recomp_yield_hook(); \
    } } while (0)
/* A loop without calls: recomp_backedge_quiet keeps the host registers and with them the guest state (recomp_types.h). The counter is read in
 * memory at every pass, as there: a waiting thread writes it to get the machine at the next one (threads.c). Other threads may have written
 * guest memory meanwhile, and the accesses here are not volatile: hence the memory clobber. */
#undef RC_BACKEDGE_QUIET
#define RC_BACKEDGE_QUIET() do { \
    volatile uint32_t *const _counter = &g_backedges; \
    uint32_t _passes = *_counter + 1u; \
    *_counter = _passes; \
    if (__builtin_expect(_passes >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) { \
        __asm__("bl recomp_backedge_quiet\n\tmov %w0, wzr" : "+r"(_passes) : : "x16", "x17", "x30", "cc", "memory"); \
        *_counter = _passes; \
    } } while (0)

/* The condition of RECOMP_DIAG_RESTORE, which the training build of the profile had behind every call: it is there when clang reads the
 * profile and is folded away after that (RECOMP_LATE_ZERO). */
#undef RC_RESTORE
#define RC_RESTORE() do { uint32_t _late = RECOMP_LATE_ZERO(l_sp); \
    if (_late == 0x109EAB20u || _late == 0x10CE7D30u) void_bioshock_audio_return(_late, 0); } while (0)
/* Direct call: PRE publishes what the callee may read, POST reloads what it may have changed and is read here.
 * H: a body the host replaces or names, which may look at the address of its caller. */
#undef RC_CALL
#undef RC_HCALL
#undef RC_ICALL
#undef RC_TAIL
#undef RC_ITAIL
#define RC_CALL(func, PRE, POST) do { \
    RC_PUSH32(RECOMP_RETADDR); g_esp = esp; PRE \
    func(); \
    l_sp = RC_PTR(g_esp); POST \
    RC_RESTORE(); \
} while (0)
#define RC_HCALL(func, PRE, POST) RC_CALL(func, g_cur_func = RC_SELF; PRE, POST)
/* Unknown target. The stack pointer is published before the resolver: it may run guest code below it. */
#define RC_ICALL(target_va, self, PRE, POST) do { \
    uint32_t _va = (uint32_t)(target_va); \
    l_sp -= 4; *(rc_u32 *)l_sp = RECOMP_RETADDR; g_esp = esp; g_cur_func = (self); PRE \
    recomp_func_t _fn = RECOMP_SITE_RESOLVE(_va); \
    _fn(); \
    l_sp = RC_PTR(g_esp); POST \
    RC_RESTORE(); \
} while (0)
/* Tail jumps: everything the target and this body's callers need is published, the target's own exit does the rest. */
#define RC_TAIL(func, PRE) do { g_esp = esp; PRE func(); } while (0)
#define RC_ITAIL(target_va, self, PRE) do { \
    uint32_t _va = (uint32_t)(target_va); \
    g_cur_func = (self); g_esp = esp; PRE \
    if (_va != RECOMP_RETADDR) { \
        recomp_func_t _fn = RECOMP_SITE_RESOLVE(_va); \
        _fn(); \
    } \
} while (0)
