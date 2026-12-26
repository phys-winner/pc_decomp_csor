#define _GNU_SOURCE
#include "cryo_cook_cache.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>

static uint32_t rotr(uint32_t x, unsigned n) {
    return x >> n | x << (32 - n);
}
static void sha_block(cryo_sha256 *s, const unsigned char *p) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
        0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
        0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
        0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
        0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
        0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
        0xc67178f2};
    uint32_t w[64];
    for (unsigned i = 0; i < 16; ++i)
        w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 |
               (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (unsigned i = 16; i < 64; ++i) {
        uint32_t a = w[i - 15], b = w[i - 2];
        w[i] = w[i - 16] + (rotr(a, 7) ^ rotr(a, 18) ^ (a >> 3)) + w[i - 7] +
               (rotr(b, 17) ^ rotr(b, 19) ^ (b >> 10));
    }
    uint32_t a = s->h[0], b = s->h[1], c = s->h[2], d = s->h[3], e = s->h[4], f = s->h[5],
             g = s->h[6], h = s->h[7];
    for (unsigned i = 0; i < 64; ++i) {
        uint32_t t =
            h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + k[i] + w[i];
        uint32_t u = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g;
        g = f;
        f = e;
        e = d + t;
        d = c;
        c = b;
        b = a;
        a = t + u;
    }
    s->h[0] += a;
    s->h[1] += b;
    s->h[2] += c;
    s->h[3] += d;
    s->h[4] += e;
    s->h[5] += f;
    s->h[6] += g;
    s->h[7] += h;
}
void cryo_sha_init(cryo_sha256 *s) {
    *s = (cryo_sha256){.h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c,
                             0x1f83d9ab, 0x5be0cd19}};
}
void cryo_sha_update(cryo_sha256 *s, const void *data, size_t n) {
    const unsigned char *p = data;
    s->bytes += n;
    while (n) {
        size_t k = 64 - s->used;
        if (k > n)
            k = n;
        memcpy(s->block + s->used, p, k);
        s->used += (unsigned)k;
        p += k;
        n -= k;
        if (s->used == 64) {
            sha_block(s, s->block);
            s->used = 0;
        }
    }
}
void cryo_sha_final(cryo_sha256 *s, unsigned char out[32]) {
    uint64_t bits = s->bytes * 8;
    unsigned char tail[72] = {0x80};
    unsigned n = s->used < 56 ? 56 - s->used : 120 - s->used;
    for (unsigned i = 0; i < 8; ++i)
        tail[n + i] = (unsigned char)(bits >> (56 - 8 * i));
    cryo_sha_update(s, tail, n + 8);
    for (unsigned i = 0; i < 32; ++i)
        out[i] = (unsigned char)(s->h[i / 4] >> (24 - 8 * (i % 4)));
}
static void put32(unsigned char *p, uint32_t x) {
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (unsigned char)(x >> (8 * i));
}
static uint32_t get32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
void cryo_cook_free(cryo_cook_entry *e) {
    free(e->data);
    memset(e, 0, sizeof *e);
}
int cryo_cook_record(cryo_cook_entry *e, const void *p, uint32_t n) {
    if (e->failed)
        return 0;
    if (n > CRYO_COOK_ENTRY_MAX - 4 || e->size > CRYO_COOK_ENTRY_MAX - 4 - n) {
        e->failed = 1;
        return 0;
    }
    uint32_t need = e->size + 4 + n;
    if (need > e->capacity) {
        uint32_t cap = e->capacity ? e->capacity : 4096;
        while (cap < need)
            cap = cap > CRYO_COOK_ENTRY_MAX / 2 ? CRYO_COOK_ENTRY_MAX : cap * 2;
        void *q = realloc(e->data, cap);
        if (!q) {
            e->failed = 1;
            return 0;
        }
        e->data = q;
        e->capacity = cap;
    }
    put32(e->data + e->size, n);
    if (n)
        memcpy(e->data + e->size + 4, p, n);
    e->size = need;
    return 1;
}
int cryo_cook_replay(const cryo_cook_entry *e, cryo_cook_write write, void *ctx) {
    if (e->failed || e->size > CRYO_COOK_ENTRY_MAX || (e->size && !e->data))
        return 0;
    for (uint32_t i = 0; i < e->size;) {
        if (e->size - i < 4)
            return 0;
        uint32_t n = get32(e->data + i);
        i += 4;
        if (n > e->size - i)
            return 0;
        i += n;
    }
    if (write)
        for (uint32_t i = 0; i < e->size;) {
            uint32_t n = get32(e->data + i);
            i += 4;
            if (!write(ctx, e->data + i, n))
                return 0;
            i += n;
        }
    return 1;
}
static int entry_path(char *out, size_t cap, const char *dir, const unsigned char key[32]) {
    char hex[65];
    for (unsigned i = 0; i < 32; ++i)
        snprintf(hex + 2 * i, 3, "%02x", key[i]);
    int n = snprintf(out, cap, "%s/%s.nxc", dir, hex);
    return n > 0 && (size_t)n < cap;
}
/* Disk layout: magic[8], key[32], result:u32, cook_ns:u64, size:u32,
 * SHA256(header[0:56] + transcript)[32], then (length:u32, bytes)*.
 * Explicit little endian; no native structure padding or addresses. */
