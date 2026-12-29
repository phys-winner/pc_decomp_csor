/* Surface lifecycle and ordinary Win32 input; no game addresses are patched here. */
#ifdef UT3_ANDROID_APP
#define _GNU_SOURCE
#include "host.h"
#include "cryo_playlog.h"
#include "input.h"
#include <sys/system_properties.h>
#include <aaudio/AAudio.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <errno.h>
#include <dlfcn.h>
#include <jni.h>
#include <android/asset_manager_jni.h>
#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>

int ut3_game_main(const char *, const char *, const char *, int);
static ANativeWindow *window;
static pthread_mutex_t window_lock = PTHREAD_MUTEX_INITIALIZER;
static void update_guest_clock(void);
static pthread_cond_t window_cond = PTHREAD_COND_INITIALIZER;
static uint32_t window_serial, window_acked;
static int display_width, display_height, game_started;
static float selected_fps = 60;
static int benchmark_start;
static int game_result = INT_MIN, frame_ready;
static uint64_t pause_state;
static float pointer_remainder_x, pointer_remainder_y;
static char game_dir[1024], data_dir[1024], image_dir[1024];
static JavaVM *crypto_vm;
static jclass crypto_class;
static jmethodID crypto_transform, crypto_adapter_mac;
static jclass settings_class;
static jmethodID settings_callback, warm_progress_callback;
static _Atomic int warm_ui_ready;
extern void ut3_openal_pause(int paused) __attribute__((weak));
extern void ut3_openal_log_stats(void) __attribute__((weak));
extern void ut3_adpf_cancel(int blocked);
extern void ut3_adpf_thread_close(void);
extern void ut3_adpf_set_target(float fps);
extern void d3d_gl_set_frame_limit(float fps) __attribute__((weak));
extern void r10_set_active_refresh(float refresh_hz) __attribute__((weak));
extern float r10_frame_limit(void) __attribute__((weak));

static int crypto_exception(JNIEnv *env)
{
    if (!(*env)->ExceptionCheck(env)) return 0;
    (*env)->ExceptionClear(env);
    return 1;
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    JNIEnv *env = NULL;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;
    jclass local = (*env)->FindClass(env, "org/cryostasis/port/PortCrypto");
    int failed = crypto_exception(env);
    if (!local || failed) return JNI_ERR;
    crypto_class = (jclass)(*env)->NewGlobalRef(env, local);
    (*env)->DeleteLocalRef(env, local);
    failed = crypto_exception(env);
    if (!crypto_class || failed) return JNI_ERR;
    crypto_transform = (*env)->GetStaticMethodID(env, crypto_class, "transform", "(Z[B[B[B)[[B");
    failed = crypto_exception(env);
    if (!failed && crypto_transform)
        crypto_adapter_mac = (*env)->GetStaticMethodID(env, crypto_class, "getAdapterMacHex", "()Ljava/lang/String;");
    failed |= crypto_exception(env);
    if (!crypto_transform || !crypto_adapter_mac || failed) {
        (*env)->DeleteGlobalRef(env, crypto_class); crypto_class = NULL;
        return JNI_ERR;
    }
    crypto_vm = vm;
    return JNI_VERSION_1_6;
}

JNIEXPORT void JNICALL JNI_OnUnload(JavaVM *vm, void *reserved)
{
    (void)reserved;
    JNIEnv *env = NULL;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK) {
        if (crypto_class) (*env)->DeleteGlobalRef(env, crypto_class);
        if (settings_class) (*env)->DeleteGlobalRef(env, settings_class);
    }
    settings_class = NULL; settings_callback = warm_progress_callback = NULL;
    crypto_class = NULL; crypto_vm = NULL;
}

int void_cryo_warm_ui_is_ready(void)
{
    return atomic_load_explicit(&warm_ui_ready, memory_order_acquire);
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeWarmUiReady(JNIEnv *env, jclass type)
{
    (void)env; (void)type;
    atomic_store_explicit(&warm_ui_ready, 1, memory_order_release);
}

void void_cryo_warm_progress(uint32_t done, uint32_t total, int visible)
{
    if (!crypto_vm || !settings_class || !warm_progress_callback) return;
    JNIEnv *env = NULL;
    int attached = 0;
    jint status = (*crypto_vm)->GetEnv(crypto_vm, (void **)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*crypto_vm)->AttachCurrentThread(crypto_vm, &env, NULL) != JNI_OK) return;
        attached = 1;
    } else if (status != JNI_OK) return;
    (*env)->CallStaticVoidMethod(env, settings_class, warm_progress_callback, (jint)done, (jint)total, (jint)visible);
    crypto_exception(env);
    if (attached) (*crypto_vm)->DetachCurrentThread(crypto_vm);
}

int void_android_port_setting(const char *key, const char *value, char *out, size_t cap)
{
    if (!out || !cap) return EINVAL;
    out[0] = 0;
    if (!key || strnlen(key, 65) > 64 || (value && strnlen(value, 129) > 128)) return EINVAL;
    if (!crypto_vm || !settings_class || !settings_callback) return ENOSYS;
    JNIEnv *env = NULL;
    int attached = 0, error = EINVAL;
    jint status = (*crypto_vm)->GetEnv(crypto_vm, (void **)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*crypto_vm)->AttachCurrentThread(crypto_vm, &env, NULL) != JNI_OK) return EIO;
        attached = 1;
    } else if (status != JNI_OK) return EIO;
    jstring name = (*env)->NewStringUTF(env, key), input = NULL, result = NULL;
    if (!name || crypto_exception(env)) { error = ENOMEM; goto cleanup; }
    if (value) {
        input = (*env)->NewStringUTF(env, value);
        if (!input || crypto_exception(env)) { error = ENOMEM; goto cleanup; }
    }
    result = (jstring)(*env)->CallStaticObjectMethod(env, settings_class, settings_callback, name, input);
    if (crypto_exception(env) || !result) goto cleanup;
    const char *text = (*env)->GetStringUTFChars(env, result, NULL);
    if (!text || crypto_exception(env)) { error = ENOMEM; goto cleanup; }
    size_t bytes = strlen(text);
    if (bytes >= cap) error = EOVERFLOW;
    else { memcpy(out, text, bytes + 1); error = 0; }
    (*env)->ReleaseStringUTFChars(env, result, text);
cleanup:
    if (result) (*env)->DeleteLocalRef(env, result);
    if (input) (*env)->DeleteLocalRef(env, input);
    if (name) (*env)->DeleteLocalRef(env, name);
    crypto_exception(env);
    if (attached) (*crypto_vm)->DetachCurrentThread(crypto_vm);
    return error;
}

static void crypto_wipe_array(JNIEnv *env, jbyteArray array)
{
    static const jbyte zeros[4096];
    if (!array) return;
    jsize size = (*env)->GetArrayLength(env, array);
    if (crypto_exception(env)) return;
    for (jsize offset = 0; offset < size;) {
        jsize count = size - offset < (jsize)sizeof zeros ? size - offset : (jsize)sizeof zeros;
        (*env)->SetByteArrayRegion(env, array, offset, count, zeros);
        if (crypto_exception(env)) return;
        offset += count;
    }
}

/* crypt32.c has already copied all guest inputs and released the machine.
 * Only native heap arrays cross this JNI boundary. Never enter the VM here. */
