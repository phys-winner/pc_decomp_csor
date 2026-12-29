/* Long-frame attribution: host work that can stall a frame (file system,
 * shader compilation, texture conversion) adds its time here; a presented
 * frame much longer than usual logs what happened during it as "[hitch]". */
#include "host.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

static const char *const perf_names[VOID_PERF_COUNT] = {
    "open", "map", "find", "read", "compile", "link", "cached-program", "texture",
};

static _Atomic uint64_t perf_ns[VOID_PERF_COUNT], perf_calls[VOID_PERF_COUNT], perf_bytes[VOID_PERF_COUNT];

uint64_t void_perf_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint64_t void_perf_calls(int kind)
{
    return kind >= 0 && kind < VOID_PERF_COUNT ? atomic_load_explicit(&perf_calls[kind], memory_order_relaxed) : 0;
}

void void_perf_add(int kind, uint64_t ns, uint64_t bytes)
{
    if (kind < 0 || kind >= VOID_PERF_COUNT) return;
    if (ns) atomic_fetch_add_explicit(&perf_ns[kind], ns, memory_order_relaxed);
    atomic_fetch_add_explicit(&perf_calls[kind], 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&perf_bytes[kind], bytes, memory_order_relaxed);
}

/* Many calls that took no time worth a clock. */
void void_perf_add_calls(int kind, uint64_t calls, uint64_t bytes)
{
    if (kind < 0 || kind >= VOID_PERF_COUNT) return;
    atomic_fetch_add_explicit(&perf_calls[kind], calls, memory_order_relaxed);
    atomic_fetch_add_explicit(&perf_bytes[kind], bytes, memory_order_relaxed);
}

/* Called after every Present on the render thread. */
void void_perf_frame_end(uint32_t frame)
{
    static uint64_t last_ns, logged;
    static uint64_t base_ns[VOID_PERF_COUNT], base_calls[VOID_PERF_COUNT], base_bytes[VOID_PERF_COUNT];
    uint64_t now = void_perf_now_ns();
    uint64_t wall = last_ns ? now - last_ns : 0;
    last_ns = now;
    uint64_t ns[VOID_PERF_COUNT], calls[VOID_PERF_COUNT], bytes[VOID_PERF_COUNT];
    for (int i = 0; i < VOID_PERF_COUNT; ++i) {
        ns[i] = atomic_load_explicit(&perf_ns[i], memory_order_relaxed) - base_ns[i];
        calls[i] = atomic_load_explicit(&perf_calls[i], memory_order_relaxed) - base_calls[i];
        bytes[i] = atomic_load_explicit(&perf_bytes[i], memory_order_relaxed) - base_bytes[i];
        base_ns[i] += ns[i];
        base_calls[i] += calls[i];
        base_bytes[i] += bytes[i];
    }
    if (wall < 70000000ull || logged >= 400) return;
    ++logged;
    char line[1024];
    int used = snprintf(line, sizeof line, "[hitch] frame %u: %.1f ms;", frame, (double)wall / 1e6);
    for (int i = 0; i < VOID_PERF_COUNT && used < (int)sizeof line - 64; ++i) {
        if (!calls[i]) continue;
        used += snprintf(line + used, sizeof line - (size_t)used, " %s %llu/%.1f ms", perf_names[i],
                         (unsigned long long)calls[i], (double)ns[i] / 1e6);
        if (bytes[i]) used += snprintf(line + used, sizeof line - (size_t)used, "/%.1f MiB", (double)bytes[i] / 1048576.0);
        used += snprintf(line + used, sizeof line - (size_t)used, ";");
    }
    void_log("%s", line);
}

int void_spike_flag;
static _Atomic uint64_t spike_ns[SPIKE_KINDS], spike_n[SPIKE_KINDS];
enum { SPIKE_LOG_CAP = 2000 };

void void_spike_arm(void)
{
    const char *text = getenv("CRYO_SPIKE_TRACE");
    void_spike_flag = text && text[0] == '1' && !text[1];
    if (void_spike_flag) void_log("[spike] on (log >45 ms or >2x median of the last 32 frames, cap %d)", SPIKE_LOG_CAP);
}

void void_spike_add(int kind, uint64_t ns, uint64_t n)
{
    if (!void_spike_flag || (unsigned)kind >= SPIKE_KINDS) return;
    atomic_fetch_add_explicit(&spike_ns[kind], ns, memory_order_relaxed);
    if (n) atomic_fetch_add_explicit(&spike_n[kind], n, memory_order_relaxed);
}

static uint32_t spike_median(const uint32_t *src, unsigned n)
{
    uint32_t a[32];
    for (unsigned i = 0; i < n; ++i) a[i] = src[i];
    for (unsigned i = 1; i < n; ++i) {
        uint32_t v = a[i];
        unsigned j = i;
        while (j && a[j - 1] > v) { a[j] = a[j - 1]; --j; }
        a[j] = v;
    }
    return a[n / 2];
}

