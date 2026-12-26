#define _GNU_SOURCE
#include "cryo_loadstat.h"
#include "cryo_input_mode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include <errno.h>
#include <stddef.h>

void void_log(const char *, ...);
cryo_ls_counter cryo_ls_counters[CLS_COUNT];
int cryo_ls_enabled;
int cryo_ls_cpu_enabled;
pthread_t cryo_ls_main_thread;
int cryo_ls_sites_enabled;
__thread uint32_t cryo_ls_guest_return;
__thread uint32_t cryo_ls_guest_sp;
enum { SITE_SLOTS = 512 };
typedef struct {
    const char *primitive;
    uint32_t caller, timeout;
    int function;
    uint64_t calls, ns, cpu, self_ns, self_cpu, max_ns;
} site_row;
static site_row site_rows[SITE_SLOTS];
static uint64_t site_dropped;
static pthread_mutex_t site_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread cryo_ls_site_scope *site_top;
/* Weak so the standalone file/loadstat harnesses need no guest machine. */
extern uint64_t void_cryo_wait_origin(void) __attribute__((weak));
extern void cryo_asset_load_end(void) __attribute__((weak));
uint32_t cryo_ls_site_caller(void)
{
    if (site_top) return site_top->caller;
    return void_cryo_wait_origin ? (uint32_t)void_cryo_wait_origin() : 0;
}
void cryo_ls_site_begin(cryo_ls_site_scope *s, const char *primitive,
                        uint32_t caller, uint32_t timeout)
{
    if (!cryo_ls_sites_enabled || !__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED) ||
        !pthread_equal(pthread_self(), cryo_ls_main_thread)) return;
    int saved = errno;
    s->primitive = primitive;
    uint64_t origin = caller ? caller : site_top ?
        (uint64_t)site_top->caller | (uint64_t)site_top->function << 32 :
        void_cryo_wait_origin ? void_cryo_wait_origin() : 0;
    s->caller = (uint32_t)origin;
    s->function = (origin >> 32) != 0 || !strcmp(primitive, "machine.function");
    s->timeout = timeout;
    s->child_ns = s->child_cpu = 0;
    s->parent = site_top;
    s->start = cryo_ls_clock(CLOCK_MONOTONIC);
    if (!s->start) { errno = saved; return; }
    s->cpu = cryo_ls_clock(CLOCK_THREAD_CPUTIME_ID);
    site_top = s;
    errno = saved;
}
void cryo_ls_site_finish(cryo_ls_site_scope *s)
{
    if (!s->start) return;
    int saved = errno;
    uint64_t end = cryo_ls_clock(CLOCK_MONOTONIC);
    uint64_t cpu = cryo_ls_clock(CLOCK_THREAD_CPUTIME_ID);
    uint64_t ns = end >= s->start ? end - s->start : 0;
    cpu = cpu >= s->cpu ? cpu - s->cpu : 0;
    site_top = s->parent;
    if (s->parent) { s->parent->child_ns += ns; s->parent->child_cpu += cpu; }
    unsigned hash = s->caller * 2654435761u ^ s->timeout ^ s->function;
    for (const char *p = s->primitive; *p; ++p) hash = hash * 33u + (unsigned char)*p;
    pthread_mutex_lock(&site_lock);
    unsigned i;
    for (i = 0; i < SITE_SLOTS; ++i) {
        site_row *r = &site_rows[(hash + i) % SITE_SLOTS];
        if (!r->primitive) {
            r->primitive = s->primitive; r->caller = s->caller; r->timeout = s->timeout; r->function = s->function;
        }
        if (r->caller != s->caller || r->timeout != s->timeout || r->function != s->function || strcmp(r->primitive, s->primitive)) continue;
        ++r->calls; r->ns += ns; r->cpu += cpu;
        r->self_ns += ns >= s->child_ns ? ns - s->child_ns : 0;
        r->self_cpu += cpu >= s->child_cpu ? cpu - s->child_cpu : 0;
        if (ns > r->max_ns) r->max_ns = ns;
        break;
    }
    if (i == SITE_SLOTS) ++site_dropped;
    pthread_mutex_unlock(&site_lock);
    s->start = 0;
    errno = saved;
}
/* These are interval tables, reset at begin/end under site_lock. Main-only
 * scopes can complete while a worker snapshots. A scope spanning boundaries
 * is charged in full on completion, just like the original phase counters.
 * The load boundary may abort/start on a worker; no TLS state is reset. */
