/* Differential check: native pilots against their lifted bodies. */
#include "recomp_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>

extern void sub_00403751(void);
extern void sub_00403751__lifted(void);
extern void sub_0060E030(void);
extern void sub_0060E030__lifted(void);
extern void sub_0060EA70(void);
extern void sub_0060EA70__lifted(void);
extern void sub_0060F53A(void);
extern void sub_0060F53A__lifted(void);
void sub_006187A3(void) { fprintf(stderr, "stub 187A3\n"); abort(); }
void sub_0061882A(void) { fprintf(stderr, "stub 1882A\n"); abort(); }
void sub_00616033(void) { fprintf(stderr, "stub 16033\n"); abort(); }
void sub_00615FBB(void) { fprintf(stderr, "stub 15FBB\n"); abort(); }
void sub_0060F467(void) { fprintf(stderr, "stub F467\n"); abort(); }

void sub_00402626(void) { fprintf(stderr, "stub 02626\n"); abort(); }
void sub_0040B442(void) { fprintf(stderr, "stub 0B442\n"); abort(); }
void sub_00402D47(void) { fprintf(stderr, "stub 02D47\n"); abort(); }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) {
    (void)site; (void)va; return 0;
}

void void_log(const char *fmt, ...) { (void)fmt; }

uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);

static uint32_t rng = 0xC0FFEEU;
static uint32_t rnd(void) {
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng;
}

typedef struct {
    uint32_t gpr[8];
    uint32_t flag[4];
    uint32_t back;
    uint64_t mm[8];
    int fp_sp, fp_top, cmp;
    uint16_t cw;
    double st[8];
    int64_t sti[8];
    uint8_t below[64];
} Snap;

static void save(Snap *s) {
    memset(s, 0, sizeof *s);
    s->gpr[0] = g_eax; s->gpr[1] = g_ecx; s->gpr[2] = g_edx; s->gpr[3] = g_ebx;
    s->gpr[4] = g_esp; s->gpr[5] = g_esi; s->gpr[6] = g_edi; s->gpr[7] = g_ebp;
    s->flag[0] = g_flag_k; s->flag[1] = g_flag_a; s->flag[2] = g_flag_b; s->flag[3] = g_flag_cf;
    s->back = g_backedges;
    memcpy(s->mm, g_mm, sizeof s->mm);
    s->fp_sp = g_fp_sp; s->fp_top = g_fp_top; s->cmp = void_fpu_cmp; s->cw = g_fpu_cw;
    memcpy(s->st, &g_st[0], sizeof s->st);
    memcpy(s->sti, &g_st_i64[0], sizeof s->sti);
    if (g_esp >= 64) memcpy(s->below, (void *)ADDR(g_esp - 64), 64);
}

static void restore(const Snap *s) {
    g_eax = s->gpr[0]; g_ecx = s->gpr[1]; g_edx = s->gpr[2]; g_ebx = s->gpr[3];
    g_esp = s->gpr[4]; g_esi = s->gpr[5]; g_edi = s->gpr[6]; g_ebp = s->gpr[7];
    g_flag_k = s->flag[0]; g_flag_a = s->flag[1]; g_flag_b = s->flag[2]; g_flag_cf = s->flag[3];
    g_backedges = s->back;
    memcpy(g_mm, s->mm, sizeof g_mm);
    g_fp_sp = s->fp_sp; g_fp_top = s->fp_top; void_fpu_cmp = s->cmp; g_fpu_cw = s->cw;
    memcpy(&g_st[0], s->st, sizeof s->st);
    memcpy(&g_st_i64[0], s->sti, sizeof s->sti);
    if (s->gpr[4] >= 64) memcpy((void *)ADDR(s->gpr[4] - 64), s->below, 64);
}

static int same(const Snap *a, const Snap *b, const char **why) {
    if (memcmp(a->gpr, b->gpr, sizeof a->gpr)) { *why = "gpr"; return 0; }
    if (memcmp(a->flag, b->flag, sizeof a->flag)) { *why = "flags"; return 0; }
    if (a->back != b->back) { *why = "backedges"; return 0; }
    if (memcmp(a->mm, b->mm, sizeof a->mm)) { *why = "mm"; return 0; }
    if (a->fp_sp != b->fp_sp || a->fp_top != b->fp_top || a->cw != b->cw || a->cmp != b->cmp) { *why = "x87ctl"; return 0; }
    if (memcmp(a->st, b->st, sizeof a->st) || memcmp(a->sti, b->sti, sizeof a->sti)) { *why = "x87"; return 0; }
    if (memcmp(a->below, b->below, sizeof a->below)) { *why = "stack"; return 0; }
    return 1;
}

