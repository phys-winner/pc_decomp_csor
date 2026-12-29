/* A level load opens 4000-7000 game files one after the other on the game thread, about 1.2 ms each through the FUSE
 * layer of shared storage, and a load from a save opens every script twice. Two things take that time out of the load:
 *
 * - blobs: a small read-only file (up to 128 KiB) of the installation is kept in memory whole. A handle on it needs no
 *   descriptor and no system call. The scripts are kept as soon as the game opens them; other small files come from
 *   the prefetch.
 * - prefetch: the order in which a level opened its files is written to a list next to the caches. At the next load of
 *   that level helper threads go through the list ahead of the game: small files become blobs, larger ones are opened
 *   and read once, so that they are in the system's file cache, and the game thread gets the ready descriptor.
 *
 * Only files that create_file() found to be unchanging game data (immutable_asset, listed as regular files, no writer in
 * their folder) take part, everything else goes the old way. A list that does not fit costs background reads only.
 * CRYO_ASSET_CACHE=<MiB> sets the memory for blobs (default 64, 0 = off), CRYO_PREFETCH=<threads> the helpers (default
 * 4, 0 = off). Included by files.c. */
#ifndef CRYO_ASSET_CACHE_H
#define CRYO_ASSET_CACHE_H

enum { ASSET_BUCKETS = 8192, ASSET_SMALL = 128 << 10, ASSET_WINDOW = 48, ASSET_LIST_MAX = 12000, ASSET_CHUNK = 1 << 20 };
#define ASSET_WARM_MAX (64ull << 20)       /* larger files are only opened ahead */
#define ASSET_MEMORY_RESERVE (900ull << 20)

typedef struct asset_blob {
    struct asset_blob *next;
    uint64_t key;
    char *path;
    unsigned char *data;
    uint32_t size;
    int refs;          /* the table holds one */
    int state;         /* 0 being read, 1 ready, 2 failed */
    int stale;         /* somebody writes in this folder now */
    unsigned cleared;  /* the load (asset_record.sequence + 1) in which create_file() found that nothing replaces this file */
} asset_blob;

enum { ITEM_IDLE, ITEM_BUSY, ITEM_OPEN, ITEM_TAKEN, ITEM_BACK };  /* BACK: the game has closed it, for its next open */
typedef struct { char *path; uint64_t key; uint32_t size; int fd, state; } asset_item;
typedef struct {
    int refs, stop;
    unsigned count, next_small, next_large, first_open, progress;
    unsigned mask, *slots;     /* index + 1, 0 = free */
    asset_item *items;
} asset_plan;

static pthread_mutex_t asset_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t asset_change = PTHREAD_COND_INITIALIZER;
static asset_blob *asset_blobs[ASSET_BUCKETS];
static uint64_t asset_bytes;
static asset_plan *asset_current;                  /* of the load that runs now */
static struct {                                    /* files the running load has opened */
    int active;
    unsigned sequence, count, capacity, mask, *slots;
    char map[64], **paths;
} asset_record;
static struct { unsigned small, small_ready, taken, again, waited, missed; uint64_t warm_bytes, start_ns; } asset_stats;
static char asset_list_dir[1200];

static int asset_option(const char *name, int fallback, int most)
{
    const char *v = getenv(name);
    if (!v || !*v) return fallback;
    long n = strtol(v, NULL, 10);
    return n < 0 ? 0 : n > most ? most : (int)n;
}
static pthread_once_t asset_once = PTHREAD_ONCE_INIT;
static int asset_megabytes, asset_threads;
static void asset_init(void)
{
    asset_megabytes = asset_option("CRYO_ASSET_CACHE", 64, 512);
    asset_threads = asset_option("CRYO_PREFETCH", 4, 8);
}
static int asset_cache_on(void) { pthread_once(&asset_once, asset_init); return asset_megabytes > 0; }

/* The lists live in the application's own cache folder. */
void cryo_asset_list_directory(const char *path)
{
    int n = snprintf(asset_list_dir, sizeof asset_list_dir, "%s/load-lists-v1", path);
    if (n <= 0 || (size_t)n >= sizeof asset_list_dir || (mkdir(asset_list_dir, 0700) && errno != EEXIST)) asset_list_dir[0] = 0;
}

/* ------------------------------------------------------------------ blobs */
static void asset_blob_put_locked(asset_blob *b)
{
    if (--b->refs) return;
    free(b->data); free(b->path); free(b);
}
static void asset_blob_put(asset_blob *b)
{
    pthread_mutex_lock(&asset_lock);
    asset_blob_put_locked(b);
    pthread_mutex_unlock(&asset_lock);
}

