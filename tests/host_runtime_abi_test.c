/* Test real CRT entries, not copies of their algorithms. Also builds with
 * the NDK using the same flags as host_ftol_test.c. No device is required by
 * run_host_runtime_test.py (WSL gcc uses the scalar runtime header backend). */
#define main ftol_regression_main
#include "host_ftol_test.c"
#undef main
#include <sys/mman.h>
#define _fpu_cw g_fpu_cw

uint32_t g_ebx, g_esi, g_edi, g_ebp, g_mxcsr;
uint64_t g_fp_round_mask, g_fp_store_mask;
int void_fpu_cmp;

static int failures, cases;
#define EXPECT(expr) do { ++cases; if (!(expr)) { ++failures; \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); } } while (0)

static void prepare(void)
{
    g_esp = 0x10000u;
    g_eax = 0xDEADBEEFu; g_edx = 0x09FC9048u; g_ecx = 0x12345678u;
    g_ebx = 0x23456789u; g_esi = 0x3456789Au;
    g_edi = 0x456789ABu; g_ebp = 0x56789ABCu;
    MEM32(g_esp) = 0xBAADF00Du;
}

static void preserved(void)
{
    EXPECT(g_esp == 0x10004u && MEM32(0x10000u) == 0xBAADF00Du);
    EXPECT(g_ebx == 0x23456789u && g_esi == 0x3456789Au &&
           g_edi == 0x456789ABu && g_ebp == 0x56789ABCu);
}

static void check_ci(void (*entry)(void), double a, double b, int binary, double expected)
{
    prepare();
    FP_PUSH(19.25); g_st_i64[0] = 123;
    FP_PUSH(a);
    if (binary) FP_PUSH(b);
    int depth = g_fp_top;
    entry();
    EXPECT(g_fp_top == depth - binary);
    EXPECT(fabs(g_st[0] - expected) < 1e-12);
    EXPECT(g_st[1] == 19.25 && g_st_i64[1] == 123 && g_st_i64[0] == 0);
    preserved();
    (void)FP_POP(); (void)FP_POP();
}

static uint32_t control(uint32_t value, uint32_t mask)
{
    prepare(); ARG(0) = value; ARG(1) = mask;
    int depth = g_fp_top;
    _controlfp_entry();
    preserved(); EXPECT(g_fp_top == depth);
    return g_eax;
}

static void check_control(void)
{
    fp_set_cw(0x027Fu); g_mxcsr = 0x1F80u;
    EXPECT(control(0, 0) == 0x9001Fu);
    /* Each RC mode must affect both generated fistp and SSE cvt operations. */
    static const int positive[] = {2, 1, 2, 1}, negative[] = {-2, -2, -1, -1};
    for (unsigned rc = 0; rc < 4; ++rc) {
        EXPECT(control(rc << 8, 0x300u) == (0x9001Fu | (rc << 8)));
        EXPECT(((g_fpu_cw >> 10) & 3u) == rc && ((g_mxcsr >> 13) & 3u) == rc);
        EXPECT((int)fp_to_int(1.75) == positive[rc] && (int)fp_to_int(-1.75) == negative[rc]);
        EXPECT(sse_cvt_i32(1.75, 0) == positive[rc] && sse_cvt_i32(-1.75, 0) == negative[rc]);
        EXPECT(check_round(-12.9, 0, (uint64_t)-12LL, g_fpu_cw) == 0); /* _ftol still chops */
    }
    (void)control(0, 0x300u);
    EXPECT((control(0x20000u, 0x30000u) & 0x30000u) == 0x20000u);
    EXPECT((g_fpu_cw & 0x300u) == 0 && g_fp_round_mask == 0);
    EXPECT((control(0x10000u, 0x30000u) & 0x30000u) == 0x10000u);
    EXPECT((g_fpu_cw & 0x300u) == 0x200u && g_fp_round_mask == ~0ull);
    EXPECT((control(0, 0x30000u) & 0x30000u) == 0 && (g_fpu_cw & 0x300u) == 0x300u);
    /* Direct fldcw / a thread switch must be visible, not a private cached CW. */
    fp_set_cw(0x027Fu); g_mxcsr = 0x1F80u;
    EXPECT(control(0, 0) == 0x9001Fu);
    fp_set_cw(0x0B7Fu); g_mxcsr = 0x5F80u;
    EXPECT(control(0, 0) == 0x8021Fu);
    g_mxcsr = 0x1F80u;
    EXPECT(control(0, 0) == 0x8008021Fu); /* differing x87/SSE rounding */
    /* _controlfp cannot change the denormal exception mask. */
    fp_set_cw(0x027Fu); g_mxcsr = 0x1F80u;
    EXPECT(control(0, 0x80000u) == 0x9001Fu);
    EXPECT((g_fpu_cw & 2u) && (g_mxcsr & 0x100u));
    EXPECT(control(0, 0x1Fu) == 0x90000u);
    EXPECT((g_fpu_cw & 0x3Fu) == 2u && (g_mxcsr & 0x1F80u) == 0x100u);
    EXPECT(control(0x1Fu, 0x1Fu) == 0x9001Fu);
    static const uint32_t abstract[] = {0, 0x1000000u, 0x2000000u, 0x3000000u};
    static const uint32_t hardware[] = {0, 0x8040u, 0x8000u, 0x40u};
    for (unsigned i = 0; i < 4; ++i) {
        EXPECT((control(abstract[i], 0x3000000u) & 0x3000000u) == abstract[i]);
        EXPECT((g_mxcsr & 0x8040u) == hardware[i]);
    }
    fp_set_cw(0x027Fu); g_mxcsr = 0x1F80u;
}

