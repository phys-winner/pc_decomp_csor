/* A queue in front of a log file. The threads of the game only copy a line into memory; one thread of the queue writes.
 *
 * Why: every line was a write() to /sdcard of its own (about 1000 of ours and 1200 of the engine per load), made by the
 * game thread, or by the audio thread, or with the log lock held that both need. While another program writes a lot to
 * the same storage, the kernel makes every writer wait: 14 s in one frame of a load, silence in the sound output.
 *
 * CRYO_LOG_ASYNC=0: as before, every line goes to the file at once. */
#pragma once
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define LOGQ_SIZE (256u << 10)

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t work, idle;
    char *text[2];              /* one is filled, the other one belongs to the writer */
    size_t used, writing;       /* bytes in text[at]; bytes the writer has not finished */
    int at, fd, started, stuck, error;
    int64_t offset;             /* where text[at] begins in the file; -1: the descriptor appends */
} logq;
#define LOGQ_INIT { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, PTHREAD_COND_INITIALIZER, {NULL, NULL}, 0, 0, 0, -1, 0, 0, 0, -1 }

static int logq_wanted(void)
{
    static int wanted = -1;
    int now = __atomic_load_n(&wanted, __ATOMIC_RELAXED);
    if (now < 0) {
        const char *text = getenv("CRYO_LOG_ASYNC");
        now = !text || strcmp(text, "0");
        __atomic_store_n(&wanted, now, __ATOMIC_RELAXED);
    }
    return now;
}

static int logq_write(int fd, const char *text, size_t n, int64_t offset)
{
    while (n) {
        ssize_t put = offset < 0 ? write(fd, text, n) : pwrite(fd, text, n, (off_t)offset);
        if (put < 0 && errno == EINTR) continue;
        if (put <= 0) return put ? errno : EIO;
        text += put; n -= (size_t)put;
        if (offset >= 0) offset += put;
    }
    return 0;
}

static void *logq_thread(void *argument)
{
    logq *q = argument;
#ifdef __ANDROID__
    pthread_setname_np(pthread_self(), "log-writer");
#endif
    pthread_mutex_lock(&q->lock);
    for (;;) {
        while (!q->used) pthread_cond_wait(&q->work, &q->lock);
        const char *text = q->text[q->at];
        size_t n = q->used;
        int64_t offset = q->offset;
        int fd = q->fd;
        q->writing = n; q->used = 0; q->at ^= 1;
        if (offset >= 0) q->offset += (int64_t)n;
        pthread_mutex_unlock(&q->lock);
        int error = logq_write(fd, text, n, offset);
        pthread_mutex_lock(&q->lock);
        if (error && !q->error) q->error = error;
        q->writing = 0;
        pthread_cond_broadcast(&q->idle);
    }
    return NULL;
}

/* 1: the text is in the queue. 0: no queue, or no room (the caller decides). offset: its place in the file, or -1. */
static int logq_put(logq *q, int fd, const char *text, size_t n, int64_t offset)
{
    if (!logq_wanted() || fd < 0) return 0;
    int ok = 0;
    pthread_mutex_lock(&q->lock);
    if (!q->started) {
        pthread_t thread;
        q->started = -1;
        if ((q->text[0] = malloc(2 * LOGQ_SIZE)) != NULL) {
            q->text[1] = q->text[0] + LOGQ_SIZE;
            if (!pthread_create(&thread, NULL, logq_thread, q)) { pthread_detach(thread); q->started = 1; }
        }
    }
    /* What waits is one piece of one file: another file, or another place in it, only after a drain. */
    if (q->started > 0 && n <= LOGQ_SIZE - q->used &&
        ((!q->used && !q->writing) || (q->fd == fd && (offset < 0 ? q->offset < 0 : q->offset + (int64_t)q->used == offset)))) {
        if (!q->used) { q->fd = fd; q->offset = offset; }
        memcpy(q->text[q->at] + q->used, text, n);
        q->used += n;
        ok = 1;
        pthread_cond_signal(&q->work);
    }
    pthread_mutex_unlock(&q->lock);
    return ok;
}

/* A read or seek may wait for pending writes. Only an explicit flush or
 * retiring the descriptor acknowledges a deferred error from its writer. */
static int logq_wait(logq *q, int acknowledge)
{
    pthread_mutex_lock(&q->lock);
    while (q->used || q->writing) pthread_cond_wait(&q->idle, &q->lock);
    int error = q->error;
    if (acknowledge) q->error = 0;
    pthread_mutex_unlock(&q->lock);
    return error;
}

static int logq_drain(logq *q) { return !logq_wait(q, 0); }

/* For a crash or the end of the process: waits at most ms, also when the crashed thread holds the lock, and only once. */
static int logq_drain_limited(logq *q, int ms)
{
    const struct timespec step = { 0, 1000000 };
    for (int i = 0; !__atomic_load_n(&q->stuck, __ATOMIC_RELAXED); ++i) {
        if (!pthread_mutex_trylock(&q->lock)) {
            int empty = !q->used && !q->writing;
            if (!empty) pthread_cond_signal(&q->work);
            pthread_mutex_unlock(&q->lock);
            if (empty) return 1;
        }
        if (i >= ms) __atomic_store_n(&q->stuck, 1, __ATOMIC_RELAXED);
        else nanosleep(&step, NULL);
    }
    return 0;
}
