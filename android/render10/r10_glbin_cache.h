#ifndef R10_GLBIN_CACHE_H
#define R10_GLBIN_CACHE_H
#include <stddef.h>
#include <stdint.h>

typedef struct r10_glbin_cache r10_glbin_cache;
typedef struct r10_glbin_ref {
    const uint8_t *bytes;
    uint32_t format, size;
    void *entry;
} r10_glbin_ref;

r10_glbin_cache *r10_glbin_cache_create(const char *path, uint64_t driver, int enabled);
void r10_glbin_cache_destroy(r10_glbin_cache *cache);
int r10_glbin_cache_load(r10_glbin_cache *cache);
int r10_glbin_cache_contains(r10_glbin_cache *cache, uint64_t key);
int r10_glbin_cache_acquire(r10_glbin_cache *cache, uint64_t key, r10_glbin_ref *out);
void r10_glbin_cache_release(r10_glbin_cache *cache, r10_glbin_ref *ref);
int r10_glbin_cache_insert(r10_glbin_cache *cache, uint64_t key, uint32_t format, const void *bytes, uint32_t size);
void r10_glbin_cache_remove(r10_glbin_cache *cache, uint64_t key);
int r10_glbin_cache_save_if_dirty(r10_glbin_cache *cache);
uint32_t r10_glbin_cache_count(r10_glbin_cache *cache);
uint64_t r10_glbin_cache_bytes(r10_glbin_cache *cache);
int r10_glbin_cache_dirty(r10_glbin_cache *cache);
#endif
