/* Include the real primitive. Unused Win32 exports are removed by gc-sections,
 * just as in the other host ABI tests; there is no guest scheduling adapter. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdatomic.h>
#include <pthread.h>
#include <sys/wait.h>
#include <unistd.h>
static _Atomic int return_scope, stop_borrower;
static int loan_clock(clockid_t id, struct timespec *ts)
{
    /* Site capture precedes this first clock. Keep the borrower running until
     * the real loan_return scope has attempted to capture its caller. */
    if (id == CLOCK_MONOTONIC && atomic_load(&return_scope))
        atomic_store(&stop_borrower, 1);
    return clock_gettime(id, ts);
}
#define CRYO_LS_CLOCK loan_clock
static _Atomic unsigned signals, broadcasts;
static int recorded_signal(pthread_cond_t *cond)
{ ++signals; return pthread_cond_signal(cond); }
static int recorded_broadcast(pthread_cond_t *cond)
{ ++broadcasts; return pthread_cond_broadcast(cond); }
#include "../android/host/host.h"
/* A tiny guest-RAM adapter keeps this focused origin test ASan compatible. */
static uint32_t origin_memory[16];
#undef MEM32
#define MEM32(a) (*(uint32_t *)((uint8_t *)origin_memory + (uint32_t)(a)))
#define pthread_cond_signal recorded_signal
#define pthread_cond_broadcast recorded_broadcast
#include "../android/host/threads.c"
#undef pthread_cond_signal
#undef pthread_cond_broadcast
uint32_t g_esp, g_cur_func;
ptrdiff_t g_mem_base;
#include "../android/host/cryo_loadstat.c"
int void_spike_flag;
void void_log(const char *fmt, ...) { (void)fmt; }
void void_regs_save(void_regs *r) { r->esp = g_esp; r->cur = g_cur_func; }
void void_regs_load(const void_regs *r)
{
    /* Even a finished borrower leaves stale globals until this restore. */
    assert(t_lending && void_cryo_wait_origin() == 0);
    g_esp = r->esp; g_cur_func = r->cur;
}
static int go, entered, done;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;
static pthread_cond_t private = PTHREAD_COND_INITIALIZER;
static void *borrower(void *arg)
{
    int returned = *(int *)arg;
    pthread_mutex_lock(&mlock);
    assert(loan_state == LOAN_OFFERED);
    loan_state = LOAN_TAKEN;
    pthread_mutex_unlock(&mlock);
    unsigned iteration = 0;
    /* Deliberately use ordinary guest-register writes, as lifted code does.
     * Both stacks are valid, so old code fails deterministically on attribution
     * even without a sanitizer; TSan can also see its unsynchronized reads. */
    do {
        g_esp = (++iteration & 1) ? 8 : 12;
        g_cur_func = 0x00402222;
        if (iteration == 1) {
            pthread_mutex_lock(&mlock);
            entered = 1; pthread_cond_signal(&ready);
            pthread_mutex_unlock(&mlock);
        }
    } while (!returned && !atomic_load(&stop_borrower));
    pthread_mutex_lock(&mlock);
    loan_state = LOAN_OFFERED;
    pthread_cond_broadcast(&mcond);
    pthread_mutex_unlock(&mlock);
    return NULL;
}
static void check_loan_return(void)
{
    void_thread lender = {0};
    lender.depth = 1; lender.id = 0x104;
    t_self = &lender; t_machine_owned = 1;
    machine_stats = 0; urgent_flag = 1;
    cryo_ls_main_thread = pthread_self();
    cryo_ls_enabled = cryo_ls_sites_enabled = 1;
    MEM32(4) = 0x004F350C;
    MEM32(8) = MEM32(12) = 0x004F3514;
    for (int returned = 0; returned < 2; ++returned) {
        for (int parent = 0; parent < 2; ++parent) {
            memset(site_rows, 0, sizeof site_rows);
            g_esp = 4; g_cur_func = 0x0040111D;
            entered = 0;
            atomic_store(&return_scope, 0); atomic_store(&stop_borrower, 0);
            cryo_ls_site_scope outer = {0};
            if (parent) cryo_ls_site_begin(&outer, "Present", 0x004F350C, 0);
            void_machine_lend_begin();
            assert(t_lending && lender.regs.esp == 4);
            pthread_t thread;
            assert(!pthread_create(&thread, NULL, borrower, &returned));
            pthread_mutex_lock(&mlock);
            while (!entered) pthread_cond_wait(&ready, &mlock);
            pthread_mutex_unlock(&mlock);
            if (returned) assert(!pthread_join(thread, NULL));
            atomic_store(&return_scope, 1);
            void_machine_lend_end();
            atomic_store(&return_scope, 0);
            if (!returned) assert(!pthread_join(thread, NULL));
            assert(!t_lending && t_machine_owned && loan_state == LOAN_NONE);
            assert(g_esp == 4 && g_cur_func == 0x0040111D);
            assert(void_cryo_wait_origin() == 0x004F350C);
            unsigned found = 0;
            for (unsigned i = 0; i < SITE_SLOTS; ++i) {
                site_row *r = &site_rows[i];
                if (!r->primitive || strcmp(r->primitive, "loan_return")) continue;
                assert(r->calls == 1 && r->caller == (parent ? 0x004F350C : 0));
                assert(!r->function); ++found;
            }
            assert(found == 1);
            cryo_ls_site_finish(&outer);
        }
    }
    cryo_ls_enabled = cryo_ls_sites_enabled = 0;
    t_self = NULL; t_machine_owned = 0;
}
static void check_origin(void)
{
    uint32_t *memory = origin_memory;
    void_thread thread = {0};
    t_self = &thread; thread.depth = 1; t_machine_owned = 1;
    g_mem_base = (ptrdiff_t)memory; g_esp = 4; g_cur_func = 0x0040111D;
    MEM32(g_esp) = RECOMP_RETADDR;
    assert(void_cryo_wait_origin() == (1ull << 32 | 0x0040111D));
    cryo_ls_guest_return = 0x004F350C; cryo_ls_guest_sp = g_esp;
    assert(void_cryo_wait_origin() == 0x004F350C);
    cryo_ls_guest_sp += 4; /* Nested native-to-guest call isn't this ICALL. */
    assert(void_cryo_wait_origin() == (1ull << 32 | 0x0040111D));
    cryo_ls_guest_return = cryo_ls_guest_sp = 0;
    MEM32(g_esp) = 0x004F3514;
    assert(void_cryo_wait_origin() == 0x004F3514);
    assert(g_esp == 4 && g_cur_func == 0x0040111D && MEM32(g_esp) == 0x004F3514);
    /* A foreign owner/borrower may have replaced all global registers. */
    t_machine_owned = 0; g_esp = UINT32_MAX;
    assert(void_cryo_wait_origin() == 0);
    t_machine_owned = 1; t_lending = 1;
    assert(void_cryo_wait_origin() == 0);
    t_self = NULL; t_lending = t_machine_owned = 0;
}
static void *waiter(void *arg)
{
    pthread_cond_t *cond = arg;
    pthread_mutex_lock(&mlock);
    entered = 1; pthread_cond_signal(&ready);
    while (!go) assert(!pthread_cond_wait(cond, &mlock));
    ++done; pthread_mutex_unlock(&mlock);
    return NULL;
}
int main(void)
{
    check_origin();
    machine_waiter ordinary = {NULL, 0, &private, 0, 0};
    machine_waiter urgent = {&ordinary, 9, &private, 0, 1};
    machine_waiters = &urgent;
    /* Fork first: independent once-only launch policies, no active pthreads. */
    const char *policies[] = {NULL, "", "0", "1", "01", "yes"};
    for (unsigned i = 0; i < sizeof policies / sizeof *policies; ++i) {
        pid_t child = fork(); assert(child >= 0);
        if (!child) {
            if (policies[i]) setenv("CRYO_LOADW_LOAN_WAKE", policies[i], 1);
            else unsetenv("CRYO_LOADW_LOAN_WAKE");
            machine_wake_loan_locked();
            unsigned expected = policies[i] && !strcmp(policies[i], "1");
            assert(signals == expected && !broadcasts);
            setenv("CRYO_LOADW_LOAN_WAKE", expected ? "0" : "1", 1);
            machine_wake_loan_locked(); assert(signals == 2 * expected);
            _exit(0);
        }
        int status; assert(waitpid(child, &status, 0) == child);
        assert(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    setenv("CRYO_LOADW_LOAN_WAKE", "1", 1);
    for (int legacy = 0; legacy < 2; ++legacy) {
        urgent.cond = legacy ? &mcond : &private;
        go = entered = done = 0; signals = broadcasts = 0;
        pthread_t thread; assert(!pthread_create(&thread, NULL, waiter, urgent.cond));
        pthread_mutex_lock(&mlock);
        while (!entered) pthread_cond_wait(&ready, &mlock);
        /* Wake only urgent registrations; neither tickets nor predicates move. */
        uint64_t serving = ticket_serving, next = ticket_next;
        go = 1; machine_wake_loan_locked();
        assert(ticket_serving == serving && ticket_next == next);
        assert(signals == (unsigned)!legacy && broadcasts == (unsigned)legacy);
        pthread_mutex_unlock(&mlock);
        assert(!pthread_join(thread, NULL)); assert(done == 1);
    }
    /* No urgent registration -> no signal/broadcast even with option ON. */
    machine_waiters = &ordinary; signals = broadcasts = 0;
    machine_wake_loan_locked(); assert(!signals && !broadcasts);
    machine_waiters = NULL;
    check_loan_return();
    puts("PASS loadW origin and loan wake: synthetic/real return, TLS stack validation, foreign owner exclusion, default OFF, launch caching, private/legacy wake, ticket preservation, active/returned loan caller exclusion through restore, parent inheritance");
    return 0;
}
