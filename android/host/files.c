/* Files: Windows paths over host directories, file handles, directory
 * enumeration and file mappings.
 *
 * The guest sees one drive. "C:\Games\UT3" is the read-mostly game
 * installation; profile folders and the rest of C: are writable directories
 * under the host data root. Every component is resolved case-insensitively,
 * as NTFS lookups are.
 *
 * Shared storage (/sdcard) is a FUSE file system: each lookup, open and
 * directory read is a round trip to the media provider, and a mapped page
 * fault is another. H5 probes every UI/data file as a loose file before it
 * reads its .pak archives (hundreds of misses per screen) and reads archive
 * entries through small mapped windows. Listings of the game's directories
 * are therefore kept in memory (they change only through this file), archive
 * windows are read in one call, and the guest machine is released while the
 * host waits on the file system, so FMOD keeps mixing. */
#define _GNU_SOURCE
#include <sys/syscall.h>
#include "host.h"
#include "cryo_loadstat.h"
#include "cryo_playlog.h"
#include "cryo_stream_trace.h"
#define UD_LOG(...) void_log(__VA_ARGS__)
#include "userdata_migration.h"
#include "zipmount.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>

#include "launch_potato.h"

/* Count ReadFile read/pread attempts, including read-ahead fills and EINTR.
 * Kept separate from ReadFile calls and returned guest bytes. */
static ssize_t file_pread(int fd, void *out, size_t n, off_t at) {
    cryo_ls_read_syscall();
    return pread(fd, out, n, at);
}
static ssize_t file_read(int fd, void *out, size_t n) {
    cryo_ls_read_syscall();
    return read(fd, out, n);
}
#define pread file_pread
#include "read_ahead.h"
#undef pread
#include "cryo_bank_warm.h"

extern int void_stream_trace_fmod_thread(void);
static int stream_trace_read_on(void)
{
    return cryo_stream_trace_on() && void_stream_trace_fmod_thread();
}
static void stream_trace_read(uint32_t kind, uint32_t handle, uint64_t offset, uint32_t size, uint32_t extra)
{
    if (!stream_trace_read_on()) return;
    uint32_t tid = void_thread_id();
    cryo_stream_trace_event(kind, tid, handle, (uint32_t)offset, size);
    if (kind == CST_READ_END) cryo_stream_trace_event(CST_READ_MEMORY, tid, handle, extra, size);
}

/* A mutation invalidates every handle, including aliases/hard links. Writable
 * mappings and exported native descriptors can mutate without a host call. */
static uint64_t read_epoch;
static int read_untracked_writes;
static void read_invalidate(void) { __atomic_add_fetch(&read_epoch, 1, __ATOMIC_SEQ_CST); }
/* Initialized on first file-policy use, after Android launch/perf options.
 * Do not put read_epoch or read_untracked_writes in this immutable snapshot. */
static pthread_once_t file_options_once = PTHREAD_ONCE_INIT;
static struct {
    int ahead, open_cache, mobile_shaders, redirect, io_trace, bank_warm, save_gather, save_slow, open_fast, errors_sync;
    const char *legacy_language, *text_language, *voice_language;
} file_options;
static const char *launch_language(const char *name, const char *const *codes, size_t n,
                                   const char *fallback) {
    const char *value = getenv(name);
    if (value) for (size_t i = 0; i < n; ++i)
        if (!strcmp(value, codes[i])) return codes[i];
    return fallback;
}
static void file_options_init(void) {
    const char *v = getenv("CRYO_READ_AHEAD");
    /* Unset enables the existing conservative read-only asset policy. Explicit
     * values retain their old interpretation: only exactly "1" enables it. */
    file_options.ahead = !v || !strcmp(v, "1");
    v = getenv("CRYO_BANK_WARM");
    file_options.bank_warm = !v || strcmp(v, "0");
    v = getenv("CRYO_BANK_MAP");
    bank_map_on = !v || strcmp(v, "0");
    v = getenv("CRYO_SAVE_GATHER");
    file_options.save_gather = v && *v ? atoi(v) : 3;   /* 1 the writes of a save, 2 the questions for its slots, 4 write it both ways and compare */
    v = getenv("CRYO_SAVE_TEST_SLOW");                  /* test: milliseconds of sleep after every 64 KB of a save */
    file_options.save_slow = v ? atoi(v) : 0;
    v = getenv("CRYO_ERRORS_ASYNC");   /* QA: compare just errors.log with the old open/write/close path. */
    file_options.errors_sync = v && !strcmp(v, "0");
    v = getenv("CRYO_OPEN_FAST");
    file_options.open_fast = v && !strcmp(v, "1");
    v = getenv("CRYO_IO_TRACE");
    file_options.io_trace = v && !strcmp(v, "1");
    v = getenv("CRYO_OPEN_CACHE");
    file_options.open_cache = !v || strcmp(v, "0");
    v = getenv("BIOSHOCK_MOBILE_SHADERS");
    file_options.mobile_shaders = v && !strcmp(v, "1");
    v = getenv("CRYO_USERDATA_REDIRECT");
    file_options.redirect = v && !strcmp(v, "1");
    static const char *const legacy[] = {"deu", "fra", "esp", "ita", "rus"};
    static const char *const codes[] = {"en", "ru", "es", "de", "fr", "it", "pl"};
    file_options.legacy_language = launch_language("PORT_OPTION_GAME_LANGUAGE", legacy, 5, NULL);
    file_options.text_language = launch_language("PORT_OPTION_TEXT_LANGUAGE", codes, 7, "en");
    file_options.voice_language = launch_language("PORT_OPTION_VOICE_LANGUAGE", codes, 7, "en");
}
/* CRYO_IO_TRACE=1: every open/write and every read of 1 ms or more, with machine wait time. */
static int io_trace_on(void) { pthread_once(&file_options_once, file_options_init); return file_options.io_trace; }
static void io_trace(const char *what, const char *name, uint64_t start, uint64_t io_end, uint64_t end, int64_t bytes)
{
    if (!io_trace_on() || (what[0] == 'r' && end - start < 1000000u)) return;
    void_log("[io] %s %.1f ms (machine %.1f) %lld B at %.3f tid %d %s", what, (double)(end - start) / 1e6,
             (double)(end - io_end) / 1e6, (long long)bytes, (double)start / 1e9, (int)gettid(), name ? name : "?");
}
static int read_ahead_on(void) {
    pthread_once(&file_options_once, file_options_init);
    return file_options.ahead && !__atomic_load_n(&read_untracked_writes, __ATOMIC_SEQ_CST);
}

#define WIN_MAX_PATH 260

typedef struct { const char *win; char host[1024]; } mount_t;
static mount_t mounts[12];
static int mount_count;
static char game_root[1024], data_root[1024], overlay_root[1024];
static zm_mount *game_zip;
static char relocated_save_root[4096];
static int zip_lookup(const char *windows_path, const zm_entry **entry);
#ifndef UT3_BIN
#define UT3_BIN "Binaries"
#endif
static char cwd[WIN_MAX_PATH] = "C:\\Games\\Cryostasis";
static pthread_mutex_t cwd_lock = PTHREAD_MUTEX_INITIALIZER;

const char *void_root_dir(void) { return game_root; }
const char *void_data_dir(void) { return data_root; }

/* ---------------------------------------------------- directory listings */
typedef struct {
    char *name;
    uint32_t folded;            /* hash of the ASCII-case-folded name */
    unsigned char kind;         /* DT_DIR, DT_REG or DT_UNKNOWN */
    unsigned char stat_valid;
    int hash_next;
    struct stat st;
} listed_entry;

typedef struct dir_listing {
    struct dir_listing *next;
    uint64_t key;
    char *path;
    int count;
    listed_entry *entries;
    int watch;
    int *name_buckets;
    unsigned name_bucket_count;
} dir_listing;

#define LISTING_BUCKETS 2048u
static dir_listing *listings[LISTING_BUCKETS];
static pthread_mutex_t listing_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t listing_hits, listing_loads;
static int listing_watch_fd = -2;

static uint64_t path_key(const char *path, size_t length)
{
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < length; ++i) h = (h ^ (uint8_t)path[i]) * 1099511628211ull;
    return h;
}

static uint32_t folded_hash(const char *name)
{
    uint32_t h = 2166136261u;
    for (const char *p = name; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
        h = (h ^ c) * 16777619u;
    }
    return h;
}

static int under(const char *path, const char *root)
{
    size_t n = strlen(root);
    return n && !strncmp(path, root, n) && (path[n] == 0 || path[n] == '/');
}

/* Resolved host paths only: never match a basename in saves or userdata.
 * Return success to guest mutations, leaving the player's bytes and name intact. */
int cryo_potato_block(const char *host, const char *op)
{
    if (!launch_potato_on() || !host) return 0;
    char profile_game[1100];
    snprintf(profile_game, sizeof profile_game, "%s/Game", data_root);
    const char *root = under(host, profile_game) ? profile_game : game_root;
    if (!under(host, root)) return 0;
    const char *relative = host + strlen(root);
    while (*relative == '/') ++relative;
    if (strcasecmp(relative, "config.cfg")) return 0;
    static const char *ops[] = { "CreateFile", "DeleteFile", "MoveFile", "MoveFileEx",
        "CopyFile", "SetEndOfFile", "delete-on-close", "WritePrivateProfileString" };
    static unsigned logged;
    for (unsigned i = 0; i < sizeof ops / sizeof ops[0]; ++i) {
        if (strcmp(op, ops[i])) continue;
        unsigned bit = 1u << i;
        if (!(__atomic_fetch_or(&logged, bit, __ATOMIC_RELAXED) & bit))
            void_log("POTATO: blocked %s on config.cfg", op);
        break;
    }
    return 1;
}

static int profile_configuration(const char *path)
{
    if (!under(path,data_root)) return 0;
    const char *relative = path + strlen(data_root);
    static const char *const folders[] = {"/AppData/Roaming/Cryostasis", "/Documents/Cryostasis"};
    for (unsigned i = 0; i < sizeof folders / sizeof *folders; ++i) {
        size_t n = strlen(folders[i]);
        if (strncasecmp(relative,folders[i],n)) continue;
        if (!relative[n]) return 1;
        if (relative[n] != '/' || strchr(relative+n+1,'/')) continue;
        const char *extension = strrchr(relative+n+1,'.');
        if (extension && (!strcasecmp(extension,".ini") || !strcasecmp(extension,".int") ||
            !strcasecmp(extension,".rus") || !strcasecmp(extension,".deu") || !strcasecmp(extension,".fra") ||
            !strcasecmp(extension,".esp") || !strcasecmp(extension,".ita"))) return 1;
    }
    return 0;
}

/* Only the installation and the port's overlay: the selected profile may live
 * inside the installation, but changes outside this cache's view. */
/* Disable the new hash/type acceleration for device A/B; retain the
 * pre-existing directory listing cache so the comparison isolates this change. */
static int open_cache_on(void)
{
    pthread_once(&file_options_once, file_options_init);
    return file_options.open_cache;
}

/* Save/configuration trees are live even when userdata sits inside game_root.
 * Only asset subtrees may omit the otherwise mandatory post-open fstat. */
static int immutable_asset(const char *path)
{
    if (!under(path, game_root) || under(path, data_root)) return 0;
    const char *r = path + strlen(game_root);
    if (strncasecmp(r, "/Data/", 6)) return 0;
    r += 6;
    static const char *const names[] = {"Areas", "Models", "Scripts", "Sounds", "Textures", "Tracks", "Video"};
    for (unsigned i = 0; i < sizeof names / sizeof *names; ++i) {
        size_t n = strlen(names[i]);
        if (!strncasecmp(r, names[i], n) && (!r[n] || r[n] == '/')) return 1;
    }
    return 0;
}

/* A directory touched by a host writer stays live for the rest of the process.
 * Separate lock: callers may already hold listing_lock. */
typedef struct written_dir { struct written_dir *next; char *path; } written_dir;
static written_dir *written_dirs;
static pthread_mutex_t written_lock = PTHREAD_MUTEX_INITIALIZER;
static int written_cache_disabled;
static int directory_written(const char *path)
{
    pthread_mutex_lock(&written_lock);
    int found = written_cache_disabled;
    for (written_dir *w = written_dirs; w && !found; w = w->next) found = under(path, w->path);
    pthread_mutex_unlock(&written_lock);
    return found;
}
static void asset_forget(const char *dir);
static void directory_writing(const char *dir)
{
    if (!immutable_asset(dir)) return;
    pthread_mutex_lock(&written_lock);
    for (written_dir *old = written_dirs; old; old = old->next)
        if (under(dir, old->path)) { pthread_mutex_unlock(&written_lock); return; }
    written_dir *w = calloc(1, sizeof *w);
    if (w) w->path = strdup(dir);
    if (!w || !w->path) { free(w); written_cache_disabled = 1; }
    else { w->next = written_dirs; written_dirs = w; }
    pthread_mutex_unlock(&written_lock);
    asset_forget(dir);
}

static int cacheable(const char *dir)
{
    if (directory_written(dir)) return 0;
    if (under(dir, game_root)) {
        const char *r = dir + strlen(game_root);
        if (!strncasecmp(r, "/Data/Save", 10) && (!r[10] || r[10] == '/')) return 0;
        if (!strncasecmp(r, "/userdata", 9) && (!r[9] || r[9] == '/')) return 0;
    }
    if (under(dir, data_root)) {
        const char *relative = dir + strlen(data_root);
        /* Immutable fallback asset searches; settings and saves stay uncached. */
        return profile_configuration(dir) || !strncasecmp(relative, "/AppData/Roaming/FlashMovies", 26) ||
               !strncasecmp(relative, "/Documents/FlashMovies", 22);
    }
    return under(dir, game_root) || under(dir, overlay_root);
}

/* Installation archives are immutable during normal play. A writer opts this
 * process out of read-ahead, including while writable mapped views stay open. */
static int archive_cache_disabled;
static int archive_path(const char *path)
{
    size_t n = path ? strlen(path) : 0;
    return n >= 4 && cacheable(path) && !strcasecmp(path + n - 4, ".pak");
}
static void archive_changed(const char *path)
{
    if (archive_path(path)) __atomic_store_n(&archive_cache_disabled, 1, __ATOMIC_RELEASE);
}

static void listing_free(dir_listing *l)
{
    if (l->watch >= 0) inotify_rm_watch(listing_watch_fd,l->watch);
    for (int i = 0; i < l->count; ++i) free(l->entries[i].name);
    free(l->name_buckets);
    free(l->entries);
    free(l->path);
    free(l);
}

/* Called with listing_lock: external edits invalidate watched configuration
 * metadata too. Save directories always use the live filesystem. */
static void listing_watch_drain(void)
{
    if (listing_watch_fd < 0) return;
    union { struct inotify_event alignment; char bytes[4096]; } events;
    int changed = 0;
    ssize_t size;
    while ((size = read(listing_watch_fd,events.bytes,sizeof events.bytes)) > 0) {
        for (size_t at = 0; at + sizeof(struct inotify_event) <= (size_t)size;) {
            const struct inotify_event *event = (const void *)(events.bytes+at);
            if ((event->mask & ~IN_IGNORED) && (!(event->mask & IN_ACCESS) ||
                (event->len && !(event->mask & IN_ISDIR)))) changed = 1;
            at += sizeof *event + event->len;
        }
    }
    if (size < 0 && errno != EAGAIN && errno != EINTR) changed = 1;
    if (changed) for (unsigned i = 0; i < LISTING_BUCKETS; ++i)
        for (dir_listing **slot = &listings[i]; *slot;) {
            dir_listing *l = *slot;
            if (l->watch >= 0) { *slot = l->next; listing_free(l); }
            else slot = &l->next;
        }
}

/* Caller holds listing_lock. NULL when the directory cannot be read. */
static dir_listing *listing_get(const char *dir, int load)
{
    listing_watch_drain();
    size_t length = strlen(dir);
    uint64_t key = path_key(dir, length);
    dir_listing **slot = &listings[key % LISTING_BUCKETS];
    for (dir_listing *l = *slot; l; l = l->next)
        if (l->key == key && !strcmp(l->path, dir)) { ++listing_hits; return l; }
    if (!load) return NULL;
    int watch = -1;
    if (profile_configuration(dir)) {
        if (listing_watch_fd == -2) listing_watch_fd = inotify_init1(IN_CLOEXEC|IN_NONBLOCK);
        if (listing_watch_fd < 0) return NULL;
        watch = inotify_add_watch(listing_watch_fd,dir,IN_CREATE|IN_DELETE|IN_MOVED_FROM|IN_MOVED_TO|
            IN_MODIFY|IN_ATTRIB|IN_CLOSE_WRITE|IN_ACCESS|IN_DELETE_SELF|IN_MOVE_SELF|IN_UNMOUNT);
        if (watch < 0) return NULL; /* No notifications: keep live lookups. */
    }
    DIR *d = opendir(length ? dir : "/");
    if (!d) {
        struct stat st;
        int saved_errno = errno;
        if ((void_obb_stat(dir, &st) || !S_ISDIR(st.st_mode)) && saved_errno != ENOENT && saved_errno != ENOTDIR) {
            if (watch >= 0) inotify_rm_watch(listing_watch_fd,watch);
            return NULL;
        }
    }
    dir_listing *l = (dir_listing *)calloc(1, sizeof *l);
    if (!l) { if (d) closedir(d); if (watch >= 0) inotify_rm_watch(listing_watch_fd,watch); return NULL; }
    l->watch = watch;
    int capacity = 0;
    for (unsigned index = 0;;) {
        const char *name;
        unsigned char kind;
        if (d) {
            struct dirent *e = readdir(d);
            if (!e) break;
            name = e->d_name;
            kind = e->d_type == DT_DIR ? DT_DIR : e->d_type == DT_REG ? DT_REG : DT_UNKNOWN;
        } else {
            char child[512];
            int directory = 0;
            if (void_obb_list(dir, index++, child, sizeof child, &directory, NULL)) break;
            name = child;
            kind = directory ? DT_DIR : DT_REG;
        }
        if (!strcmp(name, ".") || !strcmp(name, "..")) continue;
        if (l->count == capacity) {
            capacity = capacity ? capacity * 2 : 32;
            l->entries = (listed_entry *)realloc(l->entries, sizeof *l->entries * (size_t)capacity);
        }
        listed_entry *entry = &l->entries[l->count++];
        memset(entry, 0, sizeof *entry);
        entry->name = strdup(name);
        entry->folded = folded_hash(name);
        entry->kind = kind;
    }
    if (d) {
        for (unsigned index = 0;; ++index) {
            char child[512];
            int directory = 0;
            if (void_obb_list(dir, index, child, sizeof child, &directory, NULL)) break;
            int duplicate = 0;
            for (int i = 0; i < l->count && !duplicate; ++i) duplicate = !strcasecmp(l->entries[i].name, child);
            if (duplicate) continue;
            if (l->count == capacity) {
                capacity = capacity ? capacity * 2 : 32;
                l->entries = (listed_entry *)realloc(l->entries, sizeof *l->entries * (size_t)capacity);
            }
            listed_entry *entry = &l->entries[l->count++];
            memset(entry, 0, sizeof *entry);
            entry->name = strdup(child);
            entry->folded = folded_hash(child);
            entry->kind = directory ? DT_DIR : DT_REG;
        }
        closedir(d);
    }
    /* Preserve first-match ordering for case-colliding names. Allocation failure
     * simply retains the old linear lookup. */
    unsigned buckets = 32;
    while (buckets < (unsigned)l->count && buckets < 65536) buckets *= 2;
    l->name_buckets = malloc(buckets * sizeof *l->name_buckets);
    if (l->name_buckets) {
        l->name_bucket_count = buckets;
        for (unsigned i = 0; i < buckets; ++i) l->name_buckets[i] = -1;
        for (int i = l->count; i-- > 0;) {
            unsigned b = l->entries[i].folded % buckets;
            l->entries[i].hash_next = l->name_buckets[b];
            l->name_buckets[b] = i;
        }
    }
    l->key = key;
    l->path = strdup(dir);
    l->next = *slot;
    *slot = l;
    ++listing_loads;
    return l;
}

static listed_entry *listing_find(dir_listing *l, const char *name)
{
    uint32_t folded = folded_hash(name);
    if (open_cache_on() && l->name_buckets) {
        for (int i = l->name_buckets[folded % l->name_bucket_count]; i >= 0; i = l->entries[i].hash_next)
            if (l->entries[i].folded == folded && !strcasecmp(l->entries[i].name, name)) return &l->entries[i];
        return NULL;
    }
    for (int i = 0; i < l->count; ++i)
        if (l->entries[i].folded == folded && !strcasecmp(l->entries[i].name, name)) return &l->entries[i];
    return NULL;
}

/* A directory's contents changed through this host (created, removed, renamed). */
static void listing_forget(const char *dir)
{
    size_t length = strlen(dir);
    uint64_t key = path_key(dir, length);
    pthread_mutex_lock(&listing_lock);
    for (dir_listing **slot = &listings[key % LISTING_BUCKETS]; *slot;) {
        dir_listing *l = *slot;
        if (l->key == key && !strcmp(l->path, dir)) { *slot = l->next; listing_free(l); }
        else slot = &l->next;
    }
    pthread_mutex_unlock(&listing_lock);
}

/* A file's parent listing; a removed or renamed directory also drops its subtree. */
static void listing_forget_parent(const char *path, int subtree)
{
    archive_changed(path);
    char parent[2048];
    snprintf(parent, sizeof parent, "%s", path);
    char *slash = strrchr(parent, '/');
    if (slash) *slash = 0;
    directory_writing(parent);
    listing_forget(parent);
    if (!subtree) return;
    directory_writing(path);
    pthread_mutex_lock(&listing_lock);
    for (unsigned b = 0; b < LISTING_BUCKETS; ++b) {
        for (dir_listing **slot = &listings[b]; *slot;) {
            dir_listing *l = *slot;
            if (under(l->path, path)) { *slot = l->next; listing_free(l); }
            else slot = &l->next;
        }
    }
    pthread_mutex_unlock(&listing_lock);
}

/* 1 present (actual spelling and kind returned), 0 absent, -1 not answerable. */
static int listing_lookup(const char *dir, const char *name, char *actual, size_t cap, unsigned char *kind, int load)
{
    if (!cacheable(dir)) return -1;
    pthread_mutex_lock(&listing_lock);
    dir_listing *l = listing_get(dir, load);
    int result = -1;
    if (l) {
        listed_entry *entry = listing_find(l, name);
        result = entry != NULL;
        if (entry) {
            snprintf(actual, cap, "%s", entry->name);
            if (kind) *kind = entry->kind;
        }
    }
    pthread_mutex_unlock(&listing_lock);
    return result;
}

/* stat through the listing: archive enumeration stats every map file. */
static int cached_stat_mode(const char *path, struct stat *out, int load)
{
    char dir[2048];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash || !cacheable(path) || (under(path, game_root) && !immutable_asset(path))) { if (!load) { errno=EAGAIN; return -1; } return stat(path,out); }
    *slash = 0;
    const char *name = slash + 1;
    pthread_mutex_lock(&listing_lock);
    dir_listing *l = listing_get(dir, load);
    listed_entry *entry = l ? listing_find(l, name) : NULL;
    int result;
    if (l && !entry) {
        errno = ENOENT;
        result = -1;
    } else if (entry && entry->stat_valid) {
        *out = entry->st;
        result = 0;
    } else if (!load) {
        errno = EAGAIN;
        result = -1;
    } else {
        result = stat(path, out);
        if (result) result = void_obb_stat(path, out);
        int e = errno;
        if (!result && entry) { entry->st = *out; entry->stat_valid = 1; }
        errno = e;
    }
    pthread_mutex_unlock(&listing_lock);
    return result;
}

static int cached_stat(const char *path, struct stat *out) { return cached_stat_mode(path,out,1); }

void void_files_set_overlay(const char *dir)
{
    snprintf(overlay_root, sizeof overlay_root, "%s", dir ? dir : "");
}

/* The app's private, fast storage for derived data (program binaries). */
static char cache_root[1024];
void void_files_set_cache(const char *dir) { snprintf(cache_root, sizeof cache_root, "%s", dir ? dir : ""); }
const char *void_cache_dir(void) { return cache_root[0] ? cache_root : NULL; }

/* "[files] ..." counters for the hitch log. */
void void_files_stats(uint64_t *hits, uint64_t *loads)
{
    pthread_mutex_lock(&listing_lock);
    *hits = listing_hits; *loads = listing_loads;
    pthread_mutex_unlock(&listing_lock);
}

static void mkdirs(const char *path)
{
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') { *p = 0; mkdir(tmp, 0775); *p = '/'; }
    }
    mkdir(tmp, 0775);
}

static void add_mount(const char *win, const char *host_fmt, const char *base)
{
    mount_t *m = &mounts[mount_count++];
    m->win = win;
    snprintf(m->host, sizeof m->host, host_fmt, base);
    mkdirs(m->host);
}

static void log_languages(void);

