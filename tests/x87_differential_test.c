/* Host-only differential execution of original and rewritten lifted bodies.
 * Link the real CRT. Compare guest memory, registers, active x87 values and
 * their exact integer shadows; inactive/popped physical window slots are not
 * architectural state and deliberately are not compared. */
#include "../android/host/msvcrt.c"
#include <sys/mman.h>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>
#define _fpu_cw g_fpu_cw

uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp, g_mxcsr;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
xmm_t g_xmm[8];
uint32_t g_fs_base = 0x7000;
int g_fp_top, g_fp_sp, void_fpu_cmp;
uint16_t g_fpu_cw;
uint16_t g_fpu_sw, g_fpu_tw;
unsigned g_fpu_top_bias;
double g_st_win[RECOMP_X87_SLOTS];
int64_t g_st_i64_win[RECOMP_X87_SLOTS];
static int violations;
uint32_t g_backedges;
void (*recomp_yield_hook)(void);
void void_lift_trap(uint32_t address, const char *instruction)
{ fprintf(stderr, "unexpected trap %x: %s\n", address, instruction); abort(); }

/* CRT entry wrappers are static in their owning translation unit. */
void test_ftol(void) { _ftol_entry(); }
void test_controlfp(void) { _controlfp_entry(); }
void test_cipow(void) { _CIpow_entry(); }
void test_region_boundary(void)
{
    /* Observe and mutate the architectural window at an opaque call edge. */
    MEM32(g_ecx + 64) = g_fp_top;
    g_st[0] = g_st[0] + g_st[1];
    g_esp += 4;
}

void recomp_x87_violation(uint32_t va, int actual, int expected)
{
    fprintf(stderr, "x87 violation %08x: %d != %d\n", va, actual, expected);
    ++violations;
}

struct test_pair { const char *name; void (*original)(void), (*locals)(void); int kind, region_index, mutation; };
#include "cases.inc"

#define ARENA 0x20000u
#define ARENA_BYTES 0x20000u
#define PAGE_BYTES 4096u
#define GUEST_BYTES 0x100000000ull
#define GUEST_PAGES (GUEST_BYTES / PAGE_BYTES)
#define MAX_TOUCHED 65536u
static uint8_t page_seen[GUEST_PAGES / 8];
static uint32_t touched_pages[MAX_TOUCHED];
static unsigned touched_count, memory_seed, current_vector;
static int current_region_index = -1;
static const char *current_fixture = "setup";
static const char *current_phase = "idle";
static uint8_t low_before[ARENA_BYTES];
static uint8_t page_scratch[PAGE_BYTES];
static const uintptr_t guest_base = (uintptr_t)VOID_GUEST_BASE;
struct page_copy { uint32_t index; uint8_t bytes[PAGE_BYTES]; };
struct snapshot {
    uint8_t memory[ARENA_BYTES];
    uint32_t registers[13];
    int top, sp, cmp;
    uint16_t cw, status, raw_sw, tags;
    uint8_t c1;
    unsigned top_bias;
    uint64_t round_mask, store_mask;
    uint64_t mm[8];
    uint32_t xmm[8][4];
    double stack[8];
    int64_t shadow[8];
    double physical[RECOMP_X87_SLOTS];
    int64_t physical_shadow[RECOMP_X87_SLOTS];
};

static uint32_t finite_float_bits(uint32_t random)
{
    uint32_t exponent = 120u + ((random >> 18) & 31u);
    return (random & 0x807fffffu) | (exponent << 23);
}

static void fill_guest_page(uint8_t *page, unsigned seed, uint32_t index)
{
    uint32_t state = seed ^ (index * 0x9e3779b9u) ^ 0xa5c31e27u;
    if (!state) state = 0x6d2b79f5u;
    for (unsigned i = 0; i < PAGE_BYTES; i += 4) {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        uint32_t bits = finite_float_bits(state);
        memcpy(page + i, &bits, sizeof bits);
    }
}

