/* GL/EGL command queue. The guest thread records; "GLThread" owns the context and calls the driver.
 * This file includes the GL headers and not r10_glq.h, so
 * gl* / egl* here are the real entry points (the macros exist only for r10_gles.c). */
#define _GNU_SOURCE
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <GLES2/gl2ext.h>
#include <stdatomic.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
extern void void_guest_companion_affinity(void) __attribute__((weak));   /* threads.c */
#include <stdint.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "cryo_loadstat.h"

extern void void_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define R10_LOG(...) void_log("[r10] " __VA_ARGS__)

int glq_active;
/* Who is asking: the thread pointer, not a __thread flag. In a library loaded with dlopen every __thread access calls the
 * linker's resolver, and there are three of them in each of 10000 calls per frame. */
void *_Atomic glq_gl_tp;
#include "r10_thread_id.h"
#define glq_on_gl_thread (atomic_load_explicit(&glq_gl_tp, memory_order_relaxed) == glq_tp())

typedef void (*glq_rp)(void *);
typedef void (*glq_BufferStorage_fn)(GLenum target, GLsizeiptr size, const void *data, GLbitfield flags);
typedef void (*glq_GetQueryui64_fn)(GLuint id, GLenum pname, GLuint64 *params);
typedef void (*glq_QueryCounter_fn)(GLuint id, GLenum target);
typedef void (*glq_gldebug_proc)(GLenum source, GLenum type, GLuint id, GLenum severity,
                                 GLsizei length, const GLchar *message, const void *userParam);
typedef void (*glq_gldebug_setter)(glq_gldebug_proc proc, const void *user);

enum { GLQ_CHUNK_BYTES = 256 * 1024, GLQ_OWN_LIMIT = 64 * 1024, GLQ_HELD_MAX = 6, GLQ_SPARE = 16, GLQ_SYNC_SLOTS = 48, GLQ_QTAB = 128 };
enum { H_INLINE = 0, H_OWN = 1, H_SYNC = 2, H_NAMED = 4 };

/* 16 bytes: a frame has 10000 commands, and both threads read or write all of it. What only some commands need lies in front of the
 * payload: the name (checked runs, H_NAMED), the block of an owned payload, the arguments of a synchronous call. */
typedef struct glq_hdr {
    _Alignas(8) glq_rp rp;
    uint32_t bytes;     /* all of the command behind the header, a multiple of 8 */
    uint32_t kind;
} glq_hdr;

typedef struct glq_chunk {
    struct glq_chunk *next;
    uint32_t used;
    uint32_t ncmd;
    uint64_t last_seq;
    uint8_t data[GLQ_CHUNK_BYTES];
} glq_chunk;

typedef struct glq_proxy {
    uint64_t seq;
    _Atomic uintptr_t esync;
} glq_proxy;

#ifndef EGL_SYNC_FENCE_KHR
#define EGL_SYNC_FENCE_KHR 0x30F9
#define EGL_SYNC_FLUSH_COMMANDS_BIT_KHR 0x0001
#define EGL_TIMEOUT_EXPIRED_KHR 0x30F5
#define EGL_CONDITION_SATISFIED_KHR 0x30F6
#endif

typedef EGLSyncKHR (*glq_pfn_create_sync)(EGLDisplay, EGLenum, const EGLint *);
typedef EGLint (*glq_pfn_client_wait)(EGLDisplay, EGLSyncKHR, EGLint, EGLTimeKHR);
typedef EGLBoolean (*glq_pfn_destroy_sync)(EGLDisplay, EGLSyncKHR);

static pthread_mutex_t glq_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t glq_cv;
static pthread_t glq_thread;
static _Atomic int glq_tid;
static int glq_started, glq_stopping, glq_check, glq_frames = 1, glq_ctx_ready, glq_have_fence;
static int glq_cv_ready;
/* These predicates are protected by glq_mu; broadcasts are only needed while a waiter exists. */
static unsigned glq_producer_waiters;
static int glq_gl_waiting;
static int glq_wake_owed;   /* a batch submitted work: wake the GL thread once the batch has unlocked */
static void *_Atomic glq_batch_owner;       /* thread pointer of the thread in a batch; written with glq_mu held */
static unsigned glq_batch_n;                /* its depth */
#define glq_batch_depth (atomic_load_explicit(&glq_batch_owner, memory_order_relaxed) == glq_tp() ? glq_batch_n : 0u)
static void glq_batch_set(unsigned depth)   /* glq_mu held */
{
    glq_batch_n = depth;
    atomic_store_explicit(&glq_batch_owner, depth ? glq_tp() : NULL, memory_order_relaxed);
}
static int glq_batch_enabled = 1;
static glq_chunk *glq_head, *glq_tail, *glq_free, *glq_cur;
static int glq_free_n;
static uint64_t glq_seq_gen;
static _Atomic uint64_t glq_done_seq;
static _Atomic uint64_t glq_busy_ns;
static _Atomic uint64_t glq_swaps_done;
static uint64_t glq_swap_seq;
static uint32_t glq_since_submit;
static uint64_t glq_last_submit_ns;
static uint64_t glq_stat_cmds, glq_stat_bytes, glq_stat_syncs, glq_stat_sync_ns, glq_stat_frame_ns;
static uint64_t glq_log_cmds, glq_log_bytes, glq_log_syncs, glq_log_sync_ns, glq_log_frame_ns, glq_log_busy, glq_log_wall;
static uint32_t glq_log_frames;
static struct { const char *name; uint32_t n; } glq_syncs[GLQ_SYNC_SLOTS];

EGLBoolean glq_egl_make_current_direct(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx)
{
    return eglMakeCurrent(dpy, draw, read, ctx);
}
EGLBoolean glq_egl_destroy_surface_direct(EGLDisplay dpy, EGLSurface surface)
{
    return eglDestroySurface(dpy, surface);
}
EGLBoolean glq_egl_destroy_context_direct(EGLDisplay dpy, EGLContext ctx)
{
    return eglDestroyContext(dpy, ctx);
}

static EGLDisplay glq_dpy;
static glq_pfn_create_sync glq_create_sync;
static glq_pfn_client_wait glq_client_wait;
static glq_pfn_destroy_sync glq_destroy_sync;

static glq_BufferStorage_fn glq_real_bs;
static glq_GetQueryui64_fn glq_real_u64;
static glq_QueryCounter_fn glq_real_counter;

/* Occlusion results.  The recording side owns id and want (sequence of the last recorded glBeginQuery), the GL
 * thread owns seq, live, ended and publishes result, then done.  A result counts only while done == want: the
 * game reuses a query object for another object every frame, and one pending flag shared by both sides let the
 * glEndQuery of an earlier query publish the previous result of a query whose glBeginQuery was still queued
 * (found by reading; not the cause of owner item 0). */
static struct {
    _Atomic GLuint id;
    _Atomic uint32_t want;
    _Atomic uint32_t done;
    _Atomic GLuint result;
    GLuint live;      /* GL thread: the query object of seq */
    uint32_t seq;     /* GL thread: sequence of the last replayed glBeginQuery */
    int ended;        /* GL thread: ended, result not read yet */
} glq_qtab[GLQ_QTAB];
static int glq_q_open = -1;             /* GL thread: slot of the occlusion query now open */
static _Atomic uint32_t glq_q_seq;
static int glq_occ_pending;
static _Atomic int glq_q_overflow;

static int glq_unpack_align = 4;
static int glq_unpack_row;

static const char *glq_last_name;
static int glq_err_hits;

static uint64_t glq_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static uint32_t glq_align8(uint32_t n) { return (n + 7u) & ~7u; }

static void glq_tally(const char *name)
{
    glq_stat_syncs++;
    for (int i = 0; i < GLQ_SYNC_SLOTS; ++i) {
        if (glq_syncs[i].name == name) { glq_syncs[i].n++; return; }
        if (!glq_syncs[i].name) { glq_syncs[i].name = name; glq_syncs[i].n = 1; return; }
    }
    glq_syncs[GLQ_SYNC_SLOTS - 1].n++;
}

static void glq_hold_release_locked(void);
static void glq_batch_unlock(void)
{
    int wake = glq_wake_owed;
    glq_wake_owed = 0;
    pthread_mutex_unlock(&glq_mu);
    if (wake) pthread_cond_broadcast(&glq_cv);
}

unsigned glq_batch_pause(void)
{
    unsigned depth = glq_batch_depth;
    if (depth) {
        glq_batch_set(0);
        glq_batch_unlock();
    }
    return depth;
}

void glq_batch_resume(unsigned depth)
{
    if (depth) {
        pthread_mutex_lock(&glq_mu);
        glq_batch_set(depth);
    }
}

/* Held commands: chunks from glq_hold_begin on wait here, so their payloads can still be rewritten. */
static int glq_held, glq_held_n;
static glq_chunk *glq_held_head, *glq_held_tail;

