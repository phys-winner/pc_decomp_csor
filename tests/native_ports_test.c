/* Production wrappers versus extracted, unmodified lifted algorithms. */
#include "native_rt.h"
#include <sys/mman.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TARGET(x) void sub_##x(void); void sub_##x##__lifted(void)
TARGET(0060E580); TARGET(0061C500); TARGET(18155FE0); TARGET(302F4125); TARGET(302F5FD9);
uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw, g_fpu_sw, g_fpu_tw;
unsigned g_fpu_top_bias;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);
void void_log(const char *fmt, ...) { (void)fmt; }
void sub_0061593D(void) { fputs("unexpected SSE helper\n", stderr); abort(); }
void sub_00615994(void) { fputs("unexpected SSE recursion\n", stderr); abort(); }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) { (void)site; (void)va; abort(); }

enum { SP = 0x50000, SRC = 0x100000, DST = 0x200000, ARENA = 16384 };
static int reject_spans;
static uint32_t rng = 0xA6B94CD1;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

/* Test VM map agrees with the actual mprotect boundaries. */
static int span(uint32_t p, uint32_t n) {
    uint64_t e = (uint64_t)p + n;
    if (!n) return 1;
    return (p >= SP - 4096 && e <= SP + 4096) ||
           (p >= SRC && e <= SRC + ARENA) || (p >= DST && e <= DST + ARENA);
}
int void_vm_readable(uint32_t p, uint32_t n) { return !reject_spans && span(p, n); }
int void_vm_writable(uint32_t p, uint32_t n) { return !reject_spans && span(p, n); }

static void map(uint32_t p, size_t n) {
    if (mprotect((void *)ADDR(p), n, PROT_READ | PROT_WRITE)) { perror("mprotect"); exit(1); }
}

static void prime(void) {
    g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd();
    g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP;
    g_flag_k = FK_CMP; g_flag_a = rnd(); g_flag_b = rnd(); g_flag_cf = rnd() & 1;
    g_backedges = rnd() & 255;
    g_fp_sp = 128; g_fp_top = rnd() & 7; g_fpu_cw = 0x027F;
    g_fpu_sw = 0x1234; g_fpu_tw = 0x5678; g_fpu_top_bias = 3;
    for (unsigned i = 0; i < 8; ++i) {
        g_st[i] = (int32_t)rnd() * 0.125; g_st_i64[i] = ((uint64_t)rnd() << 32) | rnd();
        g_mm[i] = ((uint64_t)rnd() << 32) | rnd();
    }
    for (int i = -64; i < 96; ++i) MEM8(SP + i) = rnd();
    MEM32(SP) = 0xDEAD0000;
}

static uint8_t before[2 * ARENA], after[2 * ARENA], stack_before[160], stack_after[160];
static void check(void (*native)(void), void (*lifted)(void), const char *name, unsigned c) {
    CryoNativeState in, a, b;
    const char *diff;
    memcpy(before, (void *)ADDR(SRC), ARENA); memcpy(before + ARENA, (void *)ADDR(DST), ARENA);
    memcpy(stack_before, (void *)ADDR(SP - 64), 160);
    cryo_native_state_save(&in);
    native();
    cryo_native_state_save(&a);
    memcpy(after, (void *)ADDR(SRC), ARENA); memcpy(after + ARENA, (void *)ADDR(DST), ARENA);
    memcpy(stack_after, (void *)ADDR(SP - 64), 160);
    cryo_native_state_restore(&in);
    memcpy((void *)ADDR(SRC), before, ARENA); memcpy((void *)ADDR(DST), before + ARENA, ARENA);
    memcpy((void *)ADDR(SP - 64), stack_before, 160);
    lifted();
    cryo_native_state_save(&b);
    diff = cryo_native_state_diff(&a, &b);
    if (!diff && memcmp(after, (void *)ADDR(SRC), ARENA)) diff = "source";
    if (!diff && memcmp(after + ARENA, (void *)ADDR(DST), ARENA)) diff = "destination";
    if (!diff && memcmp(stack_after, (void *)ADDR(SP - 64), 160)) diff = "stack/arguments";
    if (g_fpu_sw != 0x1234 || g_fpu_tw != 0x5678 || g_fpu_top_bias != 3) diff = "x87 status";
    if (diff) {
        fprintf(stderr, "%s case=%u %s: native eax/ecx/edx=%08x/%08x/%08x flags=%u/%08x/%08x/%u; lifted=%08x/%08x/%08x flags=%u/%08x/%08x/%u\n",
                name, c, diff, a.eax, a.ecx, a.edx, a.flag_k, a.flag_a, a.flag_b, a.flag_cf,
                b.eax, b.ecx, b.edx, b.flag_k, b.flag_a, b.flag_b, b.flag_cf);
        exit(1);
    }
}

