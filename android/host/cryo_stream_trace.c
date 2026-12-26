#define _GNU_SOURCE
#include "host.h"
#include "cryo_stream_trace.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CST_CAPACITY 1500000u
typedef struct {
    uint64_t time_ns;
    uint32_t tid, kind, a, b, c, reserved;
} cryo_stream_event;
_Static_assert(sizeof(cryo_stream_event) == 32, "trace event must be 32 bytes");
static cryo_stream_event events[CST_CAPACITY];
static _Atomic uint32_t event_count;
static _Atomic int enabled = -1;
static _Atomic int dumped;
static uint64_t trace_epoch;
static uint64_t dump_after_ns;
static uint32_t last_streams[512];
static uint32_t last_values[512][4];
static unsigned last_count;
static uint32_t fmod_system;
static int list_diagnostic_recorded;

static uint64_t monotonic_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static int trace_flag_file(void)
{
    char *path = void_path_to_host("C:\\Games\\Cryostasis\\userdata\\perf-flags.env");
    if (!path) return 0;
    FILE *file = fopen(path, "r");
    free(path);
    if (!file) return 0;
    char line[256];
    int found = 0;
    while (fgets(line, sizeof line, file)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strcmp(line, "CRYO_STREAM_TRACE=1")) { found = 1; break; }
    }
    fclose(file);
    return found;
}

int cryo_stream_trace_on(void)
{
    int value = atomic_load_explicit(&enabled, memory_order_relaxed);
    if (value < 0) {
        const char *env = getenv("CRYO_STREAM_TRACE");
        value = env && !strcmp(env, "1");
        /* android_main's QA whitelist predates this trace hook. The script's
         * exact CRYO_STREAM_TRACE=1 line is also honored from its private flag file. */
        if (!value && trace_flag_file()) {
            setenv("CRYO_STREAM_TRACE", "1", 1);
            value = 1;
            void_log("[perf-flags] CRYO_STREAM_TRACE=1 (stream trace enabled)");
        }
        atomic_store_explicit(&enabled, value, memory_order_relaxed);
        if (value) {
            const char *seconds = getenv("CRYO_PCM_DUMP_SEC");
            unsigned long sec = seconds ? strtoul(seconds, NULL, 10) : 0;
            dump_after_ns = sec ? (uint64_t)sec * 1000000000ull : 0;
        }
    }
    return value;
}

static void put(uint32_t kind, uint32_t tid, uint32_t a, uint32_t b, uint32_t c, uint64_t at)
{
    if (!cryo_stream_trace_on()) return;
    uint32_t n = atomic_fetch_add_explicit(&event_count, 1, memory_order_relaxed);
    if (n >= CST_CAPACITY) return;
    if (!trace_epoch) trace_epoch = at;
    events[n] = (cryo_stream_event){ at - trace_epoch, tid, kind, a, b, c, 0 };
}

void cryo_stream_trace_event(uint32_t kind, uint32_t tid, uint32_t a, uint32_t b, uint32_t c)
{
    if (!cryo_stream_trace_on()) return;
    put(kind, tid, a, b, c, monotonic_ns());
}

void cryo_stream_trace_pcm_start(uint32_t tid)
{
    if (!cryo_stream_trace_on()) return;
    uint64_t now = monotonic_ns();
    if (!trace_epoch) trace_epoch = now;
    put(CST_PCM_START, tid, 1, 0, 0, now); /* a=1 marks trace-start estimate, not an audio callback */
}

void cryo_stream_trace_set_system(uint32_t system) { fmod_system = system; }

int cryo_stream_trace_is_fmod_cs(uint32_t cs)
{
    return fmod_system && (cs == fmod_system + 0x39020u || cs == fmod_system + 0x39024u ||
                           cs == fmod_system + 0x39028u);
}

void cryo_stream_trace_sleep_stream(uint32_t tid, uint32_t ms, uint32_t system)
{
    if (!cryo_stream_trace_on()) return;
    fmod_system = system;
    int list_readable = system && void_vm_readable(system + 0x9724u, 4);
    uint32_t sentinel = system + 0x9724u;
    uint32_t node = list_readable ? MEM32(sentinel) : 0;
    if (!list_diagnostic_recorded) {
        list_diagnostic_recorded = 1;
        put(CST_STREAM_LIST, tid, system, node, (uint32_t)list_readable, monotonic_ns());
    }
    if (list_readable) {
        for (unsigned traversed = 0; node && node != sentinel && traversed < 4096; ++traversed) {
            if (!void_vm_readable(node, 12)) break;
            uint32_t next = MEM32(node), stream = MEM32(node + 8);
            if (stream && void_vm_readable(stream + 108, 4)) {
                uint32_t values[4] = { MEM32(stream + 96), MEM32(stream + 100),
                                       MEM32(stream + 104), MEM32(stream + 108) };
                unsigned slot = 0;
                while (slot < last_count && last_streams[slot] != stream) ++slot;
                int changed = slot == last_count;
                if (slot == last_count && last_count < 512) {
                    last_streams[slot] = stream;
                    ++last_count;
                }
                for (unsigned k = 0; k < 4; ++k) if (!changed && last_values[slot][k] != values[k]) changed = 1;
                if (changed) {
                    put(CST_STREAM_POS, tid, stream, values[0], values[1], monotonic_ns());
                    put(CST_STREAM_FILL, tid, stream, values[2], values[3], monotonic_ns());
                    if (slot < 512) memcpy(last_values[slot], values, sizeof values);
                }
            }
            node = next;
        }
    }
    struct timespec cpu = {0};
    if (!clock_gettime(CLOCK_THREAD_CPUTIME_ID, &cpu)) {
        uint64_t ns = (uint64_t)cpu.tv_sec * 1000000000ull + (uint64_t)cpu.tv_nsec;
        put(CST_SLEEP_BEGIN, tid, ms, (uint32_t)ns, (uint32_t)(ns >> 32), monotonic_ns());
    }
}

void cryo_stream_trace_dump(void)
{
    if (!cryo_stream_trace_on() || atomic_exchange_explicit(&dumped, 1, memory_order_acq_rel)) return;
    char *path = void_path_to_host("C:\\Games\\Cryostasis\\userdata\\stream-trace.bin");
    if (!path) {
        atomic_store_explicit(&dumped, 0, memory_order_release);
        void_log("[stream-trace] cannot resolve output path");
        return;
    }
    FILE *file = fopen(path, "wb");
    if (!file) {
        void_log("[stream-trace] cannot open output path (%d)", errno);
        free(path);
        atomic_store_explicit(&dumped, 0, memory_order_release);
        return;
    }
    uint32_t count = atomic_load_explicit(&event_count, memory_order_acquire);
    if (count > CST_CAPACITY) count = CST_CAPACITY;
    uint32_t header[4] = { 0x43535431u, 1u, (uint32_t)sizeof(cryo_stream_event), count };
    int ok = fwrite(header, sizeof header, 1, file) == 1 &&
             fwrite(events, sizeof *events, count, file) == count;
    if (fclose(file)) ok = 0;
    void_log("[stream-trace] wrote %u events (%u bytes) to %s%s", count,
             16u + count * (uint32_t)sizeof *events, path, ok ? "" : " (write failed)");
    free(path);
    if (!ok) atomic_store_explicit(&dumped, 0, memory_order_release);
}

void cryo_stream_trace_maybe_dump(void)
{
    if (dump_after_ns && trace_epoch && monotonic_ns() - trace_epoch >= dump_after_ns)
        cryo_stream_trace_dump();
}
