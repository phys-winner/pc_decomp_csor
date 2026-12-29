/* Frame pacing and statistics shared by the native backends.
 *
 * The limiter waits for a deadline with clock_nanosleep and spins the last 150 us (the accepted
 * Android limiter of the former DXVK path, sleep_threshold.inc): a sleep that overshoots by
 * the scheduler's wake-up latency would otherwise miss the display's next vblank.  The cap follows
 * the game's settings at run time (d3d_gl_set_frame_limit, the hook android_main.c calls). */
#include "r10.h"
#include "r10_fps_grid.h"
#include "r10_fps_policy.h"
#include "cryo_playlog.h"
#include <android/choreographer.h>
#include <android/looper.h>
#include <errno.h>
#include <dlfcn.h>
#include <math.h>
#include <stdatomic.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static _Atomic float frame_limit = 60.0f; /* requested player value; 0 follows the active display */
static _Atomic float active_refresh_hz;
static _Atomic uint64_t choreo_vsync_ns, choreo_period_ns, choreo_measured_ns;   /* period as reported, as counted */
static _Atomic unsigned fps_grid_reset = 1;
static uint64_t frame_deadline_ns, frame_period_ns;
static r10_fps_grid fps_grid;
static int fps_mode_rate, fps_mode_divisor;
static int fps_grid_mode = -1;
static pthread_once_t fps_policy_once = PTHREAD_ONCE_INIT;
static pthread_once_t choreo_once = PTHREAD_ONCE_INIT;
static AChoreographer *choreo_instance;

typedef void (*post_vsync_callback_fn)(AChoreographer *, AChoreographer_vsyncCallback, void *);
typedef void (*register_refresh_callback_fn)(AChoreographer *, AChoreographer_refreshRateCallback, void *);
typedef int64_t (*choreo_frame_time_fn)(const AChoreographerFrameCallbackData *);

uint64_t r10_now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}

void d3d_gl_set_frame_limit(float fps)
{
    if (isfinite(fps) && fps >= 0.0f && fps <= 1000.0f) {
        frame_limit = fps;
        atomic_store_explicit(&fps_grid_reset, 1u, memory_order_release);
    }
}

void r10_set_active_refresh(float refresh_hz)
{
    if (isfinite(refresh_hz) && refresh_hz > 0.0f && refresh_hz <= 1000.0f) {
        active_refresh_hz = refresh_hz;
        atomic_store_explicit(&choreo_period_ns, (uint64_t)(1000000000.0 / (double)refresh_hz), memory_order_release);
        atomic_store_explicit(&fps_grid_reset, 1u, memory_order_release);
    }
}

static void fps_policy_load(void)
{
    const char *override = getenv("CRYO_FPS_MODE");
    unsigned mode = 0, divisor = 0;
    if (override && sscanf(override, "%u/%u", &mode, &divisor) == 2 && mode && divisor >= 1 && divisor <= 12) {
        fps_mode_rate = (int)mode;
        fps_mode_divisor = (int)divisor;
    }
}

static void fps_policy_init(void)
{
    pthread_once(&fps_policy_once, fps_policy_load);
}

static int fps_divisor(float refresh, float wanted)
{
    fps_policy_init();
    return r10_fps_divisor_policy(refresh, wanted, fps_mode_rate, fps_mode_divisor);
}

#if __ANDROID_API__ >= 29
static void choreo_post_frame(AChoreographer *choreographer, void *data);
static void choreo_frame_callback(int64_t frame_time_ns, void *data)
{
    AChoreographer *choreographer = (AChoreographer *)data;
    if (frame_time_ns > 0) {
        uint64_t period = atomic_load_explicit(&choreo_period_ns, memory_order_acquire);
        if (!period) {
            uint64_t previous = atomic_load_explicit(&choreo_vsync_ns, memory_order_acquire);
            if (previous && (uint64_t)frame_time_ns > previous)
                period = (uint64_t)frame_time_ns - previous;
        }
        if (period) {
            static r10_vsync_meter meter;
            atomic_store_explicit(&choreo_period_ns, period, memory_order_release);
            atomic_store_explicit(&choreo_measured_ns, r10_vsync_measure(&meter, (uint64_t)frame_time_ns, period), memory_order_release);
        }
        atomic_store_explicit(&choreo_vsync_ns, (uint64_t)frame_time_ns, memory_order_release);
    }
    choreo_post_frame(choreographer, NULL);
}