static void glq_submit_locked(void)
{
    if (!glq_cur || glq_cur->used == 0) return;
    glq_cur->next = NULL;
    if (glq_held) {
        if (glq_held_tail) glq_held_tail->next = glq_cur;
        else glq_held_head = glq_cur;
        glq_held_tail = glq_cur;
        glq_cur = NULL;
        glq_since_submit = 0;
        glq_last_submit_ns = glq_now();
        if (++glq_held_n >= GLQ_HELD_MAX) glq_hold_release_locked();
        return;
    }
    if (glq_tail) glq_tail->next = glq_cur;
    else glq_head = glq_cur;
    glq_tail = glq_cur;
    glq_cur = NULL;
    glq_since_submit = 0;
    glq_last_submit_ns = glq_now();
    /* Producers wait on the same condition, so a signal could wake the wrong thread: broadcast. Inside a batch the
     * GL thread would only wake into the held mutex, so glq_batch_unlock does it. */
    if (glq_gl_waiting) {
        if (glq_batch_depth) glq_wake_owed = 1;
        else pthread_cond_broadcast(&glq_cv);
    }
}

/* mu held. Everything held goes to the GL thread as it is; the open chunk follows with the next submit. */
static void glq_hold_release_locked(void)
{
    if (!glq_held) return;
    glq_held = 0;
    if (glq_held_head) {
        if (glq_tail) glq_tail->next = glq_held_head;
        else glq_head = glq_held_head;
        glq_tail = glq_held_tail;
        glq_held_head = glq_held_tail = NULL;
        if (glq_gl_waiting) {
            if (glq_batch_depth) glq_wake_owed = 1;
            else pthread_cond_broadcast(&glq_cv);
        }
    }
    glq_held_n = 0;
}

static glq_chunk *glq_new_chunk(void)
{
    glq_chunk *c = glq_free;
    if (c) { glq_free = c->next; --glq_free_n; c->next = NULL; c->used = 0; c->ncmd = 0; c->last_seq = 0; return c; }
    c = (glq_chunk *)malloc(sizeof *c);         /* only the head is set: every command writes its own bytes */
    if (!c) { R10_LOG("GLQ: chunk allocation failed"); return NULL; }
    c->next = NULL; c->used = 0; c->ncmd = 0; c->last_seq = 0;
    return c;
}

/* mu held. Returns the command sequence. src may be NULL when n is 0. SYNC stores args in ext (not copied, not freed). */
static uint64_t glq_enqueue_locked(glq_rp rp, const char *name, const void *src, uint32_t n, void *sync_args, const void *blob, uint32_t nb, void **owned_payload)
{
    uint32_t payload = sync_args ? 0 : n + nb;
    int own = !sync_args && payload > GLQ_OWN_LIMIT;
    uint32_t named = glq_check ? 8u : 0u;
    uint32_t inline_n = named + ((own || sync_args) ? 8u : glq_align8(payload));
    uint32_t need = (uint32_t)sizeof(glq_hdr) + inline_n;
    if (!glq_cur || glq_cur->used + need > GLQ_CHUNK_BYTES) glq_submit_locked();
    if (!glq_cur) glq_cur = glq_new_chunk();
    if (!glq_cur || glq_cur->used + need > GLQ_CHUNK_BYTES) return 0;
    uint8_t *block = NULL;
    if (own) {
        if (owned_payload && *owned_payload) {
            block = (uint8_t *)*owned_payload;
            *owned_payload = NULL;
        } else {
            block = (uint8_t *)malloc(payload ? payload : 1);
            if (!block) { R10_LOG("GLQ: payload allocation failed (%u)", payload); return 0; }
            if (n && src) memcpy(block, src, n);
            if (nb && blob) memcpy(block + n, blob, nb);
        }
    }
    glq_hdr *h = (glq_hdr *)(glq_cur->data + glq_cur->used);
    uint64_t seq = ++glq_seq_gen;
    h->rp = rp;
    h->bytes = inline_n;
    h->kind = (sync_args ? H_SYNC : own ? H_OWN : H_INLINE) | (named ? H_NAMED : 0);
    uint8_t *dst = (uint8_t *)(h + 1);
    if (named) { memcpy(dst, &name, sizeof name); dst += 8; }
    if (sync_args) memcpy(dst, &sync_args, sizeof sync_args);
    else if (own) memcpy(dst, &block, sizeof block);
    else if (payload) {
        if (n && src) memcpy(dst, src, n);
        if (nb && blob) memcpy(dst + n, blob, nb);
    }
    glq_cur->used += need;
    glq_cur->ncmd++;
    glq_cur->last_seq = seq;
    glq_stat_cmds++;
    glq_stat_bytes += payload;
    glq_since_submit++;
    int kick = glq_since_submit >= 512;
    if (!kick && (glq_since_submit % 32u) == 0) {
        uint64_t now = glq_now();
        if (glq_last_submit_ns && now - glq_last_submit_ns > 1000000ull) kick = 1;
    }
    if (kick) glq_submit_locked();
    return seq;
}

static int glq_slow;      /* a checked run (glq_check or glq_syncall): no short cut in glq_enqueue */
static int glq_syncall;   /* CRYO_GLES_THREAD_SYNCALL=1: every queued call waits for its replay (bisect aid) */
static int glq_noqtab;    /* CRYO_GLES_THREAD_QUERY=0: occlusion results by sync, not the result table */
static void glq_wait(uint64_t seq);

static __attribute__((noinline)) void glq_enqueue_slow(glq_rp rp, const char *name, const void *src, uint32_t n)
{
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    uint64_t seq = glq_enqueue_locked(rp, name, src, n, NULL, NULL, 0, NULL);
    if (glq_syncall) glq_submit_locked();
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
    if (glq_syncall) glq_wait(seq);
}

/* The same as glq_enqueue_locked for the usual case: inside a draw's batch, room in the open chunk, small arguments of a size known
 * here, not the 32nd command (that one looks at the clock). */
static inline __attribute__((always_inline)) void glq_enqueue(glq_rp rp, const char *name, const void *src, uint32_t n)
{
    glq_chunk *c;
    const uint32_t need = (uint32_t)sizeof(glq_hdr) + glq_align8(n);
    if (__builtin_expect(n <= 64 && glq_batch_depth && (c = glq_cur) != NULL && c->used + need <= GLQ_CHUNK_BYTES && !glq_slow &&
                         ((glq_since_submit + 1) & 31u) != 0, 1)) {
        glq_hdr *h = (glq_hdr *)(c->data + c->used);
        h->rp = rp;
        h->bytes = need - (uint32_t)sizeof(glq_hdr);
        h->kind = H_INLINE;
        memcpy(h + 1, src, n);
        c->used += need;
        c->ncmd++;
        c->last_seq = ++glq_seq_gen;
        glq_stat_cmds++;
        glq_stat_bytes += n;
        glq_since_submit++;
        return;
    }
    glq_enqueue_slow(rp, name, src, n);
}

static void glq_enqueue2(glq_rp rp, const char *name, const void *a, uint32_t na, const void *blob, uint32_t nb)
{
    /* Copy large uploads before locking; do not extend a draw's batch critical section. */
    unsigned paused = na + (uint64_t)nb > GLQ_OWN_LIMIT ? glq_batch_pause() : 0;
    uint64_t payload = (uint64_t)na + nb;
    void *owned = NULL;
    if (payload > GLQ_OWN_LIMIT) {
        owned = malloc((size_t)payload);
        if (!owned) {
            R10_LOG("GLQ: payload allocation failed (%u)", (uint32_t)payload);
            if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
            if (glq_syncall) glq_submit_locked();
            if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
            glq_batch_resume(paused);
            return;
        }
        if (na && a) memcpy(owned, a, na);
        if (nb && blob) memcpy((char *)owned + na, blob, nb);
    }
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    uint64_t seq = glq_enqueue_locked(rp, name, a, na, NULL, blob, nb, &owned);
    if (owned) free(owned);
    if (glq_syncall) glq_submit_locked();
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
    glq_batch_resume(paused);
    if (glq_syncall) glq_wait(seq);
}

static void glq_submit(void)
{
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    glq_submit_locked();
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
}

static void glq_wait(uint64_t seq)
{
    if (!seq) return;
    CRYO_LS_SITE("glq.wait", 0, 0xFFFFFFFFu);
    uint64_t t0 = glq_now();
    unsigned paused = glq_batch_pause();
    pthread_mutex_lock(&glq_mu);
    glq_hold_release_locked();
    ++glq_producer_waiters;
    while (atomic_load_explicit(&glq_done_seq, memory_order_acquire) < seq && !glq_stopping)
        pthread_cond_wait(&glq_cv, &glq_mu);
    --glq_producer_waiters;
    pthread_mutex_unlock(&glq_mu);
    uint64_t dt = glq_now() - t0;
    pthread_mutex_lock(&glq_mu);
    glq_stat_sync_ns += dt;
    pthread_mutex_unlock(&glq_mu);
    glq_batch_resume(paused);
}

static void glq_sync_run(glq_rp rp, void *args, const char *name)
{
    CRYO_LS_SITE(name, 0, 0xFFFFFFFFu);
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    glq_hold_release_locked();
    uint64_t seq = glq_enqueue_locked(rp, name, NULL, 0, args, NULL, 0, NULL);
    glq_submit_locked();
    glq_tally(name);
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
    glq_wait(seq);
}

static void glq_rp_closure(void *p)
{
    struct { void (*fn)(void *); void *arg; } *a = p;
    a->fn(a->arg);
}