int void_files_init(const char *game, const char *data)
{
    snprintf(game_root, sizeof game_root, "%s", game);
    snprintf(data_root, sizeof data_root, "%s", data);
    /* Installation/module-relative userdata resolves to the same selected root.
     * EXE/DLL paths stay in game; APPDATA and Documents mounts below use data. */
    add_mount("C:\\Games\\Cryostasis\\userdata", "%s", data);
    /* Longest prefixes first. */
    add_mount("C:\\Users\\Player\\AppData\\Local\\Temp", "%s/Temp", data);
    add_mount("C:\\Users\\Player\\Documents", "%s/Documents", data);
    add_mount("C:\\Users\\Player\\AppData", "%s/AppData", data);
    add_mount("C:\\Users\\Public\\Documents", "%s/PublicDocuments", data);
    add_mount("C:\\ProgramData", "%s/ProgramData", data);
    add_mount("C:\\Games\\Cryostasis", "%s", game);
    add_mount("C:", "%s/drive_c", data);
    game_zip = zm_from_env("game");
    if (game_zip) {
        mkdirs(game_root);
        void_log("[void] game archive: %zu files, sidecar %s", zm_count(game_zip), game_root);
    } else if (getenv("PORT_MOUNT_GAME") && *getenv("PORT_MOUNT_GAME")) {
        void_log("[void] game archive index %s is unreadable", getenv("PORT_MOUNT_GAME"));
        return 0;
    }
    struct stat st;
    if ((stat(game_root, &st) && void_obb_stat(game_root, &st)) || !S_ISDIR(st.st_mode)) {
        void_log("[void] game root %s is missing", game_root);
        return 0;
    }
    log_languages();
    /* The original installation supplies this empty directory. Loose copies and
     * archives can omit it; the game's save writers do not create their parent.
     * Resolve the Windows spelling first so existing saves and directory casing
     * are preserved, including a writable archive sidecar. */
    char *save_dir = void_path_to_host("C:\\Games\\Cryostasis\\Data\\Save");
    if (save_dir) {
        /* Save relocation is included in this merged patch.
         * Resolve the installation spelling before adding this more specific mount.
         * On any migration failure this run retains the installation Save root. */
        char target[4096];
        pthread_once(&file_options_once, file_options_init);
        /* Save files go to userdata for both loose folders and archive sidecars. */
        if (file_options.redirect && !ud_join(target, data_root, "Save")) {
            ud_result migration;
            const char *selected = ud_select(save_dir, target, &migration);
            void_log("[saves] root=%s migrated=%u conflicts=%u state=%s", selected,
                migration.copied, migration.conflicts, selected == target ? (migration.already ? "already" : "complete") : "fallback-old");
            if (selected == target) {
                snprintf(relocated_save_root, sizeof relocated_save_root, "%s", target);
                add_mount("C:\\Games\\Cryostasis\\Data\\Save", "%s/Save", data);
                free(save_dir);
                save_dir = void_path_to_host("C:\\Games\\Cryostasis\\Data\\Save");
                if (!save_dir) return 0;
            }
        } else void_log("[saves] userdata unavailable; retaining %s", save_dir);
        mkdirs(save_dir);
        listing_forget_parent(save_dir, 0);
        if (stat(save_dir, &st) || !S_ISDIR(st.st_mode))
            void_log("[save-directory] cannot prepare %s", save_dir);
        free(save_dir);
    }
    return 1;
}

/* Normalize a Windows path to "C:\a\b" (no trailing separator, no . or ..).
 * Returns 0 if it cannot be represented. */
static int normalize(const char *in, char *out, size_t cap)
{
    char work[1024];
    size_t n = 0;
    const char *p = in;
    if (!strncmp(p, "\\\\?\\", 4)) p += 4;
    if (((p[0] | 0x20) >= 'a' && (p[0] | 0x20) <= 'z') && p[1] == ':') {
        if (p[2] == '\\' || p[2] == '/') {
            snprintf(work, sizeof work, "C:%s", p + 2);
        } else {
            pthread_mutex_lock(&cwd_lock);
            snprintf(work, sizeof work, "%s\\%s", cwd, p + 2);
            pthread_mutex_unlock(&cwd_lock);
        }
    } else if (p[0] == '\\' || p[0] == '/') {
        snprintf(work, sizeof work, "C:%s", p);
    } else {
        pthread_mutex_lock(&cwd_lock);
        snprintf(work, sizeof work, "%s\\%s", cwd, p);
        pthread_mutex_unlock(&cwd_lock);
    }
    /* Split and rebuild. */
    char *parts[128];
    int count = 0;
    for (char *s = work; *s; ++s) if (*s == '/') *s = '\\';
    char *save = NULL;
    char *tok = strtok_r(work + 2, "\\", &save);
    while (tok) {
        if (!strcmp(tok, ".") || !*tok) {
        } else if (!strcmp(tok, "..")) {
            if (count) --count;
        } else {
            /* Windows strips trailing dots and spaces from components. */
            size_t len = strlen(tok);
            while (len > 1 && (tok[len - 1] == '.' || tok[len - 1] == ' ')) tok[--len] = 0;
            if (count == 128) return 0;
            parts[count++] = tok;
        }
        tok = strtok_r(NULL, "\\", &save);
    }
    n = (size_t)snprintf(out, cap, "C:");
    for (int i = 0; i < count; ++i) {
        n += (size_t)snprintf(out + n, n < cap ? cap - n : 0, "\\%s", parts[i]);
        if (n >= cap) return 0;
    }
    if (count == 0) snprintf(out, cap, "C:\\");
    if (strcasestr(out, "_audio")) {
        static unsigned audio_paths;
        if (audio_paths++ < 256) void_log("[audio-path] %s", out);
    }
    return 1;
}

/* Append component `name` to host path `base`, matching an existing entry
 * case-insensitively. Returns 1 if the entry exists, 0 if it does not. */
static int resolve_component(char *base, size_t cap, const char *name, unsigned char *kind, int cache_only, int directory_component)
{
    size_t len = strlen(base);
    char actual[512];
    int live_leaf = !directory_component && under(base, game_root) && !immutable_asset(base);
    int listed = live_leaf ? -1 : listing_lookup(base, name, actual, sizeof actual, kind, !cache_only);
    /* Reuse known profile directory spellings, while save/config file names,
     * misses and metadata still come from the live filesystem. */
    if (listed < 0 && directory_component && under(base,data_root)) {
        pthread_mutex_lock(&listing_lock);
        dir_listing *l = listing_get(base,!cache_only);
        listed_entry *entry = l ? listing_find(l,name) : NULL;
        if (entry && entry->kind == DT_DIR) {
            snprintf(actual,sizeof actual,"%s",entry->name);
            if (kind) *kind = DT_DIR;
            listed = 1;
        }
        pthread_mutex_unlock(&listing_lock);
    }
    if (listed >= 0) {
        snprintf(base + len, cap - len, "/%s", listed ? actual : name);
        return listed;
    }
    if (cache_only) return -1;
    if (kind) *kind = DT_UNKNOWN;
    snprintf(base + len, cap - len, "/%s", name);
    struct stat st;
    if (!lstat(base, &st)) {
        if (kind) *kind = S_ISDIR(st.st_mode) ? DT_DIR : DT_REG;
        return 1;
    }
    base[len] = 0;
    DIR *d = opendir(len ? base : "/");
    int found = 0;
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (!strcasecmp(e->d_name, name)) {
                snprintf(base + len, cap - len, "/%s", e->d_name);
                found = 1;
                break;
            }
        }
        closedir(d);
    }
    if (!found) snprintf(base + len, cap - len, "/%s", name);
    return found;
}

/* Resolution flags: the port's overlay shadows game files for reading. */
#define RESOLVE_OVERLAY 1
#define RESOLVE_CACHED_ONLY 2

static int mobile_shader_cache(const char *normalized)
{
    pthread_once(&file_options_once, file_options_init);
    if (!overlay_root[0] || !file_options.mobile_shaders) return 0;
    const char *name = strrchr(normalized, '\\');
    return name && (!strcasecmp(name + 1, "ShaderCache.pcs") || !strcasecmp(name + 1, "ShaderCache.pcs10"));
}

static const char *optional_language(void)
{
    pthread_once(&file_options_once, file_options_init);
    return file_options.legacy_language;
}

/* Only fixed language codes can become path components. Read/probe callers
 * redirect individual existing files, preserving English for incomplete packs. */
static const char *selected_language(int voice)
{
    pthread_once(&file_options_once, file_options_init);
    return voice ? file_options.voice_language : file_options.text_language;
}

static int text_language_path(const char *rest, char *out, size_t cap)
{
    static const char *const prefixes[] = {
        "\\Data\\Scripts\\text\\EN\\", "\\Data\\Textures\\Interface\\Text\\EN\\",
        "\\Data\\Sounds\\voiceover\\EN\\"
    };
    for (unsigned i = 0; i < sizeof prefixes / sizeof *prefixes; ++i) {
        const char *selected = selected_language(i == 2);
        size_t length = strlen(prefixes[i]);
        if (!strcmp(selected, "en") || strncasecmp(rest, prefixes[i], length)) continue;
        int n = snprintf(out, cap, "%s", rest);
        if (n < 0 || (size_t)n >= cap) return 0;
        out[length - 3] = selected[0] - 'a' + 'A';
        out[length - 2] = selected[1] - 'a' + 'A';
        return 1;
    }
    return 0;
}

static int language_host(const char *host)
{
    static const char *const prefixes[] = {
        "/Data/Scripts/text/", "/Data/Textures/Interface/Text/", "/Data/Sounds/voiceover/"
    };
    for (unsigned i = 0; i < sizeof prefixes / sizeof *prefixes; ++i) {
        const char *code = selected_language(i == 2);
        char path[128];
        if (!strcmp(code, "en")) continue;
        snprintf(path, sizeof path, "%s%s/", prefixes[i], code);
        if (strcasestr(host, path)) return 1;
    }
    return 0;
}

/* The path below a mount, resolved component by component under `root`.
 * Returns 1 if the leaf exists, 0 if not, with *parent_ok as below. */
static int resolve_below(char *host, size_t cap, const char *root, const char *rest, int *parent_ok,
                         unsigned char *leaf_kind, int cache_only)
{
    snprintf(host, cap, "%s", root);
    int ok = 1, leaf = 1;
    char component[512];
    if (leaf_kind) *leaf_kind = DT_DIR;
    while (*rest) {
        while (*rest == '\\') ++rest;
        if (!*rest) break;
        size_t k = 0;
        while (rest[k] && rest[k] != '\\' && k < sizeof component - 1) { component[k] = rest[k]; ++k; }
        component[k] = 0;
        rest += k;
        int last = !*rest || (rest[0] == '\\' && !rest[1]);
        if (!ok) {
            size_t len = strlen(host);
            snprintf(host + len, cap - len, "/%s", component);
            leaf = 0;
        } else {
            unsigned char kind = DT_UNKNOWN;
            int exists = resolve_component(host, cap, component, &kind, cache_only, !last);
            if (exists < 0) return -1;
            if (!exists && !last) ok = 0;
            if (last) { leaf = exists; if (leaf_kind) *leaf_kind = kind; }
        }
    }
    if (parent_ok) *parent_ok = ok;
    return ok && leaf;
}

/* Probe mandatory language assets before the first script executes. Loose files,
 * the mounted archive and OBB are all valid sources. */
static int game_asset_present(const char *relative)
{
    char rest[1024], host[2048], windows[1200];
    int n = snprintf(rest, sizeof rest, "\\%s", relative);
    if (n < 0 || n >= (int)sizeof rest) return 0;
    for (char *p = rest; *p; ++p) if (*p == '/') *p = '\\';
    int parent = 0;
    unsigned char kind = DT_UNKNOWN;
    if (overlay_root[0] && resolve_below(host, sizeof host, overlay_root, rest, &parent, &kind, 0) > 0 && kind == DT_REG)
        return 1;
    if (resolve_below(host, sizeof host, game_root, rest, &parent, &kind, 0) > 0 && kind == DT_REG) return 1;
    n = snprintf(windows, sizeof windows, "C:\\Games\\Cryostasis\\%s", relative);
    if (n < 0 || n >= (int)sizeof windows) return 0;
    if (zip_lookup(windows, NULL) == 1) return 1;
    struct stat st;
    return !void_obb_stat(windows, &st) && S_ISREG(st.st_mode);
}

/* Directory presence is only inventory, never a promise of pack completeness. */
static int language_pack_present(int voice)
{
    const char *code = selected_language(voice);
    const char *const folders[] = {"\\Data\\Scripts\\text\\", "\\Data\\Textures\\Interface\\Text\\", "\\Data\\Sounds\\voiceover\\"};
    for (unsigned i = voice ? 2 : 0; i < (voice ? 3u : 2u); ++i) {
        char rest[128], host[2048]; int parent = 0; unsigned char kind = DT_UNKNOWN;
        snprintf(rest, sizeof rest, "%s%c%c", folders[i], code[0]-'a'+'A', code[1]-'a'+'A');
        if (resolve_below(host, sizeof host, game_root, rest, &parent, &kind, 0) > 0 && kind == DT_DIR) return 1;
        char windows[1024];
        snprintf(windows, sizeof windows, "C:\\Games\\Cryostasis%s", rest);
        if (zip_lookup(windows, NULL)) return 1;
    }
    return 0;
}

int void_files_russian_text_ready(void)
{
    pthread_once(&file_options_once, file_options_init);
    return !strcmp(selected_language(0), "ru");
}

static void log_languages(void)
{
    /* First user of the options on a plain start: without this the names are still NULL. */
    pthread_once(&file_options_once, file_options_init);
    if (!strcmp(file_options.text_language, "ru") &&
        (!game_asset_present("Data/Scripts/text/RU/interface/menu.cfg") ||
         !game_asset_present("Data/Textures/Interface/Text/RU/NewFont.tga"))) {
        file_options.text_language = "en";
        void_log("[lang] text=ru unavailable (RU menu.cfg or Cyrillic NewFont.tga missing); using en");
    }
    if (!strcmp(file_options.voice_language, "ru") &&
        (!game_asset_present("Data/Sounds/voiceover/RU/voiceover_levels.fev") ||
         !game_asset_present("Data/Sounds/voiceover/RU/voiceover_levels.fsb"))) {
        file_options.voice_language = "en";
        void_log("[lang] voice=ru unavailable (RU FEV/FSB missing); using en");
    }
    void_log("[lang] text=%s (%s) voice=%s (%s)", selected_language(0),
        language_pack_present(0) ? "pack present" : "pack absent", selected_language(1),
        language_pack_present(1) ? "present" : "absent");
}

/* Startup runs before mount initialization; resolve against its explicit
 * profile so existing cache directories retain their actual spelling. */
int void_files_cache_directory(const char *profile, const char *name, char *path, size_t cap)
{
    int parent = 0;
    if (resolve_below(path, cap, profile, name, &parent, NULL, 0) < 0 || !parent) return 0;
    if (mkdir(path, 0775) && errno != EEXIST) return 0;
    struct stat st;
    return !stat(path, &st) && S_ISDIR(st.st_mode);
}

/* Converted images may supply DDS bytes for an original TGA/BMP name.
 * A DDS probe must stay a miss when only a raw TGA/BMP exists: Cryostasis
 * selects its DDS decoder from that probe, before reading the magic. */
static int alias_image_leaf(char *host, size_t cap, const char *root, const char *rest, int cache_only, int *parent_ok)
{
    const char *slash = strrchr(rest, '\\');
    const char *base = slash ? slash + 1 : rest;
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base) return 0;
    const char *alt_a = NULL, *alt_b = NULL;
    if (!strcasecmp(dot, ".dds")) return 0;
    else if (!strcasecmp(dot, ".tga")) { alt_a = ".dds"; alt_b = ".bmp"; }
    else if (!strcasecmp(dot, ".bmp")) { alt_a = ".dds"; alt_b = ".tga"; }
    else return 0;
    size_t prefix = (size_t)(dot - rest);
    const char *alts[2] = { alt_a, alt_b };
    char renamed[1024];
    char scratch[2048];
    for (int i = 0; i < 2; ++i) {
        size_t n = strlen(alts[i]);
        if (prefix + n >= sizeof renamed) continue;
        memcpy(renamed, rest, prefix);
        memcpy(renamed + prefix, alts[i], n + 1);
        int parent = 0;
        int present = resolve_below(scratch, sizeof scratch, root, renamed, &parent, NULL, cache_only);
        if (present > 0) {
            snprintf(host, cap, "%s", scratch);
            static unsigned logged;
            if (logged++ < 24) void_log("[obb-alias] %s -> %s", rest, renamed);
            if (parent_ok) *parent_ok = parent;
            return 1;
        }
    }
    return 0;
}

/* 1: the overlay has this regular file, its path is in host; 0: it does not; -1: not known without a system call. */
static int overlay_file_at(char *host, const char *rest, int cache_only)
{
    int parent = 0;
    unsigned char kind = DT_UNKNOWN;
    int present = resolve_below(host, 2048, overlay_root, rest, &parent, &kind, cache_only);
    if (present < 0) return -1;
    if (!present || kind == DT_DIR) return 0;
    static unsigned logged;
    if (__atomic_fetch_add(&logged, 1, __ATOMIC_RELAXED) < 24) void_log("[fix-layer] %s", rest);
    return 1;
}
#include "cryo_save_gather.h"

/* Windows path (UTF-8) -> host path. *exists_parent reports whether every
 * component but the last exists (ERROR_PATH_NOT_FOUND vs FILE_NOT_FOUND);
 * *leaf reports the last one: 1 present, 0 absent. */
static char *to_host_ex(const char *windows_path, int flags, int *parent_exists, int *leaf, char *normalized_out)
{
    char norm[1024];
    gather_sync();
    if (!windows_path || !normalize(windows_path, norm, sizeof norm)) return NULL;
    if (normalized_out) snprintf(normalized_out, 1024, "%s", norm);
    const mount_t *best = NULL;
    size_t best_len = 0;
    for (int i = 0; i < mount_count; ++i) {
        size_t l = strlen(mounts[i].win);
        if (!strncasecmp(norm, mounts[i].win, l) && (norm[l] == 0 || norm[l] == '\\') && l > best_len) {
            best = &mounts[i];
            best_len = l;
        }
    }
    if (!best) return NULL;
    int cache_only = (flags & RESOLVE_CACHED_ONLY) != 0;
    if (cache_only && !cacheable(best->host) && !under(best->host,data_root)) return NULL;
    char *host = (char *)malloc(2048);
    const char *rest = norm + best_len;
    /* Optional language movies keep the English originals intact. */
    char movie[1024], suffix[9] = "";
    const char *language = optional_language();
    if (language) snprintf(suffix,sizeof suffix,"_%s.bik",language);
    size_t movie_length = strlen(rest);
    if ((flags & RESOLVE_OVERLAY) && !strcmp(best->host, game_root) && language &&
        !strncasecmp(rest, "\\Content\\BinkMovies\\", 20) && movie_length > 4 && movie_length + 5 < sizeof movie &&
        !strcasecmp(rest + movie_length - 4, ".bik") && !strcasestr(rest,suffix)) {
        snprintf(movie, sizeof movie, "%.*s%s", (int)movie_length - 4, rest,suffix);
        int movie_parent = 0;
        if (resolve_below(host, 2048, game_root, movie, &movie_parent, NULL, cache_only) > 0) {
            if (parent_exists) *parent_exists = movie_parent;
            if (leaf) *leaf = 1;
            return host;
        }
    }
    pthread_once(&file_options_once, file_options_init);
    if (file_options.redirect && !strcmp(best->host, game_root)) {
        const char *file = rest;
        while (*file == '\\') ++file;
        static const char *const writable[] = {"config.cfg", "journal.cfg", "ai.log", "errors.log", "physics.log", "render.log"};
        for (unsigned i = 0; i < sizeof writable / sizeof *writable; ++i) {
            if (strcasecmp(file, writable[i])) continue;
            char relative[128];
            snprintf(relative, sizeof relative, "Game\\%s", writable[i]);
            int parent = 0;
            int present = resolve_below(host, 2048, data_root, relative, &parent, NULL, cache_only);
            if (present < 0) { free(host); return NULL; }
            if (parent_exists) *parent_exists = parent;
            if (leaf) *leaf = present;
            return host;
        }
    }
    if (mobile_shader_cache(norm)) {
        const char *name = !strcasecmp(strrchr(norm, '\\') + 1, "ShaderCache.pcs10") ? "ShaderCache.pcs10" : "ShaderCache.pcs";
        char relative[80];
        snprintf(relative, sizeof relative, "ShaderCache-mobile-v3\\%s", name);
        int parent = 0;
        int present = resolve_below(host, 2048, data_root, relative, &parent, NULL, cache_only);
        if (present < 0) { free(host); return NULL; }
        if (parent_exists) *parent_exists = parent;
        if (leaf) *leaf = present;
        return host;
    }
    int overlay = (flags & RESOLVE_OVERLAY) && overlay_root[0] && !strcmp(best->host, game_root) && *rest;
    char translated[1024];
    if ((flags & RESOLVE_OVERLAY) && !strcmp(best->host, game_root) &&
        text_language_path(rest, translated, sizeof translated)) {
        int parent = 0;
        unsigned char kind = DT_UNKNOWN;
        int layered = overlay ? overlay_file_at(host, translated, cache_only) : 0;
        if (layered < 0) { free(host); return NULL; }
        if (layered) {
            if (parent_exists) *parent_exists = 1;
            if (leaf) *leaf = 1;
            return host;
        }
        int found = resolve_below(host, 2048, game_root, translated, &parent, &kind, cache_only);
        if (found < 0) { free(host); return NULL; }
        if (!found && !cache_only && alias_image_leaf(host, 2048, game_root, translated, 0, &parent)) {
            found = 1; kind = DT_REG;
        }
        if (found && kind == DT_REG) {
            static unsigned logged;
            if (__atomic_fetch_add(&logged, 1, __ATOMIC_RELAXED) < 24)
                void_log("[text-language] %s -> %s", rest, host);
            if (parent_exists) *parent_exists = parent;
            if (leaf) *leaf = 1;
            return host;
        }
        /* The translation in the mounted archive goes before every English file: absent here, the callers take it from the ZIP. */
        const zm_entry *archived = game_zip ? zm_find(game_zip, translated) : NULL;
        if (archived && !(archived->flags & ZM_SIDECAR)) {
            if (parent_exists) *parent_exists = parent;
            if (leaf) *leaf = 0;
            return host;
        }
    }
    /* A regular file of the overlay replaces the installation's for reading. */
    if (overlay) {
        int layered = overlay_file_at(host, rest, cache_only);
        if (layered < 0) { free(host); return NULL; }
        if (layered) {
            if (parent_exists) *parent_exists = 1;
            if (leaf) *leaf = 1;
            return host;
        }
    }
    int ok = 1;
    int present = resolve_below(host, 2048, best->host, rest, &ok, NULL, cache_only);
    if (present < 0) { free(host); return NULL; }
    if (!present && !cache_only && !strcmp(best->host, game_root) && rest && rest[0]) {
        int alias_parent = ok;
        if (alias_image_leaf(host, 2048, best->host, rest, cache_only, &alias_parent)) {
            if (parent_exists) *parent_exists = alias_parent;
            if (leaf) *leaf = 1;
            return host;
        }
    }
    if (!present && !strcmp(best->host, game_root)) {
        static unsigned misses;
        unsigned count = __atomic_add_fetch(&misses, 1u, __ATOMIC_RELAXED);
        if (count <= 128 || io_trace_on()) void_log("[obb-miss] %s -> %s", norm, host);
        /* Past the cap only the total is written, each time it has doubled. */
        else if (count == 129 || !(count & (count - 1u))) void_log("[obb-miss] total %u missing files so far, only the first 128 are named (CRYO_IO_TRACE=1 names all)", count);
    }
    if (parent_exists) *parent_exists = ok;
    if (leaf) *leaf = present;
    return host;
}

static char *to_host(const char *windows_path, int *parent_exists, char *normalized_out)
{
    return to_host_ex(windows_path, 0, parent_exists, NULL, normalized_out);
}

static int zip_any(const zm_entry *e, void *user) { (void)e; (void)user; return 1; }

static int language_alias_request(const char *path)
{
    const char *game = path ? strcasestr(path, "Cryostasis") : NULL;
    if (!game) return 0;
    const char *rest = game + strlen("Cryostasis");
    char translated[1024];
    if (text_language_path(rest, translated, sizeof translated)) return 1;
    const char *language = optional_language();
    size_t n = strlen(rest);
    if (!language || !strcasestr(rest, "BinkMovies") || n <= 4 || strcasecmp(rest + n - 4, ".bik")) return 0;
    char suffix[16];
    snprintf(suffix, sizeof suffix, "_%s.bik", language);
    return !strcasestr(rest, suffix);
}