static asset_blob **asset_blob_slot(const char *path, uint64_t key)
{
    asset_blob **slot = &asset_blobs[key % ASSET_BUCKETS];
    while (*slot && ((*slot)->key != key || strcmp((*slot)->path, path))) slot = &(*slot)->next;
    return slot;
}

/* A counted reference to the ready blob of a file, or NULL. Waits for a helper that is reading it. */
static asset_blob *asset_blob_find(const char *path)
{
    uint64_t key = path_key(path, strlen(path));
    pthread_mutex_lock(&asset_lock);
    asset_blob *b = *asset_blob_slot(path, key);
    if (b) {
        ++b->refs;
        while (!b->state) pthread_cond_wait(&asset_change, &asset_lock);
        if (b->state != 1 || b->stale) { asset_blob_put_locked(b); b = NULL; }
    }
    pthread_mutex_unlock(&asset_lock);
    return b;
}

/* The quick way of CreateFileA comes before the script patches and the settings of the port, which replace whole files. A
 * blob the helpers made from an old list may be such a file, so create_file() has to pass it once per load. */
static void asset_clear(asset_blob *b) { __atomic_store_n(&b->cleared, __atomic_load_n(&asset_record.sequence, __ATOMIC_RELAXED) + 1, __ATOMIC_RELAXED); }
static asset_blob *asset_blob_cleared(const char *path)
{
    asset_blob *b = asset_blob_find(path);
    if (!b || __atomic_load_n(&b->cleared, __ATOMIC_RELAXED) == __atomic_load_n(&asset_record.sequence, __ATOMIC_RELAXED) + 1) return b;
    asset_blob_put(b);
    return NULL;
}

/* Reads a whole small file into a new blob; a counted reference, or NULL. A file that is too large for a blob comes back
 * as an open descriptor in *left_open (when asked for). */
static asset_blob *asset_blob_fill(const char *path, int *left_open)
{
    uint64_t key = path_key(path, strlen(path));
    if (left_open) *left_open = -1;
    pthread_mutex_lock(&asset_lock);
    if (*asset_blob_slot(path, key) || asset_bytes >= (uint64_t)asset_megabytes << 20) {
        pthread_mutex_unlock(&asset_lock);
        return asset_blob_find(path);
    }
    asset_blob *b = calloc(1, sizeof *b);
    if (!b || !(b->path = strdup(path))) { pthread_mutex_unlock(&asset_lock); free(b); return NULL; }
    b->key = key;
    b->refs = 2;
    b->next = asset_blobs[key % ASSET_BUCKETS];
    asset_blobs[key % ASSET_BUCKETS] = b;
    pthread_mutex_unlock(&asset_lock);

    int fd, ok = 0;
    size_t total = 0;
    unsigned char *data = NULL;
    do { fd = open(path, O_RDONLY | O_CLOEXEC); } while (fd < 0 && errno == EINTR);
    if (fd >= 0 && (data = malloc(ASSET_SMALL + 1))) {
        for (;;) {
            ssize_t got = pread(fd, data + total, ASSET_SMALL + 1 - total, (off_t)total);
            if (got < 0 && errno == EINTR) continue;
            if (got < 0) break;
            if (!got) { ok = 1; break; }
            total += (size_t)got;
            if (total > ASSET_SMALL) break;
        }
    }
    if (ok) {
        /* Not realloc: a block shrunk in place would keep its mapping of 132 KiB for every kept file, however small
         * (g186: 1235 mappings of that size after 17 levels). */
        unsigned char *fitted = malloc(total ? total : 1);
        if (fitted) { memcpy(fitted, data, total); free(data); data = fitted; }
    } else { free(data); data = NULL; }
    if (fd >= 0 && !ok && left_open) *left_open = fd;
    else if (fd >= 0) close(fd);

    pthread_mutex_lock(&asset_lock);
    b->data = data;
    b->size = (uint32_t)total;
    b->state = ok ? 1 : 2;
    if (ok) { if (!b->stale) asset_bytes += total; }
    else {
        asset_blob **slot = asset_blob_slot(path, key);
        if (*slot == b) { *slot = b->next; asset_blob_put_locked(b); }
    }
    pthread_cond_broadcast(&asset_change);
    if (!ok || b->stale) { asset_blob_put_locked(b); b = NULL; }
    pthread_mutex_unlock(&asset_lock);
    return b;
}