void glq_run_sync(void (*fn)(void *), void *arg)
{
    if (!glq_active || glq_on_gl_thread) { fn(arg); return; }
    struct { void (*fn)(void *); void *arg; } a = { fn, arg };
    glq_sync_run(glq_rp_closure, &a, "closure");
}

/* Queued closure: `size` bytes of `arg` are copied; fn runs on the GL thread with a pointer to the copy. */
static void glq_rp_async(void *p)
{
    void (*fn)(void *);
    memcpy(&fn, p, sizeof fn);
    fn((char *)p + 8);
}
void glq_run_async(void (*fn)(void *), const void *arg, uint32_t size)
{
    if (!glq_active || glq_on_gl_thread) { fn((void *)arg); return; }
    uint8_t head[8] = { 0 };
    memcpy(head, &fn, sizeof fn);
    glq_enqueue2(glq_rp_async, "async", head, 8, arg, size);
}

/* r10_glq_divert.h */
static void glq_rp_divert(void *p);
static void glq_rp_divert_flush(void *p);
void glq_divert(int on) { if (glq_active && !glq_on_gl_thread) glq_enqueue(glq_rp_divert, "divert", &on, sizeof on); }
void glq_divert_flush(int marks) { if (glq_active && !glq_on_gl_thread) glq_enqueue(glq_rp_divert_flush, "divert flush", &marks, sizeof marks); }

/* Hold: commands recorded from here on are not run until glq_hold_end or glq_hold_break. Any wait for the GL
 * thread releases them first, unpatched, so a held command must be right as recorded. */
int glq_hold_begin(void)
{
    if (!glq_active || glq_on_gl_thread || glq_syncall) return 0;
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    int ok = !glq_held && !glq_stopping;
    if (ok) { glq_submit_locked(); glq_held = 1; glq_held_n = 0; }
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
    return ok;
}

int glq_hold_active(void)
{
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    int held = glq_held;
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
    return held;
}

/* Record fn(copy of arg). Returns the recorded copy while commands are held (valid until the hold ends), else NULL. */
void *glq_hold_cmd(void (*fn)(void *), const void *arg, uint32_t size, const char *name)
{
    if (!glq_active || glq_on_gl_thread) { fn((void *)arg); return NULL; }
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    void *at = NULL;
    if (glq_enqueue_locked(fn, name, arg, size, NULL, NULL, 0, NULL) && glq_held) {
        glq_chunk *c = glq_cur ? glq_cur : glq_held_tail;   /* the enqueue may have closed its chunk */
        at = c->data + c->used - glq_align8(size);
    }
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
    return at;
}

/* Run patch(arg) on the recorded commands and let them go. 0: they were already released, patch did not run. */
int glq_hold_end(void (*patch)(void *), void *arg)
{
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    int held = glq_held;
    if (held) { if (patch) patch(arg); glq_hold_release_locked(); }
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
    return held;
}

static void glq_recycle(glq_chunk *c)
{
    c->used = 0;
    c->ncmd = 0;
    c->next = NULL;
    if (glq_free_n < GLQ_SPARE) { c->next = glq_free; glq_free = c; ++glq_free_n; }
    else free(c);
}

static void glq_poll_queries(void)
{
    int pending = 0;
    for (int i = 0; i < GLQ_QTAB; ++i) {
        if (!glq_qtab[i].ended) continue;
        GLuint avail = 0;
        glGetQueryObjectuiv(glq_qtab[i].live, GL_QUERY_RESULT_AVAILABLE, &avail);
        if (!avail) { pending = 1; continue; }
        GLuint result = 0;
        glGetQueryObjectuiv(glq_qtab[i].live, GL_QUERY_RESULT, &result);
        atomic_store_explicit(&glq_qtab[i].result, result, memory_order_relaxed);
        atomic_store_explicit(&glq_qtab[i].done, glq_qtab[i].seq, memory_order_release);
        glq_qtab[i].ended = 0;
    }
    glq_occ_pending = pending;
}

/* Recording side: the slot of a query object, allocated on its first glBeginQuery; -1: table full. */
static int glq_q_slot(GLuint id, int create)
{
    for (int i = 0; i < GLQ_QTAB; ++i)
        if (atomic_load_explicit(&glq_qtab[i].id, memory_order_acquire) == id) return i;
    if (!create) return -1;
    for (int i = 0; i < GLQ_QTAB; ++i) {
        GLuint none = 0;
        if (atomic_compare_exchange_strong(&glq_qtab[i].id, &none, id)) return i;
    }
    atomic_store_explicit(&glq_q_overflow, 1, memory_order_release);
    return -1;
}

/* Recording side: the object is being deleted. */
static void glq_q_forget(GLuint id)
{
    int i = glq_q_slot(id, 0);
    if (i < 0) return;
    atomic_store_explicit(&glq_qtab[i].want, 0, memory_order_relaxed);
    atomic_store_explicit(&glq_qtab[i].id, 0, memory_order_release);
}

/* GL thread: glDeleteQueries was replayed, never poll these objects again. */
static void glq_q_drop(GLuint id)
{
    for (int i = 0; i < GLQ_QTAB; ++i)
        if (glq_qtab[i].live == id) { glq_qtab[i].live = 0; glq_qtab[i].ended = 0; }
}

static int glq_q_read(GLuint id, GLenum pname, GLuint *params)
{
    if (atomic_load_explicit(&glq_q_overflow, memory_order_acquire)) return 0;
    int i = glq_q_slot(id, 0);
    if (i < 0) return 0;   /* never begun: ask GL */
    uint32_t want = atomic_load_explicit(&glq_qtab[i].want, memory_order_relaxed);
    int ready = want && atomic_load_explicit(&glq_qtab[i].done, memory_order_acquire) == want;
    if (pname == GL_QUERY_RESULT_AVAILABLE) { *params = ready ? 1u : 0u; return 1; }
    if (!ready) return 0;
    *params = atomic_load_explicit(&glq_qtab[i].result, memory_order_relaxed);
    return 1;
}

static void glq_check_error(void)
{
    if (!glq_check || !glq_ctx_ready) return;
    GLenum e;
    while (glq_err_hits < 40 && (e = glGetError()) != GL_NO_ERROR) {
        ++glq_err_hits;
        R10_LOG("GLQ: GL error %04X after %s", e, glq_last_name ? glq_last_name : "?");
    }
}

#include "r10_glq_half.h"
#include "r10_passtime.h"
static void glq_capture_add(glq_rp rp, const void *arg, uint32_t n);

#include "r10_glq_divert.h"
static void glq_replay(glq_chunk *c)
{
    uint32_t at = 0;
    while (at + sizeof(glq_hdr) <= c->used) {
        glq_hdr *h = (glq_hdr *)(c->data + at);
        uint8_t *arg = (uint8_t *)(h + 1);
        const uint32_t kind = h->kind, step = (uint32_t)sizeof(glq_hdr) + h->bytes;
        if (__builtin_expect(kind == H_INLINE && !glq_div.on && !glq_half.capture, 1)) h->rp(arg);
        else {
            const uint32_t how = kind & 3u;
            uint32_t n = h->bytes;
            void *ext = NULL;
            if (kind & H_NAMED) { memcpy(&glq_last_name, arg, sizeof glq_last_name); arg += 8; n -= 8; }
            if (how != H_INLINE) { memcpy(&ext, arg, sizeof ext); n = 0; }
            if (!glq_div.on || !glq_div_take(h->rp, how, arg, n, ext)) {
                h->rp(how == H_INLINE ? (void *)arg : ext);
                if (glq_half.capture && how == H_INLINE) glq_capture_add(h->rp, arg, n);
                if (how == H_OWN) free(ext);
            }
        }
        at += step;
    }
    glq_poll_queries();
    glq_check_error();
    pthread_mutex_lock(&glq_mu);
    if (c->last_seq) atomic_store_explicit(&glq_done_seq, c->last_seq, memory_order_release);
    if (glq_producer_waiters) pthread_cond_broadcast(&glq_cv);
    glq_recycle(c);
    pthread_mutex_unlock(&glq_mu);
}

static void *glq_thread_main(void *unused)
{
    (void)unused;
    atomic_store_explicit(&glq_gl_tp, glq_tp(), memory_order_relaxed);
    atomic_store_explicit(&glq_tid, (int)syscall(SYS_gettid), memory_order_relaxed);
    pthread_setname_np(pthread_self(), "GLThread");
    if (void_guest_companion_affinity) void_guest_companion_affinity();
    for (;;) {
        pthread_mutex_lock(&glq_mu);
        while (!glq_head && !glq_stopping) {
            if (!glq_occ_pending) {
                glq_gl_waiting = 1;
                pthread_cond_wait(&glq_cv, &glq_mu);
                glq_gl_waiting = 0;
            } else {
                struct timespec ts;
                clock_gettime(CLOCK_MONOTONIC, &ts);
                ts.tv_nsec += 2000000L;
                if (ts.tv_nsec >= 1000000000L) { ts.tv_nsec -= 1000000000L; ++ts.tv_sec; }
                glq_gl_waiting = 1;
                pthread_cond_timedwait(&glq_cv, &glq_mu, &ts);
                glq_gl_waiting = 0;
                if (!glq_head && glq_occ_pending && glq_ctx_ready) {
                    pthread_mutex_unlock(&glq_mu);
                    uint64_t t0 = glq_now();
                    glq_poll_queries();
                    atomic_fetch_add_explicit(&glq_busy_ns, glq_now() - t0, memory_order_relaxed);
                    pthread_mutex_lock(&glq_mu);
                }
            }
        }
        glq_chunk *c = glq_head;
        if (c) {
            glq_head = c->next;
            if (!glq_head) glq_tail = NULL;
        }
        int stop_now = glq_stopping && !c;
        pthread_mutex_unlock(&glq_mu);
        if (c) {
            uint64_t t0 = glq_now();
            glq_replay(c);
            atomic_fetch_add_explicit(&glq_busy_ns, glq_now() - t0, memory_order_relaxed);
        }
        if (stop_now) break;
    }
    return NULL;
}