int void_android_crypt(int protect, const uint8_t *input, uint32_t input_bytes,
    const uint8_t *entropy, uint32_t entropy_bytes, const uint8_t *description, uint32_t description_bytes,
    uint8_t **output, uint32_t *output_bytes, uint8_t **output_description, uint32_t *output_description_bytes)
{
    if (!crypto_vm || !crypto_class || !crypto_transform) return 50;
    if (input_bytes > (1u << 20) || entropy_bytes > (1u << 20) || description_bytes > 8192u) return 87;
    *output = NULL; *output_description = NULL; *output_bytes = *output_description_bytes = 0;
    JNIEnv *env = NULL; int attached = 0, error = 13;
    jint status = (*crypto_vm)->GetEnv(crypto_vm, (void **)&env, JNI_VERSION_1_6);
    if (status == JNI_EDETACHED) {
        if ((*crypto_vm)->AttachCurrentThread(crypto_vm, &env, NULL) != JNI_OK) return 31;
        attached = 1;
    } else if (status != JNI_OK) return 31;
    jbyteArray arrays[3] = {NULL, NULL, NULL}, result_data = NULL, result_description = NULL;
    jobjectArray result = NULL;
    uint8_t *data = NULL, *descr = NULL;
    uint32_t sizes[3] = {input_bytes, entropy_bytes, description_bytes};
    const uint8_t *sources[3] = {input, entropy, description};
    for (int i = 0; i < 3; ++i) {
        arrays[i] = (*env)->NewByteArray(env, (jsize)sizes[i]);
        if (!arrays[i] || crypto_exception(env)) { error = 8; goto cleanup; }
        if (sizes[i]) (*env)->SetByteArrayRegion(env, arrays[i], 0, (jsize)sizes[i], (const jbyte *)sources[i]);
        if (crypto_exception(env)) goto cleanup;
    }
    result = (jobjectArray)(*env)->CallStaticObjectMethod(env, crypto_class, crypto_transform,
        protect ? JNI_TRUE : JNI_FALSE, arrays[0], arrays[1], arrays[2]);
    if (crypto_exception(env) || !result || (*env)->GetArrayLength(env, result) != 2) goto cleanup;
    result_data = (jbyteArray)(*env)->GetObjectArrayElement(env, result, 0);
    if (crypto_exception(env) || !result_data) goto cleanup;
    result_description = (jbyteArray)(*env)->GetObjectArrayElement(env, result, 1);
    if (crypto_exception(env) || !result_data || !result_description) goto cleanup;
    jsize size = (*env)->GetArrayLength(env, result_data), descr_size = (*env)->GetArrayLength(env, result_description);
    if (crypto_exception(env) || size < 0 || size > (1 << 20) || descr_size < 0 || descr_size > 8192 || (descr_size & 1)) goto cleanup;
    data = malloc(size ? (size_t)size : 1); descr = malloc(descr_size ? (size_t)descr_size : 1);
    if (!data || !descr) { error = 8; goto cleanup; }
    if (size) (*env)->GetByteArrayRegion(env, result_data, 0, size, (jbyte *)data);
    if (crypto_exception(env)) goto cleanup;
    if (descr_size) (*env)->GetByteArrayRegion(env, result_description, 0, descr_size, (jbyte *)descr);
    if (crypto_exception(env)) goto cleanup;
    *output = data; *output_bytes = (uint32_t)size;
    *output_description = descr; *output_description_bytes = (uint32_t)descr_size;
    data = descr = NULL; error = 0;
cleanup:
    crypto_exception(env);
    if (data) { volatile uint8_t *p = data; for (jsize i = 0; i < size; ++i) p[i] = 0; free(data); }
    if (descr) { volatile uint8_t *p = descr; for (jsize i = 0; i < descr_size; ++i) p[i] = 0; free(descr); }
    crypto_wipe_array(env, result_data); crypto_wipe_array(env, result_description);
    if (result_data) (*env)->DeleteLocalRef(env, result_data);
    if (result_description) (*env)->DeleteLocalRef(env, result_description);
    if (result) (*env)->DeleteLocalRef(env, result);
    for (int i = 0; i < 3; ++i) if (arrays[i]) { crypto_wipe_array(env, arrays[i]); (*env)->DeleteLocalRef(env, arrays[i]); }
    crypto_exception(env);
    if (attached) (*crypto_vm)->DetachCurrentThread(crypto_vm);
    return error;
}

static int crypto_set_adapter_identity(JNIEnv *env)
{
    if (!crypto_class || !crypto_adapter_mac) return EINVAL;
    jstring identity = (jstring)(*env)->CallStaticObjectMethod(env, crypto_class, crypto_adapter_mac);
    if (crypto_exception(env) || !identity) return EINVAL;
    const char *value = (*env)->GetStringUTFChars(env, identity, NULL);
    int error = 0;
    int failed = crypto_exception(env);
    if (!value || failed) error = ENOMEM;
    else {
        if (strlen(value) != 12 || strspn(value, "0123456789abcdefABCDEF") != 12) error = EINVAL;
        else if (setenv("UT3_ADAPTER_MAC", value, 1)) error = errno;
        (*env)->ReleaseStringUTFChars(env, identity, value);
    }
    (*env)->DeleteLocalRef(env, identity);
    return error;
}

uint64_t void_audio_pause_state(void) { return __atomic_load_n(&pause_state, __ATOMIC_ACQUIRE); }
/* Intervals between presented frames for the launcher's FPS counter with every renderer: the newest FRAME_TIMES of them in microseconds. One
 * presenting thread writes (GLES render thread or DXVK's presenter); the UI thread copies them. */
#define FRAME_TIMES 304u
static uint32_t frame_times_us[FRAME_TIMES];
static uint64_t frame_intervals;

void void_android_frame_presented(void)
{
    if (!__atomic_exchange_n(&frame_ready, 1, __ATOMIC_ACQ_REL)) void_crash_marker_presented();
    static uint64_t last_audio_stats, last_present;
    uint64_t now = void_monotonic_ns();
    if (last_present) {
        uint64_t us = (now - last_present) / 1000u, n = __atomic_load_n(&frame_intervals, __ATOMIC_RELAXED);
        __atomic_store_n(&frame_times_us[n % FRAME_TIMES], us > UINT32_MAX ? UINT32_MAX : (uint32_t)us, __ATOMIC_RELAXED);
        __atomic_store_n(&frame_intervals, n + 1, __ATOMIC_RELEASE);
    }
    last_present = now;
    if (ut3_openal_log_stats && now - last_audio_stats >= UINT64_C(5000000000)) {
        last_audio_stats = now;
        ut3_openal_log_stats();
    }
}

/* GL_RENDERER and GL_VERSION of the OpenGL ES renderer's context (d3d9_gl.c), for the FPS counter. */
static char gpu_renderer[128], gpu_version[160];
static pthread_mutex_t gpu_strings_lock = PTHREAD_MUTEX_INITIALIZER;

void void_android_gpu_strings(const char *renderer, const char *version)
{
    pthread_mutex_lock(&gpu_strings_lock);
    snprintf(gpu_renderer, sizeof gpu_renderer, "%s", renderer ? renderer : "");
    snprintf(gpu_version, sizeof gpu_version, "%s", version ? version : "");
    pthread_mutex_unlock(&gpu_strings_lock);
}

JNIEXPORT jstring JNICALL Java_org_cryostasis_port_GameActivity_nativeGpuStrings(JNIEnv *env, jclass type)
{
    (void)type;
    char text[sizeof gpu_renderer + sizeof gpu_version + 2];
    pthread_mutex_lock(&gpu_strings_lock);
    snprintf(text, sizeof text, "%s\n%s", gpu_renderer, gpu_version);
    pthread_mutex_unlock(&gpu_strings_lock);
    /* GL strings are ASCII; anything else would not be modified UTF-8 for NewStringUTF. */
    for (char *c = text; *c; ++c) if ((unsigned char)*c >= 0x80) *c = '?';
    return (*env)->NewStringUTF(env, text);
}

JNIEXPORT jlong JNICALL Java_org_cryostasis_port_GameActivity_nativeFrameTimes(JNIEnv *env, jclass type, jintArray out)
{
    (void)type;
    uint64_t n = __atomic_load_n(&frame_intervals, __ATOMIC_ACQUIRE);
    jsize length = out ? (*env)->GetArrayLength(env, out) : 0;
    if (length > (jsize)FRAME_TIMES) length = (jsize)FRAME_TIMES;
    jint values[FRAME_TIMES];
    for (jsize i = 0; i < length; ++i) {
        /* Oldest first; the slots before the first frames stay 0, as DXVK's graph starts. */
        uint64_t back = (uint64_t)(length - i);
        uint32_t us = back <= n ? __atomic_load_n(&frame_times_us[(n - back) % FRAME_TIMES], __ATOMIC_RELAXED) : 0;
        values[i] = us > INT32_MAX ? INT32_MAX : (jint)us;
    }
    if (length) (*env)->SetIntArrayRegion(env, out, 0, length, values);
    return (jlong)n;
}
void void_android_load_ready(void) {}

int void_android_display_size(int *w, int *h)
{
    pthread_mutex_lock(&window_lock);
    *w = display_width;
    *h = display_height;
    pthread_mutex_unlock(&window_lock);
    return *w > 0 && *h > 0;
}

int void_android_render_ready(void)
{
    pthread_mutex_lock(&window_lock);
    int ready = window != NULL && !(void_audio_pause_state() & 1u);
    pthread_mutex_unlock(&window_lock);
    return ready;
}

void *void_android_window_current(uint32_t *serial, int wait)
{
    pthread_mutex_lock(&window_lock);
    while (wait && !window) pthread_cond_wait(&window_cond, &window_lock);
    *serial = window_serial;
    ANativeWindow *result = window;
    pthread_mutex_unlock(&window_lock);
    return result;
}

void *void_android_window(void)
{
    uint32_t serial;
    return void_android_window_current(&serial, 1);
}

