/* FMOD loads the samples of its non-streaming banks on demand, on the game thread, in 2 + 14 KiB reads at scattered
 * places: 2.3 ms each from cold storage, 0.6-0.9 s in one frame when an enemy appears. The banks a game opens are
 * therefore read once by a background thread; the pages stay in the system's file cache, which the kernel can drop
 * at any time. Included by files.c. CRYO_BANK_WARM=0 turns it off.
 *
 * A bank that was read as a whole is then mapped, and the game's reads of it are copies out of the mapping (CRYO_BANK_MAP=0: calls of the
 * system as before). One large event is 1900 reads of 2, 14 and 16 KiB. On a Pixel 10 (FUSE) a read out of the file cache takes 60 us, on a
 * Snapdragon 732G the lock hand-over around each read lets the other guest threads run first, 1 to 3 ms. The copy keeps the guest machine, but
 * offers it to the audio producer after every read: keeping it for the whole event made the producer wait up to 116 ms. */
#ifndef CRYO_BANK_WARM_H
#define CRYO_BANK_WARM_H
#include <sched.h>
#include <sys/mman.h>
#include <sys/resource.h>
enum { BANK_WARM_MAX = 24, BANK_WARM_CHUNK = 1 << 20 };
#define BANK_WARM_BYTES (192ull << 20)    /* one bank */
#define BANK_WARM_RESERVE (900ull << 20)  /* must stay available after it */
static pthread_mutex_t bank_warm_lock = PTHREAD_MUTEX_INITIALIZER;
static char *bank_warm_path[BANK_WARM_MAX];
static const uint8_t *bank_map[BANK_WARM_MAX];   /* atomic: set when the whole bank was read, never unmapped */
static uint64_t bank_map_size[BANK_WARM_MAX];
static int bank_map_on;
static unsigned bank_warm_count, bank_warm_next;
static int bank_warm_running;

static int bank_warm_wanted(const char *path)
{
    size_t n = path ? strlen(path) : 0;
    return n > 4 && !strcasecmp(path + n - 4, ".fsb") && !strcasestr(path, "stream") && !strcasestr(path, "voiceover");
}

static uint64_t bank_warm_available(void)
{
    char line[128];
    unsigned long long kb = 0;
    FILE *f = fopen("/proc/meminfo", "re");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)) if (sscanf(line, "MemAvailable: %llu", &kb) == 1) break;
    fclose(f);
    return kb << 10;
}

static void bank_warm_one(unsigned bank, const char *path, void *buffer)
{
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    struct stat st;
    if (fd < 0) return;
    if (!fstat(fd, &st) && st.st_size > 0) {
        uint64_t size = (uint64_t)st.st_size, available = bank_warm_available(), start = void_perf_now_ns();
        off_t at = 0;
        if (size > BANK_WARM_BYTES || available < size + BANK_WARM_RESERVE)
            void_log("[bank] %s left cold: %llu MiB, %llu MiB available", name, (unsigned long long)(size >> 20), (unsigned long long)(available >> 20));
        else {
            for (;;) {
                ssize_t got = pread(fd, buffer, BANK_WARM_CHUNK, at);
                if (got < 0 && errno == EINTR) continue;
                if (got <= 0) break;
                at += got;
                nanosleep(&(struct timespec){0, 1000000}, NULL);
            }
            if (at == st.st_size && bank_map_on) {
                void *map = mmap(NULL, (size_t)size, PROT_READ, MAP_PRIVATE, fd, 0);
                bank_map_size[bank] = size;
                if (map != MAP_FAILED) __atomic_store_n(&bank_map[bank], (const uint8_t *)map, __ATOMIC_RELEASE);
            }
            void_log("[bank] %s cached: %llu MiB in %.0f ms", name, (unsigned long long)at >> 20, (double)(void_perf_now_ns() - start) / 1e6);
        }
    }
    close(fd);
}

static void *bank_warm_main(void *unused)
{
    (void)unused;
    pthread_setname_np(pthread_self(), "bank-warm");
    cpu_set_t all;
    memset(&all, 0xff, sizeof all);  /* the creating thread may be pinned to a fast core */
    sched_setaffinity(0, sizeof all, &all);
    setpriority(PRIO_PROCESS, (id_t)gettid(), 15);
    void *buffer = malloc(BANK_WARM_CHUNK);
    for (;;) {
        pthread_mutex_lock(&bank_warm_lock);
        unsigned at = bank_warm_next;
        char *path = buffer && at < bank_warm_count ? bank_warm_path[bank_warm_next++] : NULL;
        if (!path) bank_warm_running = 0;
        pthread_mutex_unlock(&bank_warm_lock);
        if (!path) break;
        bank_warm_one(at, path, buffer);
    }
    free(buffer);
    return NULL;
}

/* bank_warm_lock held. The bank's number + 1, 0: no room */
static unsigned bank_warm_queue(const char *path)
{
    for (unsigned i = 0; i < bank_warm_count; ++i) if (!strcmp(bank_warm_path[i], path)) return i + 1;
    char *copy = bank_warm_count == BANK_WARM_MAX ? NULL : strdup(path);
    if (!copy) return 0;
    bank_warm_path[bank_warm_count++] = copy;
    pthread_t thread;
    if (!bank_warm_running && !pthread_create(&thread, NULL, bank_warm_main, NULL)) {
        bank_warm_running = 1;
        pthread_detach(thread);
    }
    return bank_warm_count;
}

/* After a successful read-only open; each bank is queued once per process. Returns the bank's number + 1, 0 for any other file.
 * The two banks that every level needs (android/native/sound_preload.c) are queued with the first sound project (.fev) of the session. */
static unsigned bank_warm_opened(const char *path)
{
    static const char *const always[] = { "physics_ui.fsb", "hero.fsb" };
    static int queued;
    unsigned bank = 0;
    size_t n = path ? strlen(path) : 0;
    const char *name = n > 4 ? strrchr(path, '/') : NULL;
    const int project = name && !strcasecmp(path + n - 4, ".fev") && !strcasestr(path, "voiceover");
    if (!project && !bank_warm_wanted(path)) return 0;
    pthread_mutex_lock(&bank_warm_lock);
    if (project && !queued) {
        queued = 1;
        for (unsigned i = 0; i < 2; ++i) {
            char sibling[1024];
            if (snprintf(sibling, sizeof sibling, "%.*s%s", (int)(name + 1 - path), path, always[i]) < (int)sizeof sibling && !access(sibling, R_OK))
                bank_warm_queue(sibling);
        }
    } else if (!project) bank = bank_warm_queue(path);
    pthread_mutex_unlock(&bank_warm_lock);
    return bank;
}
#endif
