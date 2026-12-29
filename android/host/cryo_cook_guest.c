/* NxCooking 2.7.3 lifted x86 entrypoints, and Cryostasis' NxMemoryWriteBuffer.
 * Cache only this audited stream: every scalar store funnels through slot 12.
 * Keep each storeBuffer boundary, so replay also preserves growth/allocation order.
 * Unknown streams, PMaps, custom allocators and oversized inputs run unchanged.
 */
#include "host.h"
#include "cryo_cook_cache.h"
#include "cryo_loadstat.h"

/* The PC cook fixture does not link loadstat; keep instrumentation optional there. */
extern cryo_ls_counter cryo_ls_counters[CLS_COUNT] __attribute__((weak));
extern int cryo_ls_enabled __attribute__((weak));
extern int cryo_ls_cpu_enabled __attribute__((weak));
extern pthread_t cryo_ls_main_thread __attribute__((weak));
static cryo_ls_scope cook_scope_begin(void)
{
    if (!&cryo_ls_counters || !&cryo_ls_enabled || !&cryo_ls_cpu_enabled || !&cryo_ls_main_thread ||
        !__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED)) return (cryo_ls_scope){0};
    return cryo_ls_begin(CLS_COOK, 0);
}
static void cook_scope_finish(cryo_ls_scope *scope)
{
    if (scope->start) cryo_ls_finish(scope);
}
#include <errno.h>
#include <stdio.h>
#include <unistd.h>
#include <fenv.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#ifndef CRYO_COOK_BUILD_ID
#define CRYO_COOK_BUILD_ID "unversioned"
#endif
static const uint32_t cook_va[6] = {0x0E024880, 0x0E0244F0, 0x0E024A20,
                                    0x0E024970, 0x0E024860, 0x0E024D20};
static const uint32_t stream_methods[13] = {0x406848, 0x4049b7, 0x407635, 0x404b1f, 0x40a146,
                                            0x40bae1, 0x402284, 0x401ece, 0x4036d9, 0x402248,
                                            0x40224d, 0x401ea1, 0x405bb9};
/* NxCreatePhysicsSDK receives NULL at 0x5819C1. Foundation::getAllocator
 * (0x18156410) returns this core default allocator, passed to NxInitCooking
 * at all three game callsites. Its methods only malloc/realloc/free. */
static const uint32_t allocator_methods[6] = {0x18163110, 0x18156630, 0x181565f0,
                                              0x18156610, 0x18156640, 0x181630f0};
static void_fn cook_original[6], buffer_original;
static char cache_dir[1200];
static pthread_mutex_t disk_lock = PTHREAD_MUTEX_INITIALIZER;
static int untrusted;
typedef struct {
    uint64_t calls[3], vertices, triangles, input, hits, misses, bypass, bytes, saved_ns, verified,
        mismatch, store_fail;
} stats;
static stats counters;
#define ADD(F, N) __atomic_fetch_add(&counters.F, (uint64_t)(N), __ATOMIC_RELAXED)
typedef struct {
    uint32_t stream;
    cryo_cook_entry entry;
} recording;
static _Thread_local recording *capture;