static void choreo_vsync_callback(const AChoreographerFrameCallbackData *data, void *unused)
{
    static choreo_frame_time_fn get_frame_time;
    if (!get_frame_time) get_frame_time = (choreo_frame_time_fn)dlsym(RTLD_DEFAULT, "AChoreographerFrameCallbackData_getFrameTimeNanos");
    int64_t frame_time_ns = get_frame_time ? get_frame_time(data) : (int64_t)r10_now_ns();
    choreo_frame_callback(frame_time_ns, choreo_instance);
    (void)unused;
}

static void choreo_post_frame(AChoreographer *choreographer, void *unused)
{
    static post_vsync_callback_fn post_vsync;
    if (!post_vsync) post_vsync = (post_vsync_callback_fn)dlsym(RTLD_DEFAULT, "AChoreographer_postVsyncCallback");
    if (post_vsync) post_vsync(choreographer, choreo_vsync_callback, NULL);
    else AChoreographer_postFrameCallback64(choreographer, choreo_frame_callback, choreographer);
    (void)unused;
}

static void choreo_refresh_rate_callback(int64_t period_ns, void *unused)
{
    if (period_ns > 0) {
        atomic_store_explicit(&choreo_period_ns, (uint64_t)period_ns, memory_order_release);
        atomic_store_explicit(&fps_grid_reset, 1u, memory_order_release);
    }
    (void)unused;
}

static void *choreo_thread(void *unused)
{
    static register_refresh_callback_fn register_refresh;
    ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    choreo_instance = AChoreographer_getInstance();
    if (choreo_instance) {
        if (!register_refresh) register_refresh = (register_refresh_callback_fn)dlsym(RTLD_DEFAULT, "AChoreographer_registerRefreshRateCallback");
        if (register_refresh) register_refresh(choreo_instance, choreo_refresh_rate_callback, NULL);
        choreo_post_frame(choreo_instance, NULL);
    }
    for (;;) (void)ALooper_pollOnce(-1, NULL, NULL, NULL);
    return unused;
}

static void choreo_start_once(void)
{
    pthread_t thread;
    if (pthread_create(&thread, NULL, choreo_thread, NULL) == 0) pthread_detach(thread);
}

/* CRYO_FPS_GRID: 1 = the player's setting: frames handed over on the vsync grid, above 75 Hz with repeated presents while the
 * game has time to spare (r10_fps_repeat_step). For measuring 0 = free running, 2 = grid without repeats, 3 = repeats always
 * and at every refresh rate: in a place that cannot reach the limit they cost a fifth of the speed (35.8 instead of 44.0 fps
 * on the realme RMX3851, bios43 at full scale). */
static int fps_grid_enabled(void)
{
    if (fps_grid_mode < 0) {
        const char *value = getenv("CRYO_FPS_GRID");
        fps_grid_mode = value && *value >= '0' && *value <= '3' && !value[1] ? *value - '0' : 1;
    }
    return fps_grid_mode;
}
#endif

float r10_frame_limit(void)
{
    static int loaded;
    if (!loaded) {
        loaded = 1;
        const char *text = getenv("UT3_FPS_LIMIT");
        if (text) {
            char *end;
            float v = strtof(text, &end);
            if (end != text && !*end && isfinite(v) && v >= 0 && v <= 1000) frame_limit = v;
        }
    }
    float wanted = frame_limit, refresh = active_refresh_hz;
    if (!(refresh > 0.0f)) return wanted > 0.0f ? wanted : 60.0f;
    return refresh / (float)fps_divisor(refresh, wanted);
}