static void prime(void) {
    memset(g_st_win, 0, sizeof g_st_win);
    memset(g_st_i64_win, 0, sizeof g_st_i64_win);
    g_fp_sp = 128; g_fp_top = 2;
    g_st[0] = 0; g_st[1] = 42.5;
    g_st_i64[0] = 0x123456789abcdefLL; g_st_i64[1] = 7;
    g_fpu_cw = 0x027F;
    g_eax = 0xA1A1A1A1u; g_ecx = 0xC1C1C1C1u; g_edx = 0xD1D2D3D4u;
    g_ebx = 0xB1B1B1B1u; g_esi = 0x51515151u; g_edi = 0xE1E1E1E1u; g_ebp = 0xEBEBEBEBu;
    g_esp = 0x50000u;
    g_backedges = 50;
    g_flag_k = 3; g_flag_a = 9; g_flag_b = 8; g_flag_cf = 1;
    memset(g_mm, 0x5a, sizeof g_mm);
    void_fpu_cmp = 0;
    MEM32(g_esp) = 0xDEAD0000u;
}

static int failures;

static void fail(const char *what, const char *why) {
    fprintf(stderr, "FAIL %s (%s) eax=%08x ecx=%08x edx=%08x esp=%08x flags=%u/%08x/%08x/cf=%u back=%u\n",
            what, why, g_eax, g_ecx, g_edx, g_esp, g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_backedges);
    failures++;
}

static void check_copy(uint32_t dst, uint32_t src, uint32_t n, const char *name) {
    Snap in, a, b;
    uint32_t bytes = n & ~63u;
    uint8_t *src_save, *dst_save, *lift_dst;
    const char *why = NULL;
    prime();
    MEM32(g_esp + 4) = dst;
    MEM32(g_esp + 8) = src;
    MEM32(g_esp + 12) = n;
    src_save = malloc(bytes + 64);
    dst_save = malloc(bytes + 64);
    lift_dst = malloc(bytes + 64);
    memcpy(src_save, (void *)ADDR(src), bytes + 64);
    memcpy(dst_save, (void *)ADDR(dst), bytes + 64);
    save(&in);
    sub_00403751__lifted();
    save(&a);
    memcpy(lift_dst, (void *)ADDR(dst), bytes + 64);
    restore(&in);
    memcpy((void *)ADDR(src), src_save, bytes + 64);
    memcpy((void *)ADDR(dst), dst_save, bytes + 64);
    sub_00403751();
    save(&b);
    if (!same(&a, &b, &why) || memcmp(lift_dst, (void *)ADDR(dst), bytes + 64) != 0) {
        if (!why) why = "dest";
        fail(name, why);
        fprintf(stderr, "  lifted eax=%08x ecx=%08x edx=%08x esp=%08x fl=%u/%08x/%08x/cf=%u back=%u mm0=%llx\n",
                a.gpr[0], a.gpr[1], a.gpr[2], a.gpr[4], a.flag[0], a.flag[1], a.flag[2], a.flag[3], a.back,
                (unsigned long long)a.mm[0]);
        fprintf(stderr, "  native eax=%08x ecx=%08x edx=%08x esp=%08x fl=%u/%08x/%08x/cf=%u back=%u mm0=%llx\n",
                b.gpr[0], b.gpr[1], b.gpr[2], b.gpr[4], b.flag[0], b.flag[1], b.flag[2], b.flag[3], b.back,
                (unsigned long long)b.mm[0]);
    }
    free(src_save); free(dst_save); free(lift_dst);
}

static int delegates(uint64_t bits, uint32_t global) {
    uint32_t lo = (uint32_t)bits, hi = (uint32_t)(bits >> 32);
    int special = (hi & 0x7FF00000u) == 0x7FF00000u;
    int nan = special && ((hi & 0xFFFFFu) || lo);
    int negative = (hi & 0x80000000u) && ((hi & 0x7FFFFFFFu) || lo);
    return global == 0 && (nan || negative);
}

