#define _GNU_SOURCE
#include "r10_warm.h"
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#ifdef __ANDROID__
#include <android/asset_manager.h>
#endif

extern void void_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define WARM_LIMIT 4096u
#define WARM_MAGIC "R10WARM1"
#define WARM_VERSION 1u

typedef struct warm_header {
    char magic[8];
    uint32_t version, count;
    uint64_t library_key;
} warm_header;
typedef struct warm_slot {
    r10_warm_recipe recipe;
    uint32_t program, program_options;
    uint8_t state; /* 0 queued, 1 building, 2 complete */
} warm_slot;
_Static_assert(sizeof(warm_header) == 24, "warm header layout");
_Static_assert(sizeof(r10_warm_recipe) == 24, "warm recipe layout");

static warm_slot slots[WARM_LIMIT];
static uint32_t recipe_count, schedule_count, completed_count, warm_total;
static uint64_t library_key;
static char recipe_path[1200];
static int active, dirty;
static pthread_mutex_t warm_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t save_ready = PTHREAD_COND_INITIALIZER;
static pthread_t save_thread;
static int save_thread_started, save_stop, save_pending;
static uint32_t save_generation;
#ifdef __ANDROID__
static AAssetManager *asset_manager;
void r10_warm_set_manager(void *manager) { asset_manager = (AAssetManager *)manager; }
#else
void r10_warm_set_manager(void *manager) { (void)manager; }
#endif

static int save_snapshot(const char *path, uint64_t key, const r10_warm_recipe *recipes, uint32_t count)
{
    char tmp[1240];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return 0;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return 0;
    FILE *f = fdopen(fd, "wb");
    if (!f) { close(fd); unlink(tmp); return 0; }
    warm_header h = { WARM_MAGIC, WARM_VERSION, count, key };
    int ok = fwrite(&h, sizeof h, 1, f) == 1;
    for (uint32_t i = 0; ok && i < count; ++i)
        ok = fwrite(&recipes[i], sizeof recipes[i], 1, f) == 1;
    if (fflush(f)) ok = 0;
    if (ok && fsync(fd)) ok = 0;
    if (fclose(f)) ok = 0;
    if (ok && !rename(tmp, path)) return 1;
    unlink(tmp);
    return 0;
}

static void *save_worker(void *unused)
{
    (void)unused;
    for (;;) {
        pthread_mutex_lock(&warm_lock);
        while (!save_pending && !save_stop) pthread_cond_wait(&save_ready, &warm_lock);
        if (save_stop && !save_pending) { pthread_mutex_unlock(&warm_lock); break; }
        save_pending = 0;
        uint32_t generation = save_generation;
        pthread_mutex_unlock(&warm_lock);
        struct timespec delay = { 0, 500000000 };
        nanosleep(&delay, NULL);
        pthread_mutex_lock(&warm_lock);
        if (generation != save_generation && !save_stop) {
            save_pending = 1;
            pthread_mutex_unlock(&warm_lock);
            continue;
        }
        uint32_t count = recipe_count;
        uint64_t key = library_key;
        int stop = save_stop;
        char path[sizeof recipe_path];
        memcpy(path, recipe_path, sizeof path);
        r10_warm_recipe *copy = count ? malloc((size_t)count * sizeof *copy) : NULL;
        if (copy) for (uint32_t i = 0; i < count; ++i) copy[i] = slots[i].recipe;
        pthread_mutex_unlock(&warm_lock);
        int ok = copy && save_snapshot(path, key, copy, count);
        free(copy);
        pthread_mutex_lock(&warm_lock);
        if (ok && generation == save_generation) dirty = 0;
        if (!ok && !stop) save_pending = 1;
        pthread_mutex_unlock(&warm_lock);
        if (stop) break;
        if (!ok) {
            struct timespec retry = { 5, 0 };
            nanosleep(&retry, NULL);
        }
    }
    return NULL;
}

static int add_recipe(r10_warm_recipe r)
{
    for (uint32_t i = 0; i < recipe_count; ++i)
        if (slots[i].recipe.vs_hash == r.vs_hash && slots[i].recipe.ps_hash == r.ps_hash &&
            slots[i].recipe.variant == r.variant) return 0;
    if (recipe_count == WARM_LIMIT) return 0;
    slots[recipe_count++].recipe = r;
    return 1;
}