static int zip_lookup(const char *windows_path, const zm_entry **entry)
{
    static const char game_mount[] = "C:\\Games\\Cryostasis";
    const size_t length = sizeof game_mount - 1;
    char norm[1024];
    if (!game_zip || !windows_path || !normalize(windows_path, norm, sizeof norm) ||
        strncasecmp(norm, game_mount, length) || (norm[length] && norm[length] != '\\')) return 0;
    const char *rest = norm + length;
    const zm_entry *e = NULL;
    char alternate[1024], relative[1024];

    /* Localized files may be stored in the archive rather than its writable sidecar. */
    if (text_language_path(rest, relative, sizeof relative)) {
        int n = snprintf(alternate, sizeof alternate, "%.*s%s", (int)length, norm, relative);
        if (n > 0 && (size_t)n < sizeof alternate) {
            e = zm_find(game_zip, alternate + length);
            if (e && !(e->flags & ZM_SIDECAR)) { if (entry) *entry = e; return 1; }
            if (zm_list(game_zip, relative, zip_any, NULL)) return 2;
        }
    }
    const char *language = optional_language();
    size_t rest_n = strlen(rest);
    char suffix[16] = "";
    if (language) snprintf(suffix, sizeof suffix, "_%s.bik", language);
    if (language && !strncasecmp(rest, "\\Content\\BinkMovies\\", 20) && rest_n > 4 &&
        !strcasecmp(rest + rest_n - 4, ".bik") && !strcasestr(rest, suffix)) {
        int n = snprintf(alternate, sizeof alternate, "%.*s%.*s%s", (int)length, norm,
                         (int)rest_n - 4, rest, suffix);
        if (n > 0 && (size_t)n < sizeof alternate) {
            e = zm_find(game_zip, alternate + length);
            if (e && !(e->flags & ZM_SIDECAR)) { if (entry) *entry = e; return 1; }
        }
    }
    e = zm_find(game_zip, rest);
    if (e) {
        if (e->flags & ZM_SIDECAR) return 0;
        if (entry) *entry = e;
        return 1;
    }
    return zm_list(game_zip, rest, zip_any, NULL) ? 2 : 0;
}

static void zip_stat(const zm_entry *e, struct stat *st)
{
    memset(st, 0, sizeof *st);
    st->st_mode = e ? S_IFREG | 0444 : S_IFDIR | 0755;
    if (e) st->st_size = (off_t)e->size;
    if (e) {
        st->st_mtim.tv_sec = (time_t)(e->time / 1000u);
        st->st_mtim.tv_nsec = (long)(e->time % 1000u) * 1000000L;
        st->st_atim = st->st_ctim = st->st_mtim;
    }
}

static int zip_copy_to_sidecar(const char *windows_path, char *host)
{
    const zm_entry *e = NULL;
    int kind = zip_lookup(windows_path, &e);
    if (kind == 2) { mkdirs(host); return 0; }
    if (kind != 1) return -1;
    struct stat existing;
    if (!stat(host, &existing)) return 0;
    char parent[2048], temporary[2048];
    snprintf(parent, sizeof parent, "%s", host);
    char *slash = strrchr(parent, '/');
    if (slash) { *slash = 0; mkdirs(parent); }
    snprintf(temporary, sizeof temporary, "%s.zmi-part", host);
    int fd = open(temporary, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0664);
    if (fd < 0) return -1;
    uint8_t buffer[65536];
    uint64_t done = 0;
    int result = 0;
    while (done < e->size) {
        size_t chunk = (size_t)(e->size - done < sizeof buffer ? e->size - done : sizeof buffer);
        long long got = zm_pread(game_zip, e, buffer, chunk, done);
        if (got <= 0) { result = -1; break; }
        long long offset = 0;
        while (offset < got) {
            ssize_t written = write(fd, buffer + offset, (size_t)(got - offset));
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) { result = -1; break; }
            offset += written;
        }
        if (result) break;
        done += (uint64_t)got;
    }
    if (close(fd)) result = -1;
    if (result || rename(temporary, host)) { unlink(temporary); return -1; }
    return 0;
}

uint8_t *void_files_read_game(const char *relative, size_t *size)
{
    CRYO_LS_SITE("file.read", 0, 0);
    CRYO_LS_SCOPE(CLS_READ, 0);
    char windows[1024];
    int n = snprintf(windows, sizeof windows, "C:\\Games\\Cryostasis\\%s", relative);
    if (n < 0 || n >= (int)sizeof windows) { errno = ENAMETOOLONG; return NULL; }
    for (char *p = windows; *p; ++p) if (*p == '/') *p = '\\';
    int leaf = 0, parent = 0, base_leaf = 0, base_parent = 0, error = ENOENT;
    char *base = to_host_ex(windows, 0, &base_parent, &base_leaf, NULL);
    char *host = to_host_ex(windows, RESOLVE_OVERLAY, &parent, &leaf, NULL);
    char profile_game[1100];
    snprintf(profile_game, sizeof profile_game, "%s/Game", data_root);
    int redirected_profile = host && file_options.redirect && under(host, profile_game);
    int localized_request = language_alias_request(windows);
    int resolver_replacement = host && leaf && ((base && strcmp(host, base) != 0) || redirected_profile ||
        (game_zip && under(host, game_root) && base_leaf && !localized_request));
    uint8_t *data = NULL;
    /* This helper feeds anonymous script views. Mirror CreateFile precedence:
     * explicit overlay/language replacements, mounted ZIP, OBB, then loose files. */
    if (resolver_replacement && host && leaf) {
        FILE *f = CRYO_LS_CALL(CLS_OPEN, fopen(host, "rb"));
        long length = -1;
        if (f && !fseek(f, 0, SEEK_END)) length = ftell(f);
        if (f && length >= 0 && !fseek(f, 0, SEEK_SET) && (data = (uint8_t *)malloc(length ? (size_t)length : 1)) &&
            fread(data, 1, (size_t)length, f) == (size_t)length) *size = (size_t)length;
        else { error = f ? EIO : errno; free(data); data = NULL; }
        if (f) fclose(f);
    }
    if (!data && !resolver_replacement) {
        const zm_entry *e = NULL;
        if (zip_lookup(windows, &e) == 1) {
            error = EIO;
            data = (uint8_t *)malloc(e->size ? (size_t)e->size : 1);
            for (uint64_t done = 0; data && done < e->size;) {
                long long got = zm_pread(game_zip, e, data + done, (size_t)(e->size - done), done);
                if (got > 0) done += (uint64_t)got;
                else { free(data); data = NULL; }
            }
            if (data) *size = (size_t)e->size;
        }
    }
    if (!data && !resolver_replacement) {
        void *packed = NULL;
        if (!void_obb_read(windows, &packed, size) && packed) data = (uint8_t *)packed;
    }
    if (!data && host && leaf) {
        FILE *f = CRYO_LS_CALL(CLS_OPEN, fopen(host, "rb"));
        long length = -1;
        if (f && !fseek(f, 0, SEEK_END)) length = ftell(f);
        if (f && length >= 0 && !fseek(f, 0, SEEK_SET) && (data = (uint8_t *)malloc(length ? (size_t)length : 1)) &&
            fread(data, 1, (size_t)length, f) == (size_t)length) *size = (size_t)length;
        else { error = f ? EIO : errno; free(data); data = NULL; }
        if (f) fclose(f);
    }
    (void)base_leaf;
    (void)base_parent;
    free(base);
    free(host);
    if (!data) errno = error;
    loadstat.bytes = data ? *size : 0;
    return data;
}

char *void_path_to_host(const char *windows_path) { return to_host(windows_path, NULL, NULL); }

/* The overlay's twin of an installation directory, for merged listings. */
static char *overlay_dir(const char *windows_dir)
{
    char norm[1024];
    if (!overlay_root[0] || !normalize(windows_dir, norm, sizeof norm)) return NULL;
    static const char game_mount[] = "C:\\Games\\Cryostasis";
    size_t l = sizeof game_mount - 1;
    if (strncasecmp(norm, game_mount, l) || (norm[l] && norm[l] != '\\')) return NULL;
    char *host = (char *)malloc(2048);
    int parent_ok = 0;
    unsigned char kind = DT_UNKNOWN;
    if (!resolve_below(host, 2048, overlay_root, norm + l, &parent_ok, &kind, 0) || kind == DT_REG) {
        free(host);
        return NULL;
    }
    return host;
}

uint32_t void_cwd_get(char *out, uint32_t cap)
{
    pthread_mutex_lock(&cwd_lock);
    uint32_t n = (uint32_t)snprintf(out, cap, "%s", cwd);
    pthread_mutex_unlock(&cwd_lock);
    return n;
}

int void_cwd_set(const char *windows_path)
{
    char norm[1024];
    if (!normalize(windows_path, norm, sizeof norm)) return 0;
    char *host = to_host(norm, NULL, NULL);
    struct stat st;
    int ok = host && (!stat(host, &st) || !void_obb_stat(norm, &st)) && S_ISDIR(st.st_mode);
    free(host);
    if (!ok) return 0;
    pthread_mutex_lock(&cwd_lock);
    snprintf(cwd, sizeof cwd, "%s", norm);
    pthread_mutex_unlock(&cwd_lock);
    return 1;
}

uint32_t void_errno_to_win32(int e)
{
    switch (e) {
    case ENOENT: return ERROR_FILE_NOT_FOUND_;
    case ENOTDIR: return ERROR_PATH_NOT_FOUND_;
    case EACCES: case EPERM: case EROFS: return ERROR_ACCESS_DENIED_;
    case EEXIST: return ERROR_FILE_EXISTS_;
    case ENOMEM: return ERROR_NOT_ENOUGH_MEMORY_;
    case EBADF: return ERROR_INVALID_HANDLE_;
    case EINVAL: return ERROR_INVALID_PARAMETER_;
    case ENOSPC: return 112u;          /* ERROR_DISK_FULL */
    case ENOTEMPTY: return 145u;       /* ERROR_DIR_NOT_EMPTY */
    default: return ERROR_ACCESS_DENIED_;
    }
}

/* ----------------------------------------------------------- file objects */
typedef struct {
    int fd;
    uint32_t granted_access;
    uint64_t opened_ns;
    int write_error;
    int std_stream;       /* 0 none, 1 stdin, 2 stdout, 3 stderr */
    int is_dir;
    int ahead_regular_readonly;
    char *host_path;
    int delete_on_close;
    char line[512];       /* buffered guest console output */
    size_t line_len;
    unsigned keep_times;
    struct timespec kept_times[2]; /* SetFileTime(-1) suppresses this handle's updates */
    int packed;
    uint64_t bias, packed_size, position;
    int asset;            /* read-only game file: `position` is the file position, the descriptor's own is never used */
    int audio_trace;      /* audio_io_log applies */
    unsigned bank;        /* sound bank that is read ahead (cryo_bank_warm.h), or 0 */
    int kept_log;         /* n > 0: the descriptor may belong to kept_logs[n - 1] below */
    cryo_read_ahead ahead;
    int planned;          /* plain read of unchanging game data: asset_give_back() may have the descriptor */
    struct asset_blob *blob; /* the whole file is in memory and there is no descriptor yet: see file_real() */
    uint32_t hits;        /* reads answered from memory that the statistics do not know yet: read_counted() */
    uint64_t hit_bytes;
    char *save_temp;      /* a save that is being written: the file that will get the name host_path, see save_commit() */
    int save_check;       /* CRYO_SAVE_GATHER & 4: descriptor + 1 of the same save written piece by piece */
    int lazy;             /* a save slot that nobody has looked into yet: opened at the first use, see file_real() */
    pthread_mutex_t lock;
} file_t;

#include "cryo_asset_cache.h"

/* The descriptor of a handle; one that was served from memory so far, or not used at all, opens the file now. */
static int file_real(file_t *f)
{
    pthread_mutex_lock(&f->lock);
    if (f->blob || f->lazy) {
        do { f->fd = open(f->host_path, O_RDONLY | O_CLOEXEC); } while (f->fd < 0 && errno == EINTR);
        if (f->blob) asset_blob_put(f->blob);
        __atomic_store_n(&f->blob, NULL, __ATOMIC_RELEASE);
        __atomic_store_n(&f->lazy, 0, __ATOMIC_RELEASE);
    }
    int fd = f->fd;
    pthread_mutex_unlock(&f->lock);
    return fd;
}

static int file_is_asset(const file_t *f)
{
    return !f->packed && f->ahead_regular_readonly && !(f->granted_access & 0x50000006u) && f->host_path &&
        under(f->host_path, game_root) && !strcasestr(f->host_path, "/Save/") && !strcasestr(f->host_path, "/userdata/");
}

static int audio_file_trace(file_t *f)
{
    return f && f->audio_trace;
}

static void audio_io_log(file_t *f, const char *operation, uint64_t offset, uint32_t requested, int64_t result)
{
    static unsigned records;
    if (audio_file_trace(f) && records++ < 512)
        void_log("[audio-io] handle=%08X %s offset=%llu request=%u result=%lld error=%u",
            f->fd, operation, (unsigned long long)offset, requested, (long long)result, (unsigned)void_get_last_error());
}

static int file_restore_kept_times(file_t *f)
{
    if (!f->keep_times) return 0;
    struct timespec times[2] = { {0, UTIME_OMIT}, {0, UTIME_OMIT} };
    for (unsigned i = 0; i < 2; ++i) if (f->keep_times & (1u << i)) times[i] = f->kept_times[i];
    int result;
    do { result = futimens(f->fd, times); } while (result && errno == EINTR);
    return result;
}

static void listing_forget_parent(const char *path, int subtree);

static void kept_log_sync(const file_t *f);
static int file_stat(file_t *f, struct stat *st)
{
    kept_log_sync(f);
    if (f->blob) file_real(f);
    if (f->packed) {
        memset(st, 0, sizeof *st);
        st->st_mode = S_IFREG | 0444;
        st->st_size = (off_t)f->packed_size;
        return 0;
    }
    if (f->is_dir && f->fd < 0) {
        memset(st, 0, sizeof *st);
        st->st_mode = S_IFDIR | 0755;
        return 0;
    }
    return fstat(f->fd, st);
}

/* The game writes config.cfg and journal.cfg line by line: open, GetFileSize, seek to that size, write, close. On 2026-12-24
 * the size came back wrong right after the line before it had been written (Pixel, Android 17, shared storage), the next
 * line went over the head of journal.cfg, and the leftover ("Journal pages ===") makes the game run journal.cfg for ever
 * at every start. Measured with this check: the size was 0 after the first line of config.cfg
 * in 2 of 18 starts (REPORT_T6.md). So the end of the last writes is kept for two seconds and is used,
 * with a line in the log, when the storage reports less. A truncation, deletion or rename forgets it. */
#define WRITE_END_KEEP_NS 2000000000ull
static struct write_end { char path[256]; int64_t end; uint64_t at; } write_ends[8];
static pthread_mutex_t write_ends_lock = PTHREAD_MUTEX_INITIALIZER;
static void write_ends_forget(void)
{
    pthread_mutex_lock(&write_ends_lock);
    memset(write_ends, 0, sizeof write_ends);
    pthread_mutex_unlock(&write_ends_lock);
}
static void write_end_note(const file_t *f, int fd)
{
    off_t end = lseek(fd, 0, SEEK_CUR);
    if (end <= 0 || !f->host_path || strlen(f->host_path) >= sizeof write_ends[0].path) return;
    pthread_mutex_lock(&write_ends_lock);
    struct write_end *slot = &write_ends[0];
    for (int i = 0; i < 8; ++i) {
        if (!strcmp(write_ends[i].path, f->host_path)) { slot = &write_ends[i]; break; }
        if (write_ends[i].at < slot->at) slot = &write_ends[i];
    }
    if (strcmp(slot->path, f->host_path)) { strcpy(slot->path, f->host_path); slot->end = 0; }
    if (end > slot->end) slot->end = end;
    slot->at = void_perf_now_ns();
    pthread_mutex_unlock(&write_ends_lock);
}
static int64_t write_end_known(const file_t *f, int64_t size)
{
    int64_t end = size;
    if (!f->host_path || f->packed || f->asset || f->kept_log) return size;
    pthread_mutex_lock(&write_ends_lock);
    for (int i = 0; i < 8; ++i)
        if (write_ends[i].end > size && !strcmp(write_ends[i].path, f->host_path) &&
            void_perf_now_ns() - write_ends[i].at < WRITE_END_KEEP_NS) end = write_ends[i].end;
    pthread_mutex_unlock(&write_ends_lock);
    if (end != size)
        void_log("[io] stale size %lld of %s, the last write ended at %lld", (long long)size, f->host_path, (long long)end);
    return end;
}

/* As file_stat, for callers that need nothing but the size. */
static int file_size(file_t *f, struct stat *st)
{
    pthread_mutex_lock(&f->lock);
    int kept = f->blob != NULL;
    if (kept) { memset(st, 0, sizeof *st); st->st_mode = S_IFREG; st->st_size = f->blob->size; }
    pthread_mutex_unlock(&f->lock);
    if (kept) return 0;
    if (file_stat(f, st)) return -1;
    if (S_ISREG(st->st_mode)) st->st_size = (off_t)write_end_known(f, st->st_size);
    return 0;
}

/* The engine opens render.log (and errors.log), appends one line and closes it about 1200 times per level load. Through FUSE that is
 * about 2 ms a line, and each round also threw away the read-ahead of every open file. One descriptor outlives those
 * handles; one guest handle at a time uses it. The lines go through a queue with its own thread (cryo_logq.h,
 * CRYO_LOG_ASYNC=0: to the file at once), which a crash and the end of the process empty first. Any other use of the
 * file (delete, rename, copy, truncate, a reader) empties the queue and makes the record forget the file. */
#include "cryo_logq.h"
#define KEPT_LOGS 2
static const char *const kept_log_names[KEPT_LOGS] = { "render.log", "errors.log" };   /* errors.log: about 80 lines per load */
typedef struct {
    pthread_mutex_t lock;
    char *host;
    int fd;
    uint32_t access;
    int busy, off;
    int shared;             /* a second handle was open at the same time: no queue for this file, it may write too */
    off_t end;              /* the size of the file including what waits: asking the file would wait for the writer */
    logq queue;
} kept_log_t;
#define KEPT_LOG_INIT { PTHREAD_MUTEX_INITIALIZER, NULL, -1, 0, 0, 0, 0, 0, LOGQ_INIT }
static kept_log_t kept_logs[KEPT_LOGS] = { KEPT_LOG_INIT, KEPT_LOG_INIT };

void void_files_log_flush(void)
{
    gather_rescue();
    for (int i = 0; i < KEPT_LOGS; ++i) logq_drain_limited(&kept_logs[i].queue, 500);
}

static int kept_log_index(const char *leaf)
{
    for (int i = 0; i < KEPT_LOGS; ++i) if (!strcasecmp(leaf, kept_log_names[i])) return i == 1 && file_options.errors_sync ? -1 : i;
    return -1;
}

static int kept_log_owns(const file_t *f)
{
    return f->kept_log && __atomic_load_n(&kept_logs[f->kept_log - 1].fd, __ATOMIC_ACQUIRE) == f->fd;
}

/* A busy descriptor stays with its handle, which then closes it as usual. */
static void kept_log_drop(kept_log_t *k)
{
    int fd = k->fd;
    logq_wait(&k->queue, 1);
    __atomic_store_n(&k->fd, -1, __ATOMIC_RELEASE);
    if (fd >= 0 && !k->busy) close(fd);
    k->busy = 0;
    free(k->host);
    k->host = NULL;
}

static void kept_log_forget(const char *host)
{
    for (kept_log_t *k = kept_logs; host && k < kept_logs + KEPT_LOGS; ++k) {
        if (__atomic_load_n(&k->fd, __ATOMIC_ACQUIRE) < 0) continue;
        pthread_mutex_lock(&k->lock);
        size_t n = strlen(host);
        if (k->host && !strncasecmp(k->host, host, n) && (!k->host[n] || k->host[n] == '/')) kept_log_drop(k);
        pthread_mutex_unlock(&k->lock);
    }
}

/* The kept descriptor for this open, at offset 0, or -1 for a normal open. */
static int kept_log_take(kept_log_t *k, const char *host, uint32_t access, int append)
{
    int fd = -1;
    pthread_mutex_lock(&k->lock);
    if (!(access & 0x50000006u)) k->off = 1;
    if (k->host && !strcmp(k->host, host)) {
        if (!append || k->off || k->access != access) kept_log_drop(k);
        else if (!k->busy && lseek(k->fd, 0, SEEK_SET) == 0) {
            fd = k->fd;
            k->busy = 1;
        } else {
            logq_drain(&k->queue);
            k->shared = 1;
        }
    }
    pthread_mutex_unlock(&k->lock);
    return fd;
}

/* 1: this open gets the kept descriptor, without a wait for the storage. */
static int kept_log_waiting(const char *windows_path, uint32_t access)
{
    const char *name = windows_path ? strrchr(windows_path, '\\') : NULL;
    int index = kept_log_index(name ? name + 1 : windows_path ? windows_path : "");
    if (index < 0) return 0;
    kept_log_t *k = &kept_logs[index];
    pthread_mutex_lock(&k->lock);
    int waiting = k->host && k->fd >= 0 && !k->busy && !k->shared && !k->off && k->access == access;
    pthread_mutex_unlock(&k->lock);
    return waiting;
}

