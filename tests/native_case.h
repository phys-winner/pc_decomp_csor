/* Shared harness of the aarch64 differential tests of android/native (tests/native_case.py).
 * Include it once, from the harness of one test. */
#include "recomp_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

__asm__(".globl g_guest_mem\n\t.set g_guest_mem, 0x2000000000");
#ifdef RECOMP_GUEST_CPU
uint32_t g_backedges;
struct recomp_cpu g_cpu = { .r_fp_sp = 128, .r_fpu_fast_limit = 8, .r_fpu_cw = 0x027F, .r_fpu_tw = 0xFFFF, .r_mxcsr = 0x1F80, .r_fs_base = 0x7FFD0000u,
                            .r_fp_round_mask = ~0ull, .r_fp_store_mask = ~0ull };
#else
uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr = 0x1F80, g_backedges, g_cur_func, g_fs_base = 0x7FFD0000u;
uint64_t g_mm[8], g_fp_round_mask = ~0ull, g_fp_store_mask = ~0ull;
__typeof__(g_xmm) g_xmm;
uint16_t g_fpu_cw = 0x027F, g_fpu_sw, g_fpu_tw = 0xFFFF;
uint8_t g_fpu_c1, g_fpu_irregular;
unsigned g_fpu_top_bias, g_fpu_fast_limit = 8;
int g_fp_sp = 128, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
#endif
void (*recomp_yield_hook)(void);
#ifdef RECOMP_GUEST_CPU
RECOMP_BACKEDGE_QUIET_CODE(nc_backedge_quiet_run);
__attribute__((used)) void nc_backedge_quiet_run(void) {
    struct recomp_cpu state = g_cpu;
    g_backedges = 0;
    recomp_yield_hook();
    g_cpu = state;
}
#ifdef RECOMP_FLAG_CHECK
/* CRYO_CALL_FACTS=1: loops hand over at every fifth pass, to a thread that leaves nothing as it was */
static void nc_other_thread(void) {
    struct recomp_cpu state = g_cpu;
    memset(&g_cpu, 0x5A, sizeof g_cpu);
    __asm__ volatile("" : : "m"(g_cpu));
#define NC_TRASH(n) "movi v" #n ".16b, #0x5a\n\t"
    __asm__ volatile(NC_TRASH(0) NC_TRASH(1) NC_TRASH(2) NC_TRASH(3) NC_TRASH(4) NC_TRASH(5) NC_TRASH(6) NC_TRASH(7) NC_TRASH(16) NC_TRASH(17)
                     NC_TRASH(18) NC_TRASH(19) NC_TRASH(20) NC_TRASH(21) NC_TRASH(22) NC_TRASH(23) NC_TRASH(24) NC_TRASH(25) NC_TRASH(26)
                     NC_TRASH(27) NC_TRASH(28) NC_TRASH(29) NC_TRASH(30) NC_TRASH(31)
                     "mov x0, #77\n\tmov x1, x0\n\tmov x2, x0\n\tmov x3, x0\n\tmov x4, x0\n\tmov x5, x0\n\tmov x6, x0\n\tmov x7, x0\n\t"
                     "mov x9, x0\n\tmov x10, x0\n\tmov x11, x0\n\tmov x12, x0\n\tmov x13, x0\n\tmov x14, x0\n\tmov x15, x0"
                     : : : "x0", "x1", "x2", "x3", "x4", "x5", "x6", "x7", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "v0", "v1", "v2", "v3",
                       "v4", "v5", "v6", "v7", "v16", "v17", "v18", "v19", "v20", "v21", "v22", "v23", "v24", "v25", "v26", "v27", "v28", "v29", "v30", "v31");
    g_cpu = state;
}
__attribute__((constructor)) static void nc_other_thread_init(void) { recomp_yield_hook = nc_other_thread; }
#endif
#endif
void (*recomp_spin_hook)(void);
static int nc_log;     /* a harness that wants to see the lines of the log sets it */
void void_log(const char *fmt, ...) { if (nc_log) { __builtin_va_list args; __builtin_va_start(args, fmt); vprintf(fmt, args); __builtin_va_end(args); putchar('\n'); } }
/* an indirect call: a test sets the resolver of the targets that it plays */
static recomp_func_t (*nc_resolver)(uint32_t va);
recomp_func_t nc_body(uint32_t va);
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) {
    recomp_func_t to = nc_resolver ? nc_resolver(va) : NULL;
    if (!to) to = nc_body(va);
    if (!to) { fprintf(stderr, "indirect call to %x\n", va); abort(); }
    return to;
}
void void_bioshock_audio_return(void) {}
void void_lift_trap(uint32_t at, const char *why) { fprintf(stderr, "trap %x %s\n", at, why); abort(); }

/* Instruction counts between BEGIN(k) and END(k), k 0-15: hints seen by the qemu plugin, no-ops elsewhere. */
#define NC_HINT(n) __asm__ volatile("hint #%0" :: "i"(n) : "memory")
#define BEGIN(k) NC_HINT(80 + (k))
#define END(k) NC_HINT(96 + (k))

