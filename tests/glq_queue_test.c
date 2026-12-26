#define _GNU_SOURCE
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Include the production queue so the test exercises its real synchronization and chunking. */
#include "../android/render10/r10_glq.c"

cryo_ls_counter cryo_ls_counters[CLS_COUNT];
int cryo_ls_enabled, cryo_ls_cpu_enabled, cryo_ls_sites_enabled;
pthread_t cryo_ls_main_thread;
void cryo_ls_site_begin(cryo_ls_site_scope *s, const char *p, uint32_t c, uint32_t t)
{ (void)s; (void)p; (void)c; (void)t; }
void cryo_ls_site_finish(cryo_ls_site_scope *s) { (void)s; }
void void_log(const char *fmt, ...) { (void)fmt; }
GLenum glGetError(void) { return GL_NO_ERROR; }
void glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint *params)
{ (void)id; (void)pname; *params = 1; }

#define PRODUCERS 2
#define EACH 1800
#define EVENT_MAX (PRODUCERS * EACH + 5000)
static struct { int producer, sequence; } events[EVENT_MAX];
static unsigned event_count;
static pthread_mutex_t event_mu = PTHREAD_MUTEX_INITIALIZER;
static _Atomic unsigned completed_commands;

static void rp_record(void *p)
{
    const int *v = p;
    pthread_mutex_lock(&event_mu);
    assert(event_count < EVENT_MAX);
    events[event_count].producer = v[0];
    events[event_count].sequence = v[1];
    ++event_count;
    pthread_mutex_unlock(&event_mu);
    atomic_fetch_add_explicit(&completed_commands, 1, memory_order_relaxed);
}

static void *producer(void *arg)
{
    int id = (int)(intptr_t)arg;
    for (int base = 0; base < EACH; base += 60) {
        glq_batch_begin();
        glq_batch_begin();
        for (int i = base; i < base + 60; ++i) {
            int value[2] = { id, i };
            glq_enqueue(rp_record, "producer", value, sizeof value);
        }
        glq_batch_end();
        glq_batch_end();
    }
    return NULL;
}

static int blob_ok;
static void rp_blob(void *p)
{
    const uint32_t *head = p;
    const unsigned char *bytes = (const unsigned char *)(head + 1);
    uint32_t size = head[0];
    assert(size > GLQ_OWN_LIMIT);
    assert(bytes[0] == 0x31 && bytes[size - 1] == 0xA7);
    blob_ok = 1;
}

static int nested_syncs;
static void rp_noop(void *p) { (void)p; }
static void rp_nested(void *p)
{
    int *v = p;
    assert(*v == 0x5151);
    ++nested_syncs;
}

static pthread_mutex_t block_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t block_cv = PTHREAD_COND_INITIALIZER;
static int block_started, block_release, waiter_finished;
static void rp_block(void *unused)
{
    (void)unused;
    pthread_mutex_lock(&block_mu);
    block_started = 1;
    pthread_cond_broadcast(&block_cv);
    while (!block_release) pthread_cond_wait(&block_cv, &block_mu);
    pthread_mutex_unlock(&block_mu);
}

static void *wait_for_shutdown(void *arg)
{
    glq_wait(*(uint64_t *)arg);
    pthread_mutex_lock(&block_mu);
    waiter_finished = 1;
    pthread_cond_broadcast(&block_cv);
    pthread_mutex_unlock(&block_mu);
    return NULL;
}
static void *shutdown_queue(void *unused)
{
    (void)unused;
    glq_shutdown();
    return NULL;
}

static void wait_for_producer_waiter(void)
{
    const uint64_t deadline = glq_now() + 5000000000ull;
    for (;;) {
        pthread_mutex_lock(&glq_mu);
        unsigned waiting = glq_producer_waiters;
        pthread_mutex_unlock(&glq_mu);
        if (waiting) return;
        assert(glq_now() < deadline && "producer did not enter queue wait");
        usleep(1000);
    }
}