int r10_glq_cpu_clock(clockid_t *clock, int *tid)
{
    int id = atomic_load_explicit(&glq_tid, memory_order_relaxed);
    if (!glq_active || id <= 0) return 0;
    *clock = (clockid_t)((~(unsigned)id << 3) | 6u);   /* the kernel's per-thread CPU clock; a gone thread only fails to read */
    if (tid) *tid = id;
    return 1;
}

int glq_bounce_init(void)
{
    if (glq_on_gl_thread) return 0;
    if (glq_started) return glq_active;
    glq_started = 1;
    const char *gs = getenv("CRYO_GLES_GPUSTATS");
    if (gs && (gs[0] == '1' || gs[0] == '2') && !gs[1]) { R10_LOG("GPUSTATS: forcing GLQ off"); return 0; }
    const char *e = getenv("CRYO_GLES_THREAD");
    if (e && e[0] == '0' && e[1] == 0) return 0;   /* default ON; CRYO_GLES_THREAD=0 keeps GL on the guest thread */
    const char *f = getenv("CRYO_GLES_THREAD_FRAMES");
    if (f && f[0]) {
        int k = atoi(f);
        if (k < 0) k = 1;
        if (k > 3) k = 3;
        glq_frames = k;
    }
    const char *c = getenv("CRYO_GLES_THREAD_CHECK");
    glq_check = c && c[0] == '1' && c[1] == 0;
    const char *sa = getenv("CRYO_GLES_THREAD_SYNCALL");
    glq_syncall = sa && sa[0] == '1';
    const char *fa = getenv("CRYO_GLQ_FAST");
    glq_slow = glq_check || glq_syncall || (fa && fa[0] == '0');
    const char *ba = getenv("CRYO_GLQ_BATCH");
    glq_batch_enabled = !ba || ba[0] != '0' || ba[1] != 0;
    const char *qt = getenv("CRYO_GLES_THREAD_QUERY");
    glq_noqtab = qt && qt[0] == '0';
    pthread_condattr_t ca;
    pthread_condattr_init(&ca);
    pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
    pthread_cond_init(&glq_cv, &ca);
    pthread_condattr_destroy(&ca);
    glq_cv_ready = 1;
    glq_last_submit_ns = glq_now();
    glq_log_wall = glq_last_submit_ns;
    glq_active = 1;
    if (pthread_create(&glq_thread, NULL, glq_thread_main, NULL) != 0) {
        glq_active = 0;
        R10_LOG("GLQ: pthread_create failed; GL stays on the guest thread");
        return 0;
    }
    R10_LOG("GLQ: render thread on (frames %d, check %d, syncall %d, qtab %d)", glq_frames, glq_check, glq_syncall, !glq_noqtab);
    return 1;
}

void glq_batch_begin(void)
{
    if (!glq_active || glq_on_gl_thread || !glq_batch_enabled) return;
    unsigned depth = glq_batch_depth;
    if (!depth) pthread_mutex_lock(&glq_mu);
    glq_batch_set(depth + 1);
}

void glq_batch_end(void)
{
    unsigned depth = glq_batch_depth;
    if (!depth) return;
    glq_batch_set(depth - 1);
    if (depth == 1) glq_batch_unlock();
}

void glq_shutdown(void)
{
    if (!glq_active) return;
    pthread_mutex_lock(&glq_mu);
    glq_stopping = 1;
    glq_submit_locked();
    pthread_cond_broadcast(&glq_cv);
    pthread_mutex_unlock(&glq_mu);
    pthread_join(glq_thread, NULL);
    glq_active = 0;
}

void glq_load_fence_ext(EGLDisplay dpy)
{
    if (!glq_active) return;
    glq_dpy = dpy;
    glq_ctx_ready = 1;
    glq_create_sync = (glq_pfn_create_sync)eglGetProcAddress("eglCreateSyncKHR");
    glq_client_wait = (glq_pfn_client_wait)eglGetProcAddress("eglClientWaitSyncKHR");
    glq_destroy_sync = (glq_pfn_destroy_sync)eglGetProcAddress("eglDestroySyncKHR");
    glq_have_fence = glq_create_sync && glq_client_wait && glq_destroy_sync;
    if (!glq_have_fence) R10_LOG("GLQ: no EGL_KHR_fence_sync; fences stay synchronous");
}

#define R10_GLQ_IMPLEMENTATION
#include "r10_glq_gen.h"

/* Preserve the GL calls and their order. A unit change plus its texture and
 * optional sampler share one queue entry, also during capture and replay.
 * The checked/synchronous modes keep a separate record per entry point. */
typedef struct {
    GLuint unit, tex, sampler;
    GLenum target;
    int activate, set_sampler;
} glq_texture;

static void glq_rp_texture(void *p)
{
    const glq_texture *a = p;
    if (a->activate) glActiveTexture(GL_TEXTURE0 + a->unit);
    glBindTexture(a->target, a->tex);
    if (a->set_sampler) glBindSampler(a->unit, a->sampler);
}

void glq_bind_texture(GLuint unit, GLenum target, GLuint tex, GLuint sampler, int activate, int set_sampler)
{
    if (glq_slow) {
        if (activate) glq_glActiveTexture(GL_TEXTURE0 + unit);
        glq_glBindTexture(target, tex);
        if (set_sampler) glq_glBindSampler(unit, sampler);
        return;
    }
    glq_texture a = { unit, tex, sampler, target, activate, set_sampler };
    if (!glq_active || glq_on_gl_thread) { glq_rp_texture(&a); return; }
    glq_enqueue(glq_rp_texture, "texture", &a, sizeof a);
}

#include "r10_glq_capture.h"

/* ------------------------------------------------------------------ surfaces, swap */
static struct { EGLSurface s; EGLint w, h; int hw, hh; } glq_surf[4];

static void glq_surf_invalidate(void)
{
    for (int i = 0; i < 4; ++i) glq_surf[i].hw = glq_surf[i].hh = 0;
}

static void glq_log_window(void)
{
    unsigned paused = glq_batch_pause();
    uint64_t cmds, bytes, syncs, sync_ns, frame_ns, busy;
    struct { const char *name; uint32_t n; } top[4];
    memset(top, 0, sizeof top);
    pthread_mutex_lock(&glq_mu);
    cmds = glq_stat_cmds - glq_log_cmds; glq_log_cmds = glq_stat_cmds;
    bytes = glq_stat_bytes - glq_log_bytes; glq_log_bytes = glq_stat_bytes;
    syncs = glq_stat_syncs - glq_log_syncs; glq_log_syncs = glq_stat_syncs;
    sync_ns = glq_stat_sync_ns - glq_log_sync_ns; glq_log_sync_ns = glq_stat_sync_ns;
    frame_ns = glq_stat_frame_ns - glq_log_frame_ns; glq_log_frame_ns = glq_stat_frame_ns;
    for (int i = 0; i < GLQ_SYNC_SLOTS; ++i) {
        if (!glq_syncs[i].name || !glq_syncs[i].n) continue;
        for (int k = 0; k < 4; ++k) {
            if (glq_syncs[i].n > top[k].n) {
                for (int j = 3; j > k; --j) top[j] = top[j - 1];
                top[k].name = glq_syncs[i].name;
                top[k].n = glq_syncs[i].n;
                break;
            }
        }
        glq_syncs[i].n = 0;
    }
    pthread_mutex_unlock(&glq_mu);
    uint64_t now = glq_now();
    busy = atomic_load_explicit(&glq_busy_ns, memory_order_relaxed);
    uint64_t dbusy = busy - glq_log_busy; glq_log_busy = busy;
    uint64_t wall = now - glq_log_wall; glq_log_wall = now;
    unsigned pct = wall ? (unsigned)((dbusy * 100ull) / wall) : 0;
    char tops[160] = "-";
    if (top[0].name) {
        int u = 0;
        tops[0] = 0;
        for (int k = 0; k < 4 && top[k].name; ++k) {
            int w = snprintf(tops + u, sizeof tops - (size_t)u, "%s%s:%u", k ? "," : "", top[k].name, top[k].n);
            if (w < 0 || u + w >= (int)sizeof tops) break;
            u += w;
        }
    }
    uint32_t frames = 300;
    R10_LOG("GLQ: frames=%u cmds/frame=%llu KB/frame=%.1f syncs/frame=%.2f top_sync=%s wait_frames_us=%llu gl_busy=%u%% sync_us=%llu",
            frames, (unsigned long long)(cmds / frames), (double)bytes / (1024.0 * frames),
            (double)syncs / frames, tops,
            (unsigned long long)((frame_ns / frames) / 1000ull), pct,
            (unsigned long long)((sync_ns / frames) / 1000ull));
    glq_batch_resume(paused);
}