/* The game (or the port) starts to write below this folder: its files are live from now on. */
static void asset_forget(const char *dir)
{
    pthread_mutex_lock(&asset_lock);
    for (unsigned i = 0; i < ASSET_BUCKETS; ++i)
        for (asset_blob **slot = &asset_blobs[i]; *slot;) {
            asset_blob *b = *slot;
            if (!under(b->path, dir)) { slot = &b->next; continue; }
            *slot = b->next;
            if (b->state == 1) asset_bytes -= b->size;
            __atomic_store_n(&b->stale, 1, __ATOMIC_RELEASE);
            asset_blob_put_locked(b);
        }
    pthread_mutex_unlock(&asset_lock);
}

/* Every script is small and is read again by each load. */
static int asset_keep_at_once(const char *path)
{
    return strcasestr(path, "/Scripts/") != NULL;
}

/* --------------------------------------------------------------- prefetch */
static int asset_plan_find(const asset_plan *p, const char *path, uint64_t key)
{
    for (unsigned at = (unsigned)key & p->mask; p->slots[at]; at = (at + 1) & p->mask) {
        const asset_item *item = &p->items[p->slots[at] - 1];
        if (item->key == key && !strcmp(item->path, path)) return (int)p->slots[at] - 1;
    }
    return -1;
}

static void asset_plan_put_locked(asset_plan *p)
{
    if (--p->refs) return;
    for (unsigned i = 0; i < p->count; ++i) {
        if (p->items[i].state == ITEM_OPEN || p->items[i].state == ITEM_BACK) close(p->items[i].fd);
        free(p->items[i].path);
    }
    free(p->items); free(p->slots); free(p);
}

static int asset_slots(unsigned count, unsigned *mask, unsigned **slots)
{
    unsigned size = 64;
    while (size < count * 2) size *= 2;
    *slots = calloc(size, sizeof **slots);
    *mask = size - 1;
    return *slots != NULL;
}

/* One line per file: size, a space, the path below the installation. */
static asset_plan *asset_plan_load(const char *map)
{
    char name[1300], line[1300];
    if (!asset_list_dir[0]) return NULL;
    snprintf(name, sizeof name, "%s/%s.txt", asset_list_dir, map);
    FILE *f = fopen(name, "re");
    if (!f) return NULL;
    asset_plan *p = calloc(1, sizeof *p);
    if (p) p->items = calloc(ASSET_LIST_MAX, sizeof *p->items);
    while (p && p->items && p->count < ASSET_LIST_MAX && fgets(line, sizeof line, f)) {
        char *end, *path = NULL;
        unsigned long size = strtoul(line, &end, 10);
        size_t n = strlen(end);
        if (end == line || *end != ' ' || n < 3 || end[n - 1] != '\n' || size > UINT32_MAX) continue;
        end[n - 1] = 0;
        if (strstr(end, "..") || asprintf(&path, "%s/%s", game_root, end + 1) < 0) continue;
        if (!immutable_asset(path) || directory_written(path)) { free(path); continue; }
        p->items[p->count++] = (asset_item){path, path_key(path, strlen(path)), (uint32_t)size, -1, ITEM_IDLE};
    }
    fclose(f);
    if (!p || !p->count || !asset_slots(p->count, &p->mask, &p->slots)) {
        if (p) { p->refs = 1; asset_plan_put_locked(p); }
        return NULL;
    }
    for (unsigned i = 0; i < p->count; ++i) {
        unsigned at = (unsigned)p->items[i].key & p->mask;
        while (p->slots[at]) at = (at + 1) & p->mask;
        p->slots[at] = i + 1;
    }
    p->refs = 1;
    return p;
}

static void asset_warm(int fd, uint32_t size, void *buffer)
{
    if (size > ASSET_WARM_MAX) return;
    uint64_t total = 0;
    for (;;) {
        ssize_t got = pread(fd, buffer, ASSET_CHUNK, (off_t)total);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) break;
        total += (uint64_t)got;
        if (got < ASSET_CHUNK) break;
    }
    __atomic_add_fetch(&asset_stats.warm_bytes, total, __ATOMIC_RELAXED);
}