static void checksum(const unsigned char *header, const cryo_cook_entry *e, unsigned char out[32]) {
    cryo_sha256 s;
    cryo_sha_init(&s);
    cryo_sha_update(&s, header, 56);
    cryo_sha_update(&s, e->data, e->size);
    cryo_sha_final(&s, out);
}
int cryo_cook_lookup(const char *dir, const unsigned char key[32], cryo_cook_entry *out) {
    char path[2048];
    if (!dir || !entry_path(path, sizeof path, dir, key))
        return 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return 0;
    FILE *f = fdopen(fd, "rb");
    if (!f) {
        close(fd);
        return 0;
    }
    unsigned char h[88], sum[32];
    struct stat st;
    cryo_cook_entry e = {0};
    int ok = 0;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || fread(h, 1, sizeof h, f) != sizeof h ||
        memcmp(h, "CRYONXC1", 8) || memcmp(h + 8, key, 32))
        goto done;
    e.result = get32(h + 40);
    e.cook_ns = (uint64_t)get32(h + 44) | (uint64_t)get32(h + 48) << 32;
    e.size = get32(h + 52);
    if (e.size > CRYO_COOK_ENTRY_MAX || st.st_size != (off_t)(sizeof h + e.size) || e.result > 1)
        goto done;
    e.data = malloc(e.size ? e.size : 1);
    if (!e.data || fread(e.data, 1, e.size, f) != e.size)
        goto done;
    checksum(h, &e, sum);
    if (memcmp(sum, h + 56, 32) || !cryo_cook_replay(&e, NULL, NULL))
        goto done;
    *out = e;
    memset(&e, 0, sizeof e);
    ok = 1;
    /* mtime is the LRU timestamp; lookup never trusts it as data. */
    futimens(fd, NULL);
done:
    cryo_cook_free(&e);
    fclose(f);
    return ok;
}
typedef struct {
    char name[69];
    uint64_t size;
    struct timespec time;
} victim;
static int oldest(const void *a, const void *b) {
    const victim *x = a, *y = b;
    if (x->time.tv_sec != y->time.tv_sec)
        return x->time.tv_sec < y->time.tv_sec ? -1 : 1;
    return x->time.tv_nsec < y->time.tv_nsec ? -1 : x->time.tv_nsec > y->time.tv_nsec;
}
static int cache_name(const char *p) {
    if (strlen(p) != 68 || strcmp(p + 64, ".nxc"))
        return 0;
    for (unsigned i = 0; i < 64; ++i)
        if (!((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'a' && p[i] <= 'f')))
            return 0;
    return 1;
}
void cryo_cook_prune(const char *dir, uint64_t limit) {
    DIR *d = opendir(dir);
    if (!d)
        return;
    victim *v = NULL;
    size_t n = 0, cap = 0;
    uint64_t total = 0;
    time_t now = time(NULL);
    struct dirent *de;
    while ((de = readdir(d))) {
        /* A killed writer can leave one of our temporary derived files. Keep
         * current writers alone; remove only old, regular mkstemp-shaped files. */
        if (strlen(de->d_name) == 11 && !strncmp(de->d_name, ".tmp-", 5)) {
            int temporary = 1;
            for (unsigned i = 5; i < 11; ++i) {
                char ch = de->d_name[i];
                if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                      (ch >= '0' && ch <= '9')))
                    temporary = 0;
            }
            struct stat st;
            if (temporary && !fstatat(dirfd(d), de->d_name, &st, AT_SYMLINK_NOFOLLOW) &&
                S_ISREG(st.st_mode) && now > st.st_mtime && now - st.st_mtime > 3600)
                unlinkat(dirfd(d), de->d_name, 0);
            continue;
        }
        if (!cache_name(de->d_name))
            continue;
        struct stat st;
        if (fstatat(dirfd(d), de->d_name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode))
            continue;
        if (n == cap) {
            size_t next = cap ? cap * 2 : 64;
            void *p = realloc(v, next * sizeof *v);
            if (!p) {
                free(v);
                closedir(d);
                return;
            }
            v = p;
            cap = next;
        }
        strcpy(v[n].name, de->d_name);
        v[n].size = (uint64_t)st.st_size;
        v[n].time = st.st_mtim;
        total += v[n++].size;
    }
    if (n > 1)
        qsort(v, n, sizeof *v, oldest);
    for (size_t i = 0; i < n && (total > limit || n - i > 2048); ++i)
        if (!unlinkat(dirfd(d), v[i].name, 0))
            total -= v[i].size;
    free(v);
    closedir(d);
}
int cryo_cook_store(const char *dir, const unsigned char key[32], const cryo_cook_entry *e) {
    if (!dir || !cryo_cook_replay(e, NULL, NULL) || e->result > 1)
        return 0;
    char path[2048], temp[2048];
    if (!entry_path(path, sizeof path, dir, key))
        return 0;
    int n = snprintf(temp, sizeof temp, "%s/.tmp-XXXXXX", dir);
    if (n <= 0 || (size_t)n >= sizeof temp)
        return 0;
    unsigned char h[88] = {0};
    memcpy(h, "CRYONXC1", 8);
    memcpy(h + 8, key, 32);
    put32(h + 40, e->result);
    put32(h + 44, (uint32_t)e->cook_ns);
    put32(h + 48, (uint32_t)(e->cook_ns >> 32));
    put32(h + 52, e->size);
    checksum(h, e, h + 56);
    int fd = mkstemp(temp);
    if (fd < 0)
        return 0;
    FILE *f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        unlink(temp);
        return 0;
    }
    int ok = fwrite(h, 1, sizeof h, f) == sizeof h && fwrite(e->data, 1, e->size, f) == e->size;
    if (fflush(f) || fsync(fd))
        ok = 0;
    if (fclose(f))
        ok = 0;
    if (ok)
        ok = rename(temp, path) == 0;
    if (!ok)
        unlink(temp);
    else
        cryo_cook_prune(dir, CRYO_COOK_CACHE_MAX);
    return ok;
}