static void glq_rp_window(void *p)
{
    struct { EGLDisplay dpy; EGLConfig config; EGLNativeWindowType win; const EGLint *attrib; EGLSurface ret; } *a = p;
    a->ret = eglCreateWindowSurface(a->dpy, a->config, a->win, a->attrib);
}
EGLSurface glq_eglCreateWindowSurface(EGLDisplay dpy, EGLConfig config, EGLNativeWindowType win, const EGLint *attrib_list)
{
    /* Also on the GL thread: follow_window's closure creates the surface there. */
    if (glq_active) glq_surf_invalidate();
    if (!glq_active || glq_on_gl_thread) return eglCreateWindowSurface(dpy, config, win, attrib_list);
    struct { EGLDisplay dpy; EGLConfig config; EGLNativeWindowType win; const EGLint *attrib; EGLSurface ret; } a = { dpy, config, win, attrib_list, EGL_NO_SURFACE };
    glq_sync_run(glq_rp_window, &a, "eglCreateWindowSurface");
    glq_surf_invalidate();
    return a.ret;
}

static void glq_rp_destroy_surface(void *p)
{
    struct { EGLDisplay dpy; EGLSurface surface; } *a = p;
    eglDestroySurface(a->dpy, a->surface);
}
EGLBoolean glq_eglDestroySurface(EGLDisplay dpy, EGLSurface surface)
{
    if (glq_active) glq_surf_invalidate();
    if (!glq_active || glq_on_gl_thread) return eglDestroySurface(dpy, surface);
    struct { EGLDisplay dpy; EGLSurface surface; } a = { dpy, surface };
    glq_enqueue(glq_rp_destroy_surface, "eglDestroySurface", &a, sizeof a);
    return EGL_TRUE;
}

static void glq_rp_query_surface(void *p)
{
    struct { EGLDisplay dpy; EGLSurface surface; EGLint attribute; EGLint *value; EGLBoolean ret; EGLint got; } *a = p;
    a->got = 0;
    a->ret = eglQuerySurface(a->dpy, a->surface, a->attribute, a->value ? &a->got : NULL);
    if (a->ret && a->value) *a->value = a->got;
}
EGLBoolean glq_eglQuerySurface(EGLDisplay dpy, EGLSurface surface, EGLint attribute, EGLint *value)
{
    if (!glq_active || glq_on_gl_thread) return eglQuerySurface(dpy, surface, attribute, value);
    if ((attribute == EGL_WIDTH || attribute == EGL_HEIGHT) && value) {
        for (int i = 0; i < 4; ++i) {
            if (glq_surf[i].s != surface) continue;
            if (attribute == EGL_WIDTH && glq_surf[i].hw) { *value = glq_surf[i].w; return EGL_TRUE; }
            if (attribute == EGL_HEIGHT && glq_surf[i].hh) { *value = glq_surf[i].h; return EGL_TRUE; }
        }
    }
    struct { EGLDisplay dpy; EGLSurface surface; EGLint attribute; EGLint *value; EGLBoolean ret; EGLint got; } a =
        { dpy, surface, attribute, value, EGL_FALSE, 0 };
    glq_sync_run(glq_rp_query_surface, &a, "eglQuerySurface");
    if (a.ret && value && (attribute == EGL_WIDTH || attribute == EGL_HEIGHT)) {
        int slot = -1;
        for (int i = 0; i < 4; ++i) {
            if (glq_surf[i].s == surface) { slot = i; break; }
            if (slot < 0 && glq_surf[i].s == EGL_NO_SURFACE) slot = i;
        }
        if (slot >= 0) {
            glq_surf[slot].s = surface;
            if (attribute == EGL_WIDTH) { glq_surf[slot].w = a.got; glq_surf[slot].hw = 1; }
            else { glq_surf[slot].h = a.got; glq_surf[slot].hh = 1; }
        }
    }
    return a.ret;
}

static void glq_rp_swap(void *p)
{
    struct { EGLDisplay dpy; EGLSurface surface; uint64_t n; } *a = p;
    pt_swap();
    if (!eglSwapBuffers(a->dpy, a->surface)) {
        EGLint err = eglGetError();
        R10_LOG("GLQ: eglSwapBuffers failed %04X", err);
    }
    atomic_store_explicit(&glq_swaps_done, a->n, memory_order_release);
}
EGLBoolean glq_eglSwapBuffers(EGLDisplay dpy, EGLSurface surface)
{
    if (!glq_active || glq_on_gl_thread) return eglSwapBuffers(dpy, surface);
    struct { EGLDisplay dpy; EGLSurface surface; uint64_t n; } a = { dpy, surface, 0 };
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    a.n = ++glq_swap_seq;
    glq_enqueue_locked(glq_rp_swap, "eglSwapBuffers", &a, sizeof a, NULL, NULL, 0, NULL);
    glq_submit_locked();
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
    if (a.n > (uint64_t)glq_frames) {
        CRYO_LS_SITE("glq.frame", 0, 0xFFFFFFFFu);
        uint64_t want = a.n - (uint64_t)glq_frames;
        uint64_t t0 = glq_now();
        unsigned paused = glq_batch_pause();
        pthread_mutex_lock(&glq_mu);
        glq_hold_release_locked();
        ++glq_producer_waiters;
        while (atomic_load_explicit(&glq_swaps_done, memory_order_acquire) < want && !glq_stopping)
            pthread_cond_wait(&glq_cv, &glq_mu);
        --glq_producer_waiters;
        glq_stat_frame_ns += glq_now() - t0;
        pthread_mutex_unlock(&glq_mu);
        glq_batch_resume(paused);
    }
    if (++glq_log_frames == 300) { glq_log_frames = 0; glq_log_window(); }
    return EGL_TRUE;
}

static void glq_rp_interval(void *p)
{
    struct { EGLDisplay dpy; EGLint interval; } *a = p;
    eglSwapInterval(a->dpy, a->interval);
}
EGLBoolean glq_eglSwapInterval(EGLDisplay dpy, EGLint interval)
{
    if (!glq_active || glq_on_gl_thread) return eglSwapInterval(dpy, interval);
    struct { EGLDisplay dpy; EGLint interval; } a = { dpy, interval };
    glq_enqueue(glq_rp_interval, "eglSwapInterval", &a, sizeof a);
    return EGL_TRUE;
}

/* ------------------------------------------------------------------ queries and fences */
typedef struct { GLenum target; GLuint id; int slot; uint32_t seq; } glq_q_cmd;
static int glq_q_occlusion(GLenum target)
{
    return target == GL_ANY_SAMPLES_PASSED || target == GL_ANY_SAMPLES_PASSED_CONSERVATIVE;
}
static void glq_rp_begin(void *p)
{
    glq_q_cmd *a = p;
    glBeginQuery(a->target, a->id);
    if (a->slot < 0) return;
    glq_qtab[a->slot].live = a->id;
    glq_qtab[a->slot].seq = a->seq;
    glq_qtab[a->slot].ended = 0;
    glq_q_open = a->slot;
}
void glq_glBeginQuery(GLenum target, GLuint id)
{
    if (!glq_active || glq_on_gl_thread) { glBeginQuery(target, id); return; }
    glq_q_cmd a = { target, id, -1, 0 };
    if (glq_q_occlusion(target) && (a.slot = glq_q_slot(id, 1)) >= 0) {
        do a.seq = atomic_fetch_add_explicit(&glq_q_seq, 1, memory_order_relaxed) + 1; while (!a.seq);
        atomic_store_explicit(&glq_qtab[a.slot].want, a.seq, memory_order_relaxed);
    }
    glq_enqueue(glq_rp_begin, "glBeginQuery", &a, sizeof a);
}

static void glq_rp_end(void *p)
{
    struct { GLenum target; } *a = p;
    glEndQuery(a->target);
    if (!glq_q_occlusion(a->target) || glq_q_open < 0) return;
    glq_qtab[glq_q_open].ended = 1;
    glq_q_open = -1;
    glq_occ_pending = 1;
}
void glq_glEndQuery(GLenum target)
{
    if (!glq_active || glq_on_gl_thread) { glEndQuery(target); return; }
    struct { GLenum target; } a = { target };
    glq_enqueue(glq_rp_end, "glEndQuery", &a, sizeof a);
    glq_submit();
}

static void glq_rp_getquery(void *p)
{
    struct { GLuint id; GLenum pname; GLuint *params; } *a = p;
    glGetQueryObjectuiv(a->id, a->pname, a->params);
}
void glq_glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint *params)
{
    if (!glq_active || glq_on_gl_thread) { glGetQueryObjectuiv(id, pname, params); return; }
    if (!glq_noqtab && params && (pname == GL_QUERY_RESULT_AVAILABLE || pname == GL_QUERY_RESULT) && glq_q_read(id, pname, params))
        return;
    struct { GLuint id; GLenum pname; GLuint *params; } a = { id, pname, params };
    glq_sync_run(glq_rp_getquery, &a, "glGetQueryObjectuiv");
}

