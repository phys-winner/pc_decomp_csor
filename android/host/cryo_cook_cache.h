/* Host-only derived-data cache. No guest pointers are stored on disk. */
#ifndef CRYO_COOK_CACHE_H
#define CRYO_COOK_CACHE_H
#include <stddef.h>
#include <stdint.h>
#define CRYO_COOK_ENTRY_MAX (64u << 20)
#define CRYO_COOK_CACHE_MAX (256u << 20)
typedef struct {
    uint32_t h[8];
    uint64_t bytes;
    unsigned used;
    unsigned char block[64];
} cryo_sha256;
void cryo_sha_init(cryo_sha256 *s);
void cryo_sha_update(cryo_sha256 *s, const void *p, size_t n);
void cryo_sha_final(cryo_sha256 *s, unsigned char out[32]);
typedef struct {
    unsigned char *data;
    uint32_t size, capacity, result;
    uint64_t cook_ns;
    int failed;
} cryo_cook_entry;
void cryo_cook_free(cryo_cook_entry *e);
int cryo_cook_record(cryo_cook_entry *e, const void *p, uint32_t n);
typedef int (*cryo_cook_write)(void *, const void *, uint32_t);
/* Validate the entire transcript before issuing any writes. */
int cryo_cook_replay(const cryo_cook_entry *e, cryo_cook_write write, void *ctx);
int cryo_cook_lookup(const char *dir, const unsigned char key[32], cryo_cook_entry *e);
int cryo_cook_store(const char *dir, const unsigned char key[32], const cryo_cook_entry *e);
void cryo_cook_prune(const char *dir, uint64_t limit);
void cryo_cook_cache_install(void);
void cryo_cook_cache_directory(const char *path);
void cryo_cook_cache_summary(const char *kind, unsigned sequence, const char *map);
#endif