static uint64_t now_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t))
        return 0;
    return (uint64_t)t.tv_sec * 1000000000ull + t.tv_nsec;
}
void cryo_cook_cache_directory(const char *path) {
    /* Called once, with Context.getCacheDir(), before the guest pthread starts. */
    cache_dir[0] = 0;
    if (!path || !*path)
        return;
    int n = snprintf(cache_dir, sizeof cache_dir, "%s/physx-cook-v1", path);
    if (n <= 0 || (size_t)n >= sizeof cache_dir || (mkdir(cache_dir, 0700) && errno != EEXIST)) {
        cache_dir[0] = 0;
        return;
    }
    struct stat st;
    if (lstat(cache_dir, &st) || !S_ISDIR(st.st_mode))
        cache_dir[0] = 0;
    else
        cryo_cook_prune(cache_dir, CRYO_COOK_CACHE_MAX);
}
static int mode(void) {
    const char *p = getenv("CRYO_COOK_CACHE");
    /* On by default: verify mode on the realme replayed every map on Vulkan and GLES, 9111
       entries, 0 mismatches. 0 = always cook, verify = cook and compare. */
    return !p || !*p || !strcmp(p, "1") ? 1 : !strcmp(p, "verify") ? 2 : 0;
}
static int read_guest(uint32_t p, uint32_t n) {
    return p && n <= 0xFFFFFFFFu - p && void_vm_readable(p, n);
}
static int known_allocator(uint32_t p) {
    return !p || (p == 0x182EB21C && read_guest(p, 4) && MEM32(p) == 0x182BB998 &&
                  read_guest(0x182BB998, sizeof allocator_methods) &&
                  !memcmp(GPTR(0x182BB998), allocator_methods, sizeof allocator_methods));
}
static void hash_u32(cryo_sha256 *s, uint32_t x) {
    cryo_sha_update(s, &x, sizeof x);
}
static int hash_array(cryo_sha256 *s, uint32_t ptr, uint32_t count, uint32_t stride, uint32_t width,
                      uint64_t *total) {
    hash_u32(s, ptr != 0);
    hash_u32(s, count);
    hash_u32(s, stride);
    hash_u32(s, width);
    if (!ptr || !count)
        return 1;
    uint64_t bytes = (uint64_t)(count - 1) * stride + width;
    if (stride < width || bytes > CRYO_COOK_ENTRY_MAX || *total > CRYO_COOK_ENTRY_MAX - bytes ||
        !read_guest(ptr, (uint32_t)bytes))
        return 0;
    cryo_sha_update(s, GPTR(ptr), (size_t)bytes);
    *total += bytes;
    return 1;
}
static int make_key(unsigned kind, uint32_t desc, unsigned char key[32], uint64_t *bytes) {
    uint32_t d[13] = {0};
    uint32_t size = kind == 0 ? 52 : kind == 1 ? 28 : 44;
    if (!read_guest(desc, size) || !read_guest(0x0E05B1B8, 12) || !read_guest(0x0E05B44C, 8))
        return 0;
    memcpy(d, GPTR(desc), size);
    uint32_t depth = MEM32(0x0E05B450);
    if (!MEM32(0x0E05B44C) || !depth || depth >= 32 || MEM32(0x0E05B1B8) > 2)
        return 0;
    uint32_t frame = 0x0E05B1B4 + 20 * depth;
    if (!read_guest(frame, 20) || !known_allocator(MEM32(frame + 12)) || MEM32(frame + 16))
        return 0;
    if (kind == 0 && d[11])
        return 0; /* NxPMap is an additional object graph. */
    if (d[0] < 3 || !d[4] || (kind == 2 && !d[5]))
        return 0;
    uint32_t triangles = d[5] ? d[1] : (kind == 0 ? d[0] / 3 : 0);
    if (kind == 0 && !d[5] && d[0] % 3)
        return 0;
    cryo_sha256 s;
    cryo_sha_init(&s);
    static const char identity[] =
#ifdef __arm__
        "cryo-cook-schema-1/x86-PhysX-2.7.3/armv7-le/"
#else
        "cryo-cook-schema-1/x86-PhysX-2.7.3/aarch64-le/"
#endif
        "885ea55efbbbe1cb5c09e9b8f427ac9edc6dcaa1bc3a76889e9a1abccbb47c15/" CRYO_COOK_BUILD_ID;
    if (!strcmp(CRYO_COOK_BUILD_ID, "unversioned"))
        return 0;
    cryo_sha_update(&s, identity, sizeof identity);
    hash_u32(&s, kind);
    cryo_sha_update(&s, GPTR(0x0E05B1B8), 12);
    hash_u32(&s, depth);
    hash_u32(&s, MEM32(frame + 12) != 0);
    hash_u32(&s, g_fpu_cw);
    hash_u32(&s, g_mxcsr);
    hash_u32(&s, (uint32_t)fegetround());
#ifdef __aarch64__
    uint64_t fpcr;
    __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
    cryo_sha_update(&s, &fpcr, sizeof fpcr);
#endif
    /* Preserve all scalar fields and pointer presence, remove only addresses. */
    uint32_t canonical[13];
    memcpy(canonical, d, sizeof d);
    canonical[4] = d[4] != 0;
    canonical[5] = d[5] != 0;
    if (kind == 0)
        canonical[8] = d[8] != 0;
    if (kind == 2) {
        canonical[9] = d[9] != 0;
        canonical[10] = d[10] != 0;
    }
    cryo_sha_update(&s, canonical, size);
    if (!hash_array(&s, d[4], d[0], d[2], 12, bytes) ||
        !hash_array(&s, d[5], triangles, d[3], d[6] & 2 ? 6 : 12, bytes))
        return 0;
    if (kind == 0 && !hash_array(&s, d[8], triangles, d[7], 2, bytes))
        return 0;
    if (kind == 2 && (!hash_array(&s, d[9], d[0], d[7], 4, bytes) ||
                      !hash_array(&s, d[10], d[0], d[8], 4, bytes)))
        return 0;
    cryo_sha_final(&s, key);
    ADD(vertices, d[0]);
    ADD(triangles, triangles);
    ADD(input, *bytes);
    return 1;
}
static int known_stream(uint32_t stream) {
    if (!read_guest(stream, 16) || MEM32(stream) != 0x688C28 || MEM32(stream + 4) != 0 ||
        !read_guest(0x688C28, 52))
        return 0;
    return !memcmp(GPTR(0x688C28), stream_methods, sizeof stream_methods);
}
static void buffer_hook(void) {
    recording *r = capture;
    int saved = errno;
    if (r && g_ecx == r->stream) {
        uint32_t p = ARG(0), n = ARG(1);
        if (n && !read_guest(p, n))
            r->entry.failed = 1;
        else
            cryo_cook_record(&r->entry, n ? GPTR(p) : NULL, n);
    }
    errno = saved;
    buffer_original();
}
typedef struct {
    uint32_t stream, scratch;
} replay_context;
static int replay_write(void *ctx, const void *p, uint32_t n) {
    replay_context *r = ctx;
    if (n)
        memcpy(GPTR(r->scratch), p, n);
    uint32_t args[2] = {r->scratch, n};
    return void_call_guest_this(0x405BB9, r->stream, 2, args) == r->stream;
}
static int transcript_matches_stream(const recording *r) {
    if (r->entry.failed || !read_guest(r->stream, 16))
        return 0;
    uint32_t length = MEM32(r->stream + 4), p = MEM32(r->stream + 12), used = 0;
    if (length && !read_guest(p, length))
        return 0;
    for (uint32_t i = 0; i < r->entry.size;) {
        uint32_t n;
        memcpy(&n, r->entry.data + i, 4);
        i += 4;
        if (n > length - used || (n && memcmp(GPTR(p + used), r->entry.data + i, n)))
            return 0;
        i += n;
        used += n;
    }
    return used == length;
}
static void cook_hook(unsigned index) {
    cryo_ls_scope loadstat __attribute__((cleanup(cook_scope_finish))) = cook_scope_begin();
    int saved = errno, m = mode();
    unsigned kind = index % 3;
    uint32_t stream = ARG(1);
    ADD(calls[kind], 1);
    unsigned char key[32];
    uint64_t bytes = 0, start = now_ns();
    if (!m || !cache_dir[0] || capture || __atomic_load_n(&untrusted, __ATOMIC_RELAXED) ||
        !known_stream(stream) || !make_key(kind, ARG(0), key, &bytes)) {
        ADD(bypass, 1);
        errno = saved;
        cook_original[index]();
        return;
    }
    cryo_cook_entry cached = {0};
    pthread_mutex_lock(&disk_lock);
    int hit = cryo_cook_lookup(cache_dir, key, &cached);
    pthread_mutex_unlock(&disk_lock);
    if (hit && m == 1) {
        /* Reserve before the first write: an allocation failure can still fall back. */
        uint32_t scratch = void_galloc(cached.size ? cached.size : 1);
        if (scratch) {
            replay_context ctx = {stream, scratch};
            int ok = cryo_cook_replay(&cached, replay_write, &ctx);
            void_gfree(scratch);
            /* Known buffer always returns this. Never cook again after partial writes. */
            if (!ok)
                void_fatal("[cook-cache] memory stream replay violated audited ABI");
            g_eax = (g_eax & 0xFFFFFF00u) | (cached.result & 255);
            g_esp += index >= 3 ? 12 : 4;
            uint64_t elapsed = now_ns() - start;
            ADD(hits, 1);
            ADD(bytes, MEM32(stream + 4));
            ADD(saved_ns, cached.cook_ns > elapsed ? cached.cook_ns - elapsed : 0);
            cryo_cook_free(&cached);
            errno = saved;
            return;
        }
    }
    if (!hit)
        ADD(misses, 1);
    recording r = {.stream = stream};
    capture = &r;
    uint64_t cook_start = now_ns();
    errno = saved;
    cook_original[index]();
    uint32_t result = g_eax;
    int cook_errno = errno;
    r.entry.cook_ns = now_ns() - cook_start;
    r.entry.result = result & 255;
    capture = NULL;
    int valid = transcript_matches_stream(&r);
    if (hit && m == 2) {
        int equal = valid && cached.result == r.entry.result && cached.size == r.entry.size &&
                    (!cached.size || !memcmp(cached.data, r.entry.data, cached.size));
        ADD(verified, 1);
        if (!equal) {
            ADD(mismatch, 1);
            __atomic_store_n(&untrusted, 1, __ATOMIC_RELAXED);
            void_log("[cook-cache] MISMATCH kind=%u cached_bytes=%u cooked_bytes=%u; hits disabled "
                     "for process",
                     kind, cached.size, r.entry.size);
            /* Remove this derived entry, never leave a known mismatch reusable. */
            char path[2048], hex[65];
            for (unsigned i = 0; i < 32; ++i)
                snprintf(hex + 2 * i, 3, "%02x", key[i]);
            snprintf(path, sizeof path, "%s/%s.nxc", cache_dir, hex);
            pthread_mutex_lock(&disk_lock);
            unlink(path);
            pthread_mutex_unlock(&disk_lock);
        }
    } else if (!hit && valid && r.entry.result == 1) {
        pthread_mutex_lock(&disk_lock);
        int ok = cryo_cook_store(cache_dir, key, &r.entry);
        pthread_mutex_unlock(&disk_lock);
        if (!ok)
            ADD(store_fail, 1);
    }
    ADD(bytes, MEM32(stream + 4));
    cryo_cook_free(&cached);
    cryo_cook_free(&r.entry);
    g_eax = result;
    errno = cook_errno;
}
static void tri(void) {
    cook_hook(0);
}
static void convex(void) {
    cook_hook(1);
}
static void cloth(void) {
    cook_hook(2);
}
static void tri_interface(void) {
    cook_hook(3);
}
static void convex_interface(void) {
    cook_hook(4);
}
static void cloth_interface(void) {
    cook_hook(5);
}
void cryo_cook_cache_install(void) {
    static int installed;
    if (installed)
        return;
    void_fn hooks[6] = {tri, convex, cloth, tri_interface, convex_interface, cloth_interface};
    for (unsigned i = 0; i < 6; ++i)
        if (!(cook_original[i] = void_dispatch_find(cook_va[i])))
            return;
    buffer_original = void_dispatch_find(0x405BB9);
    if (!buffer_original)
        return;
    for (unsigned i = 0; i < 6; ++i)
        void_dispatch_add(cook_va[i], hooks[i]);
    void_dispatch_add(0x405BB9, buffer_hook);
    installed = 1;
}
void cryo_cook_cache_summary(const char *kind, unsigned sequence, const char *map) {
    stats s;
#define TAKE(F) s.F = __atomic_exchange_n(&counters.F, 0, __ATOMIC_RELAXED)
    for (unsigned i = 0; i < 3; ++i) {
        TAKE(calls[i]);
    }
    TAKE(vertices);
    TAKE(triangles);
    TAKE(input);
    TAKE(hits);
    TAKE(misses);
    TAKE(bypass);
    TAKE(bytes);
    TAKE(saved_ns);
    TAKE(verified);
    TAKE(mismatch);
    TAKE(store_fail);
#undef TAKE
    void_log(
        "[cook-cache] %s n=%u map=%s mode=%d hits=%llu misses=%llu bytes=%llu saved_ms_est=%.2f "
        "tri=%llu convex=%llu cloth=%llu vertices=%llu triangles=%llu input_bytes=%llu bypass=%llu "
        "verified=%llu mismatches=%llu store_fail=%llu",
        kind, sequence, map, mode(), (unsigned long long)s.hits, (unsigned long long)s.misses,
        (unsigned long long)s.bytes, s.saved_ns / 1e6, (unsigned long long)s.calls[0],
        (unsigned long long)s.calls[1], (unsigned long long)s.calls[2],
        (unsigned long long)s.vertices, (unsigned long long)s.triangles,
        (unsigned long long)s.input, (unsigned long long)s.bypass, (unsigned long long)s.verified,
        (unsigned long long)s.mismatch, (unsigned long long)s.store_fail);
}