typedef struct { asset_plan *plan; int large; } asset_helper;
static void *asset_helper_main(void *argument)
{
    asset_helper h = *(asset_helper *)argument;
    asset_plan *p = h.plan;
    free(argument);
    pthread_setname_np(pthread_self(), h.large ? "load-ahead" : "load-small");
    cpu_set_t all;
    memset(&all, 0xff, sizeof all);  /* the creating thread may be pinned to a fast core */
    sched_setaffinity(0, sizeof all, &all);
    void *buffer = h.large ? malloc(ASSET_CHUNK) : NULL;
    pthread_mutex_lock(&asset_lock);
    while (!p->stop) {
        unsigned *next = h.large ? &p->next_large : &p->next_small, i = *next;
        while (i < p->count && (p->items[i].state != ITEM_IDLE || (p->items[i].size > ASSET_SMALL) != h.large)) ++i;
        *next = i;
        if (i >= p->count) break;
        asset_item *item = &p->items[i];
        if (!h.large) {
            item->state = ITEM_TAKEN;
            pthread_mutex_unlock(&asset_lock);
            asset_blob *b = asset_blob_fill(item->path, NULL);
            pthread_mutex_lock(&asset_lock);
            if (b) { asset_blob_put_locked(b); ++asset_stats.small_ready; }
            continue;
        }
        /* Descriptors the game has passed by are not needed any more. */
        while (p->first_open + ASSET_WINDOW < p->progress) {
            asset_item *old = &p->items[p->first_open++];
            if (old->state != ITEM_OPEN) continue;
            old->state = ITEM_TAKEN;
            pthread_mutex_unlock(&asset_lock);
            close(old->fd);
            pthread_mutex_lock(&asset_lock);
        }
        unsigned ahead = 0;
        for (unsigned k = i; k-- > p->first_open && ahead < ASSET_WINDOW;) ahead += p->items[k].state == ITEM_OPEN || p->items[k].state == ITEM_BUSY;
        if (ahead >= ASSET_WINDOW) { pthread_cond_wait(&asset_change, &asset_lock); continue; }
        if (item->state != ITEM_IDLE) continue;
        item->state = ITEM_BUSY;
        pthread_mutex_unlock(&asset_lock);
        int fd;
        do { fd = open(item->path, O_RDONLY | O_CLOEXEC); } while (fd < 0 && errno == EINTR);
        int warm = fd >= 0 && buffer ? fcntl(fd, F_DUPFD_CLOEXEC, 0) : -1;  /* the game may close its own at any time */
        pthread_mutex_lock(&asset_lock);
        item->fd = fd;
        item->state = fd >= 0 ? ITEM_OPEN : ITEM_TAKEN;
        pthread_cond_broadcast(&asset_change);
        pthread_mutex_unlock(&asset_lock);
        if (warm >= 0) { asset_warm(warm, item->size, buffer); close(warm); }
        pthread_mutex_lock(&asset_lock);
    }
    asset_plan_put_locked(p);
    pthread_mutex_unlock(&asset_lock);
    free(buffer);
    return NULL;
}

/* The game opens this file now: the descriptor a helper has prepared, or -1. */
static int asset_take(const char *path)
{
    int fd = -1;
    uint64_t key = path_key(path, strlen(path));
    pthread_mutex_lock(&asset_lock);
    asset_plan *p = asset_current;
    int i = p ? asset_plan_find(p, path, key) : -1;
    if (i >= 0) {
        asset_item *item = &p->items[i];
        ++p->refs;
        if ((unsigned)i > p->progress) { p->progress = (unsigned)i; pthread_cond_broadcast(&asset_change); }
        if (item->state == ITEM_BUSY) {
            ++asset_stats.waited;
            while (item->state == ITEM_BUSY) pthread_cond_wait(&asset_change, &asset_lock);
        }
        if (item->state == ITEM_OPEN || item->state == ITEM_BACK) {
            fd = item->fd;
            if (item->state == ITEM_BACK) ++asset_stats.again; else ++asset_stats.taken;
            pthread_cond_broadcast(&asset_change);
        }
        item->state = ITEM_TAKEN;
        asset_plan_put_locked(p);
    }
    if (fd < 0) ++asset_stats.missed;
    pthread_mutex_unlock(&asset_lock);
    return fd;
}

/* The game has had this file open before in this load: its descriptor, or -1. Never waits. */
static int asset_take_back(const char *path)
{
    int fd = -1;
    uint64_t key = path_key(path, strlen(path));
    pthread_mutex_lock(&asset_lock);
    asset_plan *p = asset_current;
    int i = p && !p->stop ? asset_plan_find(p, path, key) : -1;
    if (i >= 0 && p->items[i].state == ITEM_BACK) {
        fd = p->items[i].fd;
        p->items[i].state = ITEM_TAKEN;
        ++asset_stats.again;
    }
    pthread_mutex_unlock(&asset_lock);
    return fd;
}