static void glq_rp_delq(void *p)
{
    GLsizei n = *(GLsizei *)p;
    const GLuint *ids = (const GLuint *)((char *)p + sizeof(GLsizei));
    for (GLsizei i = 0; i < n; ++i) glq_q_drop(ids[i]);
    glDeleteQueries(n, ids);
}
void glq_glDeleteQueries(GLsizei n, const GLuint *ids)
{
    if (!glq_active || glq_on_gl_thread) { glDeleteQueries(n, ids); return; }
    if (n <= 0 || !ids) return;
    for (GLsizei i = 0; i < n; ++i) glq_q_forget(ids[i]);
    glq_enqueue2(glq_rp_delq, "glDeleteQueries", &n, sizeof n, ids, (uint32_t)n * (uint32_t)sizeof(GLuint));
}

static void glq_rp_fence_real(void *p)
{
    struct { GLenum condition; GLbitfield flags; GLsync ret; } *a = p;
    a->ret = glFenceSync(a->condition, a->flags);
}
static void glq_rp_fence_proxy(void *p)
{
    glq_proxy *proxy = *(glq_proxy **)p;
    EGLSyncKHR sync = glq_create_sync(glq_dpy, EGL_SYNC_FENCE_KHR, NULL);
    glFlush();
    atomic_store_explicit(&proxy->esync, (uintptr_t)sync, memory_order_release);
}
GLsync glq_glFenceSync(GLenum condition, GLbitfield flags)
{
    if (!glq_active || glq_on_gl_thread) return glFenceSync(condition, flags);
    if (!glq_have_fence) {
        struct { GLenum condition; GLbitfield flags; GLsync ret; } a = { condition, flags, NULL };
        glq_sync_run(glq_rp_fence_real, &a, "glFenceSync");
        return a.ret;
    }
    glq_proxy *proxy = (glq_proxy *)calloc(1, sizeof *proxy);
    if (!proxy) {
        struct { GLenum condition; GLbitfield flags; GLsync ret; } a = { condition, flags, NULL };
        glq_sync_run(glq_rp_fence_real, &a, "glFenceSync");
        return a.ret;
    }
    if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
    uint64_t seq = glq_enqueue_locked(glq_rp_fence_proxy, "glFenceSync", &proxy, sizeof proxy, NULL, NULL, 0, NULL);
    proxy->seq = seq;
    glq_submit_locked();
    if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
    return (GLsync)proxy;
}

static void glq_rp_cwait(void *p)
{
    struct { GLsync sync; GLbitfield flags; GLuint64 timeout; GLenum ret; } *a = p;
    a->ret = glClientWaitSync(a->sync, a->flags, a->timeout);
}
GLenum glq_glClientWaitSync(GLsync sync, GLbitfield flags, GLuint64 timeout)
{
    /* GL timeouts are nanoseconds; report rounded-up milliseconds here. */
    CRYO_LS_SITE("glq.fence", 0, timeout == UINT64_MAX ? UINT32_MAX :
                 timeout / 1000000ull >= UINT32_MAX ? UINT32_MAX :
                 (uint32_t)(timeout / 1000000ull + (timeout % 1000000ull != 0)));
    if (!glq_active || glq_on_gl_thread) return glClientWaitSync(sync, flags, timeout);
    if (!sync) return GL_WAIT_FAILED;
    if (!glq_have_fence) {
        struct { GLsync sync; GLbitfield flags; GLuint64 timeout; GLenum ret; } a = { sync, flags, timeout, GL_WAIT_FAILED };
        glq_sync_run(glq_rp_cwait, &a, "glClientWaitSync");
        return a.ret;
    }
    glq_proxy *proxy = (glq_proxy *)sync;
    glq_submit();
    if (atomic_load_explicit(&glq_done_seq, memory_order_acquire) < proxy->seq) {
        if (timeout == 0) return GL_TIMEOUT_EXPIRED;
        if (!glq_batch_depth) pthread_mutex_lock(&glq_mu);
        glq_tally("glClientWaitSync");
        if (!glq_batch_depth) pthread_mutex_unlock(&glq_mu);
        glq_wait(proxy->seq);
    }
    EGLSyncKHR es = (EGLSyncKHR)atomic_load_explicit(&proxy->esync, memory_order_acquire);
    if (!es || !glq_client_wait) return GL_WAIT_FAILED;
    EGLint ef = (flags & GL_SYNC_FLUSH_COMMANDS_BIT) ? EGL_SYNC_FLUSH_COMMANDS_BIT_KHR : 0;
    EGLint st = glq_client_wait(glq_dpy, es, ef, (EGLTimeKHR)timeout);
    if (st == EGL_CONDITION_SATISFIED_KHR) return GL_CONDITION_SATISFIED;
    if (st == EGL_TIMEOUT_EXPIRED_KHR) return GL_TIMEOUT_EXPIRED;
    return GL_WAIT_FAILED;
}

static void glq_rp_delsync_real(void *p)
{
    glDeleteSync(*(GLsync *)p);
}
static void glq_rp_delsync_proxy(void *p)
{
    glq_proxy *proxy = *(glq_proxy **)p;
    EGLSyncKHR es = (EGLSyncKHR)atomic_load_explicit(&proxy->esync, memory_order_acquire);
    if (es && glq_destroy_sync) glq_destroy_sync(glq_dpy, es);
    free(proxy);
}
void glq_glDeleteSync(GLsync sync)
{
    if (!sync) return;
    if (!glq_active || glq_on_gl_thread) { glDeleteSync(sync); return; }
    if (!glq_have_fence) {
        glq_enqueue(glq_rp_delsync_real, "glDeleteSync", &sync, sizeof sync);
        return;
    }
    glq_enqueue(glq_rp_delsync_proxy, "glDeleteSync", &sync, sizeof sync);
}

/* ------------------------------------------------------------------ copies of client memory */
static void glq_rp_bufdata(void *p)
{
    struct { GLenum target; GLsizeiptr size; GLenum usage; uint32_t has; } *a = p;
    glBufferData(a->target, a->size, a->has ? (const void *)(a + 1) : NULL, a->usage);
}
void glq_glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    if (!glq_active || glq_on_gl_thread) { glBufferData(target, size, data, usage); return; }
    struct { GLenum target; GLsizeiptr size; GLenum usage; uint32_t has; } a = { target, size, usage, data && size > 0 };
    glq_enqueue2(glq_rp_bufdata, "glBufferData", &a, sizeof a, a.has ? data : NULL, a.has ? (uint32_t)size : 0);
}

static void glq_rp_bufsub(void *p)
{
    struct { GLenum target; GLintptr offset; GLsizeiptr size; uint32_t has; } *a = p;
    glBufferSubData(a->target, a->offset, a->size, a->has ? (const void *)(a + 1) : NULL);
}
/* The V@269 driver stalls for seconds per frame on tiny glBufferSubData
 * writes to the stream ring. The allocator already fences reuse of these bytes.
 * Map and unmap on the GL owner thread, keeping the queue's source copy alive. */
static void write_ring(GLintptr offset, GLsizeiptr size, const void *data)
{
    void *dst = glMapBufferRange(GL_COPY_WRITE_BUFFER, offset, size, GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT);
    if (dst) {
        memcpy(dst, data, size);
        if (glUnmapBuffer(GL_COPY_WRITE_BUFFER)) return;
    }
    glBufferSubData(GL_COPY_WRITE_BUFFER, offset, size, data);
}
typedef struct { GLintptr offset; GLsizeiptr size; } ring_write_cmd;
static void glq_rp_ring(void *p)
{
    ring_write_cmd *a = p;
    write_ring(a->offset, a->size, a + 1);
}
void glq_write_ring(GLintptr offset, GLsizeiptr size, const void *data)
{
    if (size <= 0) return;
    if (!glq_active || glq_on_gl_thread) { write_ring(offset, size, data); return; }
    ring_write_cmd a = { offset, size };
    glq_enqueue2(glq_rp_ring, "ring write", &a, sizeof a, data, (uint32_t)size);
}
void glq_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
    if (!glq_active || glq_on_gl_thread) { glBufferSubData(target, offset, size, data); return; }
    struct { GLenum target; GLintptr offset; GLsizeiptr size; uint32_t has; } a = { target, offset, size, data && size > 0 };
    glq_enqueue2(glq_rp_bufsub, "glBufferSubData", &a, sizeof a, a.has ? data : NULL, a.has ? (uint32_t)size : 0);
}

static void glq_rp_comp2(void *p)
{
    struct { GLenum target; GLint level, x, y; GLsizei w, h; GLenum format; GLsizei imageSize; } *a = p;
    glCompressedTexSubImage2D(a->target, a->level, a->x, a->y, a->w, a->h, a->format, a->imageSize, a + 1);
}
void glq_glCompressedTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLsizei imageSize, const void *data)
{
    if (!glq_active || glq_on_gl_thread) {
        glCompressedTexSubImage2D(target, level, xoffset, yoffset, width, height, format, imageSize, data);
        return;
    }
    struct { GLenum target; GLint level, x, y; GLsizei w, h; GLenum format; GLsizei imageSize; } a =
        { target, level, xoffset, yoffset, width, height, format, imageSize };
    glq_enqueue2(glq_rp_comp2, "glCompressedTexSubImage2D", &a, sizeof a, data, imageSize > 0 ? (uint32_t)imageSize : 0);
}