int r10_env_int(const char *name, int fallback, int lo, int hi)
{
    const char *text = getenv(name);
    if (!text || !*text) return fallback;
    char *end;
    long v = strtol(text, &end, 10);
    return *end || v < lo || v > hi ? fallback : (int)v;
}

/* FIFO paces at the display rate; a cap below it is the limiter's work.  The swap interval stays 1
 * so a cap at or above the display rate never tears. */
int r10_swap_interval(void) { return 1; }

r10_scene_area_t r10_area;

/* BIOSHOCK_R10_DEBUG bit 32768 keeps whole targets (A/B of the scene area). */
void r10_scene_area(uint32_t w, uint32_t h, uint32_t full_w, uint32_t full_h)
{
    static int off = -1;
    if (off < 0) { const char *e = getenv("BIOSHOCK_R10_DEBUG"); off = e && (atoi(e) & 32768) ? 1 : 0; }
    if (off || w >= full_w || h >= full_h) w = h = full_w = full_h = 0;
    r10_area.w = w; r10_area.h = h; r10_area.full_w = full_w; r10_area.full_h = full_h;
}

/* A whole copy between full-size targets while the scaled scene draws needs only the scene area: the game
 * copies its depth buffer twice per frame, 1.75 ms each at 2400x1080 on the Adreno 618. */
const uint32_t *r10_area_copy_box(const r10_resource *dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z,
                                  const r10_resource *src, uint32_t src_sub, const uint32_t *box, uint32_t out[6])
{
    if (box || !r10_area.w || x || y || z || src_sub || dst_sub || src->desc.width != r10_area.full_w ||
        src->desc.height != r10_area.full_h || dst->desc.width != r10_area.full_w || dst->desc.height != r10_area.full_h)
        return box;
    out[0] = 0; out[1] = 0; out[2] = 0; out[3] = r10_area.w; out[4] = r10_area.h; out[5] = 1;
    return out;
}

/* The game's own cap (bioshock_tweaks.c): 60 FPS while a cutscene runs, 0 otherwise. */
extern float void_bioshock_frame_cap(void) __attribute__((weak));

static void fps_wait_until(uint64_t target, uint64_t now)
{
    if (now >= target) return;
    const uint64_t spin = 150000;
    if (target - now > spin) {
        uint64_t wake = target - spin;
        struct timespec deadline = { (time_t)(wake / 1000000000ull), (long)(wake % 1000000000ull) };
        void_blocking_begin();
        int error;
        do { error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL); } while (error == EINTR);
        void_blocking_end();
    }
    while ((now = r10_now_ns()) < target) __asm__ volatile("yield");
}

/* How often the frame that was just paced goes to the display. Above 75 Hz each frame of a lower limit is presented once per
 * refresh, so the queue of the display does the pacing: with a pause of a refresh between two pictures the panel of the
 * realme RMX3851 rests at 90 and 120 Hz and shows every second or third of them one refresh late, although Android got
 * them in time (45 and 40 fps: a third of the frames stayed for the wanted number of refreshes). At 60 Hz it does not. */
static unsigned present_count = 1;
unsigned r10_present_count(void) { return present_count; }

