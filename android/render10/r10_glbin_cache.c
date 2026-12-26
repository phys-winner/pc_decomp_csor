#define _GNU_SOURCE
#include "r10_glbin_cache.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
static int cache_sync(int fd) { return _commit(fd); }
static int cache_replace(const char *from, const char *to)
{
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
}
#else
#include <unistd.h>
static int cache_sync(int fd) { return fsync(fd); }
static int cache_replace(const char *from, const char *to) { return rename(from, to); }
#endif

#define GLBIN_LIMIT 4096u
#define GLBIN_FILE_LIMIT (32u << 20)
#define GLBIN_TOTAL_LIMIT (64u << 20)
#define GLBIN_MAGIC "R10GLB01"
#define GLBIN_VERSION 1u

typedef struct glbin_header {
    char magic[8];
    uint32_t version, count;
    uint64_t driver;
} glbin_header;
typedef struct glbin_record_header {
    uint64_t key;
    uint32_t format, size;
} glbin_record_header;
typedef struct glbin_entry {
    uint64_t key;
    uint32_t format, size, refs;
    uint8_t *bytes;
    int live;
} glbin_entry;

struct r10_glbin_cache {
    pthread_mutex_t lock;
    char *path;
    uint64_t driver, bytes, generation;
    uint32_t count, entries_allocated;
    int enabled, dirty;
    glbin_entry *entries[GLBIN_LIMIT];
};

_Static_assert(sizeof(glbin_header) == 24, "binary cache header layout");
_Static_assert(sizeof(glbin_record_header) == 16, "binary cache record layout");

static void free_entry(glbin_entry *entry)
{
    if (!entry) return;
    free(entry->bytes);
    free(entry);
}

r10_glbin_cache *r10_glbin_cache_create(const char *path, uint64_t driver, int enabled)
{
    r10_glbin_cache *cache = calloc(1, sizeof *cache);
    if (!cache) return NULL;
    if (pthread_mutex_init(&cache->lock, NULL)) { free(cache); return NULL; }
    cache->path = path ? strdup(path) : NULL;
    if (path && !cache->path) { pthread_mutex_destroy(&cache->lock); free(cache); return NULL; }
    cache->driver = driver;
    cache->enabled = enabled != 0;
    return cache;
}

void r10_glbin_cache_destroy(r10_glbin_cache *cache)
{
    if (!cache) return;
    for (uint32_t i = 0; i < cache->entries_allocated; ++i) free_entry(cache->entries[i]);
    free(cache->path);
    pthread_mutex_destroy(&cache->lock);
    free(cache);
}

static int find_index(r10_glbin_cache *cache, uint64_t key)
{
    for (uint32_t i = 0; i < cache->entries_allocated; ++i) {
        glbin_entry *entry = cache->entries[i];
        if (entry && entry->live && entry->key == key) return (int)i;
    }
    return -1;
}

static int insert_owned(r10_glbin_cache *cache, uint64_t key, uint32_t format, uint8_t *bytes, uint32_t size)
{
    pthread_mutex_lock(&cache->lock);
    int old = find_index(cache, key);
    if (old >= 0) { pthread_mutex_unlock(&cache->lock); free(bytes); return 0; }
    uint32_t slot = 0;
    while (slot < cache->entries_allocated && cache->entries[slot]) ++slot;
    if (!cache->enabled || !size || size > GLBIN_FILE_LIMIT || cache->count >= GLBIN_LIMIT ||
        slot >= GLBIN_LIMIT || cache->bytes + size > GLBIN_TOTAL_LIMIT) {
        pthread_mutex_unlock(&cache->lock); free(bytes); return 0;
    }
    glbin_entry *entry = calloc(1, sizeof *entry);
    if (!entry) { pthread_mutex_unlock(&cache->lock); free(bytes); return -1; }
    entry->key = key; entry->format = format; entry->size = size; entry->bytes = bytes; entry->live = 1;
    if (slot == cache->entries_allocated) ++cache->entries_allocated;
    cache->entries[slot] = entry;
    ++cache->count; cache->bytes += size; cache->dirty = 1; ++cache->generation;
    pthread_mutex_unlock(&cache->lock);
    return 1;
}