/* The game closes a file of the running load: a level opens a texture up to six times, so the descriptor stays until the
 * load is done. 1 when it was taken. */
static int asset_give_back(const char *path, int fd)
{
    uint64_t key = path_key(path, strlen(path));
    int taken = 0;
    if (directory_written(path)) return 0;
    pthread_mutex_lock(&asset_lock);
    asset_plan *p = asset_current;
    int i = p && !p->stop ? asset_plan_find(p, path, key) : -1;
    if (i >= 0 && p->items[i].state == ITEM_TAKEN && lseek(fd, 0, SEEK_SET) == 0) {
        p->items[i].fd = fd;
        p->items[i].state = ITEM_BACK;
        taken = 1;
    }
    pthread_mutex_unlock(&asset_lock);
    return taken;
}

/* ----------------------------------------------------------------- record */
static void asset_opened(const char *path)
{
    if (!__atomic_load_n(&asset_record.active, __ATOMIC_ACQUIRE) || strcasestr(path, "/Sounds/") || strcasestr(path, "/Video/")) return;
    uint64_t key = path_key(path, strlen(path));
    pthread_mutex_lock(&asset_lock);
    if (asset_record.active && asset_record.count < ASSET_LIST_MAX) {
        unsigned at = (unsigned)key & asset_record.mask;
        while (asset_record.slots[at] && strcmp(asset_record.paths[asset_record.slots[at] - 1], path)) at = (at + 1) & asset_record.mask;
        char *copy = asset_record.slots[at] ? NULL : strdup(path);
        if (copy) { asset_record.paths[asset_record.count++] = copy; asset_record.slots[at] = asset_record.count; }
    }
    pthread_mutex_unlock(&asset_lock);
}

static void asset_record_clear_locked(void)
{
    for (unsigned i = 0; i < asset_record.count; ++i) free(asset_record.paths[i]);
    free(asset_record.paths); free(asset_record.slots);
    asset_record.paths = NULL; asset_record.slots = NULL; asset_record.count = 0;
    __atomic_store_n(&asset_record.active, 0, __ATOMIC_RELEASE);
}

/* Called at every open: notices a new load, or that the load's level has become known. */
static void asset_load_poll(void)
{
    char map[64];
    if (!cryo_ls_load_map(map)) return;
    unsigned sequence = cryo_ls_sequence();
    pthread_mutex_lock(&asset_lock);
    int same = asset_record.active && asset_record.sequence == sequence, known = same && !strcmp(asset_record.map, map);
    if (known) { pthread_mutex_unlock(&asset_lock); return; }
    if (!same) {
        asset_record_clear_locked();
        memset(&asset_stats, 0, sizeof asset_stats);
        asset_stats.start_ns = void_perf_now_ns();
        asset_record.sequence = sequence;
        asset_record.paths = calloc(ASSET_LIST_MAX, sizeof *asset_record.paths);
        if (asset_record.paths && asset_slots(ASSET_LIST_MAX, &asset_record.mask, &asset_record.slots))
            __atomic_store_n(&asset_record.active, 1, __ATOMIC_RELEASE);
        else { free(asset_record.paths); asset_record.paths = NULL; }
    }
    snprintf(asset_record.map, sizeof asset_record.map, "%s", map);
    asset_plan *old = asset_current;
    asset_current = NULL;
    if (old) { old->stop = 1; pthread_cond_broadcast(&asset_change); asset_plan_put_locked(old); }
    pthread_mutex_unlock(&asset_lock);

    if (!asset_threads) return;
    uint64_t available = bank_warm_available();
    asset_plan *p = available < ASSET_MEMORY_RESERVE ? NULL : asset_plan_load(map);
    void_log("[asset] load of %s: %u files listed, %llu MiB available", map, p ? p->count : 0, (unsigned long long)(available >> 20));
    if (!p) return;
    int small = asset_threads > 1 ? asset_threads / 2 : 1;
    pthread_mutex_lock(&asset_lock);
    asset_current = p;
    p->refs += asset_threads;
    pthread_mutex_unlock(&asset_lock);
    for (int i = 0; i < asset_threads; ++i) {
        asset_helper *h = malloc(sizeof *h);
        pthread_t thread;
        if (h) *h = (asset_helper){p, i >= small};
        if (h && !pthread_create(&thread, NULL, asset_helper_main, h)) { pthread_detach(thread); continue; }
        free(h);
        pthread_mutex_lock(&asset_lock);
        asset_plan_put_locked(p);
        pthread_mutex_unlock(&asset_lock);
    }
}