static void kept_log_keep(int index, file_t *f, off_t size)
{
    kept_log_t *k = &kept_logs[index];
    pthread_mutex_lock(&k->lock);
    if (!k->off && !k->host && (k->host = strdup(f->host_path))) {
        k->access = f->granted_access;
        k->end = size;
        k->shared = 0;
        k->busy = 1;
        f->kept_log = index + 1;
        __atomic_store_n(&k->fd, f->fd, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&k->lock);
}

/* For everything that looks at the file itself through the handle. */
static void kept_log_sync(const file_t *f)
{
    if (kept_log_owns(f)) logq_drain(&kept_logs[f->kept_log - 1].queue);
}

/* A line of the log. The handle's position and the file's size are those of a finished write. */
static ssize_t kept_log_write(file_t *f, const void *text, size_t n)
{
    kept_log_t *k = &kept_logs[f->kept_log - 1];
    ssize_t put = -1;
    pthread_mutex_lock(&k->lock);
    int owned = kept_log_owns(f);
    off_t at = !owned ? -1 : fcntl(f->fd, F_GETFL) & O_APPEND ? k->end : lseek(f->fd, 0, SEEK_CUR);
    if (at >= 0 && !k->shared && !f->keep_times && logq_put(&k->queue, f->fd, text, n, at)) {
        lseek(f->fd, at + (off_t)n, SEEK_SET);
        put = (ssize_t)n;
    } else {
        if (owned) logq_drain(&k->queue);
        put = write(f->fd, text, n);
        int e = errno;
        at = lseek(f->fd, 0, SEEK_CUR) - (put > 0 ? put : 0);
        errno = e;
    }
    if (owned && put > 0 && at + put > k->end) k->end = at + put;
    pthread_mutex_unlock(&k->lock);
    return put;
}

/* 1: the descriptor stays open for the next line. */
static int kept_log_return(file_t *f)
{
    if (!f->kept_log) return 0;
    kept_log_t *k = &kept_logs[f->kept_log - 1];
    pthread_mutex_lock(&k->lock);
    int kept = k->fd == f->fd;
    if (kept) k->busy = 0;
    pthread_mutex_unlock(&k->lock);
    return kept;
}

/* The engine reads its files in pieces of a few bytes, 2.9 million in one load: the counters that all threads share are
 * told every 1024 reads and at the end. With the file's lock. */
static void read_counts_out(file_t *f)
{
    if (!f->hits) return;
    cryo_ls_read_hits(f->hits, f->hit_bytes);
    void_perf_add_calls(VOID_PERF_FILE_READ, f->hits, f->hit_bytes);
    f->hits = 0;
    f->hit_bytes = 0;
}
static inline void read_counted(file_t *f, uint32_t bytes)
{
    f->hit_bytes += bytes;
    if (++f->hits >= 1024) read_counts_out(f);
}

static int save_busy;        /* one save at a time is written beside its slot */

/* The game looks neither at the result of a write nor at that of the close. But it opens the finished .dat again, by name, for
 * reading and writing, to fill in the number of steps for the loading bar (4 bytes at offset 4), and if that fails it runs its
 * script process_unabletosave. So after a save that could not be written this one open fails. It also must not succeed: the
 * four bytes would go into the old save.
 * A fault of the game on that way out (sub_4ED700): it clears GAME_READY before it writes and forgets to set it again, and
 * without it `exec` does nothing until the next good save or load. So it is set here, as it is when the file cannot be created. */
#define GAME_READY 0x006BA120u
/* The recovery path must still work when allocating the save buffer failed. */
static struct { pthread_mutex_t lock; char path[4096 + 256]; int error; } save_failed = { PTHREAD_MUTEX_INITIALIZER, {0}, 0 };

static void save_failed_set(const char *path, int error)
{
    pthread_mutex_lock(&save_failed.lock);
    snprintf(save_failed.path, sizeof save_failed.path, "%s", path ? path : "");
    save_failed.error = error;
    pthread_mutex_unlock(&save_failed.lock);
}

static int save_failed_take(const char *path)
{
    pthread_mutex_lock(&save_failed.lock);
    int error = save_failed.error && !strcmp(save_failed.path, path) ? save_failed.error : 0;
    if (error) save_failed.error = 0;
    pthread_mutex_unlock(&save_failed.lock);
    return error;
}

/* The save is complete: it takes the place of the slot's file. After an error the slot keeps what it had. */
static int save_commit(file_t *f)
{
    char *temp = __atomic_exchange_n(&f->save_temp, NULL, __ATOMIC_ACQ_REL);
    if (!temp) return 0;
    uint32_t pieces = 0, calls = 0;
    int e = gather_end(f, &pieces, &calls);
    /* A direct write after gather_stop can fail too. EFAULT only rejects the caller's buffer. */
    if (!e && f->write_error != EFAULT) e = f->write_error;
    if (f->save_check) {
        int check = f->save_check - 1, whole = open(temp, O_RDONLY | O_CLOEXEC), same = whole >= 0;
        static uint8_t a[65536], b[65536];
        long long size = 0;
        for (ssize_t n = 1; same && n > 0; size += n > 0 ? n : 0) {
            n = pread(whole, a, sizeof a, size);
            same = n >= 0 && pread(check, b, sizeof b, size) == n && !memcmp(a, b, (size_t)n);
        }
        if (whole >= 0) close(whole);
        close(check);
        f->save_check = 0;
        void_log("[save] check of %s: %lld bytes, both ways %s", f->host_path, size, same ? "EQUAL" : "DIFFERENT");
    }
    const char *test = getenv("CRYO_SAVE_TEST_FAIL");                /* test: the name of a .dat that never can be written */
    if (!e && test && *test && !strcasecmp(test, strrchr(f->host_path, '/') + 1)) e = ENOSPC;
    /* Check for deferred errors (notably ENOSPC) before replacing the slot. */
    if (!e && file_restore_kept_times(f)) e = errno;
    while (!e && fdatasync(f->fd) < 0) {
        if (errno != EINTR) e = errno;
    }
    /* FUSE may report a failed flush only on the last close. Even a failed
     * close consumes the fd on Android, so never retry or close it twice. */
    if (close(f->fd) < 0 && !e) e = errno;
    f->fd = -1;
    if (!e && rename(temp, f->host_path)) e = errno;
    if (e) { f->write_error = e; unlink(temp); save_failed_set(f->host_path, e); }
    if (cryo_pl_save_written) cryo_pl_save_written(f->host_path, -1, f->opened_ns, e);
    __atomic_store_n(&save_busy, 0, __ATOMIC_RELEASE);
    void_log("[save] %s: %u writes gathered into %u%s%s", f->host_path, pieces, calls, e ? ", FAILED, the old file stays: " : "", e ? strerror(e) : "");
    free(temp);
    return e;
}

static void file_destroy(void_object *o)
{
    file_t *f = (file_t *)o->data;
    pthread_mutex_lock(&f->lock);
    read_counts_out(f);
    if (f->blob) { asset_blob_put(f->blob); f->blob = NULL; }
    save_commit(f);
    if (f->fd >= 0 && !f->std_stream) {
        file_restore_kept_times(f);
        if (kept_log_return(f)) goto released;
        if (f->planned && !f->delete_on_close && asset_give_back(f->host_path, f->fd)) goto released;
        if ((f->granted_access & 0x40000002u) && cryo_pl_save_written)
            cryo_pl_save_written(f->host_path, f->fd, f->opened_ns, f->write_error);
        close(f->fd);
    }
    if (f->delete_on_close && f->host_path &&
        !cryo_potato_block(f->host_path, "delete-on-close")) unlink(f->host_path);
    /* A written file's size and times changed under its cached listing. */
    if (f->host_path && (f->delete_on_close || (f->granted_access & 0x50000006u)))
        listing_forget_parent(f->host_path, 0);
released:
    free(f->ahead.data);
    free(f->host_path);
    pthread_mutex_unlock(&f->lock);
    pthread_mutex_destroy(&f->lock);
}

static uint32_t file_handle(int fd, const char *host_path, int std_stream)
{
    void_object *o = void_object_new(VOID_OBJ_FILE, sizeof(file_t));
    file_t *f = (file_t *)o->data;
    f->fd = fd;
    f->std_stream = std_stream;
    f->host_path = host_path ? strdup(host_path) : NULL;
    f->audio_trace = host_path && strcasestr(host_path, "_audio");
    pthread_mutex_init(&f->lock, NULL);
    o->destroy = file_destroy;
    o->signaled = 1;
    return void_handle_new(o);
}

/* The object alone. What a gathered file holds back is not in the file yet. */
static file_t *file_peek(uint32_t h)
{
    void_object *o = void_handle_get(h, VOID_OBJ_FILE);
    return o ? (file_t *)o->data : NULL;
}

static file_t *file_get(uint32_t h)
{
    file_t *f = file_peek(h);
    if (gather_is(f)) gather_sync();
    if (f && __atomic_load_n(&f->lazy, __ATOMIC_ACQUIRE)) file_real(f);
    return f;
}

/* From here on every write goes to the file at once: its descriptor or a mapping of it is in other hands. */
static void gather_stop(file_t *f)
{
    if (!gather_is(f)) return;
    int e = gather_end(f, NULL, NULL);
    if (e) f->write_error = e;
}

/* The storage may be slow (0.7 s for one large write on a phone): the other guest threads run meanwhile. */
static void gather_write_out(uint32_t h)
{
    uint32_t retained = void_handle_dup(h);   /* another thread may close the handle meanwhile */
    void_blocking_begin();
    gather_sync();
    if (file_options.save_slow) usleep((useconds_t)file_options.save_slow * 1000);
    void_blocking_end();
    if (retained) void_handle_close(retained);
}

/* CloseHandle, before it lets go of the file: 0, or the error of a save that could not be written. */
uint32_t void_file_closing(uint32_t h)
{
    void_object *o = void_handle_get(h, VOID_OBJ_FILE);
    file_t *f = o ? o->data : NULL;
    if (!f || !__atomic_load_n(&f->save_temp, __ATOMIC_ACQUIRE)) return 0;
    /* A duplicated handle can still write. Only the last close publishes the slot.
     * file_destroy also commits if the last reference is internal to the host. */
    if (o->refs > 1) return 0;
    uint32_t retained = void_handle_dup(h);
    void_blocking_begin();
    int e = save_commit(f);
    void_blocking_end();
    if (retained) void_handle_close(retained);
    return e ? void_errno_to_win32(e) : 0;
}

int void_file_host_fd(uint32_t h)
{
    __atomic_store_n(&read_untracked_writes, 1, __ATOMIC_SEQ_CST);
    file_t *f = file_get(h);
    if (f) gather_stop(f);
    return f ? file_real(f) : -1;
}

/* A handle on an unchanging small file without touching the storage, or 0. */
static uint32_t file_from_blob(const char *host, uint32_t access, asset_blob *b)
{
    uint32_t h = file_handle(-1, host, 0);
    file_t *f = file_get(h);
    f->granted_access = access;
    f->ahead_regular_readonly = f->asset = 1;
    __atomic_add_fetch(&asset_stats.small, 1, __ATOMIC_RELAXED);
    __atomic_store_n(&f->blob, b, __ATOMIC_RELEASE);
    return h;
}

static uint32_t std_handles[3];

void void_files_std_init(void)
{
    std_handles[0] = file_handle(0, NULL, 1);
    std_handles[1] = file_handle(1, NULL, 2);
    std_handles[2] = file_handle(2, NULL, 3);
}

#define GENERIC_READ_ 0x80000000u
#define GENERIC_WRITE_ 0x40000000u
#define FILE_WRITE_DATA_ 0x0002u
#define FILE_APPEND_DATA_ 0x0004u
#define CREATE_NEW_ 1u
#define CREATE_ALWAYS_ 2u
#define OPEN_EXISTING_ 3u
#define OPEN_ALWAYS_ 4u
#define TRUNCATE_EXISTING_ 5u
#define FILE_FLAG_DELETE_ON_CLOSE_ 0x04000000u
#define FILE_FLAG_BACKUP_SEMANTICS_ 0x02000000u

/* Only this guest writer's CreateFile is redirected. Other guest threads still
 * read the committed PCS while the original serializer yields for file I/O. */
static _Thread_local char mobile_cache_pending[2048];
static int mobile_cache_flush_busy;

extern int void_machine_is_owned(void);

static int mobile_cache_string(uint32_t string, uint32_t maximum)
{
    if (!void_vm_readable(string, 12)) return 0;
    uint32_t data = MEM32(string), count = MEM32(string + 4), capacity = MEM32(string + 8);
    if (!count || count > maximum || count > capacity || !void_vm_readable(data, count * 2)) return 0;
    for (uint32_t i = 0; i < count; ++i)
        if ((MEM16(data + i * 2) == 0) != (i == count - 1)) return 0;
    return 1;
}

int void_bioshock_mobile_cache(uint32_t cache)
{
    static const char name[] = "ShaderCache.pcs";
    if (!void_machine_is_owned() || !mobile_shader_cache("\\ShaderCache.pcs") ||
        !void_vm_readable(cache, 40) || MEM32(cache + 32) ||
        !mobile_cache_string(cache + 20, sizeof name) || MEM32(cache + 24) != sizeof name) return 0;
    uint32_t text = MEM32(cache + 20);
    for (unsigned i = 0; i < sizeof name; ++i) {
        unsigned a = MEM16(text + i * 2), b = (unsigned char)name[i];
        if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
        if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
        if (a != b) return 0;
    }
    return 1;
}

static unsigned mobile_cache_compact(uint32_t count, unsigned char out[5])
{
    unsigned used = 1;
    out[0] = (unsigned char)(count & 63); count >>= 6;
    if (count) out[0] |= 64;
    while (count) {
        out[used++] = (unsigned char)((count & 127) | (count > 127 ? 128 : 0)); count >>= 7;
    }
    return used;
}

static uint32_t mobile_cache_snapshot(uint32_t cache, uint32_t *serialized)
{
    uint32_t records = MEM32(cache), count = MEM32(cache + 4);
    if (!count || count > 100000 || count > MEM32(cache + 8) || !void_vm_readable(records, count * 36)) return 0;
    uint64_t bytes = 40 + (uint64_t)count * 36 + ((MEM32(cache + 24) * 2 + 3) & ~3u), stream = 4;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t record = records + i * 36, value = MEM32(record + 32);
        if (!mobile_cache_string(record + 4, 2048) || !void_vm_readable(value, 12)) return 0;
        uint32_t size = MEM32(value), code = MEM32(value + 8), chars = MEM32(record + 8);
        if (!size || (size & 3) || size > 1024 * 1024 || !void_vm_readable(code, size)) return 0;
        unsigned char compact[5];
        bytes += ((chars * 2 + 3) & ~3u) + 12 + size;
        stream += mobile_cache_compact(chars, compact) + chars * 2 + 24 + size;
        if (bytes > 128u * 1024 * 1024 || stream > 128u * 1024 * 1024) return 0;
    }
    uint32_t snapshot = void_galloc((uint32_t)bytes);
    if (!snapshot) return 0;
    memcpy(GPTR(snapshot), GPTR(cache), 40);
    uint32_t rows = snapshot + 40, cursor = rows + count * 36;
    MEM32(snapshot) = rows; MEM32(snapshot + 8) = count;
    MEM32(snapshot + 12) = 0; MEM32(snapshot + 16) = 0; /* Save0 iterates the array, not hash buckets. */
    uint32_t name_bytes = MEM32(cache + 24) * 2;
    memcpy(GPTR(cursor), GPTR(MEM32(cache + 20)), name_bytes);
    MEM32(snapshot + 20) = cursor; MEM32(snapshot + 28) = MEM32(cache + 24);
    cursor += (name_bytes + 3) & ~3u;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t from = records + i * 36, to = rows + i * 36, value = MEM32(from + 32);
        uint32_t key_bytes = MEM32(from + 8) * 2, size = MEM32(value);
        memcpy(GPTR(to), GPTR(from), 36);
        memcpy(GPTR(cursor), GPTR(MEM32(from + 4)), key_bytes);
        MEM32(to + 4) = cursor; MEM32(to + 12) = MEM32(from + 8);
        cursor += (key_bytes + 3) & ~3u;
        memcpy(GPTR(cursor), GPTR(value), 12); MEM32(to + 32) = cursor;
        memcpy(GPTR(cursor + 12), GPTR(MEM32(value + 8)), size);
        MEM32(cursor + 8) = cursor + 12; cursor += 12 + size;
    }
    *serialized = (uint32_t)stream;
    return snapshot;
}

static int mobile_cache_equal(int fd, off_t *offset, const void *expected, size_t size)
{
    unsigned char buffer[4096];
    while (size) {
        size_t part = size < sizeof buffer ? size : sizeof buffer;
        ssize_t got = pread(fd, buffer, part, *offset);
        if (got < 0 && errno == EINTR) continue;
        if (got != (ssize_t)part || memcmp(buffer, expected, part)) return 0;
        *offset += (off_t)part; expected = (const unsigned char *)expected + part; size -= part;
    }
    return 1;
}

static int mobile_cache_verify(int fd, uint32_t snapshot, uint32_t expected_bytes)
{
    struct stat st;
    if (fstat(fd, &st) || st.st_size != expected_bytes) return 0;
    uint32_t version = 13, count = MEM32(snapshot + 4), records = MEM32(snapshot);
    off_t offset = 0;
    if (!mobile_cache_equal(fd, &offset, &version, 4)) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t row = records + i * 36, chars = MEM32(row + 8), value = MEM32(row + 32);
        unsigned char compact[5];
        unsigned length = mobile_cache_compact(chars, compact);
        if (!mobile_cache_equal(fd, &offset, compact, length) ||
            !mobile_cache_equal(fd, &offset, GPTR(MEM32(row + 4)), chars * 2) ||
            !mobile_cache_equal(fd, &offset, GPTR(row + 16), 16) ||
            !mobile_cache_equal(fd, &offset, GPTR(value), 8) ||
            !mobile_cache_equal(fd, &offset, GPTR(MEM32(value + 8)), MEM32(value))) return 0;
    }
    return offset == st.st_size;
}

void void_bioshock_mobile_cache_flush(uint32_t cache)
{
    int saved_errno = errno;
    if (!void_bioshock_mobile_cache(cache) || !MEM32(cache + 36) || !MEM32(cache + 4)) return;
    static unsigned skipped;
    if (__atomic_exchange_n(&mobile_cache_flush_busy, 1, __ATOMIC_ACQUIRE)) {
        if (__atomic_fetch_add(&skipped, 1, __ATOMIC_RELAXED) < 4) void_log("[mobile-cache] flush busy; original clear continues");
        errno = saved_errno; return;
    }
    uint32_t last_error = void_get_last_error(), bytes = 0, snapshot = mobile_cache_snapshot(cache, &bytes);
    int parent = 0, fd = -1, pending_created = 0, committed = 0;
    char *target = snapshot ? to_host_ex("ShaderCache.pcs", 0, &parent, NULL, NULL) : NULL;
    if (target && parent && strlen(target) + sizeof ".pending-XXXXXX" <= sizeof mobile_cache_pending) {
        snprintf(mobile_cache_pending, sizeof mobile_cache_pending, "%s.pending-XXXXXX", target);
        fd = mkstemp(mobile_cache_pending);
        if (fd >= 0) {
            pending_created = 1;
            void_regs saved;
            void_regs_save(&saved);
#ifdef RECOMP_X87_WINDOW
            double window[RECOMP_X87_SLOTS]; int64_t integers[RECOMP_X87_SLOTS]; int sp = g_fp_sp;
            memcpy(window, g_st_win, sizeof window); memcpy(integers, g_st_i64_win, sizeof integers);
#endif
            uint32_t compression = 0;
            (void)void_call_guest_this(0x10AF7060u, snapshot, 1, &compression);
#ifdef RECOMP_X87_WINDOW
            g_fp_sp = sp;
            memcpy(g_st_win, window, sizeof window); memcpy(g_st_i64_win, integers, sizeof integers);
#endif
            void_regs_load(&saved);
            /* EAX is not success: the original writer also returns 1 on open failure. */
            if (mobile_cache_verify(fd, snapshot, bytes) && !fsync(fd)) {
                int close_error = close(fd); fd = -1;
                if (!close_error && !rename(mobile_cache_pending, target)) committed = 1;
            }
        }
    }
    if (fd >= 0) close(fd);
    if (!committed && pending_created) unlink(mobile_cache_pending);
    mobile_cache_pending[0] = 0;
    if (!committed && __atomic_fetch_add(&skipped, 1, __ATOMIC_RELAXED) < 4)
        void_log("[mobile-cache] flush skipped; committed PCS preserved");
    free(target);
    if (snapshot) void_gfree(snapshot); /* Interior pointers belong to this one blob; never Clear(snapshot). */
    void_set_last_error(last_error); errno = saved_errno;
    __atomic_store_n(&mobile_cache_flush_busy, 0, __ATOMIC_RELEASE);
}

static void mobile_cache_redirect_write(char **host, const char *normalized, int write)
{
    if (!*host || !write || !mobile_cache_pending[0]) return;
    const char *name = strrchr(normalized, '\\');
    if (mobile_shader_cache(normalized) &&
        name && !strcasecmp(name + 1, "ShaderCache.pcs")) {
        free(*host); *host = strdup(mobile_cache_pending);
    }
}

/* The original Save menu writes "SavedGameFile = autosave.dat" into quicksave.save although the world lies in
 * quicksave.dat. A slot's own files always carry the name of its .save, so a read of the wrong name goes there:
 * only when the .save read last names exactly the requested file, or when the requested file is missing and
 * quicksave.save names it. Every other name is served as asked. */
static pthread_mutex_t save_pair_lock = PTHREAD_MUTEX_INITIALIZER;
static char save_pair_last[4096];

static int save_leaf_path(const char *normalized, const char *host, const char *ext,
                          char *directory, size_t directory_size, char *leaf, size_t leaf_size)
{
    static const char prefix[] = "C:\\Games\\Cryostasis\\Data\\Save\\";
    if (!normalized || strncasecmp(normalized, prefix, sizeof prefix - 1)) return 0;
    const char *name = normalized + sizeof prefix - 1;
    if (!*name || strchr(name, '\\') || strchr(name, '/') || strstr(name, "..")) return 0;
    size_t n = strlen(name), e = strlen(ext);
    if (n <= e || n >= leaf_size || strcasecmp(name + n - e, ext)) return 0;
    const char *slash = strrchr(host ? host : "", '/');
    if (!slash || (size_t)(slash - host) >= directory_size) return 0;
    memcpy(directory, host, (size_t)(slash - host));
    directory[slash - host] = 0;
    memcpy(leaf, name, n + 1);
    return 1;
}

static void save_pair_record(const char *normalized, const char *host)
{
    char directory[4096], leaf[256];
    if (!save_leaf_path(normalized, host, ".save", directory, sizeof directory, leaf, sizeof leaf)) return;
    pthread_mutex_lock(&save_pair_lock);
    snprintf(save_pair_last, sizeof save_pair_last, "%s", host);
    pthread_mutex_unlock(&save_pair_lock);
}

/* 1 when the .save text names `leaf` as its world or picture. */
static int save_text_names(const char *save_path, const char *leaf)
{
    FILE *f = fopen(save_path, "rb");
    if (!f) return 0;
    char line[512];
    int named = 0;
    while (!named && fgets(line, sizeof line, f)) {
        char *value = strchr(line, '=');
        if (!value) continue;
        *value++ = 0;
        line[strcspn(line, " \t")] = 0;
        value += strspn(value, " \t\"");
        value[strcspn(value, "\r\n\"")] = 0;
        for (size_t n = strlen(value); n && (value[n - 1] == ' ' || value[n - 1] == '\t'); ) value[--n] = 0;
        named = (!strcasecmp(line, "SavedGameFile") || !strcasecmp(line, "SavedGameShot")) && !strcasecmp(value, leaf);
    }
    fclose(f);
    return named;
}

static int save_pair_eligible(const char *normalized)
{
    char directory[2], leaf[256];
    return save_leaf_path(normalized, "/save", ".dat", directory, sizeof directory, leaf, sizeof leaf) ||
           save_leaf_path(normalized, "/save", ".bmp", directory, sizeof directory, leaf, sizeof leaf);
}

/* A save slot's .dat that is written from the start: the descriptor of the file beside it, -1 with errno, or -2: open it
 * the ordinary way. */
static int save_open(const char *normalized, const char *host, uint32_t access_wanted, uint32_t disposition, uint32_t flags, char **temp, int *existed)
{
    char directory[4096], leaf[256], path[4200];
    struct stat st;
    if (!(file_options.save_gather & 1) || access_wanted != 0x40000000u || disposition != 2u || (flags & 0xE6000000u) ||
        !save_leaf_path(normalized, host, ".dat", directory, sizeof directory, leaf, sizeof leaf)) return -2;
    int there = !lstat(host, &st);
    if (there && !S_ISREG(st.st_mode)) { errno = EACCES; return -1; }
    if (there ? access(host, W_OK) : errno != ENOENT) return -1;
    if (__atomic_exchange_n(&save_busy, 1, __ATOMIC_ACQ_REL)) { errno = EBUSY; return -1; }
    snprintf(path, sizeof path, "%s/saving.tmp", directory);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0664);
    int e = errno;
    if (fd >= 0 && !(*temp = strdup(path))) { close(fd); unlink(path); fd = -1; e = ENOMEM; }
    if (fd < 0) {
        __atomic_store_n(&save_busy, 0, __ATOMIC_RELEASE);
        errno = e;
        return -1;   /* A failed temporary open must never fall back to truncating the slot. */
    }
    *existed = there;
    save_failed_set(NULL, 0);
    return fd;
}

/* Returns 1 with the slot's own file in `selected` when the requested name is the wrong one. */
static int save_pair_resolve(const char *normalized, const char *host, char *selected,
                             size_t selected_size, struct stat *selected_stat)
{
    char directory[4096], leaf[256], last[4096], quick[4200];
    const char *ext = strrchr(normalized, '.');
    if (!ext || (strcasecmp(ext, ".dat") && strcasecmp(ext, ".bmp")) ||
        !save_leaf_path(normalized, host, ext, directory, sizeof directory, leaf, sizeof leaf)) return 0;
    pthread_mutex_lock(&save_pair_lock);
    snprintf(last, sizeof last, "%s", save_pair_last);
    pthread_mutex_unlock(&save_pair_lock);
    snprintf(quick, sizeof quick, "%s/quicksave.save", directory);
    size_t directory_n = strlen(directory);
    const char *source = NULL;
    if (last[0] && !strncasecmp(last, directory, directory_n) && last[directory_n] == '/' && save_text_names(last, leaf)) source = last;
    else if (access(host, F_OK) && save_text_names(quick, leaf)) source = quick;
    if (!source) return 0;
    struct stat st;
    if (snprintf(selected, selected_size, "%.*s%s", (int)(strlen(source) - 5), source, ext) >= (int)selected_size ||
        stat(selected, &st) || !S_ISREG(st.st_mode) || !strcasecmp(selected, host)) return 0;
    if (selected_stat) *selected_stat = st;
    return 1;
}

/* Host side of CreateFile: runs with the guest machine released, so it only
 * touches host state; *error is the thread's next last-error value. */
