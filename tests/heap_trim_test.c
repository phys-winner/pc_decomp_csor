/* The release of free heap pages at the end of a load (memory.c, void_heap_load_end) on a real device: four threads allocate, grow and free
 * blocks and compare every byte while the main thread releases again and again; then most blocks are freed and the resident memory is measured.
 * argv[1]: "trim" expects the memory to fall, "keep" (CRYO_HEAP_TRIM=0) expects it to stay. */
#include "../android/host/memory.c"
uint32_t g_cur_func;
void void_set_last_error(uint32_t error) { (void)error; }
static int quiet;
void void_log(const char *fmt, ...) { if (quiet) return; va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); putchar('\n'); }
_Noreturn void void_fatal(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); abort(); }
static uint32_t heap; static int bad, stop;
#define BAD() __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED)
static double anon_mb(void)
{
    char line[128]; double mb = 0; FILE *f = fopen("/proc/self/status", "r");
    while (fgets(line, sizeof line, f)) if (!strncmp(line, "RssAnon:", 8)) mb = strtol(line + 8, NULL, 10) / 1024.0;
    fclose(f); return mb;
}
static void fill(uint32_t va, uint32_t from, uint32_t to, uint32_t seed) { uint8_t *p = GPTR(va); for (uint32_t i = from; i < to; ++i) p[i] = (uint8_t)(seed + i * 7 + (i >> 9)); }
static int same(uint32_t va, uint32_t size, uint32_t seed) { const uint8_t *p = GPTR(va); for (uint32_t i = 0; i < size; ++i) if (p[i] != (uint8_t)(seed + i * 7 + (i >> 9))) return 0; return 1; }
static void *worker(void *arg)
{
    enum { N = 96 }; uint32_t va[N] = {0}, size[N], seed[N], r = 0x2a867f13u + (uint32_t)(uintptr_t)arg * 977u;
    #define R() (r ^= r << 13, r ^= r >> 17, r ^= r << 5, r)
    for (int step = 0; step < 24000; ++step) {
        uint32_t i = R() % N, want = R() % 8 ? 1 + R() % 9000 : 1 + R() % 600000;
        if (!va[i]) {
            int zero = R() & 1; va[i] = void_heap_alloc(heap, want, zero); if (!va[i]) { BAD(); continue; }
            if (zero) for (uint32_t k = 0; k < want; ++k) if (*(uint8_t *)GPTR(va[i] + k)) { BAD(); break; }
            size[i] = want; seed[i] = R(); fill(va[i], 0, want, seed[i]);
        } else if (R() % 3) { if (!same(va[i], size[i], seed[i]) || !void_heap_free(heap, va[i])) BAD(); va[i] = 0; }
        else {
            uint32_t m = void_heap_realloc(heap, va[i], want, 0, 0); if (!m) { BAD(); continue; }
            if (!same(m, want < size[i] ? want : size[i], seed[i])) BAD();
            va[i] = m; size[i] = want; fill(m, 0, want, seed[i]);
        }
    }
    for (int i = 0; i < N; ++i) if (va[i] && (!same(va[i], size[i], seed[i]) || !void_heap_free(heap, va[i]))) BAD();
    return NULL;
}
static void *releaser(void *arg) { (void)arg; int n = 0; while (!__atomic_load_n(&stop, __ATOMIC_RELAXED)) { void_heap_load_end(); ++n; usleep(500); } return (void *)(intptr_t)n; }
int main(int argc, char **argv)
{
    int keep = argc > 1 && !strcmp(argv[1], "keep"); pthread_t t[4], rel; void *rounds;
    if (!void_guest_reserve()) return 2;
    heap = void_heap_create(0, 0); quiet = 1;
    pthread_create(&rel, NULL, releaser, NULL);
    for (int i = 0; i < 4; ++i) pthread_create(&t[i], NULL, worker, (void *)(uintptr_t)(i + 1));
    for (int i = 0; i < 4; ++i) pthread_join(t[i], NULL);
    __atomic_store_n(&stop, 1, __ATOMIC_RELAXED); pthread_join(rel, &rounds);
    /* A level of 160 MB, then only every 16th block stays: holes between live blocks, which dlmalloc cannot unmap. */
    enum { M = 1280 }; static uint32_t b[M]; quiet = 0;
    for (int i = 0; i < M; ++i) { b[i] = void_heap_alloc(heap, 128u << 10, 0); fill(b[i], 0, 128u << 10, (uint32_t)i); }
    double full = anon_mb();
    for (int i = 0; i < M; ++i) if (i % 16) void_heap_free(heap, b[i]);
    double freed = anon_mb(); void_heap_load_end(); double after = anon_mb();
    for (int i = 0; i < M; i += 16) if (!same(b[i], 128u << 10, (uint32_t)i)) BAD();
    for (int i = 0; i < M; ++i) if (i % 16) { b[i] = void_heap_alloc(heap, 128u << 10, 0); fill(b[i], 0, 128u << 10, (uint32_t)i); }
    for (int i = 0; i < M; ++i) if (!same(b[i], 128u << 10, (uint32_t)i)) BAD();
    int ok = !bad && (keep ? after > freed - 8 : after < full - 120);
    printf("%s: %d releases during the load, wrong blocks %d; resident %.1f MB full, %.1f after the free, %.1f after the release, %.1f used again\n%s\n",
        argc > 1 ? argv[1] : "trim", (int)(intptr_t)rounds, bad, full, freed, after, anon_mb(), ok ? "PASS" : "FAIL");
    return !ok;
}