static void site_boundary(const char *kind, unsigned n, int print)
{
    if (!cryo_ls_sites_enabled) return;
    site_row rows[SITE_SLOTS]; uint64_t dropped;
    pthread_mutex_lock(&site_lock);
    memcpy(rows, site_rows, sizeof rows); dropped = site_dropped;
    memset(site_rows, 0, sizeof site_rows); site_dropped = 0;
    pthread_mutex_unlock(&site_lock);
    if (!print) return;
    unsigned used = 0;
    for (unsigned i = 0; i < SITE_SLOTS; ++i) {
        site_row *r = &rows[i];
        if (!r->primitive) continue;
        ++used;
        void_log("[%s-site] n=%u primitive=%s caller=%08X timeout=%u count=%llu "
                 "total_ms=%.3f max_ms=%.3f cpu_ms=%.3f self_ms=%.3f self_cpu_ms=%.3f self_offcpu_ms=%.3f caller_kind=%s",
                 kind, n, r->primitive, r->caller, r->timeout, (unsigned long long)r->calls,
                 r->ns/1e6, r->max_ns/1e6, r->cpu/1e6, r->self_ns/1e6, r->self_cpu/1e6,
                 (r->self_ns > r->self_cpu ? r->self_ns-r->self_cpu : 0)/1e6,
                 r->function ? "function" : r->caller ? "return" : "unknown");
    }
    void_log("[%s-sites] n=%u used=%u capacity=%u dropped=%llu main_only=1 completion_charged=1",
             kind, n, used, SITE_SLOTS, (unsigned long long)dropped);
}
static pthread_mutex_t state_lock = PTHREAD_MUTEX_INITIALIZER;
static clockid_t main_clock;
static int main_clock_ok, boot_active, active, armed, area_seen, area_touched, previous = -1;
static unsigned sequence, completed_sequence;
static char map[64] = "unknown", active_map[64] = "unknown";
typedef struct { cryo_ls_counter c[CLS_COUNT]; uint64_t wall, proc, main; } snapshot;
static snapshot boot_start, load_start;
static cryo_input_detector ready_input;
static int gameplay_confirmed;