static void guest_fault(int sig, siginfo_t *info, void *context)
{
    (void)context;
    uintptr_t address = (uintptr_t)info->si_addr;
    uintptr_t offset = address - guest_base;
    if ((sig != SIGSEGV && sig != SIGBUS) || address < guest_base ||
        offset >= GUEST_BYTES || (offset >= ARENA && offset < ARENA + ARENA_BYTES)) {
        char message[128];
        int length = snprintf(message, sizeof message,
            "unexpected guest-memory fault fixture=%s vector=%u phase=%s sig=%d addr=%p base=%p offset=%llx\\n",
            current_fixture, current_vector, current_phase, sig, (void*)address,
            (void*)guest_base, (unsigned long long)offset);
        if (length > 0) {
            ssize_t written = write(2, message,
                (size_t)length < sizeof message ? (size_t)length : sizeof message - 1);
            (void)written;
        }
        _exit(128 + sig);
    }
    uint32_t index = (uint32_t)(offset / PAGE_BYTES);
    uintptr_t page_address = guest_base + (uintptr_t)index * PAGE_BYTES;
    uint8_t *page = mmap((void*)page_address, PAGE_BYTES, PROT_READ | PROT_WRITE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
    if (page != (uint8_t*)page_address) _exit(120);
    fill_guest_page(page, memory_seed, index);
    uint8_t mask = (uint8_t)(1u << (index & 7));
    if (!(page_seen[index >> 3] & mask)) {
        page_seen[index >> 3] |= mask;
        if (touched_count >= MAX_TOUCHED) _exit(121);
        touched_pages[touched_count++] = index;
    }
}

static void setup_guest_memory(void)
{
    void *base = mmap((void*)guest_base, GUEST_BYTES, PROT_NONE,
        MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (base != (void*)guest_base) {
        if (base != MAP_FAILED) munmap(base, GUEST_BYTES);
        perror("reserve guest memory at fixed guest base"); exit(2);
    }
    if (mprotect((uint8_t*)base + ARENA, ARENA_BYTES, PROT_READ | PROT_WRITE)) {
        perror("guest low arena"); exit(2);
    }
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_sigaction = guest_fault;
    action.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGSEGV, &action, NULL) || sigaction(SIGBUS, &action, NULL)) {
        perror("guest fault handler"); exit(2);
    }
}

