/* Read-only UTX3 converted DXT levels for the D3D10 renderer. */
#include "../texconv/ut3tx.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

const char *void_root_dir(void);
void void_log(const char *, ...);

static tvtx_header pack_header;
static const utx_entry *pack_index;
static const uint8_t *pack_map;
static size_t pack_size;
static int pack_family;
static int pack_tried;
static tvtx_crc_tables crc_tables;

static int64_t pack_millis(struct timespec start)
{
    struct timespec end;
    clock_gettime(CLOCK_MONOTONIC, &end);
    return (int64_t)(end.tv_sec - start.tv_sec) * 1000 + (end.tv_nsec - start.tv_nsec) / 1000000;
}

static int read_pack(void)
{
    if (pack_tried) return pack_family;
    struct timespec started;
    clock_gettime(CLOCK_MONOTONIC, &started);
    pack_tried = 1;
    const char *root = getenv("PORT_TEXTURE_CACHE_ROOT");
    if (!root || !*root) root = void_root_dir();
    if (!root || !*root) { void_log("[texture-cache] open+index %lld ms entries=0 family=0", (long long)pack_millis(started)); return 0; }
    char path[2048];
    int n = snprintf(path, sizeof path, "%s/Data/port-textures.tvt", root);
    if (n < 0 || (size_t)n >= sizeof path) { void_log("[texture-cache] open+index %lld ms entries=0 family=0", (long long)pack_millis(started)); return 0; }
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { void_log("[texture-cache] open+index %lld ms entries=0 family=0", (long long)pack_millis(started)); return 0; }
    struct stat st;
    if (fstat(fd, &st) || st.st_size < (off_t)sizeof pack_header || (uint64_t)st.st_size > SIZE_MAX) {
        close(fd); void_log("[texture-cache] open+index %lld ms entries=0 family=0", (long long)pack_millis(started)); return 0;
    }
    pack_size = (size_t)st.st_size;
    pack_map = (const uint8_t *)mmap(NULL, pack_size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (pack_map == MAP_FAILED) { pack_map = NULL; pack_size = 0; void_log("[texture-cache] open+index %lld ms entries=0 family=0", (long long)pack_millis(started)); return 0; }
    memcpy(&pack_header, pack_map, sizeof pack_header);
    if (pack_header.magic != TVTX_MAGIC || pack_header.version != TVTX_VERSION ||
        (pack_header.family != TVTX_ETC2 && pack_header.family != TVTX_ASTC) ||
        pack_header.index_offset < sizeof pack_header || pack_header.index_offset > pack_size ||
        pack_header.count > (pack_size - pack_header.index_offset) / sizeof(utx_entry)) goto invalid;
    pack_index = (const utx_entry *)(const void *)(pack_map + pack_header.index_offset);
    for (uint32_t i = 0; i < pack_header.count; ++i) {
        const utx_entry *e = pack_index + i;
        if ((i && pack_index[i - 1].key >= e->key) || !e->width || !e->height || e->levels != 1 ||
            (e->dxt != '1' && e->dxt != '3' && e->dxt != '5') || e->reserved ||
            (e->gl_format != TVTX_GL_ETC2_RGB8 && e->gl_format != TVTX_GL_ETC2_RGBA8 && e->gl_format != TVTX_GL_ASTC_4x4))
            goto invalid;
        uint64_t blocks = (uint64_t)((e->width + 3) / 4) * ((e->height + 3) / 4);
        uint64_t raw_bytes = blocks * (e->dxt == '1' ? 8u : 16u);
        uint64_t data_bytes = blocks * (e->gl_format == TVTX_GL_ETC2_RGB8 ? 8u : 16u);
        if (e->raw_bytes != raw_bytes || e->data_bytes != data_bytes || e->raw_offset < sizeof pack_header ||
            e->raw_offset > pack_header.index_offset || e->raw_bytes > pack_header.index_offset - e->raw_offset ||
            e->data_offset != e->raw_offset + e->raw_bytes || e->data_offset > pack_header.index_offset ||
            e->data_bytes > pack_header.index_offset - e->data_offset) goto invalid;
    }
    pack_family = (int)pack_header.family;
    void_log("[texture-cache] open+index %lld ms entries=%u family=%u", (long long)pack_millis(started), pack_header.count, pack_family);
    return pack_family;
invalid:
    munmap((void *)pack_map, pack_size); pack_map = NULL; pack_index = NULL; pack_size = 0;
    void_log("[texture-cache] open+index %lld ms entries=0 family=0", (long long)pack_millis(started));
    return 0;
}

int void_texture_cache_family(void) { return read_pack(); }

/* The pack is one mapping of the whole file. Every page a level was read from stayed resident in the process although the
 * level had long been copied to the GPU: 94 MB after the first map, 585 MB after five different ones (g186, Pixel 10).
 * The readers report the bytes they are done with. After PACK_RELEASE_BYTES, and once no level was read for
 * PACK_IDLE_FRAMES frames, the level data leaves the process; the index stays. The mapping itself stays valid: a later read
 * (r10_pack.c keeps pointers to the original blocks) faults the same bytes in again, from the page cache when the system
 * had no other use for that memory. CRYO_TEXPACK_RELEASE=0 keeps the pages. */
#define PACK_RELEASE_BYTES (16u << 20)
#define PACK_IDLE_FRAMES 30u
static uint64_t pack_unreleased;
static unsigned pack_idle_frames;
static struct { uint64_t bytes, releases, ns, failed; } pack_released;

static void pack_release_pages(void)
{
    uint64_t bytes = __atomic_exchange_n(&pack_unreleased, 0, __ATOMIC_ACQ_REL);
    size_t data = pack_map ? (size_t)pack_header.index_offset & ~(size_t)(sysconf(_SC_PAGESIZE) - 1) : 0;
    if (!bytes || !data) return;
    struct timespec from, to;
    clock_gettime(CLOCK_MONOTONIC, &from);
    if (madvise((void *)pack_map, data, MADV_DONTNEED)) { if (!pack_released.failed++) void_log("[texture-cache] pages are not released: %s", strerror(errno)); return; }
    clock_gettime(CLOCK_MONOTONIC, &to);
    pack_released.bytes += bytes; ++pack_released.releases;
    pack_released.ns += (uint64_t)((int64_t)(to.tv_sec - from.tv_sec) * 1000000000 + (to.tv_nsec - from.tv_nsec));
}

void void_texture_cache_used(uint64_t bytes)
{
    static int on = -1;
    if (on < 0) { const char *v = getenv("CRYO_TEXPACK_RELEASE"); on = !(v && v[0] == '0' && !v[1]); if (!on) void_log("[texture-cache] pages of read levels are kept (CRYO_TEXPACK_RELEASE=0)"); }
    if (!on || !bytes) return;
    __atomic_store_n(&pack_idle_frames, 0, __ATOMIC_RELAXED);
    if (__atomic_add_fetch(&pack_unreleased, bytes, __ATOMIC_ACQ_REL) >= PACK_RELEASE_BYTES) pack_release_pages();
}

/* Once per presented frame. */
void void_texture_cache_frame(void)
{
    if (!__atomic_load_n(&pack_unreleased, __ATOMIC_RELAXED) || __atomic_add_fetch(&pack_idle_frames, 1, __ATOMIC_RELAXED) < PACK_IDLE_FRAMES) return;
    pack_release_pages();
    static uint64_t logged;
    if (pack_released.bytes - logged < PACK_RELEASE_BYTES) return;
    logged = pack_released.bytes;
    void_log("[texture-cache] %.1f MB of read levels released so far, %llu times, %.2f ms", pack_released.bytes / 1048576.0, (unsigned long long)pack_released.releases, pack_released.ns / 1e6);
}

const utx_entry *void_texture_cache_find(uint32_t format, uint32_t w, uint32_t h, uint32_t levels,
                                         const uint8_t *data, uint32_t pitch)
{
    if (!data || levels != 1 || !read_pack()) return NULL;
    uint32_t block = format == 0x31545844u ? 8u : 16u;
    uint32_t row = ((w + 3) / 4) * block, rows = (h + 3) / 4;
    size_t bytes = (size_t)row * rows;
    const uint8_t *tight = data;
    uint8_t *copy = NULL;
    if (rows > 1 && pitch != row) {
        if (pitch < row) return NULL;
        copy = (uint8_t *)malloc(bytes);
        if (!copy) return NULL;
        for (uint32_t y = 0; y < rows; ++y) memcpy(copy + (size_t)y * row, data + (size_t)y * pitch, row);
        tight = copy;
    }
    uint64_t key = utx_key(&crc_tables, format, w, h, tight, bytes);
    const utx_entry *e = utx_find(pack_index, pack_header.count, key);
    free(copy);
    if (!e || e->dxt != (uint16_t)(format >> 24) || e->width != w || e->height != h || e->raw_bytes != bytes) return NULL;
    return e;
}

const uint8_t *void_texture_cache_raw(const utx_entry *e)
{
    return e && pack_map && e->raw_offset <= pack_size && e->raw_bytes <= pack_size - e->raw_offset ? pack_map + e->raw_offset : NULL;
}
const uint8_t *void_texture_cache_data(const utx_entry *e)
{
    return e && pack_map && e->data_offset <= pack_size && e->data_bytes <= pack_size - e->data_offset ? pack_map + e->data_offset : NULL;
}
