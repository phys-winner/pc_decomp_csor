#define _GNU_SOURCE
#include <assert.h>
#include <stdint.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#include <string.h>
static uint64_t wall=1000000000ull,cpu=100000000ull;
static int fake_clock(clockid_t id,struct timespec *t) {
    uint64_t n=(id==CLOCK_MONOTONIC||id==CLOCK_BOOTTIME)?wall:cpu;
    t->tv_sec=n/1000000000ull;t->tv_nsec=n%1000000000ull;return 0;
}
#define CRYO_LS_CLOCK fake_clock
#include "../android/host/cryo_loadstat.c"
static unsigned loads,aborts;
static char last[2048],phase[2048];
void void_log(const char *fmt,...) {
    char line[2048];va_list ap;va_start(ap,fmt);vsnprintf(line,sizeof line,fmt,ap);va_end(ap);
    if(!strncmp(line,"[load]",6)){loads++;strcpy(last,line);if(strstr(line,"aborted=1"))aborts++;}
    if(strstr(line,"phase=read "))strcpy(phase,line);
}
static void pump(void) {cryo_ls_input(1,1,0,0);}
static void present(void) {cryo_ls_present(1,1,0,0);}
static void confirm(void) {
    pump();
    for(int i=0;i<8;i++){wall+=50000000;cpu+=1000000;pump();}
}
static void start(void) {
    cryo_ls_observe(0,0,0,0);cryo_ls_observe(1,0,0,0);
    cryo_ls_path("areas/bios20/sectors/collection.dat");
}
static void *worker(void *unused) {
    (void)unused;CRYO_LS_SCOPE(CLS_READ,4);return NULL;
}
int main(void) {
    setenv("CRYO_LOADSTAT_CPU","1",1);
    cryo_ls_init();cryo_ls_observe(0,0,1,1);start();
    /* Backedge ready and loading-screen presents cannot close the interval. */
    for(int i=0;i<100;i++){wall+=50000000;cryo_ls_observe(1,1,0,0);present();}
    assert(!loads&&active);
    /* A single input pump followed by a long stall is not confirmation. */
    pump();wall+=1000000000;pump();present();assert(!loads);
    confirm();assert(!loads);present();assert(loads==1&&!active);
    present();assert(loads==1);
    /* Reload same map; old readiness must never finish the new generation. */
    start();present();assert(loads==1);
    cryo_ls_observe(1,1,0,0);confirm();
    cryo_ls_observe(1,1,1,1);present();assert(loads==1);
    cryo_ls_observe(1,1,0,0);confirm();present();assert(loads==2);
    /* Low flag invalidates a confirmed candidate; unknowns also fail closed. */
    start();cryo_ls_observe(1,1,0,0);confirm();
    cryo_ls_observe(-1,-1,-1,-1);present();assert(loads==2);
    cryo_ls_observe(1,1,0,0);confirm();present();assert(loads==3);
    /* Replacement collection aborts, never reports a successful old load. */
    start();cryo_ls_path("areas/bios41/sectors/collection.dat");
    assert(aborts==1&&strstr(last,"map=bios20")&&strstr(last,"aborted=1"));
    /* Exact wall/CPU split, nested scopes and worker exclusion. */
    uint64_t w=cryo_ls_counters[CLS_READ].main_ns,c=cryo_ls_counters[CLS_READ].main_cpu_ns;
    { CRYO_LS_SCOPE(CLS_READ,123);wall+=10000000;cpu+=3000000; }
    assert(cryo_ls_counters[CLS_READ].main_ns-w==10000000);
    assert(cryo_ls_counters[CLS_READ].main_cpu_ns-c==3000000);
    pthread_t thread;assert(!pthread_create(&thread,NULL,worker,NULL));assert(!pthread_join(thread,NULL));
    assert(cryo_ls_counters[CLS_READ].main_ns-w==10000000);
    cryo_ls_observe(1,1,0,0);confirm();present();
    assert(strstr(phase,"main_wall_ms=10.00 main_cpu_ms=3.00 main_offcpu_ms=7.00"));
    /* Disabled instrumentation performs no counter writes. */
    cryo_ls_enabled=0;uint64_t calls=cryo_ls_counters[CLS_READ].calls;
    {CRYO_LS_SCOPE(CLS_READ,3);wall+=1000;}
    assert(calls==cryo_ls_counters[CLS_READ].calls);
    puts("PASS load boundary: early flags/presents, input stalls, reload/menu/unknown/abort, per-phase CPU, workers, disabled");
    return 0;
}
