#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include <sys/wait.h>
#include <unistd.h>
static uint64_t wall = 1000000000ull, cpu = 100000000ull;
static unsigned clocks, caller_reads;
static int fake_clock(clockid_t id, struct timespec *t)
{
    ++clocks;
    uint64_t ns = id == CLOCK_MONOTONIC || id == CLOCK_BOOTTIME ? wall : cpu;
    t->tv_sec = ns / 1000000000ull; t->tv_nsec = ns % 1000000000ull;
    return 0;
}
#define CRYO_LS_CLOCK fake_clock
#include "../android/host/cryo_loadstat.c"
static char output[300000];
void void_log(const char *fmt, ...)
{
    size_t n = strlen(output);
    va_list ap; va_start(ap, fmt);
    vsnprintf(output + n, sizeof output - n, fmt, ap);
    va_end(ap);
    strcat(output, "\n");
}
uint64_t void_cryo_wait_origin(void) { ++caller_reads; return 0x004F350Cu; }
static void advance(unsigned w, unsigned c) { wall += w * 1000000ull; cpu += c * 1000000ull; }
static void *worker(void *arg)
{
    (void)arg;
    CRYO_LS_SITE("worker", 0, 1);
    return NULL;
}
static void *worker_boundary(void *arg)
{
    (void)arg; site_boundary("load", 0, 0); return NULL;
}
static int early_return(void)
{
    CRYO_LS_SITE("return", 0, 0); advance(1, 0); return 0x1234;
}
static void nested(void)
{
    CRYO_LS_SITE("Sleep", 0x004F350Cu, 100);
    advance(3, 1);
    { CRYO_LS_SITE("machine", 0, 0); advance(4, 1); }
    advance(3, 1);
}
int main(void)
{
    const char *policies[] = {NULL, "", "0", "1", "01", "yes"};
    for (unsigned i = 0; i < sizeof policies / sizeof *policies; ++i) {
        pid_t child = fork(); assert(child >= 0);
        if (!child) {
            unsetenv("CRYO_LOADSTAT");
            if (policies[i]) setenv("CRYO_LOADSTAT_SITES", policies[i], 1);
            else unsetenv("CRYO_LOADSTAT_SITES");
            cryo_ls_init();
            assert(cryo_ls_sites_enabled == (policies[i] && !strcmp(policies[i], "1")));
            _exit(0);
        }
        int status; assert(waitpid(child, &status, 0) == child);
        assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    unsetenv("CRYO_LOADSTAT");
    setenv("CRYO_LOADSTAT_SITES", "1", 1);
    cryo_ls_init(); assert(cryo_ls_sites_enabled);
    site_boundary("test", 0, 0);
    errno = EBUSY;
    nested(); assert(errno == EBUSY && site_top == NULL);
    pthread_t thread;
    unsigned before = clocks, reads = caller_reads;
    assert(!pthread_create(&thread, NULL, worker, NULL)); assert(!pthread_join(thread, NULL));
    assert(clocks == before && caller_reads == reads);
    site_boundary("load", 7, 1);
    assert(strstr(output, "primitive=Sleep caller=004F350C timeout=100 count=1 total_ms=10.000 max_ms=10.000 cpu_ms=3.000 self_ms=6.000 self_cpu_ms=2.000 self_offcpu_ms=4.000"));
    assert(strstr(output, "primitive=machine caller=004F350C timeout=0 count=1 total_ms=4.000 max_ms=4.000 cpu_ms=1.000 self_ms=4.000 self_cpu_ms=1.000 self_offcpu_ms=3.000"));
    assert(!strstr(output, "primitive=worker"));
    /* A completed second call merges; timeout and primitive remain keys. */
    output[0] = 0;
    nested(); nested();
    { CRYO_LS_SITE("Sleep", 0x004F350Cu, 0); advance(1, 0); }
    site_boundary("load", 8, 1);
    assert(strstr(output, "timeout=100 count=2 total_ms=20.000 max_ms=10.000"));
    assert(strstr(output, "timeout=0 count=1 total_ms=1.000"));
    /* Reset interval maximum; don't subtract cumulative high watermarks. */
    output[0] = 0;
    { CRYO_LS_SITE("Sleep", 0x004F350Cu, 100); advance(2, 1); }
    site_boundary("load", 9, 1);
    assert(strstr(output, "total_ms=2.000 max_ms=2.000"));
    /* Completion charging across a boundary; keep the live TLS chain. */
    output[0] = 0;
    {
        CRYO_LS_SITE("crossing", 0, 5); advance(2, 0);
        assert(!pthread_create(&thread, NULL, worker_boundary, NULL));
        assert(!pthread_join(thread, NULL)); advance(3, 1);
    }
    assert(site_top == NULL);
    site_boundary("load", 11, 1);
    assert(strstr(output, "primitive=crossing caller=004F350C timeout=5 count=1 total_ms=5.000"));
    assert(early_return() == 0x1234 && site_top == NULL);
    site_boundary("load", 11, 0);
    /* Full table: report dropped completions, no overwrite/allocation. */
    output[0] = 0;
    for (unsigned i = 0; i < SITE_SLOTS + 3; ++i) {
        CRYO_LS_SITE("distinct", i + 1, 0); advance(1, 0);
    }
    site_boundary("load", 12, 1);
    assert(strstr(output, "used=512 capacity=512 dropped=3"));
    /* Disabled macro arguments, guest caller hook and clocks aren't evaluated. */
    cryo_ls_sites_enabled = 0; before = clocks; reads = caller_reads;
    { CRYO_LS_SITE("disabled", ++caller_reads, ++caller_reads); advance(1, 0); }
    assert(clocks == before && caller_reads == reads);
    cryo_ls_sites_enabled = 1; cryo_ls_enabled = 0;
    { CRYO_LS_SITE("disabled-loadstat", 0, 1); }
    assert(clocks == before && caller_reads == reads);
    puts("PASS loadW sites: nesting, caller/timeout, main-only, interval max, boundaries, overflow, disabled, errno");
    return 0;
}