static uint32_t create_file(const char *path, uint32_t access, uint32_t disposition, uint32_t flags, uint32_t *error)
{
    *error = 0;
    if (!path || !*path) { *error = ERROR_PATH_NOT_FOUND_; return WIN_INVALID_HANDLE; }
    if (!strncasecmp(path, "\\\\.\\", 4) || !strcasecmp(path, "CONOUT$") || !strcasecmp(path, "CONIN$")) {
        void_log("[void] CreateFile(%s): device paths are not supported", path);
        *error = ERROR_FILE_NOT_FOUND_;
        return WIN_INVALID_HANDLE;
    }
    int write = (access & (GENERIC_WRITE_ | FILE_WRITE_DATA_ | FILE_APPEND_DATA_ | 0x10000000u)) != 0;
    int read = (access & (GENERIC_READ_ | 0x0001u | 0x10000000u)) != 0 || !write;
    int oflags = O_CLOEXEC | (write ? (read ? O_RDWR : O_WRONLY) : O_RDONLY);
    switch (disposition) {
    case CREATE_NEW_: oflags |= O_CREAT | O_EXCL; break;
    case CREATE_ALWAYS_: oflags |= O_CREAT | O_TRUNC; break;
    case OPEN_EXISTING_: break;
    case OPEN_ALWAYS_: oflags |= O_CREAT; break;
    case TRUNCATE_EXISTING_: oflags |= O_TRUNC; break;
    default:
        *error = ERROR_INVALID_PARAMETER_;
        return WIN_INVALID_HANDLE;
    }
    int parent_ok = 0, leaf = -1;
    int plain_read = !write && disposition == OPEN_EXISTING_;
    int flags_special = (flags & (FILE_FLAG_DELETE_ON_CLOSE_ | FILE_FLAG_BACKUP_SEMANTICS_)) != 0;
    char normalized[1024];
    char *host = to_host_ex(path, plain_read ? RESOLVE_OVERLAY : 0, &parent_ok, &leaf, normalized);
    /* Potato views are restricted to the installation's exact config/init paths.
     * Even writable config handles are anonymous; the player's file is untouched. */
    pthread_once(&file_options_once, file_options_init);
    char profile_game[1100];
    snprintf(profile_game, sizeof profile_game, "%s/Game", data_root);
    int user_config = host && file_options.redirect && under(host, profile_game);
    int overlay_file = host && overlay_root[0] && under(host, overlay_root);
    char overlay_relative[1024];
    const char *relative = NULL;
    if (user_config) relative = host + strlen(profile_game);
    else if (overlay_file) {
        static const char game_prefix[] = "C:\\Games\\Cryostasis\\";
        if (!strncasecmp(normalized, game_prefix, sizeof game_prefix - 1)) {
            snprintf(overlay_relative, sizeof overlay_relative, "%s", normalized + sizeof game_prefix - 1);
            for (char *p = overlay_relative; *p; ++p) if (*p == '\\') *p = '/';
            relative = overlay_relative;
        }
    } else if (host && under(host, game_root)) relative = host + strlen(game_root);
    while (relative && (*relative == '/' || *relative == '\\')) ++relative;
    if (host && (under(host, game_root) || user_config || overlay_file) && relative) {
        extern int cryo_potato_file(const char *, int, int);
        int config_mutation = (write || (oflags & (O_CREAT | O_TRUNC)) ||
                               (flags & FILE_FLAG_DELETE_ON_CLOSE_)) &&
                              cryo_potato_block(host, "CreateFile");
        int potato_fd = (write && strcasecmp(relative, "config.cfg")) ? -1 :
            cryo_potato_file(relative, (oflags & O_TRUNC) != 0,
                                       (access & FILE_APPEND_DATA_) && !(access & FILE_WRITE_DATA_));
        if (potato_fd >= 0) {
            uint32_t h = file_handle(potato_fd, host, 0);
            file_get(h)->granted_access = access;
            free(host);
            return h;
        }
        /* Even absent/unreadable config or memfd failure must not reach real open. */
        if (plain_read && host && (under(host, game_root) || overlay_file)) {
            extern int cryo_menu_script_file(const char *);
            int patched_fd = cryo_menu_script_file(relative);
            if (patched_fd >= 0) {
                uint32_t h = file_handle(patched_fd, host, 0);
                file_get(h)->granted_access = access;
                free(host);
                return h;
            }
        }
        if (config_mutation) {
            int sink = open("/dev/null", O_RDWR | O_CLOEXEC);
            if (sink >= 0) {
                uint32_t h = file_handle(sink, host, 0);
                file_get(h)->granted_access = access;
                free(host);
                return h;
            }
            free(host);
            *error = ERROR_ACCESS_DENIED_;
            return WIN_INVALID_HANDLE;
        }
    }
    mobile_cache_redirect_write(&host, normalized, write);
    if (plain_read && host && save_pair_eligible(normalized)) {
        char selected[8192];
        if (save_pair_resolve(normalized, host, selected, sizeof selected, NULL)) {
            void_log("[save-alias] %s -> %s (name of its .save)", normalized, selected);
            free(host);
            host = strdup(selected);
            if (!host) { *error = ERROR_NOT_ENOUGH_MEMORY_; return WIN_INVALID_HANDLE; }
        }
    }
    const char *language = optional_language();
    char suffix[9] = "";
    if (language) snprintf(suffix,sizeof suffix,"_%s.bik",language);
    int localized_request = language_alias_request(normalized);
    int replacement = host && ((game_zip && plain_read && leaf == 1 && under(host, game_root) &&
        (!localized_request || language_host(host))) ||
        (plain_read && language_host(host) && leaf == 1) || (relocated_save_root[0] && under(host, relocated_save_root)) || (user_config && leaf == 1) || mobile_shader_cache(normalized) || (overlay_root[0] && under(host, overlay_root)) ||
        (language && leaf == 1 && strcasestr(host, "/Content/BinkMovies/") && strcasestr(host,suffix)));
    const zm_entry *archived = NULL;
    /* The player's config.cfg is written anew, not on top of the archive's copy. */
    int archived_kind = replacement || (user_config && write) ? 0 : zip_lookup(path, &archived);
    if (archived_kind == 1 && disposition == CREATE_NEW_) {
        free(host);
        *error = ERROR_FILE_EXISTS_;
        return WIN_INVALID_HANDLE;
    }
    if (archived_kind && (write || (oflags & O_TRUNC))) {
        if (zip_copy_to_sidecar(path, host)) {
            *error = void_errno_to_win32(errno);
            free(host);
            return WIN_INVALID_HANDLE;
        }
        archived_kind = 0;
    }
    if (archived_kind == 1 && !write && !(oflags & O_TRUNC)) {
        VLOG("[void] CreateFile(%s) -> archive entry, %llu bytes", path, (unsigned long long)archived->size);
        *error = disposition == OPEN_ALWAYS_ ? ERROR_ALREADY_EXISTS_ : 0;
        uint32_t h = file_handle(dup(zm_fd(game_zip)), host, 0);
        file_t *f = file_get(h);
        f->granted_access = access;
        f->packed = 1;
        f->bias = archived->offset;
        f->packed_size = archived->size;
        return h;
    }
    if (plain_read && archived_kind == 2 && (flags & FILE_FLAG_BACKUP_SEMANTICS_)) {
        uint32_t h = file_handle(-1, host, 0);
        file_t *f = file_get(h);
        f->granted_access = access;
        f->is_dir = 1;
        free(host);
        return h;
    }
    if (plain_read && !replacement) {
        const char *packed_path = host && under(host, game_root) ? host : path;
        obb_file packed;
        if (!void_obb_lookup(packed_path, &packed)) {
            uint32_t h = file_handle(packed.fd, host, 0);
            file_t *f = file_get(h);
            f->granted_access = access;
            f->packed = 1;
            f->bias = packed.bias;
            f->packed_size = packed.size;
            free(host);
            return h;
        }
        if (host && (flags & FILE_FLAG_BACKUP_SEMANTICS_)) {
            struct stat st;
            if (!void_obb_stat(packed_path, &st) && S_ISDIR(st.st_mode)) {
                uint32_t h = file_handle(-1, host, 0);
                file_t *f = file_get(h);
                f->granted_access = access;
                f->is_dir = 1;
                free(host);
                return h;
            }
        }
    }
    if (!host) { *error = ERROR_PATH_NOT_FOUND_; return WIN_INVALID_HANDLE; }
    const char *leaf_name = strrchr(host, '/');
    int log_append = 0;
    int log_index = user_config && leaf_name ? kept_log_index(leaf_name + 1) : -1;
    if (log_index >= 0) {
        log_append = write && (disposition == OPEN_ALWAYS_ || disposition == OPEN_EXISTING_) &&
                     !(flags & FILE_FLAG_DELETE_ON_CLOSE_);
        int kept = kept_log_take(&kept_logs[log_index], host, access, log_append);
        if (kept >= 0) {
            uint32_t h = file_handle(kept, host, 0);
            file_t *f = file_get(h);
            f->granted_access = access;
            f->kept_log = log_index + 1;
            free(host);
            *error = disposition == OPEN_ALWAYS_ ? ERROR_ALREADY_EXISTS_ : 0;
            return h;
        }
    }
    if (write || (oflags & (O_CREAT | O_TRUNC))) archive_changed(host);
    if (oflags & O_TRUNC) write_ends_forget();
    /* A listed directory answers the loose-file probes without a lookup. */
    char parent[2048];
    snprintf(parent, sizeof parent, "%s", host);
    char *slash = strrchr(parent, '/');
    if (slash) *slash = 0;
    int listed = slash && cacheable(parent);
    if (listed && (!parent_ok || (!leaf && !(oflags & O_CREAT)))) {
        *error = parent_ok ? ERROR_FILE_NOT_FOUND_ : ERROR_PATH_NOT_FOUND_;
        VLOG("[void] CreateFile(%s -> %s) failed: not listed", path, host);
        free(host);
        return WIN_INVALID_HANDLE;
    }
    if (write || (oflags & (O_CREAT | O_TRUNC)) || (flags & FILE_FLAG_DELETE_ON_CLOSE_))
        directory_writing(parent);
    if ((oflags & O_CREAT) && !write) oflags = (oflags & ~O_ACCMODE) | O_RDWR;
    unsigned char known_kind = DT_UNKNOWN;
    char known_name[512];
    int known_regular = open_cache_on() && plain_read && immutable_asset(host) && !directory_written(host) && slash &&
        listing_lookup(parent, slash + 1, known_name, sizeof known_name, &known_kind, 0) == 1 &&
        known_kind == DT_REG;
    /* Every autosave asks three times for every slot from 100 on whether its .save exists: open, and close at once.
     * The answer needs no open file; a caller that reads gets it at the first call with the handle. */
    char save_dir[4096], save_name[256];
    if ((file_options.save_gather & 2) && plain_read && !replacement && !(flags & 0xE6000000u) &&
        save_leaf_path(normalized, host, ".save", save_dir, sizeof save_dir, save_name, sizeof save_name)) {
        struct stat slot;
        if (!stat(host, &slot) && S_ISREG(slot.st_mode) && (slot.st_mode & 0444)) {
            uint32_t h = file_handle(-1, host, 0);
            file_t *f = file_peek(h);
            f->granted_access = access;
            f->ahead_regular_readonly = 1;
            f->lazy = 1;
            save_pair_record(normalized, host);
            free(host);
            *error = 0;
            return h;
        }
    }
    /* Open first: OPEN_ALWAYS/CREATE_ALWAYS still report an existing file. */
    int existed = 0, created = 0, fd = -1;
    char *save_temp = NULL;
    int beside = write ? save_open(normalized, host, access, disposition, flags, &save_temp, &existed) : -2;
    int beside_error = beside == -1 ? errno : 0;
    if (write && disposition == 3 && (access & 0xC0000000u) == 0xC0000000u && (beside_error = save_failed_take(host))) {
        beside = -1;
        if (void_vm_writable(GAME_READY, 1) && !MEM8(GAME_READY)) MEM8(GAME_READY) = 1;
    }
    if (known_regular && !replacement && !flags_special && asset_cache_on()) {
        asset_opened(host);
        asset_blob *b = asset_blob_find(host);
        if (!b && asset_keep_at_once(host)) b = asset_blob_fill(host, &fd);
        if (b) {
            asset_clear(b);
            uint32_t h = file_from_blob(host, access, b);
            free(host);
            *error = 0;
            return h;
        }
        if (fd < 0) fd = asset_take(host);
    }
    if (beside > -2) {
        fd = beside;
        errno = beside_error;
    } else if (fd >= 0) {
        /* Opened ahead of the game. */
    } else if (oflags & O_CREAT) {
        if (!(oflags & O_EXCL)) {
            fd = open(host, oflags & ~(O_CREAT | O_TRUNC), 0664);
            if (fd >= 0) {
                existed = 1;
                if ((oflags & O_TRUNC) && ftruncate(fd, 0)) { int e = errno; close(fd); fd = -1; errno = e; }
            } else if (errno == ENOENT) {
                fd = open(host, oflags | O_EXCL, 0664);
                created = fd >= 0;
            }
        } else {
            fd = open(host, oflags, 0664);
            created = fd >= 0;
        }
    } else {
        fd = open(host, oflags, 0664);
    }
    if (fd < 0 && (errno == EISDIR || errno == EACCES) && (flags & FILE_FLAG_BACKUP_SEMANTICS_))
        fd = open(host, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0) {
        int e = errno;
        uint32_t code = void_errno_to_win32(e);
        if (e == ENOENT && !parent_ok) code = ERROR_PATH_NOT_FOUND_;
        if (e == EISDIR) code = ERROR_ACCESS_DENIED_;
        VLOG("[void] CreateFile(%s -> %s) failed: %s", path, host, strerror(e));
        free(host);
        *error = code;
        return WIN_INVALID_HANDLE;
    }
    struct stat st;
    /* d_type identifies regular immutable assets without another FUSE request.
     * Symlinks, unknown types, writers, saves and settings still use fstat. */
    int stat_ok = known_regular;
    if (known_regular) { memset(&st, 0, sizeof st); st.st_mode = S_IFREG; }
    else stat_ok = !fstat(fd, &st);
    int is_dir = stat_ok && S_ISDIR(st.st_mode);
    if (is_dir && !(flags & FILE_FLAG_BACKUP_SEMANTICS_)) {
        close(fd);
        free(host);
        *error = ERROR_ACCESS_DENIED_;
        return WIN_INVALID_HANDLE;
    }
    if (write || created) listing_forget(parent);
    /* Keep the already allocated destination until rename, even under memory pressure. */
    uint32_t h = file_handle(fd, save_temp ? NULL : host, 0);
    file_t *f = file_get(h);
    if (save_temp) f->host_path = host;
    f->granted_access = access;
    f->is_dir = is_dir;
    f->ahead_regular_readonly = stat_ok && S_ISREG(st.st_mode) && (oflags & O_ACCMODE) == O_RDONLY;
    f->asset = file_is_asset(f);
    f->planned = f->asset && known_regular && !replacement && !flags_special && asset_cache_on();
    if (f->granted_access & 0x40000002u) f->opened_ns = void_perf_now_ns();
    else if (plain_read) {
        save_pair_record(normalized, host);
        if (cryo_pl_save_read) cryo_pl_save_read(host);
    }
    if (plain_read && !is_dir && file_options.bank_warm) {
        unsigned bank = bank_warm_opened(host);
        if (bank_map_on && f->asset) f->bank = bank;
    }
    if (flags & FILE_FLAG_DELETE_ON_CLOSE_) f->delete_on_close = 1;
    if (log_append && stat_ok && S_ISREG(st.st_mode)) kept_log_keep(log_index, f, st.st_size);
    if (save_temp) {
        gather_begin(f, fd);
        if (file_options.save_gather & 4) {
            char path[4200];
            snprintf(path, sizeof path, "%s.check", save_temp);
            f->save_check = open(path, O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0664) + 1;
            if (f->save_check) unlink(path);
        }
        __atomic_store_n(&f->save_temp, save_temp, __ATOMIC_RELEASE);
    }
    if (replacement && plain_read) {
        static unsigned shader_reads;
        if (__atomic_fetch_add(&shader_reads, 1, __ATOMIC_RELAXED) < 8)
            void_log("[port-overlay] read %s -> %s", normalized, host);
    }
    VLOG("[void] CreateFile(%s) -> %s handle %08X", path, host, h);
    if (!save_temp) free(host);
    *error = (existed && (disposition == CREATE_ALWAYS_ || disposition == OPEN_ALWAYS_)) ? ERROR_ALREADY_EXISTS_ : 0;
    return h;
}

#define K32 "kernel32.dll"

void void_machine_offer_audio(void);   /* threads.c */
static uint32_t create_file_guest(char *path)
{
    /* Still on the guest machine: boundary state never takes the file mutex. */
    if (cryo_ls_path(path)) void_cryo_loadstat_poll(1);
    if (asset_cache_on()) asset_load_poll();
    CRYO_LS_SITE("file.open", 0, 0);
    CRYO_LS_SCOPE(CLS_OPEN, 0);
    cryo_ls_scope loadstat_audio __attribute__((cleanup(cryo_ls_finish))) = {0};
    if (loadstat.start && (cryo_ls_audio_path(path) ||
        (MEM32(g_esp) >= 0x0A000000u && MEM32(g_esp) < 0x0B000000u) ||
        (MEM32(g_esp) >= 0x0C000000u && MEM32(g_esp) < 0x0D000000u)))
        loadstat_audio = (cryo_ls_scope){loadstat.start, 0, 0, CLS_FMOD};
    uint32_t access = ARG(1), disposition = ARG(4), flags = ARG(5), error = 0;
    uint64_t start = void_perf_now_ns();
    /* Cached loose-file misses do no I/O; do not hand the whole guest to another thread for each probe. */
    if (path && *path && strncasecmp(path, "\\\\.\\", 4) &&
        strcasecmp(path, "CONOUT$") && strcasecmp(path, "CONIN$") &&
        disposition == OPEN_EXISTING_ && !(access & (GENERIC_WRITE_ | FILE_WRITE_DATA_ | FILE_APPEND_DATA_ | 0x10000000u))) {
        int parent_ok = 0, leaf = 1;
        char cached_norm[1024];
        char *known = to_host_ex(path, RESOLVE_OVERLAY | RESOLVE_CACHED_ONLY, &parent_ok, &leaf, cached_norm);
        int missing = known && !leaf;
        /* In memory whole: neither a system call nor a hand-over of the machine. */
        /* The engine asks twice for every texture and model whether it exists (open, close) before it opens it to read, and
         * always passes FILE_ATTRIBUTE_NORMAL: attributes and access hints mean nothing for a file that is there.
         * CRYO_OPEN_FAST=0: only opens without any flag, and a waiting descriptor goes the long way. */
        int plain = known && leaf && !(file_options.open_fast ? flags & 0xE7FF0000u : flags) && asset_cache_on() &&
            immutable_asset(known) && !directory_written(known);
        asset_blob *b = plain ? asset_blob_cleared(known) : NULL;
        int back = plain && !b && file_options.open_fast ? asset_take_back(known) : -1;
        if (b) {
            asset_opened(known);
            uint32_t h = file_from_blob(known, access, b);
            free(known);
            void_perf_add(VOID_PERF_FILE_OPEN, void_perf_now_ns() - start, 0);
            io_trace("open*", path, start, start, void_perf_now_ns(), 0);
            free(path);
            if (file_options.open_fast) void_machine_offer_audio();
            void_set_last_error(0);
            return h;
        }
        if (back >= 0) {
            uint32_t h = file_handle(back, known, 0);
            file_t *f = file_peek(h);
            f->granted_access = access;
            f->ahead_regular_readonly = 1;
            f->planned = f->asset = file_is_asset(f);
            free(known);
            void_perf_add(VOID_PERF_FILE_OPEN, void_perf_now_ns() - start, 0);
            io_trace("open*", path, start, start, void_perf_now_ns(), 0);
            free(path);
            void_machine_offer_audio();   /* the long way gives the machine away, the sound relied on that */
            void_set_last_error(0);
            return h;
        }
        free(known);
        /* A stored ZIP played in place: its entries are not in the sidecar's listings. Once the sidecar has a
         * folder of the path (Content holds the unpacked .ini files and the converted texture pack), the listing
         * alone called every map and package below it missing (Core.Errors.FileNotFound for Entry.bsm). */
        if (missing && zip_lookup(path, NULL)) missing = 0;
        if (missing && !save_pair_eligible(cached_norm)) {
            free(path);
            void_set_last_error(parent_ok ? ERROR_FILE_NOT_FOUND_ : ERROR_PATH_NOT_FOUND_);
            void_perf_add(VOID_PERF_FILE_OPEN, void_perf_now_ns() - start, 0);
            return WIN_INVALID_HANDLE;
        }
    }
    int waits = !file_options.open_fast || !kept_log_waiting(path, access);
    if (waits) void_blocking_begin();
    uint32_t h = create_file(path, access, disposition, flags, &error);
    if (disposition != OPEN_EXISTING_ || (access & 0x50000006u)) {
        file_t *opened = h == WIN_INVALID_HANDLE ? NULL : file_get(h);
        if (!opened || !kept_log_owns(opened)) read_invalidate();
    }
    uint64_t io_end = void_perf_now_ns();
    if (waits) void_blocking_end();
    else void_machine_offer_audio();
    uint64_t open_end = void_perf_now_ns();
    void_perf_add(VOID_PERF_FILE_OPEN, open_end - start, 0);
    io_trace(h == WIN_INVALID_HANDLE ? "miss" : "open", path, start, io_end, open_end, 0);
    free(path);
    void_set_last_error(error);
    return h;
}

int void_slurp_win_file(const char *path, void **out, uint32_t *out_n)
{
    CRYO_LS_SITE("file.read", 0, 0);
    CRYO_LS_SCOPE(CLS_READ, 0);
    *out = NULL;
    *out_n = 0;
    if (!path || !*path) return -1;
    uint32_t error = 0;
    void_blocking_begin();
    uint32_t h = CRYO_LS_CALL(CLS_OPEN, create_file(path, GENERIC_READ_, OPEN_EXISTING_, 0, &error));
    file_t *f = h == WIN_INVALID_HANDLE ? NULL : file_get(h);
    struct stat st;
    int bad = !f || file_size(f, &st) || st.st_size < 0 || (uint64_t)st.st_size > 32u * 1024u * 1024u;
    uint32_t n = bad ? 0 : (uint32_t)st.st_size;
    uint8_t *buf = bad ? NULL : (uint8_t *)malloc(n ? n : 1);
    size_t total = 0;
    if (buf && n) {
        pthread_mutex_lock(&f->lock);
        while (total < n) {
            if (f->blob) { memcpy(buf, f->blob->data, n); total = n; break; }
            ssize_t r = pread(f->fd, buf + total, n - total, (off_t)(f->bias + total));
            if (r < 0) { if (errno == EINTR) continue; break; }
            if (!r) break;
            total += (size_t)r;
        }
        pthread_mutex_unlock(&f->lock);
    }
    if (h != WIN_INVALID_HANDLE) void_handle_close(h);
    void_blocking_end();
    if (bad || !buf || total != n) { free(buf); return -1; }
    *out = buf;
    *out_n = n;
    loadstat.bytes = n;
    return 0;
}

WINAPI_EXPORT(K32, CreateFileA, 7) { return create_file_guest(void_astr_utf8(ARG(0))); }
WINAPI_EXPORT(K32, CreateFileW, 7) { return create_file_guest(void_wstr_utf8(ARG(0))); }

static void console_write(file_t *f, const uint8_t *data, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i) {
        char c = (char)data[i];
        if (c == '\n' || f->line_len == sizeof f->line - 1) {
            f->line[f->line_len] = 0;
            void_log("[guest-%s] %s", f->std_stream == 3 ? "stderr" : "stdout", f->line);
            f->line_len = 0;
            if (c == '\n') continue;
        }
        if (c != '\r') f->line[f->line_len++] = c;
    }
}

/* The common read of the engine: a few bytes at the file position that the read-ahead buffer already holds (1.6 million
 * calls in one level load). No system call and no clock: it is counted with a time of 0. Everything else returns 0. */
/* A read of a file that is in memory whole; 0 when the ordinary way has to answer. */
static int blob_read(file_t *f, uint32_t buffer, uint32_t size, uint32_t read_out, uint32_t overlapped)
{
    if (size && !void_vm_writable(buffer, size)) return 0;
    pthread_mutex_lock(&f->lock);
    asset_blob *b = f->blob;
    if (!b || __atomic_load_n(&b->stale, __ATOMIC_ACQUIRE)) { pthread_mutex_unlock(&f->lock); return 0; }
    uint64_t at = overlapped ? (uint64_t)MEM32(overlapped + 8) | ((uint64_t)MEM32(overlapped + 12) << 32) : f->position;
    uint32_t n = at >= b->size ? 0 : size < b->size - (uint32_t)at ? size : b->size - (uint32_t)at;
    if (n) memcpy(GPTR(buffer), b->data + at, n);
    if (!overlapped) f->position += n;
    read_counted(f, n);
    pthread_mutex_unlock(&f->lock);
    if (read_out) MEM32(read_out) = n;
    if (overlapped) { MEM32(overlapped) = 0; MEM32(overlapped + 4) = n; }
    return 1;
}

static int read_ahead_hit(file_t *f, uint32_t buffer, uint32_t size)
{
    if (!f->asset || !size || size >= 16384 || f->keep_times || f->audio_trace || !read_ahead_on() ||
        !void_vm_writable(buffer, size)) return 0;
    pthread_mutex_lock(&f->lock);
    int hit = cryo_ahead_hit(&f->ahead, f->position, size, __atomic_load_n(&read_epoch, __ATOMIC_SEQ_CST));
    if (hit) {
        memcpy(GPTR(buffer), f->ahead.data + (size_t)(f->position - f->ahead.start), size);
        f->ahead.next = f->position += size;
        read_counted(f, size);
    }
    pthread_mutex_unlock(&f->lock);
    return hit;
}