/* can_repeat: the renderer presents a frame r10_present_count() times. */
uint64_t r10_pace_frame(int can_repeat)
{
    present_count = 1;
    float fps = r10_frame_limit();
    float cap = void_bioshock_frame_cap ? void_bioshock_frame_cap() : 0.0f;
    if (cap > 0.0f && fps > cap) fps = cap;
    if (!(fps > 0.0f)) { frame_deadline_ns = 0; return r10_now_ns(); }
    float refresh = active_refresh_hz;
    int divisor = fps_divisor(refresh, fps);
    uint64_t now = r10_now_ns();
    /* At one frame per refresh the swap itself is the pacing wait: do not add a software frame of latency. */
    if (divisor <= 1) { frame_deadline_ns = 0; return now; }
#if __ANDROID_API__ >= 29
    if (can_repeat && fps_grid_enabled() && divisor <= 4 && fps_grid_mode == 3) {
        present_count = (unsigned)divisor;
        frame_deadline_ns = 0;
        return now;
    }
    if (fps_grid_enabled()) {
        pthread_once(&choreo_once, choreo_start_once);
        uint64_t vsync = atomic_load_explicit(&choreo_vsync_ns, memory_order_acquire);
        uint64_t grid_period = atomic_load_explicit(&choreo_measured_ns, memory_order_acquire);
        if (vsync && grid_period && now >= vsync && now - vsync <= UINT64_C(200000000)) {
            if (atomic_exchange_explicit(&fps_grid_reset, 0u, memory_order_acq_rel)) fps_grid.valid = 0;
            uint64_t target = r10_fps_grid_deadline(&fps_grid, now, vsync, grid_period, (unsigned)divisor);
            if (can_repeat && divisor <= 4 && fps_grid_mode == 1 && refresh > 75.0f) {
                static r10_fps_repeat repeat;
                int before = repeat.on;
                if (r10_fps_repeat_step(&repeat, now, target, grid_period * (unsigned)divisor)) present_count = (unsigned)divisor;
                if (before != repeat.on && r10_fps_diag_enabled())
                    R10_LOG("[fps] repeated presents %s, next pause %.0f s", repeat.on ? "on" : "off", (double)repeat.pause_ns / 1e9);
            }
            fps_wait_until(target, now);
            frame_deadline_ns = 0;
            return target;
        }
    }
#endif
    /* No recent choreographer callback (screen off/mode transition) or CRYO_FPS_GRID=0: old free-running fallback. */
    uint64_t period = (uint64_t)(1000000000.0 / (double)fps);
    if (period != frame_period_ns || !frame_deadline_ns || now >= frame_deadline_ns + period) {
        frame_deadline_ns = now;
        frame_period_ns = period;
    }
    uint64_t target = frame_deadline_ns;
    fps_wait_until(target, now);
    frame_deadline_ns = target + period;
    if (now >= frame_deadline_ns + period) frame_deadline_ns = now + period;
    return target;
}

extern int void_bioshock_anisotropy_level(void) __attribute__((weak));

/* "16x anisotropic filtering" of garamond13's BioshockGraphicalUpgrade (an idea, no code): a level of
 * 4, 8 or 16 makes every sampler with linear minification and magnification that is not a comparison
 * (shadow) sampler anisotropic (D3D10_FILTER_ANISOTROPIC, trilinear), at least at that level. 0 keeps
 * the game's own samplers (this profile's LevelOfAnisotropy and UseTrilinear). */
uint32_t r10_sampler_filter(const r10_sampler_desc *sd, uint32_t *max_anisotropy)
{
    uint32_t f = sd->filter, a = sd->max_anisotropy ? sd->max_anisotropy : 1;
    int level = void_bioshock_anisotropy_level ? void_bioshock_anisotropy_level() : 0;
    if (level > 1 && !(f & 0x80) && (f & 0x14) == 0x14) {
        static int logged;
        if (!logged) {
            logged = 1;
            R10_LOG("anisotropy %dx for the game's linear samplers (first: filter %#x, %u)", level, f, a);
        }
        f = 0x55;
        if (a < (uint32_t)level) a = (uint32_t)level;
    }
    *max_anisotropy = a > 16 ? 16 : a;
    return f;
}

static uint32_t f32_bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

