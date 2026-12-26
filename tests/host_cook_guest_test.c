#define _GNU_SOURCE
#ifdef __SANITIZE_ADDRESS__
/* The production fixed window falls in ASan's shadow gap on x86_64. */
#define VOID_GUEST_BASE 0x500000000000ull
#endif
#define CRYO_COOK_BUILD_ID "PC-test-cooker-identity"
#include "../android/host/cryo_cook_guest.c"
#include <sys/mman.h>

uint32_t g_eax, g_ecx, g_edx, g_esp, g_mxcsr;
uint16_t g_fpu_cw;
static unsigned checks, cooks, writes;
static int change_output, alloc_failure, fail_cook, omit_write;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(x)) {                                                                                \
            fprintf(stderr, "FAIL cook-guest:%d: %s\n", __LINE__, #x);                             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
void void_log(const char *fmt, ...) {
    (void)fmt;
}
_Noreturn void void_fatal(const char *fmt, ...) {
    fprintf(stderr, "fatal: %s\n", fmt);
    exit(1);
}
uint32_t void_galloc(uint32_t size) {
    CHECK(size < 0x10000);
    return alloc_failure ? 0 : 0x100000;
}
void void_gfree(uint32_t p) {
    CHECK(p == 0x100000);
}
int void_vm_readable(uint32_t p, uint32_t n) {
    uint64_t end = (uint64_t)p + n;
    return (p >= 0x10000 && end <= 0x60000) || (p >= 0x688000 && end <= 0x689000) ||
           (p >= 0xe05b000 && end <= 0xe05c000) || (p >= 0x100000 && end <= 0x110000) ||
           (p >= 0x182eb000 && end <= 0x182ec000) || (p >= 0x182bb000 && end <= 0x182bc000);
}
static void fake_buffer(void) {
    uint32_t stream = g_ecx, p = ARG(0), n = ARG(1), length = MEM32(stream + 4);
    CHECK(length + n <= 4096);
    if (n)
        memmove(GPTR(MEM32(stream + 12) + length), GPTR(p), n);
    MEM32(stream + 4) += n;
    g_eax = stream;
    g_esp += 12;
    ++writes;
}
static void_fn fake_dispatch[7];
void_fn void_dispatch_find(uint32_t va) {
    if (va == 0x405bb9)
        return fake_dispatch[6];
    for (unsigned i = 0; i < 6; ++i)
        if (va == cook_va[i])
            return fake_dispatch[i];
    return NULL;
}
void void_dispatch_add(uint32_t va, void_fn fn) {
    if (va == 0x405bb9) {
        fake_dispatch[6] = fn;
        return;
    }
    for (unsigned i = 0; i < 6; ++i)
        if (va == cook_va[i]) {
            fake_dispatch[i] = fn;
            return;
        }
    CHECK(0);
}
uint32_t void_call_guest_this(uint32_t va, uint32_t stream, int nargs, const uint32_t *args) {
    uint32_t save = g_esp;
    for (int i = nargs; i > 0; --i)
        PUSH32(g_esp, args[i - 1]);
    PUSH32(g_esp, 0xdeadbeef);
    g_ecx = stream;
    void_fn fn = void_dispatch_find(va);
    CHECK(fn);
    fn();
    CHECK(g_esp == save);
    return g_eax;
}
static void fake_cook_body(unsigned popped) {
    ++cooks;
    uint32_t stream = ARG(1);
    unsigned char output[26];
    for (unsigned i = 0; i < sizeof output; ++i)
        output[i] = (unsigned char)(i * 11 + change_output);
    memcpy(GPTR(0x40000), output, sizeof output);
    uint32_t sizes[] = {1, 2, 4, 4, 8, 7, 0}, offset = 0;
    for (unsigned i = 0; i < 7 - omit_write; ++i) {
        uint32_t args[2] = {0x40000 + offset, sizes[i]};
        void_call_guest_this(0x405bb9, stream, 2, args);
        offset += sizes[i];
    }
    g_eax = 0xbadc0d00 | !fail_cook;
    g_esp += popped;
}
static void fake_cook(void) {
    fake_cook_body(4);
}
static void fake_interface(void) {
    fake_cook_body(12);
}
static void reset_stream(void) {
    MEM32(0x20000) = 0x688c28;
    MEM32(0x20004) = 0;
    MEM32(0x20008) = 4096;
    MEM32(0x2000c) = 0x50000;
    memset(GPTR(0x50000), 0, 4096);
    writes = 0;
}
static void call_cook(unsigned index) {
    reset_stream();
    g_esp = 0x18000;
    MEM32(g_esp) = 0x12345678;
    ARG(0) = 0x30000;
    ARG(1) = 0x20000;
    g_eax = 0xaabbccdd;
    errno = EACCES;
    fake_dispatch[index]();
    CHECK(g_esp == 0x18000 + (index >= 3 ? 12 : 4));
    CHECK((g_eax & 255) == !fail_cook);
    CHECK(errno == EACCES);
    CHECK(MEM32(0x18000) == 0x12345678);
}
static void key_changes(unsigned kind, uint32_t address, unsigned char original[32]) {
    unsigned char changed[32];
    uint64_t bytes = 0;
    MEM8(address) ^= 1;
    CHECK(make_key(kind, 0x30000, changed, &bytes));
    CHECK(memcmp(original, changed, 32));
    MEM8(address) ^= 1;
}
int main(void) {
    const uint32_t ranges[][2] = {{0x10000, 0x50000},  {0x688000, 0x1000},   {0xe05b000, 0x1000},
                                  {0x100000, 0x10000}, {0x182eb000, 0x1000}, {0x182bb000, 0x1000}};
    for (unsigned i = 0; i < 6; ++i)
        CHECK(mmap(GPTR(ranges[i][0]), ranges[i][1], PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == GPTR(ranges[i][0]));
    for (unsigned i = 0; i < 6; ++i)
        fake_dispatch[i] = i < 3 ? fake_cook : fake_interface;
    fake_dispatch[6] = fake_buffer;
    cryo_cook_cache_install();
    cryo_cook_cache_install();
    CHECK(fake_dispatch[0] == tri && fake_dispatch[3] == tri_interface &&
          fake_dispatch[6] == buffer_hook);
    memcpy(GPTR(0x688c28), stream_methods, sizeof stream_methods);
    MEM32(0xe05b44c) = 1;
    MEM32(0xe05b450) = 1;
    MEM32(0xe05b1b8) = 0;
    g_fpu_cw = 0x27f;
    g_mxcsr = 0x1f80;
    uint32_t desc[13] = {3, 1, 16, 16, 0x31000, 0x32000, 0, 4, 0x33000, 0, 0, 0, 0};
    memcpy(GPTR(0x30000), desc, sizeof desc);
    memset(GPTR(0x31000), 11, 44);
    memset(GPTR(0x32000), 22, 12);
    MEM16(0x33000) = 7;
    unsigned char key[32], relocated[32];
    uint64_t bytes = 0;
    CHECK(make_key(0, 0x30000, key, &bytes) && bytes == 58);
    key_changes(0, 0x31000, key);
    key_changes(0, 0x3100c, key);
    key_changes(0, 0x32000, key);
    key_changes(0, 0x33000, key);
    key_changes(0, 0x30024, key);
    key_changes(0, 0x30028, key);
    key_changes(0, 0x30030, key);
    key_changes(0, 0xe05b1bc, key);
    ++g_fpu_cw;
    bytes = 0;
    CHECK(make_key(0, 0x30000, relocated, &bytes) && memcmp(key, relocated, 32));
    --g_fpu_cw;
    ++g_mxcsr;
    bytes = 0;
    CHECK(make_key(0, 0x30000, relocated, &bytes) && memcmp(key, relocated, 32));
    --g_mxcsr;
    CHECK(!fesetround(FE_DOWNWARD));
    bytes = 0;
    CHECK(make_key(0, 0x30000, relocated, &bytes) && memcmp(key, relocated, 32));
    CHECK(!fesetround(FE_TONEAREST));
    MEM32(0x30018) = 2;
    MEM32(0x3000c) = 8;
    bytes = 0;
    CHECK(make_key(0, 0x30000, relocated, &bytes) && bytes == 52 && memcmp(key, relocated, 32));
    key_changes(0, 0x32004, relocated);
    MEM32(0x30018) = 0;
    MEM32(0x3000c) = 16;
    MEM32(0x30014) = 0;
    bytes = 0;
    CHECK(make_key(0, 0x30000, relocated, &bytes) && bytes == 46);
    MEM32(0x30014) = 0x32000;
    memcpy(GPTR(0x34000), GPTR(0x31000), 44);
    MEM32(0x30010) = 0x34000;
    bytes = 0;
    CHECK(make_key(0, 0x30000, relocated, &bytes) && !memcmp(key, relocated, 32));
    MEM32(0x30010) = 0x31000;
    MEM32(0x3002c) = 1;
    bytes = 0;
    CHECK(!make_key(0, 0x30000, relocated, &bytes));
    MEM32(0x3002c) = 0;
    MEM32(0xe05b1d4) = 1;
    bytes = 0;
    CHECK(!make_key(0, 0x30000, relocated, &bytes));
    MEM32(0xe05b1d4) = 0;
    MEM32(0x182eb21c) = 0x182bb998;
    memcpy(GPTR(0x182bb998), allocator_methods, sizeof allocator_methods);
    MEM32(0xe05b1d4) = 0x182eb21c;
    bytes = 0;
    CHECK(make_key(0, 0x30000, relocated, &bytes) && memcmp(key, relocated, 32));
    CHECK(known_allocator(0x182eb21c) && !known_allocator(123));
    MEM32(0x182bb998) ^= 1;
    CHECK(!known_allocator(0x182eb21c));
    MEM32(0x182bb998) ^= 1;
    MEM32(0x30010) = 0xfffffff0;
    bytes = 0;
    CHECK(!make_key(0, 0x30000, relocated, &bytes));
    MEM32(0x30010) = 0x31000;
    MEM32(0x30000) = UINT32_MAX;
    bytes = 0;
    CHECK(!make_key(0, 0x30000, relocated, &bytes));
    MEM32(0x30000) = 3;
    reset_stream();
    CHECK(known_stream(0x20000));
    MEM32(0x20004) = 1;
    CHECK(!known_stream(0x20000));
    MEM32(0x20004) = 0;
    MEM32(0x688c28) ^= 1;
    CHECK(!known_stream(0x20000));
    MEM32(0x688c28) ^= 1;
    char dir[] = "/tmp/cryo-cook-guest-XXXXXX";
    CHECK(mkdtemp(dir));
    cryo_cook_cache_directory(dir);
    CHECK(cache_dir[0]);
    setenv("CRYO_COOK_CACHE", "0", 1);
    call_cook(0);
    CHECK(cooks == 1 && counters.bypass == 1);
    unsetenv("CRYO_COOK_CACHE"); /* default: on */
    CHECK(mode() == 1);
    call_cook(0);
    CHECK(cooks == 2 && counters.misses == 1 && writes == 7);
    unsigned char expected[26];
    memcpy(expected, GPTR(0x50000), sizeof expected);
    call_cook(0);
    CHECK(cooks == 2 && counters.hits == 1 && writes == 7 &&
          !memcmp(expected, GPTR(0x50000), sizeof expected));
    call_cook(3);
    CHECK(cooks == 2 && counters.hits == 2); /* same key, interface ret 8 */
    alloc_failure = 1;
    call_cook(0);
    CHECK(cooks == 3);
    alloc_failure = 0;
    setenv("CRYO_COOK_CACHE", "verify", 1);
    call_cook(0);
    CHECK(cooks == 4 && counters.verified == 1 && !counters.mismatch);
    setenv("CRYO_COOK_CACHE", "1", 1);
    call_cook(1);
    CHECK(cooks == 5);
    call_cook(4);
    CHECK(cooks == 5);
    /* Cloth adds per-vertex mass and flag arrays with separate strides. */
    MEM32(0x30020) = 8;
    MEM32(0x30024) = 0x35000;
    MEM32(0x30028) = 0x36000;
    memset(GPTR(0x35000), 33, 12);
    memset(GPTR(0x36000), 44, 20);
    bytes = 0;
    CHECK(make_key(2, 0x30000, key, &bytes));
    key_changes(2, 0x35000, key);
    key_changes(2, 0x36000, key);
    call_cook(2);
    CHECK(cooks == 6);
    call_cook(5);
    CHECK(cooks == 6);
    memcpy(GPTR(0x30000), desc, sizeof desc);
    MEM8(0x31000) ^= 1;
    fail_cook = 1;
    call_cook(0);
    call_cook(0);
    CHECK(cooks == 8);
    fail_cook = 0;
    MEM8(0x31000) ^= 1;
    setenv("CRYO_COOK_CACHE", "verify", 1);
    change_output = 1;
    call_cook(0);
    CHECK(cooks == 9 && counters.mismatch == 1 && untrusted);
    setenv("CRYO_COOK_CACHE", "1", 1);
    call_cook(0);
    CHECK(cooks == 10);
    cryo_cook_cache_summary("load", 1, "test");
    CHECK(!counters.hits && !counters.misses && !counters.calls[0]);
    cryo_cook_prune(cache_dir, 0);
    CHECK(!rmdir(cache_dir));
    CHECK(!rmdir(dir));
    for (unsigned i = 0; i < 6; ++i)
        CHECK(!munmap(GPTR(ranges[i][0]), ranges[i][1]));
    printf("PASS %u cook guest assertions (key inputs, cdecl/thiscall ABI, all mesh kinds, "
           "replay/verify/bypass)\n",
           checks);
    return 0;
}