/* A read of a sound bank that is mapped (cryo_bank_warm.h), at the file position. 0: not possible, read as usual. */
static int read_bank_map(file_t *f, uint32_t buffer, uint32_t size, uint32_t *count)
{
    const uint8_t *map = f->bank ? __atomic_load_n(&bank_map[f->bank - 1], __ATOMIC_ACQUIRE) : NULL;
    if (!map || !size || f->keep_times || !void_vm_writable(buffer, size)) return 0;
    pthread_mutex_lock(&f->lock);
    uint64_t end = bank_map_size[f->bank - 1], at = f->position < end ? f->position : end;
    if (size > end - at) size = (uint32_t)(end - at);
    memcpy(GPTR(buffer), map + at, size);
    f->position += size;
    pthread_mutex_unlock(&f->lock);
    *count = size;
    cryo_ls_readfile();
    void_perf_add(VOID_PERF_FILE_READ, 0, size);
    void_machine_offer_audio();
    return 1;
}

WINAPI_EXPORT(K32, ReadFile, 5)
{
    uint32_t trace_handle = ARG(0), trace_size = ARG(2), trace_overlapped = ARG(4);
    file_t *kept = file_get(trace_handle);
    uint64_t trace_offset = 0;
    if (trace_overlapped && void_vm_readable(trace_overlapped, 16))
        trace_offset = (uint64_t)MEM32(trace_overlapped + 8) | ((uint64_t)MEM32(trace_overlapped + 12) << 32);
    else if (kept) {
        pthread_mutex_lock(&kept->lock);
        trace_offset = kept->position;
        pthread_mutex_unlock(&kept->lock);
    }
    int trace_read = stream_trace_read_on();
    if (trace_read) stream_trace_read(CST_READ_BEGIN, trace_handle, trace_offset, trace_size, 0);
    if (kept && __atomic_load_n(&kept->blob, __ATOMIC_ACQUIRE)) {
        if (blob_read(kept, ARG(1), ARG(2), ARG(3), ARG(4))) {
            if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 1);
            return 1;
        }
        file_real(kept);
    }
    if (kept) kept_log_sync(kept);
    if (!ARG(4) && !cryo_ls_sites_enabled) {
        file_t *hit = kept;
        uint32_t count = ARG(2), count_out = ARG(3);
        if (hit && !hit->is_dir && !hit->std_stream && read_ahead_hit(hit, ARG(1), count)) {
            if (count_out) MEM32(count_out) = count;
            if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 1);
            return 1;
        }
        if (hit && hit->bank && read_bank_map(hit, ARG(1), count, &count)) {
            if (count_out) MEM32(count_out) = count;
            if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 1);
            return 1;
        }
    }
    cryo_ls_readfile();
    CRYO_LS_SITE("file.read", 0, 0);
    CRYO_LS_SCOPE(CLS_READ, 0);
    uint32_t h = ARG(0), buffer = ARG(1), size = ARG(2), read_out = ARG(3), overlapped = ARG(4);
    file_t *f = file_get(h);
    if (read_out) MEM32(read_out) = 0;
    if (!f || f->is_dir) {
        void_set_last_error(ERROR_INVALID_HANDLE_);
        if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 0);
        return 0;
    }
    if (f->std_stream) {
        if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 0);
        return 1;
    }
    if (size && !void_vm_writable(buffer, size)) {
        void_set_last_error(998u);
        if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 0);
        return 0;
    }  /* ERROR_NOACCESS */
    int ahead = read_ahead_on() && !(f->granted_access & 0x50000006u) && (f->packed || f->asset);
    int own_position = f->packed || f->asset;
    if (f->packed || (ahead && size < 16384)) {
        uint64_t explicit_position = overlapped ? (uint64_t)MEM32(overlapped + 8) | ((uint64_t)MEM32(overlapped + 12) << 32) : 0;
        /* Peek only with the object mutex held; release it before dropping the
         * guest lock. Recheck under the mutex after releasing the guest. */
        pthread_mutex_lock(&f->lock);
        uint64_t peek = overlapped ? explicit_position : own_position ? f->position : (uint64_t)lseek(f->fd, 0, SEEK_CUR);
        uint64_t epoch = __atomic_load_n(&read_epoch, __ATOMIC_SEQ_CST);
        int blocking = size >= 16384 || (ahead && size && !cryo_ahead_hit(&f->ahead, peek, size, epoch));
        pthread_mutex_unlock(&f->lock);
        /* Keep the object alive, and never reacquire the machine with its
         * mutex held: another guest may be waiting here in seek or Close. */
        uint32_t retained = blocking ? void_handle_dup(h) : 0;
        uint64_t start = void_perf_now_ns();
        if (blocking) void_blocking_begin();
        pthread_mutex_lock(&f->lock);
        uint64_t position = overlapped ? explicit_position : own_position ? f->position : (uint64_t)lseek(f->fd, 0, SEEK_CUR);
        epoch = __atomic_load_n(&read_epoch, __ATOMIC_SEQ_CST);
        if (f->packed && position > f->packed_size) size = 0;
        else if (f->packed && size > f->packed_size - position) size = (uint32_t)(f->packed_size - position);
        ssize_t got = 0;
        size_t total = 0;
        if (ahead && size && size < 16384 && read_ahead_on()) {
            got = cryo_ahead_read(&f->ahead, f->fd, GPTR(buffer), size, position, f->bias,
                f->packed ? f->packed_size : UINT64_MAX, epoch, blocking);
            if (got >= 0) total = (size_t)got;
        }
        while (got >= 0 && total < size && (f->packed || !overlapped || !total)) {
            ssize_t part = file_pread(f->fd, (uint8_t *)GPTR(buffer) + total, size - total, (off_t)(f->bias + position + total));
            if (part < 0) { if (errno == EINTR && (f->packed || !overlapped)) continue; got = -1; break; }
            if (!part) break;
            total += (size_t)part;
        }
        if (got >= 0) got = (ssize_t)total;
        int e = errno;
        if (total > 0 && !overlapped) {
            if (own_position) { if (got > 0) f->position += (uint64_t)got; }
            else if (lseek(f->fd, (off_t)(position + total), SEEK_SET) < 0) { got = -1; e = errno; }
        }
        pthread_mutex_unlock(&f->lock);
        uint64_t io_end = io_trace_on() ? void_perf_now_ns() : 0;
        if (blocking) void_blocking_end();
        if (io_end) io_trace("read", f->host_path, start, io_end, void_perf_now_ns(), got);
        /* Timestamp policy belongs to the machine lock; use the retained
         * object even if the guest handle was closed or reused meanwhile. */
        if (!f->packed && file_restore_kept_times(f) && got >= 0) { got = -1; e = errno; }
        loadstat.bytes = got > 0 ? (uint64_t)got : 0;
        void_perf_add(VOID_PERF_FILE_READ, void_perf_now_ns() - start, got > 0 ? (uint64_t)got : 0);
        audio_io_log(f, "read", position, size, got);
        if (retained) void_handle_close(retained);
        if (got < 0) {
            void_set_last_error(void_errno_to_win32(e));
            if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 0);
            return 0;
        }
        if (read_out) MEM32(read_out) = (uint32_t)got;
        if (overlapped) { MEM32(overlapped) = 0; MEM32(overlapped + 4) = (uint32_t)got; }
        if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 0);
        return 1;
    }
    ssize_t got;
    /* Shared storage answers each read through FUSE: let other threads run. The
       read uses its own descriptor (sharing the file position), so a CloseHandle
       from another thread meanwhile cannot free or reuse what it reads from. */
    int fd = f->fd, blocking = size >= 16384;
    if (blocking) {
        fd = dup(f->fd);
        if (fd < 0) { fd = f->fd; blocking = 0; }
    }
    uint32_t retained = blocking ? void_handle_dup(h) : 0;
    uint64_t start = void_perf_now_ns();
    if (blocking) void_blocking_begin();
    pthread_mutex_lock(&f->lock);
    if (overlapped) {
        off_t offset = (off_t)MEM32(overlapped + 8) | ((off_t)MEM32(overlapped + 12) << 32);
        got = file_pread(fd, GPTR(buffer), size, offset);
    } else {
        size_t total = 0;
        got = 0;
        while (total < size) {
            ssize_t r = f->asset ? file_pread(fd, (uint8_t *)GPTR(buffer) + total, size - total, (off_t)(f->position + total))
                                 : file_read(fd, (uint8_t *)GPTR(buffer) + total, size - total);
            if (r < 0) { if (errno == EINTR) continue; got = -1; break; }
            if (r == 0) break;
            total += (size_t)r;
        }
        if (f->asset && got >= 0) f->position += total;
        if (got >= 0) got = (ssize_t)total;
    }
    int e = errno;
    pthread_mutex_unlock(&f->lock);
    uint64_t io_end = io_trace_on() ? void_perf_now_ns() : 0;
    if (blocking) {
        void_blocking_end();
        close(fd);
    }
    if (io_end) io_trace("read", f->host_path, start, io_end, void_perf_now_ns(), got);
    if (f && file_restore_kept_times(f) && got >= 0) { got = -1; e = errno; }
    if (retained) void_handle_close(retained);
    loadstat.bytes = got > 0 ? (uint64_t)got : 0;
        void_perf_add(VOID_PERF_FILE_READ, void_perf_now_ns() - start, got > 0 ? (uint64_t)got : 0);
    if (got < 0) {
        void_set_last_error(void_errno_to_win32(e));
        if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 0);
        return 0;
    }
    if (read_out) MEM32(read_out) = (uint32_t)got;
    if (overlapped) { MEM32(overlapped) = 0; MEM32(overlapped + 4) = (uint32_t)got; }
    if (trace_read) stream_trace_read(CST_READ_END, trace_handle, trace_offset, trace_size, 0);
    return 1;
}

/* CRYO_WRITE_RELEASE: from this size on a write lets the other guest threads run, as a read of 16 KB does (0 = never).
 * The picture of an autosave needed 0.74 s once on the owner's phone, and the sound was silent for 0.54 s of it. */
static uint32_t write_release_size(void)
{
    static uint32_t size = 1;
    uint32_t now = __atomic_load_n(&size, __ATOMIC_RELAXED);
    if (now == 1) {
        const char *text = getenv("CRYO_WRITE_RELEASE");
        now = text && *text ? (uint32_t)strtoul(text, NULL, 10) : 4096u;
        if (!now) now = UINT32_MAX;
        else if (now < 512) now = 512;
        __atomic_store_n(&size, now, __ATOMIC_RELAXED);
    }
    return now;
}

WINAPI_EXPORT(K32, WriteFile, 5)
{
    uint32_t h = ARG(0), buffer = ARG(1), size = ARG(2), written_out = ARG(3), overlapped = ARG(4);
    file_t *f = file_peek(h);
    if (f && f->save_check && void_vm_readable(buffer, size)) {
        off_t at = overlapped ? (off_t)MEM32(overlapped + 8) | ((off_t)MEM32(overlapped + 12) << 32) : 0;
        if ((overlapped ? pwrite(f->save_check - 1, GPTR(buffer), size, at) : write(f->save_check - 1, GPTR(buffer), size)) < 0)
            void_log("[save] check: %s", strerror(errno));
    }
    if (gather_is(f) && size && size <= GATHER_SIZE / 4 && !overlapped && !f->keep_times && void_vm_readable(buffer, size)) {
        int kept = gather_put(f, GPTR(buffer), size);
        if (!kept) {
            CRYO_LS_SCOPE(CLS_WRITE, GATHER_SIZE);
            uint64_t start = void_perf_now_ns();
            read_invalidate();
            gather_write_out(h);
            uint64_t end = void_perf_now_ns();
            if (file_peek(h) != f) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }   /* closed meanwhile */
            io_trace("write", f->host_path, start, end, end, GATHER_SIZE);
            kept = gather_put(f, GPTR(buffer), size);
        }
        if (kept) {
            int e = errno;
            if (written_out) MEM32(written_out) = kept > 0 ? size : 0;
            if (kept < 0) { f->write_error = e; void_set_last_error(void_errno_to_win32(e)); }
            return kept > 0;
        }
    }
    CRYO_LS_SCOPE(CLS_WRITE, size);
    if (gather_is(f)) {
        gather_sync();
        int failed = gather_failed(f);
        if (failed) { f->write_error = failed; void_set_last_error(void_errno_to_win32(failed)); return 0; }
    }
    if (written_out) MEM32(written_out) = 0;
    if (!f || f->is_dir) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    if (f->std_stream) {
        console_write(f, (const uint8_t *)GPTR(buffer), size);
        if (written_out) MEM32(written_out) = size;
        return 1;
    }
    if (f->packed) { void_set_last_error(ERROR_ACCESS_DENIED_); return 0; }
    int log_line = kept_log_owns(f);
    if (!log_line) read_invalidate();
    uint64_t io_start = io_trace_on() ? void_perf_now_ns() : 0;
    if (log_line && size > 2 && io_trace_on())   /* the engine's own log is the time line of a load */
        void_log("[step] %.3f %.*s", (double)void_perf_now_ns() / 1e9, size > 90 ? 90 : (int)size, (const char *)GPTR(buffer));
    ssize_t put;
    /* As in ReadFile: an own descriptor (with the same position) and a retained object, because another thread may close the handle meanwhile. */
    int fd = f->fd, blocking = !log_line && size >= write_release_size();
    if (blocking && (fd = dup(f->fd)) < 0) { fd = f->fd; blocking = 0; }
    uint32_t retained = blocking ? void_handle_dup(h) : 0;
    off_t offset = overlapped ? (off_t)MEM32(overlapped + 8) | ((off_t)MEM32(overlapped + 12) << 32) : 0;
    if (blocking) void_blocking_begin();
    if (overlapped) {
        kept_log_sync(f);
        put = pwrite(fd, GPTR(buffer), size, offset);
    } else {
        put = log_line ? kept_log_write(f, GPTR(buffer), size) : write(fd, GPTR(buffer), size);
        while (put >= 0 && (size_t)put != size && gather_is(f)) {      /* a save, and the storage is full: ask for the reason */
            ssize_t more = write(fd, (const uint8_t *)GPTR(buffer) + put, size - (size_t)put);
            if (more > 0) put += more;
            else if (!more || errno != EINTR) { if (!more) errno = EIO; put = -1; }
        }
    }
    int e = errno;
    if (put > 0 && !overlapped && !log_line) write_end_note(f, fd);
    if (put < 0 && e != EFAULT && gather_is(f)) gather_fail(f, e);
    if (!log_line) read_invalidate();
    if (blocking) { void_blocking_end(); close(fd); }
    if (io_start) {
        uint64_t io_end = void_perf_now_ns();
        io_trace("write", f->host_path, io_start, io_end, io_end, put);
    }
    if (file_restore_kept_times(f) && put >= 0) { put = -1; e = errno; }
    if (put < 0) f->write_error = e;
    else if ((size_t)put != size) f->write_error = EIO;
    if (retained) void_handle_close(retained);
    if (put < 0) { void_set_last_error(void_errno_to_win32(e)); return 0; }
    if (written_out) MEM32(written_out) = (uint32_t)put;
    return 1;
}

static off_t file_seek(file_t *f, int64_t distance, int whence)
{
    pthread_mutex_lock(&f->lock);
    if (!f->packed && !f->asset) {
        off_t result;
        if (whence == SEEK_END && f->kept_log) {
            kept_log_t *k = &kept_logs[f->kept_log - 1];
            pthread_mutex_lock(&k->lock);
            if (kept_log_owns(f) && !k->shared) { distance += k->end; whence = SEEK_SET; }
            pthread_mutex_unlock(&k->lock);
        }
        result = lseek(f->fd, (off_t)distance, whence);
        if (f->save_check) lseek(f->save_check - 1, (off_t)distance, whence);
        pthread_mutex_unlock(&f->lock);
        return result;
    }
    struct stat st;
    if (f->blob) st.st_size = f->blob->size;
    else if (f->asset && whence == SEEK_END && fstat(f->fd, &st)) {
        pthread_mutex_unlock(&f->lock);
        return -1;
    }
    int64_t base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (int64_t)f->position : f->asset ? (int64_t)st.st_size : (int64_t)f->packed_size;
    int64_t next;
    if (__builtin_add_overflow(base, distance, &next) || next < 0) {
        pthread_mutex_unlock(&f->lock);
        return -1;
    }
    f->position = (uint64_t)next;
    audio_io_log(f, "seek", (uint64_t)base, (uint32_t)distance, next);
    pthread_mutex_unlock(&f->lock);
    return (off_t)next;
}

WINAPI_EXPORT(K32, SetFilePointer, 4)
{
    file_t *f = file_peek(ARG(0));
    if (gather_is(f) && !ARG(1) && !ARG(2) && ARG(3) == 1) {   /* "where am I": the engine asks while it writes a save */
        int64_t at = gather_tell(f);
        if (at >= 0 && at < 0xFFFFFFFFll) { void_set_last_error(0); return (uint32_t)at; }
    }
    f = file_get(ARG(0));
    if (!f) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0xFFFFFFFFu; }
    int64_t distance = ARG(2) ? (int64_t)(((uint64_t)MEM32(ARG(2)) << 32) | ARG(1)) : (int64_t)(int32_t)ARG(1);
    int whence = ARG(3) == 0 ? SEEK_SET : ARG(3) == 1 ? SEEK_CUR : SEEK_END;
    if (f->std_stream) return 0;
    off_t pos = file_seek(f, distance, whence);
    if (pos < 0) {   /* ERROR_NEGATIVE_SEEK */
        void_log("[io] seek %lld from %d failed: %s", (long long)distance, whence, f->host_path ? f->host_path : "?");
        void_set_last_error(131u);
        return 0xFFFFFFFFu;
    }
    if (ARG(2)) MEM32(ARG(2)) = (uint32_t)((uint64_t)pos >> 32);
    void_set_last_error(0);
    return (uint32_t)pos;
}

WINAPI_EXPORT(K32, SetFilePointerEx, 5)
{
    file_t *f = file_get(ARG(0));
    if (!f) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    int64_t distance = (int64_t)(((uint64_t)ARG(2) << 32) | ARG(1));
    int whence = ARG(4) == 0 ? SEEK_SET : ARG(4) == 1 ? SEEK_CUR : SEEK_END;
    off_t pos = file_seek(f, distance, whence);
    if (pos < 0) { void_set_last_error(131u); return 0; }
    if (ARG(3)) { MEM32(ARG(3)) = (uint32_t)pos; MEM32(ARG(3) + 4) = (uint32_t)((uint64_t)pos >> 32); }
    return 1;
}

WINAPI_EXPORT(K32, GetFileSize, 2)
{
    file_t *f = file_get(ARG(0));
    struct stat st;
    if (!f || file_size(f, &st)) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0xFFFFFFFFu; }
    if (ARG(1)) MEM32(ARG(1)) = (uint32_t)((uint64_t)st.st_size >> 32);
    void_set_last_error(0);
    return (uint32_t)st.st_size;
}

WINAPI_EXPORT(K32, GetFileSizeEx, 2)
{
    file_t *f = file_get(ARG(0));
    struct stat st;
    if (!f || file_size(f, &st)) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    MEM32(ARG(1)) = (uint32_t)st.st_size;
    MEM32(ARG(1) + 4) = (uint32_t)((uint64_t)st.st_size >> 32);
    return 1;
}

WINAPI_EXPORT(K32, GetFileType, 1)
{
    file_t *f = file_get(ARG(0));
    if (!f) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    return f->std_stream ? 2u : 1u;    /* FILE_TYPE_CHAR / FILE_TYPE_DISK */
}

WINAPI_EXPORT(K32, FlushFileBuffers, 1)
{
    read_invalidate();
    file_t *f = file_get(ARG(0));
    if (!f) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    if (kept_log_owns(f)) {
        int error = logq_wait(&kept_logs[f->kept_log - 1].queue, 1);
        while (!error && fdatasync(f->fd) < 0) {
            if (errno != EINTR) error = errno;
        }
        if (error) { void_set_last_error(void_errno_to_win32(error)); return 0; }
    }
    return 1;
}

WINAPI_EXPORT(K32, SetEndOfFile, 1)
{
    file_t *f = file_get(ARG(0));
    if (!f) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    if (cryo_potato_block(f->host_path, "SetEndOfFile")) return 1;
    if (f->packed) { void_set_last_error(ERROR_ACCESS_DENIED_); return 0; }
    read_invalidate();
    kept_log_sync(f);
    off_t pos = lseek(f->fd, 0, SEEK_CUR);
    write_ends_forget();
    if (f->save_check && ftruncate(f->save_check - 1, pos)) void_log("[save] check: %s", strerror(errno));
    if (pos < 0 || ftruncate(f->fd, pos)) { void_set_last_error(void_errno_to_win32(errno)); return 0; }
    if (f->kept_log) {
        kept_log_t *k = &kept_logs[f->kept_log - 1];
        pthread_mutex_lock(&k->lock);
        if (kept_log_owns(f)) k->end = pos;
        pthread_mutex_unlock(&k->lock);
    }
    read_invalidate();
    if (file_restore_kept_times(f)) { void_set_last_error(void_errno_to_win32(errno)); return 0; }
    return 1;
}

WINAPI_EXPORT(K32, LockFile, 5) { return 1; }
WINAPI_EXPORT(K32, UnlockFile, 5) { return 1; }
WINAPI_EXPORT(K32, LockFileEx, 6) { return 1; }

WINAPI_EXPORT(K32, GetStdHandle, 1)
{
    switch (ARG(0)) {
    case 0xFFFFFFF6u: return std_handles[0];
    case 0xFFFFFFF5u: return std_handles[1];
    case 0xFFFFFFF4u: return std_handles[2];
    default: void_set_last_error(ERROR_INVALID_HANDLE_); return WIN_INVALID_HANDLE;
    }
}

WINAPI_EXPORT(K32, SetStdHandle, 2)
{
    switch (ARG(0)) {
    case 0xFFFFFFF6u: std_handles[0] = ARG(1); return 1;
    case 0xFFFFFFF5u: std_handles[1] = ARG(1); return 1;
    case 0xFFFFFFF4u: std_handles[2] = ARG(1); return 1;
    default: return 0;
    }
}

static uint64_t unix_to_filetime(time_t t, long ns)
{
    return (uint64_t)t * 10000000ull + (uint64_t)ns / 100u + 116444736000000000ull;
}

/* The first 36 bytes are shared by GET_FILEEX_INFO_STANDARD and find data. */
static void fill_file_metadata(const struct stat *st, uint32_t out)
{
    /* As GetFileAttributes reports them: ARCHIVE, READONLY without write bits. */
    MEM32(out) = S_ISDIR(st->st_mode) ? 0x10u : (st->st_mode & 0222) ? 0x20u : 0x21u;
    MEM64(out + 4) = unix_to_filetime(st->st_ctim.tv_sec, st->st_ctim.tv_nsec);
    MEM64(out + 12) = unix_to_filetime(st->st_atim.tv_sec, st->st_atim.tv_nsec);
    MEM64(out + 20) = unix_to_filetime(st->st_mtim.tv_sec, st->st_mtim.tv_nsec);
    MEM32(out + 28) = S_ISDIR(st->st_mode) ? 0 : (uint32_t)((uint64_t)st->st_size >> 32);
    MEM32(out + 32) = S_ISDIR(st->st_mode) ? 0 : (uint32_t)st->st_size;
}

/* The host stat of a guest path, with the machine released; 0 on success,
 * else the Win32 error. */
static uint32_t stat_guest_path(const char *path, struct stat *st)
{
    if (!path) return ERROR_PATH_NOT_FOUND_;
    int cached_parent = 0;
    char cached_norm[1024];
    char *cached = to_host_ex(path,RESOLVE_OVERLAY|RESOLVE_CACHED_ONLY,&cached_parent,NULL,cached_norm);
    if (cached) {
        int result = cached_parent ? cached_stat_mode(cached,st,0) : -1;
        int error = cached_parent ? errno : ENOENT;
        free(cached);
        if (!result) return 0;
        if (error == ENOENT) {
            if (!save_pair_eligible(cached_norm)) {
                const zm_entry *entry = NULL;
                int kind = mobile_shader_cache(cached_norm) ? 0 : zip_lookup(path,&entry);
                if (kind) { zip_stat(kind == 1 ? entry : NULL,st); return 0; }
                return cached_parent ? ERROR_FILE_NOT_FOUND_ : ERROR_PATH_NOT_FOUND_;
            }
        }
    }
    void_blocking_begin();
    int parent_ok = 0, leaf = -1;
    char normalized[1024];
    char *host = to_host_ex(path, RESOLVE_OVERLAY, &parent_ok, &leaf, normalized);
    uint32_t error = 0;
    if (!host) error = ERROR_PATH_NOT_FOUND_;
    else if (!parent_ok) error = ERROR_PATH_NOT_FOUND_;
    else if (cached_stat(host, st)) error = errno == ENOENT ? ERROR_FILE_NOT_FOUND_ : void_errno_to_win32(errno);
    if (error == ERROR_FILE_NOT_FOUND_ && host && save_pair_eligible(normalized)) {
        char selected[8192];
        if (save_pair_resolve(normalized, host, selected, sizeof selected, st)) error = 0;
    }
    if ((error == ERROR_PATH_NOT_FOUND_ || error == ERROR_FILE_NOT_FOUND_) && !(host && mobile_shader_cache(normalized))) {
        const zm_entry *archived = NULL;
        int kind = zip_lookup(path, &archived);
        if (kind) { zip_stat(kind == 1 ? archived : NULL, st); error = 0; }
    }
    free(host);
    void_blocking_end();
    return error;
}