static void glq_rp_comp3(void *p)
{
    struct { GLenum target; GLint level, x, y, z; GLsizei w, h, d; GLenum format; GLsizei imageSize; } *a = p;
    glCompressedTexSubImage3D(a->target, a->level, a->x, a->y, a->z, a->w, a->h, a->d, a->format, a->imageSize, a + 1);
}
void glq_glCompressedTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLsizei imageSize, const void *data)
{
    if (!glq_active || glq_on_gl_thread) {
        glCompressedTexSubImage3D(target, level, xoffset, yoffset, zoffset, width, height, depth, format, imageSize, data);
        return;
    }
    struct { GLenum target; GLint level, x, y, z; GLsizei w, h, d; GLenum format; GLsizei imageSize; } a =
        { target, level, xoffset, yoffset, zoffset, width, height, depth, format, imageSize };
    glq_enqueue2(glq_rp_comp3, "glCompressedTexSubImage3D", &a, sizeof a, data, imageSize > 0 ? (uint32_t)imageSize : 0);
}

static int glq_bpp(GLenum format, GLenum type)
{
    int comps = 0;
    switch (format) {
    case GL_RED: case GL_RED_INTEGER: case GL_DEPTH_COMPONENT: comps = 1; break;
    case GL_RG: case GL_RG_INTEGER: case GL_DEPTH_STENCIL: comps = 2; break;
    case GL_RGB: case GL_RGB_INTEGER: comps = 3; break;
    case GL_RGBA: case GL_RGBA_INTEGER: comps = 4; break;
    default: return 0;
    }
    switch (type) {
    case GL_UNSIGNED_BYTE: case GL_BYTE: return comps;
    case GL_UNSIGNED_SHORT: case GL_SHORT: case GL_HALF_FLOAT: return comps * 2;
    case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT: return comps * 4;
    case GL_UNSIGNED_INT_2_10_10_10_REV: case GL_UNSIGNED_INT_24_8: return 4;
    case GL_UNSIGNED_SHORT_5_6_5: case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_5_5_5_1: return 2;
    default: return 0;
    }
}

static uint32_t glq_unpack_bytes(GLsizei width, GLsizei height, GLsizei depth, int bpp)
{
    if (width <= 0 || height <= 0 || depth <= 0 || bpp <= 0) return 0;
    int row_len = glq_unpack_row > 0 ? glq_unpack_row : width;
    int align = glq_unpack_align > 0 ? glq_unpack_align : 1;
    size_t row = (size_t)row_len * (size_t)bpp;
    size_t stride = (row + (size_t)align - 1) & ~((size_t)align - 1);
    size_t n = stride * (size_t)height * (size_t)depth;
    if (n > 0xffffffffu) return 0;
    return (uint32_t)n;
}

static void glq_rp_tex2(void *p)
{
    struct { GLenum target; GLint level, x, y; GLsizei w, h; GLenum format, type; const void *pixels; } *a = p;
    const void *pix = a->pixels ? (const void *)(a + 1) : NULL;
    /* pixels field is non-NULL when the bytes follow the struct; the pointer value itself is not used. */
    glTexSubImage2D(a->target, a->level, a->x, a->y, a->w, a->h, a->format, a->type, a->pixels ? pix : NULL);
}
static void glq_rp_tex3(void *p)
{
    struct { GLenum target; GLint level, x, y, z; GLsizei w, h, d; GLenum format, type; const void *pixels; } *a = p;
    const void *pix = a->pixels ? (const void *)(a + 1) : NULL;
    glTexSubImage3D(a->target, a->level, a->x, a->y, a->z, a->w, a->h, a->d, a->format, a->type, a->pixels ? pix : NULL);
}
static void glq_rp_tex_sync(void *p)
{
    struct { int is3; GLenum target; GLint level, x, y, z; GLsizei w, h, d; GLenum format, type; const void *pixels; } *a = p;
    if (a->is3) glTexSubImage3D(a->target, a->level, a->x, a->y, a->z, a->w, a->h, a->d, a->format, a->type, a->pixels);
    else glTexSubImage2D(a->target, a->level, a->x, a->y, a->w, a->h, a->format, a->type, a->pixels);
}
static void glq_tex_sub(int is3, GLenum target, GLint level, GLint x, GLint y, GLint z, GLsizei w, GLsizei h, GLsizei d, GLenum format, GLenum type, const void *pixels)
{
    int bpp = glq_bpp(format, type);
    uint32_t nbytes = pixels ? glq_unpack_bytes(w, h, d, bpp) : 0;
    if (pixels && !nbytes) {
        static GLenum seen_fmt, seen_type;
        if (seen_fmt != format || seen_type != type) {
            seen_fmt = format; seen_type = type;
            R10_LOG("GLQ: unpack size unknown format %04X type %04X; sync", format, type);
        }
        struct { int is3; GLenum target; GLint level, x, y, z; GLsizei w, h, d; GLenum format, type; const void *pixels; } a =
            { is3, target, level, x, y, z, w, h, d, format, type, pixels };
        glq_sync_run(glq_rp_tex_sync, &a, is3 ? "glTexSubImage3D" : "glTexSubImage2D");
        return;
    }
    if (!is3) {
        struct { GLenum target; GLint level, x, y; GLsizei w, h; GLenum format, type; const void *pixels; } a =
            { target, level, x, y, w, h, format, type, pixels };
        glq_enqueue2(glq_rp_tex2, "glTexSubImage2D", &a, sizeof a, pixels, nbytes);
    } else {
        struct { GLenum target; GLint level, x, y, z; GLsizei w, h, d; GLenum format, type; const void *pixels; } a =
            { target, level, x, y, z, w, h, d, format, type, pixels };
        glq_enqueue2(glq_rp_tex3, "glTexSubImage3D", &a, sizeof a, pixels, nbytes);
    }
}
void glq_glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels)
{
    if (!glq_active || glq_on_gl_thread) { glTexSubImage2D(target, level, xoffset, yoffset, width, height, format, type, pixels); return; }
    glq_tex_sub(0, target, level, xoffset, yoffset, 0, width, height, 1, format, type, pixels);
}
void glq_glTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type, const void *pixels)
{
    if (!glq_active || glq_on_gl_thread) {
        glTexSubImage3D(target, level, xoffset, yoffset, zoffset, width, height, depth, format, type, pixels);
        return;
    }
    glq_tex_sub(1, target, level, xoffset, yoffset, zoffset, width, height, depth, format, type, pixels);
}

static void glq_rp_pstore(void *p)
{
    struct { GLenum pname; GLint param; } *a = p;
    glPixelStorei(a->pname, a->param);
}
void glq_glPixelStorei(GLenum pname, GLint param)
{
    if (pname == GL_UNPACK_ALIGNMENT && param > 0) glq_unpack_align = param;
    else if (pname == GL_UNPACK_ROW_LENGTH) glq_unpack_row = param;
    if (!glq_active || glq_on_gl_thread) { glPixelStorei(pname, param); return; }
    struct { GLenum pname; GLint param; } a = { pname, param };
    glq_enqueue(glq_rp_pstore, "glPixelStorei", &a, sizeof a);
}