int r10_glbin_cache_insert(r10_glbin_cache *cache, uint64_t key, uint32_t format, const void *bytes, uint32_t size)
{
    if (!cache || !bytes || !size || size > GLBIN_FILE_LIMIT) return 0;
    uint8_t *copy = malloc(size);
    if (!copy) return -1;
    memcpy(copy, bytes, size);
    return insert_owned(cache, key, format, copy, size);
}

int r10_glbin_cache_load(r10_glbin_cache *cache)
{
    if (!cache || !cache->enabled || !cache->path) return 0;
    FILE *file = fopen(cache->path, "rb");
    if (!file) return 0;
    if (fseek(file, 0, SEEK_END)) { fclose(file); return -1; }
    long file_size = ftell(file);
    if (file_size < (long)sizeof(glbin_header) || file_size > (long)(GLBIN_TOTAL_LIMIT + GLBIN_LIMIT * sizeof(glbin_record_header) + sizeof(glbin_header)) ||
        fseek(file, 0, SEEK_SET)) { fclose(file); return -1; }
    glbin_header header;
    if (fread(&header, sizeof header, 1, file) != 1 || memcmp(header.magic, GLBIN_MAGIC, 8) ||
        header.version != GLBIN_VERSION || header.driver != cache->driver || header.count > GLBIN_LIMIT) {
        fclose(file); return -1;
    }
    int loaded = 0, ok = 1;
    for (uint32_t i = 0; i < header.count; ++i) {
        glbin_record_header record;
        if (fread(&record, sizeof record, 1, file) != 1 || !record.size || record.size > GLBIN_FILE_LIMIT) { ok = 0; break; }
        long pos = ftell(file);
        if (pos < 0 || pos + record.size > file_size) { ok = 0; break; }
        uint8_t *bytes = malloc(record.size);
        if (!bytes || fread(bytes, 1, record.size, file) != record.size) { free(bytes); ok = 0; break; }
        int inserted = insert_owned(cache, record.key, record.format, bytes, record.size);
        if (inserted < 0) { ok = 0; break; }
        loaded += inserted;
    }
    if (ok && ftell(file) != file_size) ok = 0;
    fclose(file);
    if (!ok) {
        pthread_mutex_lock(&cache->lock);
        for (uint32_t i = 0; i < cache->entries_allocated; ++i) free_entry(cache->entries[i]);
        memset(cache->entries, 0, sizeof cache->entries);
        cache->entries_allocated = cache->count = 0; cache->bytes = 0; cache->dirty = 0; ++cache->generation;
        pthread_mutex_unlock(&cache->lock);
        return -1;
    }
    pthread_mutex_lock(&cache->lock); cache->dirty = 0; pthread_mutex_unlock(&cache->lock);
    return loaded;
}

int r10_glbin_cache_contains(r10_glbin_cache *cache, uint64_t key)
{
    if (!cache) return 0;
    pthread_mutex_lock(&cache->lock);
    int found = find_index(cache, key) >= 0;
    pthread_mutex_unlock(&cache->lock);
    return found;
}

int r10_glbin_cache_acquire(r10_glbin_cache *cache, uint64_t key, r10_glbin_ref *out)
{
    if (!cache || !out) return 0;
    memset(out, 0, sizeof *out);
    pthread_mutex_lock(&cache->lock);
    int index = find_index(cache, key);
    if (index >= 0) {
        glbin_entry *entry = cache->entries[index];
        ++entry->refs;
        out->bytes = entry->bytes; out->size = entry->size; out->format = entry->format; out->entry = entry;
    }
    pthread_mutex_unlock(&cache->lock);
    return index >= 0;
}

void r10_glbin_cache_release(r10_glbin_cache *cache, r10_glbin_ref *ref)
{
    if (!cache || !ref || !ref->entry) return;
    pthread_mutex_lock(&cache->lock);
    glbin_entry *entry = ref->entry;
    if (entry->refs) --entry->refs;
    int free_it = !entry->live && !entry->refs;
    if (free_it) {
        for (uint32_t i = 0; i < cache->entries_allocated; ++i) if (cache->entries[i] == entry) {
            cache->entries[i] = NULL; break;
        }
    }
    pthread_mutex_unlock(&cache->lock);
    if (free_it) free_entry(entry);
    memset(ref, 0, sizeof *ref);
}