static uint32_t attributes_of(const char *path)
{
    struct stat st;
    uint32_t error = stat_guest_path(path, &st);
    if (error) {
        void_set_last_error(error);
        VLOG("[void] GetFileAttributes(%s): missing", path ? path : "(null)");
        return 0xFFFFFFFFu;
    }
    if (S_ISDIR(st.st_mode)) return 0x10u;
    return (st.st_mode & 0222) ? 0x20u : 0x21u;   /* FILE_ATTRIBUTE_ARCHIVE (| READONLY) */
}

WINAPI_EXPORT(K32, GetFileAttributesA, 1)
{
    char *path = void_astr_utf8(ARG(0));
    uint32_t r = attributes_of(path);
    free(path);
    return r;
}

WINAPI_EXPORT(K32, GetFileAttributesW, 1)
{
    char *path = void_wstr_utf8(ARG(0));
    uint32_t r = attributes_of(path);
    free(path);
    return r;
}

static uint32_t attributes_ex(int wide)
{
    if (ARG(1) != 0 || !void_vm_writable(ARG(2), 36)) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
    char *path = wide ? void_wstr_utf8(ARG(0)) : void_astr_utf8(ARG(0));
    struct stat st;
    uint32_t error = stat_guest_path(path, &st);
    if (!error) fill_file_metadata(&st, ARG(2));
    else {
        void_set_last_error(error);
        VLOG("[void] GetFileAttributesEx(%s): error %u", path ? path : "(null)", error);
    }
    free(path);
    return !error;
}
WINAPI_EXPORT(K32, GetFileAttributesExA, 3) { return attributes_ex(0); }
WINAPI_EXPORT(K32, GetFileAttributesExW, 3) { return attributes_ex(1); }