static void check_class(void)
{
    static const struct { uint64_t bits; uint32_t result; } values[] = {
        {0x7FF0000000000001ull, 1}, {0xFFF0000000000001ull, 1},
        {0x7FF8000000000000ull, 2}, {0xFFF8000000000000ull, 2},
        {0xFFF0000000000000ull, 4}, {0xBFF0000000000000ull, 8},
        {0x8000000000000001ull, 16}, {0x800FFFFFFFFFFFFFull, 16},
        {0x8000000000000000ull, 32}, {0, 64}, {1, 128},
        {0x000FFFFFFFFFFFFFull, 128}, {0x0010000000000000ull, 256},
        {0x3FF0000000000000ull, 256}, {0x7FF0000000000000ull, 512}
    };
    for (unsigned i = 0; i < sizeof values / sizeof *values; ++i) {
        prepare(); ARG(0) = (uint32_t)values[i].bits; ARG(1) = values[i].bits >> 32;
        _fpclass_entry(); EXPECT(g_eax == values[i].result); preserved();
    }
}

static void check_clear(void)
{
    /* Independent saved x87 and SSE exception bits; keep TOP/condition/CW. */
    static const uint32_t expected[] = {16, 0x80000u, 8, 4, 2, 1};
    for (unsigned i = 0; i < 6; ++i) {
        prepare(); void_fpu_cmp = 0x1FD80 | (1u << i); g_mxcsr = 0x3F80u;
        _clearfp_entry(); EXPECT(g_eax == expected[i]); preserved();
        EXPECT(void_fpu_cmp == 0x17D00 && g_mxcsr == 0x3F80u);
        prepare(); void_fpu_cmp = 2; g_mxcsr = 0x3F80u | (1u << i);
        _clearfp_entry(); EXPECT(g_eax == expected[i] && g_mxcsr == 0x3F80u && void_fpu_cmp == 2);
    }
    prepare(); void_fpu_cmp = 0x1453F; g_mxcsr = 0x1FBFu;
    _clearfp_entry(); EXPECT(g_eax == 0x8001Fu && void_fpu_cmp == 0x14500 && g_mxcsr == 0x1F80u);
    prepare(); _clearfp_entry(); EXPECT(g_eax == 0);
}

int main(void)
{
    void *wanted = (void *)(uintptr_t)(VOID_GUEST_BASE + 0x10000u);
    void *memory = mmap(wanted, 0x10000u, PROT_READ | PROT_WRITE,
                        MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (memory == MAP_FAILED) { perror("guest test stack mmap"); return 2; }
    if (memory != wanted) { fprintf(stderr, "guest test stack address unavailable\n"); munmap(memory, 0x10000u); return 2; }
    failures += ftol_regression_main();
    check_ci(_CIsqrt_entry, 9, 0, 0, 3);
    check_ci(_CIsin_entry, 0.5, 0, 0, sin(0.5));
    check_ci(_CIcos_entry, 0.5, 0, 0, cos(0.5));
    check_ci(_CItan_entry, 0.5, 0, 0, tan(0.5));
    check_ci(_CIexp_entry, 0.5, 0, 0, exp(0.5));
    check_ci(_CIlog_entry, 2, 0, 0, log(2));
    check_ci(_CIasin_entry, 0.5, 0, 0, asin(0.5));
    check_ci(_CIacos_entry, 0.5, 0, 0, acos(0.5));
    check_ci(_CIatan_entry, 0.5, 0, 0, atan(0.5));
    check_ci(_CIsinh_entry, 0.5, 0, 0, sinh(0.5));
    check_ci(_CIcosh_entry, 0.5, 0, 0, cosh(0.5));
    check_ci(_CItanh_entry, 0.5, 0, 0, tanh(0.5));
    check_ci(_CIpow_entry, 2, 3, 1, 8);
    check_ci(_CIatan2_entry, 2, 3, 1, atan2(2, 3));
    check_ci(_CIfmod_entry, 8, 3, 1, 2);
    check_control(); check_class(); check_clear();
    prepare(); ARG(0) = 1; srand_entry(); preserved();
    static const uint32_t randoms[] = {41, 18467, 6334, 26500, 19169};
    for (unsigned i = 0; i < sizeof randoms / sizeof *randoms; ++i) {
        prepare(); rand_entry(); EXPECT(g_eax == randoms[i]); preserved();
    }
    prepare(); ARG(0) = 0x80000000u; abs_entry(); EXPECT(g_eax == 0x80000000u); preserved();
    prepare(); ARG(0) = 7; ARG(1) = 0x89ABCDEFu; ARG(2) = 0x12345678u; ARG(3) = 0;
    _lseeki64_entry(); EXPECT(g_eax == 0xFFFFFFFFu && g_edx == 0xFFFFFFFFu); preserved();
    EXPECT(g_fp_top == 0);
    munmap(memory, 0x10000u);
    printf("%s %d runtime ABI assertions (%d failures)\n", failures ? "FAIL" : "PASS", cases, failures);
    return failures != 0;
}