static void check_sqrt(uint64_t bits, uint32_t global, const char *name) {
    Snap in, a, b;
    const char *why = NULL;
    uint64_t got, want;
    if (delegates(bits, global)) return;
    prime();
    MEM32(0x88613D4u) = global;
    memcpy(&g_st[0], &bits, 8);
    save(&in);
    sub_0060E030__lifted();
    save(&a);
    restore(&in);
    MEM32(0x88613D4u) = global;
    sub_0060E030();
    save(&b);
    memcpy(&got, &b.st[0], 8);
    memcpy(&want, &a.st[0], 8);
    if (!same(&a, &b, &why)) {
        fail(name, why);
        fprintf(stderr, "  bits=%016llx global=%u\n", (unsigned long long)bits, global);
        fprintf(stderr, "  lifted eax=%08x ecx=%08x edx=%08x esp=%08x fl=%u/%08x/%08x/cf=%u back=%u st=%016llx sti=%llx top=%d\n",
                a.gpr[0], a.gpr[1], a.gpr[2], a.gpr[4], a.flag[0], a.flag[1], a.flag[2], a.flag[3], a.back,
                (unsigned long long)want, (unsigned long long)a.sti[0], a.fp_top);
        fprintf(stderr, "  native eax=%08x ecx=%08x edx=%08x esp=%08x fl=%u/%08x/%08x/cf=%u back=%u st=%016llx sti=%llx top=%d\n",
                b.gpr[0], b.gpr[1], b.gpr[2], b.gpr[4], b.flag[0], b.flag[1], b.flag[2], b.flag[3], b.back,
                (unsigned long long)got, (unsigned long long)b.sti[0], b.fp_top);
    }
}

static uint64_t dbits(double v) {
    uint64_t u; memcpy(&u, &v, 8); return u;
}

static void map_text(void) {
    int fd = open(CRYO_TEST_EXE, O_RDONLY);
    void *page;
    size_t got = 0;
    if (fd < 0) { perror("exe"); abort(); }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x401000u), 0x278000u,
                PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("text"); abort(); }
    if (lseek(fd, 0x1000, SEEK_SET) < 0) { perror("seek"); abort(); }
    while (got < 0x278000u) {
        ssize_t n = read(fd, (char *)page + got, 0x278000u - got);
        if (n <= 0) { perror("read text"); abort(); }
        got += (size_t)n;
    }
    close(fd);
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x8863000u), 0x1000u,
                PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("crt bss"); abort(); }
    MEM32(0x88633F4u) = 0;
    MEM32(0x8861754u) = 0;
}

static void check_bytes(void (*native)(void), void (*lifted)(void),
                        uint32_t dst, uint32_t src, uint32_t n, const char *name) {
    Snap in, a, b;
    uint8_t *src_save, *dst_save, *lift_dst;
    const char *why = NULL;
    uint32_t span = n + 8;
    prime();
    MEM32(0x88633F4u) = 0;
    MEM32(g_esp + 4) = dst;
    MEM32(g_esp + 8) = src;
    MEM32(g_esp + 12) = n;
    src_save = malloc(span);
    dst_save = malloc(span);
    lift_dst = malloc(span);
    memcpy(src_save, (void *)ADDR(src), span);
    memcpy(dst_save, (void *)ADDR(dst), span);
    save(&in);
    lifted();
    save(&a);
    memcpy(lift_dst, (void *)ADDR(dst), span);
    restore(&in);
    memcpy((void *)ADDR(src), src_save, span);
    memcpy((void *)ADDR(dst), dst_save, span);
    MEM32(g_esp + 4) = dst;
    MEM32(g_esp + 8) = src;
    MEM32(g_esp + 12) = n;
    native();
    save(&b);
    if (!same(&a, &b, &why) || memcmp(lift_dst, (void *)ADDR(dst), span) != 0) {
        if (!why) why = "dest";
        fail(name, why);
        fprintf(stderr, "  n=%u dst=%08x src=%08x\n", n, dst, src);
        fprintf(stderr, "  lifted eax=%08x ecx=%08x edx=%08x esp=%08x fl=%u/%08x/%08x/cf=%u back=%u\n",
                a.gpr[0], a.gpr[1], a.gpr[2], a.gpr[4], a.flag[0], a.flag[1], a.flag[2], a.flag[3], a.back);
        fprintf(stderr, "  native eax=%08x ecx=%08x edx=%08x esp=%08x fl=%u/%08x/%08x/cf=%u back=%u\n",
                b.gpr[0], b.gpr[1], b.gpr[2], b.gpr[4], b.flag[0], b.flag[1], b.flag[2], b.flag[3], b.back);
    }
    free(src_save); free(dst_save); free(lift_dst);
}