void *ut3_dxvk_native_window(void)
{
    pthread_mutex_lock(&window_lock);
    ANativeWindow *result = window;
    if (result) ANativeWindow_acquire(result);
    pthread_mutex_unlock(&window_lock);
    return result;
}

void void_android_window_ack(uint32_t serial)
{
    pthread_mutex_lock(&window_lock);
    window_acked = serial;
    pthread_cond_broadcast(&window_cond);
    pthread_mutex_unlock(&window_lock);
}

extern int r10_gles_window_scaled(int w, int h) __attribute__((weak));
JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeSurface(JNIEnv *env, jclass type, jobject surface)
{
    (void)type;
    /* GameActivity alone votes the surface's panel rate (its top mode): a native
     * vote for the frame cap held a 120 Hz panel at 60 Hz. */
    ANativeWindow *next = surface ? ANativeWindow_fromSurface(env, surface) : NULL;
    pthread_mutex_lock(&window_lock);
    ANativeWindow *old = window;
    window = next;
    if (window) {
        /* CRYO_GLES_WINSCALE: the same window again reports the renderer's small buffers, not the display. */
        const int w = ANativeWindow_getWidth(window), h = ANativeWindow_getHeight(window);
        if (window != old || !r10_gles_window_scaled || !r10_gles_window_scaled(w, h)) { display_width = w; display_height = h; }
    }
    uint32_t serial = ++window_serial;
    int has_window = window != NULL;
    /* Atomic epoch invalidation only: no API/TLS/session work under this lock. */
    ut3_adpf_cancel(!window || (void_audio_pause_state() & 1u));
    pthread_cond_broadcast(&window_cond);
    if (!surface && old) {
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += 1;
        while (window_acked != serial && pthread_cond_timedwait(&window_cond, &window_lock, &until) == 0) {}
    }
    pthread_mutex_unlock(&window_lock);
    if (old) ANativeWindow_release(old);
    void_guest_affinity_refresh();
    update_guest_clock();
    if (cryo_pl_event) cryo_pl_event("pl-life", "surface %s", has_window ? "available" : "removed");
    if (cryo_pl_active) cryo_pl_active(has_window && !(void_audio_pause_state() & 1u));
}

/* The game's clocks stop while the app is paused and has no window (the game thread then waits in its
 * present); a port dialog over a live window keeps them running (kernel32.c). */
static void update_guest_clock(void)
{
    pthread_mutex_lock(&window_lock);
    int stop = !window && (void_audio_pause_state() & 1u);
    pthread_mutex_unlock(&window_lock);
    void_guest_clock_freeze(stop);
}