void r10_fsr_constants(uint32_t easu[16], uint32_t rcas[4], float vw, float vh, float iw, float ih, float ow, float oh,
                       float sharpness)
{
    /* ffx_fsr1.h FsrEasuCon */
    easu[0] = f32_bits(vw / ow); easu[1] = f32_bits(vh / oh);
    easu[2] = f32_bits(0.5f * vw / ow - 0.5f); easu[3] = f32_bits(0.5f * vh / oh - 0.5f);
    easu[4] = f32_bits(1.0f / iw); easu[5] = f32_bits(1.0f / ih);
    easu[6] = f32_bits(1.0f / iw); easu[7] = f32_bits(-1.0f / ih);
    easu[8] = f32_bits(-1.0f / iw); easu[9] = f32_bits(2.0f / ih);
    easu[10] = f32_bits(1.0f / iw); easu[11] = f32_bits(2.0f / ih);
    easu[12] = f32_bits(0.0f); easu[13] = f32_bits(4.0f / ih);
    /* Not read by FsrEasuF: the last texel of the input region for the fetch callbacks (android/render10). */
    easu[14] = vw >= 1.0f ? (uint32_t)vw - 1u : 0u;
    easu[15] = vh >= 1.0f ? (uint32_t)vh - 1u : 0u;
    /* FsrRcasCon: the float kernel reads con.x = 2^-sharpness */
    rcas[0] = f32_bits(exp2f(-sharpness)); rcas[1] = rcas[2] = rcas[3] = 0;
}

int r10_upscale_available(void)
{
    return r10_dev && r10_dev->be && r10_dev->be->upscale && r10_dev->be->upscale(r10_dev, NULL, 0, 0, 0.0f);
}

int r10_upscale_scene(uint32_t sw, uint32_t sh)
{
    if (!r10_dev || !r10_dev->be || !r10_dev->be->upscale || !r10_dev->backbuffer || !sw || !sh) return 0;
    return r10_dev->be->upscale(r10_dev, r10_dev->backbuffer, sw, sh, 0.2f);
}

void r10_fit(uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh, int32_t *x, int32_t *y, int32_t *w, int32_t *h)
{
    if (!sw || !sh || !dw || !dh) { *x = *y = 0; *w = (int32_t)dw; *h = (int32_t)dh; return; }
    uint64_t a = (uint64_t)dw * sh, b = (uint64_t)dh * sw;
    if (a > b) {   /* window wider than the image: bars left and right */
        *h = (int32_t)dh;
        *w = (int32_t)((uint64_t)dh * sw / sh);
    } else {
        *w = (int32_t)dw;
        *h = (int32_t)((uint64_t)dw * sh / sw);
    }
    /* Within one percent the picture fills the window (the render size follows the display). */
    if (*w >= (int32_t)(dw - dw / 100) && *h >= (int32_t)(dh - dh / 100)) { *w = (int32_t)dw; *h = (int32_t)dh; }
    *x = ((int32_t)dw - *w) / 2;
    *y = ((int32_t)dh - *h) / 2;
}

void r10_window_size(uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh, int32_t *w, int32_t *h)
{
    int32_t x, y, vw, vh;
    *w = *h = 0;
    if (!sw || !sh || !dw || !dh) return;
    r10_fit(sw, sh, dw, dh, &x, &y, &vw, &vh);
    if (vw <= (int32_t)sw || vh <= (int32_t)sh) return;
    /* The bars keep their share of the panel; an even number of extra pixels keeps the picture on whole pixels. */
    *w = (int32_t)(sw + 2 * (((uint64_t)x * sw + (uint32_t)vw / 2) / (uint32_t)vw));
    *h = (int32_t)(sh + 2 * (((uint64_t)y * sh + (uint32_t)vh / 2) / (uint32_t)vh));
}

extern void void_android_frame_presented(void) __attribute__((weak));
extern void void_android_load_ready(void) __attribute__((weak));

/* Statistics every 600 frames or 5 s, in the format of the GLES path's [gl] line. "ms cpu" is the presenting
 * thread's own CPU time; -1 when the interval began on another thread (a garbage difference before). */