static void putstr(uint32_t va, const char *s) {
    uint32_t i = 0;
    do { MEM8(va + i) = (uint8_t)s[i]; } while (s[i++] != 0);
}

static void check_icmp(const char *left, const char *right, const char *name) {
    Snap in, a, b;
    const char *why = NULL;
    prime();
    MEM32(0x8861754u) = 0;
    putstr(0x18000u, left);
    putstr(0x19000u, right);
    MEM32(g_esp + 4) = 0x18000u;
    MEM32(g_esp + 8) = 0x19000u;
    save(&in);
    sub_0060F53A__lifted();
    save(&a);
    restore(&in);
    MEM32(g_esp + 4) = 0x18000u;
    MEM32(g_esp + 8) = 0x19000u;
    sub_0060F53A();
    save(&b);
    if (!same(&a, &b, &why)) {
        fail(name, why);
        fprintf(stderr, "  '%s' '%s'\n", left, right);
        fprintf(stderr, "  lifted eax=%08x ecx=%08x edx=%08x fl=%u/%08x/%08x/cf=%u back=%u\n",
                a.gpr[0], a.gpr[1], a.gpr[2], a.flag[0], a.flag[1], a.flag[2], a.flag[3], a.back);
        fprintf(stderr, "  native eax=%08x ecx=%08x edx=%08x fl=%u/%08x/%08x/cf=%u back=%u\n",
                b.gpr[0], b.gpr[1], b.gpr[2], b.flag[0], b.flag[1], b.flag[2], b.flag[3], b.back);
    }
}

static void check_crt(void) {
    uint32_t n, align, i;
    static const char *pairs[][3] = {
        {"", "", "empty"},
        {"a", "a", "equal-1"},
        {"abc", "abc", "equal"},
        {"abc", "abd", "differ"},
        {"abc", "ab", "prefix-left"},
        {"ab", "abc", "prefix-right"},
        {"ABC", "abc", "case"},
        {"Abc", "aBc", "case-mid"},
        {"A", "b", "case-differ"},
        {"\xC0""at", "\xC0""at", "high-equal"},
        {"\xC1", "\xE1", "high-differ"},
        {"@", "`", "around-az"},
        {"[", "{", "after-z"},
        {"Z", "z", "zee"},
        {"hello", "HELLO", "word"},
    };
    map_text();
    for (i = 0; i < 0x12000u; i += 4) MEM32(0x12000u + i) = rnd();
    for (n = 0; n <= 300; n++) {
        char name[40];
        snprintf(name, sizeof name, "mov-%u", n);
        check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x20000u + (n & 15u), 0x30000u + ((n * 3) & 15u), n, name);
    }
    for (align = 0; align < 16; align++) {
        char name[40];
        snprintf(name, sizeof name, "mov-a%u", align);
        check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x22000u + align, 0x32000u + (15u - align), 64, name);
        check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x24000u + align, 0x34000u + align, 256, name);
    }
    check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x26000u, 0x40000u, 65536, "mov-64k");
    check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x26001u, 0x40003u, 65536, "mov-64k-unalign");
    check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x28040u, 0x28000u, 128, "mov-ov-fwd");
    check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x29000u, 0x29020u, 64, "mov-ov-back");
    check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x2A001u, 0x2A000u, 40, "mov-ov-1");
    check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x2B000u, 0x2B003u, 17, "mov-ov-3");
    check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x2C001u, 0x2C000u, 3, "mov-ov-tiny");
    check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x2C011u, 0x2C010u, 2, "mov-ov-tiny2");
    /* Destination covers the three push slots under esp (0x50000). */
    check_bytes(sub_0060EA70, sub_0060EA70__lifted, 0x4FFF0u, 0x36000u, 32, "mov-on-frame");
    check_copy(0x4FFF0u, 0x38000u, 128, "copy-on-frame");
    for (i = 0; i < sizeof pairs / sizeof pairs[0]; i++)
        check_icmp(pairs[i][0], pairs[i][1], pairs[i][2]);
    {
        char hi[8];
        hi[0] = (char)0x80; hi[1] = 'A'; hi[2] = (char)0xFF; hi[3] = 0;
        check_icmp(hi, hi, "high-bytes");
        hi[1] = 'a';
        check_icmp("\x80""A\xFF", hi, "high-case");
    }
}