static void load_bytes(const uint8_t *data, size_t size, const char *source)
{
    if (size < sizeof(warm_header)) return;
    warm_header h;
    memcpy(&h, data, sizeof h);
    if (memcmp(h.magic, WARM_MAGIC, 8) || h.version != WARM_VERSION || h.count > WARM_LIMIT ||
        size != sizeof h + (size_t)h.count * sizeof(r10_warm_recipe)) return;
    uint32_t before = recipe_count;
    for (uint32_t i = 0; i < h.count; ++i) {
        r10_warm_recipe r;
        memcpy(&r, data + sizeof h + (size_t)i * sizeof r, sizeof r);
        add_recipe(r);
    }
    if (recipe_count != before) void_log("[r10] GLES warm recipes loaded %u from %s", recipe_count - before, source);
}

static void load_file(FILE *f, const char *source)
{
    if (fseek(f, 0, SEEK_END)) return;
    long length = ftell(f);
    if (length < (long)sizeof(warm_header) || length > (long)(sizeof(warm_header) + WARM_LIMIT * sizeof(r10_warm_recipe)) ||
        fseek(f, 0, SEEK_SET)) return;
    uint8_t *data = malloc((size_t)length);
    if (!data) return;
    if (fread(data, 1, (size_t)length, f) == (size_t)length) load_bytes(data, (size_t)length, source);
    free(data);
}

static void load_shipped(void)
{
#ifdef __ANDROID__
    if (asset_manager) {
        AAsset *asset = AAssetManager_open(asset_manager, "warm/gles.bin", AASSET_MODE_BUFFER);
        if (asset) {
            off64_t length = AAsset_getLength64(asset);
            if (length > 0 && length <= (off64_t)(sizeof(warm_header) + WARM_LIMIT * sizeof(r10_warm_recipe))) {
                uint8_t *data = malloc((size_t)length);
                if (data && AAsset_read(asset, data, (size_t)length) == length) load_bytes(data, (size_t)length, "APK asset");
                free(data);
            }
            AAsset_close(asset);
        }
    }
#endif
}

void r10_warm_init(uint64_t key, const char *userdata, int enabled)
{
    pthread_mutex_lock(&warm_lock);
    active = enabled != 0;
    save_thread_started = save_stop = save_pending = 0;
    save_generation = 0;
    library_key = key;
    recipe_count = schedule_count = completed_count = warm_total = 0;
    dirty = 0;
    memset(slots, 0, sizeof slots);
    recipe_path[0] = 0;
    pthread_mutex_unlock(&warm_lock);
    if (!active || !userdata || !*userdata) return;
    if (snprintf(recipe_path, sizeof recipe_path, "%s/r10-warm-gles.bin", userdata) >= (int)sizeof recipe_path) {
        recipe_path[0] = 0; return;
    }
    load_shipped();
    FILE *f = fopen(recipe_path, "rb");
    if (f) { load_file(f, "userdata"); fclose(f); }
    pthread_mutex_lock(&warm_lock);
    schedule_count = recipe_count;
    pthread_mutex_unlock(&warm_lock);
    void_log("[r10] GLES warm recipes total=%u enabled=1", recipe_count);
    if (pthread_create(&save_thread, NULL, save_worker, NULL) == 0) save_thread_started = 1;
    else void_log("[r10] GLES warm recipe background writer unavailable; shutdown save remains enabled");
}

void r10_warm_record(uint64_t vs_hash, uint64_t ps_hash, uint32_t options, uint32_t variant)
{
    pthread_mutex_lock(&warm_lock);
    if (active) {
        r10_warm_recipe r = { vs_hash, ps_hash, options, variant };
        if (add_recipe(r)) {
            dirty = 1;
            ++save_generation;
            save_pending = 1;
            pthread_cond_signal(&save_ready);
        }
    }
    pthread_mutex_unlock(&warm_lock);
}

void r10_warm_set_total(uint32_t total)
{
    pthread_mutex_lock(&warm_lock);
    warm_total = total;
    pthread_mutex_unlock(&warm_lock);
}

uint32_t r10_warm_recipe_count(void)
{
    pthread_mutex_lock(&warm_lock);
    uint32_t n = active ? recipe_count : 0;
    pthread_mutex_unlock(&warm_lock);
    return n;
}

uint32_t r10_warm_schedule_count(void)
{
    pthread_mutex_lock(&warm_lock);
    uint32_t n = active ? schedule_count : 0;
    pthread_mutex_unlock(&warm_lock);
    return n;
}