extern void void_cryo_note_draws(unsigned draws);

static int fps_u64_compare(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static int fps_diag = -1, fps_actual_timestamps;
static uint64_t fps_last_sample, fps_last_log, fps_samples[2048];
static unsigned fps_sample_count, fps_sample_head;

int r10_fps_diag_enabled(void)
{
    if (fps_diag < 0) {
        const char *diag = getenv("CRYO_FPS_DIAG"), *bench = getenv("CRYO_PERF_BENCH");
        fps_diag = (diag && !strcmp(diag, "1")) || (bench && !strcmp(bench, "1"));
    }
    return fps_diag;
}

static void fps_add_interval(uint64_t ns)
{
    fps_samples[fps_sample_head] = ns;
    fps_sample_head = (fps_sample_head + 1u) % (unsigned)(sizeof fps_samples / sizeof fps_samples[0]);
    if (fps_sample_count < sizeof fps_samples / sizeof fps_samples[0]) ++fps_sample_count;
}

void r10_fps_record_actual_timestamp(uint64_t timestamp_ns)
{
    if (!r10_fps_diag_enabled() || !timestamp_ns) return;
    if (!fps_actual_timestamps) {
        fps_actual_timestamps = 1;
        fps_sample_count = fps_sample_head = 0;
        fps_last_sample = fps_last_log = timestamp_ns;
        return;
    }
    if (timestamp_ns > fps_last_sample) {
        fps_add_interval(timestamp_ns - fps_last_sample);
        fps_last_sample = timestamp_ns;
    } else if (fps_last_sample - timestamp_ns > UINT64_C(1000000000)) {
        fps_last_sample = timestamp_ns;     /* the one before was a time in the future: it must not block all others */
    }
}

static void fps_measure_present(uint64_t now)
{
    if (!r10_fps_diag_enabled()) return;
    if (!fps_actual_timestamps) {
        if (fps_last_sample && now > fps_last_sample) fps_add_interval(now - fps_last_sample);
        fps_last_sample = now;
        if (!fps_last_log) fps_last_log = now;
    }
    if (!fps_last_log || now < fps_last_log || now - fps_last_log < UINT64_C(5000000000) || !fps_sample_count) return;
    uint64_t ordered[2048], total = 0;
    unsigned oldest = (fps_sample_head + (unsigned)(sizeof fps_samples / sizeof fps_samples[0]) - fps_sample_count) % (unsigned)(sizeof fps_samples / sizeof fps_samples[0]);
    for (unsigned i = 0; i < fps_sample_count; ++i) {
        ordered[i] = fps_samples[(oldest + i) % (unsigned)(sizeof fps_samples / sizeof fps_samples[0])];
        total += ordered[i];
    }
    qsort(ordered, fps_sample_count, sizeof ordered[0], fps_u64_compare);
    float refresh = active_refresh_hz, wanted = frame_limit;
    int divisor = fps_divisor(refresh, wanted > 0 ? wanted : refresh);
    double share = 0.0;
    if (refresh > 0.0f) {
        unsigned exact = 0;
        for (unsigned i = 0; i < fps_sample_count; ++i)
            if (llround((double)ordered[i] * (double)refresh / 1e9) == divisor) ++exact;
        share = 100.0 * exact / fps_sample_count;
    }
    unsigned p50 = (fps_sample_count - 1u) / 2u;
    unsigned p95 = (fps_sample_count - 1u) * 95u / 100u;
    unsigned p99 = (fps_sample_count - 1u) * 99u / 100u;
    R10_LOG("[fps] wanted=%.0f active=%.3f divisor=%d frames=%u mean=%.3fms p50=%.3fms p95=%.3fms p99=%.3fms n-refresh=%.1f%% (%s) vsync=%.3fms",
        wanted, refresh, divisor, fps_sample_count, (double)total / fps_sample_count / 1e6,
        ordered[p50] / 1e6, ordered[p95] / 1e6, ordered[p99] / 1e6, share,
        fps_actual_timestamps ? "actual present timestamps" : "swap intervals",
        (double)atomic_load_explicit(&choreo_measured_ns, memory_order_relaxed) / 1e6);
    fps_sample_count = fps_sample_head = 0;
    fps_last_log = now;
}

void r10_frame_presented(r10_device *d, const char *backend)
{
    if (d) void_cryo_note_draws(d->stats.draws);
    if (void_android_frame_presented) void_android_frame_presented();
    static uint64_t start_ns, start_frame, cpu_start_ns, draws, maps, updates, submits, wait_us, gpu_us, gpu_frames, query_us, submit_us, status_us, sets, set_writes, draw_ns, set_ns, present_ns, acquire_us, qpresent_us;
    static uint64_t rng_allocs, rng_alloc_b, rng_copy_b, rng_switches, rng_waits, rng_wait_us, rng_swap_us;
    static pid_t cpu_tid;   /* the thread whose CPU clock cpu_start_ns read: guest threads can take turns presenting */
    uint64_t now = r10_now_ns();
    fps_measure_present(now);
    if (void_spike_flag)
        void_spike_frame((uint32_t)d->frame, now, d->stats.draw_ns, d->stats.present_ns, d->stats.acquire_us,
                         d->stats.queue_present_us, d->stats.uploads_kb, d->stats.sets, d->stats.set_ns);
    struct timespec cpu;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &cpu);
    uint64_t cpu_ns = (uint64_t)cpu.tv_sec * 1000000000ull + (uint64_t)cpu.tv_nsec;
    pid_t tid = gettid();
    if (cryo_pl_frame) {
        static uint32_t pl_pipelines;             /* stats.pipelines counts the whole session */
        cryo_pl_frame_stats stats = {
            .now_ns = now, .cpu_ns = cpu_ns, .frame = d->frame,
            .draws = d->stats.draws, .passes = d->stats.passes, .pipelines = d->stats.pipelines - pl_pipelines,
            .uploads_kb = d->stats.uploads_kb, .submits = d->stats.submits, .gpu_frames = d->stats.gpu_frames,
            .draw_ns = d->stats.draw_ns, .present_ns = d->stats.present_ns, .wait_us = d->stats.wait_us,
            .acquire_us = d->stats.acquire_us, .qpresent_us = d->stats.queue_present_us,
            .submit_us = d->stats.submit_us, .query_us = d->stats.query_wait_us, .status_us = d->stats.status_us,
            .gpu_us = d->stats.gpu_us, .backend = backend
        };
        pl_pipelines = d->stats.pipelines;
        cryo_pl_frame(&stats);
    }
    draws += d->stats.draws; maps += d->stats.maps; updates += d->stats.updates; submits += d->stats.submits; wait_us += d->stats.wait_us; gpu_us += d->stats.gpu_us; gpu_frames += d->stats.gpu_frames; query_us += d->stats.query_wait_us; submit_us += d->stats.submit_us; status_us += d->stats.status_us; sets += d->stats.sets; set_writes += d->stats.set_writes; draw_ns += d->stats.draw_ns; set_ns += d->stats.set_ns; present_ns += d->stats.present_ns; acquire_us += d->stats.acquire_us; qpresent_us += d->stats.queue_present_us;
    {
        uint64_t a, ab, cb, sw, w, wu, su;
        r10_gles_ring_take(&a, &ab, &cb, &sw, &w, &wu, &su);
        rng_allocs += a; rng_alloc_b += ab; rng_copy_b += cb; rng_switches += sw; rng_waits += w; rng_wait_us += wu; rng_swap_us += su;
    }
    uint64_t frames = d->frame - start_frame;
    if (!start_ns || frames >= 600 || now - start_ns >= 5000000000ull) {
        if (start_ns && frames) {
            double dt = (double)(now - start_ns) / 1e9;
            R10_LOG("%s frame %llu: %.1f fps; per frame %.2f ms wall, %.2f ms cpu, %.0f draws, %.0f maps, %.0f updates, %u passes, "
                    "%u pipelines, %u KiB uploaded, %.1f submits (%.2f ms), %.2f ms waits (acquire %.2f, present %.2f), %.2f ms query waits, %.2f ms fence status, %.1f sets (%.1f writes, %.2f ms), draws %.2f ms, present %.2f ms, %.2f ms gpu; shaders %u (%u in library), compiles %u (%u missing, %u by fallback); engine lookups %u by cache identity, %u by record, %u missing (%u by fallback), ShaderCache.pcs10 loads skipped %u, from Direct3D bytecode %u"
                    " ring allocs=%.1f alloc=%.2fMB copy=%.2fMB waits=%.2f wait_ms=%.2f swap_ms=%.2f switches=%.2f", backend, (unsigned long long)d->frame, frames / dt, 1000.0 * dt / frames,
                    tid == cpu_tid && cpu_ns >= cpu_start_ns ? (double)(cpu_ns - cpu_start_ns) / 1e6 / frames : -1.0,
                    (double)draws / frames, (double)maps / frames,
                    (double)updates / frames, d->stats.passes, d->stats.pipelines, d->stats.uploads_kb, (double)submits / frames, (double)submit_us / 1000.0 / frames,
                    (double)wait_us / 1000.0 / frames, (double)acquire_us / 1000.0 / frames, (double)qpresent_us / 1000.0 / frames, (double)query_us / 1000.0 / frames, (double)status_us / 1000.0 / frames, (double)sets / frames, (double)set_writes / frames, (double)set_ns / 1e6 / frames, (double)draw_ns / 1e6 / frames, (double)present_ns / 1e6 / frames, gpu_frames ? (double)gpu_us / 1000.0 / gpu_frames : 0.0,
                    d->shader_stats.created, d->shader_stats.found, d->shader_stats.compiles, d->shader_stats.compile_misses, d->shader_stats.compile_fallbacks,
                    d->shader_stats.native_identity, d->shader_stats.native_record, d->shader_stats.native_misses,
                    d->shader_stats.native_fallbacks, d->shader_stats.cache_loads_skipped, d->shader_stats.from_dxbc,
                    (double)rng_allocs / frames, (double)rng_alloc_b / 1048576.0 / frames, (double)rng_copy_b / 1048576.0 / frames,
                    (double)rng_waits / frames, (double)rng_wait_us / 1000.0 / frames, (double)rng_swap_us / 1000.0 / frames,
                    (double)rng_switches / frames);
        }
        r10_gles_ring_report(d->frame, start_ns ? frames : 0, rng_allocs, rng_alloc_b, rng_copy_b);
        start_ns = now;
        start_frame = d->frame;
        cpu_start_ns = cpu_ns;
        cpu_tid = tid;
        draws = maps = updates = submits = wait_us = gpu_us = gpu_frames = query_us = submit_us = status_us = sets = set_writes = draw_ns = set_ns = present_ns = acquire_us = qpresent_us = 0;
        rng_allocs = rng_alloc_b = rng_copy_b = rng_switches = rng_waits = rng_wait_us = rng_swap_us = 0;
    }
    d->stats.draws = d->stats.maps = d->stats.updates = d->stats.submits = d->stats.wait_us = d->stats.gpu_us = d->stats.gpu_frames = d->stats.query_wait_us = d->stats.submit_us = d->stats.status_us = d->stats.sets = d->stats.set_writes = d->stats.draw_ns = d->stats.set_ns = d->stats.present_ns = d->stats.acquire_us = d->stats.queue_present_us = 0;
    d->stats.passes = 0;
    d->stats.uploads_kb = 0;
}