static void glq_rp_source_sync(void *p)
{
    struct { GLuint shader; GLsizei count; const GLchar *const *string; const GLint *length; } *a = p;
    glShaderSource(a->shader, a->count, a->string, a->length);
}
static void glq_rp_source(void *p)
{
    struct { GLuint shader; GLint len; } *a = p;
    const GLchar *s = (const GLchar *)(a + 1);
    const GLchar *sp = s;
    glShaderSource(a->shader, 1, &sp, &a->len);
}
void glq_glShaderSource(GLuint shader, GLsizei count, const GLchar *const *string, const GLint *length)
{
    if (!glq_active || glq_on_gl_thread) { glShaderSource(shader, count, string, length); return; }
    if (count <= 0 || !string) return;
    size_t total = 0;
    for (GLsizei i = 0; i < count; ++i) {
        if (!string[i]) continue;
        if (length && length[i] >= 0) total += (size_t)length[i];
        else total += strlen(string[i]);
    }
    char *buf = (char *)malloc(total + 1);
    if (!buf) {
        struct { GLuint shader; GLsizei count; const GLchar *const *string; const GLint *length; } s =
            { shader, count, string, length };
        glq_sync_run(glq_rp_source_sync, &s, "glShaderSource");
        return;
    }
    size_t at = 0;
    for (GLsizei i = 0; i < count; ++i) {
        if (!string[i]) continue;
        size_t n = (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
        memcpy(buf + at, string[i], n);
        at += n;
    }
    buf[at] = 0;
    struct { GLuint shader; GLint len; } a = { shader, (GLint)at };
    glq_enqueue2(glq_rp_source, "glShaderSource", &a, sizeof a, buf, (uint32_t)at);
    free(buf);
}

static void glq_rp_enums(void *p)
{
    struct { int kind; GLenum target; GLsizei n; } *a = p;
    const GLenum *e = (const GLenum *)(a + 1);
    if (a->kind == 0) glDrawBuffers(a->n, e);
    else glInvalidateFramebuffer(a->target, a->n, e);
}
static void glq_enums(int kind, const char *name, GLenum target, GLsizei n, const GLenum *bufs)
{
    if (n <= 0 || !bufs) return;
    struct { int kind; GLenum target; GLsizei n; } a = { kind, target, n };
    glq_enqueue2(glq_rp_enums, name, &a, sizeof a, bufs, (uint32_t)n * (uint32_t)sizeof(GLenum));
}
void glq_glDrawBuffers(GLsizei n, const GLenum *bufs)
{
    if (!glq_active || glq_on_gl_thread) { glDrawBuffers(n, bufs); return; }
    glq_enums(0, "glDrawBuffers", 0, n, bufs);
}
void glq_glInvalidateFramebuffer(GLenum target, GLsizei numAttachments, const GLenum *attachments)
{
    if (!glq_active || glq_on_gl_thread) { glInvalidateFramebuffer(target, numAttachments, attachments); return; }
    glq_enums(1, "glInvalidateFramebuffer", target, numAttachments, attachments);
}

static void glq_rp_sampfv(void *p)
{
    struct { GLuint sampler; GLenum pname; GLsizei n; } *a = p;
    glSamplerParameterfv(a->sampler, a->pname, (const GLfloat *)(a + 1));
}
void glq_glSamplerParameterfv(GLuint sampler, GLenum pname, const GLfloat *param)
{
    if (!glq_active || glq_on_gl_thread) { glSamplerParameterfv(sampler, pname, param); return; }
    GLsizei n = pname == GL_TEXTURE_BORDER_COLOR ? 4 : 1;
    struct { GLuint sampler; GLenum pname; GLsizei n; } a = { sampler, pname, n };
    glq_enqueue2(glq_rp_sampfv, "glSamplerParameterfv", &a, sizeof a, param, (uint32_t)n * (uint32_t)sizeof(GLfloat));
}

static void glq_rp_u4u(void *p)
{
    struct { GLint location; GLsizei count; } *a = p;
    glUniform4uiv(a->location, a->count, (const GLuint *)(a + 1));
}
void glq_glUniform4uiv(GLint location, GLsizei count, const GLuint *value)
{
    if (!glq_active || glq_on_gl_thread) { glUniform4uiv(location, count, value); return; }
    if (count <= 0 || !value) return;
    struct { GLint location; GLsizei count; } a = { location, count };
    glq_enqueue2(glq_rp_u4u, "glUniform4uiv", &a, sizeof a, value, (uint32_t)count * 4u * (uint32_t)sizeof(GLuint));
}

static void glq_rp_clearfv(void *p)
{
    struct { GLenum buffer; GLint drawbuffer; int n; } *a = p;
    glClearBufferfv(a->buffer, a->drawbuffer, (const GLfloat *)(a + 1));
}
void glq_glClearBufferfv(GLenum buffer, GLint drawbuffer, const GLfloat *value)
{
    if (!glq_active || glq_on_gl_thread) { glClearBufferfv(buffer, drawbuffer, value); return; }
    int n = buffer == GL_COLOR ? 4 : 1;
    struct { GLenum buffer; GLint drawbuffer; int n; } a = { buffer, drawbuffer, n };
    glq_enqueue2(glq_rp_clearfv, "glClearBufferfv", &a, sizeof a, value, (uint32_t)n * (uint32_t)sizeof(GLfloat));
}

static void glq_rp_clearuiv(void *p)
{
    struct { GLenum buffer; GLint drawbuffer; } *a = p;
    glClearBufferuiv(a->buffer, a->drawbuffer, (const GLuint *)(a + 1));
}
void glq_glClearBufferuiv(GLenum buffer, GLint drawbuffer, const GLuint *value)
{
    if (!glq_active || glq_on_gl_thread) { glClearBufferuiv(buffer, drawbuffer, value); return; }
    struct { GLenum buffer; GLint drawbuffer; } a = { buffer, drawbuffer };
    glq_enqueue2(glq_rp_clearuiv, "glClearBufferuiv", &a, sizeof a, value, 4u * (uint32_t)sizeof(GLuint));
}

static void glq_rp_delbuf(void *p) { GLsizei n = *(GLsizei *)p; glDeleteBuffers(n, (const GLuint *)((char *)p + sizeof(GLsizei))); }
static void glq_rp_delfbo(void *p) { GLsizei n = *(GLsizei *)p; glDeleteFramebuffers(n, (const GLuint *)((char *)p + sizeof(GLsizei))); }
static void glq_rp_delsamp(void *p) { GLsizei n = *(GLsizei *)p; glDeleteSamplers(n, (const GLuint *)((char *)p + sizeof(GLsizei))); }
static void glq_rp_deltex(void *p) { GLsizei n = *(GLsizei *)p; glDeleteTextures(n, (const GLuint *)((char *)p + sizeof(GLsizei))); }
static void glq_delete_ids(glq_rp rp, const char *name, GLsizei n, const GLuint *ids)
{
    if (n <= 0 || !ids) return;
    glq_enqueue2(rp, name, &n, sizeof n, ids, (uint32_t)n * (uint32_t)sizeof(GLuint));
}
void glq_glDeleteBuffers(GLsizei n, const GLuint *buffers)
{
    if (!glq_active || glq_on_gl_thread) { glDeleteBuffers(n, buffers); return; }
    glq_delete_ids(glq_rp_delbuf, "glDeleteBuffers", n, buffers);
}
void glq_glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers)
{
    if (!glq_active || glq_on_gl_thread) { glDeleteFramebuffers(n, framebuffers); return; }
    glq_delete_ids(glq_rp_delfbo, "glDeleteFramebuffers", n, framebuffers);
}
void glq_glDeleteSamplers(GLsizei n, const GLuint *samplers)
{
    if (!glq_active || glq_on_gl_thread) { glDeleteSamplers(n, samplers); return; }
    glq_delete_ids(glq_rp_delsamp, "glDeleteSamplers", n, samplers);
}
void glq_glDeleteTextures(GLsizei n, const GLuint *textures)
{
    if (!glq_active || glq_on_gl_thread) { glDeleteTextures(n, textures); return; }
    glq_delete_ids(glq_rp_deltex, "glDeleteTextures", n, textures);
}

/* ------------------------------------------------------------------ entry points loaded by eglGetProcAddress */
static void glq_rp_bs(void *p)
{
    struct { GLenum target; GLsizeiptr size; GLbitfield flags; uint32_t has; } *a = p;
    glq_real_bs(a->target, a->size, a->has ? (const void *)(a + 1) : NULL, a->flags);
}
static void glq_wrap_bs(GLenum target, GLsizeiptr size, const void *data, GLbitfield flags)
{
    if (!glq_active || glq_on_gl_thread) { glq_real_bs(target, size, data, flags); return; }
    struct { GLenum target; GLsizeiptr size; GLbitfield flags; uint32_t has; } a = { target, size, flags, data && size > 0 };
    glq_enqueue2(glq_rp_bs, "glBufferStorageEXT", &a, sizeof a, a.has ? data : NULL, a.has ? (uint32_t)size : 0);
}
glq_BufferStorage_fn glq_hook_buffer_storage(glq_BufferStorage_fn real)
{
    glq_real_bs = real;
    return glq_wrap_bs;
}

static void glq_rp_u64(void *p)
{
    struct { GLuint id; GLenum pname; GLuint64 *params; } *a = p;
    glq_real_u64(a->id, a->pname, a->params);
}
static void glq_wrap_u64(GLuint id, GLenum pname, GLuint64 *params)
{
    if (!glq_active || glq_on_gl_thread) { glq_real_u64(id, pname, params); return; }
    struct { GLuint id; GLenum pname; GLuint64 *params; } a = { id, pname, params };
    glq_sync_run(glq_rp_u64, &a, "glGetQueryObjectui64vEXT");
}
glq_GetQueryui64_fn glq_hook_query_u64(glq_GetQueryui64_fn real)
{
    glq_real_u64 = real;
    return glq_wrap_u64;
}

static void glq_rp_qcounter(void *p)
{
    struct { GLuint id; GLenum target; } *a = p;
    glq_real_counter(a->id, a->target);
}
static void glq_wrap_qcounter(GLuint id, GLenum target)
{
    if (!glq_active || glq_on_gl_thread) { glq_real_counter(id, target); return; }
    struct { GLuint id; GLenum target; } a = { id, target };
    glq_enqueue(glq_rp_qcounter, "glQueryCounterEXT", &a, sizeof a);
}
glq_QueryCounter_fn glq_hook_query_counter(glq_QueryCounter_fn real)
{
    glq_real_counter = real;
    return glq_wrap_qcounter;
}

static void glq_rp_debug(void *p)
{
    struct { glq_gldebug_setter setter; glq_gldebug_proc proc; const void *user; } *a = p;
    a->setter(a->proc, a->user);
}
void glq_hook_debug_callback(glq_gldebug_setter setter, glq_gldebug_proc proc, const void *user)
{
    if (!setter) return;
    if (!glq_active || glq_on_gl_thread) { setter(proc, user); return; }
    struct { glq_gldebug_setter setter; glq_gldebug_proc proc; const void *user; } a = { setter, proc, user };
    glq_enqueue(glq_rp_debug, "glDebugMessageCallback", &a, sizeof a);
}