int r10_warm_recipe_at(uint32_t index, r10_warm_recipe *out)
{
    pthread_mutex_lock(&warm_lock);
    int ok = active && out && index < schedule_count;
    if (ok) *out = slots[index].recipe;
    pthread_mutex_unlock(&warm_lock);
    return ok;
}

void r10_warm_skip(uint32_t index)
{
    pthread_mutex_lock(&warm_lock);
    if (active && index < schedule_count && slots[index].state == 0) slots[index].state = 3;
    pthread_mutex_unlock(&warm_lock);
}

void r10_warm_cached(uint32_t index)
{
    pthread_mutex_lock(&warm_lock);
    if (active && index < schedule_count && slots[index].state == 0) slots[index].state = 2;
    pthread_mutex_unlock(&warm_lock);
}

int r10_warm_next(uint32_t *index, r10_warm_recipe *out)
{
    pthread_mutex_lock(&warm_lock);
    int found = 0;
    if (active && index && out) for (uint32_t i = 0; i < schedule_count; ++i) {
        if (!slots[i].state) {
            slots[i].state = 1;
            *index = i; *out = slots[i].recipe; found = 1; break;
        }
    }
    pthread_mutex_unlock(&warm_lock);
    return found;
}

void r10_warm_complete(uint32_t index, int ok, uint32_t program, uint32_t options)
{
    pthread_mutex_lock(&warm_lock);
    if (active && index < schedule_count && slots[index].state == 1) {
        slots[index].state = 2;
        slots[index].program = ok ? program : 0;
        slots[index].program_options = options;
        ++completed_count;
    }
    pthread_mutex_unlock(&warm_lock);
}

int r10_warm_take_program(uint64_t vs, uint64_t ps, uint32_t options, uint32_t variant, uint32_t *program)
{
    pthread_mutex_lock(&warm_lock);
    int found = 0;
    if (active && program) for (uint32_t i = 0; i < schedule_count; ++i) {
        warm_slot *s = &slots[i];
        if (s->state == 2 && s->program && s->recipe.vs_hash == vs && s->recipe.ps_hash == ps &&
            s->program_options == options && s->recipe.variant == variant) {
            *program = s->program; s->program = 0; found = 1; break;
        }
    }
    pthread_mutex_unlock(&warm_lock);
    return found;
}

int r10_warm_program_at(uint32_t index, r10_warm_recipe *recipe, uint32_t *program)
{
    pthread_mutex_lock(&warm_lock);
    int ok = active && index < schedule_count && slots[index].program != 0;
    if (ok) { if (recipe) *recipe = slots[index].recipe; if (program) *program = slots[index].program; }
    pthread_mutex_unlock(&warm_lock);
    return ok;
}

void r10_warm_progress(uint32_t *done, uint32_t *total)
{
    pthread_mutex_lock(&warm_lock);
    if (done) *done = active ? completed_count : 0;
    if (total) *total = active ? warm_total : 0;
    pthread_mutex_unlock(&warm_lock);
}

void r10_warm_shutdown(void)
{
    pthread_mutex_lock(&warm_lock);
    int join = save_thread_started;
    save_stop = 1;
    if (dirty && recipe_path[0]) save_pending = 1;
    pthread_cond_broadcast(&save_ready);
    pthread_mutex_unlock(&warm_lock);
    if (join) pthread_join(save_thread, NULL);
    pthread_mutex_lock(&warm_lock);
    save_thread_started = 0;
    int save = active && dirty && recipe_path[0];
    uint32_t count = recipe_count;
    uint64_t key = library_key;
    r10_warm_recipe *copy = save ? malloc((size_t)count * sizeof *copy) : NULL;
    if (copy) for (uint32_t i = 0; i < count; ++i) copy[i] = slots[i].recipe;
    char path[sizeof recipe_path];
    memcpy(path, recipe_path, sizeof path);
    pthread_mutex_unlock(&warm_lock);
    if (!save) { free(copy); return; }
    int ok = copy && save_snapshot(path, key, copy, count);
    free(copy);
    pthread_mutex_lock(&warm_lock);
    if (ok) dirty = 0;
    pthread_mutex_unlock(&warm_lock);
    if (ok) void_log("[r10] GLES warm recipes saved=%u", count);
    else void_log("[r10] GLES warm recipe save failed");
}