int main(void)
{
    alarm(45);
    assert(glq_bounce_init() == 1);

    /* Nested batch and sync must drop/reacquire the one batch lock around the wait. */
    glq_batch_begin();
    glq_batch_begin();
    int sync_arg = 0x5151;
    glq_run_sync(rp_nested, &sync_arg);
    glq_batch_end();
    glq_batch_end();
    assert(nested_syncs == 1);

    /* Repeated idle-to-work transitions catch missed condition signals. */
    for (int i = 0; i < 80; ++i) {
        usleep(2000);
        int value[2] = { 9, i };
        glq_enqueue(rp_record, "idle wake", value, sizeof value);
        pthread_mutex_lock(&glq_mu);
        uint64_t seq = glq_seq_gen;
        glq_submit_locked();
        pthread_mutex_unlock(&glq_mu);
        glq_wait(seq);
    }

    pthread_t p[PRODUCERS];
    for (int i = 0; i < PRODUCERS; ++i) assert(!pthread_create(&p[i], NULL, producer, (void *)(intptr_t)i));
    for (int i = 0; i < PRODUCERS; ++i) pthread_join(p[i], NULL);
    pthread_mutex_lock(&glq_mu);
    uint64_t commands_seq = glq_seq_gen;
    glq_submit_locked();
    pthread_mutex_unlock(&glq_mu);
    glq_wait(commands_seq);
    int last[PRODUCERS] = { -1, -1 };
    for (unsigned i = 0; i < event_count; ++i) {
        int id = events[i].producer;
        if (id >= 0 && id < PRODUCERS) {
            assert(events[i].sequence == last[id] + 1);
            last[id] = events[i].sequence;
        }
    }
    assert(last[0] == EACH - 1 && last[1] == EACH - 1);

    /* Force multiple queue submissions and chunk rollover, then verify own-payload copy. */
    unsigned char *blob = malloc(70 * 1024);
    assert(blob);
    memset(blob, 0x55, 70 * 1024);
    blob[0] = 0x31;
    blob[70 * 1024 - 1] = 0xA7;
    uint32_t size = 70 * 1024;
    glq_batch_begin();
    glq_enqueue2(rp_blob, "large owned payload", &size, sizeof size, blob, size);
    int after_upload = 0x5151;
    glq_run_sync(rp_nested, &after_upload);
    glq_batch_end();
    free(blob);
    for (int i = 0; i < 2700; ++i) {
        int value[2] = { 3, i };
        glq_enqueue(rp_record, "chunk rollover", value, sizeof value);
    }
    pthread_mutex_lock(&glq_mu);
    uint64_t rollover_seq = glq_seq_gen;
    glq_submit_locked();
    pthread_mutex_unlock(&glq_mu);
    glq_wait(rollover_seq);
    assert(blob_ok);
    assert(atomic_load_explicit(&completed_commands, memory_order_relaxed) >= PRODUCERS * EACH + 2780);

    /* A waiter must observe shutdown even while the GL thread is blocked in a prior callback. */
    pthread_mutex_lock(&block_mu);
    block_started = block_release = waiter_finished = 0;
    pthread_mutex_unlock(&block_mu);
    glq_enqueue(rp_block, "blocking callback", NULL, 0);
    glq_submit();
    pthread_mutex_lock(&block_mu);
    while (!block_started) pthread_cond_wait(&block_cv, &block_mu);
    pthread_mutex_unlock(&block_mu);
    pthread_mutex_lock(&glq_mu);
    int marker = 7;
    uint64_t wait_seq = glq_enqueue_locked(rp_noop, "shutdown waiter", &marker, sizeof marker, NULL, NULL, 0, NULL);
    glq_submit_locked();
    pthread_mutex_unlock(&glq_mu);
    pthread_t waiter, shutdown;
    assert(!pthread_create(&waiter, NULL, wait_for_shutdown, &wait_seq));
    wait_for_producer_waiter();
    assert(!pthread_create(&shutdown, NULL, shutdown_queue, NULL));
    pthread_mutex_lock(&block_mu);
    uint64_t deadline = glq_now() + 5000000000ull;
    while (!waiter_finished) {
        assert(glq_now() < deadline && "shutdown failed to wake producer");
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME, &ts);
        ts.tv_nsec += 10000000L;
        if (ts.tv_nsec >= 1000000000L) { ts.tv_nsec -= 1000000000L; ++ts.tv_sec; }
        pthread_cond_timedwait(&block_cv, &block_mu, &ts);
    }
    block_release = 1;
    pthread_cond_broadcast(&block_cv);
    pthread_mutex_unlock(&block_mu);
    pthread_join(waiter, NULL);
    pthread_join(shutdown, NULL);
    assert(!glq_active);
    puts("glq_queue_test: PASS");
    return 0;
}