static uint64_t nc_seed = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { nc_seed ^= nc_seed << 13; nc_seed ^= nc_seed >> 7; nc_seed ^= nc_seed << 17; return (uint32_t)(nc_seed >> 16); }
static uint32_t below(uint32_t n) { return rnd() % n; }
static uint32_t bits_of(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float float_of(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
/* A coordinate: mostly ordinary, sometimes equal to another one, zero, tiny, huge, infinite or NaN. */
static float coordinate(unsigned odd) {
    static const uint32_t special[] = {0, 0x80000000u, 0x3F800000u, 0xBF800000u, 1, 0x80000001u, 0x00800000u, 0x7F7FFFFFu,
                                       0xFF7FFFFFu, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0x34000000u, 0x4B800000u};
    if (odd && below(odd) == 0) return float_of(special[below(sizeof special / sizeof *special)]);
    if (below(8) == 0) return (float)(int)below(5) - 2.0f;
    return ((float)(int32_t)rnd()) * (1.0f / 16777216.0f) * (below(3) ? 1.0f : 0.01f);
}
static void nc_map(void) {
    void *m = mmap((void *)ADDR(0), 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
    if (m != (void *)ADDR(0)) { perror("mmap"); exit(2); }
}
static void nc_image(const char *path) {     /* sections of the rebased PE at their addresses */
    FILE *f = fopen(path, "rb");
    static uint8_t h[4096];
    uint32_t pe, n, opt, base;
    if (!f || fread(h, 1, sizeof h, f) < 1024) { perror(path); exit(2); }
    memcpy(&pe, h + 0x3C, 4);
    n = h[pe + 6]; opt = h[pe + 20] | h[pe + 21] << 8;
    memcpy(&base, h + pe + 52, 4);
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t s[4];
        memcpy(s, h + pe + 24 + opt + 40 * i + 8, 16);
        fseek(f, s[3], SEEK_SET);
        if (fread((void *)ADDR(base + s[1]), 1, s[2] < s[0] || !s[0] ? s[2] : s[0], f) == 0) continue;
    }
    fclose(f);
}
/* equal as values: a NaN equals any other NaN (its payload depends on the operand order the compiler picks) */
static int same_float(uint32_t a, uint32_t b) {
    return a == b || ((a & 0x7FFFFFFFu) > 0x7F800000u && (b & 0x7FFFFFFFu) > 0x7F800000u);
}
typedef struct { uint32_t eax, ecx, edx, ebx, esp, esi, edi, ebp, fk, fa, fb, fc; int fp_sp, fp_top; double st[8]; } nc_regs;
static void nc_save(nc_regs *r) {
    *r = (nc_regs){g_eax, g_ecx, g_edx, g_ebx, g_esp, g_esi, g_edi, g_ebp, g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_fp_sp, g_fp_top, {0}};
    for (int i = 0; i < 8; ++i) r->st[i] = i < g_fp_top ? g_st[i] : 0.0;
}
static void nc_load(const nc_regs *r) {
    g_eax = r->eax; g_ecx = r->ecx; g_edx = r->edx; g_ebx = r->ebx; g_esp = r->esp; g_esi = r->esi; g_edi = r->edi; g_ebp = r->ebp;
    g_flag_k = r->fk; g_flag_a = r->fa; g_flag_b = r->fb; g_flag_cf = r->fc; g_fp_sp = r->fp_sp; g_fp_top = r->fp_top;
    for (int i = 0; i < 8; ++i) g_st[i] = i < g_fp_top ? r->st[i] : 0.0;
}
/* eax, esp, the callee-saved registers and the live x87 stack */
static const char *nc_differs(const nc_regs *a, const nc_regs *b) {
    if (a->eax != b->eax) return "eax";
    if (a->esp != b->esp) return "esp";
    if (a->ebx != b->ebx || a->esi != b->esi || a->edi != b->edi || a->ebp != b->ebp) return "callee-saved";
    if (a->fp_top != b->fp_top) return "x87 depth";
    if (memcmp(a->st, b->st, sizeof a->st)) return "x87 value";
    return NULL;
}

/* Every seed gets a stream of its own. The harnesses only skip 7 numbers per seed: such streams fall into step again after a few cases, so
 * seeds 2, 3 and 4 used to repeat most cases of seed 1. Seeds 1 and 99 (the counts) keep the old stream. */
int nc_main(int argc, char **argv);
int main(int argc, char **argv) {
    unsigned long long seed = argc > 3 ? strtoull(argv[3], NULL, 10) : 1;
    if (seed != 1 && seed != 99) {
        seed = (seed + 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull;
        seed = (seed ^ seed >> 27) * 0x94D049BB133111EBull;
        nc_seed = (seed ^ seed >> 31) | 1;
    }
    return nc_main(argc, argv);
}
#define main nc_main