void r10_glbin_cache_remove(r10_glbin_cache *cache, uint64_t key)
{
    if (!cache) return;
    glbin_entry *free_it = NULL;
    pthread_mutex_lock(&cache->lock);
    int index = find_index(cache, key);
    if (index >= 0) {
        glbin_entry *entry = cache->entries[index];
        entry->live = 0; --cache->count; cache->bytes -= entry->size; cache->dirty = 1; ++cache->generation;
        if (!entry->refs) { cache->entries[index] = NULL; free_it = entry; }
    }
    pthread_mutex_unlock(&cache->lock);
    free_entry(free_it);
}

int r10_glbin_cache_save_if_dirty(r10_glbin_cache *cache)
{
    if (!cache || !cache->enabled || !cache->path) return 0;
    pthread_mutex_lock(&cache->lock);
    if (!cache->dirty) { pthread_mutex_unlock(&cache->lock); return 0; }
    uint32_t count = cache->count, refs = 0;
    uint64_t generation = cache->generation;
    glbin_entry **snapshot = count ? calloc(count, sizeof *snapshot) : NULL;
    if (count && !snapshot) { pthread_mutex_unlock(&cache->lock); return -1; }
    for (uint32_t i = 0; i < cache->entries_allocated; ++i) {
        glbin_entry *entry = cache->entries[i];
        if (!entry || !entry->live) continue;
        ++entry->refs; snapshot[refs++] = entry;
    }
    pthread_mutex_unlock(&cache->lock);

    size_t path_len = strlen(cache->path);
    char *tmp = malloc(path_len + 5);
    int ok = tmp != NULL;
    if (ok) { memcpy(tmp, cache->path, path_len); memcpy(tmp + path_len, ".tmp", 5); }
    FILE *file = ok ? fopen(tmp, "wb") : NULL;
    if (!file) ok = 0;
    glbin_header header = { GLBIN_MAGIC, GLBIN_VERSION, refs, cache->driver };
    if (ok && fwrite(&header, sizeof header, 1, file) != 1) ok = 0;
    for (uint32_t i = 0; ok && i < refs; ++i) {
        glbin_entry *entry = snapshot[i];
        glbin_record_header record = { entry->key, entry->format, entry->size };
        if (fwrite(&record, sizeof record, 1, file) != 1 || fwrite(entry->bytes, 1, entry->size, file) != entry->size) ok = 0;
    }
    if (ok && fflush(file)) ok = 0;
    if (ok && cache_sync(fileno(file))) ok = 0;
    if (file && fclose(file)) ok = 0;
    if (ok && cache_replace(tmp, cache->path)) ok = 0;
    if (!ok && tmp) unlink(tmp);
    free(tmp);

    pthread_mutex_lock(&cache->lock);
    if (ok && cache->generation == generation) cache->dirty = 0;
    pthread_mutex_unlock(&cache->lock);
    for (uint32_t i = 0; i < refs; ++i) {
        glbin_entry *entry = snapshot[i];
        pthread_mutex_lock(&cache->lock);
        if (entry->refs) --entry->refs;
        int free_it = !entry->live && !entry->refs;
        if (free_it) for (uint32_t j = 0; j < cache->entries_allocated; ++j) if (cache->entries[j] == entry) { cache->entries[j] = NULL; break; }
        pthread_mutex_unlock(&cache->lock);
        if (free_it) free_entry(entry);
    }
    free(snapshot);
    return ok ? (int)refs : -1;
}

uint32_t r10_glbin_cache_count(r10_glbin_cache *cache)
{
    if (!cache) return 0;
    pthread_mutex_lock(&cache->lock); uint32_t count = cache->count; pthread_mutex_unlock(&cache->lock); return count;
}

uint64_t r10_glbin_cache_bytes(r10_glbin_cache *cache)
{
    if (!cache) return 0;
    pthread_mutex_lock(&cache->lock); uint64_t bytes = cache->bytes; pthread_mutex_unlock(&cache->lock); return bytes;
}

int r10_glbin_cache_dirty(r10_glbin_cache *cache)
{
    if (!cache) return 0;
    pthread_mutex_lock(&cache->lock); int dirty = cache->dirty; pthread_mutex_unlock(&cache->lock); return dirty;
}