static void reset_guest_pages(void)
{
    for (unsigned i = 0; i < touched_count; ++i) {
        uintptr_t address = guest_base + (uintptr_t)touched_pages[i] * PAGE_BYTES;
        void *p = mmap((void*)address, PAGE_BYTES, PROT_NONE,
            MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
        if (p != (void*)address) { perror("reset guest page"); exit(2); }
    }
    memset(page_seen, 0, sizeof page_seen);
    touched_count = 0;
}

static int page_was_touched(uint32_t index)
{ return (page_seen[index >> 3] >> (index & 7)) & 1; }

static struct page_copy *save_touched_pages(unsigned *count)
{
    *count = touched_count;
    struct page_copy *copies = calloc(touched_count ? touched_count : 1, sizeof *copies);
    if (!copies) { perror("save guest pages"); exit(2); }
    for (unsigned i = 0; i < touched_count; ++i) {
        copies[i].index = touched_pages[i];
        memcpy(copies[i].bytes, (void*)(guest_base + (uintptr_t)touched_pages[i] * PAGE_BYTES), PAGE_BYTES);
    }
    return copies;
}

static const struct page_copy *find_page(const struct page_copy *pages, unsigned count, uint32_t index)
{
    for (unsigned i = 0; i < count; ++i) if (pages[i].index == index) return &pages[i];
    return NULL;
}

static int guest_page_changed(const uint8_t *bytes, unsigned seed, uint32_t index)
{
    fill_guest_page(page_scratch, seed, index);
    return memcmp(bytes, page_scratch, PAGE_BYTES) != 0;
}

static uint32_t random_state;
static uint32_t next_random(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    return random_state ^= random_state << 5;
}

static void prepare(unsigned seed, unsigned cw, int kind)
{
    random_state = seed + 1;
    memory_seed = seed;
    /* Float bit patterns include +/-zero, denormals, infinities, quiet and
     * signaling NaNs. FPU arithmetic/shadows are checked bit for bit. */
    static const uint32_t special[] = {0, 0x80000000u, 1, 0x80000001u,
        0x7f800000u, 0xff800000u, 0x7fc01234u, 0x7f801234u};
    for (unsigned i = 0; i < ARENA_BYTES; i += 4) {
        uint32_t bits = current_region_index >= 0 ? finite_float_bits(next_random()) :
            kind < 100 && seed < 8 ? special[seed] : next_random();
        MEM32(ARENA + i) = bits;
    }
    memset(g_st_win, 0, sizeof g_st_win);
    memset(g_st_i64_win, 0, sizeof g_st_i64_win);
    g_fp_sp = 128; g_fp_top = 0; g_fpu_tw = 0xffff; g_fpu_top_bias = 0; g_fpu_sw = 0;
    FP_PUSH(19.25); g_st_i64[0] = 123;
    FP_PUSH(-2.75); g_st_i64[0] = INT64_MAX;
    if (kind == 10) {
        for (unsigned k = 2; k < 7; ++k) {
            FP_PUSH((double)(int32_t)next_random() / 65536.0);
            g_st_i64[0] = (int64_t)((uint64_t)next_random() * 4294967296ULL + next_random());
        }
    }
    /* The vector region reaches depth seven; give it a legal empty entry. */
    if (kind == 11) { g_fp_sp = 128; g_fp_top = 0; g_fpu_tw = 0xffff; g_fpu_top_bias = 0; }
    g_eax = 0x28000; g_edx = 0x28000; g_ecx = 0x24000; g_esp = 0x30000;
    g_ebx = 7; g_esi = 0x28000; g_edi = 0x24000; g_ebp = 0x31000;
    if (kind == 12) {
        /* 2.75 cancels the caller's ST1, exercising the equal flag path. */
        *(double*)ADDR(g_edx) = seed & 1 ? 2.75 : -3.25;
    }
    if (kind == 13) *(float*)ADDR(0x67a25c) = 1.0f;
    if (kind >= 14 && kind < 20) {
        /* Stable reverb coefficients and signed audio samples; first eight
         * seeds retain the exceptional float patterns from the general test. */
        if (seed >= 8)
            for (unsigned i = 0; i < ARENA_BYTES; i += 4)
                *(float*)ADDR(ARENA + i) = (float)(int32_t)next_random() / 2147483648.0f;
        g_fp_sp = 128; g_fp_top = 0; g_fpu_tw = 0xffff; g_fpu_top_bias = 0;
        FP_PUSH(1.0 / 128.0); FP_PUSH(0.7071067811865476);
        g_ecx = seed % 128; g_edx = 0; g_edi = 128 - g_ecx;
        if (kind >= 17) {
            for (unsigned i = 0; i < 4; ++i) FP_PUSH((i + 1.0) / 8.0);
            g_eax = g_esi + 0x4ec;
            MEM32(g_eax) = seed & 127;
            MEM32(g_esi + 0x4bc) = 127;
            MEM32(g_esi + 0x438) = 0x24000;
            MEM32(g_ebp + 0x18) = seed % 128;
            MEM32(g_eax - 0xf4) = (seed + 37) & 127;
            MEM32(g_eax - 0x21c) = seed & 1 ? 0x24000 : 0x25000;
            g_ebx = 127;
            g_edx = (seed + 11) & 127;
        }
        if (kind == 15) {
            g_eax = g_esi + 0x590;
            MEM32(g_ebp - 0x10) = 2;
            for (unsigned i = 0; i < 2; ++i) {
                MEM32(g_eax + i * 4) = seed < 64 ? 127 :
                    seed < 80 ? (1u << (seed % 8)) - 1u : 6u;
                MEM32(g_eax + 8 + i * 4) = seed & 127;
                MEM32(g_eax + 16 + i * 4) = (seed + 37) & 127;
                /* Keep shared-ring fixtures as fallback tests; also exercise
                 * the native non-overlapping contract on real instruction bodies. */
                MEM32(g_eax - 0x20 + i * 4) = seed & 2 ?
                    0x24000 + i * 0x1000 : seed & 1 ? 0x24000 : 0x25000;
                if (seed >= 88 && i == 0) {
                    /* Valid lifted aliases must reject the native contract. */
                    MEM32(g_eax + i * 4) = 0;
                    MEM32(g_eax - 0x20 + i * 4) = seed < 92 ?
                        g_esi + 0x2c8 : g_ebp - 4;
                }
            }
        }
        if (kind == 16) {
            MEM32(g_esi + 0x1f4) = 0x26000;
            for (unsigned i = 0; i < 8; ++i) {
                MEM32(g_esi + 0x3b8 + i * 4) = (seed + i * 13) & 127;
                MEM32(g_esi + 0x2d0 + i * 4) = seed & 1 ? 0x26000 : 0x24000 + i * 512;
            }
        }
    }
    if (kind >= 20 && kind < 100) {
        /* Valid caller storage for both real normalization windows. */
        if (seed >= 8)
            for (unsigned i = 0; i < ARENA_BYTES; i += 4)
                *(float*)ADDR(ARENA + i) = (float)(int32_t)next_random() / 65536.0f;
        MEM32(g_esp + 0x24) = 0x28000;
        g_fp_sp = 128; g_fp_top = 0; g_fpu_tw = 0xffff; g_fpu_top_bias = 0;
        FP_PUSH(19.25); g_st_i64[0] = 123;
        FP_PUSH(-2.75); g_st_i64[0] = INT64_MAX;
    }
    g_flag_k = g_flag_a = g_flag_b = g_flag_cf = 0;
    for (unsigned i = 0; i < 8; ++i) g_mm[i] = ((uint64_t)seed << 32) | (i * 0x1234567u);
    g_mxcsr = 0x1f80; void_fpu_cmp = 0;
    if (kind >= 22) { g_fpu_sw = (seed & 1) ? 0x200 : 0; void_fpu_cmp = 0x10000 | ((seed & 15) << 8 & 0x4700); }
    if (kind == 22) {
        static const double values[] = {0.0, -0.5, 1.5, -2.75, INFINITY, -INFINITY, NAN, 0x1p63};
        g_st[0] = values[seed % 8]; g_st_i64[0] = 0;
        if (seed % 8 == 3 && (seed & 8)) { g_st_i64[0] = INT64_MAX; g_st[0] = (double)INT64_MAX; }
    }
    fp_set_cw(cw);
    MEM32(g_esp + 4) = 0x28000;
    *(double*)ADDR(0x67a160) = 0.5;
    if (kind == 4) {
        static const int64_t inputs[] = {0, 1, -1, INT64_MAX, INT64_MIN,
            4294967296LL, -4294967297LL, 9007199254740993LL};
        *(int64_t*)ADDR(g_edx) = inputs[seed % 8];
    }
    if (kind == 6) {
        *(double*)ADDR(g_edx) = seed & 1 ? -1.0000000596046448 : 1.0000000596046448;
        MEM16(g_edx + 16) = cw;
        /* RECOMP_CALL pushes its own return address, so ARG(0) is old ESP. */
        MEM32(g_esp) = ((cw >> 2) & 0x300u) | ((cw & 0x300u) ? 0x10000u : 0x20000u);
        MEM32(g_esp + 4) = 0x30300u;
    }
    if (current_region_index >= 0) {
        unsigned region_index = (unsigned)current_region_index;
        unsigned minimum = region_min_depths[region_index];
        unsigned maximum = region_max_depths[region_index];
        unsigned vector = seed;
        unsigned depth = minimum + vector % (maximum - minimum + 1);
        g_eax = 0x1000u + ((vector * 0x35u) & 0x1ffcu);
        g_ecx = 0x3000u + ((vector * 0x57u) & 0x1ffcu);
        g_edx = 0x5000u + ((vector * 0x79u) & 0x1ffcu);
        g_ebx = 0x7000u + ((vector * 0x93u) & 0x1ffcu);
        g_esi = 0x9000u + ((vector * 0xb5u) & 0x1ffcu);
        g_edi = 0xb000u + ((vector * 0xd7u) & 0x1ffcu);
        g_ebp = 0xd000u + ((vector * 0xf9u) & 0x1ffcu);
        g_esp = 0xf000u + ((vector * 0x3bu) & 0x0ffcu);
        if (vector >= 48 && vector < 56) {
            uint32_t *regs[] = {&g_eax, &g_ecx, &g_edx, &g_ebx,
                                &g_esi, &g_edi, &g_ebp};
            unsigned mask = region_index_masks[region_index];
            if (mask) {
                unsigned target = (vector - 48) % 7;
                for (unsigned probe = 0; probe < 7 && !(mask & (1u << target)); ++probe)
                    target = (target + 1) % 7;
                if (mask & (1u << target)) *regs[target] = (vector * 3u + target) & 7u;
            }
        }
        g_fp_top = (int)depth;
        g_fp_sp = vector >= 60 && vector < 64 ? 8 :
                  vector >= 64 ? 248 : RECOMP_X87_SLOTS / 2;
        g_fpu_top_bias = vector & 7u;
        g_fpu_sw = (uint16_t)next_random();
        g_fpu_c1 = (uint8_t)(next_random() & 1u);
        g_fpu_irregular = vector >= 56 && vector < 60;
        g_fpu_fast_limit = g_fpu_irregular ? 0 : 8;
        g_fpu_tw = lift32_canon_tw();
        if (g_fpu_irregular) g_fpu_tw = lift32_canon_tw();
        for (unsigned k = 0; k < depth; ++k) {
            int32_t whole = (int32_t)next_random();
            double value = (double)whole / 65536.0;
            g_st[k] = value;
            g_st_i64[k] = (int64_t)(((uint64_t)next_random() << 32) | next_random());
        }
        for (unsigned i = 0; i < 8; ++i)
            g_mm[i] = ((uint64_t)next_random() << 32) | next_random();
        for (unsigned i = 0; i < 32; ++i) ((uint32_t*)g_xmm)[i] = finite_float_bits(next_random());
        g_flag_k = next_random() & 15u; g_flag_a = next_random();
        g_flag_b = next_random(); g_flag_cf = next_random() & 1u;
        g_mxcsr = 0x1f80u | (next_random() & 0x3fu);
        void_fpu_cmp = (next_random() & 3u) == 0 ?
            (int)(0x10000u | (next_random() & 0x4700u)) : (int)(next_random() & 3u) - 1;
    }
}

static void capture(struct snapshot *s)
{
    memset(s, 0, sizeof *s);
    memcpy(s->memory, (void*)ADDR(ARENA), ARENA_BYTES);
    uint32_t regs[] = {g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp,
        g_mxcsr, g_flag_k, g_flag_a, g_flag_b, g_flag_cf};
    memcpy(s->registers, regs, sizeof regs);
    s->top = g_fp_top; s->sp = g_fp_sp; s->cmp = void_fpu_cmp; s->cw = g_fpu_cw;
    s->status = lift32_status(); s->raw_sw = g_fpu_sw & (uint16_t)~0x200u; s->tags = lift32_tw();
    s->c1 = g_fpu_c1; s->top_bias = g_fpu_top_bias;
    s->round_mask = g_fp_round_mask; s->store_mask = g_fp_store_mask;
    memcpy(s->mm, g_mm, sizeof s->mm);
    memcpy(s->xmm, g_xmm, sizeof s->xmm);
    if (g_fp_top < 0 || g_fp_top > 8 || g_fp_sp < 0 || g_fp_sp + g_fp_top > RECOMP_X87_SLOTS) {
        fprintf(stderr, "bad x87 window top=%d sp=%d\n", g_fp_top, g_fp_sp); exit(2);
    }
    memcpy(s->stack, g_st, g_fp_top * sizeof(double));
    memcpy(s->shadow, g_st_i64, g_fp_top * sizeof(int64_t));
    memcpy(s->physical, g_st_win, sizeof s->physical);
    memcpy(s->physical_shadow, g_st_i64_win, sizeof s->physical_shadow);
}

/* An operation on two NaNs returns one of them; which one depends on the operand order the compiler chose. */
static unsigned nan_orders;
static int nan_at(const uint8_t *p, unsigned bytes)
{
    float f; double d;
    if (bytes == 4) { memcpy(&f, p, 4); return f != f; }
    memcpy(&d, p, 8); return d != d;
}
static int only_nans_differ(const uint8_t *a, const uint8_t *b, unsigned size)
{
    for (unsigned i = 0; i < size; ++i) {
        if (a[i] == b[i]) continue;
        unsigned end = 0;
        for (unsigned bytes = 4; bytes <= 8 && !end; bytes += 4)
            for (unsigned at = i >= bytes - 1 ? i - (bytes - 1) : 0; at <= i && at + bytes <= size && !end; ++at)
                if (nan_at(a + at, bytes) && nan_at(b + at, bytes)) end = at + bytes;
        if (!end) return 0;
        i = end - 1;
    }
    ++nan_orders;
    return 1;
}

static int compare_snapshots(const struct snapshot *a, const struct snapshot *b,
                             const char *name, unsigned vector, unsigned cw,
                             int require_same_sp, unsigned *dead_diffs,
                             int *physical_difference)
{
    int equal = 1;
    *physical_difference = a->sp != b->sp;
#define DIFF(field, format) do { if (a->field != b->field) { \
    fprintf(stderr, "DIFF %s vector=%u cw=%04x " #field "=" format "/" format "\n", \
            name, vector, cw, a->field, b->field); equal = 0; } } while (0)
    DIFF(top, "%d"); DIFF(cmp, "%d"); DIFF(cw, "%04x"); DIFF(status, "%04x");
    DIFF(raw_sw, "%04x"); DIFF(tags, "%04x"); DIFF(c1, "%u");
    DIFF(top_bias, "%u");