static uint64_t spike_delta(_Atomic uint64_t *slot, uint64_t *base)
{
    uint64_t v = atomic_load_explicit(slot, memory_order_relaxed);
    uint64_t d = v - *base;
    *base = v;
    return d;
}

void void_spike_frame(uint32_t frame, uint64_t now, uint32_t draw_ns, uint32_t present_ns,
                      uint32_t acquire_us, uint32_t qpresent_us, uint32_t uploads_kb,
                      uint32_t sets, uint32_t set_ns)
{
    static uint64_t last, lock_base, pipe_ns_b, pipe_n_b, read_ns_b, read_n_b, read_b_b, open_ns_b, open_n_b;
    static uint64_t up_b, sh_b, shn_b, fe_b, fen_b, dr_b;
    static uint32_t hist[32];
    static unsigned hist_n, hist_at, spike_lines;
    uint64_t pipe_ns = spike_delta(&perf_ns[VOID_PERF_PROGRAM_LINK], &pipe_ns_b);
    uint64_t pipe_n = spike_delta(&perf_calls[VOID_PERF_PROGRAM_LINK], &pipe_n_b);
    uint64_t read_ns = spike_delta(&perf_ns[VOID_PERF_FILE_READ], &read_ns_b);
    uint64_t read_n = spike_delta(&perf_calls[VOID_PERF_FILE_READ], &read_n_b);
    uint64_t read_b = spike_delta(&perf_bytes[VOID_PERF_FILE_READ], &read_b_b);
    uint64_t open_ns = spike_delta(&perf_ns[VOID_PERF_FILE_OPEN], &open_ns_b);
    uint64_t open_n = spike_delta(&perf_calls[VOID_PERF_FILE_OPEN], &open_n_b);
    uint64_t up_ns = spike_delta(&spike_ns[SPIKE_UPLOAD], &up_b);
    uint64_t sh_ns = spike_delta(&spike_ns[SPIKE_SHADER], &sh_b);
    uint64_t sh_n = spike_delta(&spike_n[SPIKE_SHADER], &shn_b);
    uint64_t fe_ns = spike_delta(&spike_ns[SPIKE_FENCE], &fe_b);
    uint64_t fe_n = spike_delta(&spike_n[SPIKE_FENCE], &fen_b);
    uint64_t dr_ns = spike_delta(&spike_ns[SPIKE_DRAIN], &dr_b);
    uint64_t lock_now = void_lock_wait_ns(), lock_ns = lock_now - lock_base;
    lock_base = lock_now;
    if (!last) { last = now; return; }
    uint64_t wall = now - last;
    last = now;
    uint32_t us = wall >= 0xffffffffull * 1000ull ? 0xffffffffu : (uint32_t)(wall / 1000ull);
    uint32_t med = hist_n >= 8 ? spike_median(hist, hist_n) : 0;
    hist[hist_at] = us;
    hist_at = (hist_at + 1) & 31u;
    if (hist_n < 32) ++hist_n;
    if (us <= 45000u && !(med && us > med * 2u)) return;
    if (spike_lines >= SPIKE_LOG_CAP) return;
    ++spike_lines;
    /* guest drops present, record (draw), upload (includes reclaim waits) and shader modules.
     * Fence, lock, file and open overlap those and stay in the line as their own fields. */
    uint64_t guest = wall > (uint64_t)present_ns ? wall - present_ns : 0;
    if (guest > draw_ns) guest -= draw_ns; else guest = 0;
    if (guest > up_ns) guest -= up_ns; else guest = 0;
    if (guest > sh_ns) guest -= sh_ns; else guest = 0;
    void_log("[spike] f=%u wall=%.1f med=%.1f guest=%.1f record=%.1f pipe=%llu/%.1f shader=%llu/%.1f up=%uKiB/%.1f read=%llu/%.1fKiB/%.1f open=%llu/%.1f lock=%.1f acq=%.1f pres=%.1f fence=%llu/%.1f drain=%.1f sets=%u/%.2f",
             frame, (double)wall / 1e6, (double)med / 1e3, (double)guest / 1e6, (double)draw_ns / 1e6,
             (unsigned long long)pipe_n, (double)pipe_ns / 1e6, (unsigned long long)sh_n, (double)sh_ns / 1e6,
             uploads_kb, (double)up_ns / 1e6, (unsigned long long)read_n, (double)read_b / 1024.0, (double)read_ns / 1e6,
             (unsigned long long)open_n, (double)open_ns / 1e6, (double)lock_ns / 1e6,
             (double)acquire_us / 1e3, (double)qpresent_us / 1e3, (unsigned long long)fe_n, (double)fe_ns / 1e6,
             (double)dr_ns / 1e6, sets, (double)set_ns / 1e6);
}
