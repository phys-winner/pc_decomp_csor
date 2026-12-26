/* No include guard. Back to the names of recomp_types.h / guest_state_prefix.h for one body in the short form. */
#undef eax
#undef ecx
#undef edx
#undef ebx
#undef esp
#undef ebp
#undef esi
#undef edi
#define eax g_eax
#define ecx g_ecx
#define edx g_edx
#define ebx g_ebx
#define esp g_esp
#define ebp g_ebp
#define esi g_esi
#define edi g_edi
#undef FS_BASE
#define FS_BASE g_fs_base
#undef MEM8
#undef MEM16
#undef MEM32
#undef MEM64
#undef MEMF
#undef MEMD
#define MEM8(addr)   (*(RECOMP_MEM_QUAL uint8_t  *)RECOMP_MEM_ADDR(addr))
#define MEM16(addr)  (*(RECOMP_MEM_QUAL uint16_t *)RECOMP_MEM_ADDR(addr))
#define MEM32(addr)  (*(RECOMP_MEM_QUAL uint32_t *)RECOMP_MEM_ADDR(addr))
#define MEM64(addr)  (*(RECOMP_MEM_QUAL uint64_t *)RECOMP_MEM_ADDR(addr))
#define MEMF(addr)   (*(RECOMP_MEM_QUAL float    *)RECOMP_MEM_ADDR(addr))
#define MEMD(addr)   (*(RECOMP_MEM_QUAL double   *)RECOMP_MEM_ADDR(addr))
#undef RECOMP_BACKEDGE
#define RECOMP_BACKEDGE() do { \
    if (++RECOMP_BACKEDGE_COUNTER >= RECOMP_YIELD_EVERY && recomp_yield_hook) { \
        RECOMP_BACKEDGE_COUNTER = 0; \
        RECOMP_REGS_OUT(); recomp_yield_hook(); RECOMP_REGS_IN(); \
    } } while (0)