WINAPI_EXPORT(K32, GetFileTime, 4)
{
    file_t *file = file_get(ARG(0));
    struct stat st;
    if (!file || file_stat(file, &st)) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    for (uint32_t i = 1; i < 4; ++i) {
        if (ARG(i) && !void_vm_writable(ARG(i), 8)) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
    }
    if (ARG(1)) MEM64(ARG(1)) = unix_to_filetime(st.st_ctim.tv_sec, st.st_ctim.tv_nsec);
    if (ARG(2)) MEM64(ARG(2)) = unix_to_filetime(st.st_atim.tv_sec, st.st_atim.tv_nsec);
    if (ARG(3)) MEM64(ARG(3)) = unix_to_filetime(st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
    return 1;
}

WINAPI_EXPORT(K32, GetFileInformationByHandle, 2)
{
    file_t *file = file_get(ARG(0));
    uint32_t out = ARG(1);
    struct stat st;
    if (!file || file_stat(file, &st)) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    if (!void_vm_writable(out, 52)) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
    MEM32(out) = S_ISDIR(st.st_mode) ? 0x10u : 0x20u;
    MEM64(out + 4) = unix_to_filetime(st.st_ctim.tv_sec, st.st_ctim.tv_nsec);
    MEM64(out + 12) = unix_to_filetime(st.st_atim.tv_sec, st.st_atim.tv_nsec);
    MEM64(out + 20) = unix_to_filetime(st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
    MEM32(out + 28) = (uint32_t)st.st_dev;
    MEM32(out + 32) = S_ISDIR(st.st_mode) ? 0 : (uint32_t)((uint64_t)st.st_size >> 32);
    MEM32(out + 36) = S_ISDIR(st.st_mode) ? 0 : (uint32_t)st.st_size;
    MEM32(out + 40) = (uint32_t)st.st_nlink;
    MEM32(out + 44) = (uint32_t)((uint64_t)st.st_ino >> 32);
    MEM32(out + 48) = (uint32_t)st.st_ino;
    return 1;
}

static uint32_t delete_file(const char *path)
{
    char *host = to_host(path, NULL, NULL);
    if (cryo_potato_block(host, "DeleteFile")) { free(host); return 1; }
    if (host) listing_forget_parent(host, 0);
    kept_log_forget(host);
    write_ends_forget();
    int ok = host && !unlink(host);
    if (!ok) void_set_last_error(host ? void_errno_to_win32(errno) : ERROR_PATH_NOT_FOUND_);
    if (host) listing_forget_parent(host, 0);
    free(host);
    return ok;
}

WINAPI_EXPORT(K32, DeleteFileA, 1) { char *p = void_astr_utf8(ARG(0)); uint32_t r = delete_file(p); free(p); return r; }
WINAPI_EXPORT(K32, DeleteFileW, 1) { char *p = void_wstr_utf8(ARG(0)); uint32_t r = delete_file(p); free(p); return r; }

/* The random map generator removes its working folder after saving a map. */
static uint32_t remove_directory(const char *path)
{
    char *host = path ? to_host(path, NULL, NULL) : NULL;
    if (host) listing_forget_parent(host, 1);
    int ok = host && !rmdir(host);
    if (!ok) void_set_last_error(host ? void_errno_to_win32(errno) : ERROR_PATH_NOT_FOUND_);
    if (host) listing_forget_parent(host, 1);
    VLOG("[void] RemoveDirectory(%s) = %d", path ? path : "(null)", ok);
    free(host);
    return ok;
}

WINAPI_EXPORT(K32, RemoveDirectoryA, 1) { char *p = void_astr_utf8(ARG(0)); uint32_t r = remove_directory(p); free(p); return r; }
WINAPI_EXPORT(K32, RemoveDirectoryW, 1) { char *p = void_wstr_utf8(ARG(0)); uint32_t r = remove_directory(p); free(p); return r; }

/* Only READONLY has a representation here (the owner write bit); other
 * attributes are accepted for an existing file, as on FAT-like volumes. */
static uint32_t set_file_attributes(const char *path, uint32_t attributes)
{
    char *host = path ? to_host(path, NULL, NULL) : NULL;
    struct stat st;
    if (!host || stat(host, &st)) {
        void_set_last_error(host ? void_errno_to_win32(errno) : ERROR_PATH_NOT_FOUND_);
        free(host);
        return 0;
    }
    if (!S_ISDIR(st.st_mode)) {
        mode_t mode = (attributes & 1u) ? (st.st_mode & ~(mode_t)0222) : (st.st_mode | 0200);
        /* Shared storage may refuse chmod; the attribute is advisory there. */
        if ((mode & 07777) != (st.st_mode & 07777) && chmod(host, mode & 07777))
            VLOG("[void] SetFileAttributes(%s): chmod: %s", path, strerror(errno));
    }
    listing_forget_parent(host, 0);
    free(host);
    return 1;
}

WINAPI_EXPORT(K32, SetFileAttributesA, 2) { char *p = void_astr_utf8(ARG(0)); uint32_t r = set_file_attributes(p, ARG(1)); free(p); return r; }
WINAPI_EXPORT(K32, SetFileAttributesW, 2) { char *p = void_wstr_utf8(ARG(0)); uint32_t r = set_file_attributes(p, ARG(1)); free(p); return r; }

/* CopyFile uses the same virtual drive/mount resolution as CreateFile. Never
 * pass a guest path directly to POSIX, even when it resembles a host path. */
static uint32_t copy_file(const char *from, const char *to, int fail_if_exists)
{
    uint64_t copy_start = io_trace_on() ? void_perf_now_ns() : 0;
    int source_parent = 0, dest_parent = 0, in = -1, out = -1;
    uint32_t error = 0;
    char *a = to_host(from, &source_parent, NULL);
    char *b = to_host(to, &dest_parent, NULL);
    struct stat source, dest;
    if (cryo_potato_block(b, "CopyFile")) { free(a); free(b); return 1; }
    if (!a || !b) { error = ERROR_PATH_NOT_FOUND_; goto done; }
    do { in = open(a, O_RDONLY | O_NONBLOCK | O_CLOEXEC); } while (in < 0 && errno == EINTR);
    if (in < 0) {
        error = errno == ENOENT && !source_parent ? ERROR_PATH_NOT_FOUND_ : void_errno_to_win32(errno);
        goto done;
    }
    if (fstat(in, &source)) { error = void_errno_to_win32(errno); goto done; }
    if (!S_ISREG(source.st_mode)) { error = ERROR_ACCESS_DENIED_; goto done; }
    listing_forget_parent(b, 0);
    kept_log_forget(b);
    /* O_EXCL makes fail-if-exists atomic. Without it, defer truncation until
     * identity and read-only checks have accepted the opened destination. */
    do { out = open(b, O_WRONLY | O_CREAT | O_CLOEXEC | (fail_if_exists ? O_EXCL : 0), 0664); }
    while (out < 0 && errno == EINTR);
    if (out < 0) {
        error = errno == ENOENT && !dest_parent ? ERROR_PATH_NOT_FOUND_ : void_errno_to_win32(errno);
        goto done;
    }
    if (fstat(out, &dest)) { error = void_errno_to_win32(errno); goto done; }
    if (!S_ISREG(dest.st_mode) || !(dest.st_mode & 0222)) { error = ERROR_ACCESS_DENIED_; goto done; }
    if (source.st_dev == dest.st_dev && source.st_ino == dest.st_ino) {
        error = 32u;                   /* ERROR_SHARING_VIOLATION (also hard links) */
        goto done;
    }
    int result;
    do { result = ftruncate(out, 0); } while (result < 0 && errno == EINTR);
    if (result) { error = void_errno_to_win32(errno); goto done; }
    uint8_t buffer[16384];
    for (;;) {
        ssize_t got;
        do { got = read(in, buffer, sizeof buffer); } while (got < 0 && errno == EINTR);
        if (got < 0) { error = void_errno_to_win32(errno); goto done; }
        if (!got) break;
        ssize_t offset = 0;
        while (offset < got) {
            ssize_t put = write(out, buffer + offset, (size_t)(got - offset));
            if (put < 0 && errno == EINTR) continue;
            if (put <= 0) { error = put ? void_errno_to_win32(errno) : 29u; goto done; } /* ERROR_WRITE_FAULT */
            offset += put;
        }
    }
    /* POSIX permissions represent the supported read-only attribute. Preserve
     * timestamps too; Windows security descriptors/alternate streams have no
     * representation in this host's file model. */
    if ((source.st_mode & 0777) != (dest.st_mode & 0777) && fchmod(out, source.st_mode & 0777)) {
        error = void_errno_to_win32(errno); goto done;
    }
    struct timespec times[2] = { source.st_atim, source.st_mtim };
    if (futimens(out, times)) { error = void_errno_to_win32(errno); goto done; }
done:
    if (copy_start && !error && b) {
        uint64_t copy_end = void_perf_now_ns();
        io_trace("write", b, copy_start, copy_end, copy_end, source.st_size);
    }
    read_invalidate();
    /* Linux/Android close releases the descriptor even on EINTR: do not retry. */
    if (out >= 0 && close(out) && !error) error = void_errno_to_win32(errno);
    if (in >= 0) close(in);
    if (b) listing_forget_parent(b, 0);
    VLOG("[void] CopyFile(%s -> %s, fail_if_exists=%d): %s (%u)",
         from ? from : "(null)", to ? to : "(null)", fail_if_exists, error ? "failed" : "copied", error);
    free(a); free(b);
    if (error) void_set_last_error(error);
    return !error;
}

/* Validate before the shared converters read guest memory. This host supports
 * MAX_PATH paths; longer names fail rather than truncating into another file. */
static int copy_path_valid(uint32_t address, int wide)
{
    if (!address) { void_set_last_error(ERROR_PATH_NOT_FOUND_); return 0; }
    uint32_t unit = wide ? 2u : 1u;
    for (uint32_t i = 0; i < WIN_MAX_PATH; ++i) {
        uint64_t at = (uint64_t)address + i * unit;
        if (at + unit > UINT64_C(0x100000000) || !void_vm_readable((uint32_t)at, unit)) {
            void_set_last_error(998u); return 0; /* ERROR_NOACCESS */
        }
        if (!(wide ? MEM16((uint32_t)at) : MEM8((uint32_t)at))) {
            if (!i) { void_set_last_error(ERROR_PATH_NOT_FOUND_); return 0; }
            return 1;
        }
    }
    void_set_last_error(206u); return 0; /* ERROR_FILENAME_EXCED_RANGE */
}

static uint32_t copy_file_guest(int wide)
{
    if (!copy_path_valid(ARG(0), wide) || !copy_path_valid(ARG(1), wide)) return 0;
    char *a = wide ? void_wstr_utf8(ARG(0)) : void_astr_utf8(ARG(0));
    char *b = wide ? void_wstr_utf8(ARG(1)) : void_astr_utf8(ARG(1));
    uint32_t result = 0;
    if (!a || !b) void_set_last_error(ERROR_NOT_ENOUGH_MEMORY_);
    else result = copy_file(a, b, ARG(2) != 0);
    free(a); free(b);
    return result;
}

WINAPI_EXPORT(K32, CopyFileA, 3) { return copy_file_guest(0); }
WINAPI_EXPORT(K32, CopyFileW, 3) { return copy_file_guest(1); }

static uint32_t move_file(const char *from, const char *to)
{
    char *a = to_host(from, NULL, NULL), *b = to_host(to, NULL, NULL);
    struct stat st;
    if (cryo_potato_block(a, "MoveFile") || cryo_potato_block(b, "MoveFile")) {
        free(a); free(b); return 1;
    }
    int ok = 0;
    if (a && b) {
        listing_forget_parent(a, 1);
        listing_forget_parent(b, 1);
        kept_log_forget(a);
        kept_log_forget(b);
        if (!stat(b, &st)) void_set_last_error(ERROR_ALREADY_EXISTS_);
        else if (write_ends_forget(), rename(a, b)) void_set_last_error(void_errno_to_win32(errno));
        else ok = 1;
        listing_forget_parent(a, 1);
        listing_forget_parent(b, 1);
    }
    free(a); free(b);
    return ok;
}

WINAPI_EXPORT(K32, MoveFileA, 2)
{
    char *a = void_astr_utf8(ARG(0)), *b = void_astr_utf8(ARG(1));
    uint32_t r = move_file(a, b);
    free(a); free(b);
    return r;
}

/* The game's wrapper at 0x455B00 always passes MOVEFILE_REPLACE_EXISTING. */
static uint32_t move_file_ex(const char *from, const char *to, uint32_t flags)
{
    char *a = to_host(from, NULL, NULL), *b = to_host(to, NULL, NULL);
    int blocked = cryo_potato_block(a, "MoveFileEx") || cryo_potato_block(b, "MoveFileEx");
    free(a); free(b);
    if (blocked) return 1;
    uint32_t r;
    if ((flags & 1u) && to) {
        char *host = to_host(to, NULL, NULL);
        struct stat st;
        if (host) listing_forget_parent(host, 0);
        kept_log_forget(host);
        write_ends_forget();
        if (host && !stat(host, &st) && S_ISREG(st.st_mode)) unlink(host);
        free(host);
    }
    r = move_file(from, to);
    return r;
}

WINAPI_EXPORT(K32, MoveFileExA, 3)
{
    char *from = void_astr_utf8(ARG(0)), *to = void_astr_utf8(ARG(1));
    uint32_t r = move_file_ex(from, to, ARG(2));
    free(from); free(to);
    return r;
}

WINAPI_EXPORT(K32, MoveFileW, 2)
{
    char *a = void_wstr_utf8(ARG(0)), *b = void_wstr_utf8(ARG(1));
    uint32_t r = move_file(a, b);
    free(a); free(b);
    return r;
}

static uint32_t create_directory(const char *path)
{
    char *host = path ? to_host(path, NULL, NULL) : NULL;
    uint32_t ok = 0;
    if (host) {
        listing_forget_parent(host, 0);
        if (!mkdir(host, 0775)) ok = 1;
        else void_set_last_error(errno == EEXIST ? ERROR_ALREADY_EXISTS_ : void_errno_to_win32(errno));
        listing_forget_parent(host, 0);
    } else {
        void_set_last_error(ERROR_PATH_NOT_FOUND_);
    }
    if (path && (strcasestr(path, "MEMORY") || strcasestr(path, "SaveSlot")))
        void_log("[save-directory] path=%s host=%s result=%u", path, host ? host : "(unresolved)", ok);
    VLOG("[void] CreateDirectory(%s) = %u", path ? path : "(null)", ok);
    free(host);
    return ok;
}

WINAPI_EXPORT(K32, CreateDirectoryW, 2) { char *p = void_wstr_utf8(ARG(0)); uint32_t r = create_directory(p); free(p); return r; }
WINAPI_EXPORT(K32, CreateDirectoryA, 2) { char *p = void_astr_utf8(ARG(0)); uint32_t r = create_directory(p); free(p); return r; }

/* GetFullPathName: the normalized absolute Windows path. */
static uint32_t full_path(const char *in, uint32_t buffer, uint32_t capacity, uint32_t file_part, int wide)
{
    char norm[1024];
    if (!in || !normalize(in, norm, sizeof norm)) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
    /* Keep a trailing separator the caller supplied. */
    size_t in_len = strlen(in);
    if (in_len && (in[in_len - 1] == '\\' || in[in_len - 1] == '/') && strlen(norm) > 3) strcat(norm, "\\");
    uint32_t written = wide ? void_utf8_to_gw(norm, buffer, capacity) : void_utf8_to_ga(norm, buffer, capacity);
    uint32_t units = 0;
    if (wide) { if (written + 1 > capacity) return written; units = written; }
    else { if (written + 1 > capacity) return written; units = written; }
    if (file_part) {
        uint32_t last = 0;
        for (uint32_t i = 0; i < units; ++i) {
            uint32_t c = wide ? MEM16(buffer + 2 * i) : MEM8(buffer + i);
            if (c == '\\') last = i + 1;
        }
        MEM32(file_part) = last < units ? buffer + (wide ? 2 * last : last) : 0;
    }
    return units;
}

WINAPI_EXPORT(K32, GetFullPathNameA, 4)
{
    char *p = void_astr_utf8(ARG(0));
    uint32_t r = full_path(p, ARG(2), ARG(1), ARG(3), 0);
    free(p);
    return r;
}

WINAPI_EXPORT(K32, GetFullPathNameW, 4)
{
    char *p = void_wstr_utf8(ARG(0));
    uint32_t r = full_path(p, ARG(2), ARG(1), ARG(3), 1);
    free(p);
    return r;
}

static const char temp_dir[] = "C:\\Users\\Player\\AppData\\Local\\Temp\\";

WINAPI_EXPORT(K32, GetTempPathA, 2)
{
    uint32_t n = void_utf8_to_ga(temp_dir, ARG(1), ARG(0));
    return n;
}

WINAPI_EXPORT(K32, GetTempPathW, 2)
{
    uint32_t n = void_utf8_to_gw(temp_dir, ARG(1), ARG(0));
    return n;
}

static uint32_t temp_file_name(const char *dir, const char *prefix, uint32_t unique, char *out, size_t cap)
{
    static uint32_t counter;
    uint32_t number = unique ? unique : (uint32_t)(void_tick_ms() + ++counter) & 0xFFFFu;
    for (int attempt = 0; attempt < 65536; ++attempt) {
        if (!number) number = 1;
        snprintf(out, cap, "%s%s%.3s%X.tmp", dir, (dir[0] && dir[strlen(dir) - 1] == '\\') ? "" : "\\", prefix ? prefix : "", number);
        if (unique) return number;
        char *host = to_host(out, NULL, NULL);
        if (host) listing_forget_parent(host, 0);
        int fd = host ? open(host, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0664) : -1;
        if (fd >= 0) listing_forget_parent(host, 0);
        free(host);
        if (fd >= 0) { close(fd); return number; }
        number = (number + 1) & 0xFFFFu;
    }
    return 0;
}

WINAPI_EXPORT(K32, GetTempFileNameA, 4)
{
    char *dir = void_astr_utf8(ARG(0)), *prefix = void_astr_utf8(ARG(1));
    char name[1024];
    uint32_t r = temp_file_name(dir ? dir : "", prefix, ARG(2), name, sizeof name);
    if (r) void_utf8_to_ga(name, ARG(3), WIN_MAX_PATH);
    free(dir); free(prefix);
    return r;
}

WINAPI_EXPORT(K32, GetTempFileNameW, 4)
{
    char *dir = void_wstr_utf8(ARG(0)), *prefix = void_wstr_utf8(ARG(1));
    char name[1024];
    uint32_t r = temp_file_name(dir ? dir : "", prefix, ARG(2), name, sizeof name);
    if (r) void_utf8_to_gw(name, ARG(3), WIN_MAX_PATH);
    free(dir); free(prefix);
    return r;
}

/* ----------------------------------------------------------- drive space */
static char *volume_path(const char *path)
{
    if (!path) path = "C:\\";
    if (!*path || (path[1] == ':' && (path[0] | 0x20) != 'c')) {
        void_set_last_error(ERROR_PATH_NOT_FOUND_); return NULL;
    }
    if (path[0] == '\\' && path[1] == '\\') { void_set_last_error(53u); return NULL; } /* ERROR_BAD_NETPATH */
    char *host = to_host(path, NULL, NULL);
    struct stat st;
    if (!host || stat(host, &st)) {
        void_set_last_error(host ? void_errno_to_win32(errno) : ERROR_PATH_NOT_FOUND_);
        free(host); return NULL;
    }
    if (!S_ISDIR(st.st_mode)) { void_set_last_error(267u); free(host); return NULL; } /* ERROR_DIRECTORY */
    return host;
}

static uint32_t drive_type(int wide)
{
    char *path = ARG(0) ? (wide ? void_wstr_utf8(ARG(0)) : void_astr_utf8(ARG(0))) : NULL;
    size_t length = path ? strlen(path) : 0;
    if (path && length > 2 && path[length - 1] != '\\' && path[length - 1] != '/') { free(path); return 1; }
    char *host = volume_path(path);
    uint32_t result = host ? 3 : 1;     /* DRIVE_FIXED / DRIVE_NO_ROOT_DIR */
    free(host); free(path);
    return result;
}
WINAPI_EXPORT(K32, GetDriveTypeA, 1) { return drive_type(0); }
WINAPI_EXPORT(K32, GetDriveTypeW, 1) { return drive_type(1); }
WINAPI_EXPORT(K32, GetLogicalDrives, 0) { return 1u << 2; }

static uint32_t logical_drive_strings(int wide)
{
    if (ARG(0) < 5) return 5;
    if (!void_vm_writable(ARG(1), wide ? 10 : 5)) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
    if (wide) { void_utf8_to_gw("C:\\", ARG(1), ARG(0)); MEM16(ARG(1) + 8) = 0; }
    else { void_utf8_to_ga("C:\\", ARG(1), ARG(0)); MEM8(ARG(1) + 4) = 0; }
    return 4;
}
WINAPI_EXPORT(K32, GetLogicalDriveStringsA, 2) { return logical_drive_strings(0); }
WINAPI_EXPORT(K32, GetLogicalDriveStringsW, 2) { return logical_drive_strings(1); }

static int volume_space(int wide, struct statvfs *space)
{
    char *path = ARG(0) ? (wide ? void_wstr_utf8(ARG(0)) : void_astr_utf8(ARG(0))) : NULL;
    char *host = volume_path(path);
    int ok = host && !statvfs(host, space);
    if (host && !ok) void_set_last_error(void_errno_to_win32(errno));
    free(host); free(path);
    return ok;
}

static uint32_t disk_free_space(int wide)
{
    for (uint32_t i = 1; i < 5; ++i) {
        if (!void_vm_writable(ARG(i), 4)) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
    }
    struct statvfs space;
    if (!volume_space(wide, &space)) return 0;
    uint64_t unit = space.f_frsize ? space.f_frsize : space.f_bsize;
    uint64_t total = space.f_blocks, available = space.f_bavail;
    /* A larger virtual cluster keeps the legacy DWORD counts representable. */
    while ((total > UINT32_MAX || available > UINT32_MAX) && unit <= UINT32_MAX / 2u) {
        unit *= 2; total /= 2; available /= 2;
    }
    if (!unit || unit > UINT32_MAX || total > UINT32_MAX || available > UINT32_MAX) {
        void_set_last_error(534u); return 0;        /* ERROR_ARITHMETIC_OVERFLOW */
    }
    uint32_t sector = unit >= 512 && !(unit % 512) ? 512 : (uint32_t)unit;
    MEM32(ARG(1)) = (uint32_t)unit / sector;
    MEM32(ARG(2)) = sector;
    MEM32(ARG(3)) = (uint32_t)available;
    MEM32(ARG(4)) = (uint32_t)total;
    return 1;
}
WINAPI_EXPORT(K32, GetDiskFreeSpaceA, 5) { return disk_free_space(0); }
WINAPI_EXPORT(K32, GetDiskFreeSpaceW, 5) { return disk_free_space(1); }

static uint32_t disk_free_space_ex(int wide)
{
    for (uint32_t i = 1; i < 4; ++i) {
        if (ARG(i) && !void_vm_writable(ARG(i), 8)) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
    }
    struct statvfs space;
    if (!volume_space(wide, &space)) return 0;
    uint64_t unit = space.f_frsize ? space.f_frsize : space.f_bsize;
    if (!unit || space.f_blocks > UINT64_MAX / unit || space.f_bavail > UINT64_MAX / unit || space.f_bfree > UINT64_MAX / unit) {
        void_set_last_error(534u); return 0;
    }
    if (ARG(1)) MEM64(ARG(1)) = (uint64_t)space.f_bavail * unit;
    if (ARG(2)) MEM64(ARG(2)) = (uint64_t)space.f_blocks * unit;
    if (ARG(3)) MEM64(ARG(3)) = (uint64_t)space.f_bfree * unit;
    return 1;
}
WINAPI_EXPORT(K32, GetDiskFreeSpaceExA, 4) { return disk_free_space_ex(0); }
WINAPI_EXPORT(K32, GetDiskFreeSpaceExW, 4) { return disk_free_space_ex(1); }

/* ------------------------------------------------------------ find files */
/* Matches with their metadata, gathered once (machine released) by FindFirst. */
typedef struct {
    char *name;
    struct stat st;
} found_t;

typedef struct {
    found_t *found;
    int count, next;
} find_t;

static void find_destroy(void_object *o)
{
    find_t *f = (find_t *)o->data;
    for (int i = 0; i < f->count; ++i) free(f->found[i].name);
    free(f->found);
}

static void fill_find_data(const found_t *found, uint32_t out, int wide)
{
    memset(GPTR(out), 0, wide ? 592 : 320);
    fill_file_metadata(&found->st, out);
    if (wide) void_utf8_to_gw(found->name, out + 44, 260);
    else void_utf8_to_ga(found->name, out + 44, 260);
}

static int find_matches(const char *pattern, const char *name)
{
    /* "*.*" matches every name, as on Windows; "x." matches extensionless names. */
    if (!strcmp(pattern, "*") || !strcmp(pattern, "*.*")) return 1;
    if (!fnmatch(pattern, name, FNM_CASEFOLD)) return 1;
    size_t n = strlen(pattern);
    return n && pattern[n - 1] == '.' && !strchr(name, '.');
}

/* Names of one host directory matching the pattern, skipping ones already
 * gathered (the overlay's come first). Below a drive root Windows lists "."
 * and ".." first, as readdir does for uncached directories. */
static void find_gather(find_t *f, const char *dir, const char *pattern, int dots)
{
    char **names = NULL;
    int count = 0;
    if (cacheable(dir) && (!under(dir, game_root) || immutable_asset(dir))) {
        pthread_mutex_lock(&listing_lock);
        dir_listing *l = listing_get(dir, 1);
        if (l) {
            names = (char **)malloc(sizeof *names * (size_t)(l->count + 3));
            static const char *const dot_names[] = {".", ".."};
            for (int i = 0; i < 2 && dots; ++i)
                if (find_matches(pattern, dot_names[i])) names[count++] = strdup(dot_names[i]);
            for (int i = 0; i < l->count; ++i)
                if (find_matches(pattern, l->entries[i].name)) names[count++] = strdup(l->entries[i].name);
        }
        pthread_mutex_unlock(&listing_lock);
    } else {
        DIR *d = opendir(dir);
        if (d) {
            int capacity = 0;
            struct dirent *e;
            while ((e = readdir(d))) {
                if (!find_matches(pattern, e->d_name)) continue;
                if (!dots && (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))) continue;
                if (count == capacity) {
                    capacity = capacity ? capacity * 2 : 32;
                    names = (char **)realloc(names, sizeof *names * (size_t)capacity);
                }
                names[count++] = strdup(e->d_name);
            }
            closedir(d);
        }
    }
    struct stat dot_st = {0};
    int dot_state = 0;                            /* the directory's own stat: 1 ok, -1 failed */
    for (int i = 0; i < count; ++i) {
        int duplicate = 0;
        for (int j = 0; j < f->count && !duplicate; ++j) duplicate = !strcasecmp(f->found[j].name, names[i]);
        char host[4096];
        snprintf(host, sizeof host, "%s/%s", dir, names[i]);
        struct stat st;
        /* "." and ".." are no listing entries: they report the directory itself. */
        if (!strcmp(names[i], ".") || !strcmp(names[i], "..")) {
            if (!duplicate && !dot_state) dot_state = cached_stat(dir, &dot_st) ? -1 : 1;
            if (duplicate || dot_state < 0) { free(names[i]); continue; }
            st = dot_st;
        } else if (duplicate || cached_stat(host, &st)) { free(names[i]); continue; }
        f->found = (found_t *)realloc(f->found, sizeof *f->found * (size_t)(f->count + 1));
        f->found[f->count].name = names[i];
        f->found[f->count++].st = st;
    }
    free(names);
}

typedef struct {
    find_t *found;
    const char *pattern;
    size_t prefix;
    int before;
    char directory[512];
} zip_children;

static int zip_child(const zm_entry *e, void *user)
{
    zip_children *c = (zip_children *)user;
    if ((e->flags & ZM_SIDECAR) || e->length <= c->prefix) return 0;
    const char *name = e->path + c->prefix;
    size_t n = e->length - c->prefix, k = 0;
    while (k < n && name[k] != '/' && name[k] != '\\') ++k;
    int directory = k < n;
    char child[512];
    if (!k || k >= sizeof child) return 0;
    memcpy(child, name, k);
    child[k] = 0;
    if (directory && !strcasecmp(child, c->directory)) return 0;
    if (directory) snprintf(c->directory, sizeof c->directory, "%s", child);
    if (!find_matches(c->pattern, child)) return 0;
    find_t *f = c->found;
    for (int j = 0; j < c->before; ++j) if (!strcasecmp(f->found[j].name, child)) return 0;
    f->found = (found_t *)realloc(f->found, sizeof *f->found * (size_t)(f->count + 1));
    f->found[f->count].name = strdup(child);
    zip_stat(directory ? NULL : e, &f->found[f->count++].st);
    return 0;
}

static void zip_gather(find_t *f, const char *norm_dir, const char *pattern, int dots)
{
    const char *folder = norm_dir + sizeof "C:\\Games\\Cryostasis" - 1;
    while (*folder == '\\') ++folder;
    zip_children c = { f, pattern, *folder ? strlen(folder) + 1 : 0, 0, "" };
    static const char *const dot_names[] = {".", ".."};
    for (int i = 0; i < 2 && dots; ++i) {
        int known = 0;
        for (int j = 0; j < f->count && !known; ++j) known = !strcmp(f->found[j].name, dot_names[i]);
        if (known || !find_matches(pattern, dot_names[i])) continue;
        f->found = (found_t *)realloc(f->found, sizeof *f->found * (size_t)(f->count + 1));
        f->found[f->count].name = strdup(dot_names[i]);
        zip_stat(NULL, &f->found[f->count++].st);
    }
    c.before = f->count;
    zm_list(game_zip, folder, zip_child, &c);
}

/* NTFS lists a directory by upper-cased name. The engine numbers material
 * variants in that order and stores the numbers in saves, so the order must not
 * depend on the phone's file system. "." and ".." stay first. */
static int found_order(const void *a, const void *b)
{
    const unsigned char *x = (const unsigned char *)((const found_t *)a)->name;
    const unsigned char *y = (const unsigned char *)((const found_t *)b)->name;
    int dx = !strcmp((const char *)x, ".") ? 0 : !strcmp((const char *)x, "..") ? 1 : 2;
    int dy = !strcmp((const char *)y, ".") ? 0 : !strcmp((const char *)y, "..") ? 1 : 2;
    if (dx != dy) return dx - dy;
    for (;; ++x, ++y) {
        int cx = *x >= 'a' && *x <= 'z' ? *x - 32 : *x;
        int cy = *y >= 'a' && *y <= 'z' ? *y - 32 : *y;
        if (cx != cy || !cx) return cx - cy;
    }
}

static uint32_t find_first(int wide)
{
    char *pattern_path = wide ? void_wstr_utf8(ARG(0)) : void_astr_utf8(ARG(0));
    uint32_t out = ARG(1);
    if (!pattern_path) { void_set_last_error(ERROR_PATH_NOT_FOUND_); return WIN_INVALID_HANDLE; }
    if (!void_vm_writable(out, wide ? 592 : 320)) { free(pattern_path); void_set_last_error(ERROR_INVALID_PARAMETER_); return WIN_INVALID_HANDLE; }
    size_t input_length = strlen(pattern_path);
    if (!input_length || pattern_path[input_length - 1] == '\\' || pattern_path[input_length - 1] == '/') {
        free(pattern_path); void_set_last_error(ERROR_FILE_NOT_FOUND_); return WIN_INVALID_HANDLE;
    }
    char norm[1024];
    if (!normalize(pattern_path, norm, sizeof norm)) { free(pattern_path); void_set_last_error(ERROR_PATH_NOT_FOUND_); return WIN_INVALID_HANDLE; }
    char *slash = strrchr(norm, '\\');
    char pattern[512];
    snprintf(pattern, sizeof pattern, "%s", slash ? slash + 1 : norm);
    if (slash) *slash = 0;
    if (strlen(norm) == 2) strcat(norm, "\\");
    uint64_t start = void_perf_now_ns();
    void_blocking_begin();
    int parent_ok = 0;
    char *host_dir = to_host(norm, &parent_ok, NULL);
    char *extra_dir = overlay_dir(norm);
    struct stat dir_st;
    int dir_ok = host_dir && parent_ok && !cached_stat(host_dir, &dir_st) && S_ISDIR(dir_st.st_mode);
    find_t gathered = {0};
    int dots = strlen(norm) > 3;                  /* not "c:\\" */
    if (extra_dir) find_gather(&gathered, extra_dir, pattern, dots);
    if (dir_ok) find_gather(&gathered, host_dir, pattern, dots);
    int archived = zip_lookup(norm, NULL) == 2;
    if (archived) zip_gather(&gathered, norm, pattern, dots);
    dir_ok |= archived;
    if (gathered.count > 1) qsort(gathered.found, (size_t)gathered.count, sizeof *gathered.found, found_order);
    free(host_dir); free(extra_dir);
    void_blocking_end();
    void_perf_add(VOID_PERF_FIND, void_perf_now_ns() - start, 0);
    if (!dir_ok && !gathered.count) {
        VLOG("[void] FindFirstFile(%s): no directory", pattern_path);
        free(pattern_path);
        void_set_last_error(ERROR_PATH_NOT_FOUND_);
        return WIN_INVALID_HANDLE;
    }
    VLOG("[void] FindFirstFile(%s): %d matches", pattern_path, gathered.count);
    free(pattern_path);
    if (!gathered.count) {
        void_set_last_error(ERROR_FILE_NOT_FOUND_);
        return WIN_INVALID_HANDLE;
    }
    void_object *o = void_object_new(VOID_OBJ_FIND, sizeof(find_t));
    find_t *f = (find_t *)o->data;
    o->destroy = find_destroy;
    *f = gathered;
    fill_find_data(&f->found[f->next++], out, wide);
    return void_handle_new(o);
}
WINAPI_EXPORT(K32, FindFirstFileA, 2) { return find_first(0); }
WINAPI_EXPORT(K32, FindFirstFileW, 2) { return find_first(1); }

static uint32_t find_next(int wide)
{
    void_object *o = void_handle_get(ARG(0), VOID_OBJ_FIND);
    if (!o) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    if (!void_vm_writable(ARG(1), wide ? 592 : 320)) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
    find_t *f = (find_t *)o->data;
    if (f->next < f->count) {
        fill_find_data(&f->found[f->next++], ARG(1), wide);
        return 1;
    }
    void_set_last_error(ERROR_NO_MORE_FILES_);
    return 0;
}
WINAPI_EXPORT(K32, FindNextFileA, 2) { return find_next(0); }
WINAPI_EXPORT(K32, FindNextFileW, 2) { return find_next(1); }

WINAPI_EXPORT(K32, FindClose, 1)
{
    if (!void_handle_get(ARG(0), VOID_OBJ_FIND)) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    void_handle_close(ARG(0));
    return 1;
}

/* ------------------------------------------------------------- mappings */
typedef struct {
    int fd; uint64_t size; uint32_t protect;
    int archive, packed;
    uint64_t bias;
    uint64_t identity, cached_offset;
    uint32_t cached_size;
    uint8_t *cached;
} mapping_t;
static uint64_t mapping_identity;
#define ARCHIVE_READ_AHEAD 65536u

static void mapping_destroy(void_object *o)
{
    mapping_t *m = (mapping_t *)o->data;
    if (m->fd >= 0) close(m->fd);
    free(m->cached);
}

WINAPI_EXPORT(K32, CreateFileMappingA, 6)
{
    uint32_t file = ARG(0), protect = ARG(2);
    uint64_t size = ((uint64_t)ARG(3) << 32) | ARG(4);
    int fd, archive = 0, packed = 0;
    uint64_t bias = 0;
    if (file == WIN_INVALID_HANDLE) {
        /* A mapping backed by the paging file: anonymous shared memory. The
         * temporary file on the profile's (FUSE) storage cost 20-30 ms of
         * create, resize and unlink with the guest machine held (FMOD makes
         * one per stream; the audio producer waited for it). That path stays
         * as the fallback, with the machine released for its I/O. */
        if (!size) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
        fd = (int)syscall(__NR_memfd_create, "bioshock-mapping", 1u /* MFD_CLOEXEC */);
        if (fd >= 0 && ftruncate(fd, (off_t)size)) { close(fd); fd = -1; }
        if (fd < 0) {
            char path[1100];
            snprintf(path, sizeof path, "%s/Temp/.mapping-XXXXXX", data_root);
            int error = 0, stage = 0;
            void_blocking_begin();
            fd = mkstemp(path);
            if (fd < 0) { error = errno; stage = 1; }
            else if (ftruncate(fd, (off_t)size)) { error = errno; stage = 2; unlink(path); close(fd); fd = -1; }
            else if (unlink(path)) { error = errno; stage = 3; close(fd); fd = -1; }
            void_blocking_end();
            if (fd < 0) {
                void_log("[mapping] temporary %s failed path=%s error=%s",
                         stage == 1 ? "create" : stage == 2 ? "resize" : "unlink", path, strerror(error));
                void_set_last_error(stage == 1 ? ERROR_INVALID_PARAMETER_ : stage == 2 ? ERROR_NOT_ENOUGH_MEMORY_ :
                                    void_errno_to_win32(error));
                return 0;
            }
        }
    } else {
        file_t *f = file_get(file);
        if (!f) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
        gather_stop(f);
        if ((protect & 0xFFu) != 0x02u)
            __atomic_store_n(&read_untracked_writes, 1, __ATOMIC_SEQ_CST);
        packed = f->packed;
        if (packed && (protect & 0xFFu) != 0x02u) { void_set_last_error(ERROR_ACCESS_DENIED_); return 0; }
        archive = archive_path(f->host_path) || packed;
        if (archive && (protect & 0xFFu) != 0x02u) archive_changed(f->host_path);
        bias = f->bias;
        struct stat st;
        if (file_stat(f, &st)) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
        fd = dup(f->fd);
        if (fd < 0) { void_set_last_error(void_errno_to_win32(errno)); return 0; }
        if (!size) size = (uint64_t)st.st_size;
        else if (size > (uint64_t)st.st_size && (protect & 0xFFu) == 0x04u) {
            if (ftruncate(fd, (off_t)size)) { close(fd); void_set_last_error(ERROR_ACCESS_DENIED_); return 0; }
        }
    }
    void_object *o = void_object_new(VOID_OBJ_MAPPING, sizeof(mapping_t));
    mapping_t *m = (mapping_t *)o->data;
    m->fd = fd;
    m->size = size;
    m->protect = protect;
    m->archive = archive;
    m->packed = packed;
    m->bias = bias;
    m->identity = ++mapping_identity;
    o->destroy = mapping_destroy;
    void_set_last_error(0);
    return void_handle_new(o);
}

WINAPI_EXPORT(K32, OpenFileMappingA, 3)
{
    void_set_last_error(ERROR_FILE_NOT_FOUND_);
    return 0;
}

WINAPI_EXPORT(K32, MapViewOfFile, 5)
{
    void_object *o = void_handle_get(ARG(0), VOID_OBJ_MAPPING);
    if (!o) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    mapping_t *m = (mapping_t *)o->data;
    uint32_t access = ARG(1);
    uint64_t offset = ((uint64_t)ARG(2) << 32) | ARG(3);
    uint64_t size = ARG(4) ? ARG(4) : m->size - offset;
    if (offset > m->size || size > 0x7FFF0000u || !size) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
    int writable = (access & 2u) != 0 || (access & 1u) != 0;
    /* FILE_MAP_ALL_ACCESS (0xF001F) includes the COPY bit as well as WRITE.
     * Windows defines it as FILE_MAP_WRITE, so WRITE takes precedence: treating
     * every bit-0 request as private silently loses H5's mapped save payload. */
    int shared = !(access & 1u) || (access & 2u);
    if (m->packed && writable && shared) { void_set_last_error(ERROR_ACCESS_DENIED_); return 0; }
    if (m->archive && writable && shared)
        __atomic_store_n(&archive_cache_disabled, 1, __ATOMIC_RELEASE);
    uint64_t start = void_perf_now_ns();
    uint32_t va = 0;
    int read_fd = -1;
    /* A read-only window of a read-only mapping (the .pak archives) is read
     * in one call: on shared storage each page fault of a file mapping is a
     * separate FUSE round trip taken with the guest machine held. */
    if (!writable && (m->protect & 0xFFu) == 0x02u && size <= (16u << 20)) {
        int cached = m->archive && size <= ARCHIVE_READ_AHEAD &&
            !__atomic_load_n(&archive_cache_disabled, __ATOMIC_ACQUIRE);
        if (cached && m->cached && offset >= m->cached_offset &&
            offset - m->cached_offset <= m->cached_size && size <= m->cached_size - (offset - m->cached_offset)) {
            va = void_vm_alloc(0, (uint32_t)size, 0x3000u, 0x04u);
            if (va) memcpy(GPTR(va), m->cached + (offset - m->cached_offset), (size_t)size);
        }
        if (!va) {
            /* Its own descriptor: the mapping may be closed by another thread meanwhile. */
            read_fd = dup(m->fd);
            va = read_fd >= 0 ? void_vm_alloc(0, (uint32_t)size, 0x3000u, 0x04u) : 0;
            if (va) {
                CRYO_LS_SITE("file.read", 0, 0);
                CRYO_LS_SCOPE(CLS_READ, 0);
                uint64_t identity = m->identity;
                uint32_t handle = ARG(0);
                uint64_t read_size = cached ? (m->size - offset < ARCHIVE_READ_AHEAD ? m->size - offset : ARCHIVE_READ_AHEAD) : size;
                if (read_size < size) read_size = size;
                uint8_t *block = cached ? malloc((size_t)read_size) : NULL;
                if (!block) read_size = size;
                uint8_t *target = block ? block : GPTR(va);
                void_blocking_begin();
                uint64_t done = 0;
                int failed = 0;
                while (done < read_size) {
                    ssize_t got = pread(read_fd, target + done, (size_t)(read_size - done), (off_t)(m->bias + offset + done));
                    if (got < 0 && errno == EINTR) continue;
                    if (got < 0) { failed = 1; break; }
                    if (got == 0) break;          /* past the end: zero-filled, as a mapping */
                    done += (uint64_t)got;
                }
                loadstat.bytes = done;
                void_blocking_end();
                if (block && !failed) {
                    memset(block + done, 0, (size_t)(read_size - done));
                    memcpy(GPTR(va), block, (size_t)size);
                    /* The original handle can have been closed and reused during I/O. */
                    void_object *current = void_handle_get(handle, VOID_OBJ_MAPPING);
                    mapping_t *live = current ? current->data : NULL;
                    if (live && live->identity == identity && !__atomic_load_n(&archive_cache_disabled, __ATOMIC_ACQUIRE)) {
                        free(live->cached); live->cached = block; block = NULL;
                        live->cached_offset = offset; live->cached_size = (uint32_t)read_size;
                    }
                }
                free(block);
                if (failed) {
                    /* A read error is not data: let the real mapping report it. */
                    void_vm_free(va, 0, 0x8000u);
                    va = 0;
                }
            }
        }
        if (va) {
            uint32_t old = 0;
            void_vm_protect(va, (uint32_t)size, 0x02u, &old);
        }
    }
    if (!va) va = void_vm_map_file(read_fd >= 0 ? read_fd : m->fd, m->bias + offset, (uint32_t)size, writable, shared);
    if (read_fd >= 0) close(read_fd);
    void_perf_add(VOID_PERF_FILE_MAP, void_perf_now_ns() - start, size);
    VLOG("[void] MapViewOfFile(%08X, off %llX, %llX) = %08X", ARG(0), (unsigned long long)offset,
        (unsigned long long)size, va);
    return va;
}

WINAPI_EXPORT(K32, UnmapViewOfFile, 1) { return (uint32_t)void_vm_unmap_file(ARG(0)); }

/* Shared views write through the page cache; msync only orders the write-back. */
WINAPI_EXPORT(K32, FlushViewOfFile, 2)
{
    uint32_t address = ARG(0), size = ARG(1);
    if (!address || !void_vm_readable(address, 1)) { void_set_last_error(487u); return 0; }  /* ERROR_INVALID_ADDRESS */
    uint32_t page = address & ~(GUEST_PAGE - 1);
    uint32_t span = size ? size + (address - page) : GUEST_PAGE;
    span = (span + GUEST_PAGE - 1) & ~(GUEST_PAGE - 1);
    if (msync(GPTR(page), span, MS_ASYNC)) VLOG("[void] FlushViewOfFile(%08X): %s", address, strerror(errno));
    return 1;
}

static int filetime_to_unix(uint64_t value, struct timespec *out)
{
    /* The high bit denotes negative NT relative times, not an absolute FILETIME.
     * The documented -1 sentinel is handled by SetFileTime before conversion. */
    if (value > INT64_MAX) return 0;
    int64_t seconds = (int64_t)(value / 10000000u) - INT64_C(11644473600);
    out->tv_sec = (time_t)seconds;
    out->tv_nsec = (long)(value % 10000000u) * 100;
    return (int64_t)out->tv_sec == seconds;
}

WINAPI_EXPORT(K32, SetFileTime, 4)
{
    file_t *f = file_get(ARG(0));
    if (f && f->blob) file_real(f);
    if (!f || f->fd < 0 || f->std_stream) { void_set_last_error(ERROR_INVALID_HANDLE_); return 0; }
    /* GENERIC_WRITE and GENERIC_ALL include FILE_WRITE_ATTRIBUTES (0x100). */
    if (!(f->granted_access & (GENERIC_WRITE_ | 0x10000000u | 0x100u))) {
        void_set_last_error(ERROR_ACCESS_DENIED_); return 0;
    }
    uint64_t requested[3] = {0, 0, 0};
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t address = ARG(i + 1);
        if (address) {
            if (!void_vm_readable(address, 8)) { void_set_last_error(998u); return 0; } /* ERROR_NOACCESS */
            memcpy(&requested[i], GPTR(address), 8);
        }
    }
    struct stat st;
    if (file_stat(f, &st)) { void_set_last_error(void_errno_to_win32(errno)); return 0; }
    /* POSIX cannot change creation time. H5's saving path passes the unchanged
     * GetFileTime creation value; accept that, and report other requests rather
     * than claiming to have changed an unrelated ctime field. */
    if (requested[0] && requested[0] != UINT64_MAX &&
        requested[0] != unix_to_filetime(st.st_ctim.tv_sec, st.st_ctim.tv_nsec)) {
        void_set_last_error(ERROR_NOT_SUPPORTED_); return 0;
    }
    struct timespec times[2] = { {0, UTIME_OMIT}, {0, UTIME_OMIT} };
    struct timespec kept[2] = { f->kept_times[0], f->kept_times[1] };
    unsigned mask = f->keep_times;
    int update = 0;
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t value = requested[i + 1];
        if (!value) continue;          /* NULL and a zero FILETIME leave it alone. */
        if (value == UINT64_MAX) {
            kept[i] = i ? st.st_mtim : st.st_atim;
            mask |= 1u << i;
        } else {
            if (!filetime_to_unix(value, &times[i])) { void_set_last_error(ERROR_INVALID_PARAMETER_); return 0; }
            mask &= ~(1u << i);
            update = 1;
        }
    }
    if (update) {
        if (f->host_path) listing_forget_parent(f->host_path, 0);
        int result;
        do { result = futimens(f->fd, times); } while (result && errno == EINTR);
        if (result) { void_set_last_error(void_errno_to_win32(errno)); return 0; }
    }
    f->kept_times[0] = kept[0]; f->kept_times[1] = kept[1]; f->keep_times = mask;
    return 1;
}