static void init_crc(uint32_t p) {
    map(p & ~4095u, 8192);
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int j = 0; j < 8; ++j) c = (c >> 1) ^ ((c & 1) ? 0xEDB88320 : 0);
        MEM32(p + i * 4) = c;
    }
}

int main(int argc, char **argv) {
    const unsigned cases = 12000;
    const char *mode = argc > 1 ? argv[1] : "on";
    if (!strcmp(mode, "verify")) setenv("CRYO_NATIVE_VERIFY", "1", 1);
    else unsetenv("CRYO_NATIVE_VERIFY");
    setenv("CRYO_NATIVE", !strcmp(mode, "off") ? "0" : "", 1);
    void *base = mmap((void *)VOID_GUEST_BASE, VOID_GUEST_SPAN, PROT_NONE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (base == MAP_FAILED) { perror("mmap guest window"); return 1; }
    if (base != (void *)VOID_GUEST_BASE) { fputs("guest window address unavailable\n", stderr); return 1; }
    map(SP - 4096, 8192); map(SRC, ARENA); map(DST, ARENA);
    map(0x08863000, 4096); MEM32(0x088633F4) = 0;
    init_crc(0x182EB2B8); init_crc(0x3001ADA0);
    for (unsigned c = 0; c < cases; ++c) {
        uint32_t n = c < 4097 ? c : rnd() % 4097;
        if (c >= cases - 400) n = 4097 + rnd() % (ARENA - 32 - 4097);
        uint32_t src = c & 1 ? SRC + ARENA - n : SRC + (rnd() & 15);
        uint32_t dst = c & 1 ? DST + ARENA - n : DST + (rnd() & 15);
        for (uint32_t i = 0; i < ARENA; ++i) { MEM8(SRC + i) = rnd(); MEM8(DST + i) = rnd(); }
        prime(); MEM32(SP + 4) = dst; MEM32(SP + 8) = rnd(); MEM32(SP + 12) = n;
        check(sub_0060E580, sub_0060E580__lifted, "memset", c);
        /* Nonzero random bytes, NUL exactly at the chosen length. */
        uint32_t len = n, str = c & 1 ? SRC + ARENA - len - 1 : SRC + (rnd() & 15);
        for (uint32_t i = 0; i < len; ++i) MEM8(str + i) = 1 + rnd() % 255;
        MEM8(str + len) = 0;
        prime(); MEM32(SP + 4) = str;
        check(sub_0061C500, sub_0061C500__lifted, "strlen", c);
        prime(); MEM32(SP + 4) = src; MEM32(SP + 8) = n;
        check(sub_18155FE0, sub_18155FE0__lifted, "PhysX raw CRC", c);
        uint32_t seed = c % 64 == 0 ? 0 : c % 64 == 1 ? 1 : c % 64 == 2 ? UINT32_MAX : rnd();
        prime(); MEM32(SP + 4) = seed; MEM32(SP + 8) = c % 37 ? src : 0; MEM32(SP + 12) = n;
        check(sub_302F4125, sub_302F4125__lifted, "zlib CRC", c);
        prime(); MEM32(SP + 4) = seed; MEM32(SP + 8) = c % 37 ? src : 0; MEM32(SP + 12) = n;
        check(sub_302F5FD9, sub_302F5FD9__lifted, "Adler32", c);
    }
    /* Guard failures on mapped memory must dispatch to the real lifted body.
     * The synthetic VM denies access; the OS mapping remains safe for oracle. */
    reject_spans = 1;
    prime(); MEM32(SP + 4) = DST; MEM32(SP + 8) = 255; MEM32(SP + 12) = 17;
    check(sub_0060E580, sub_0060E580__lifted, "memset denied guard", 0);
    prime(); MEM32(SP + 4) = SRC; MEM8(SRC) = 0;
    check(sub_0061C500, sub_0061C500__lifted, "strlen denied guard", 0);
    prime(); MEM32(SP + 4) = SRC; MEM32(SP + 8) = 17;
    check(sub_18155FE0, sub_18155FE0__lifted, "raw CRC denied guard", 0);
    prime(); MEM32(SP + 4) = 0; MEM32(SP + 8) = SRC; MEM32(SP + 12) = 17;
    check(sub_302F4125, sub_302F4125__lifted, "CRC denied guard", 0);
    prime(); MEM32(SP + 4) = 1; MEM32(SP + 8) = SRC; MEM32(SP + 12) = 17;
    check(sub_302F5FD9, sub_302F5FD9__lifted, "Adler denied guard", 0);
    reject_spans = 0;
    /* Aliases of the stack and altered guest tables must retain the lift's
     * write/read order, even though standard libc contracts do not cover it. */
    prime(); MEM32(SP + 4) = SP - 4; MEM32(SP + 8) = 0x80; MEM32(SP + 12) = 8;
    check(sub_0060E580, sub_0060E580__lifted, "memset stack alias", 0);
    prime(); MEM32(SP + 4) = SP - 12; MEM32(SP + 8) = 24;
    check(sub_18155FE0, sub_18155FE0__lifted, "raw CRC stack alias", 0);
    prime(); MEM32(SP + 4) = 0; MEM32(SP + 8) = SP - 16; MEM32(SP + 12) = 32;
    check(sub_302F4125, sub_302F4125__lifted, "CRC stack alias", 0);
    prime(); MEM32(SP + 4) = 1; MEM32(SP + 8) = SP - 16; MEM32(SP + 12) = 32;
    check(sub_302F5FD9, sub_302F5FD9__lifted, "Adler stack alias", 0);
    for (unsigned i = 0; i < 256; ++i) { MEM32(0x182EB2B8 + 4 * i) ^= 0x1234; MEM32(0x3001ADA0 + 4 * i) ^= 0x5678; }
    prime(); MEM32(SP + 4) = SRC; MEM32(SP + 8) = 31;
    check(sub_18155FE0, sub_18155FE0__lifted, "raw CRC modified table", 0);
    prime(); MEM32(SP + 4) = 0; MEM32(SP + 8) = SRC; MEM32(SP + 12) = 31;
    check(sub_302F4125, sub_302F4125__lifted, "CRC modified table", 0);
    init_crc(0x182EB2B8); init_crc(0x3001ADA0);
    memcpy((void *)ADDR(SRC), "123456789", 10);
    prime(); MEM32(SP + 4) = 0; MEM32(SP + 8) = SRC; MEM32(SP + 12) = 9;
    sub_302F4125(); if (g_eax != 0xCBF43926) { fputs("CRC known vector\n", stderr); return 1; }
    prime(); MEM32(SP + 4) = SRC; MEM32(SP + 8) = 9;
    sub_18155FE0(); if (g_eax != 0x2DFD2D88) { fputs("raw CRC known vector\n", stderr); return 1; }
    prime(); MEM32(SP + 4) = 1; MEM32(SP + 8) = SRC; MEM32(SP + 12) = 9;
    sub_302F5FD9(); if (g_eax != 0x091E01DE) { fputs("Adler known vector\n", stderr); return 1; }
    printf("native ports %s: 12000 cases per target, 60000 total; exact memory/GPR/flags/MMX/x87 PASS\n", mode);
    return 0;
}