#undef DIFF
    if (require_same_sp && a->sp != b->sp) {
        fprintf(stderr, "DIFF %s vector=%u cw=%04x fp_sp=%d/%d (normal vector)\n",
                name, vector, cw, a->sp, b->sp); equal = 0;
    }
    int stack_differs = 0;
    if (a->top == b->top) for (int i = 0; i < a->top; ++i)
        if (memcmp(&a->stack[i], &b->stack[i], sizeof(double))) {
            if (a->stack[i] != a->stack[i] && b->stack[i] != b->stack[i]) ++nan_orders;
            else stack_differs = 1;
        }
    if (a->top == b->top && (stack_differs ||
                            memcmp(a->shadow, b->shadow, (size_t)a->top * sizeof(int64_t)))) {
        for (int i = 0; i < a->top; ++i) {
            if (memcmp(&a->stack[i], &b->stack[i], sizeof(double)))
                fprintf(stderr, "DIFF %s vector=%u cw=%04x ST(%d)=%.17g/% .17g\n",
                        name, vector, cw, i, a->stack[i], b->stack[i]);
            if (a->shadow[i] != b->shadow[i])
                fprintf(stderr, "DIFF %s vector=%u cw=%04x shadow(%d)=%lld/%lld\n",
                        name, vector, cw, i, (long long)a->shadow[i], (long long)b->shadow[i]);
        }
        equal = 0;
    }
    if (memcmp(a->registers, b->registers, sizeof a->registers)) {
        static const char *names[] = {"eax","ecx","edx","esp","ebx","esi","edi","ebp",
                                      "mxcsr","flag_k","flag_a","flag_b","flag_cf"};
        for (unsigned i = 0; i < sizeof a->registers / sizeof a->registers[0]; ++i)
            if (a->registers[i] != b->registers[i])
                fprintf(stderr, "DIFF %s vector=%u cw=%04x %s=%08x/%08x\n",
                        name, vector, cw, names[i], a->registers[i], b->registers[i]);
        equal = 0;
    }
    if (memcmp(a->xmm, b->xmm, sizeof a->xmm)) {
        fprintf(stderr, "%s vector %u cw %x: xmm differs\n", name, vector, cw);
        return 0;
    }
    if (memcmp(a->mm, b->mm, sizeof a->mm)) {
        for (unsigned i = 0; i < 8; ++i) if (a->mm[i] != b->mm[i])
            fprintf(stderr, "DIFF %s vector=%u cw=%04x mm%u=%016llx/%016llx\n",
                    name, vector, cw, i, (unsigned long long)a->mm[i], (unsigned long long)b->mm[i]);
        equal = 0;
    }
    if (a->round_mask != b->round_mask || a->store_mask != b->store_mask) {
        fprintf(stderr, "DIFF %s vector=%u cw=%04x fp masks=%llx/%llx,%llx/%llx\n",
                name, vector, cw, (unsigned long long)a->round_mask,
                (unsigned long long)b->round_mask, (unsigned long long)a->store_mask,
                (unsigned long long)b->store_mask); equal = 0;
    }
    for (unsigned i = 0; i < ARENA_BYTES; ++i) if (a->memory[i] != b->memory[i]) {
        fprintf(stderr, "DIFF %s vector=%u cw=%04x guest[0x%08x]=%02x/%02x\n",
                name, vector, cw, ARENA + i, a->memory[i], b->memory[i]); equal = 0; break;
    }
    unsigned limit_a = a->sp + a->top, limit_b = b->sp + b->top;
    for (unsigned i = 0; i < RECOMP_X87_SLOTS; ++i) {
        int live_a = i >= (unsigned)a->sp && i < limit_a;
        int live_b = i >= (unsigned)b->sp && i < limit_b;
        if (!live_a && !live_b &&
            (memcmp(&a->physical[i], &b->physical[i], sizeof(double)) ||
             a->physical_shadow[i] != b->physical_shadow[i])) {
            ++*dead_diffs;
            *physical_difference = 1;
        }
    }
    if (a->sp != b->sp) *physical_difference = 1;
    return equal;
}