int main(void) {
    static const uint8_t indefinite[] = {0,0,0,0,0,0,0,0xc0,0xff,0xff};
    static const uint8_t one[] = {0,0,0,0,0,0,0xf0,0x3f};
    void *page;
    uint32_t i;
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x10000u), 0x80000u,
                PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap low"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x69B000u), 0x2000u,
                PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap rdata"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x6C3000u), 0x2000u,
                PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap const"); return 2; }
    page = mmap((void *)(uintptr_t)(VOID_GUEST_BASE + 0x8861000u), 0x2000u,
                PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    if (page == MAP_FAILED) { perror("mmap bss"); return 2; }
    memcpy((void *)ADDR(0x6C33D0u), indefinite, 10);
    memcpy((void *)ADDR(0x69B4D0u), one, 8);

    for (i = 0; i < 0x70000u; i += 4) MEM32(0x10000u + i) = rnd();
    check_copy(0x20000u, 0x28000u, 64, "copy64");
    check_copy(0x20000u, 0x28000u, 128, "copy128");
    check_copy(0x20000u, 0x28000u, 192, "copy192");
    check_copy(0x20000u, 0x28000u, 65, "copy65");
    check_copy(0x20000u, 0x28000u, 100, "copy100");
    check_copy(0x20000u, 0x28000u, 4096, "copy4096");
    check_copy(0x21001u, 0x28003u, 128, "copy-unaligned");
    check_copy(0x21111u, 0x32007u, 320, "copy-unaligned-320");
    check_copy(0x24020u, 0x24000u, 128, "copy-overlap-forward");
    check_copy(0x26000u, 0x26040u, 192, "copy-overlap-back");
    for (i = 0; i < 20; i++) {
        char name[32];
        uint32_t n = 64u * (1u + (rnd() % 30u));
        snprintf(name, sizeof name, "copy-rand-%u", i);
        check_copy(0x30000u + (rnd() % 32u), 0x40000u + (rnd() % 32u), n, name);
    }

    {
        uint64_t edges[] = {
            dbits(0.0), dbits(-0.0), dbits(1.0), dbits(4.0), dbits(2.0),
            dbits(1e-38), dbits(1e38), dbits(3.141592653589793),
            0x0000000000000001ull, 0x000fffffffffffffull, 0x0010000000000000ull,
            0x7ff0000000000000ull, 0xfff0000000000000ull,
            0x0000000000000002ull, 0x8000000000000002ull, 0x0008000000000000ull,
            0x7ff8000000000000ull, 0x7ff0000000000001ull, 0xfff8000000000001ull,
            0x7ff0000020000000ull, 0x8000000000000001ull, 0x800fffffffffffffull,
            dbits(-1.0), dbits(-4.0), 0x8000000000000000ull
        };
        for (i = 0; i < sizeof edges / sizeof edges[0]; i++) {
            char name[40];
            snprintf(name, sizeof name, "sqrt-edge-%u", i);
            check_sqrt(edges[i], 0, name);
            check_sqrt(edges[i], 1, name);
        }
        for (i = 0; i < 200; i++) {
            uint64_t bits = ((uint64_t)rnd() << 32) | rnd();
            uint32_t exp = (uint32_t)((bits >> 52) & 0x7ff);
            char name[40];
            if (exp == 0x7ff) bits &= ~0x7ff0000000000000ull;
            if (bits & 0x8000000000000000ull) bits ^= 0x8000000000000000ull;
            snprintf(name, sizeof name, "sqrt-rand-%u", i);
            check_sqrt(bits, 0, name);
            check_sqrt(bits, i & 1, name);
        }
    }
    check_crt();
    if (failures) {
        fprintf(stderr, "%d mismatches\n", failures);
        return 1;
    }
    printf("PASS native diff: copy, _CIsqrt, memcpy, _stricmp\n");
    return 0;
}
