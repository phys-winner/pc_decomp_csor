/* Include production VM and allocator to inspect their maps and segment lists. */
#include "memory.c"
#include <assert.h>
uint32_t g_cur_func;
void void_set_last_error(uint32_t error) { (void)error; }
void void_log(const char *fmt, ...) { (void)fmt; }
_Noreturn void void_fatal(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); abort();
}
static int failures;
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)
static size_t committed(void) {
    size_t n = 0;
    for (unsigned p = 0; p < PAGES; ++p) n += page_state[p] == ST_COMMIT;
    return n * GUEST_PAGE;
}
static size_t reserved(void) {
    size_t n = 0;
    for (unsigned p = 0; p < PAGES; ++p) n += page_state[p] != ST_FREE;
    return n * GUEST_PAGE;
}
static void census(const char *name, mspace ms) {
    printf("CENSUS host=%uK %-16s committed=%zu reserved=%zu footprint=%zu\n",
           host_pages * 4, name, committed(), reserved(), ms ? mspace_footprint(ms) : 0);
}
static void bare(void) {
    uint32_t a = GVA(guest_sys_alloc(0x40000));
    memset(GPTR(a), 0x5a, 0x40000);
    CHECK(guest_sys_free(GPTR(a + 0x10000), 0x30000) == 0);
    CHECK(page_state[(a + 0x10000) >> 12] == ST_RESERVE);
    CHECK(page_state[a >> 12] == ST_COMMIT && *(uint8_t *)GPTR(a) == 0x5a);
    CHECK(guest_sys_free(GPTR(a), 0x10000) == 0);
    CHECK(reserved() == 0);
    a = GVA(guest_sys_alloc(0x10000));
    uint32_t b = GVA(guest_sys_alloc(0x10000));
    CHECK(b == a + 0x10000);
    CHECK(guest_sys_free(GPTR(a), 0x20000) == 0);
    CHECK(committed() == 0 && reserved() == 0);
    a = GVA(guest_sys_alloc(0x10000));
    memset(GPTR(a), 0x6b, 0x10000);
    CHECK(guest_sys_free(GPTR(a), 0x20000) == -1);
    CHECK(committed() == 0x10000 && *(uint8_t *)GPTR(a) == 0x6b);
    CHECK(guest_sys_free(GPTR(a + 1), 0x1000) == -1);
    CHECK(guest_sys_free(GPTR(a), 0) == -1);
    CHECK(guest_sys_free(GPTR(a), SIZE_MAX) == -1);
    CHECK(guest_sys_free((void *)(uintptr_t)1, 0x1000) == -1);
    /* A guest page sharing a 16 KiB host page must not damage neighbors. */
    CHECK(guest_sys_free(GPTR(a + 0x1000), 0x1000) == 0);
    CHECK(*(uint8_t *)GPTR(a) == 0x6b && *(uint8_t *)GPTR(a + 0x2000) == 0x6b);
    CHECK(void_vm_alloc(a + 0x1000, 0x1000, MEM_COMMIT_, PAGE_READWRITE_) == a + 0x1000);
    CHECK(*(uint8_t *)GPTR(a + 0x1000) == 0);
    CHECK(guest_sys_free(GPTR(a), 0x10000) == 0);
    /* Both edges partial, with a fully covered middle allocation. */
    a = GVA(guest_sys_alloc(0x10000));
    b = GVA(guest_sys_alloc(0x10000));
    uint32_t c = GVA(guest_sys_alloc(0x10000));
    CHECK(b == a + 0x10000 && c == b + 0x10000);
    CHECK(guest_sys_free(GPTR(a + 0x8000), 0x20000) == 0);
    CHECK(page_state[b >> 12] == ST_FREE);
    CHECK(page_state[a >> 12] == ST_COMMIT && page_state[(c + 0x8000) >> 12] == ST_COMMIT);
    CHECK(guest_sys_free(GPTR(a), 0x8000) == 0);
    CHECK(guest_sys_free(GPTR(c + 0x8000), 0x8000) == 0);
    CHECK(reserved() == 0);
}
static void heap_case(int joined) {
    uint32_t h = void_heap_create(0, 0);
    mstate ms = (mstate)heap_find(h)->space;
    /* First segment contains mstate and cannot trim. Force a second segment. */
    uint32_t spacer = void_vm_alloc(0, 0x10000, MEM_RESERVE_ | MEM_COMMIT_, PAGE_READWRITE_);
    uint32_t blocks[6];
    int n = joined ? 6 : 1;
    for (int i = 0; i < n; ++i) {
        blocks[i] = void_heap_alloc(h, joined ? 900000 : 1800000, 0);
        assert(blocks[i]); memset(GPTR(blocks[i]), 0x4c, joined ? 900000 : 1800000);
    }
    msegmentptr sp = segment_holding(ms, (char *)ms->top);
    unsigned allocations = 0;
    for (uint32_t p = GVA(sp->base) >> 12, end = p + (sp->size >> 12); p < end; ++p)
        allocations += page_alloc[p] == p;
    CHECK(joined ? allocations > 1 : allocations == 1);
    census(joined ? "joined-loaded" : "tail-loaded", ms);
    size_t before = committed();
    for (int i = n; i-- > 0;) CHECK(void_heap_free(h, blocks[i]));
    mspace_trim(ms, 0);
    census(joined ? "joined-trimmed" : "tail-trimmed", ms);
    CHECK(committed() < before);
    CHECK(committed() == mspace_footprint(ms) + 0x10000);
    CHECK(void_heap_destroy(h));
    CHECK(void_vm_free(spacer, 0, MEM_RELEASE_));
    census("destroyed", NULL);
    CHECK(committed() == 0 && reserved() == 0);
}
static uint32_t rng = 0x2a867f13;
static uint32_t random32(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static void load(void) {
    enum { N = 64 };
    uint32_t blocks[N] = {0}, sizes[N] = {0};
    uint32_t h = void_heap_create(0, 0);
    mspace ms = heap_find(h)->space;
    for (unsigned step = 0; step < 5000; ++step) {
        unsigned i = random32() % N;
        if (blocks[i]) {
            uint8_t *p = GPTR(blocks[i]);
            CHECK(p[0] == (uint8_t)i && p[sizes[i] - 1] == (uint8_t)i);
            if (random32() & 1) {
                uint32_t size = 1 + random32() % 700000;
                uint32_t moved = void_heap_realloc(h, blocks[i], size, 0, 0);
                assert(moved);
                CHECK(*(uint8_t *)GPTR(moved) == (uint8_t)i);
                blocks[i] = moved; sizes[i] = size;
                memset(GPTR(moved), i, size);
            } else { CHECK(void_heap_free(h, blocks[i])); blocks[i] = 0; }
        } else {
            sizes[i] = 1 + random32() % 700000;
            blocks[i] = void_heap_alloc(h, sizes[i], 0); assert(blocks[i]);
            memset(GPTR(blocks[i]), i, sizes[i]);
        }
        if (step % 31 == 0) mspace_trim(ms, 0);
    }
    census("random-loaded", ms);
    for (int i = 0; i < N; ++i) if (blocks[i]) CHECK(void_heap_free(h, blocks[i]));
    mspace_trim(ms, 0);
    census("random-trimmed", ms);
    CHECK(committed() == mspace_footprint(ms));
    CHECK(void_heap_destroy(h));
    census("random-destroyed", NULL);
    CHECK(committed() == 0 && reserved() == 0);
}
int main(int argc, char **argv) {
    assert(void_guest_reserve());
    /* On a 4 KiB PC, group pages as the 16 KiB VM does. Syscalls use aligned
     * 16 KiB ranges; this tests grouping/neighbor preservation, not a 16K kernel. */
    host_pages = argc > 1 ? (uint32_t)atoi(argv[1]) : 1;
    bare(); heap_case(0); heap_case(1); load();
    printf("%s guest heap release: %d failures\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
