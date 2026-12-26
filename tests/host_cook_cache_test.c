#define _GNU_SOURCE
#include "../android/host/cryo_cook_cache.c"
#include <pthread.h>
#include <errno.h>

static unsigned checks;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(x)) {                                                                                \
            fprintf(stderr, "FAIL cook-cache:%d: %s\n", __LINE__, #x);                             \
            exit(1);                                                                               \
        }                                                                                          \
    } while (0)
static void sha_vector(const char *text, const char *expected) {
    cryo_sha256 s;
    unsigned char result[32];
    char hex[65];
    cryo_sha_init(&s);
    for (size_t i = 0; i < strlen(text); ++i)
        cryo_sha_update(&s, text + i, 1);
    cryo_sha_final(&s, result);
    for (unsigned i = 0; i < 32; ++i)
        snprintf(hex + 2 * i, 3, "%02x", result[i]);
    CHECK(!strcmp(hex, expected));
}
typedef struct {
    unsigned calls;
    size_t used;
    unsigned char bytes[128];
    uint32_t lengths[8];
} sink;
static int collect(void *ctx, const void *p, uint32_t n) {
    sink *s = ctx;
    CHECK(s->calls < 8 && s->used + n <= sizeof s->bytes);
    s->lengths[s->calls++] = n;
    if (n)
        memcpy(s->bytes + s->used, p, n);
    s->used += n;
    return 1;
}
static void corrupt(const char *path, off_t pos) {
    int fd = open(path, O_RDWR);
    unsigned char b;
    CHECK(fd >= 0);
    CHECK(pread(fd, &b, 1, pos) == 1);
    b ^= 0x40;
    CHECK(pwrite(fd, &b, 1, pos) == 1);
    CHECK(!close(fd));
}
typedef struct {
    const char *dir;
    const unsigned char *key;
    const cryo_cook_entry *entry;
} concurrent;
static void *writer(void *arg) {
    concurrent *c = arg;
    for (unsigned i = 0; i < 25; ++i) {
        /* Assertions remain on the main thread; report failures by return value. */
        if (!cryo_cook_store(c->dir, c->key, c->entry))
            return (void *)1;
        cryo_cook_entry e = {0};
        if (!cryo_cook_lookup(c->dir, c->key, &e))
            return (void *)1;
        int equal = e.size == c->entry->size && !memcmp(e.data, c->entry->data, e.size);
        cryo_cook_free(&e);
        if (!equal)
            return (void *)1;
    }
    return NULL;
}
int main(void) {
    sha_vector("", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    sha_vector("abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    sha_vector("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
               "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    cryo_sha256 s;
    unsigned char digest[32];
    cryo_sha_init(&s);
    unsigned char block[1000];
    memset(block, 'a', sizeof block);
    for (unsigned i = 0; i < 1000; ++i)
        cryo_sha_update(&s, block, sizeof block);
    cryo_sha_final(&s, digest);
    static const unsigned char million[32] = {0xcd, 0xc7, 0x6e, 0x5c, 0x99, 0x14, 0xfb, 0x92,
                                              0x81, 0xa1, 0xc7, 0xe2, 0x84, 0xd7, 0x3e, 0x67,
                                              0xf1, 0x80, 0x9a, 0x48, 0xa4, 0x97, 0x20, 0x0e,
                                              0x04, 0x6d, 0x39, 0xcc, 0xc7, 0x11, 0x2c, 0xd0};
    CHECK(!memcmp(digest, million, 32));
    char dir[] = "/tmp/cryo-cook-test-XXXXXX";
    CHECK(mkdtemp(dir));
    unsigned char key[32] = {1}, other[32] = {2};
    cryo_cook_entry e = {.result = 1, .cook_ns = 1234567890123ull}, found = {0};
    unsigned char binary[] = {0, 255, 1, 128, 0, 2, 3, 4};
    CHECK(cryo_cook_record(&e, binary, 1));
    CHECK(cryo_cook_record(&e, binary + 1, 2));
    CHECK(cryo_cook_record(&e, NULL, 0));
    CHECK(cryo_cook_record(&e, binary + 3, 5));
    CHECK(!cryo_cook_lookup(dir, key, &found));
    CHECK(cryo_cook_store(dir, key, &e));
    CHECK(cryo_cook_lookup(dir, key, &found));
    CHECK(found.result == 1 && found.cook_ns == e.cook_ns && found.size == e.size &&
          !memcmp(found.data, e.data, e.size));
    sink dest = {0};
    CHECK(cryo_cook_replay(&found, collect, &dest));
    CHECK(dest.calls == 4 && dest.used == 8 && !memcmp(dest.bytes, binary, 8));
    CHECK(dest.lengths[0] == 1 && dest.lengths[1] == 2 && dest.lengths[2] == 0 &&
          dest.lengths[3] == 5);
    cryo_cook_free(&found);
    CHECK(!cryo_cook_lookup(dir, other, &found));
    char path[2048], second[2048];
    CHECK(entry_path(path, sizeof path, dir, key));
    CHECK(entry_path(second, sizeof second, dir, other));
    corrupt(path, 40);
    CHECK(!cryo_cook_lookup(dir, key, &found));
    CHECK(cryo_cook_store(dir, key, &e));
    corrupt(path, 92);
    CHECK(!cryo_cook_lookup(dir, key, &found));
    CHECK(cryo_cook_store(dir, key, &e));
    CHECK(!truncate(path, 87));
    CHECK(!cryo_cook_lookup(dir, key, &found));
    CHECK(cryo_cook_store(dir, key, &e));
    CHECK(!rename(path, second));
    CHECK(!cryo_cook_lookup(dir, other, &found));
    CHECK(!unlink(second));
    CHECK(!symlink("/dev/null", path));
    CHECK(!cryo_cook_lookup(dir, key, &found));
    CHECK(!unlink(path));
    /* A valid checksum cannot make an invalid transcript replay partially. */
    cryo_cook_entry bad = {0};
    CHECK(cryo_cook_record(&bad, binary, 8));
    put32(bad.data, UINT32_MAX);
    dest = (sink){0};
    CHECK(!cryo_cook_replay(&bad, collect, &dest));
    CHECK(!dest.calls);
    CHECK(!cryo_cook_store(dir, key, &bad));
    cryo_cook_free(&bad);
    bad = (cryo_cook_entry){.size = CRYO_COOK_ENTRY_MAX - 2};
    CHECK(!cryo_cook_record(&bad, binary, 8) && bad.failed);
    /* Reader races see a complete old/new file, never the temporary contents. */
    pthread_t threads[3];
    concurrent args = {dir, key, &e};
    for (unsigned i = 0; i < 3; ++i)
        CHECK(!pthread_create(&threads[i], NULL, writer, &args));
    for (unsigned i = 0; i < 3; ++i) {
        void *result;
        CHECK(!pthread_join(threads[i], &result) && !result);
    }
    CHECK(cryo_cook_store(dir, other, &e));
    struct timespec old[2] = {{1, 0}, {1, 0}}, recent[2] = {{2, 0}, {2, 0}};
    CHECK(!utimensat(AT_FDCWD, path, old, 0));
    CHECK(!utimensat(AT_FDCWD, second, recent, 0));
    cryo_cook_prune(dir, e.size + 88);
    CHECK(access(path, F_OK) < 0);
    CHECK(!access(second, F_OK));
    char unrelated[2048];
    snprintf(unrelated, sizeof unrelated, "%s/user-data", dir);
    int fd = open(unrelated, O_CREAT | O_WRONLY, 0600);
    CHECK(fd >= 0);
    close(fd);
    cryo_cook_prune(dir, 0);
    CHECK(!access(unrelated, F_OK));
    CHECK(access(second, F_OK) < 0);
    char abandoned[2048], active[2048];
    snprintf(abandoned, sizeof abandoned, "%s/.tmp-ABC123", dir);
    snprintf(active, sizeof active, "%s/.tmp-DEF456", dir);
    fd = open(abandoned, O_CREAT | O_WRONLY, 0600);
    CHECK(fd >= 0);
    close(fd);
    fd = open(active, O_CREAT | O_WRONLY, 0600);
    CHECK(fd >= 0);
    close(fd);
    CHECK(!utimensat(AT_FDCWD, abandoned, old, 0));
    cryo_cook_prune(dir, 0);
    CHECK(access(abandoned, F_OK) < 0);
    CHECK(!access(active, F_OK));
    CHECK(!unlink(active));
    CHECK(!unlink(unrelated));
    CHECK(!rmdir(dir));
    cryo_cook_free(&e);
    printf("PASS %u cook cache assertions (SHA256, atomic store, replay, corruption, concurrency, "
           "LRU)\n",
           checks);
    return 0;
}