typedef struct { char map[64]; char **paths; unsigned count; asset_plan *plan; } asset_result;
static void *asset_save_main(void *argument)
{
    asset_result *r = argument;
    pthread_setname_np(pthread_self(), "load-list");
    cpu_set_t all;
    memset(&all, 0xff, sizeof all);
    sched_setaffinity(0, sizeof all, &all);
    setpriority(PRIO_PROCESS, (id_t)gettid(), 15);
    unsigned known = 0;
    size_t root = strlen(game_root) + 1;
    char name[1300], temporary[1320];
    for (unsigned i = 0; r->plan && i < r->count; ++i) known += asset_plan_find(r->plan, r->paths[i], path_key(r->paths[i], strlen(r->paths[i]))) >= 0;
    /* Files of the old list that this load did not need stay out of the new one. A list that already fits is kept. */
    if (!r->plan || known != r->count || r->plan->count > r->count + r->count / 10) {
        snprintf(name, sizeof name, "%s/%s.txt", asset_list_dir, r->map);
        snprintf(temporary, sizeof temporary, "%s.new", name);
        FILE *f = fopen(temporary, "we");
        int bad = !f;
        for (unsigned i = 0; f && i < r->count; ++i) {
            struct stat st;
            int at = r->plan ? asset_plan_find(r->plan, r->paths[i], path_key(r->paths[i], strlen(r->paths[i]))) : -1;
            uint32_t size = at >= 0 ? r->plan->items[at].size : 0;
            if (at < 0) {
                asset_blob *b = asset_blob_find(r->paths[i]);
                if (b) { size = b->size; asset_blob_put(b); }
                else if (stat(r->paths[i], &st) || st.st_size > UINT32_MAX) continue;
                else size = (uint32_t)st.st_size;
            }
            if (fprintf(f, "%u %s\n", size, r->paths[i] + root) < 0) bad = 1;
        }
        if (f && fclose(f)) bad = 1;
        if (bad || rename(temporary, name)) unlink(temporary);
        else void_log("[asset] list of %s written: %u files, %u of them known", r->map, r->count, known);
    }
    pthread_mutex_lock(&asset_lock);
    if (r->plan) asset_plan_put_locked(r->plan);
    pthread_mutex_unlock(&asset_lock);
    for (unsigned i = 0; i < r->count; ++i) free(r->paths[i]);
    free(r->paths);
    free(r);
    return NULL;
}

/* The level is playable (called by the load counters, without their lock). */
void cryo_asset_load_end(void)
{
    asset_result *r = calloc(1, sizeof *r);
    pthread_mutex_lock(&asset_lock);
    asset_plan *p = asset_current;
    asset_current = NULL;
    if (p) { p->stop = 1; pthread_cond_broadcast(&asset_change); }
    if (asset_record.active) void_log("[asset] load of %s done: %u files, %u from memory, %u read ahead small, %u descriptors ready (%u waited for), %u used again, %u opened by the game, "
        "%llu MiB warmed, %llu MiB kept", asset_record.map, asset_record.count, asset_stats.small, asset_stats.small_ready, asset_stats.taken, asset_stats.waited, asset_stats.again,
        asset_stats.missed, (unsigned long long)(asset_stats.warm_bytes >> 20), (unsigned long long)(asset_bytes >> 20));
    if (r && asset_record.active && asset_threads && asset_list_dir[0] && asset_record.count >= 32) {
        snprintf(r->map, sizeof r->map, "%s", asset_record.map);
        r->paths = asset_record.paths; r->count = asset_record.count; r->plan = p;
        asset_record.paths = NULL; asset_record.count = 0;
        pthread_t thread;
        asset_record_clear_locked();
        pthread_mutex_unlock(&asset_lock);
        if (!pthread_create(&thread, NULL, asset_save_main, r)) pthread_detach(thread);
        else asset_save_main(r);
        return;
    }
    asset_record_clear_locked();
    if (p) asset_plan_put_locked(p);
    pthread_mutex_unlock(&asset_lock);
    free(r);
}
#endif