static void sample(snapshot *s)
{
    s->wall = cryo_ls_clock(CLOCK_MONOTONIC);
    s->proc = cryo_ls_clock(CLOCK_PROCESS_CPUTIME_ID);
    s->main = main_clock_ok ? cryo_ls_clock(main_clock) : 0;
    for (int i = 0; i < CLS_COUNT; ++i) {
#define GET(F) s->c[i].F = __atomic_load_n(&cryo_ls_counters[i].F, __ATOMIC_RELAXED)
        GET(calls); GET(ns); GET(bytes); GET(fallbacks);
        GET(main_ns); GET(main_cpu_ns);
#undef GET
    }
}
static double delta_ms(uint64_t a, uint64_t b) { return a >= b ? (a - b) / 1e6 : 0; }
static double rss_mb(void)
{
    long resident = 0;
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f) return -1;
    unsigned long pages;
    int ok = fscanf(f, "%lu %ld", &pages, &resident) == 2;
    fclose(f);
    return ok ? (double)resident * sysconf(_SC_PAGESIZE) / 1048576.0 : -1;
}
/* A field of /proc/self/status (kB) in MB: RssAnon is the game's own memory, RssFile are pages of mapped files. */
void void_heap_load_end(void);   /* memory.c */
static double status_mb(const char *field)
{
    char line[128]; long kb = -1; size_t n = strlen(field);
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return -1;
    while (kb < 0 && fgets(line, sizeof line, f)) if (!strncmp(line, field, n) && line[n] == ':') kb = strtol(line + n + 1, NULL, 10);
    fclose(f);
    return kb < 0 ? -1 : kb / 1024.0;
}
static void emit(const char *kind, const snapshot *start, int aborted)
{
    int saved = errno;
    snapshot end; sample(&end);
    cryo_ls_counter c[CLS_COUNT];
    for (int i = 0; i < CLS_COUNT; ++i) {
#define DIFF(F) c[i].F = end.c[i].F - start->c[i].F
        DIFF(calls); DIFF(ns); DIFF(bytes); DIFF(fallbacks);
        DIFF(main_ns); DIFF(main_cpu_ns);
#undef DIFF
    }
#define N(P) (unsigned long long)c[P].calls
#define T(P) (c[P].ns / 1e6)
#define B(P) (c[P].bytes / 1048576.0)
    void_log("[%s] n=%u map=%s wall_ms=%.2f proc_cpu_ms=%.2f main_cpu_ms=%.2f "
        "open=%llu/%.2f read=%llu/%.3f/%.2f bc=%llu/%.2f upload=%llu/%.3f/%.2f "
        "fx=%llu/%.2f pipe=%llu/%.2f inflate=%llu/%llu/%.2f fmod=%llu/%.2f wait=%.2f rss_mb=%.1f "
        "inflate_out_mib=%.3f readfile_calls=%llu read_syscalls=%llu rss_anon_mb=%.1f rss_file_mb=%.1f swap_mb=%.1f%s", kind, !strcmp(kind, "boot") ? 0 : sequence,
        !strcmp(kind, "boot") ? map : active_map, delta_ms(end.wall, start->wall),
        delta_ms(end.proc, start->proc), main_clock_ok ? delta_ms(end.main, start->main) : -1.0,
        N(CLS_OPEN), T(CLS_OPEN), N(CLS_READ), B(CLS_READ), T(CLS_READ), N(CLS_BC), T(CLS_BC),
        N(CLS_UPLOAD), B(CLS_UPLOAD), T(CLS_UPLOAD), N(CLS_FX), T(CLS_FX), N(CLS_PIPE), T(CLS_PIPE),
        (unsigned long long)(c[CLS_INFLATE].calls >= c[CLS_INFLATE].fallbacks ?
            c[CLS_INFLATE].calls - c[CLS_INFLATE].fallbacks : 0),
        (unsigned long long)c[CLS_INFLATE].fallbacks, T(CLS_INFLATE),
        N(CLS_FMOD), T(CLS_FMOD), T(CLS_WAIT), rss_mb(), B(CLS_INFLATE), N(CLS_READFILE), N(CLS_READ_SYSCALL), status_mb("RssAnon"), status_mb("RssFile"), status_mb("VmSwap"), aborted ? " aborted=1" : "");
    static const char *names[CLS_COUNT] = {"open", "read", "bc", "upload", "fx", "pipe", "inflate", "fmod", "wait", "write", "cook", "read_syscall", "readfile"};
    double wall = delta_ms(end.wall, start->wall);
    double cpu = main_clock_ok ? delta_ms(end.main, start->main) : -1;
    void_log("[%s-cpu] n=%u wall_ms=%.2f main_cpu_ms=%.2f main_offcpu_ms=%.2f%s",
        kind, !strcmp(kind,"boot") ? 0 : sequence, wall, cpu,
        cpu < 0 ? -1 : wall > cpu ? wall - cpu : 0, aborted ? " aborted=1" : "");
    for (int i=0; cryo_ls_cpu_enabled && i<CLS_COUNT; ++i) {
        double w=c[i].main_ns/1e6, t=c[i].main_cpu_ns/1e6;
        void_log("[%s-phase] n=%u phase=%s main_wall_ms=%.2f main_cpu_ms=%.2f main_offcpu_ms=%.2f",
            kind, !strcmp(kind,"boot") ? 0 : sequence, names[i], w, t, w > t ? w-t : 0);
    }
#undef N
#undef T
#undef B
    extern void cryo_cook_cache_summary(const char *, unsigned, const char *) __attribute__((weak));
    if (cryo_cook_cache_summary)
        cryo_cook_cache_summary(kind, !strcmp(kind, "boot") ? 0 : sequence,
                               !strcmp(kind, "boot") ? map : active_map);
    site_boundary(kind, !strcmp(kind, "boot") ? 0 : sequence, 1);
    errno = saved;
}
/* /proc starttime is in boot ticks. Translate to CLOCK_MONOTONIC's epoch,
 * accounting for suspend before this process existed. Fallback: init instant. */
