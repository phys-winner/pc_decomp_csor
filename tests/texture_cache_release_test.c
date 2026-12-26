/* Runs on the phone (/data/local/tmp): the pages of read levels leave the process, the bytes stay readable and equal.
 * Built and started by tests/run_texture_release_test.py. */
#include "../android/host/texture_cache.c"
#include <stdarg.h>
#define N 64
#define SIDE 1024u
#define BYTES (SIDE / 4 * SIDE / 4 * 16)
const char *void_root_dir(void) { return getenv("PORT_TEXTURE_CACHE_ROOT"); }
void void_log(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); putchar('\n'); }
static void fill(uint8_t *p, uint32_t seed) { uint32_t x = seed * 2654435761u + 1; for (uint32_t i = 0; i < BYTES; i += 4) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; memcpy(p + i, &x, 4); } }
static int by_key(const void *a, const void *b) { uint64_t x = ((const utx_entry *)a)->key, y = ((const utx_entry *)b)->key; return x < y ? -1 : x > y; }
static double pack_rss(void)
{
    FILE *f = fopen("/proc/self/smaps", "r"); char l[512]; int in = 0; double kb = 0; long v;
    while (f && fgets(l, sizeof l, f)) { if (strstr(l, "-") && strstr(l, " r--p ")) in = strstr(l, "port-textures.tvt") != NULL; else if (in && sscanf(l, "Rss: %ld", &v) == 1) { kb += v; in = 0; } }
    if (f) fclose(f);
    return kb / 1024;
}
static uint64_t sum(const uint8_t *p) { uint64_t s = 0, v; for (uint32_t i = 0; i < BYTES; i += 8) { memcpy(&v, p + i, 8); s = s * 31 + v; } return s; }
int main(int argc, char **argv)
{
    (void)argc; int keep = !strcmp(argv[1], "keep"); char path[512]; uint8_t *b = malloc(BYTES);
    snprintf(path, sizeof path, "%s/Data/port-textures.tvt", void_root_dir());
    tvtx_header h = {0}; h.magic = TVTX_MAGIC; h.version = TVTX_VERSION; h.family = TVTX_ETC2; h.count = N; h.index_offset = 4096 + (uint64_t)N * 2 * BYTES;
    static utx_entry e[N]; static uint64_t want[N]; static uint32_t seed_of[N]; tvtx_crc_tables t = {0};
    FILE *f = fopen(path, "wb"); if (!f) return 1;
    fwrite(&h, sizeof h, 1, f);
    for (uint32_t i = 0; i < N; ++i) {
        e[i].raw_offset = 4096 + (uint64_t)i * 2 * BYTES; e[i].data_offset = e[i].raw_offset + BYTES; e[i].raw_bytes = e[i].data_bytes = BYTES;
        e[i].gl_format = TVTX_GL_ETC2_RGBA8; e[i].width = e[i].height = SIDE; e[i].levels = 1; e[i].dxt = '5';
        fseek(f, (long)e[i].raw_offset, SEEK_SET); fill(b, 2 * i); e[i].key = utx_key(&t, 0x35545844u, SIDE, SIDE, b, BYTES); fwrite(b, BYTES, 1, f); fill(b, 2 * i + 1); fwrite(b, BYTES, 1, f);
    }
    qsort(e, N, sizeof e[0], by_key); fwrite(e, sizeof e[0], N, f); fclose(f); (void)want; (void)seed_of;
    if (read_pack() != TVTX_ETC2) { puts("FAIL: pack refused"); return 1; }
    double top = 0; int bad = 0; const uint8_t *raws[N];
    for (int round = 0; round < 2; ++round) for (uint32_t i = 0; i < N; ++i) {
        fill(b, 2 * i); const utx_entry *x = void_texture_cache_find(0x35545844u, SIDE, SIDE, 1, b, SIDE * 4);
        if (!x) { ++bad; continue; }
        raws[i] = void_texture_cache_raw(x); fill(b, 2 * i + 1); if (sum(void_texture_cache_data(x)) != sum(b)) ++bad;
        void_texture_cache_used(x->data_bytes); double r = pack_rss(); if (r > top) top = r;
    }
    void_texture_cache_used(1); for (int i = 0; i < 29; ++i) void_texture_cache_frame();
    double before = pack_rss(); void_texture_cache_frame(); double after = pack_rss();
    for (uint32_t i = 0; i < N; ++i) { fill(b, 2 * i); if (memcmp(raws[i], b, BYTES)) ++bad; }      /* pointers kept across the release (pack_raw) */
    printf("%s: highest %.1f MB, before the idle release %.1f, after %.1f, wrong levels %d, %llu releases in %.2f ms\n", argv[1], top, before, after, bad, (unsigned long long)pack_released.releases, pack_released.ns / 1e6);
    int ok = !bad && (keep ? top > 60 && after > 60 && !pack_released.releases : top < 40 && after < 1);
    puts(ok ? "PASS" : "FAIL"); return !ok;
}
