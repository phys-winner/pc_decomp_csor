/* One save writes 80,000 pieces of mostly 4 bytes, and every piece was a system call: 85-140 ms of the 0.3-0.5 s for
 * which the game stands still at an autosave. The pieces of the one save file that is being written wait here and go to
 * the file 64 KB at a time. That file is Save/saving.tmp; it gets the slot's name when the save is complete (files.c,
 * save_commit), so a game that is killed in the middle, a full storage or a failed write leaves the old save as it was.
 * What waits is written before any other call with the handle. After a failed write every later one fails too, with the
 * same error. CRYO_SAVE_GATHER=0: one call per piece, into the slot's file itself. */
#ifndef CRYO_SAVE_GATHER_H
#define CRYO_SAVE_GATHER_H

#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#define GATHER_SIZE 65536u

static struct {
    pthread_mutex_t lock;
    const void *owner;           /* the file object, or NULL */
    int fd, error;
    uint32_t n, pieces, calls;
    uint8_t data[GATHER_SIZE];
} gather = { PTHREAD_MUTEX_INITIALIZER, NULL, -1, 0, 0, 0, 0, {0} };

static int gather_is(const void *owner) { return owner && __atomic_load_n(&gather.owner, __ATOMIC_ACQUIRE) == owner; }

static int gather_begin(const void *owner, int fd)
{
    pthread_mutex_lock(&gather.lock);
    int taken = !gather.owner;
    if (taken) {
        gather.fd = fd;
        gather.error = 0;
        gather.n = gather.pieces = gather.calls = 0;
        __atomic_store_n(&gather.owner, owner, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&gather.lock);
    return taken;
}

static void gather_empty(void)   /* with the lock */
{
    uint32_t at = 0, n = gather.n;
    gather.n = 0;
    while (at < n && !gather.error) {
        ssize_t put = write(gather.fd, gather.data + at, n - at);
        if (put < 0 && errno == EINTR) continue;
        ++gather.calls;
        if (put <= 0) gather.error = put ? errno : EIO;
        else at += (uint32_t)put;
    }
}

static int gather_failed(const void *owner)
{
    pthread_mutex_lock(&gather.lock);
    int error = gather.owner == owner ? gather.error : 0;
    pthread_mutex_unlock(&gather.lock);
    return error;
}

/* A large piece that went to the file directly could not be written. */
static void gather_fail(const void *owner, int error)
{
    pthread_mutex_lock(&gather.lock);
    if (gather.owner == owner && !gather.error) gather.error = error;
    pthread_mutex_unlock(&gather.lock);
}

/* Whoever the owner is: the caller is about to look at files. */
static void gather_sync(void)
{
    if (!__atomic_load_n(&gather.owner, __ATOMIC_ACQUIRE)) return;
    pthread_mutex_lock(&gather.lock);
    if (gather.owner && gather.n) gather_empty();
    pthread_mutex_unlock(&gather.lock);
}

/* 1: kept. 0: no room, or another file's turn. -1: an earlier write has failed, errno says how. */
static int gather_put(const void *owner, const void *data, uint32_t n)
{
    int result = 0;
    pthread_mutex_lock(&gather.lock);
    if (gather.owner == owner) {
        if (gather.error) { errno = gather.error; result = -1; }
        else if (n <= GATHER_SIZE - gather.n) {
            memcpy(gather.data + gather.n, data, n);
            gather.n += n;
            ++gather.pieces;
            result = 1;
        }
    }
    int e = errno;
    pthread_mutex_unlock(&gather.lock);
    errno = e;
    return result;
}

/* The file position with what waits, or -1 (not this owner's turn). */
static int64_t gather_tell(const void *owner)
{
    pthread_mutex_lock(&gather.lock);
    int64_t at = gather.owner == owner ? (int64_t)lseek(gather.fd, 0, SEEK_CUR) : -1;
    if (at >= 0) at += gather.n;
    pthread_mutex_unlock(&gather.lock);
    return at;
}

/* Writes the rest and gives the place back. The error of the file's writes, or 0. */
static int gather_end(const void *owner, uint32_t *pieces, uint32_t *calls)
{
    int error = 0;
    pthread_mutex_lock(&gather.lock);
    if (owner && gather.owner == owner) {
        gather_empty();
        error = gather.error;
        if (pieces) *pieces = gather.pieces;
        if (calls) *calls = gather.calls;
        gather.fd = -1;
        __atomic_store_n(&gather.owner, NULL, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&gather.lock);
    return error;
}

/* From a crash handler or at the end of the process: never waits for a lock that its own thread may hold. */
static void gather_rescue(void)
{
    for (int i = 0; __atomic_load_n(&gather.owner, __ATOMIC_ACQUIRE) && i < 200; ++i) {
        if (!pthread_mutex_trylock(&gather.lock)) {
            if (gather.owner && gather.n) gather_empty();
            pthread_mutex_unlock(&gather.lock);
            return;
        }
        usleep(1000);
    }
}

#endif