static uint64_t process_start(uint64_t now)
{
    char text[4096]; uint64_t result = now;
    FILE *f = fopen("/proc/self/stat", "r");
    if (!f) return result;
    if (fgets(text, sizeof text, f)) {
        char *p = strrchr(text, ')');
        if (p) {
            char *save = NULL, *word = strtok_r(p + 2, " ", &save);
            for (int field = 3; word; ++field, word = strtok_r(NULL, " ", &save)) {
                if (field != 22) continue;
                long hz = sysconf(_SC_CLK_TCK);
                uint64_t ticks = strtoull(word, NULL, 10);
                uint64_t boot = cryo_ls_clock(CLOCK_BOOTTIME);
                if (hz > 0) {
                    uint64_t start = ticks / hz * 1000000000ull + ticks % hz * 1000000000ull / hz;
                    if (boot >= start && now >= boot - start) result = now - (boot - start);
                }
                break;
            }
        }
    }
    fclose(f); return result;
}
void cryo_ls_init(void)
{
    const char *option = getenv("CRYO_LOADSTAT");
    if (option && !strcmp(option, "0")) return;
    cryo_ls_main_thread = pthread_self();
    /* Two thread-CPU syscalls per tiny read can perturb a load. Opt in for
     * phase attribution; whole-load wall/main CPU/off-CPU is always emitted. */
    const char *cpu_option = getenv("CRYO_LOADSTAT_CPU");
    cryo_ls_cpu_enabled = cpu_option && !strcmp(cpu_option, "1");
    const char *sites = getenv("CRYO_LOADSTAT_SITES");
    cryo_ls_sites_enabled = sites && !strcmp(sites, "1");
    main_clock_ok = pthread_getcpuclockid(cryo_ls_main_thread, &main_clock) == 0;
    sample(&boot_start);
    boot_start.wall = process_start(boot_start.wall);
    boot_start.proc = boot_start.main = 0; /* CPU since process/thread birth. */
    boot_active = 1;
    __atomic_store_n(&cryo_ls_enabled, 1, __ATOMIC_RELAXED);
}
static void begin_load(int from_area, int low)
{
    if (active) emit("load", &load_start, 1);
    sample(&load_start);
    site_boundary("load", sequence + 1, 0);
    ++sequence; active = 1; armed = low; area_seen = area_touched = from_area;
    memset(&ready_input, 0, sizeof ready_input); gameplay_confirmed = 0;
    memcpy(active_map, map, sizeof map);
}
void cryo_ls_observe(int loaded, int initialized, int menu, int pointer)
{
    if (!__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED)) return;
    pthread_mutex_lock(&state_lock);
    int ready = loaded == 1 && initialized == 1 && menu == 0 && pointer != 1;
    int low = loaded == 0 || initialized == 0;
    int first_menu = menu == 1 || (pointer == 1 && !ready);
    int phase = first_menu ? 0 : loaded == 0 ? 1 : initialized == 0 ? 2 : ready ? 3 : 0;
    if (boot_active && first_menu) { emit("boot", &boot_start, 0); boot_active = 0; }
    /* Poll low flags independently of input-mode changes. A loaded=0 edge
     * after initializing is a restart; loaded=0 -> initializing is one load. */
    if (!boot_active && low && menu != 1 && pointer != 1 && phase != previous) {
        if (!active || (phase == 1 && previous == 2)) begin_load(0, 1);
    }
    if (active && low) armed = 1;
    if (!ready) {
        memset(&ready_input, 0, sizeof ready_input); gameplay_confirmed = 0;
    }
    previous = phase;
    pthread_mutex_unlock(&state_lock);
}
void cryo_ls_context(char map_out[64], int *phase_out, int *loading_out)
{
    pthread_mutex_lock(&state_lock);
    memcpy(map_out, map, sizeof map);
    if (phase_out) *phase_out = previous;
    if (loading_out) *loading_out = active;
    pthread_mutex_unlock(&state_lock);
}
unsigned cryo_ls_sequence(void)
{
    pthread_mutex_lock(&state_lock);
    unsigned value = sequence;
    pthread_mutex_unlock(&state_lock);
    return value;
}
unsigned cryo_ls_completed_sequence(void)
{
    pthread_mutex_lock(&state_lock);
    unsigned value = completed_sequence;
    pthread_mutex_unlock(&state_lock);
    return value;
}
int cryo_ls_load_map(char map_out[64])
{
    pthread_mutex_lock(&state_lock);
    int value = active && area_touched;
    memcpy(map_out, map, sizeof map);
    pthread_mutex_unlock(&state_lock);
    return value;
}
int cryo_ls_loading_screen(void)
{
    pthread_mutex_lock(&state_lock);
    int value = active && (previous == 1 || previous == 2);
    pthread_mutex_unlock(&state_lock);
    return value;
}
int cryo_ls_active(void)
{
    pthread_mutex_lock(&state_lock);
    int value = active;
    pthread_mutex_unlock(&state_lock);
    return value;
}
int cryo_ls_menu_active(void)
{
    pthread_mutex_lock(&state_lock);
    int value = previous == 0;
    pthread_mutex_unlock(&state_lock);
    return value;
}
void cryo_ls_input(int loaded, int initialized, int menu, int pointer)
{
    if (!__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED)) return;
    pthread_mutex_lock(&state_lock);
    if (active) {
        cryo_input_signals s = {loaded, initialized, menu, pointer, -1};
        cryo_input_step(&ready_input, cryo_ls_clock(CLOCK_MONOTONIC)/1000000u, s);
        gameplay_confirmed = ready_input.mode == 2 && !ready_input.pending;
    }
    pthread_mutex_unlock(&state_lock);
}
void cryo_ls_present(int loaded, int initialized, int menu, int pointer)
{
    if (!__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED)) return;
    int done = 0;
    pthread_mutex_lock(&state_lock);
    if (active && armed && gameplay_confirmed && loaded == 1 && initialized == 1 && menu == 0 && pointer != 1) {
        emit("load", &load_start, 0);
        completed_sequence = sequence;
        active = 0;
        done = 1;
    }
    pthread_mutex_unlock(&state_lock);
    if (done) void_heap_load_end();
    if (done && cryo_asset_load_end) cryo_asset_load_end();
}
int cryo_ls_audio_path(const char *path)
{
    return path && (strcasestr(path, "_audio") || strcasestr(path, ".fsb") || strcasestr(path, ".fev"));
}
int cryo_ls_path(const char *path)
{
    if (!__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED) || !path) return 0;
    char normalized[1024]; size_t n = strnlen(path, sizeof normalized);
    if (n >= sizeof normalized) return 0;
    for (size_t i = 0; i <= n; ++i) normalized[i] = path[i] == '\\' ? '/' : (char)tolower((unsigned char)path[i]);
    const char *area = strstr(normalized, "/areas/");
    const char *name = area ? area + 7 : !strncmp(normalized, "areas/", 6) ? normalized + 6 : NULL;
    if (!name) return 0;
    const char *slash = strchr(name, '/');
    if (!slash || slash == name || slash - name >= (ptrdiff_t)sizeof map) return 0;
    char next[64] = {0};
    for (size_t i = 0; i < (size_t)(slash - name); ++i) {
        if (!isalnum((unsigned char)name[i]) && name[i] != '_' && name[i] != '-') return 0;
        next[i] = name[i];
    }
    pthread_mutex_lock(&state_lock);
    int collection = !strcmp(slash, "/sectors/collection.dat");
    if (collection && active && !area_seen) {
        memcpy(active_map, next, sizeof next); area_seen = 1;
    } else if (collection) {
        /* Preserve the previous load's name when logging an abort. */
        memcpy(map, next, sizeof map);
        begin_load(1, previous == 1 || previous == 2);
    }
    memcpy(map, next, sizeof map);
    if (active) area_touched = 1;
    pthread_mutex_unlock(&state_lock);
    return collection;
}