static int compare_guest_pages(const struct page_copy *original_pages, unsigned original_count,
                               unsigned seed, const char *name, unsigned vector, unsigned cw,
                               int *writes)
{
    int equal = 1;
    *writes = 0;
    for (unsigned i = 0; i < original_count; ++i) {
        uint32_t index = original_pages[i].index;
        const uint8_t *local = page_was_touched(index) ?
            (const uint8_t*)(guest_base + (uintptr_t)index * PAGE_BYTES) : NULL;
        if (!guest_page_changed(original_pages[i].bytes, seed, index)) { }
        else *writes = 1;
        if (local && guest_page_changed(local, seed, index)) *writes = 1;
        if (!local) { fill_guest_page(page_scratch, seed, index); local = page_scratch; }
        if (memcmp(original_pages[i].bytes, local, PAGE_BYTES) && !only_nans_differ(original_pages[i].bytes, local, PAGE_BYTES)) {
            unsigned byte = 0;
            while (byte < PAGE_BYTES && original_pages[i].bytes[byte] == local[byte]) ++byte;
            unsigned word = byte & ~3u; uint32_t old_word, new_word, initial_word;
            memcpy(&old_word, original_pages[i].bytes + word, sizeof old_word);
            memcpy(&new_word, local + word, sizeof new_word);
            fill_guest_page(page_scratch, seed, index);
            memcpy(&initial_word, page_scratch + word, sizeof initial_word);
            fprintf(stderr, "DIFF %s vector=%u cw=%04x guest-page=0x%08x byte=%u %02x/%02x "
                            "word@+%u=%08x/%08x initial=%08x touched(original/local)=1/%d\n",
                    name, vector, cw, index * PAGE_BYTES, byte,
                    original_pages[i].bytes[byte], local[byte], word, old_word, new_word,
                    initial_word, page_was_touched(index));
            equal = 0;
        }
    }
    for (unsigned i = 0; i < touched_count; ++i) {
        uint32_t index = touched_pages[i];
        if (find_page(original_pages, original_count, index)) continue;
        const uint8_t *local = (const uint8_t*)(guest_base + (uintptr_t)index * PAGE_BYTES);
        fill_guest_page(page_scratch, seed, index);
        if (guest_page_changed(local, seed, index)) *writes = 1;
        if (memcmp(page_scratch, local, PAGE_BYTES)) {
            unsigned byte = 0;
            while (byte < PAGE_BYTES && page_scratch[byte] == local[byte]) ++byte;
            fprintf(stderr, "DIFF %s vector=%u cw=%04x guest-page=0x%08x byte=%u %02x/%02x touched(original/local)=0/1\n",
                    name, vector, cw, index * PAGE_BYTES, byte, page_scratch[byte], local[byte]);
            equal = 0;
        }
    }
    return equal;
}

