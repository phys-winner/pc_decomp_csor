/* Exercise the shipped CRT entry, including EDX:EAX and x87/guest stack ABI.
 * Build with the NDK, -ffunction-sections -fdata-sections -Wl,--gc-sections;
 * unused CRT exports and their host dependencies are discarded. */
#ifndef CRYO_TEST_CRT_SOURCE
#define CRYO_TEST_CRT_SOURCE "../android/host/msvcrt.c"
#endif
#include CRYO_TEST_CRT_SOURCE

uint32_t g_eax, g_ecx, g_edx, g_esp;
int g_fp_top;
uint16_t g_fpu_cw;
uint16_t g_fpu_sw, g_fpu_tw = 0xffff;
unsigned g_fpu_top_bias;
uint8_t g_fpu_irregular;
int void_fpu_cmp;
#ifdef RECOMP_X87_WINDOW
double g_st_win[RECOMP_X87_SLOTS];
int64_t g_st_i64_win[RECOMP_X87_SLOTS];
int g_fp_sp = RECOMP_X87_SLOTS / 2;
#else
double g_st[8];
int64_t g_st_i64[8];
#endif

static int check_round(double input, int64_t shadow, uint64_t expected, uint16_t cw)
{
    FP_PUSH(19.25);
    FP_PUSH(input);
    g_st_i64[0] = shadow;
    g_eax = 0xDEADBEEFu;
    g_edx = 0x09FC9048u; /* the stale sound pointer seen on the tablet */
    g_esp = 0x1000u;
    g_fpu_cw = cw;
    _ftol_entry();
    uint64_t actual = ((uint64_t)g_edx << 32) | g_eax;
    int ok = actual == expected && g_esp == 0x1004u && g_fp_top == 1 &&
             g_st[0] == 19.25 && g_fpu_cw == cw;
    (void)FP_POP();
    if (!ok) fprintf(stderr, "FAIL %.17g: %016llx expected %016llx\n", input,
                     (unsigned long long)actual, (unsigned long long)expected);
    return !ok;
}

static int check(double input, int64_t shadow, uint64_t expected)
{
    /* Round down must not override __ftol's truncation. */
    return check_round(input, shadow, expected, 0x077Fu);
}

int main(void)
{
    int failed = 0;
    failed += check(0.0, 0, 0);
    failed += check(12.9, 0, 12);
    failed += check(-12.9, 0, (uint64_t)-12LL);
    failed += check(2147483648.0, 0, 0x80000000ull);
    failed += check(4294967296.0, 0, 0x100000000ull); /* unity 32.32 sample step */
    failed += check(3946001203.2, 0, 3946001203ull); /* 44.1/48 kHz */
    failed += check(-4294967297.75, 0, (uint64_t)-4294967297LL);
    failed += check(0x1p63, 0, 0x8000000000000000ull);
    failed += check(-0x1p63, 0, 0x8000000000000000ull);
    failed += check(INFINITY, 0, 0x8000000000000000ull);
    failed += check(NAN, 0, 0x8000000000000000ull);
    failed += check((double)INT64_MAX, INT64_MAX, 0x7FFFFFFFFFFFFFFFull);
    puts(failed ? "FAIL __ftol ABI" : "PASS 12 __ftol ABI cases");
    return failed != 0;
}
