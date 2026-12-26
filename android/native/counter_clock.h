/* The clock of the game's stopwatches (0x452820) without the kernel's clock page: the game times its own parts everywhere, down to every single
 * emitter and model, and the main thread spends about 1 % of its time reading the clock (b39 profile).
 *
 * void_performance_counter() is right but dear: clock_gettime reads the same hardware counter behind a barrier, scales it to seconds and
 * nanoseconds, and the host divides that back to 100 ns ticks. Here the counter is scaled to ticks with one multiplication, and an offset
 * makes it the host's time. The offset is taken again when it is older than a millisecond, so the two clocks stay within one tick of each
 * other. While the host's clock stands still (the game waits without a window) this one runs up to a millisecond ahead and falls back; a sleep
 * of the device is noticed by the first call after it.
 * The offset can move back by a tick: a caller must not let a measured time get negative.
 * Threads may take the offset at the same time, each of theirs is right. */
#ifndef CRYO_COUNTER_CLOCK_H
#define CRYO_COUNTER_CLOCK_H

#include <stdint.h>

uint64_t void_performance_counter(void);                    /* android/host/kernel32.c, 10 MHz */

#ifndef COUNTER_READ                                        /* a test brings its own counter */
static inline uint64_t hardware_counter(void) { uint64_t n; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(n)); return n; }
static inline uint64_t hardware_rate(void) { uint64_t n; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(n)); return n; }
#define COUNTER_READ() hardware_counter()
#define COUNTER_RATE() hardware_rate()
#else
uint64_t COUNTER_READ(void);
uint64_t COUNTER_RATE(void);
#endif

enum { TICKS_PER_SECOND = 10000000, OFFSET_LIVES = TICKS_PER_SECOND / 1000 };

/* ticks = counter * scale / 2^64 + offset; taken: the scaled counter when the offset was taken */
static uint64_t clock_scale, clock_offset, clock_taken = 1ull << 63;

static inline uint64_t scaled(uint64_t count, uint64_t scale) { return (uint64_t)((unsigned __int128)count * scale >> 64); }

static __attribute__((noinline, cold)) uint64_t counter_clock_again(void)
{
    uint64_t rate = COUNTER_RATE(), now = 0, before, after = 0;
    if (rate <= TICKS_PER_SECOND) return void_performance_counter();        /* too coarse */
    uint64_t scale = (uint64_t)(((unsigned __int128)TICKS_PER_SECOND << 64) / rate);
    for (int i = 0; i < 4; ++i) {                           /* again when the thread lost the core in between */
        before = scaled(COUNTER_READ(), scale);
        now = void_performance_counter();
        after = scaled(COUNTER_READ(), scale);
        if (after - before < 20) break;
    }
    __atomic_store_n(&clock_scale, scale, __ATOMIC_RELAXED);
    __atomic_store_n(&clock_offset, now - after, __ATOMIC_RELAXED);
    __atomic_store_n(&clock_taken, after, __ATOMIC_RELEASE);
    return now;
}

static inline uint64_t counter_clock(void)
{
    uint64_t taken = __atomic_load_n(&clock_taken, __ATOMIC_ACQUIRE);
    uint64_t ticks = scaled(COUNTER_READ(), __atomic_load_n(&clock_scale, __ATOMIC_RELAXED));
    if (__builtin_expect(ticks - taken < OFFSET_LIVES, 1)) return ticks + __atomic_load_n(&clock_offset, __ATOMIC_RELAXED);
    return counter_clock_again();
}

#endif