int main(void)
{
    setup_guest_memory();
    static struct snapshot original, locals;
    unsigned count = 0, status_paths = 0, call_paths = 0;
    unsigned region_count = 0, region_vectors = 0, mismatches = 0;
    unsigned mutation_detected = 0, physical_only = 0, dead_slot_diffs = 0;
    unsigned extra_physical_only = 0, extra_logical_mismatches = 0;
    unsigned regions_with_writes = 0;
    uint8_t *region_writes = calloc(sizeof pairs / sizeof *pairs, 1);
    if (!region_writes) { perror("region write flags"); return 2; }
    for (unsigned f = 0; f < sizeof pairs / sizeof *pairs; ++f) {
        int kind = pairs[f].kind;
        int is_region = pairs[f].region_index >= 0 && !pairs[f].mutation;
        int is_mutation = pairs[f].mutation;
        current_region_index = pairs[f].region_index;
        unsigned vectors = is_region ? 68u : is_mutation ? 1u : 3u * 4u * 96u;
        int wrote_region = 0;
        if (is_region) ++region_count;
        for (unsigned vector = 0; vector < vectors; ++vector) {
            unsigned seed, cw, pc = 0, rc = 0;
            if (is_region) {
                static const unsigned controls[] = {0x37f, 0x27f, 0x07f};
                seed = vector; cw = controls[vector % 3];
                region_vectors++;
            } else if (is_mutation) {
                seed = 20; cw = 0x37f;
            } else {
                seed = vector % 96;
                pc = (vector / (4 * 96)) % 3;
                rc = (vector / 96) % 4;
                cw = 0x7fu | (pc == 0 ? 0 : pc == 1 ? 0x200 : 0x300) | (rc << 10);
            }
            current_fixture = pairs[f].name; current_vector = vector; current_phase = "original";
            reset_guest_pages();
            prepare(seed, cw, kind);
            memcpy(low_before, (void*)ADDR(ARENA), ARENA_BYTES);
            pairs[f].original(); capture(&original);
            unsigned original_page_count = 0;
            struct page_copy *original_pages = save_touched_pages(&original_page_count);
            current_phase = "locals";
            reset_guest_pages();
            prepare(seed, cw, kind);
            pairs[f].locals(); capture(&locals);
            unsigned dead_before = dead_slot_diffs;
            int physical_diff = 0;
            int state_equal = compare_snapshots(&original, &locals, pairs[f].name,
                vector, cw, !(is_region && vector >= 60), &dead_slot_diffs, &physical_diff);
            int memory_writes = memcmp(original.memory, low_before, ARENA_BYTES) != 0 ||
                                memcmp(locals.memory, low_before, ARENA_BYTES) != 0;
            int memory_equal = compare_guest_pages(original_pages, original_page_count,
                seed, pairs[f].name, vector, cw, &memory_writes);
            free(original_pages);
            if (memory_writes && is_region) wrote_region = 1;
            int is_extra = strstr(pairs[f].name, "(extra)") != NULL;
            if (physical_diff && state_equal && memory_equal) {
                ++physical_only;
                if (is_extra) {
                    ++extra_physical_only;
                    if (extra_physical_only == 1)
                        fprintf(stderr, "SUB_004012A3 physical-only difference vector=%u fp_sp=%d/%d dead-slots=%u\n",
                            vector, original.sp, locals.sp, dead_slot_diffs - dead_before);
                }
            }
            if (is_extra && (!state_equal || !memory_equal)) ++extra_logical_mismatches;
            if (is_mutation) {
                if (!state_equal || !memory_equal) {
                    ++mutation_detected;
                    fprintf(stderr, "PASS deliberate published-slot mutation detected: %s vector=%u; "
                                    "ST0=%a/%a shadow0=%lld/%lld\n",
                        pairs[f].name, vector, original.stack[0], locals.stack[0],
                        (long long)original.shadow[0], (long long)locals.shadow[0]);
                }
            } else if (!state_equal || !memory_equal) {
                ++mismatches;
            }
            if (kind == 12) call_paths |= 1u << (original.cmp == 0);
            if (kind == 13)
                status_paths |= 1u << __builtin_parity((original.registers[0] >> 8) & 5u);
            ++count;
        }
        if (is_region && wrote_region) {
            region_writes[f] = 1;
            ++regions_with_writes;
        }
    }
    if (status_paths != 3 || call_paths != 3) {
        fprintf(stderr, "missing flag paths: fnstsw=%u call=%u\n", status_paths, call_paths);
        ++mismatches;
    }
    if (!mutation_detected) {
        fprintf(stderr, "FAIL deliberate published-slot mutation escaped\n");
        ++mismatches;
    }
    fprintf(stderr, "sub_004012A3 physical-only=%u logical-or-memory-mismatches=%u\n",
            extra_physical_only, extra_logical_mismatches);
    fprintf(stderr, "comparisons with another NaN of two=%u\n", nan_orders);
    fprintf(stderr, "regions executed=%u vectors=%u regions with guest-memory writes=%u mismatches=%u "
                    "deliberate-mutation-detected=%u physical-only=%u dead-slot-differences=%u\n",
            region_count, region_vectors, regions_with_writes, mismatches,
            mutation_detected, physical_only, dead_slot_diffs);
    if (mismatches) return 1;
    /* PC-only repeated allpass kernel timing; the final state is also exact.
     * Reset only the caller inputs changed by this extracted two-tap loop. */
    current_region_index = -1;
    reset_guest_pages();
    struct timespec begin, finish;
    double elapsed[3];
#ifdef REVERB_NATIVE_TEST
    extern void baseline_allpass(void);
    unsigned variants = 3;
#else
    unsigned variants = 2;
#endif
    for (unsigned variant = 0; variant < variants; ++variant) {
        reset_guest_pages();
        prepare(42, 0x37f, 15);
        void (*run)(void) = variant ? pairs[15].locals : pairs[15].original;
#ifdef REVERB_NATIVE_TEST
        if (variant == 2) run = baseline_allpass;
#endif
        clock_gettime(CLOCK_MONOTONIC, &begin);
        for (unsigned i = 0; i < 5000000; ++i) {
            g_eax = g_esi + 0x590;
            g_esp = 0x30000;
            MEM32(g_ebp - 0x10) = 2;
            run();
        }
        clock_gettime(CLOCK_MONOTONIC, &finish);
        elapsed[variant] = finish.tv_sec - begin.tv_sec +
            (finish.tv_nsec - begin.tv_nsec) * 1e-9;
        capture(variant ? &locals : &original);
        if (variant) {
            unsigned ignored_dead = 0; int physical_difference = 0;
            if (!compare_snapshots(&original, &locals, pairs[15].name, variant, 0x37f,
                                   1, &ignored_dead, &physical_difference)) {
                fprintf(stderr, "FAIL repeated allpass variant %u\n", variant); return 1;
            }
        }
    }
    {
        unsigned ignored_dead = 0; int physical_difference = 0;
        if (!compare_snapshots(&original, &locals, pairs[15].name, variants - 1, 0x37f,
                               1, &ignored_dead, &physical_difference)) {
            fprintf(stderr, "FAIL repeated allpass state\n"); return 1;
        }
    }
    printf("PC allpass 5000000 calls: original=%.6fs locals=%.6fs speedup=%.3fx\n",
        elapsed[0], elapsed[1], elapsed[0] / elapsed[1]);
#ifdef REVERB_NATIVE_TEST
    printf("PC allpass native=%.6fs x87-locals=%.6fs native_vs_locals=%.3fx\n",
        elapsed[1], elapsed[2], elapsed[2] / elapsed[1]);
#endif
    printf("%s %u x87 differential cases; %d protocol violations\n", violations ? "FAIL" : "PASS", count, violations);
    free(region_writes);
    return violations != 0;
}
