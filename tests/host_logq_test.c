/* The log queue (android/host/cryo_logq.h) against a "storage" that does not answer: a pipe nobody reads. */
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include "cryo_logq.h"
#define CHECK(x) do { if (!(x)) { printf("FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static logq blocked = LOGQ_INIT, file = LOGQ_INIT, shared = LOGQ_INIT;
static int shared_fd;
static void *producer(void *id)
{
    for (int i = 0; i < 4000; ++i) {
        char line[64]; int n = snprintf(line, sizeof line, "%d %d\n", (int)(intptr_t)id, i);
        while (!logq_put(&shared, shared_fd, line, (size_t)n, -1)) usleep(100);
    }
    return NULL;
}
int main(int argc, char **argv)
{
    CHECK(argc > 1);
    /* 1. The storage stands still: a line costs microseconds, a full queue says so, the end of the process does not hang. */
    int p[2]; CHECK(!pipe(p));
    char line[101]; memset(line, 'x', 100); line[99] = '\n';
    double worst = 0; long accepted = 0; int refused = 0;
    for (int i = 0; i < 20000 && !refused; ++i) {
        double t = now(); int ok = logq_put(&blocked, p[1], line, 100, -1); t = now() - t;
        if (t > worst) worst = t;
        if (ok) accepted += 100; else refused = 1;
    }
    CHECK(refused); CHECK(accepted >= (long)LOGQ_SIZE - 100);
    double t = now(); CHECK(!logq_drain_limited(&blocked, 200)); t = now() - t; CHECK(t >= 190 && t < 2000);
    t = now(); CHECK(!logq_drain_limited(&blocked, 200)); CHECK(now() - t < 50);      /* only the first call waits */
    /* The storage answers again: everything accepted arrives, nothing twice. */
    long got = 0; static char buffer[65536];
    while (got < accepted) { ssize_t n = read(p[0], buffer, sizeof buffer); CHECK(n > 0); for (ssize_t i = 0; i < n; ++i) CHECK(buffer[i] == line[(got + i) % 100]); got += n; }
    logq_drain(&blocked); CHECK(got == accepted); fcntl(p[0], F_SETFL, O_NONBLOCK); CHECK(read(p[0], buffer, 1) < 0);
    printf("blocked storage: %ld bytes accepted, slowest put %.3f ms\n", accepted, worst);
    /* 2. Places in a file: only the piece that follows is taken, a gap is refused. */
    char path[1024]; snprintf(path, sizeof path, "%s/logq-test.txt", argv[1]);
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600); CHECK(fd >= 0);
    CHECK(pwrite(fd, "head\n", 5, 0) == 5);
    CHECK(logq_put(&file, fd, "one\n", 4, 5)); CHECK(logq_put(&file, fd, "two\n", 4, 9));
    logq_drain(&file);
    CHECK(pread(fd, buffer, 14, 0) == 13 && !memcmp(buffer, "head\none\ntwo\n", 13)); close(fd);
    /* 3. Four threads: whole lines, each thread's lines in order. */
    shared_fd = open(path, O_RDWR | O_CREAT | O_TRUNC | O_APPEND, 0600); CHECK(shared_fd >= 0);
    pthread_t thread[4]; for (int i = 0; i < 4; ++i) CHECK(!pthread_create(&thread[i], NULL, producer, (void *)(intptr_t)i));
    for (int i = 0; i < 4; ++i) pthread_join(thread[i], NULL);
    CHECK(logq_drain_limited(&shared, 5000));
    FILE *f = fopen(path, "r"); CHECK(f); int next[4] = {0}, id, at; while (fscanf(f, "%d %d\n", &id, &at) == 2) { CHECK(id >= 0 && id < 4 && next[id] == at); ++next[id]; }
    fclose(f); for (int i = 0; i < 4; ++i) CHECK(next[i] == 4000);
    close(shared_fd); unlink(path); puts("PASS log queue"); return 0;
}