static void release_input(void)
{
    pointer_remainder_x = pointer_remainder_y = 0;
    for (unsigned vk = 1; vk < 256; ++vk) if (void_input_key_state(vk) < 0) void_input_key(vk, 0);
    for (int i = 0; i < 8; ++i) void_input_mouse_button(i, 0);
    int32_t dx, dy, dz;
    uint8_t buttons[8], keys[256];
    void_input_keyboard_snapshot(keys);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativePause(JNIEnv *env, jclass type, jboolean pause)
{
    (void)env; (void)type;
    uint64_t state = void_audio_pause_state(), next;
    do {
        if ((state & 1u) == (pause ? 1u : 0u)) break;
        next = ((state & ~UINT64_C(1)) + 2u) | (pause ? 1u : 0u);
    } while (!__atomic_compare_exchange_n(&pause_state, &state, next, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
    ut3_adpf_cancel(!void_android_render_ready());
    /* Android moves the process between cpusets here, which resets thread masks. */
    void_guest_affinity_refresh();
    if (pause) release_input();
    if (ut3_openal_pause) ut3_openal_pause(pause != JNI_FALSE);
    update_guest_clock();
    if (cryo_pl_event) cryo_pl_event("pl-life", "pause %s", pause ? "true" : "false");
    if (cryo_pl_active) cryo_pl_active(void_android_render_ready() && !pause);
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeMark(JNIEnv *env, jclass type, jstring source)
{
    (void)type;
    if (!source || !cryo_pl_mark) return;
    const char *text = (*env)->GetStringUTFChars(env, source, NULL);
    if (text) { cryo_pl_mark(text); (*env)->ReleaseStringUTFChars(env, source, text); }
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeBattery(JNIEnv *env, jclass type, jint temp, jint level, jint plugged)
{
    (void)env; (void)type;
    if (cryo_pl_battery) cryo_pl_battery(temp, level, plugged);
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeLifeEvent(JNIEnv *env, jclass type, jstring event)
{
    (void)type;
    if (!event || !cryo_pl_event) return;
    const char *text = (*env)->GetStringUTFChars(env, event, NULL);
    if (text) { cryo_pl_event("pl-life", "%s", text); (*env)->ReleaseStringUTFChars(env, event, text); }
}

#ifdef CRYO_PGO_GEN
/* --pgo-gen builds: the app is killed, never exits, so dump the cumulative
 * IR-PGO counters periodically. Each write replaces the file with all counts so far. */
#include <sys/stat.h>
int __llvm_profile_write_file(void);
void __llvm_profile_set_filename(const char *name);
static void *pgo_writer(void *unused)
{
    (void)unused;
    char directory[1100], profile[1200];
    snprintf(directory, sizeof directory, "%s/pgo", data_dir);
    mkdir(directory, 0777);
    snprintf(profile, sizeof profile, "%s/cryo-%%p.profraw", directory);
    __llvm_profile_set_filename(profile);
    for (unsigned tick = 1;; ++tick) {
        sleep(15);
        int rc = __llvm_profile_write_file();
        if (tick % 4 == 0 || rc) void_log("[pgo] profile write #%u rc=%d", tick, rc);
    }
    return NULL;
}
#endif

static void *run_game(void *unused)
{
    (void)unused;
    int result = ut3_game_main(game_dir, data_dir, image_dir, 0);
    ut3_adpf_thread_close();
    __atomic_store_n(&game_result, result, __ATOMIC_RELEASE);
    void_log("[ut3] Android game thread returned %d", result);
    return NULL;
}

static int select_frame_rate(float fps, float active_hz)
{
    if (!(fps >= 0.0f && fps <= 1000.0f) || !isfinite(fps) ||
        !(active_hz > 0.0f && active_hz <= 1000.0f) || !isfinite(active_hz)) return EINVAL;
    char value[32];
    snprintf(value, sizeof value, "%.9g", (double)fps);
    selected_fps = fps;
    if (r10_set_active_refresh) r10_set_active_refresh(active_hz);
    if (d3d_gl_set_frame_limit) d3d_gl_set_frame_limit(fps);
    if (setenv("UT3_FPS_LIMIT", value, 1) || setenv("DXVK_FRAME_RATE", value, 1)) return errno;
    float actual = r10_frame_limit ? r10_frame_limit() : (fps > 0.0f ? fps : active_hz);
    ut3_adpf_set_target(actual);
    void_log("[fps] target %.9g Hz active %.9g Hz actual %.9g Hz", (double)fps, (double)active_hz, (double)actual);
    return 0;
}

JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativeFrameRate(JNIEnv *env, jclass type, jfloat fps, jfloat active_hz)
{
    (void)env; (void)type;
    return select_frame_rate(fps, active_hz);
}

JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativeConfigure(JNIEnv *env, jclass type, jfloat fps, jfloat active_hz, jint query_wait_us, jint precache_wait_us, jboolean benchmark)
{
    (void)env; (void)type;
    if (game_started) return EBUSY;
    if (query_wait_us < 0 || query_wait_us > 1000 || precache_wait_us < 0 || precache_wait_us > 1000) return EINVAL;
    char wait_value[16];
    snprintf(wait_value, sizeof wait_value, "%d", query_wait_us);
    if (setenv("BIOSHOCK_QUERY_WAIT_US", wait_value, 1)) return errno;
    snprintf(wait_value, sizeof wait_value, "%d", precache_wait_us);
    if (setenv("UT3_PRECACHE_WAIT_US", wait_value, 1)) return errno;
    int error = select_frame_rate(fps, active_hz);
    if (error) return error;
    benchmark_start = benchmark != JNI_FALSE;
    return 0;
}

JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativePortOverlay(JNIEnv *env, jclass type, jstring path, jboolean mobile)
{
    (void)type;
    if (!path) return EINVAL;
    if (game_started) return 0;
    const char *directory = (*env)->GetStringUTFChars(env, path, NULL);
    if (!directory) return ENOMEM;
    int error = 0;
    if (!*directory || strlen(directory) >= 1024 || *directory != '/') error = EINVAL;
    else if (setenv("BIOSHOCK_MOBILE_SHADERS", mobile ? "1" : "0", 1)) error = errno;
    else void_files_set_overlay(directory);
    (*env)->ReleaseStringUTFChars(env, path, directory);
    return error;
}

JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativeStart(JNIEnv *env, jclass type, jobject assets, jstring data, jstring obb, jstring images, jstring renderer, jstring cache_directory, jboolean fixed_seed, jint render_width, jint render_height)
{
    if (!assets || !renderer || !data || !obb || !images || !cache_directory || render_width < 8 || render_width > 8192 || render_height < 8 || render_height > 8192 || render_width < render_height) return EINVAL;
    if (!settings_class) {
        settings_class = (jclass)(*env)->NewGlobalRef(env, type);
        int failed = crypto_exception(env);
        if (!settings_class || failed) {
            if (settings_class) (*env)->DeleteGlobalRef(env, settings_class);
            settings_class = NULL;
            return ENOMEM;
        }
        settings_callback = (*env)->GetStaticMethodID(env, settings_class, "portSetting", "(Ljava/lang/String;Ljava/lang/String;)Ljava/lang/String;");
        failed = crypto_exception(env);
        if (!failed && settings_callback)
            warm_progress_callback = (*env)->GetStaticMethodID(env, settings_class, "nativeWarmProgress", "(III)V");
        failed |= crypto_exception(env);
        if (!settings_callback || !warm_progress_callback || failed) {
            (*env)->DeleteGlobalRef(env, settings_class);
            settings_class = NULL; settings_callback = warm_progress_callback = NULL;
            return EINVAL;
        }
    }
    if (!game_started) {
        atomic_store_explicit(&warm_ui_ready, 0, memory_order_release);
        const char *path = (*env)->GetStringUTFChars(env, cache_directory, NULL);
        if (!path) return ENOMEM;
        extern void cryo_cook_cache_directory(const char *);
        cryo_cook_cache_directory(path);
        extern void cryo_asset_list_directory(const char *);
        cryo_asset_list_directory(path);
        (*env)->ReleaseStringUTFChars(env, cache_directory, path);
    }
    if (!game_started) { int identity_error = crypto_set_adapter_identity(env); if (identity_error) return identity_error; }
    if (!game_started) {
        int obb_error = void_obb_init_assets(env, assets);
        if (!obb_error && !void_obb_ready()) {
            const char *directory = (*env)->GetStringUTFChars(env, obb, NULL);
            if (!directory) return ENOMEM;
            obb_error = void_obb_init_external(directory);
            (*env)->ReleaseStringUTFChars(env, obb, directory);
        }
        if (obb_error) return obb_error;
        if (!void_obb_ready()) void_log("[void] no OBB: using the selected game folder and any stored ZIP");
    }
    const char *renderer_text = (*env)->GetStringUTFChars(env, renderer, NULL);
    if (!renderer_text) return ENOMEM;
    const char *mode = renderer_text;
#ifdef CRYO_GLES_ONLY
    if (strcmp(mode, "gles")) {
        void_log("[cryo] removed renderer %s; using GLES", mode);
        mode = "gles";
    }
#endif
    /* The native Direct3D 10 renderer (android/render10): OpenGL ES 3.0+, or Vulkan 1.1 on the system
     * driver, Mesa Turnip (Adreno) or Mesa PanVK (Mali). */
    int turnip = !strcmp(mode, "vulkan-turnip"), panvk = !strcmp(mode, "vulkan-panvk");
    int vulkan = !strcmp(mode, "vulkan") || turnip || panvk;
#ifdef CRYO_GLES_ONLY
    turnip = panvk = vulkan = 0;
#endif
    int valid = !strcmp(mode, "gles") || vulkan;
    int mode_error = 0;
    if (valid && !game_started && setenv("BIOSHOCK_RENDERER", vulkan ? "vulkan" : "gles", 1)) mode_error = errno;
#ifndef CRYO_GLES_ONLY
    if (valid && !game_started && !mode_error &&
        setenv("BIOSHOCK_VULKAN_DRIVER", turnip ? "turnip" : panvk ? "panvk" : "system", 1)) mode_error = errno;
#endif
    (*env)->ReleaseStringUTFChars(env, renderer, renderer_text);
    if (!valid) return EINVAL;
    if (mode_error) return mode_error;
    if (game_started) return 0;
    {
        extern void r10_shaderlib_set_manager(void *manager);
        extern void r10_warm_set_manager(void *manager);
        void *asset_manager = AAssetManager_fromJava(env, assets);
        r10_shaderlib_set_manager(asset_manager);
        r10_warm_set_manager(asset_manager);
    }
    /* Keep the serialized guest on the strongest-core policy to avoid
     * migration/lower-capacity placement; native workers retain Android's mask. */
    if (setenv("VOID_BIG_CORES", "1", 1)) return errno;
    char render_size[16];
    /* One setting scales both dimensions of the actual presentation surface. */
    int surface_width = render_width, surface_height = render_height;
    void_log("[cryo] render surface %dx%d", surface_width, surface_height);
    snprintf(render_size, sizeof render_size, "%d", render_width);
    if (setenv("UT3_RENDER_WIDTH", render_size, 1)) return errno;
    snprintf(render_size, sizeof render_size, "%d", render_height);
    if (setenv("UT3_RENDER_HEIGHT", render_size, 1)) return errno;
    snprintf(render_size, sizeof render_size, "%.9g", (double)selected_fps);
    if (setenv("UT3_FPS_LIMIT", render_size, 1)) return errno;
    if (unsetenv("VOID_DSOUND_TRACE")) return errno;
    char command_line[256];
    int command_size = snprintf(command_line, sizeof command_line,
        "\"C:\\Games\\Cryostasis\\cryostasis.exe\"");
    if (command_size < 0 || command_size >= (int)sizeof command_line) return EOVERFLOW;
    if (setenv("UT3_COMMAND_LINE", command_line, 1)) return errno;
    const char *user = (*env)->GetStringUTFChars(env, data, NULL);
    if (!user) return -1;
    int size = snprintf(data_dir, sizeof data_dir, "%s", user);
    (*env)->ReleaseStringUTFChars(env, data, user);
    if (size < 0 || size >= (int)sizeof data_dir) return -1;
    const char *image_path = (*env)->GetStringUTFChars(env, images, NULL);
    if (!image_path) return -1;
    int image_size = snprintf(image_dir, sizeof image_dir, "%s", image_path);
    (*env)->ReleaseStringUTFChars(env, images, image_path);
    if (image_size <= 0 || image_size >= (int)sizeof image_dir) return EOVERFLOW;
    {
        /* QA-only A/B switches: a private profile may carry perf-flags.env with
         * whitelisted KEY=VALUE lines. Ordinary profiles have no such file and
         * nothing here is a player setting. */
        static const char *const allowed[] = { "VOID_TRACE_CALLS", "CRYO_AUDIO_METER", "CRYO_AUDIO_MARGIN_MS", "CRYO_PCM_DUMP_SEC", "BIOSHOCK_LEGACY_WAKE", "VOID_GUEST_CORES", "VOID_GUEST_PIN_EVERY",
                                               "CRYO_FMOD_PRODUCER", "CRYO_FMOD_RATE", "CRYO_FMOD_NATIVE", "CRYO_FMOD_MP3", "CRYO_FMOD_BATCH", "CRYO_JUMP_DIRECT",
                                               "CRYO_GLES_FRAMEDIAG", "CRYO_GLES_FRAGOPTS", "CRYO_GLES_AB", "CRYO_GLES_LIGHTHALF", "CRYO_GLES_WINSCALE", "CRYO_GLES_HALFPART", "CRYO_GLES_HALFOPTS", "CRYO_GLES_LIGHTOPTS", "CRYO_GLES_CLIPSYNC", "CRYO_SNOW_CUT", "CRYO_GLES_DRAWPROBE", "CRYO_FMOD_ROUTELOOP_NATIVE", "CRYO_FMOD_DECODELOOP_NATIVE", "CRYO_FMOD_GAINLOOP_NATIVE", "CRYO_FMOD_REVERB_FULL_NATIVE", "CRYO_FMOD_REVERB_NATIVE", "CRYO_FMOD_SSEMIX_NATIVE", "CRYO_FMOD_SIMD", "CRYO_FMOD_VERIFY", "CRYO_FMOD_RECORD", "CRYO_FMOD_HEADROOM", "CRYO_GPU_OPTS", "CRYO_SPIKE_TRACE", "CRYO_READ_AHEAD", "CRYO_OPEN_CACHE", "CRYO_FRAMEDUMP", "CRYO_FRAMEDUMP_INPUT", "CRYO_PERF_BENCH", "CRYO_PERF_CMD", "CRYO_FPS_DIAG", "CRYO_FPS_MODE", "CRYO_FPS_GRID", "CRYO_GLES_CACHE", "CRYO_GLES_VB_RANGE", "CRYO_FMOD_UNLOCK", "CRYO_FMOD_LOAN", "CRYO_STREAM_TRACE", "CRYO_GLES_LEAN", "CRYO_GLES_GPUSTATS", "CRYO_GLES_PASSLOG", "CRYO_GLES_TILESAVE", "CRYO_GLES_LIGHTDIRECT", "CRYO_LIGHT_RECT", "CRYO_GLES_MEDIUMP", "CRYO_TEST_NO_BC", "CRYO_GLES_THREAD", "CRYO_GLES_THREAD_FRAMES", "CRYO_GLES_THREAD_CHECK", "CRYO_GLES_THREAD_SYNCALL", "CRYO_GLES_THREAD_QUERY", "CRYO_GLQ_BATCH", "CRYO_NATIVE", "CRYO_NATIVE_VERIFY", "CRYO_VM_WORKAROUND", "CRYO_EFFECT_PUBLISH_ALL", "CRYO_EFFECT_LAZY", "CRYO_GLES_RING_TAIL", "CRYO_R10_STREAM_RINGS", "CRYO_GLQ_FAST", "CRYO_WARM", "CRYO_GLES_LAZYCOPY", "CRYO_GLES_LAYERS", "CRYO_GLES_LAYERCHECK", "CRYO_GLES_LAYERSTAT", "CRYO_GLES_CBTRIM", "CRYO_SCALE_CAP",
                                               "CRYO_RENDER_SCALE", "CRYO_UI_FULL", "CRYO_FOV", "CRYO_WEAPON_SIZE", "CRYO_VM_TUNE", "CRYO_MENU_TEXT", "CRYO_COOK_CACHE", "CRYO_POTATO", "CRYO_ASPECT_FIX", "CRYO_MENU_BG", "CRYO_GAUGE_POS", "CRYO_PLAYLOG", "CRYO_PLAYLOG_HITCH_MS", "CRYO_PLAYLOG_TEST_STALL_MS", "CRYO_IO_TRACE", "CRYO_BANK_WARM", "BIOSHOCK_THREAD_SNAPSHOT", "BIOSHOCK_SPIN_HINT",
                                               "CRYO_SOUND_PRELOAD", "CRYO_SOUND_LOG_MS", "CRYO_BANK_MAP", "CRYO_GLES_ETC_ASYNC", "CRYO_GLES_LAZY_COMPILE", "CRYO_GLES_PASSTIME", "CRYO_GLES_RING_MB", "CRYO_GLES_KEEP_BC", "CRYO_LOW_MEMORY", "CRYO_GLES_UBO_MAX",
                                               "BIOSHOCK_MACHINE_STATS", "BIOSHOCK_WAIT_RELEASE_FIRST", "VOID_GUEST_PIN_FALLBACK",
                                               "CRYO_LOADSTAT", "CRYO_HEAP_STATS", "CRYO_HEAP_TRIM", "CRYO_TEXPACK_RELEASE", "CRYO_LOG_ASYNC", "CRYO_ERRORS_ASYNC", "CRYO_WRITE_RELEASE", "CRYO_SAVE_GATHER", "CRYO_SAVE_TEST_SLOW", "CRYO_SAVE_TEST_FAIL", "CRYO_OPEN_FAST", "CRYO_LOAD_PRESENT_MS", "CRYO_ASSET_CACHE", "CRYO_PREFETCH", "CRYO_SAVE_LOAD_ONCE", "CRYO_LOADSTAT_CPU", "CRYO_LOADSTAT_SITES", "CRYO_LOADW_LOAN_WAKE",
                                               "BIOSHOCK_ENGINE_SINGLE_CORE",
                                               "BIOSHOCK_API_STATS", "BIOSHOCK_SHADERLIB10", "BIOSHOCK_R10_SHADERS", "BIOSHOCK_R10_SHADER_TRACE", "BIOSHOCK_R10_TRACE", "BIOSHOCK_R10_DEBUG", "BIOSHOCK_R10_OCCLUSION_WAIT", "CRYO_TEST_OCCLUSION_FAKE",
                                               "BIOSHOCK_DUMP_PROPERTIES", "BIOSHOCK_DSOUND_STALL", "BIOSHOCK_HOLD_SAMPLER",
                                               "BIOSHOCK_HUD_ASPECT", "BIOSHOCK_HUD_LAYOUT", "BIOSHOCK_HUD_TRACE",
                                               "BIOSHOCK_HUD_SCALE", "BIOSHOCK_HUD_CLEAR", "BIOSHOCK_HUD_SHIFTMODE", "BIOSHOCK_SLOW_CALLS", "BIOSHOCK_PRESENT_RELEASE",
                                               "BIOSHOCK_QA_CONSOLE", "BIOSHOCK_LOADING_BACKOFF", "BIOSHOCK_NATIVE_ZLIB", "BIOSHOCK_NATIVE_CRT",
                                               "BIOSHOCK_FMOD_OUTPUT", "BIOSHOCK_FMOD_RATE", "BIOSHOCK_BINK_OUTPUT",
                                               "BIOSHOCK_AUDIO_URGENT", "BIOSHOCK_TEXTURE_PACK", "BIOSHOCK_ADPF", "BIOSHOCK_VERBOSE" };
        char path[1100], line[1024];   /* a QA console list of every level is ~300 characters */
        snprintf(path, sizeof path, "%s/perf-flags.env", data_dir);
        FILE *flags = fopen(path, "r");
        while (flags && fgets(line, sizeof line, flags)) {
            line[strcspn(line, "\r\n")] = 0;
            char *equals = strchr(line, '=');
            if (!equals || line[0] == '#') continue;
            *equals = 0;
            size_t i = 0;
            while (i < sizeof allowed / sizeof allowed[0] && strcmp(line, allowed[i])) ++i;
            if (i == sizeof allowed / sizeof allowed[0]) void_log("[perf-flags] %s ignored: not in the list", line);
            else if (!setenv(line, equals + 1, 1)) void_log("[perf-flags] %s=%s", line, equals + 1);
        }
        if (flags) fclose(flags);
        /* Migrated QA flags retain their bytes. Rebind the old default command
         * path in memory so polling/truncation never writes the retained tree. */
        const char *bench_command = getenv("CRYO_PERF_CMD");
        if (bench_command && (!strcmp(bench_command, "/sdcard/Cryostasis/game/userdata/perf-bench.cmd") ||
                !strcmp(bench_command, "/storage/emulated/0/Cryostasis/game/userdata/perf-bench.cmd"))) {
            char command_path[1100];
            snprintf(command_path, sizeof command_path, "%s/perf-bench.cmd", data_dir);
            if (setenv("CRYO_PERF_CMD", command_path, 1)) return errno;
        }
        /* QA env takes precedence over launcher choices, including explicit 1.0 / 0. */
        if (!getenv("CRYO_POTATO")) {
            const char *potato = getenv("PORT_OPTION_POTATO");
            if (potato && setenv("CRYO_POTATO", potato, 1)) return errno;
        }
        /* The normal build fixes the RGB allocation at 0x446574. Preserve the
         * old area floor when compiling against an unmodified guest. */
#ifdef CRYO_THUMBNAIL_ALLOC_FIXED
        const int min_side = 288, min_area = 0;
#else
        const int min_side = 360, min_area = 512 * 512;
#endif
        const char *scale_text = getenv("CRYO_RENDER_SCALE");
        if (!scale_text) scale_text = getenv("PORT_OPTION_RENDER_SCALE");
        double scale = 0.5;
        if (scale_text && *scale_text) {
            char *scale_end;
            double parsed = strtod(scale_text, &scale_end);
            if (scale_end != scale_text && !*scale_end && isfinite(parsed) && parsed >= 0.2 && parsed <= 1.0)
                scale = parsed;
        }
        /* WORKAROUND, cause not known (STATE.md, N5): on the Pixel 10 (PowerVR, Tensor G5) a new game at 100 % makes the
         * power-management firmware fail and the whole phone reboots in the first cutscene
         * (4 of 7 runs; at 75 % 1 of 12, at 50 % 0 of 16. All crashes had the GPU at 800 MHz or more, at 50 % it stays below 700).
         * Only the launcher's choice is capped: CRYO_RENDER_SCALE (tests) is not. CRYO_SCALE_CAP=<0.2..1> changes the cap. */
        char egl_name[PROP_VALUE_MAX] = "";
        const char *cap_text = getenv("CRYO_SCALE_CAP");
        double cap = 1.0;
        if (cap_text && *cap_text) cap = atof(cap_text);
        else if (__system_property_get("ro.hardware.egl", egl_name) > 0 && !strcmp(egl_name, "powervr")) cap = 0.5;
        if (!getenv("CRYO_RENDER_SCALE") && cap >= 0.2 && scale > cap) {
            void_log("[cryo] render scale %.3f capped to %.3f (workaround: this GPU can reboot the phone at larger sizes)", scale, cap);
            scale = cap;
        }
        int full_width = surface_width & ~1, full_height = surface_height & ~1;
        if (full_width < min_side || full_height < min_side || (int64_t)full_width * full_height < min_area) {
            void_log("[cryo] refusing surface %dx%d: it cannot satisfy the minimum size even at 100%%",
                surface_width, surface_height);
            return ERANGE;
        }
        double requested_scale = scale;
        for (;;) {
            int w = (int)(surface_width * scale + 0.5) & ~1;
            int h = (int)(surface_height * scale + 0.5) & ~1;
            if (w >= min_side && h >= min_side && (int64_t)w * h >= min_area) break;
            if (scale >= 1.0) break;
            scale += 0.001;
            if (scale > 1.0) scale = 1.0;
        }
        render_width = (int)(surface_width * scale + 0.5) & ~1;
        render_height = (int)(surface_height * scale + 0.5) & ~1;
        if (scale != requested_scale)
            void_log("[cryo] render scale %.3f raised to %.3f (minimum side %d, area %d)", requested_scale, scale, min_side, min_area);
        snprintf(render_size, sizeof render_size, "%d", render_width);
        if (setenv("UT3_RENDER_WIDTH", render_size, 1)) return errno;
        snprintf(render_size, sizeof render_size, "%d", render_height);
        if (setenv("UT3_RENDER_HEIGHT", render_size, 1)) return errno;
        void_log("[cryo] render scale %.3f -> %dx%d (surface %dx%d)", scale, render_width, render_height, surface_width, surface_height);
        extern void cryo_potato_log(void);
        cryo_potato_log();
        void_spike_arm();
        /* QA: the host's verbose log (file lookups, FindFirstFile results, every exception's text). */
        extern int void_verbose;
        const char *verbose = getenv("BIOSHOCK_VERBOSE");
        if (verbose && verbose[0] == '1') void_verbose = 1;
    }
    {
        /* GLES program binaries (d3d9_shader.c) need a cache folder; without one every start
         * compiled and linked each material's program again in the frame that first drew it.
         * Mobile v3 isolates per-tap bloom from old mobile PCS/program binaries without deleting them. */
        char cache[1100];
        const char *mobile = getenv("BIOSHOCK_MOBILE_SHADERS");
        extern int void_files_cache_directory(const char *, const char *, char *, size_t);
        if (void_files_cache_directory(data_dir,
                mobile && !strcmp(mobile, "1") ? "ShaderCache-mobile-v3" : "ShaderCache", cache, sizeof cache))
            void_files_set_cache(cache);
    }
    if (turnip) {
        char debug_file[1100];
        int count = snprintf(debug_file, sizeof debug_file, "%s/tu-debug.txt", data_dir);
        if (count < 0 || count >= (int)sizeof debug_file) return EOVERFLOW;
        if (setenv("TU_DEBUG_FILE", debug_file, 1)) return errno;
    } else unsetenv("TU_DEBUG_FILE");
    const char *game = getenv("PORT_PART_GAME");
    int game_size = snprintf(game_dir, sizeof game_dir, "%s", game && *game ? game : "/sdcard/Cryostasis/game");
    if (game_size < 0 || game_size >= (int)sizeof game_dir) return EOVERFLOW;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, (sizeof(void *) == 4 ? 32u : 64u) << 20);
    pthread_t thread;
    int error = pthread_create(&thread, &attr, run_game, NULL);
    pthread_attr_destroy(&attr);
    if (error) return error;
    pthread_detach(thread);
#ifdef CRYO_PGO_GEN
    pthread_t pgo_thread;
    if (!pthread_create(&pgo_thread, NULL, pgo_writer, NULL)) pthread_detach(pgo_thread);
#endif
    game_started = 1;
    return 0;
}

JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativeStatus(JNIEnv *env, jclass type)
{
    (void)env; (void)type;
    int result = __atomic_load_n(&game_result, __ATOMIC_ACQUIRE);
    if (result != INT_MIN) return result;
    /* Diagnostic only: every 100 s this walked and logged every guest thread
     * from the UI thread. QA enables it with BIOSHOCK_THREAD_SNAPSHOT=1. */
    static unsigned debug_ticks;
    static int snapshots = -1;
    if (snapshots < 0) {
        const char *value = getenv("BIOSHOCK_THREAD_SNAPSHOT");
        snapshots = value && *value == '1';
    }
    if (snapshots && ++debug_ticks % 200 == 0) void_debug_thread_snapshot();
    return __atomic_load_n(&frame_ready, __ATOMIC_ACQUIRE) ? INT_MAX : INT_MIN;
}

void void_bioshock_request_navigation(void);
void void_bioshock_request_medical_navigation(void);

JNIEXPORT jlong JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchWeapons(JNIEnv *env,jclass type)
{
    (void)env;(void)type;
    return (jlong)void_input_touch_weapons();
}

JNIEXPORT jlong JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchWeaponTypes(JNIEnv *env,jclass type)
{
    (void)env;(void)type;
    return (jlong)void_input_touch_weapon_types();
}

JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchWeaponSelect(JNIEnv *env,jclass type,
    jint slot,jlong context)
{
    (void)env;(void)type;
    return void_input_touch_weapon_select(slot,(uint64_t)context)?JNI_TRUE:JNI_FALSE;
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeKey(JNIEnv *env, jclass type, jint vk, jboolean down)
{
    (void)env; (void)type;
    if (vk == 13) void_log("[input] native Enter down=%d", down);
    /* QA travel/console keys exist only for private profiles whose perf-flags.env sets
     * BIOSHOCK_QA_CONSOLE; a player's keyboard F10/F11 reach the game unchanged. */
    const char *qa_console = getenv("BIOSHOCK_QA_CONSOLE");
    if (qa_console && *qa_console && down && vk == 0x79) void_bioshock_request_navigation();
    if (qa_console && *qa_console && down && vk == 0x7A) void_bioshock_request_medical_navigation();
    if (vk > 0 && vk < 256) void_input_key((uint32_t)vk, down);
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeButton(JNIEnv *env, jclass type, jboolean down)
{
    (void)env; (void)type;
    void_input_mouse_button(0, down);
}

extern void void_power_android_snapshot(int plugged, int present, int level, int scale, int status);
JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativePower(JNIEnv *env, jclass type,
    jint plugged, jint present, jint level, jint scale, jint status)
{
    (void)env; (void)type;
    void_power_android_snapshot(plugged, present, level, scale, status);
}

JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativePointer(JNIEnv *env, jclass type,
    jfloat x, jfloat y, jboolean relative, jboolean touch_source)
{
    (void)env; (void)type;
    if (touch_source) void_input_cursor_source(1);
    if (!isfinite(x) || !isfinite(y) || fabsf(x) > 4 || fabsf(y) > 4) return JNI_FALSE;
    int w, h;
    void_input_screen_size(&w, &h);
    if (relative) {
        if (w <= 0 || h <= 0) return JNI_FALSE;
        float dx = x * w + pointer_remainder_x, dy = y * h + pointer_remainder_y;
        int ix = (int)dx, iy = (int)dy;
        pointer_remainder_x = dx - ix; pointer_remainder_y = dy - iy;
        void_input_mouse_move(ix, iy);
        return JNI_TRUE;
    }
    /* cryostasis.exe cursor object sub_0045D620. sub_0046A660 writes the UI
     * bounds from these rdata constants (1024 and 768) every tick. A pixel
     * warp becomes a huge DirectInput delta and misses the menu item. */
    float ui_w = 1024.f, ui_h = 768.f, ux, uy;
    if (void_vm_readable(0x67C9D0u, 4) && void_vm_readable(0x67C9CCu, 4)) {
        float guest_w, guest_h;
        memcpy(&guest_w, GPTR(0x67C9D0u), 4);
        memcpy(&guest_h, GPTR(0x67C9CCu), 4);
        if (isfinite(guest_w) && isfinite(guest_h) && guest_w >= 64.f && guest_h >= 64.f &&
            guest_w <= 8192.f && guest_h <= 8192.f) {
            ui_w = guest_w;
            ui_h = guest_h;
        }
    }
    if (!void_cryo_ui_point(x, y, ui_w, ui_h, &ux, &uy)) return JNI_FALSE;
    /* sub_0046A8F0 copies mouse_pos_x/y onto the cursor object at the start of
     * every UI tick, then writes that object back. The object write alone is
     * gone before RenderMenu_ListButton reads mouse_pos. */
    uint32_t nvars = 0, ix = 0, iy = 0, ax = 0, ay = 0;
    if (void_vm_readable(0x87E5998u, 4)) memcpy(&nvars, GPTR(0x87E5998u), 4);
    if (void_vm_readable(0x877D298u, 4) && void_vm_readable(0x877D294u, 4)) {
        memcpy(&ix, GPTR(0x877D298u), 4);
        memcpy(&iy, GPTR(0x877D294u), 4);
        if (void_cryo_menu_slot(ix, nvars, &ax) && void_cryo_menu_slot(iy, nvars, &ay) &&
            void_vm_writable(ax, 4) && void_vm_writable(ay, 4)) {
            memcpy(GPTR(ax), &ux, 4);
            memcpy(GPTR(ay), &uy, 4);
        } else ax = ay = 0;
    }
    if (!void_vm_writable(0x006B5290u + 0x10u, 8)) return JNI_FALSE;
    memcpy(GPTR(0x006B5290u + 0x10u), &ux, 4);
    memcpy(GPTR(0x006B5290u + 0x14u), &uy, 4);
    static unsigned cursor_logs;
    if (cursor_logs++ < 12)
        void_log("[ui-cursor] x=%.1f y=%.1f space=%.0fx%.0f script=%08X,%08X",
            ux, uy, ui_w, ui_h, ax, ay);
    return JNI_TRUE;
}
/* ------------------------------------------------------------- audio */
static AAudioStream *stream;
static pthread_mutex_t audio_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t stream_pause_state;
static uint64_t audio_short_writes, audio_dropped_frames, audio_errors;
static unsigned audio_zero_chunks;
#define AUDIO_PRIME_FRAMES 1440u       /* Three 10 ms mixer chunks at 48 kHz. */
/* shortcut: retry low latency only after process restart; revisit for route-aware retries. */
static int audio_normal_output;

static void audio_close_stream(void)
{
    if (stream) {
        AAudioStream_requestStop(stream);
        AAudioStream_close(stream);
    }
    stream = NULL;
    audio_zero_chunks = 0;
}

/* A changed output route (a Bluetooth headset arriving or leaving, a plug, the
 * system capturing the output) or a restarted audio server disconnects the
 * stream while the game runs: a write or an open fails. The next chunk reopens on
 * the current route; an open that fails, or a stream that fails within a second
 * of opening, is retried 20 ms, 40 ms, ... up to 2 s later while the DirectSound
 * mixer keeps pacing the game's buffers (no open attempt every 10 ms chunk).
 * The unwritten tail of the chunk that hit the disconnect starts the next stream.
 * Losses and returns are logged at most 8 lines per 10 s, for the whole session
 * (the old writer logged only the first 4 errors of the process). Transferred
 * from Heroes V (wiki note 13, A6). */
#define AUDIO_RETRY_FIRST_NS 20000000LL
#define AUDIO_RETRY_MAX_NS 2000000000LL
static int64_t audio_retry_at, audio_retry_delay, audio_stream_opened, audio_lost_at, audio_log_window;
static unsigned audio_lost_attempts, audio_log_count;
static uint64_t audio_lost_frames, audio_reconnects;
#define AUDIO_PENDING_FRAMES 480u
static int16_t audio_pending[2 * AUDIO_PENDING_FRAMES];
static uint32_t audio_pending_frames;
static uint64_t audio_pending_state;
/* QA: <userdata>/audio_fault, read at most once a second, holds "disconnect [n]"
 * (the next n writes fail with AAUDIO_ERROR_DISCONNECTED) or "unavailable [n]"
 * (the next n opens fail with AAUDIO_ERROR_UNAVAILABLE). The file is removed;
 * where it cannot be, the same text does not apply again. */
static unsigned audio_fault_writes, audio_fault_opens;
static int64_t audio_fault_polled;
static char audio_fault_last[64];

static int64_t audio_now(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000000000LL + now.tv_nsec;
}

static int audio_may_log(int64_t now)
{
    if (!audio_log_window || now - audio_log_window >= 10000000000LL) {
        if (audio_log_count > 8) void_log("[audio] %u more loss/return lines suppressed", audio_log_count - 8);
        audio_log_window = now;
        audio_log_count = 0;
    }
    return ++audio_log_count <= 8;
}

static void audio_fault_poll(int64_t now)
{
    if (audio_fault_polled && now - audio_fault_polled < 1000000000LL) return;
    audio_fault_polled = now;
    char path[1200], line[64] = "", kind[16] = "";
    snprintf(path, sizeof path, "%s/audio_fault", data_dir);
    FILE *file = fopen(path, "r");
    if (!file) return;
    if (!fgets(line, sizeof line, file)) line[0] = 0;
    fclose(file);
    if (unlink(path)) {
        if (!strcmp(line, audio_fault_last)) return;
        snprintf(audio_fault_last, sizeof audio_fault_last, "%s", line);
    }
    unsigned count = 1;
    if (sscanf(line, "%15s %u", kind, &count) < 1) return;
    if (count > 1000) count = 1000;
    if (!strcmp(kind, "disconnect")) audio_fault_writes = count;
    else if (!strcmp(kind, "unavailable")) audio_fault_opens = count;
    else { void_log("[audio] fault injection: unknown request '%s'", kind); return; }
    void_log("[audio] fault injection: %s x%u", kind, count);
}

static void audio_mark_lost(int64_t now)
{
    if (audio_lost_at) return;
    audio_lost_at = now;
    audio_lost_attempts = 0;
    audio_lost_frames = 0;
}

/* An open, prime or start failed: the output is unavailable for now. */
static void audio_open_failed(aaudio_result_t error)
{
    int64_t now = audio_now();
    ++audio_errors;
    audio_mark_lost(now);
    ++audio_lost_attempts;
    audio_retry_delay = !audio_retry_delay ? AUDIO_RETRY_FIRST_NS :
        audio_retry_delay < AUDIO_RETRY_MAX_NS / 2 ? audio_retry_delay * 2 : AUDIO_RETRY_MAX_NS;
    audio_retry_at = now + audio_retry_delay;
    if (audio_may_log(now))
        void_log("[audio] output unavailable: error %d (%s); next attempt in %lld ms", (int)error,
                 AAudio_convertResultToText(error), (long long)(audio_retry_delay / 1000000));
    audio_close_stream();
}

/* A running stream failed (a write: the route changed): reopen at the next chunk. */
static void audio_close_failed(aaudio_result_t error)
{
    int64_t now = audio_now();
    if (stream && audio_stream_opened && now - audio_stream_opened < 1000000000LL) {
        audio_open_failed(error);
        return;
    }
    ++audio_errors;
    audio_mark_lost(now);
    audio_retry_at = 0;
    audio_retry_delay = 0;
    if (audio_may_log(now))
        void_log("[audio] stream error %d (%s); reopening on next chunk", (int)error, AAudio_convertResultToText(error));
    audio_close_stream();
}

/* A timed-out write can accept a prefix. Never resend it or silently discard
 * the suffix; retry within a bounded budget, with no guest VM lock held. After
 * a failed write the suffix of game PCM (keep_tail) waits for the next stream. */
static uint32_t audio_write_frames(const int16_t *frames, uint32_t count, int keep_tail)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    int64_t deadline = (int64_t)now.tv_sec * 1000000000LL + now.tv_nsec + 100000000LL;
    uint32_t written = 0;
    uint64_t pause = stream_pause_state;
    int failed = 0;
    while (stream && written < count && void_audio_pause_state() == pause) {
        clock_gettime(CLOCK_MONOTONIC, &now);
        int64_t remaining = deadline - ((int64_t)now.tv_sec * 1000000000LL + now.tv_nsec);
        if (remaining <= 0) break;
        aaudio_result_t result;
        if (audio_fault_writes) {
            --audio_fault_writes;
            result = AAUDIO_ERROR_DISCONNECTED;
            void_log("[audio] fault injection: write fails with %d", (int)result);
        } else {
            result = AAudioStream_write(stream, frames + written * 2,
                (int32_t)(count - written), remaining < 20000000LL ? remaining : 20000000LL);
        }
        if (result < 0) { audio_close_failed(result); failed = 1; break; }
        if ((uint32_t)result < count - written) ++audio_short_writes;
        written += (uint32_t)result;
        if (!result) usleep(1000);
    }
    if (written < count && void_audio_pause_state() == pause) {
        uint32_t left = count - written;
        if (failed && keep_tail && !audio_retry_at) {   /* kept only for an immediate reopen */
            uint32_t keep = left < AUDIO_PENDING_FRAMES ? left : AUDIO_PENDING_FRAMES;
            memmove(audio_pending, frames + (size_t)written * 2, (size_t)keep * 2 * sizeof *frames);
            audio_pending_frames = keep;
            audio_pending_state = pause;
            left -= keep;
        }
        if (left) {
            if (audio_dropped_frames < 1920)
                void_log("[audio] discarded %u unwritten frames after timeout/error", left);
            audio_dropped_frames += left;
            if (failed) audio_lost_frames += left;
        }
    }
    return written;
}

static aaudio_result_t audio_start_stream(uint64_t pause)
{
    int32_t capacity = AAudioStream_getBufferCapacityInFrames(stream);
    int32_t burst = AAudioStream_getFramesPerBurst(stream);
    int32_t requested = AUDIO_PRIME_FRAMES;
    if (burst > requested / 2 && burst <= INT32_MAX / 2) requested = burst * 2;
    if (capacity > 0 && requested > capacity) requested = capacity;
    aaudio_result_t configured = AAudioStream_setBufferSizeInFrames(stream, requested);
    int32_t size = AAudioStream_getBufferSizeInFrames(stream);
    uint32_t prime = size > 0 && size < (int32_t)AUDIO_PRIME_FRAMES ? (uint32_t)size : AUDIO_PRIME_FRAMES;
    void_log("[audio] output capacity=%d buffer=%d burst=%d requested=%d configured=%d prime=%u rate=%d mode=%d",
             capacity, size, burst, requested, configured, prime,
             AAudioStream_getSampleRate(stream), AAudioStream_getPerformanceMode(stream));
    if (void_audio_pause_state() != pause) { audio_close_stream(); return AAUDIO_OK; }
    aaudio_result_t result = AAudioStream_requestStart(stream);
    if (result < 0) return result;
    /* Start can discard pre-start PCM. Fill the live output, so the 10 ms
     * producer uses the buffer's jitter margin instead of leaving it empty. */
    static const int16_t silence[2 * AUDIO_PRIME_FRAMES] = {0};
    (void)audio_write_frames(silence, prime, 0);
    /* A prime write that failed already closed the stream and scheduled the retry. */
    return AAUDIO_OK;
}

void void_audio_output(const int16_t *frames, uint32_t count)
{
    pthread_mutex_lock(&audio_lock);
    uint64_t pause = void_audio_pause_state();
    /* Pause retains queued PCM; a fresh foreground epoch needs a fresh stream. */
    if (stream && pause != stream_pause_state) audio_close_stream();
    if (audio_pending_frames && pause != audio_pending_state) audio_pending_frames = 0;
    if (pause & 1u) {
        /* mixer_main already paces every chunk, including in the background;
           the next foreground epoch opens on whatever route is current. */
        audio_retry_at = 0;
        audio_retry_delay = 0;
        audio_lost_at = 0;
        pthread_mutex_unlock(&audio_lock);
        return;
    }
    int64_t now = audio_now();
    audio_fault_poll(now);
    if (!stream && audio_retry_at && now < audio_retry_at) {
        /* The output is gone: the mixer's clock keeps the game's buffers moving. */
        audio_dropped_frames += count + audio_pending_frames;
        audio_lost_frames += count + audio_pending_frames;
        audio_pending_frames = 0;
        pthread_mutex_unlock(&audio_lock);
        return;
    }
    if (!stream) {
        AAudioStreamBuilder *b = NULL;
        aaudio_result_t created = AAUDIO_ERROR_UNAVAILABLE;
        if (audio_fault_opens) {
            --audio_fault_opens;
            void_log("[audio] fault injection: open fails with %d", (int)created);
        } else created = AAudio_createStreamBuilder(&b);
        if (created == AAUDIO_OK) {
            AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16);
            AAudioStreamBuilder_setChannelCount(b, 2);
            AAudioStreamBuilder_setSampleRate(b, 48000);
            AAudioStreamBuilder_setBufferCapacityInFrames(b, AUDIO_PRIME_FRAMES);
            AAudioStreamBuilder_setPerformanceMode(b, audio_normal_output ?
                AAUDIO_PERFORMANCE_MODE_NONE : AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
            aaudio_result_t result = AAudioStreamBuilder_openStream(b, &stream);
            if (result == AAUDIO_OK) {
                stream_pause_state = pause;
                audio_stream_opened = audio_now();
                result = audio_start_stream(pause);
                if (result < 0) audio_open_failed(result);
            } else { stream = NULL; audio_open_failed(result); }
            AAudioStreamBuilder_delete(b);
        } else audio_open_failed(created);
        if (!stream) {
            if (void_audio_pause_state() == pause) {
                audio_dropped_frames += count + audio_pending_frames;
                if (audio_lost_at) audio_lost_frames += count + audio_pending_frames;
            }
            audio_pending_frames = 0;
            pthread_mutex_unlock(&audio_lock);
            return;
        }
        /* The delay is kept: a stream that fails again within a second backs off further. */
        audio_retry_at = 0;
        if (audio_lost_at) {
            int64_t back = audio_now();
            ++audio_reconnects;
            /* The return is always logged, with the number of loss lines the limit hid before it: one return
               follows each loss, and an output that fails again within a second backs off. */
            unsigned hidden = audio_may_log(back) ? 0 : audio_log_count - 9;
            void_log("[audio] output back after %lld ms: %u failed opens, %llu frames not played, reconnect %llu, %u loss lines not shown",
                     (long long)((back - audio_lost_at) / 1000000), audio_lost_attempts,
                     (unsigned long long)audio_lost_frames, (unsigned long long)audio_reconnects, hidden);
            audio_lost_at = 0;
        }
    }
    if (audio_pending_frames) {
        /* The tail of the chunk that hit the disconnect plays first. */
        uint32_t pending = audio_pending_frames;
        audio_pending_frames = 0;
        (void)audio_write_frames(audio_pending, pending, 0);
    }
    uint32_t written = audio_write_frames(frames, count, 1);
    static FILE *pcm_capture;
    static uint64_t pcm_capture_bytes;
    static unsigned pcm_capture_segment;
    static int pcm_capture_unavailable;
    if (!pcm_capture && !pcm_capture_unavailable && pcm_capture_segment < 4) {
        char path[1100];
        snprintf(path, sizeof path, "%s/capture-pcm-enabled", data_dir);
        FILE *enabled = fopen(path, "rb");
        if (enabled) {
            fclose(enabled);
            snprintf(path, sizeof path, "%s/bioshock-output-s16le-48000-stereo-%02u.pcm", data_dir, pcm_capture_segment);
            pcm_capture = fopen(path, "wb");
            if (pcm_capture) void_log("[audio-capture] output PCM path=%s", path);
            else void_log("[audio-capture] cannot open %s", path);
        } else pcm_capture_unavailable = 1;
    }
    if (pcm_capture && written) {
        pcm_capture_bytes += fwrite(frames, sizeof(int16_t), (size_t)written * 2, pcm_capture) * sizeof(int16_t);
        fflush(pcm_capture);
        if (pcm_capture_bytes >= 64000000u) {
            fclose(pcm_capture);
            pcm_capture = NULL;
            pcm_capture_bytes = 0;
            ++pcm_capture_segment;
            void_log("[audio-capture] completed segment %u of 4", pcm_capture_segment);
        }
    }
    if (written || void_audio_pause_state() != pause) audio_zero_chunks = 0;
    else if (stream && count && !audio_normal_output && ++audio_zero_chunks == 3) {
        audio_normal_output = 1;
        ++audio_errors;
        void_log("[audio] low latency stream stalled for 3 chunks; using normal output until process exit");
        audio_close_stream();
    }
    /* Level of what reached the device, every 10 s of audio: silence or
     * underruns show up in the log rather than only by ear. */
    static uint32_t level_frames;
    static double level_sum;
    static int level_peak;
    for (uint32_t i = 0; i < written * 2; ++i) {
        int v = frames[i] < 0 ? -frames[i] : frames[i];
        if (v > level_peak) level_peak = v;
        level_sum += (double)frames[i] * frames[i];
    }
    level_frames += written;
    if (level_frames >= 48000u * 10u) {
        void_log("[audio] last 10 s: peak %d, rms %.0f, underruns %d, short writes %llu, dropped frames %llu, errors %llu", level_peak,
                 sqrt(level_sum / (2.0 * level_frames)), stream ? (int)AAudioStream_getXRunCount(stream) : -1,
                 (unsigned long long)audio_short_writes, (unsigned long long)audio_dropped_frames,
                 (unsigned long long)audio_errors);
        level_frames = 0;
        level_sum = 0;
        level_peak = 0;
    }
    pthread_mutex_unlock(&audio_lock);
}
#endif
