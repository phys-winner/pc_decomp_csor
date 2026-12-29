/* Completion counters: nested phases overlap; never add their times together.
 * One cached enabled branch at entry, two monotonic samples and relaxed adds.
 * CRYO_LOADSTAT_CPU=1 additionally samples the main thread CPU at phase seams.
 * A scope crossing a snapshot is charged in full to its completion interval.
 * State/boundary calls are serialized separately; counters never take a lock. */
#ifndef CRYO_LOADSTAT_H
#define CRYO_LOADSTAT_H
#include <stdint.h>
#include <time.h>
#include <pthread.h>

enum { CLS_OPEN, CLS_READ, CLS_BC, CLS_UPLOAD, CLS_FX, CLS_PIPE,
       CLS_INFLATE, CLS_FMOD, CLS_WAIT, CLS_WRITE, CLS_COOK, CLS_READ_SYSCALL, CLS_READFILE, CLS_COUNT };
typedef struct { uint64_t calls, ns, bytes, fallbacks, main_ns, main_cpu_ns; } cryo_ls_counter;
extern cryo_ls_counter cryo_ls_counters[CLS_COUNT];
extern int cryo_ls_enabled;
extern int cryo_ls_cpu_enabled;
extern pthread_t cryo_ls_main_thread;
/* Optional main-only site attribution, enabled at launch by
 * CRYO_LOADSTAT_SITES=1. Nested scopes report both inclusive and exclusive
 * times; exclusive off-CPU can be summed (completion-boundary caveat above).
 * Caller 0 inherits the enclosing API's return address. */
typedef struct cryo_ls_site_scope {
    uint64_t start, cpu, child_ns, child_cpu;
    uint32_t caller, timeout;
    int function;
    const char *primitive;
    struct cryo_ls_site_scope *parent;
} cryo_ls_site_scope;
extern int cryo_ls_sites_enabled;
void cryo_ls_site_begin(cryo_ls_site_scope *, const char *, uint32_t, uint32_t);
void cryo_ls_site_finish(cryo_ls_site_scope *);
uint32_t cryo_ls_site_caller(void);
static inline void cryo_ls_site_cleanup(cryo_ls_site_scope *s)
{
    if (__builtin_expect(s->start != 0, 0)) cryo_ls_site_finish(s);
}
#define CRYO_LS_SITE(P, C, T) \
    cryo_ls_site_scope ls_site __attribute__((cleanup(cryo_ls_site_cleanup))) = {0}; \
    if (__builtin_expect(cryo_ls_sites_enabled, 0)) cryo_ls_site_begin(&ls_site, P, C, T)
/* Attempts count even failed/EINTR calls; no clock or bytes on this event. */
static inline void cryo_ls_read_syscall(void) {
    if (__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED))
        __atomic_fetch_add(&cryo_ls_counters[CLS_READ_SYSCALL].calls, 1, __ATOMIC_RELAXED);
}
static inline void cryo_ls_readfile(void) {
    if (__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED))
        __atomic_fetch_add(&cryo_ls_counters[CLS_READFILE].calls, 1, __ATOMIC_RELAXED);
}
/* ReadFile calls answered from memory: counted, not timed. */
static inline void cryo_ls_read_hits(uint64_t calls, uint64_t bytes) {
    if (!__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED)) return;
    __atomic_fetch_add(&cryo_ls_counters[CLS_READFILE].calls, calls, __ATOMIC_RELAXED);
    __atomic_fetch_add(&cryo_ls_counters[CLS_READ].calls, calls, __ATOMIC_RELAXED);
    __atomic_fetch_add(&cryo_ls_counters[CLS_READ].bytes, bytes, __ATOMIC_RELAXED);
}
#ifndef CRYO_LS_CLOCK
#define CRYO_LS_CLOCK clock_gettime
#endif
static inline uint64_t cryo_ls_clock(clockid_t id)
{
    struct timespec t;
    return CRYO_LS_CLOCK(id, &t) ? 0 : (uint64_t)t.tv_sec * 1000000000u + t.tv_nsec;
}
typedef struct { uint64_t start, bytes, fallbacks; int phase; uint64_t cpu; int main, cpu_enabled; } cryo_ls_scope;
static inline cryo_ls_scope cryo_ls_begin(int phase, uint64_t bytes)
{
    cryo_ls_scope s = {0, bytes, 0, phase, 0, 0, 0};
    if (__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED)) {
        s.start = cryo_ls_clock(CLOCK_MONOTONIC);
        s.main = pthread_equal(pthread_self(), cryo_ls_main_thread);
        s.cpu_enabled = cryo_ls_cpu_enabled && s.main;
        if (s.cpu_enabled) s.cpu = cryo_ls_clock(CLOCK_THREAD_CPUTIME_ID);
    }
    return s;
}
static inline void cryo_ls_finish(cryo_ls_scope *s)
{
    if (!s->start) return;
    uint64_t end = cryo_ls_clock(CLOCK_MONOTONIC);
    cryo_ls_counter *c = &cryo_ls_counters[s->phase];
    __atomic_fetch_add(&c->calls, 1, __ATOMIC_RELAXED);
    __atomic_fetch_add(&c->ns, end >= s->start ? end - s->start : 0, __ATOMIC_RELAXED);
    __atomic_fetch_add(&c->bytes, s->bytes, __ATOMIC_RELAXED);
    __atomic_fetch_add(&c->fallbacks, s->fallbacks, __ATOMIC_RELAXED);
    if (s->main) __atomic_fetch_add(&c->main_ns, end >= s->start ? end - s->start : 0, __ATOMIC_RELAXED);
    if (s->cpu_enabled) {
        uint64_t cpu = cryo_ls_clock(CLOCK_THREAD_CPUTIME_ID);
        __atomic_fetch_add(&c->main_cpu_ns, cpu >= s->cpu ? cpu - s->cpu : 0, __ATOMIC_RELAXED);
    }
}
#define CRYO_LS_SCOPE(P, B) cryo_ls_scope loadstat __attribute__((cleanup(cryo_ls_finish))) = cryo_ls_begin(P, B)
#define CRYO_LS_CALL(P, EXPR) ({ CRYO_LS_SCOPE(P, 0); (EXPR); })

/* Init runs on the actual guest entry pthread, after Android perf-flags.env.
 * It registers that pthread's CPU clock explicitly (never the sampling thread).
 * Observe/path may run on any guest thread; they only consume host copies. */
void cryo_ls_init(void);
void cryo_ls_observe(int loaded, int initialized, int menu, int pointer);
/* Only real input pumps advance readiness; backedges cannot finish a load.
 * Present completes it after input confirms gameplay, independently of auto UI. */
void cryo_ls_input(int loaded, int initialized, int menu, int pointer);
void cryo_ls_present(int loaded, int initialized, int menu, int pointer);
void void_cryo_loadstat_present(void);
int cryo_ls_path(const char *path);
/* The loading screen of a level is up (a load has begun and the level is not playable yet). */
int cryo_ls_loading_screen(void);
/* 1 and the level's name (lower case) once the running load has touched a file of that level. */
int cryo_ls_load_map(char map[64]);
void cryo_ls_context(char map[64], int *phase, int *loading);
unsigned cryo_ls_sequence(void);
unsigned cryo_ls_completed_sequence(void);
int cryo_ls_active(void);
int cryo_ls_menu_active(void);
void void_cryo_loadstat_poll(int force);
int cryo_ls_audio_path(const char *path);
#endif
