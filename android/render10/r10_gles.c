/* OpenGL ES 3.x backend of the native Direct3D 10 renderer.
 *
 * - Render targets keep Direct3D's orientation: the library's vertex shaders negate clip-space Y and
 *   map depth to -w..w, so texture row 0 is the top and glViewport/glScissor take Direct3D's
 *   rectangles unchanged; the present pass flips once into the window.  Front faces swap: Direct3D's
 *   clockwise front is OpenGL's counter-clockwise in these coordinates.
 * - Uniform data and dynamic vertex/index data stream through one persistently mapped ring
 *   (GL_EXT_buffer_storage, a fence per segment).  A dynamic buffer owns a slice of its full size per
 *   WRITE_DISCARD, and a draw copies the bytes it reads from the game's mapped memory into that slice
 *   (WRITE_NO_OVERWRITE appends land in the same slice), so draws already recorded keep their data.
 * - Textures without a GPU format (BC on Adreno) are decoded to RGBA8 when they are uploaded.
 * - The context follows the guest thread that owns the machine (d3d_gl_thread_release). */
#define _GNU_SOURCE
#include "r10.h"
#include "cryo_loadstat.h"
#include "r10_shaderlib.h"
#include "r10_warm.h"
#include "r10_glbin_cache.h"
#include "r10_gpu_solid.h"
#include "r10_vk_shaders.h"   /* the FSR1 passes as GLSL ES text */
#include <sys/sysinfo.h>
#include <android/native_window.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <GLES2/gl2ext.h>
#include "r10_glq.h"   /* after the GL/EGL headers; renames every gl/egl entry to a queue wrapper */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <elf.h>
#include <link.h>
#include "cryo_playlog_build.h"
#include "r10_etc2.h"

#ifndef GL_MAP_PERSISTENT_BIT_EXT
#define GL_MAP_PERSISTENT_BIT_EXT 0x0040
#define GL_MAP_COHERENT_BIT_EXT 0x0080
#endif
#ifndef GL_DEPTH_CLAMP_EXT
#define GL_DEPTH_CLAMP_EXT 0x864F
#endif
#ifndef GL_CLIP_DISTANCE0_EXT
#define GL_CLIP_DISTANCE0_EXT 0x3000
#endif
#ifndef GL_TEXTURE_SRGB_DECODE_EXT
#define GL_TEXTURE_SRGB_DECODE_EXT 0x8A48
#define GL_DECODE_EXT 0x8A49
#define GL_SKIP_DECODE_EXT 0x8A4A
#endif
/* GL_EXT_disjoint_timer_query (GPU frame time in the statistics) */
typedef void (*PFNQUERYCOUNTER)(GLuint, GLenum);
typedef void (*PFNGETQUERYU64)(GLuint, GLenum, GLuint64 *);
static PFNQUERYCOUNTER gl_query_counter;
static PFNGETQUERYU64 gl_query_u64;

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif
typedef void (*PFNBUFFERSTORAGE)(GLenum, GLsizeiptr, const void *, GLbitfield);

extern void *void_android_window_current(uint32_t *serial, int wait) __attribute__((weak));
extern void void_android_window_ack(uint32_t serial) __attribute__((weak));
extern void void_android_gpu_strings(const char *renderer, const char *version) __attribute__((weak));
extern int void_bioshock_srgb_textures(void) __attribute__((weak));

#include "r10_gpustats.h"
#include "r10_ab.h"
#include "r10_drop.h"

/* ------------------------------------------------------------------ context */
static EGLDisplay egl_display = EGL_NO_DISPLAY;
static EGLContext egl_context = EGL_NO_CONTEXT;
static EGLSurface egl_surface = EGL_NO_SURFACE, egl_pbuffer = EGL_NO_SURFACE;
static EGLConfig egl_config;

static int egl_fps_timestamps_enabled;
static PFNEGLGETNEXTFRAMEIDANDROIDPROC egl_get_next_frame_id;
static PFNEGLGETFRAMETIMESTAMPSANDROIDPROC egl_get_frame_timestamps;
#define FPS_FRAME_QUEUE 32u
static EGLuint64KHR fps_frame_ids[FPS_FRAME_QUEUE];
static unsigned fps_frame_head, fps_frame_count;
static uint32_t egl_window_serial;
static int window_mode;

static struct {
    GLint minor;
    int border_clamp;
    PFNGLCOPYIMAGESUBDATAPROC copy_image;
    int buffer_storage, clip_distance, depth_clamp, s3tc, rgtc, astc, norm16, anisotropic, srgb_decode;
    int old_mali;               /* Mali before Valhall, drivers with uniform blocks of 16 KB */
    GLint max_ubo;              /* bytes of a uniform block, at most 64 KB */
    int dxt1, s3tc_srgb;         /* BC1 alone (PowerVR: GL_EXT_texture_compression_dxt1), sRGB BC1-3 */
    float max_anisotropy;
    GLint max_units, max_draw_buffers;
    PFNBUFFERSTORAGE BufferStorage;
} caps;

#include "r10_essl300.h"
#include "r10_cb_range.h"
#include "r10_es3_calls.h"

/* ES 3.x core ETC2 is the automatic low-memory fallback when BC is unavailable. */
static int gles_test_no_bc(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("CRYO_TEST_NO_BC"); on = e && !strcmp(e, "1"); }
    return on;
}
static struct { uint64_t n, rgba, bytes, partial, fallback; double ms; } etc_stats;

static long long ram_mb;

/* A phone with less than 3.5 GB (sold as 3 GB): smaller buffers. CRYO_LOW_MEMORY=0/1: test override. */
static int low_memory(void)
{
    static int low = -1;
    if (low < 0) {
        const char *e = getenv("CRYO_LOW_MEMORY");
        struct sysinfo s;
        ram_mb = sysinfo(&s) ? 0 : (long long)s.totalram * s.mem_unit >> 20;
        low = e && (e[0] == '0' || e[0] == '1') && !e[1] ? e[0] - '0' : ram_mb > 0 && ram_mb < 3584;
        R10_LOG("GLES: %lld MB of memory, buffers %s", ram_mb, low ? "small" : "as usual");
    }
    return low;
}
/* On 1 GB Android Go a 60 MiB ring plus 116 retained programs exhausted
 * swap during the first scene. Allow another segment within a frame instead. */
static int limited_ram(void)
{
    return low_memory() && ram_mb > 0 && ram_mb <= 1536;
}
#include "r10_etcjobs.h"
/* enc_ms: time on the calling thread, cpu_ms: conversion, sum of all threads */
static void etc_log(void)
{
    R10_LOG("ETC2: n=%llu rgbaMB=%.3f etcMB=%.3f enc_ms=%.3f cpu_ms=%.3f partial=%llu fallback=%llu",
        (unsigned long long)etc_stats.n, etc_stats.rgba/1048576.0, etc_stats.bytes/1048576.0,
        etc_stats.ms, __atomic_load_n(&ej.cpu_ns, __ATOMIC_RELAXED)/1e6, (unsigned long long)etc_stats.partial, (unsigned long long)etc_stats.fallback);
}

/* Opt-in fragment temporary precision; interfaces retain their original highp. */
static int gles_mediump_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("CRYO_GLES_MEDIUMP");
        on = e && e[0] == '1' && e[1] == 0;
    }
    return on;
}
static unsigned mediump_transformed, mediump_skipped, mediump_compiles;
static void mediump_log(void)
{
    R10_LOG("MEDIUMP: transformed %u skipped %u", mediump_transformed, mediump_skipped);
}

/* CRYO_GLES_CACHE=0 restores the uncached draw path (including glGetError). Read once. */
static __attribute__((noinline)) int read_gles_cache(void)
{
    const char *e = getenv("CRYO_GLES_CACHE");
    int on = !(e && e[0] == '0' && e[1] == 0);
    R10_LOG("GLES cache %d", on);
    return on;
}

static inline int gles_cache_on(void)
{
    static int on = -1;
    if (on < 0) on = read_gles_cache();
    return on;
}

/* CRYO_GLES_VB_RANGE=0 streams dynamic VBs as a whole-buffer ring slice (the previous path). Read once. */
static int gles_vb_range_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("CRYO_GLES_VB_RANGE");
        on = !(e && e[0] == '0' && e[1] == 0);
        R10_LOG("GLES vb range %d", on);
    }
    return on;
}

/* CRYO_GLES_LEAN=0 restores per-upload UBO calloc, ring first-touch, and uncached EGL/uniforms.
 * Read once. Default on. */
static int gles_lean_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("CRYO_GLES_LEAN");
        on = !(e && e[0] == '0' && e[1] == 0);
        R10_LOG("GLES lean %d", on);
    }
    return on;
}

/* glGetError and KHR_debug only for the old path, or when a debug switch is set. */
static __attribute__((noinline)) int read_gles_diag(void)
{
    const char *debug = getenv("BIOSHOCK_R10_DEBUG");
    const char *trace = getenv("BIOSHOCK_R10_TRACE");
    return !gles_cache_on() || (debug && atoi(debug) != 0) || trace != NULL;
}

static inline int gles_diag_on(void)
{
    static int on = -1;
    if (on < 0) on = read_gles_diag();
    return on;
}

/* QA waits for menu-readback.ppm. In a normal session the synchronous frame
 * probes and readback stall both the game and audio threads on ES 3.0. */
static int menu_probe_on(void)
{
    const char *bench = getenv("CRYO_PERF_BENCH");
    return (bench && !strcmp(bench, "1")) || gles_diag_on();
}

/* Diagnostics stop querying GL after the shared error budget is exhausted. */
static unsigned gles_error_hits, gles_debug_hits;
static int gles_debug_disabled;
static __attribute__((noinline)) void gles_check_errors(const char *site, const r10_resource *r)
{
    if (gles_debug_hits >= 40 && !gles_debug_disabled) {
        glDisable(GL_DEBUG_OUTPUT);
        gles_debug_disabled = 1;
    }
    if (gles_error_hits >= 40) return;
    GLenum e;
    while (gles_error_hits < 40 && (e = glGetError()) != GL_NO_ERROR) {
        ++gles_error_hits;
        R10_LOG("GLESDBG error %04X site=%s format=%s size=%ux%ux%u mips=%u layers=%u", e, site,
                r && r->fmt ? r->fmt->name : "n/a", r ? r->desc.width : 0, r ? r->desc.height : 0,
                r ? r->desc.depth : 0, r ? r->desc.mips : 0, r ? r->desc.layers : 0);
    }
}
static inline void gles_check(const char *site, const r10_resource *r)
{
    if (gles_diag_on()) gles_check_errors(site, r);
}

/* Shadows of GL bindings. Invalid means "do the call". Reset when something outside
 * these helpers changes the same state and does not restore it. */
#define GLES_TEX_UNITS 64
#define GLES_UBO_BINDS 32
/* Adreno 308 V@269 faults in oxili_gpuprogram_submitconstants_indirect
 * when the uniform range starts high in a shared streaming buffer. */
static GLuint standalone_ubo[GLES_UBO_BINDS];
static int adreno_v269, tiny_stream;
static GLuint tiny_buffers[R10_VB_SLOTS + 1];  /* one per vertex slot, last is indices */
static int shadow_prog_valid;
static GLuint shadow_prog;
static int shadow_active = -1;
typedef struct { int valid; GLenum target; GLuint tex, sampler; } gles_tex_shadow;
typedef struct { int valid; GLuint buf; GLintptr offset; GLsizei stride; } gles_vb_shadow;
typedef struct { int valid; GLuint buf; GLintptr offset; GLsizeiptr size; uint32_t gen; } gles_ubo_shadow;
static gles_tex_shadow shadow_tex[GLES_TEX_UNITS];
static gles_vb_shadow shadow_vb[16];
static int shadow_ib_valid;
static GLuint shadow_ib;
static gles_ubo_shadow shadow_ubo[GLES_UBO_BINDS];
static int shadow_fmt_valid;
static const r10_layout *shadow_fmt_layout;
static uint32_t shadow_fmt_hash;

static void gles_shadow_reset(void)
{
    shadow_prog_valid = 0;
    shadow_active = -1;
    memset(shadow_tex, 0, sizeof shadow_tex);
    memset(shadow_vb, 0, sizeof shadow_vb);
    shadow_ib_valid = 0;
    memset(shadow_ubo, 0, sizeof shadow_ubo);
    shadow_fmt_valid = 0;
}
static void gles_invalidate_textures(void)
{
    shadow_active = -1;
    memset(shadow_tex, 0, sizeof shadow_tex);
}
static void gles_invalidate_buffer(GLuint id)
{
    if (!id) return;
    for (int i = 0; i < 16; ++i) if (shadow_vb[i].valid && shadow_vb[i].buf == id) shadow_vb[i].valid = 0;
    if (shadow_ib_valid && shadow_ib == id) shadow_ib_valid = 0;
    for (int i = 0; i < GLES_UBO_BINDS; ++i) if (shadow_ubo[i].valid && shadow_ubo[i].buf == id) shadow_ubo[i].valid = 0;
}
static void gles_invalidate_program(GLuint id)
{
    if (shadow_prog_valid && shadow_prog == id) shadow_prog_valid = 0;
}
static void gles_use_program(GLuint id)
{
    if (gles_cache_on() && shadow_prog_valid && shadow_prog == id) return;
    glUseProgram(id);
    shadow_prog = id;
    shadow_prog_valid = 1;
}
static void gles_active_texture(GLenum unit)
{
    int index = (int)(unit - GL_TEXTURE0);
    if (gles_cache_on() && shadow_active == index) return;
    glActiveTexture(unit);
    shadow_active = index;
}
/* unit is the GL texture-image index. Sampler is the object actually bound (0, raw, or nearest). */
static inline __attribute__((always_inline)) void gles_bind_cached(int cache, unsigned unit, GLenum target,
                                                                 GLuint tex, GLuint sampler, int bind_tex, int bind_samp)
{
    int slot = unit < GLES_TEX_UNITS;
    gles_tex_shadow *s = slot ? &shadow_tex[unit] : NULL;
    int hit = cache && slot && s->valid;
    int set_tex = bind_tex && (!hit || s->target != target || s->tex != tex);
    int set_samp = bind_samp && (!hit || s->sampler != sampler);
    if (set_tex) {
        int activate = !cache || shadow_active != (int)unit;
        if (activate || set_samp) glq_bind_texture(unit, target, tex, sampler, activate, set_samp);
        else glBindTexture(target, tex);
        shadow_active = (int)unit;
    } else if (set_samp) glBindSampler(unit, sampler);
    else return;
    if (slot && bind_tex && bind_samp) {
        s->valid = 1; s->target = target; s->tex = tex; s->sampler = sampler;
    } else if (slot && s->valid) {
        if (bind_tex) { s->target = target; s->tex = tex; }
        if (bind_samp) s->sampler = sampler;
    }
}
static void gles_bind_texture_sampler(unsigned unit, GLenum target, GLuint tex, GLuint sampler, int bind_tex, int bind_samp)
{
    gles_bind_cached(gles_cache_on(), unit, target, tex, sampler, bind_tex, bind_samp);
}
static void gles_bind_vertex_buffer(GLuint slot, GLuint buffer, GLintptr offset, GLsizei stride)
{
    if (slot >= 16) { glBindVertexBuffer(slot, buffer, offset, stride); return; }
    gles_vb_shadow *s = &shadow_vb[slot];
    if (gles_cache_on() && s->valid && s->buf == buffer && s->offset == offset && s->stride == stride) return;
    if (caps.minor >= 2) glBindVertexBuffer(slot, buffer, offset, stride);
    s->valid = 1; s->buf = buffer; s->offset = offset; s->stride = stride;
}
static void gles_bind_element_buffer(GLuint buffer)
{
    if (gles_cache_on() && shadow_ib_valid && shadow_ib == buffer) return;
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer);
    shadow_ib_valid = 1;
    shadow_ib = buffer;
}
static void gles_bind_ubo(GLuint binding, GLuint buffer, GLintptr offset, GLsizeiptr size, uint32_t gen)
{
    if (binding >= GLES_UBO_BINDS) {
        glBindBufferRange(GL_UNIFORM_BUFFER, binding, buffer, offset, size);
        return;
    }
    gles_ubo_shadow *s = &shadow_ubo[binding];
    if (gles_cache_on() && s->valid && s->buf == buffer && s->offset == offset && s->size == size && s->gen == gen) return;
    glBindBufferRange(GL_UNIFORM_BUFFER, binding, buffer, offset, size);
    s->valid = 1; s->buf = buffer; s->offset = offset; s->size = size; s->gen = gen;
}
static void GL_APIENTRY gles_debug(GLenum source, GLenum type, GLuint id, GLenum severity,
                                   GLsizei length, const GLchar *message, const void *user)
{
    (void)length; (void)user;
    if (gles_debug_hits >= 40 || (severity != GL_DEBUG_SEVERITY_HIGH && severity != GL_DEBUG_SEVERITY_MEDIUM)) return;
    ++gles_debug_hits;
    R10_LOG("GLESDBG debug id=%u type=%04X source=%04X severity=%04X %.768s", id, type, source, severity, message);
}

/* 1: this thread already has egl_context current. EGL's current context is per thread, and the
 * only eglMakeCurrent calls in render10 and android/host are in this file. Cleared on release
 * and before every make-current that might drop the context. */
static __thread int tls_gl_current;

static void gl_current(void)
{
    /* The GL thread keeps the context; guest threads must not call eglMakeCurrent. */
    if (glq_active) return;
    if (egl_context == EGL_NO_CONTEXT) return;
    if (gles_lean_on() && tls_gl_current) return;
    if (eglGetCurrentContext() == egl_context) {
        tls_gl_current = 1;
        return;
    }
    tls_gl_current = 0;
    EGLSurface s = egl_surface != EGL_NO_SURFACE ? egl_surface : egl_pbuffer;
    if (!eglMakeCurrent(egl_display, s, s, egl_context)) {
        EGLint error = eglGetError();
        /* The launcher's renderer failure policy (r10_failure.c): a lost context ends the start. */
        if (error == EGL_CONTEXT_LOST) r10_renderer_failed(1, "eglMakeCurrent: EGL_CONTEXT_LOST");
        void_fatal("[r10] GL context acquire failed %04X", error);
    }
    tls_gl_current = 1;
}

/* threads.c calls this when the guest thread gives up the machine. */
void d3d_gl_thread_release(void)
{
    if (glq_active) return;
    if (egl_context == EGL_NO_CONTEXT) return;
    if (gles_lean_on()) {
        if (!tls_gl_current && eglGetCurrentContext() != egl_context) return;
    } else if (eglGetCurrentContext() != egl_context) return;
    tls_gl_current = 0;
    if (!eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT))
        void_fatal("[r10] GL context release failed %04X", eglGetError());
}
void d3d_gl_thread_acquire(void) {}

/* CRYO_GLES_WINSCALE=1: the window buffers get the size of the game's picture and the display hardware stretches them (its own filter),
 * instead of a full screen pass that stretches into buffers of the panel's size. 0, 0 = panel size. */
static int32_t window_buf_w, window_buf_h;
/* Is this the size of the buffers that the renderer asked for, not the window's own size? (nativeSurface) */
int r10_gles_window_scaled(int w, int h) { return window_buf_w > 0 && w == window_buf_w && h == window_buf_h; }
static int window_scale_failed;

static int window_scale_on(void)
{
    static int on = -1;
    if (window_scale_failed) return 0;
    if (on < 0) { const char *e = getenv("CRYO_GLES_WINSCALE"); on = e && e[0] == '1' && !e[1]; }
    return on;
}

/* Take up the activity's current window if it changed; without one the game waits here. */
static int follow_window(void);
static void hp_flush(r10_device *d);     /* r10_halfpart.h: the half size particles go over the picture */
static void hp_touch(r10_device *d, const r10_resource *r);
/* r10_lazycopy.h */
static int lc_copy(r10_device *d, r10_resource *dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, r10_resource *src, uint32_t src_sub, const uint32_t *box);
static void lc_sync(r10_device *d, const r10_resource *r);
static void ly_sync(r10_device *d);      /* r10_layers.h */
static void lc_gone(r10_device *d, const r10_resource *r);
static void im_gone(int buffer, GLuint id, const r10_shader *s);      /* r10_icemask.h */
static void im_sampler_gone(GLuint id);
static r10_resource *lc_source(r10_resource *r);
static void follow_on_gl(void *p) { *(int *)p = follow_window(); }

static int egl_has_extension(const char *extensions, const char *name)
{
    if (!extensions || !name || !*name) return 0;
    size_t length = strlen(name);
    for (const char *at = extensions; (at = strstr(at, name)) != NULL; ++at)
        if ((at == extensions || at[-1] == ' ') && (at[length] == 0 || at[length] == ' ')) return 1;
    return 0;
}

static void fps_enable_surface_timestamps(void)
{
    egl_fps_timestamps_enabled = 0;
    if (!r10_fps_diag_enabled()) return;
    const char *extensions = (const char *)eglQueryString(egl_display, EGL_EXTENSIONS);
    if (!egl_has_extension(extensions, "EGL_ANDROID_get_frame_timestamps")) return;
    if (eglSurfaceAttrib(egl_display, egl_surface, EGL_TIMESTAMPS_ANDROID, EGL_TRUE))
        egl_fps_timestamps_enabled = 1;
    else
        R10_LOG("FPS diagnostic: eglSurfaceAttrib(EGL_TIMESTAMPS_ANDROID) failed %04X", eglGetError());
}

static int follow_window(void)
{
    if (!void_android_window_current) return egl_surface != EGL_NO_SURFACE;
    uint32_t serial;
    void *window = void_android_window_current(&serial, 0);
    if (serial == egl_window_serial && egl_surface != EGL_NO_SURFACE) return 1;
    /* Serial changed: the surface switch runs on the GL thread, which owns the context. */
    if (glq_active && !glq_on_gl_thread) {
        /* -1: the GL thread dropped the old surface and acked; the wait for a new window runs here, on the
         * guest thread, which holds the machine claim that void_blocking_begin releases. */
        for (;;) {
            int ok = 0;
            glq_run_sync(follow_on_gl, &ok);
            if (ok != -1) return ok;
            R10_LOG("GLES: surface gone, the game waits for the activity");
            void_blocking_begin();
            void_android_window_current(&serial, 1);
            void_blocking_end();
        }
    }
    eglMakeCurrent(egl_display, egl_pbuffer, egl_pbuffer, egl_context);
    tls_gl_current = 1;
    if (egl_surface != EGL_NO_SURFACE) eglDestroySurface(egl_display, egl_surface);
    egl_surface = EGL_NO_SURFACE;
    egl_window_serial = serial;
    if (void_android_window_ack) void_android_window_ack(serial);
    if (!window && glq_on_gl_thread) return -1;
    if (!window) {
        R10_LOG("GLES: surface gone, the game waits for the activity");
        void_blocking_begin();
        window = void_android_window_current(&serial, 1);
        void_blocking_end();
        egl_window_serial = serial;
    }
    EGLint visual = 0;
    eglGetConfigAttrib(egl_display, egl_config, EGL_NATIVE_VISUAL_ID, &visual);
    ANativeWindow_setBuffersGeometry((ANativeWindow *)window, window_buf_w, window_buf_h, visual);
    egl_surface = eglCreateWindowSurface(egl_display, egl_config, (EGLNativeWindowType)window, NULL);
    tls_gl_current = 0;
    if (egl_surface == EGL_NO_SURFACE || !eglMakeCurrent(egl_display, egl_surface, egl_surface, egl_context)) {
        EGLint error = eglGetError();
        R10_LOG("GLES: window surface failed %04X", error);
        eglMakeCurrent(egl_display, egl_pbuffer, egl_pbuffer, egl_context);
        tls_gl_current = 1;
        egl_surface = EGL_NO_SURFACE;
        if (void_android_window_ack) void_android_window_ack(serial);
        /* A lost context ends the start; a window the driver refuses before the first frame means OpenGL ES did
           not start (one that went away meanwhile, EGL_BAD_NATIVE_WINDOW, is no failure: the next one tries). */
        if (error == EGL_CONTEXT_LOST) r10_renderer_failed(1, "eglMakeCurrent: EGL_CONTEXT_LOST");
        if (!r10_renderer_has_presented() && error != EGL_BAD_NATIVE_WINDOW) {
            char reason[96];
            snprintf(reason, sizeof reason, "eglCreateWindowSurface: EGL error %04X", (unsigned)error);
            r10_renderer_failed(0, reason);
        }
        return 0;
    }
    tls_gl_current = 1;
    eglSwapInterval(egl_display, r10_swap_interval());
    fps_enable_surface_timestamps();
    R10_LOG("GLES: presenting into a new window surface");
    if (void_android_window_ack) void_android_window_ack(serial);
    return 1;
}

/* ------------------------------------------------------------------ backend objects */
typedef struct gl_res {
    r10_solid_rgb solid;
    GLuint id;                   /* buffer or texture */
    GLenum target;
    GLenum internal, format, type;
    GLenum etc2; int etc2_alpha_known, etc2_has_alpha;
    int live_kind; long long live_bytes;   /* r10_etcback.h */
    uint8_t **etc_bc; /* original BC blocks for format-changing texture copies */
    uint8_t **etc_shadow; /* allocated only for a boxed update backed by a guest shadow */
    int compressed, decoded, convert;   /* decoded: BC stored as RGBA8; convert: CPU conversion of uploads */
    int gs_decoded_seen;         /* first actual CPU decode/upload for this GL storage */
    unsigned ts_epoch, ts_first[3];
    int ts_head[3];
    uint64_t ts_first_key[3];
    int converted;               /* the converted pack's blocks (r10_pack.c): ASTC 4x4 or ETC2 RGBA8 EAC */
    int base_level, max_level;   /* the levels the last bound view selected */
    uint64_t slice_version;      /* dynamic buffers: the version whose ring slice is current */
    uint32_t slice_offset, slice_lo, slice_hi;   /* wide: ring offset of byte 0. tight: ring offset of slice_lo */
    uint32_t slice_generation;
    int slice_tight;             /* 1: slice holds only [slice_lo, slice_hi), not the whole buffer */
    uint32_t cb_offset, cb_bytes, cb_need; uint64_t cb_version; uint32_t cb_generation;   /* constant buffer upload of the ring */
    uint64_t data_version;       /* DEFAULT constant buffers: bumped when `data` changes; cb_version is the uploaded copy */
    uint8_t *data;               /* constant buffers of DEFAULT usage: the bytes UpdateSubresource wrote */
    int half;                    /* storage of half the width and height (r10_lighthalf.h) */
    int alpha_known; float alpha;       /* the same alpha everywhere (r10_lazycopy.h) */
    unsigned ly_read;            /* read by a light that runs later (r10_layers.h) */
    int ld_alpha;                /* light accumulator whose alpha is 1 everywhere (r10_lightdirect.h) */
} gl_res;

#include "r10_tilesave.h"

typedef struct gl_view {
    GLuint tex;
    GLenum target;
    int level, layer, layers, base, levels, depth_stencil;
    uint64_t buffer_version;      /* only for typed buffer SRVs */
} gl_view;
/* Names for buffers and textures, 256 at a time. glGen* has to wait until the GL thread has done everything that is in the queue: 3000 waits in a level
 * load, each behind the uploads before it. A half of the pool is filled again on the GL thread while the other half is used up. */
enum { GL_NAMES = 256 };
typedef struct { GLuint name[2][GL_NAMES]; int texture, half, at; _Atomic int ready[2]; } gl_name_pool;
static gl_name_pool gl_texture_names = { .texture = 1, .at = GL_NAMES }, gl_buffer_names = { .at = GL_NAMES };
static pthread_mutex_t gl_names_lock = PTHREAD_MUTEX_INITIALIZER;
typedef struct { gl_name_pool *pool; int half; } gl_names_fill;
static void gl_names_run(void *p)          /* GL thread */
{
    const gl_names_fill *f = p;
    if (f->pool->texture) glGenTextures(GL_NAMES, f->pool->name[f->half]); else glGenBuffers(GL_NAMES, f->pool->name[f->half]);
    atomic_store_explicit(&f->pool->ready[f->half], 1, memory_order_release);
}
static GLuint gl_name(gl_name_pool *pool)
{
    GLuint name = 0;
    if (!glq_active || glq_on_gl_thread) { if (pool->texture) glGenTextures(1, &name); else glGenBuffers(1, &name); return name; }
    pthread_mutex_lock(&gl_names_lock);
    if (pool->at == GL_NAMES) {
        gl_names_fill next = { pool, !pool->half }, again = { pool, pool->half };
        if (!atomic_load_explicit(&pool->ready[next.half], memory_order_acquire)) glq_run_sync(gl_names_run, &next);
        atomic_store_explicit(&pool->ready[again.half], 0, memory_order_relaxed);
        glq_run_async(gl_names_run, &again, (uint32_t)sizeof again);
        pool->half = next.half; pool->at = 0;
    }
    name = pool->name[pool->half][pool->at++];
    pthread_mutex_unlock(&gl_names_lock);
    return name;
}

static GLuint view_texture(const r10_view *v) { return v && v->be ? ((const gl_view *)v->be)->tex : 0; }
/* id: as the game described it; raw: without sRGB decode ("HDR off"); nearest: for depth textures,
 * which OpenGL ES samples only with nearest filtering unless they compare. */
typedef struct gl_sampler { GLuint id, raw, nearest; int compare; } gl_sampler;
typedef struct gl_shader { GLuint id; int waiting; /* not compiled yet, shader_id() */ GLuint solid_id; GLuint icb; uint32_t icb_size; int mediump; GLuint highp_id; GLuint ld_id; int ld_k;
    uint32_t cb_declared;
    GLuint early_id, a2c_id, zero_id[3], half_id[5], blur_id[4]; int blur_tried[4], early_tried, a2c_tried, zero_tried[3], half_tried[5]; /* r10_fragopts.h */
    GLuint ice_id[5]; int ice_tried[5]; /* r10_icemask.h */ } gl_shader;

typedef struct gl_program {
    r10_shader *vs, *ps;
    GLuint id;
    GLint base_vertex_loc, base_instance_loc, a2c_loc, light_color_loc, light_scale_loc, ice_loc;
    int draw_params_known, a2c_set, solid;
    r10_gl_bindings vs_bind, ps_bind;
    GLint solid_loc;
    int ub_bv_valid, ub_bi_valid, ub_solid_valid;
    int32_t ub_bv, ub_bi;
    float ub_solid_r, ub_solid_g, ub_solid_b;
    uint32_t ubo_bytes[32];
    uint32_t epoch;              /* lh_epoch when its uniforms were sent */
    struct gl_program *next;
} gl_program;

#define PROGRAM_BUCKETS 4096
static gl_program *programs[PROGRAM_BUCKETS];
static GLuint null_fragment;
static GLuint vao, fluid_vao, draw_fbo, read_fbo;
static GLuint present_program, present_vs, present_fs;
static GLint present_rect_loc;
static GLuint gamma_program;
static GLint gamma_rect_loc, gamma_curve_loc;
static int gamma_attempted;

typedef struct fbo_entry {
    uint64_t key[9];
    GLuint fbo;
    GLenum status;               /* glCheckFramebufferStatus from the create that attached this key */
    int status_known;
    struct fbo_entry *next;
} fbo_entry;
#define FBO_BUCKETS 512
static fbo_entry *fbos[FBO_BUCKETS];

/* ------------------------------------------------------------------ the ring */
/* A slice or constant buffer uploaded in generation G is also read by the draws of up to RING_REUSE later
 * generations (stream_buffer, bind_constant_buffers).  Its segment may be overwritten only when the GPU has finished
 * generation G + RING_REUSE, not G: waiting for G alone let the CPU overwrite matrices that queued frames still had
 * to read (found by reading; not the cause of owner item 0). */
#define RING_SEGMENTS 6u
#define RING_SEGMENT_MAX (16u << 20)
static uint32_t RING_SEGMENT = RING_SEGMENT_MAX;      /* set once by ring_init */
#define RING_REUSE 2u
#define RING_STALE(generation) ((generation) + RING_REUSE < ring_generation)
static GLuint ring_buffer;
static int ring_map_ranges;
static uint8_t *ring_map;
static GLsync ring_fence[RING_SEGMENTS];
static uint32_t ring_segment, ring_used, ring_generation = 1;
/* Padded constant buffers (a skinned vertex shader declares 64 KB and the game fills 3.8 KB) take 64 KB slots from the
 * top of the segment downwards, everything else grows from the bottom. A slot keeps the zeros of its last use, so a
 * new upload clears only what was not zero there: bytes from ring_dirty on are zero. CRYO_GLES_RING_TAIL=0: off. */
#define RING_SLOT_MIN (16u << 10)
static uint32_t RING_SLOT = 64u << 10;                 /* the size of these blocks (caps.max_ubo); set once by ring_init */
static uint32_t ring_top = RING_SEGMENT_MAX;
static uint32_t ring_dirty[RING_SEGMENTS][RING_SEGMENT_MAX / RING_SLOT_MIN];
static int ring_tail_on(void)
{
    static int on = -1;
    if (on < 0) { const char *env = getenv("CRYO_GLES_RING_TAIL"); on = ring_map && !(env && env[0] == '0' && !env[1]); }
    return on;
}
static GLint ubo_align = 256;
/* Summary-window counters (r10_gles_ring_take). CLOCK_MONOTONIC via r10_now_ns. */
static uint64_t ring_stat_allocs, ring_stat_alloc_bytes, ring_stat_copy_bytes;
static uint64_t ring_stat_switches, ring_stat_waits, ring_stat_wait_us, ring_stat_swap_us;

/* Collect only in explicit CBTRIM A/B runs. Ring reservations include the
 * zero tail, whereas writes count only bytes actually copied or cleared.
 * The remainder of the ring is vertex/index/typed buffer streaming. */
static int ring_detail;
static unsigned cb_trim_mode;
static struct {
    uint64_t count, reserved, copied, live, short_block, long_block, stale;
} ring_cb;

static void ring_cb_note(uint32_t width, uint32_t block, uint32_t reserved, uint64_t copied, int stale)
{
    ++ring_cb.count;
    ring_cb.reserved += reserved;
    ring_cb.copied += copied;
    uint32_t live = width < reserved ? width : reserved;
    ring_cb.live += live;
    if (block && block < live) ring_cb.short_block += live - block;
    if (block > live) ring_cb.long_block += block - live;
    if (stale) ++ring_cb.stale;
}

void r10_gles_ring_report(uint64_t frame, uint64_t frames, uint64_t allocs, uint64_t reserved, uint64_t copied)
{
    if (!ring_detail) return;
    if (frames) {
        double mb = 1.0 / (1048576.0 * frames);
        R10_LOG("GLES ring frame %llu per-frame MiB UBO n=%.1f stale=%.1f alloc=%.3f copy=%.3f live=%.3f "
                "excess_live=%.3f declared_padding=%.3f geometry n=%.1f alloc=%.3f copy=%.3f",
                (unsigned long long)frame, (double)ring_cb.count / frames, (double)ring_cb.stale / frames,
                ring_cb.reserved * mb, ring_cb.copied * mb, ring_cb.live * mb,
                ring_cb.short_block * mb, ring_cb.long_block * mb,
                (double)(allocs - ring_cb.count) / frames, (reserved - ring_cb.reserved) * mb, (copied - ring_cb.copied) * mb);
    }
    memset(&ring_cb, 0, sizeof ring_cb);
}

/* Bytes of one segment. The ring is touched in full at the start, so it is real memory. A phone with little of it gets 10 MB: the heaviest known place
 * (bios90) takes 8.2 MB per frame with blocks of 16 KB, the game's largest immediate mesh has 4.3 MB. CRYO_GLES_RING_MB=5..16: test override. */
static uint32_t ring_segment_bytes(void)
{
    const char *e = getenv("CRYO_GLES_RING_MB");
    int mb = e ? atoi(e) : 0;
    if (mb < 5 || mb > 16) mb = limited_ram() ? 5 : low_memory() ? 10 : 16;
    return (uint32_t)mb << 20;
}

static int ring_init(void)
{
    ring_top = RING_SEGMENT = ring_segment_bytes();
    while (caps.max_ubo && RING_SLOT > (uint32_t)caps.max_ubo && RING_SLOT > RING_SLOT_MIN) RING_SLOT /= 2;
    glGenBuffers(1, &ring_buffer);
    glBindBuffer(GL_COPY_WRITE_BUFFER, ring_buffer);
    GLsizeiptr size = (GLsizeiptr)RING_SEGMENTS * RING_SEGMENT;
    if (caps.buffer_storage) {
        caps.BufferStorage(GL_COPY_WRITE_BUFFER, size, NULL, GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
        ring_map = (uint8_t *)glMapBufferRange(GL_COPY_WRITE_BUFFER, 0, size,
                                               GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT_EXT | GL_MAP_COHERENT_BIT_EXT);
    }
    if (!ring_map) {
        ring_map_ranges = caps.minor == 0;
        R10_LOG("GLES: no persistent mapping; uploads use %s", ring_map_ranges ? "glMapBufferRange" : "glBufferSubData");
        glBufferData(GL_COPY_WRITE_BUFFER, size, NULL, GL_STREAM_DRAW);
    } else if (gles_lean_on()) {
        /* First-touch of this coherent map faults in clear_page under ring_write. Touch every page once. */
        memset(ring_map, 0, (size_t)size);
    }
    for (uint32_t s = 0; s < RING_SEGMENTS; ++s)
        for (uint32_t i = 0; i < RING_SEGMENT / RING_SLOT; ++i) ring_dirty[s][i] = gles_lean_on() ? 0 : RING_SLOT;
    gles_check("ring buffer create", NULL);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &ubo_align);
    if (ubo_align < 16) ubo_align = 16;
    return 1;
}

static void ring_next_segment(void)
{
    ++ring_stat_switches;
    ring_fence[ring_segment] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (!ring_fence[ring_segment]) ring_map_ranges = 0;
    for (uint32_t i = 0; i * RING_SLOT < ring_used; ++i) ring_dirty[ring_segment][i] = RING_SLOT;
    ring_segment = (ring_segment + 1) % RING_SEGMENTS;
    ring_used = 0;
    ring_top = RING_SEGMENT;
    ++ring_generation;
    /* The segment was written in generation N - RING_SEGMENTS; its last reader is RING_REUSE generations younger. */
    uint32_t last_reader = (ring_segment + RING_REUSE) % RING_SEGMENTS;
    if (ring_fence[last_reader]) {
        uint64_t wait_start = r10_now_ns();
        unsigned batch = glq_batch_pause();   /* lend_end waits for the borrower: not with the GL queue locked */
        void_machine_lend_begin();   /* the audio producer may render meanwhile (threads.c, Loans) */
        uint64_t call_start = r10_now_ns();
        GLenum r = glClientWaitSync(ring_fence[last_reader], GL_SYNC_FLUSH_COMMANDS_BIT, 2000000000ull);
        ring_stat_wait_us += (r10_now_ns() - call_start) / 1000;
        ++ring_stat_waits;
        void_machine_lend_end();
        glq_batch_resume(batch);
        if (r10_dev) r10_dev->stats.wait_us += (uint32_t)((r10_now_ns() - wait_start) / 1000);
        if (r == GL_TIMEOUT_EXPIRED || r == GL_WAIT_FAILED) {
            ring_map_ranges = 0; /* The driver must synchronize the next uploads itself. */
            R10_LOG("GLES: ring wait %04X", r);
        }
        glDeleteSync(ring_fence[last_reader]);
        ring_fence[last_reader] = 0;
    }
}

/* Room for `bytes` (aligned); returns the ring offset. */
static uint32_t ring_alloc(uint32_t bytes, uint32_t align)
{
    if (bytes > RING_SEGMENT) {
        static unsigned logged;
        if (logged++ < 8) R10_LOG("GLES: %u bytes do not fit a ring segment", bytes);
        return UINT32_MAX;
    }
    uint32_t at = (ring_used + align - 1) & ~(align - 1);
    if (at + bytes > ring_top) { ring_next_segment(); at = 0; }
    ring_used = at + bytes;
    ++ring_stat_allocs;
    ring_stat_alloc_bytes += bytes;
    return ring_segment * RING_SEGMENT + at;
}

static void ring_upload_range(uint32_t offset, const void *data, uint32_t bytes)
{
    if (ring_map_ranges) glq_write_ring(offset, bytes, data);
    else glBufferSubData(GL_COPY_WRITE_BUFFER, offset, bytes, data);
}

static void ring_write(uint32_t offset, const void *data, uint32_t bytes)
{
    if (ring_map) memcpy(ring_map + offset, data, bytes);
    else {
        glBindBuffer(GL_COPY_WRITE_BUFFER, ring_buffer);
        ring_upload_range(offset, data, bytes);
    }
    ring_stat_copy_bytes += bytes;
    gles_check("ring buffer upload", NULL);
}

/* Zero-filled source for a glBufferSubData tail when the ring is not mapped. Grown, never shrunk. */
static uint8_t *ubo_zero;
static uint32_t ubo_zero_cap;

static int ubo_zero_ensure(uint32_t bytes)
{
    if (bytes <= ubo_zero_cap) return 1;
    uint8_t *next = (uint8_t *)calloc(1, bytes);
    if (!next) return 0;
    free(ubo_zero);
    ubo_zero = next;
    ubo_zero_cap = bytes;
    return 1;
}

/* Live bytes then a zero tail. `bytes` is what a padded UBO upload used to calloc. */
static int ring_write_padded(uint32_t offset, const void *data, uint32_t live, uint32_t bytes)
{
    if (live > bytes) live = bytes;
    uint32_t tail = bytes - live;
    if (!ring_map && tail && !ubo_zero_ensure(tail)) return 0;
    if (ring_map) {
        if (live) memcpy(ring_map + offset, data, live);
        if (tail) memset(ring_map + offset + live, 0, tail);
    } else {
        glBindBuffer(GL_COPY_WRITE_BUFFER, ring_buffer);
        if (live) ring_upload_range(offset, data, live);
        if (tail) ring_upload_range(offset + live, ubo_zero, tail);
    }
    ring_stat_copy_bytes += bytes;
    gles_check("ring buffer upload", NULL);
    return 1;
}

/* `live` bytes and zeros up to RING_SLOT; returns the ring offset. */
static uint32_t ring_write_slot(const void *data, uint32_t live)
{
    if (ring_top < RING_SLOT || ring_top - RING_SLOT < ring_used) ring_next_segment();
    ring_top -= RING_SLOT;
    uint32_t at = ring_segment * RING_SEGMENT + ring_top, *dirty = &ring_dirty[ring_segment][ring_top / RING_SLOT];
    memcpy(ring_map + at, data, live);
    if (*dirty > live) { memset(ring_map + at + live, 0, *dirty - live); ring_stat_copy_bytes += *dirty - live; }
    *dirty = live;
    ++ring_stat_allocs;
    ring_stat_alloc_bytes += RING_SLOT;
    ring_stat_copy_bytes += live;
    return at;
}

void r10_gles_ring_take(uint64_t *allocs, uint64_t *alloc_bytes, uint64_t *copy_bytes,
                        uint64_t *switches, uint64_t *waits, uint64_t *wait_us, uint64_t *swap_us)
{
    *allocs = ring_stat_allocs; *alloc_bytes = ring_stat_alloc_bytes; *copy_bytes = ring_stat_copy_bytes;
    *switches = ring_stat_switches; *waits = ring_stat_waits; *wait_us = ring_stat_wait_us; *swap_us = ring_stat_swap_us;
    ring_stat_allocs = ring_stat_alloc_bytes = ring_stat_copy_bytes = 0;
    ring_stat_switches = ring_stat_waits = ring_stat_wait_us = ring_stat_swap_us = 0;
}

/* ------------------------------------------------------------------ helpers */
static gl_res *res_be(r10_resource *r) { return (gl_res *)r->be; }

/* Indexed range is only consumed by stream_buffer. Static GL buffers do not need it. */
int r10_gles_vb_all_static(const r10_device *d)
{
    const r10_layout *l;
    if (!gles_cache_on() || !d) return 0;
    l = d->st.layout;
    if (!l) return 1;
    for (uint32_t slots = l->slot_mask; slots; slots &= slots - 1) {
        uint32_t slot = __builtin_ctz(slots);
        r10_resource *vb;
        gl_res *g;
        vb = d->st.vb[slot].buf;
        if (!vb) continue;
        g = (gl_res *)vb->be;
        if (!g || !g->id || vb->discards) return 0;
    }
    return 1;
}

static GLenum tex_target(const r10_resource *r)
{
    if (r->desc.dim == R10_DIM_TEXTURE3D) return GL_TEXTURE_3D;
    if (r->desc.misc & D3D10_RESOURCE_MISC_TEXTURECUBE) return r->desc.layers > 6 ? GL_TEXTURE_CUBE_MAP_ARRAY : GL_TEXTURE_CUBE_MAP;
    return r->desc.layers > 1 ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D;
}

static int format_usable(const r10_format *f)
{
    if (!f->gl_internal) return 0;
    if (f->kind == R10_FMT_BC) {
        /* Per format: the sRGB S3TC formats have an extension of their own, and BC1 can come alone. */
        if (gles_test_no_bc()) return 0;
        if (f->bc > 3) return caps.rgtc;
        if (f->srgb && !caps.s3tc_srgb) return 0;
        return f->bc == 1 ? caps.s3tc || caps.dxt1 : caps.s3tc;
    }
    if (f->gl_internal == 0x805B || f->gl_internal == 0x822C || f->gl_internal == 0x822A || f->gl_internal == 0x8F9B ||
        f->gl_internal == 0x8F99 || f->gl_internal == 0x8F98) return caps.norm16;
    return 1;
}

/* Converts `w x h` texels of a subresource to what the texture stores; returns the data to upload
 * (`owned` must be freed) and its row pitch. */
static const void *convert_upload(r10_resource *r, gl_res *g, const void *data, uint32_t w, uint32_t h, uint32_t pitch,
                                  void **owned, uint32_t *out_pitch)
{
    const r10_format *f = r->fmt;
    *owned = NULL;
    *out_pitch = pitch;
    if (g->decoded) {
        uint8_t *rgba = (uint8_t *)malloc((size_t)w * h * 4);
        r10_bc_decode(f->bc, f->dxgi == 81 || f->dxgi == 84, (const uint8_t *)data, w, h, pitch, rgba, w * 4);
        *owned = rgba;
        *out_pitch = w * 4;
        return rgba;
    }
    if (f->gl_swizzle == 1) {           /* BGRA -> RGBA */
        uint8_t *out = (uint8_t *)malloc((size_t)w * h * 4);
        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t *s = (const uint8_t *)data + (size_t)y * pitch;
            uint8_t *d = out + (size_t)y * w * 4;
            for (uint32_t x = 0; x < w; ++x) {
                d[4 * x] = s[4 * x + 2]; d[4 * x + 1] = s[4 * x + 1]; d[4 * x + 2] = s[4 * x];
                d[4 * x + 3] = f->gl_alpha_one ? 255 : s[4 * x + 3];
            }
        }
        *owned = out;
        *out_pitch = w * 4;
        return out;
    }
    if (f->gl_swizzle == 2) {           /* B5G5R5A1 -> RGBA8 */
        uint8_t *out = (uint8_t *)malloc((size_t)w * h * 4);
        for (uint32_t y = 0; y < h; ++y) {
            const uint16_t *s = (const uint16_t *)((const uint8_t *)data + (size_t)y * pitch);
            uint8_t *d = out + (size_t)y * w * 4;
            for (uint32_t x = 0; x < w; ++x) {
                uint16_t v = s[x];
                uint32_t b = v & 31, gg = (v >> 5) & 31, rr = (v >> 10) & 31;
                d[4 * x] = (uint8_t)(rr << 3 | rr >> 2); d[4 * x + 1] = (uint8_t)(gg << 3 | gg >> 2);
                d[4 * x + 2] = (uint8_t)(b << 3 | b >> 2); d[4 * x + 3] = (v & 0x8000) ? 255 : 0;
            }
        }
        *owned = out;
        *out_pitch = w * 4;
        return out;
    }
    return data;
}

/* Original BC bytes permit re-encoding copies between RGB8 and punchthrough storage.
 * Do not fabricate untouched texels when the first upload is a partial box. */
#include "r10_etcback.h"
static int etc_copying;      /* a copy fills the texture: r10_etcback.h */
static void etc_remember(r10_resource *r,gl_res *g,unsigned sub,unsigned x,unsigned y,unsigned w,unsigned h,const void *data,unsigned pitch)
{
    if(!g->etc2 || (x&3) || (y&3)) return;
    unsigned lw,lh,ld; r10_subresource_size(r,sub,&lw,&lh,&ld);
    int whole=!x&&!y&&w==lw&&h==lh;
    if((!whole || (etc_copying && keep_bc_on() != 1)) && (!g->etc_bc || !g->etc_bc[sub])) return;
    if(!g->etc_bc) g->etc_bc=calloc(r->subresources,sizeof(*g->etc_bc));
    if(!g->etc_bc) return;
    unsigned row=((lw+3)/4)*r->fmt->bytes;
    if(!g->etc_bc[sub]) { g->etc_bc[sub]=malloc((size_t)row*((lh+3)/4)); if(g->etc_bc[sub]) live_add(LIVE_BLOCKS,1,(long long)row*((lh+3)/4)); }
    if(!g->etc_bc[sub]) return;
    uint8_t *dst=g->etc_bc[sub]+(size_t)(y/4)*row+(x/4)*r->fmt->bytes;
    for(unsigned by=0;by<(h+3)/4;by++) memmove(dst+(size_t)by*row,(const uint8_t *)data+(size_t)by*pitch,((w+3)/4)*r->fmt->bytes);
}

static void upload_level(r10_resource *r, gl_res *g, uint32_t sub, uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h,
                         uint32_t depth, const void *data, uint32_t pitch, uint32_t slice)
{
    CRYO_LS_SCOPE(CLS_UPLOAD, 0);
    CRYO_LS_SITE("render.upload", 0, 0);
    r10_solid_upload(&g->solid, r, sub, x, y, z, w, h, depth, data, pitch);
    uint32_t mip = sub % r->desc.mips, layer = sub / r->desc.mips;
    uint32_t lw, lh, ld;
    r10_subresource_size(r, sub, &lw, &lh, &ld);
    if(g->etc2) {
        unsigned uw=x+w>lw?lw-x:w,uh=y+h>lh?lh-y:h;
        etc_remember(r,g,sub,x,y,uw,uh,data,pitch);
        int partial=x||y||uw!=lw||uh!=lh;
        if(partial) ++etc_stats.partial;
        int unaligned=(x&3)||(y&3)||((uw&3)&&x+uw!=lw)||((uh&3)&&y+uh!=lh);
        if(unaligned) {
            static int logged;
            if(!logged++) R10_LOG("ETC2: unaligned partial update; reconstruct enclosing blocks from CPU shadow if available");
        }
        uint8_t *full=g->etc_shadow?g->etc_shadow[sub]:NULL;
        if(unaligned && !full) {
            if((g->etc_bc && g->etc_bc[sub]) || (r->shadow && r->sub_offset && r->sub_pitch)) {
                if(!g->etc_shadow) g->etc_shadow=calloc(r->subresources,sizeof(*g->etc_shadow));
                if(g->etc_shadow) full=g->etc_shadow[sub]=malloc((size_t)lw*lh*4);
                if(full) {
                    const void *bc=g->etc_bc && g->etc_bc[sub]?g->etc_bc[sub]:GPTR(r->shadow+r->sub_offset[sub]);
                    unsigned bc_pitch=g->etc_bc && g->etc_bc[sub]?((lw+3)/4)*r->fmt->bytes:r->sub_pitch[sub];
                    r10_bc_decode(r->fmt->bc,0,bc,lw,lh,bc_pitch,full,lw*4);
                }
            }
            if(!full && layer==0 && (full=etc_read_back(r,g,sub,0,0,lw,lh))) {
                if(!g->etc_shadow) g->etc_shadow=calloc(r->subresources,sizeof(*g->etc_shadow));
                if(g->etc_shadow) g->etc_shadow[sub]=full; else {free(full);full=NULL;}
            }
            if(!full) {
                if(!etc_stats.fallback++) R10_LOG("ETC2: unaligned partial update skipped (no CPU shadow)");
                return;
            }
        }
        /* Keep an existing BC Map shadow current for later enclosing-region reconstruction. */
        if(!unaligned && r->shadow && r->sub_offset && r->sub_pitch) {
            uint8_t *dst=(uint8_t *)GPTR(r->shadow+r->sub_offset[sub])+(y/4)*r->sub_pitch[sub]+(x/4)*r->fmt->bytes;
            for(unsigned row=0;row<(uh+3)/4;row++)
                memmove(dst+(size_t)row*r->sub_pitch[sub],(const uint8_t *)data+(size_t)row*pitch,((uw+3)/4)*r->fmt->bytes);
        }
        uint8_t *region=NULL;
        if(full) {
            uint8_t *patch=malloc((size_t)uw*uh*4);
            if(!patch) {++etc_stats.fallback;return;}
            r10_bc_decode(r->fmt->bc,0,data,uw,uh,pitch,patch,uw*4);
            for(unsigned row=0;row<uh;row++) memcpy(full+((size_t)(y+row)*lw+x)*4,patch+(size_t)row*uw*4,uw*4);
            free(patch);
            unsigned right=(x+uw+3)&~3u,bottom=(y+uh+3)&~3u;
            x&=~3u;y&=~3u;uw=(right>lw?lw:right)-x;uh=(bottom>lh?lh:bottom)-y;
            region=malloc((size_t)uw*uh*4);
            if(!region) {++etc_stats.fallback;return;}
            for(unsigned row=0;row<uh;row++) memcpy(region+(size_t)row*uw*4,full+((size_t)(y+row)*lw+x)*4,uw*4);
        }
        unsigned fmt=((g->etc2 & ~1u)-0x9274u)/2;
        size_t bytes=r10_etc2_size(uw,uh,fmt);
        glBindTexture(g->target,g->id);gles_invalidate_textures();
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        const int flat=g->target==GL_TEXTURE_2D || g->target==GL_TEXTURE_CUBE_MAP;
        const uint64_t etc_start=r10_now_ns();
        for(unsigned k=0;k<depth;k++) {
            ej_upload u={NULL,g->target==GL_TEXTURE_CUBE_MAP?GL_TEXTURE_CUBE_MAP_POSITIVE_X+layer:g->target,g->etc2,(GLint)mip,(GLint)x,(GLint)y,(GLint)layer,(GLsizei)uw,(GLsizei)uh,(GLsizei)bytes,flat};
            if(region) {
                uint8_t *packed=malloc(bytes);
                if(!packed) {++etc_stats.fallback;break;}
                r10_etc2_encode(region,uw,uh,uw*4,fmt,packed);
                if(flat) glCompressedTexSubImage2D(u.target,mip,x,y,uw,uh,g->etc2,bytes,packed);
                else glCompressedTexSubImage3D(u.target,mip,x,y,layer,uw,uh,1,g->etc2,bytes,packed);
                free(packed);
            } else if(!ej_submit(&u,r->fmt->bc,fmt,(const uint8_t *)data+(size_t)k*slice,pitch)) {++etc_stats.fallback;break;}
            etc_stats.rgba+=(uint64_t)uw*uh*4;etc_stats.bytes+=bytes;
            loadstat.bytes += bytes;
            gles_check("ETC2 upload",r);
        }
        etc_stats.ms+=(r10_now_ns()-etc_start)/1e6;
        free(region);return;
    }
    glBindTexture(g->target, g->id);
    gles_invalidate_textures();
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (g->compressed) {
        /* Whole blocks: Direct3D boxes of BC textures are block aligned. The converted pack's blocks are 16 bytes. */
        uint32_t block = g->converted ? R10_PACK_BLOCK_BYTES : r->fmt->bytes;
        uint32_t bw = (w + 3) / 4, bh = (h + 3) / 4, bytes = bw * bh * block;
        uint8_t *packed = (uint8_t *)malloc(bytes ? bytes : 1);
        for (uint32_t row = 0; row < bh; ++row) memcpy(packed + row * bw * block, (const uint8_t *)data + (size_t)row * pitch, bw * block);
        uint32_t uw = x + w > lw ? lw - x : w, uh = y + h > lh ? lh - y : h;
        if (g->target == GL_TEXTURE_CUBE_MAP)
            glCompressedTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer, (GLint)mip, (GLint)x, (GLint)y, (GLsizei)uw, (GLsizei)uh, g->internal, (GLsizei)bytes, packed);
        else if (g->target == GL_TEXTURE_2D)
            glCompressedTexSubImage2D(GL_TEXTURE_2D, (GLint)mip, (GLint)x, (GLint)y, (GLsizei)uw, (GLsizei)uh, g->internal, (GLsizei)bytes, packed);
        else
            glCompressedTexSubImage3D(g->target, (GLint)mip, (GLint)x, (GLint)y, (GLint)(g->target == GL_TEXTURE_3D ? z : layer), (GLsizei)uw, (GLsizei)uh, 1, g->internal, (GLsizei)bytes, packed);
        gs_texture(r,g->internal)->bytes+=bytes;
        loadstat.bytes += bytes;
        gles_check("compressed upload", r);
        free(packed);
        return;
    }
    for (uint32_t k = 0; k < depth; ++k) {
        void *owned;
        uint32_t row_pitch;
        const uint8_t *src = (const uint8_t *)data + (size_t)k * slice;
        uint32_t uw = w, uh = h;
        if (g->decoded) { uw = (x + w > lw ? lw - x : w); uh = (y + h > lh ? lh - y : h); }
        const void *pixels = convert_upload(r, g, src, g->decoded ? w : w, g->decoded ? h : h, pitch, &owned, &row_pitch);
        if(g->decoded && pixels && !g->gs_decoded_seen) {
            g->gs_decoded_seen=1;++gs_texture(r,g->internal)->decoded;
        uint64_t bytes=0;for(unsigned m=0;m<r->desc.mips;m++){unsigned w=r->desc.width>>m,h=r->desc.height>>m,z=r->desc.depth>>m;bytes+=(uint64_t)(w?w:1)*(h?h:1)*(z?z:1)*r->desc.layers*4;}
        gs_big b={r->desc.width,r->desc.height,r->desc.mips,gs_src(r),bytes};
        for(unsigned i=0;i<10;i++)if(b.bytes>gs_biggest[i].bytes){gs_big t=gs_biggest[i];gs_biggest[i]=b;b=t;}
        }
        uint32_t texel = g->decoded || r->fmt->gl_swizzle ? 4 : r->fmt->bytes;
        glPixelStorei(GL_UNPACK_ROW_LENGTH, (GLint)(row_pitch / texel));
        if (g->target == GL_TEXTURE_CUBE_MAP)
            glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer, (GLint)mip, (GLint)x, (GLint)y, (GLsizei)uw, (GLsizei)uh, g->format, g->type, pixels);
        else if (g->target == GL_TEXTURE_2D)
            glTexSubImage2D(GL_TEXTURE_2D, (GLint)mip, (GLint)x, (GLint)y, (GLsizei)uw, (GLsizei)uh, g->format, g->type, pixels);
        else
            glTexSubImage3D(g->target, (GLint)mip, (GLint)x, (GLint)y, (GLint)(g->target == GL_TEXTURE_3D ? z + k : layer), (GLsizei)uw, (GLsizei)uh, 1, g->format, g->type, pixels);
        gs_tex *gt=gs_texture(r,g->internal);uint64_t bytes=(uint64_t)uw*uh*texel;gt->bytes+=bytes;if(g->decoded)gt->decoded_bytes+=bytes;
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        loadstat.bytes += bytes;
        gles_check("texture upload", r);
        free(owned);
    }
}

/* ------------------------------------------------------------------ init */
static int glbin_enabled = 1, glbin_supported;
static uint32_t gles_program_links, gles_program_links_window;
static void gl_delete_program(GLuint program);
/* The driver can take seconds to compile its first level under memory
 * pressure. Its synchronous status query uses only local GL state. Lend
 * the guest machine to the audio producer during that wait, with no queue
 * mutex held when recalling the loan. */
static GLint shader_build_status(GLuint id, int program)
{
    int lend = limited_ram() && (!glq_active || !glq_on_gl_thread);
    unsigned paused = lend ? glq_batch_pause() : 0;
    if (lend) void_machine_lend_begin();
    GLint ok = 0;
    if (program) {
        glLinkProgram(id);
        glFlush(); /* publish this shareable program before the synchronous status query */
        glGetProgramiv(id, GL_LINK_STATUS, &ok);
    } else {
        glCompileShader(id);
        glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    }
    if (lend) {
        void_machine_lend_end();
        glq_batch_resume(paused);
    }
    return ok;
}

static GLuint compile_attempt(GLenum stage, const char *text, const char *what, int inject_invariant)
{
    CRYO_LS_SCOPE(CLS_PIPE, 0);
    CRYO_LS_SITE("render.pipe", 0, 0);
    char *lowered = NULL;
    if (caps.minor < 2) {
        lowered = r10_lower_essl(text, stage == GL_VERTEX_SHADER, caps.minor);
        if (!lowered) { R10_LOG("GLES: unsupported ES 3.%d shader declaration in %s", caps.minor, what); return 0; }
        text = lowered;
    }
    GLuint s = glCreateShader(stage);
    /* D3D EQUAL-depth lighting reuses positions across independently linked
     * programs. o0 alone being invariant does not cover the clip-space fixup.
     * precise also forbids contracting its multiply/subtract into an FMA. */
    const char *version_end = stage == GL_VERTEX_SHADER ? strchr(text, '\n') : NULL;
    if (inject_invariant && version_end && !strncmp(text, "#version", 8)) {
        const char *parts[] = { text,
            caps.minor < 2 ? "invariant gl_Position;\n" : "invariant gl_Position;\nprecise gl_Position;\n", version_end + 1 };
        GLint lengths[] = { (GLint)(version_end + 1 - text),
                            (GLint)strlen(parts[1]), (GLint)strlen(parts[2]) };
        glShaderSource(s, 3, parts, lengths);
    } else {
        glShaderSource(s, 1, &text, NULL);
    }
    free(lowered);
    GLint ok = shader_build_status(s, 0);
    gles_check("shader compile", NULL);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        R10_LOG("GLES: %s does not compile: %s", what, log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint compile_source(GLenum stage, const char *text, const char *what, int inject_invariant)
{
    GLuint shader = compile_attempt(stage, text, what, inject_invariant);
    if (!shader && cb_trim_mode == 2) {
        char *retry = strdup(text);
        if (r10_cb_restore(retry, (uint32_t)caps.max_ubo)) {
            R10_LOG("GLES: retrying %s with the full uniform block", what);
            shader = compile_attempt(stage, retry, what, inject_invariant);
        }
        free(retry);
    }
    return shader;
}

static GLuint compile(GLenum stage, const char *text, const char *what)
{
    return compile_source(stage, text, what, 1);
}

static GLuint compile_final(GLenum stage, const char *text, const char *what)
{
    return compile_source(stage, text, what, 0);
}

static GLuint link(GLuint vs, GLuint fs, const char *what)
{
    CRYO_LS_SCOPE(CLS_PIPE, 0);
    CRYO_LS_SITE("render.pipe", 0, 0);
    GLuint p = glCreateProgram();
    if (glbin_enabled && glbin_supported) glProgramParameteri(p, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    GLint ok = shader_build_status(p, 1);
    gles_check("program link", NULL);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        R10_LOG("GLES: %s does not link: %s", what, log);
        gl_delete_program(p);
        return 0;
    }
    __atomic_add_fetch(&gles_program_links, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&gles_program_links_window, 1, __ATOMIC_RELAXED);
    return p;
}

/* Driver-specific binaries only accelerate variants seen in an earlier run. Binary entry points
 * use the synchronous GL-queue wrappers because their pointer arguments must remain live. */
extern const char *void_data_dir(void);
#define GLBIN_LIMIT 4096u
static r10_glbin_cache *glbin_cache;
typedef struct glbin_capture { uint64_t key; GLuint program; uint8_t state; } glbin_capture;
static glbin_capture glbin_captures[GLBIN_LIMIT];
static pthread_mutex_t glbin_capture_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t glbin_hits, glbin_misses, glbin_hits_window, glbin_misses_window;
static uint64_t glbin_driver, glbin_cache_driver;
static char glbin_path[1200];
static void warm_start(void);
static void warm_stop_and_join(void);
static void glbin_load(void);
static uint64_t glbin_program_key(uint64_t vs, uint64_t ps, uint32_t variant, uint32_t options);
static int glbin_capture_program(uint64_t key, GLuint program);
static void glbin_cancel_program(GLuint program);

static uint64_t glbin_hash(const void *data, size_t size, uint64_t h)
{
    const uint8_t *p = data;
    for (size_t i = 0; i < size; ++i) { h ^= p[i]; h *= UINT64_C(1099511628211); }
    return h;
}

static int frag_opts(void);
static uint32_t glsl_variant_options(void)
{
    return (uint32_t)frag_opts() | ((uint32_t)gles_mediump_on() << 16) | ((uint32_t)caps.clip_distance << 17) |
           ((uint32_t)(caps.max_ubo < 65536) << 18) | ((uint32_t)(cb_trim_mode == 2) << 19);
}

typedef struct glbin_build_identity {
    uint64_t hash;
    int found;
} glbin_build_identity;

static int glbin_find_build_id(struct dl_phdr_info *info, size_t size, void *opaque)
{
    (void)size;
    glbin_build_identity *result = opaque;
    uintptr_t self = (uintptr_t)&glbin_load;
    int own_object = 0;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        uintptr_t start = info->dlpi_addr + ph->p_vaddr;
        if (ph->p_type == PT_LOAD && self >= start && self < start + ph->p_memsz) own_object = 1;
    }
    if (!own_object) return 0;
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_NOTE) continue;
        const uint8_t *p = (const uint8_t *)(info->dlpi_addr + ph->p_vaddr);
        const uint8_t *end = p + ph->p_memsz;
        while ((size_t)(end - p) >= sizeof(ElfW(Nhdr))) {
            const ElfW(Nhdr) *note = (const ElfW(Nhdr) *)p;
            size_t namesz = ((size_t)note->n_namesz + 3u) & ~(size_t)3u;
            size_t descsz = ((size_t)note->n_descsz + 3u) & ~(size_t)3u;
            if (namesz > (size_t)(end - p) - sizeof *note) break;
            const uint8_t *name = p + sizeof *note;
            const uint8_t *desc = name + namesz;
            if (descsz > (size_t)(end - desc)) break;
            if (note->n_type == NT_GNU_BUILD_ID && note->n_namesz == 4 && !memcmp(name, "GNU\0", 4) && note->n_descsz) {
                result->hash = glbin_hash(desc, note->n_descsz, UINT64_C(1469598103934665603));
                result->found = 1;
                return 1;
            }
            p = desc + descsz;
        }
    }
    return 1;
}

static uint64_t glbin_build_key(void)
{
    glbin_build_identity identity = {0};
    dl_iterate_phdr(glbin_find_build_id, &identity);
    if (identity.found) return identity.hash;
    static const char fallback[] = CRYO_BUILD_NAME "|" __DATE__ "|" __TIME__;
    return glbin_hash(fallback, sizeof fallback - 1, UINT64_C(1469598103934665603));
}

static void glbin_load(void)
{
    if (!glbin_enabled) return;
    const char *dir = void_data_dir();
    if (!dir || snprintf(glbin_path, sizeof glbin_path, "%s/ShaderCache/r10gl-%016llx.bin", dir,
                         (unsigned long long)glbin_driver) >= (int)sizeof glbin_path) return;
    char cache_dir[1200];
    if (snprintf(cache_dir, sizeof cache_dir, "%s/ShaderCache", dir) >= (int)sizeof cache_dir ||
        (mkdir(cache_dir, 0700) && errno != EEXIST)) {
        R10_LOG("GLES: could not create program binary cache directory");
        return;
    }
    glbin_cache = r10_glbin_cache_create(glbin_path, glbin_cache_driver, glbin_supported);
    if (!glbin_cache) { glbin_enabled = 0; return; }
    int loaded = r10_glbin_cache_load(glbin_cache);
    if (loaded > 0) R10_LOG("GLES: loaded %d program binaries", loaded);
    else if (loaded < 0) R10_LOG("GLES: rejected damaged, other-driver, or other-build program binary cache");
}



static GLuint shader_id(r10_shader *s);
/* `fs` 0: the pixel shader `ps` itself. The shaders are compiled only when there is no binary. */
static GLuint link_cached(r10_shader *vertex, r10_shader *ps, GLuint fs, uint64_t key, const char *what)
{
    if (glbin_enabled && glbin_supported && glbin_cache) {
        r10_glbin_ref binary;
        if (r10_glbin_cache_acquire(glbin_cache, key, &binary)) {
            GLuint p = glCreateProgram();
            glProgramBinary(p, binary.format, binary.bytes, (GLsizei)binary.size);
            GLint linked = 0; glGetProgramiv(p, GL_LINK_STATUS, &linked);
            r10_glbin_cache_release(glbin_cache, &binary);
            if (linked) {
                __atomic_add_fetch(&glbin_hits, 1, __ATOMIC_RELAXED);
                __atomic_add_fetch(&glbin_hits_window, 1, __ATOMIC_RELAXED);
                return p;
            }
            gl_delete_program(p);
            r10_glbin_cache_remove(glbin_cache, key);
        }
    }
    if (glbin_enabled && glbin_supported && glbin_cache) {
        __atomic_add_fetch(&glbin_misses, 1, __ATOMIC_RELAXED);
        __atomic_add_fetch(&glbin_misses_window, 1, __ATOMIC_RELAXED);
    }
    const GLuint vs = shader_id(vertex);
    if (!fs) fs = shader_id(ps);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    if (glbin_enabled && glbin_supported) glProgramParameteri(p, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    glAttachShader(p, vs); glAttachShader(p, fs);
    GLint ok = shader_build_status(p, 1);
    gles_check("program link", NULL);
    if (!ok) {
        char log[2048]; glGetProgramInfoLog(p, sizeof log, NULL, log);
        R10_LOG("GLES: %s does not link: %s", what, log); gl_delete_program(p); return 0;
    }
    glbin_capture_program(key, p);
    __atomic_add_fetch(&gles_program_links, 1, __ATOMIC_RELAXED);
    __atomic_add_fetch(&gles_program_links_window, 1, __ATOMIC_RELAXED);
    return p;
}

static const char present_vs_text[] =
    "#version 320 es\n"
    "out vec2 uv;\n"
    "void main() {\n"
    "    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));\n"
    "    uv = vec2(p.x, 1.0 - p.y);\n"
    "    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
    "}\n";
static const char present_fs_text[] =
    "#version 320 es\n"
    "precision highp float;\n"
    "in vec2 uv;\n"
    "layout(binding = 0) uniform highp sampler2D image;\n"
    "uniform vec4 rect;\n"
    "layout(location = 0) out vec4 color;\n"
    "void main() { color = vec4(texture(image, rect.xy + uv * rect.zw).rgb, 1.0); }\n";

static const char gamma_fs_text[] =
    "#version 320 es\n"
    "precision highp float;\n"
    "in vec2 uv;\n"
    "layout(binding = 0) uniform highp sampler2D image;\n"
    "uniform vec4 rect;\n"
    "uniform vec3 curve;\n"
    "layout(location = 0) out vec4 color;\n"
    "float ramp(float x) { return clamp((x > 0.0 ? curve.x * pow(x, curve.y) : 0.0) + curve.z, 0.0, 1.0); }\n"
    "void main() { vec3 x = texture(image, rect.xy + uv * rect.zw).rgb;\n"
    "    color = vec4(ramp(x.r), ramp(x.g), ramp(x.b), 1.0); }\n";

static int gles_init(r10_device *d);
static void gles_init_on_gl(void *p)
{
    struct { r10_device *d; int ok; } *a = p;
    a->ok = gles_init(a->d);
}

static int gles_init(r10_device *d)
{
    /* One closure: the context is created and made current on the GL thread and stays there. */
    if (glq_bounce_init()) {
        struct { r10_device *d; int ok; } a = { d, 0 };
        glq_run_sync(gles_init_on_gl, &a);
        return a.ok;
    }
    (void)d;
    /* Every `return 0` below names its cause for the launcher (r10_start_error; r10_device_create reports it). */
    egl_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(egl_display, NULL, NULL)) {
        EGLint error = eglGetError();
        R10_LOG("GLES: eglInitialize failed %04X", error);
        r10_start_error("eglInitialize: EGL error %04X", (unsigned)error);
        return 0;
    }
    uint32_t serial = 0;
    void *window = void_android_window_current ? void_android_window_current(&serial, 1) : NULL;
    window_mode = window != NULL;
    egl_window_serial = serial;
    const EGLint attrs[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
                             EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                             EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0, EGL_NONE };
    EGLint n = 0;
    if (!eglChooseConfig(egl_display, attrs, &egl_config, 1, &n) || !n) {
        R10_LOG("GLES: no EGL config");
        r10_start_error("eglChooseConfig: no OpenGL ES 3 RGBA8888 configuration");
        return 0;
    }
    EGLint visual = 0, red = 0, alpha = 0;
    eglGetConfigAttrib(egl_display, egl_config, EGL_NATIVE_VISUAL_ID, &visual);
    eglGetConfigAttrib(egl_display, egl_config, EGL_RED_SIZE, &red);
    eglGetConfigAttrib(egl_display, egl_config, EGL_ALPHA_SIZE, &alpha);
    R10_LOG("GLESDBG EGL config visual=%d red=%d alpha=%d window_format=%d", visual, red, alpha,
            window ? ANativeWindow_getFormat((ANativeWindow *)window) : -1);
    if (window) ANativeWindow_setBuffersGeometry((ANativeWindow *)window, 0, 0, visual);
    const EGLint ctx[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    egl_context = eglCreateContext(egl_display, egl_config, EGL_NO_CONTEXT, ctx);
    if (egl_context == EGL_NO_CONTEXT) {
        EGLint error = eglGetError();
        R10_LOG("GLES: no OpenGL ES 3 context (%04X)", error);
        r10_start_error("eglCreateContext: no OpenGL ES 3 context (EGL error %04X)", (unsigned)error);
        return 0;
    }
    const EGLint pb[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
    egl_pbuffer = eglCreatePbufferSurface(egl_display, egl_config, pb);
    if (window) egl_surface = eglCreateWindowSurface(egl_display, egl_config, (EGLNativeWindowType)window, NULL);
    EGLSurface s = egl_surface != EGL_NO_SURFACE ? egl_surface : egl_pbuffer;
    if (!eglMakeCurrent(egl_display, s, s, egl_context)) {
        EGLint error = eglGetError();
        R10_LOG("GLES: eglMakeCurrent failed %04X", error);
        r10_start_error("eglMakeCurrent: EGL error %04X", (unsigned)error);
        tls_gl_current = 0;
        return 0;
    }
    tls_gl_current = 1;
    glq_load_fence_ext(egl_display);
    gles_lean_on();
    if (egl_surface != EGL_NO_SURFACE) {
        eglSwapInterval(egl_display, r10_swap_interval());
        fps_enable_surface_timestamps();
    }
    if (void_android_window_ack) void_android_window_ack(serial);
    GLint major = 0;
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &caps.minor);
    if (major < 3) { r10_start_error("OpenGL ES 3.0 required"); return 0; }
    const char *ext = (const char *)glGetString(GL_EXTENSIONS);
    ext = ext ? ext : "";
    gles_shadow_reset();
    if (strstr(ext, "GL_KHR_debug") && gles_diag_on()) {
        PFNGLDEBUGMESSAGECALLBACKPROC callback = (PFNGLDEBUGMESSAGECALLBACKPROC)eglGetProcAddress("glDebugMessageCallbackKHR");
        if (!callback) callback = (PFNGLDEBUGMESSAGECALLBACKPROC)eglGetProcAddress("glDebugMessageCallback");
        if (callback) {
            glEnable(GL_DEBUG_OUTPUT);
            glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
            if (glq_active) glq_hook_debug_callback((glq_gldebug_setter)callback, (glq_gldebug_proc)gles_debug, NULL);
            else callback(gles_debug, NULL);
            R10_LOG("GLESDBG KHR_debug enabled");
        }
    }
    caps.buffer_storage = strstr(ext, "GL_EXT_buffer_storage") != NULL;
    caps.BufferStorage = (PFNBUFFERSTORAGE)eglGetProcAddress("glBufferStorageEXT");
    if (!caps.BufferStorage) caps.buffer_storage = 0;
    else if (glq_active) caps.BufferStorage = (PFNBUFFERSTORAGE)glq_hook_buffer_storage((glq_BufferStorage_fn)caps.BufferStorage);
    caps.border_clamp = caps.minor >= 2 || egl_has_extension(ext, "GL_EXT_texture_border_clamp") ||
                        egl_has_extension(ext, "GL_OES_texture_border_clamp");
    if (caps.minor >= 2) caps.copy_image = glCopyImageSubData;
    else if (egl_has_extension(ext, "GL_EXT_copy_image")) caps.copy_image = (PFNGLCOPYIMAGESUBDATAPROC)eglGetProcAddress("glCopyImageSubDataEXT");
    else if (egl_has_extension(ext, "GL_OES_copy_image")) caps.copy_image = (PFNGLCOPYIMAGESUBDATAPROC)eglGetProcAddress("glCopyImageSubDataOES");
    if (caps.minor < 2) R10_LOG("GLES: ES 3.%d compatibility, copy_image=%d border_clamp=%d float_color=%d", caps.minor,
                               caps.copy_image != NULL, caps.border_clamp, egl_has_extension(ext, "GL_EXT_color_buffer_float"));
    caps.clip_distance = caps.minor >= 2 && strstr(ext, "GL_EXT_clip_cull_distance") != NULL;
    caps.depth_clamp = strstr(ext, "GL_EXT_depth_clamp") != NULL;
    caps.s3tc = strstr(ext, "GL_EXT_texture_compression_s3tc") != NULL;
    caps.s3tc_srgb = strstr(ext, "GL_EXT_texture_compression_s3tc_srgb") != NULL;
    caps.dxt1 = strstr(ext, "GL_EXT_texture_compression_dxt1") != NULL;
    caps.rgtc = strstr(ext, "GL_EXT_texture_compression_rgtc") != NULL;
    caps.astc = strstr(ext, "GL_KHR_texture_compression_astc_ldr") != NULL;
    /* The converted pack (r10_pack.c): ASTC with the extension, ETC2 is core in OpenGL ES 3.0. */
    r10_gles_backend.pack_formats = (caps.astc ? R10_PACK_ASTC : 0) | R10_PACK_ETC2;
    r10_gles_backend.pack_reupload = !caps.copy_image;
    caps.norm16 = strstr(ext, "GL_EXT_texture_norm16") != NULL;
    caps.anisotropic = strstr(ext, "GL_EXT_texture_filter_anisotropic") != NULL;
    caps.srgb_decode = strstr(ext, "GL_EXT_texture_sRGB_decode") != NULL;
    const char *driver_renderer = (const char *)glGetString(GL_RENDERER);
    const char *driver_version = (const char *)glGetString(GL_VERSION);
    adreno_v269 = !caps.minor && driver_renderer &&
                  strstr(driver_renderer, "Adreno") && strstr(driver_renderer, "308") &&
                  driver_version && strstr(driver_version, "V@269.");
    const char *tiny = getenv("CRYO_GLES_TINY_STREAM");
    tiny_stream = adreno_v269 && (!tiny || strcmp(tiny, "0"));
    if (adreno_v269) R10_LOG("GLES: standalone uniform buffers with zero offsets, tiny streams=%d", tiny_stream);
    /* r26p0 accepts elapsed queries but faults GPU jobs (NULL write) from the
     * next frame. Keep optional timing off; rendering and persistent uploads work. */
    int mali_r26 = driver_renderer && strstr(driver_renderer, "Mali") && driver_version && strstr(driver_version, "r26p0");
    if (mali_r26) R10_LOG("GLESDBG Mali r26p0: elapsed GPU timer disabled");
    if (!mali_r26 && strstr(ext, "GL_EXT_disjoint_timer_query")) {
        gl_query_counter = (PFNQUERYCOUNTER)eglGetProcAddress("glQueryCounterEXT");
        gl_query_u64 = (PFNGETQUERYU64)eglGetProcAddress("glGetQueryObjectui64vEXT");
        if (!gl_query_u64) gl_query_counter = NULL;
        if (glq_active && gl_query_u64) gl_query_u64 = (PFNGETQUERYU64)glq_hook_query_u64((glq_GetQueryui64_fn)gl_query_u64);
        if (glq_active && gl_query_counter) gl_query_counter = (PFNQUERYCOUNTER)glq_hook_query_counter((glq_QueryCounter_fn)gl_query_counter);
    }
    if (gpustats_on()) { gs_timer=gl_query_u64 != NULL; R10_LOG("GPUSTATS: EXT_disjoint_timer_query=%d timing=%d Mali_r26p0=%d; fallback draw counts + pixels when timing=0",strstr(ext,"GL_EXT_disjoint_timer_query")!=NULL,gs_timer,mali_r26); }
    if (caps.anisotropic) glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &caps.max_anisotropy);
    glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &caps.max_units);
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &caps.max_draw_buffers);
    R10_LOG("GLESDBG limits draw_buffers=%d", caps.max_draw_buffers);
    glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &caps.max_ubo);
    caps.old_mali = caps.max_ubo < 65536 && driver_renderer && strstr(driver_renderer, "Mali");
    const char *ubo_test = getenv("CRYO_GLES_UBO_MAX");       /* test override: a phone with 64 KB runs like one with 16 */
    if (ubo_test && atoi(ubo_test) >= 16384 && atoi(ubo_test) < caps.max_ubo) caps.max_ubo = atoi(ubo_test);
    if (caps.max_ubo > 65536) caps.max_ubo = 65536;
    const char *vendor = (const char *)glGetString(GL_VENDOR);
    const char *trim = getenv("CRYO_GLES_CBTRIM");
    ring_detail = trim != NULL;
    cb_trim_mode = trim ? (!strcmp(trim, "2") ? 2 : !strcmp(trim, "1") ? 1 : 0)
                        : r10_cb_default(caps.minor, vendor, driver_renderer);
    R10_LOG("GLES: CBTRIM=%u max_ubo=%d", cb_trim_mode, caps.max_ubo);
    if (caps.max_ubo < 65536) R10_LOG("GLES: uniform blocks limited to %d bytes", caps.max_ubo);
    r10_gles_backend.bc_supported = caps.s3tc && !gles_test_no_bc();
    const char *renderer = (const char *)glGetString(GL_RENDERER), *version = (const char *)glGetString(GL_VERSION);
    R10_LOG("GLES: %s / %s / %s; buffer storage %d, clip distance %d, depth clamp %d, S3TC %d (sRGB %d, DXT1 %d), RGTC %d, ASTC %d, units %d",
            (const char *)glGetString(GL_VENDOR), renderer, version, caps.buffer_storage, caps.clip_distance, caps.depth_clamp,
            caps.s3tc, caps.s3tc_srgb, caps.dxt1, caps.rgtc, caps.astc, caps.max_units);
    if (void_android_gpu_strings) void_android_gpu_strings(renderer, version);
    glbin_driver = glbin_hash(vendor ? vendor : "", vendor ? strlen(vendor) : 0, UINT64_C(1469598103934665603));
    glbin_driver = glbin_hash(renderer ? renderer : "", renderer ? strlen(renderer) : 0, glbin_driver);
    glbin_driver = glbin_hash(version ? version : "", version ? strlen(version) : 0, glbin_driver);
    uint64_t build_key = glbin_build_key();
    glbin_cache_driver = glbin_hash(&build_key, sizeof build_key, glbin_driver);
    R10_LOG("GLES program binary identity driver=%016llx build=%016llx header=%016llx",
            (unsigned long long)glbin_driver, (unsigned long long)build_key,
            (unsigned long long)glbin_cache_driver);
    GLint binary_formats = 0; glGetIntegerv(GL_NUM_PROGRAM_BINARY_FORMATS, &binary_formats);
    glbin_supported = binary_formats > 0;
    const char *warm_env = getenv("CRYO_WARM");
    int warm = warm_env ? strcmp(warm_env, "0") != 0 : !limited_ram();
    glbin_enabled = warm;
    glbin_load();
    R10_LOG("GLES program-binary support formats=%d enabled=%d glq=%d", binary_formats, glbin_enabled, glq_active);
    r10_warm_init(r10_shaderlib_key(), void_data_dir(), warm);
    glGenVertexArrays(1, &vao);
    glGenVertexArrays(1, &fluid_vao);
    glBindVertexArray(vao);
    glGenFramebuffers(1, &draw_fbo);
    glGenFramebuffers(1, &read_fbo);
    glEnable(GL_PRIMITIVE_RESTART_FIXED_INDEX);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    ring_init();
    null_fragment = compile(GL_FRAGMENT_SHADER, "#version 320 es\nvoid main() {}\n", "null fragment shader");
    present_vs = compile(GL_VERTEX_SHADER, present_vs_text, "present vertex shader");
    present_fs = compile(GL_FRAGMENT_SHADER, present_fs_text, "present fragment shader");
    present_program = present_vs && present_fs ? link(present_vs, present_fs, "present program") : 0;
    if (!present_program) return 0;
    present_rect_loc = glGetUniformLocation(present_program, "rect");
    warm_start();
    return 1;
}

static void gles_shutdown(r10_device *d)
{
    (void)d;
    warm_stop_and_join();
    r10_warm_shutdown();
    if (glbin_cache) r10_glbin_cache_save_if_dirty(glbin_cache);
    for (uint32_t i = 0; i < r10_warm_schedule_count(); ++i) {
        uint32_t program;
        if (r10_warm_program_at(i, NULL, &program)) gl_delete_program(program);
    }
    R10_LOG("GLES program binaries hits=%u misses=%u retained=%u",
            __atomic_load_n(&glbin_hits, __ATOMIC_RELAXED), __atomic_load_n(&glbin_misses, __ATOMIC_RELAXED),
            glbin_cache ? r10_glbin_cache_count(glbin_cache) : 0);
    for (unsigned i = 0; i < GLES_UBO_BINDS; ++i) {
        if (!standalone_ubo[i]) continue;
        gles_invalidate_buffer(standalone_ubo[i]);
        glDeleteBuffers(1, &standalone_ubo[i]);
        standalone_ubo[i] = 0;
    }
    for (unsigned i = 0; i <= R10_VB_SLOTS; ++i) {
        if (!tiny_buffers[i]) continue;
        gles_invalidate_buffer(tiny_buffers[i]);
        glDeleteBuffers(1, &tiny_buffers[i]);
        tiny_buffers[i] = 0;
    }
    glq_shutdown();
    r10_glbin_cache_destroy(glbin_cache);
    glbin_cache = NULL;
}

/* ------------------------------------------------------------------ resources */
static void texture_create(r10_resource *r, gl_res *g);
static void forget_fbos_of(GLuint tex);

static int gles_resource_create(r10_device *d, r10_resource *r, const uint32_t *init)
{
    (void)d;
    gl_current();
    gl_res *g = (gl_res *)calloc(1, sizeof *g);
    r->be = g;
    if (r->desc.dim == R10_DIM_BUFFER) {
        int streamed = r->desc.usage == D3D10_USAGE_DYNAMIC || (r->desc.bind & D3D10_BIND_CONSTANT_BUFFER);
        if (r->desc.usage == D3D10_USAGE_STAGING) return 1;
        if ((r->desc.bind & D3D10_BIND_CONSTANT_BUFFER) && r->desc.usage != D3D10_USAGE_DYNAMIC) {
            g->data = (uint8_t *)calloc(1, r->desc.width);
            if (init && init[0]) memcpy(g->data, GPTR(init[0]), r->desc.width);
        }
        if (streamed) return 1;   /* a dynamic buffer gets its GL buffer at its first static upload */
        g->id = gl_name(&gl_buffer_names);
        glBindBuffer(GL_COPY_WRITE_BUFFER, g->id);
        glBufferData(GL_COPY_WRITE_BUFFER, r->desc.width, init && init[0] ? GPTR(init[0]) : NULL, GL_STATIC_DRAW);
        g->live_bytes = r->desc.width; live_add(LIVE_BUFFER, 1, g->live_bytes);
        gles_invalidate_buffer(g->id);
        gles_check("buffer create", r);
        return 1;
    }
    if (r->desc.usage == D3D10_USAGE_STAGING) return 1;
    if (r->fmt->kind == R10_FMT_BC && r->fmt->bc == 1 && !format_usable(r->fmt) && init) {
        g->etc2_alpha_known=1; g->etc2_has_alpha=0;
        for(uint32_t sub=0;sub<r->subresources;sub++) {
            const uint32_t *sd=init+3*sub; uint32_t w,h,dd;
            if(!sd[0]) { g->etc2_alpha_known=0; break; }
            r10_subresource_size(r,sub,&w,&h,&dd);
            for(uint32_t k=0;k<dd;k++) for(uint32_t by=0;by<(h+3)/4;by++) for(uint32_t bx=0;bx<(w+3)/4;bx++) {
                const uint8_t *b=(const uint8_t *)GPTR(sd[0])+(size_t)k*sd[2]+(size_t)by*sd[1]+bx*8;
                unsigned c0=b[0]|b[1]<<8,c1=b[2]|b[3]<<8;
                if(c0<=c1) for(unsigned yy=0;yy<4 && by*4+yy<h;yy++) for(unsigned xx=0;xx<4 && bx*4+xx<w;xx++)
                    if(((b[4+yy]>>(2*xx))&3)==3) g->etc2_has_alpha=1;
            }
        }
    }
    texture_create(r, g);
    if (init) {
        for (uint32_t s = 0; s < r->subresources; ++s) {
            const uint32_t *sd = init + 3 * s;
            if (!sd[0]) continue;
            uint32_t w, h, dd;
            r10_subresource_size(r, s, &w, &h, &dd);
            upload_level(r, g, s, 0, 0, 0, w, h, dd, GPTR(sd[0]), sd[1], sd[2]);
        }
    }
    return 1;
}

/* The GL texture of a resource for its current storage (gles_resource_create, gles_resource_store). */
static void texture_create(r10_resource *r, gl_res *g)
{
    etc_blocks_free(r,g);
    if(g->etc_shadow) { for(unsigned i=0;i<r->subresources;i++) free(g->etc_shadow[i]);free(g->etc_shadow);g->etc_shadow=NULL; }
    g->solid.valid = 0;
    const r10_format *f = r->fmt;
    g->target = tex_target(r);
    g->compressed = g->decoded = g->convert = g->converted = 0; g->etc2=0;
    g->base_level = 0;
    if (f->kind == R10_FMT_BC && r->converted) {
        /* The converted pack's blocks (r10_pack.c): COMPRESSED_[SRGB8_ALPHA8_]ASTC_4x4 or [S]RGBA8_ETC2_EAC. */
        int etc2 = r10_pack_family() == R10_PACK_ETC2;
        g->internal = etc2 ? (f->srgb ? 0x9279u : 0x9278u) : (f->srgb ? 0x93D0u : 0x93B0u);
        g->format = g->type = 0;
        g->compressed = g->converted = 1;
    } else if (f->kind == R10_FMT_BC && !format_usable(f)) {
        g->decoded = 1;
        g->internal = f->srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8; g->format = GL_RGBA; g->type = GL_UNSIGNED_BYTE;
        /* Restrict to sampled 2D resources, including cubes/arrays; ETC2 has no 3D storage. */
        if(f->bc>=1 && f->bc<=3 && r->desc.dim==R10_DIM_TEXTURE2D &&
           r->desc.samples==1 && (r->desc.bind & 0x8u) && !(r->desc.bind & (0x20u|0x40u|0x80u))) {
            unsigned fmt=f->bc==1 ? (g->etc2_alpha_known && !g->etc2_has_alpha ? 0x9274u : 0x9276u) : 0x9278u;
            g->etc2=g->internal=fmt+(f->srgb?1:0); ++etc_stats.n;
        }
    } else if (!format_usable(f)) {
        /* 16-bit normalized formats without GL_EXT_texture_norm16: a float format of the same channels. */
        g->internal = f->bytes == 8 ? GL_RGBA16F : f->bytes == 4 ? GL_RG16F : GL_R16F;
        g->format = f->bytes == 8 ? GL_RGBA : f->bytes == 4 ? GL_RG : GL_RED;
        g->type = GL_HALF_FLOAT;
        g->convert = 1;
        R10_LOG("GLES: %s stored as half float", f->name);
    } else {
        g->internal = f->gl_internal; g->format = f->gl_format; g->type = f->gl_type;
        g->compressed = f->kind == R10_FMT_BC;
    }
    ++gs_texture(r,g->internal)->n;g->gs_decoded_seen=0;
    g->id = gl_name(&gl_texture_names);
    glBindTexture(g->target, g->id);
    gles_invalidate_textures();
    GLsizei levels = (GLsizei)r->desc.mips;
    gles_check("texture pre-storage", r);
    if (g->target == GL_TEXTURE_3D)
        glTexStorage3D(g->target, levels, g->internal, (GLsizei)r->desc.width, (GLsizei)r->desc.height, (GLsizei)r->desc.depth);
    else if (g->target == GL_TEXTURE_2D_ARRAY || g->target == GL_TEXTURE_CUBE_MAP_ARRAY)
        glTexStorage3D(g->target, levels, g->internal, (GLsizei)r->desc.width, (GLsizei)r->desc.height, (GLsizei)r->desc.layers);
    else
        glTexStorage2D(g->target, levels, g->internal, (GLsizei)r->desc.width, (GLsizei)r->desc.height);
    gles_check("texture storage", r);
    glTexParameteri(g->target, GL_TEXTURE_MAX_LEVEL, levels - 1);
    g->max_level = levels - 1;
    if (f->gl_r_to_a) {
        glTexParameteri(g->target, GL_TEXTURE_SWIZZLE_R, GL_ZERO); glTexParameteri(g->target, GL_TEXTURE_SWIZZLE_G, GL_ZERO);
        glTexParameteri(g->target, GL_TEXTURE_SWIZZLE_B, GL_ZERO); glTexParameteri(g->target, GL_TEXTURE_SWIZZLE_A, GL_RED);
    } else if (f->gl_alpha_one) glTexParameteri(g->target, GL_TEXTURE_SWIZZLE_A, GL_ONE);
    if (caps.minor && f->kind == R10_FMT_DEPTH) glTexParameteri(g->target, GL_DEPTH_STENCIL_TEXTURE_MODE, GL_DEPTH_COMPONENT);
    gles_check("texture parameters", r);
    live_texture(r, g, 1);
}

/* A converted texture leaves the pack (r10_pack.c): a new GL texture for its storage. GL keeps the old one
 * for the commands already given; views take the new name where they are bound (bind_textures). */
static int gles_resource_store(r10_device *d, r10_resource *r)
{
    hp_touch(d, r);
    lc_sync(d, r);
    (void)d;
    gl_res *g = res_be(r);
    if (!g || r->desc.dim == R10_DIM_BUFFER || r->desc.usage == D3D10_USAGE_STAGING) return 0;
    gl_current();
    if (ts_enabled() && ts_storage(r)) { ts_barrier(r, NULL, TS_READ); ts_previous=0; ts_mismatch(); }
    if (g->id) { im_gone(0, g->id, NULL); forget_fbos_of(g->id); gles_invalidate_textures(); glDeleteTextures(1, &g->id); g->id = 0; live_texture(r, g, -1); }
    texture_create(r, g);
    return g->id != 0;
}

static GLuint ld_fragment(r10_shader *ps);
static void ld_forget(r10_device *d, r10_resource *r);
static void ld_break(r10_device *d, int reason);
static void clear_prepare(void);
enum { LD_PROGRAM = 3 };        /* gl_program.solid of a direct light draw */

static void lh_unmark(GLuint fbo);
static void lh_forget(r10_device *d, r10_resource *r);
static void lh_copy(r10_device *d, r10_resource *a, r10_resource *b);
static void forget_fbos_of(GLuint tex)
{
    for (unsigned b = 0; b < FBO_BUCKETS; ++b)
        for (fbo_entry **p = &fbos[b]; *p;) {
            int uses = 0;
            for (int i = 0; i < 9; ++i) if ((GLuint)((*p)->key[i] >> 32) == tex && tex) uses = 1;
            if (uses) { fbo_entry *e = *p; *p = e->next; lh_unmark(e->fbo); glDeleteFramebuffers(1, &e->fbo); free(e); }
            else p = &(*p)->next;
        }
}

static void gles_resource_destroy(r10_device *d, r10_resource *r)
{
    hp_touch(d, r);
    lc_gone(d, r);
    (void)d;
    gl_res *g = res_be(r);
    if (!g) return;
    gl_current();
    if (r->desc.dim != R10_DIM_BUFFER) { lh_forget(d, r); ld_forget(d, r); }
    if (ts_enabled() && ts_storage(r)) { ts_barrier(r, NULL, TS_READ); ts_previous=0; ts_mismatch(); }
    ts_barrier(r, NULL, TS_COPY);
    if (g->id) im_gone(r->desc.dim == R10_DIM_BUFFER, g->id, NULL);
    if (r->desc.dim == R10_DIM_BUFFER) { if (g->live_bytes) live_add(LIVE_BUFFER, -1, -g->live_bytes); if (g->id) { gles_invalidate_buffer(g->id); glDeleteBuffers(1, &g->id); } }
    else if (g->id) { forget_fbos_of(g->id); gles_invalidate_textures(); glDeleteTextures(1, &g->id); live_texture(r, g, -1); }
    free(g->data);
    etc_blocks_free(r,g);
    if(g->etc_shadow) { for(unsigned i=0;i<r->subresources;i++) free(g->etc_shadow[i]);free(g->etc_shadow); }
    free(g);
    r->be = NULL;
}

static void gles_resource_update(r10_device *d, r10_resource *r, uint32_t sub, uint32_t x, uint32_t y, uint32_t z, uint32_t w,
                                 uint32_t h, uint32_t depth, const void *data, uint32_t row_pitch, uint32_t slice_pitch)
{
    hp_touch(d, r);
    lc_sync(d, r);
    (void)d;
    gl_res *g = res_be(r);
    if (!g) return;
    gl_current();
    ts_barrier(r, NULL, TS_COPY);
    if (r->desc.dim == R10_DIM_BUFFER) {
        if (g->data) {
            memcpy(g->data + x, data, w);
            /* An update strictly beyond an uploaded prefix leaves it valid.
             * The full shadow is still current for a later wider program. */
            if (cb_trim_mode == 2 && x >= g->cb_bytes && g->cb_version == g->data_version)
                ++g->cb_version;
            ++g->data_version;
            return;
        }
        if (r->desc.bind & D3D10_BIND_CONSTANT_BUFFER) return;
        if (!g->id) {
            /* The static upload of a never discarded buffer: its whole content from the game's memory. */
            g->id = gl_name(&gl_buffer_names);
            glBindBuffer(GL_COPY_WRITE_BUFFER, g->id);
            const void *all = r->shadow ? GPTR(r->shadow) : NULL;
            glBufferData(GL_COPY_WRITE_BUFFER, r->desc.width, all, GL_STATIC_DRAW);
            gles_invalidate_buffer(g->id);
            gles_check("buffer storage update", r);
            if (all) return;
        }
        glBindBuffer(GL_COPY_WRITE_BUFFER, g->id);
        glBufferSubData(GL_COPY_WRITE_BUFFER, x, w, data);
        gles_check("buffer subdata update", r);
        return;
    }
    if (r->desc.usage == D3D10_USAGE_STAGING || !g->id || !w) return;
    upload_level(r, g, sub, x, y, z, w, h, depth, data, row_pitch, slice_pitch);
}

static GLuint fbo_for(const GLuint *colors, const int *levels, const int *layers, GLenum *targets, int count, GLuint depth,
                      int depth_level, int depth_layer, GLenum depth_target, int depth_stencil);

static int gles_resource_read(r10_device *d, r10_resource *r, uint32_t sub, void *out, uint32_t row_pitch, uint32_t slice_pitch)
{
    hp_touch(d, r);
    lc_sync(d, r);
    (void)d; (void)slice_pitch;
    /* Staging resources hold their bytes in the shadow already (copy() filled it). */
    (void)r; (void)sub; (void)out; (void)row_pitch;
    return 1;
}

/* Reads a 2D subresource of a texture into memory in its Direct3D format. */
static int read_texture(r10_resource *src, uint32_t sub, uint8_t *out, uint32_t pitch)
{
    ts_barrier(src, NULL, TS_READ);
    gl_res *g = res_be(src);
    if (!g || !g->id || g->compressed || g->decoded) return 0;
    uint32_t w, h, dd;
    r10_subresource_size(src, sub, &w, &h, &dd);
    uint32_t mip = sub % src->desc.mips, layer = sub / src->desc.mips;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
    if (g->target == GL_TEXTURE_2D || g->target == GL_TEXTURE_CUBE_MAP)
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, src->fmt->kind == R10_FMT_DEPTH ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0,
                               g->target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer : GL_TEXTURE_2D, g->id, (GLint)mip);
    else
        glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, g->id, (GLint)mip, (GLint)layer);
    if (src->fmt->kind == R10_FMT_DEPTH) return 0;
    uint32_t texel = src->fmt->gl_swizzle ? 4 : src->fmt->bytes;
    glPixelStorei(GL_PACK_ROW_LENGTH, (GLint)(pitch / texel));
    glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, g->format, g->type, out);
    glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    if (src->fmt->gl_swizzle == 1)
        for (uint32_t y = 0; y < h; ++y)
            for (uint32_t x = 0; x < w; ++x) { uint8_t *p = out + (size_t)y * pitch + 4 * x; uint8_t t = p[0]; p[0] = p[2]; p[2] = t; }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    return 1;
}

static int gpu_opts(void);
/* Dedicated, temporary FBOs keep cached render-target attachments untouched. */
static GLenum copy_blit(gl_res *src, uint32_t smip, uint32_t slayer, uint32_t sx, uint32_t sy,
                        gl_res *dst, uint32_t dmip, uint32_t dlayer, uint32_t x, uint32_t y,
                        uint32_t w, uint32_t h, uint32_t depth, const r10_format *fmt, int whole)
{
    if (src->compressed || dst->compressed || src->internal != dst->internal)
        return GL_INVALID_OPERATION;
    GLint saved_read, saved_draw;
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &saved_read);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &saved_draw);
    GLboolean scissor = glIsEnabled(GL_SCISSOR_TEST);
    glDisable(GL_SCISSOR_TEST); /* CopyResource ignores the game's rasterizer scissor. */
    GLuint fb[2];
    glGenFramebuffers(2, fb);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fb[0]);
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb[1]);
    GLenum point = fmt->kind == R10_FMT_DEPTH ?
        (fmt->stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT) : GL_COLOR_ATTACHMENT0;
    GLbitfield mask = fmt->kind == R10_FMT_DEPTH ?
        (GL_DEPTH_BUFFER_BIT | (fmt->stencil ? GL_STENCIL_BUFFER_BIT : 0)) : GL_COLOR_BUFFER_BIT;
    GLenum buf = fmt->kind == R10_FMT_DEPTH ? GL_NONE : GL_COLOR_ATTACHMENT0;
    glReadBuffer(buf);
    glDrawBuffers(1, &buf);
    GLenum error = GL_NO_ERROR;
    for (uint32_t slice = 0; slice < depth; ++slice) {
        gl_res *res[2] = { src, dst };
        GLenum target[2] = { GL_READ_FRAMEBUFFER, GL_DRAW_FRAMEBUFFER };
        uint32_t mip[2] = { smip, dmip }, layer[2] = { slayer + slice, dlayer + slice };
        for (int i = 0; i < 2; ++i) {
            if (res[i]->target == GL_TEXTURE_2D || res[i]->target == GL_TEXTURE_CUBE_MAP)
                glFramebufferTexture2D(target[i], point, res[i]->target == GL_TEXTURE_CUBE_MAP ?
                    GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer[i] : GL_TEXTURE_2D, res[i]->id, (GLint)mip[i]);
            else
                glFramebufferTextureLayer(target[i], point, res[i]->id, (GLint)mip[i], (GLint)layer[i]);
        }
        if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
            glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            error = GL_INVALID_FRAMEBUFFER_OPERATION;
            break;
        }
        if (whole) glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 1, &point);      /* every pixel is written: do not load the tiles */
        glBlitFramebuffer((GLint)sx, (GLint)sy, (GLint)(sx + w), (GLint)(sy + h),
                          (GLint)x, (GLint)y, (GLint)(x + w), (GLint)(y + h), mask, GL_NEAREST);
        error = glGetError();
        gles_check("copy blit trailing", NULL);
        if (error) break;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)saved_read);
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)saved_draw);
    glDeleteFramebuffers(2, fb);
    if (scissor) glEnable(GL_SCISSOR_TEST);
    /* Consume attachment errors too, so they cannot be attributed to the next copy. */
    GLenum pending = glGetError();
    return error ? error : pending;
}

typedef struct copy_job {
    gl_res gs, gd;
    const r10_format *sfmt, *dfmt;
    uint32_t smip, src_z, sx, sy, sz, dmip, dst_z, x, y, z, w, h, depth, dd, sw, sh, sd, dw, dh, dz;
    uint32_t smips, dmips, slayer, dlayer, rw, rh, rd;
    int sbb, dbb, blit;
} copy_job;

/* The GPU part of a texture copy (values copied, so it may run later on the GL thread). */
static void copy_run(void *p)
{
    copy_job *j = p;
    /* Do not attribute an earlier draw/upload error to glCopyImageSubData. */
    GLenum prior = glGetError();
    while (glGetError()) {}
    if (j->blit && !copy_blit(&j->gs, j->smip, j->src_z, j->sx, j->sy, &j->gd, j->dmip, j->dst_z, j->x, j->y, j->w, j->h, 1, j->sfmt,
                              !j->x && !j->y && j->w == j->dw && j->h == j->dh)) return;
    if (caps.copy_image) caps.copy_image(j->gs.id, j->gs.target, (GLint)j->smip, (GLint)j->sx, (GLint)j->sy, (GLint)j->src_z,
                       j->gd.id, j->gd.target, (GLint)j->dmip, (GLint)j->x, (GLint)j->y, (GLint)j->dst_z,
                       (GLsizei)j->w, (GLsizei)j->h, (GLsizei)j->depth);
    GLenum e = glGetError(), fallback = GL_NO_ERROR;
    if (e || !caps.copy_image) fallback = copy_blit(&j->gs, j->smip, j->src_z, j->sx, j->sy, &j->gd, j->dmip, j->dst_z, j->x, j->y, j->w, j->h, j->depth, j->sfmt, 0);
    if (e || fallback || prior || j->w != j->rw || j->h != j->rh || j->dd != j->rd) {
        static unsigned logged;
        if (logged < 4) {
            ++logged;
            R10_LOG("GLES: copy diagnostic glCopyImageSubData=%04X prior=%04X blit=%04X "
                    "src=%u/%04X/%04X %s %ux%ux%u mip=%u/%u range=%d..%d layer=%u at=%u,%u,%u "
                    "dst=%u/%04X/%04X %s %ux%ux%u mip=%u/%u range=%d..%d layer=%u at=%u,%u,%u "
                    "requested=%ux%ux%u copied=%ux%ux%u bb=%d/%d",
                    e, prior, fallback, j->gs.id, j->gs.target, j->gs.internal, j->sfmt->name, j->sw, j->sh, j->sd,
                    j->smip, j->smips, j->gs.base_level, j->gs.max_level, j->slayer, j->sx, j->sy, j->sz,
                    j->gd.id, j->gd.target, j->gd.internal, j->dfmt->name, j->dw, j->dh, j->dz,
                    j->dmip, j->dmips, j->gd.base_level, j->gd.max_level, j->dlayer, j->x, j->y, j->z,
                    j->rw, j->rh, j->rd, j->w, j->h, j->depth, j->sbb, j->dbb);
        }
    }
}

static void gles_copy_now(r10_device *d, r10_resource *dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, r10_resource *src,
                      uint32_t src_sub, const uint32_t *box)
{
    hp_flush(d);
    gl_current();
    lh_copy(d, src, dst);
    ts_barrier(src, dst, TS_COPY);
    gl_res *gs = res_be(src), *gd = res_be(dst);
    if (!gs || !gd) return;
    gd->solid.valid = 0;
    if (dst->desc.dim != R10_DIM_BUFFER) { ld_break(d, 8); gd->ld_alpha = 0; }
    if (dst->desc.dim == R10_DIM_BUFFER) {
        uint32_t sx = box ? box[0] : 0, w = box ? box[3] - box[0] : src->desc.width;
        if (sx > src->desc.width || w > src->desc.width - sx || x > dst->desc.width || w > dst->desc.width - x) return;
        const uint8_t *host = gs->data ? gs->data : src->shadow ? (const uint8_t *)GPTR(src->shadow) : src->host_copy;
        if (gs->id && gd->id && !src->streamed) {
            glBindBuffer(GL_COPY_READ_BUFFER, gs->id); glBindBuffer(GL_COPY_WRITE_BUFFER, gd->id);
            glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, sx, x, w);
        } else if (host) {
            if (dst->shadow) memcpy(GPTR(dst->shadow + x), host + sx, w);
            if (dst->host_copy) memcpy(dst->host_copy + x, host + sx, w);
            gles_resource_update(d, dst, 0, x, 0, 0, w, 1, 1, host + sx, w, w);
        }
        return;
    }
    if (src_sub >= src->subresources || dst_sub >= dst->subresources) return;
    if (box && (box[3] <= box[0] || box[4] <= box[1] || box[5] <= box[2])) return;
    uint32_t w, h, dd;
    r10_subresource_size(src, src_sub, &w, &h, &dd);
    uint32_t sx = 0, sy = 0, sz = 0;
    if (box) { sx = box[0]; sy = box[1]; sz = box[2]; w = box[3] - box[0]; h = box[4] - box[1]; dd = box[5] - box[2]; }
    if (dst->desc.usage == D3D10_USAGE_STAGING) {
        /* GPU -> CPU: the staging texture's shadow receives the texels (Map READ returns them). */
        if (!dst->shadow) {
            r10_resource_layout(dst);
            dst->shadow = void_galloc(dst->shadow_size);
        }
        if (src->desc.usage == D3D10_USAGE_STAGING && src->shadow) {
            memcpy(GPTR(dst->shadow + dst->sub_offset[dst_sub]), GPTR(src->shadow + src->sub_offset[src_sub]), dst->sub_slice[dst_sub]);
            return;
        }
        if (!box && !x && !y) read_texture(src, src_sub, (uint8_t *)GPTR(dst->shadow + dst->sub_offset[dst_sub]), dst->sub_pitch[dst_sub]);
        return;
    }
    if (src->desc.usage == D3D10_USAGE_STAGING) {
        if (!src->shadow) return;
        const uint8_t *base = (const uint8_t *)GPTR(src->shadow + src->sub_offset[src_sub]);
        uint32_t pitch = src->sub_pitch[src_sub];
        const uint8_t *at = base + (size_t)(sy / src->fmt->block) * pitch + (size_t)(sx / src->fmt->block) * src->fmt->bytes;
        upload_level(dst, gd, dst_sub, x, y, z, w, h, dd, at, pitch, src->sub_slice[src_sub]);
        return;
    }
    if (!gs->id || !gd->id) return;
    uint32_t smip = src_sub % src->desc.mips, slayer = src_sub / src->desc.mips;
    uint32_t dmip = dst_sub % dst->desc.mips, dlayer = dst_sub / dst->desc.mips;
    uint32_t sw, sh, sd, dw, dh, dz;
    r10_subresource_size(src, src_sub, &sw, &sh, &sd);
    r10_subresource_size(dst, dst_sub, &dw, &dh, &dz);
    if (sx >= sw || sy >= sh || sz >= sd || x >= dw || y >= dh || z >= dz) return;
    uint32_t requested_w = w, requested_h = h, requested_d = dd;
    if (w > sw - sx) w = sw - sx;
    if (w > dw - x) w = dw - x;
    if (h > sh - sy) h = sh - sy;
    if (h > dh - y) h = dh - y;
    if (dd > sd - sz) dd = sd - sz;
    if (dd > dz - z) dd = dz - z;
    if (!w || !h || !dd) return;
    if(src->fmt->kind==R10_FMT_BC && (gs->etc2 || gd->etc2)) {
        unsigned pitch=((sw+3)/4)*src->fmt->bytes;
        const uint8_t *bc=gs->etc_bc?gs->etc_bc[src_sub]:NULL;
        const uint8_t *check=bc && !(sx&3) && !(sy&3) && gs->internal!=gd->internal && keep_bc_on()==2 && gs->target==GL_TEXTURE_2D ? bc+(size_t)(sy/4)*pitch+(sx/4)*src->fmt->bytes : NULL;
        if(bc && !check && !(sx&3) && !(sy&3)) {
            bc+=(size_t)(sy/4)*pitch+(sx/4)*src->fmt->bytes;
            if(gs->internal!=gd->internal || !caps.copy_image) {
                /* CopyImage may reject this, or legally copy bits with different ETC2 semantics.
                 * Re-encode original BC bytes into the destination's immutable storage format. */
                etc_copying=1; upload_level(dst,gd,dst_sub,x,y,z,w,h,dd,bc,pitch,0); etc_copying=0;
                return;
            }
            etc_copying=1; etc_remember(dst,gd,dst_sub,x,y,w,h,bc,pitch); etc_copying=0;
        } else if(gs->internal!=gd->internal || !caps.copy_image) {
            uint8_t *texels=gd->etc2 && !(x&3) && !(y&3) && dst->desc.dim==R10_DIM_TEXTURE2D && gd->target==GL_TEXTURE_2D && slayer==0 ? etc_read_back(src,gs,src_sub,sx,sy,w,h) : NULL;
            if(check) etc_read_back_check(src,texels,check,pitch,w,h);
            unsigned fmt=((gd->etc2 & ~1u)-0x9274u)/2;
            size_t bytes=r10_etc2_size(w,h,fmt);
            uint8_t *packed=texels ? malloc(bytes) : NULL;
            if(packed) {
                r10_etc2_encode(texels,w,h,w*4,fmt,packed);
                glBindTexture(gd->target,gd->id);gles_invalidate_textures();
                glPixelStorei(GL_UNPACK_ALIGNMENT,1);
                glCompressedTexSubImage2D(gd->target,(GLint)dmip,(GLint)x,(GLint)y,(GLsizei)w,(GLsizei)h,gd->etc2,(GLsizei)bytes,packed);
                gles_check("ETC2 copy by read back",dst);
                free(packed);free(texels);
                return;
            }
            free(texels);
            if(!etc_stats.fallback++) R10_LOG("ETC2: incompatible texture copy skipped (no BC shadow)");
            return;
        }
    }
    uint32_t src_z = gs->target == GL_TEXTURE_3D ? sz : slayer;
    uint32_t dst_z = gd->target == GL_TEXTURE_3D ? z : dlayer;
    uint32_t depth = gs->target == GL_TEXTURE_3D ? dd : 1;
    copy_job j;
    j.gs = *gs; j.gd = *gd; j.sfmt = src->fmt; j.dfmt = dst->fmt;
    j.smip = smip; j.src_z = src_z; j.sx = sx; j.sy = sy; j.sz = sz; j.dmip = dmip; j.dst_z = dst_z; j.x = x; j.y = y; j.z = z;
    j.w = w; j.h = h; j.depth = depth; j.dd = dd; j.sw = sw; j.sh = sh; j.sd = sd; j.dw = dw; j.dh = dh; j.dz = dz;
    j.smips = src->desc.mips; j.dmips = dst->desc.mips; j.slayer = slayer; j.dlayer = dlayer;
    j.rw = requested_w; j.rh = requested_h; j.rd = requested_d; j.sbb = src->is_backbuffer; j.dbb = dst->is_backbuffer;
    /* CRYO_GPU_OPTS bit 64: a picture of the same plain format is copied by a blit (the old Mali driver needs 3 ms for glCopyImageSubData of 1170x540). */
    j.blit = (gpu_opts() & 64) && src->fmt == dst->fmt && src->fmt->kind != R10_FMT_DEPTH && src->fmt->kind != R10_FMT_BC && !src->fmt->srgb && depth == 1 && w >= 256 && h >= 256;
    /* With CRYO_GLES_THREAD the copy and its glGetError checks run on the GL thread (no queue drain per copy). */
    if (ab.n && w >= DROP_FULL && (drop_bits() & DROP_COPIES)) return;
    gs_other(0xC0, w, h, gd->id, gs->id);
    glq_run_async(copy_run, &j, (uint32_t)sizeof j);
    gs_end();
}

static void uf_copy(r10_device *d, const r10_resource *dst, const r10_resource *src);      /* r10_uifull.h */
static void gles_copy(r10_device *d, r10_resource *dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, r10_resource *src, uint32_t src_sub, const uint32_t *box)
{
    uf_copy(d, dst, src);
    if (!lc_copy(d, dst, dst_sub, x, y, z, src, src_sub, box)) gles_copy_now(d, dst, dst_sub, x, y, z, src, src_sub, box);
}

static void gles_resolve(r10_device *d, r10_resource *dst, uint32_t dst_sub, r10_resource *src, uint32_t src_sub)
{
    gles_copy(d, dst, dst_sub, 0, 0, 0, src, src_sub, NULL);
}

static void gles_generate_mips(r10_device *d, r10_view *v)
{
    hp_flush(d);
    lc_sync(d, v->res);
    gl_res *g = res_be(v->res);
    if (g) g->solid.valid = 0;
    if (!g || !g->id || g->compressed) return;
    gl_current();
    ts_barrier(v->res, NULL, TS_READ);
    glBindTexture(g->target, g->id);
    gles_invalidate_textures();
    glGenerateMipmap(g->target);
}

/* ------------------------------------------------------------------ views, samplers, shaders */
static int gles_view_create(r10_device *d, r10_view *v)
{
    (void)d;
    gl_view *gv = (gl_view *)calloc(1, sizeof *gv);
    gl_res *g = res_be(v->res);
    gv->tex = g && v->res->desc.dim != R10_DIM_BUFFER ? g->id : 0;
    gv->target = g ? g->target : GL_TEXTURE_2D;
    gv->level = (int)v->first_mip;
    gv->layer = (int)v->first_layer;
    gv->layers = (int)v->layers;
    gv->base = (int)v->first_mip;
    gv->levels = (int)v->mips;
    gv->depth_stencil = v->fmt->stencil;
    v->be = gv;
    return 1;
}
static void gles_view_destroy(r10_device *d, r10_view *v)
{
    (void)d;
    gl_view *gv = (gl_view *)v->be;
    if (gv && gv->tex && v->res->desc.dim == R10_DIM_BUFFER) {
        gles_invalidate_textures();
        glDeleteTextures(1, &gv->tex);
    }
    free(gv);
    v->be = NULL;
}

static GLenum gl_address(uint32_t a)
{
    switch (a) {
    case D3D10_TEXTURE_ADDRESS_MIRROR: return GL_MIRRORED_REPEAT;
    case D3D10_TEXTURE_ADDRESS_CLAMP: case D3D10_TEXTURE_ADDRESS_MIRROR_ONCE: return GL_CLAMP_TO_EDGE;
    case D3D10_TEXTURE_ADDRESS_BORDER: return caps.border_clamp ? GL_CLAMP_TO_BORDER : GL_CLAMP_TO_EDGE;
    default: return GL_REPEAT;
    }
}
static GLenum gl_compare(uint32_t f)
{
    static const GLenum t[] = { GL_ALWAYS, GL_NEVER, GL_LESS, GL_EQUAL, GL_LEQUAL, GL_GREATER, GL_NOTEQUAL, GL_GEQUAL, GL_ALWAYS };
    return f < 9 ? t[f] : GL_ALWAYS;
}

static int gles_sampler_create(r10_device *d, r10_state_object *s)
{
    (void)d;
    gl_current();
    const r10_sampler_desc *sd = &s->d.sampler;
    gl_sampler *gs = (gl_sampler *)calloc(1, sizeof *gs);
    glGenSamplers(1, &gs->id);
    uint32_t max_anisotropy, f = r10_sampler_filter(sd, &max_anisotropy);
    int anisotropic = (f & 0x40) != 0, compare = (f & 0x80) != 0;
    int min_linear = (f & 0x10) != 0, mag_linear = (f & 0x04) != 0, mip_linear = (f & 0x01) != 0;
    if (anisotropic) min_linear = mag_linear = mip_linear = 1;
    glSamplerParameteri(gs->id, GL_TEXTURE_MIN_FILTER, min_linear ? (mip_linear ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR_MIPMAP_NEAREST)
                                                                  : (mip_linear ? GL_NEAREST_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_NEAREST));
    glSamplerParameteri(gs->id, GL_TEXTURE_MAG_FILTER, mag_linear ? GL_LINEAR : GL_NEAREST);
    glSamplerParameteri(gs->id, GL_TEXTURE_WRAP_S, (GLint)gl_address(sd->address_u));
    glSamplerParameteri(gs->id, GL_TEXTURE_WRAP_T, (GLint)gl_address(sd->address_v));
    glSamplerParameteri(gs->id, GL_TEXTURE_WRAP_R, (GLint)gl_address(sd->address_w));
    glSamplerParameterf(gs->id, GL_TEXTURE_MIN_LOD, sd->min_lod);
    glSamplerParameterf(gs->id, GL_TEXTURE_MAX_LOD, sd->max_lod);
    if (caps.border_clamp) glSamplerParameterfv(gs->id, GL_TEXTURE_BORDER_COLOR, sd->border);
    if (compare) {
        glSamplerParameteri(gs->id, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        glSamplerParameteri(gs->id, GL_TEXTURE_COMPARE_FUNC, (GLint)gl_compare(sd->comparison));
    }
    if (anisotropic && caps.anisotropic) {
        float a = (float)max_anisotropy;
        glSamplerParameterf(gs->id, GL_TEXTURE_MAX_ANISOTROPY_EXT, a < caps.max_anisotropy ? a : caps.max_anisotropy);
    }
    gs->compare = compare;
    if (caps.srgb_decode) {
        glGenSamplers(1, &gs->raw);
        GLint v;
        static const GLenum params[] = { GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T, GL_TEXTURE_WRAP_R,
                                         GL_TEXTURE_COMPARE_MODE, GL_TEXTURE_COMPARE_FUNC };
        for (size_t i = 0; i < sizeof params / sizeof params[0]; ++i) { glGetSamplerParameteriv(gs->id, params[i], &v); glSamplerParameteri(gs->raw, params[i], v); }
        glSamplerParameterf(gs->raw, GL_TEXTURE_MIN_LOD, sd->min_lod);
        glSamplerParameterf(gs->raw, GL_TEXTURE_MAX_LOD, sd->max_lod);
        if (caps.border_clamp) glSamplerParameterfv(gs->raw, GL_TEXTURE_BORDER_COLOR, sd->border);
        if (anisotropic && caps.anisotropic) { float a; glGetSamplerParameterfv(gs->id, GL_TEXTURE_MAX_ANISOTROPY_EXT, &a); glSamplerParameterf(gs->raw, GL_TEXTURE_MAX_ANISOTROPY_EXT, a); }
        glSamplerParameteri(gs->raw, GL_TEXTURE_SRGB_DECODE_EXT, GL_SKIP_DECODE_EXT);
    }
    if (!compare && (min_linear || mag_linear)) {
        glGenSamplers(1, &gs->nearest);
        glSamplerParameteri(gs->nearest, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glSamplerParameteri(gs->nearest, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glSamplerParameteri(gs->nearest, GL_TEXTURE_WRAP_S, (GLint)gl_address(sd->address_u));
        glSamplerParameteri(gs->nearest, GL_TEXTURE_WRAP_T, (GLint)gl_address(sd->address_v));
        glSamplerParameteri(gs->nearest, GL_TEXTURE_WRAP_R, (GLint)gl_address(sd->address_w));
    }
    s->be = gs;
    return 1;
}
static void gles_sampler_destroy(r10_device *d, r10_state_object *s)
{
    ly_sync(d);
    (void)d;
    gl_sampler *gs = (gl_sampler *)s->be;
    if (gs) {
        gl_current();
        im_sampler_gone(gs->id); im_sampler_gone(gs->raw); im_sampler_gone(gs->nearest);
        glDeleteSamplers(1, &gs->id);
        if (gs->raw) glDeleteSamplers(1, &gs->raw);
        if (gs->nearest) glDeleteSamplers(1, &gs->nearest);
        free(gs);
    }
    s->be = NULL;
}

/* The hardware limit is as low as 16 KiB on older Mali. For the 190 SM4
 * programs with a single dynamic cb0 the original RDEF covers the declared
 * register range with 160..4624 bytes. Keeping the original extent avoids
 * reserving 16/64 KiB for every skinned draw. Applies to warm shaders too. */
static void uniform_block_text(char *text, const r10_lib_shader *lib)
{
    if (!text || !caps.max_ubo) return;
    uint32_t needed = 0;
    if (cb_trim_mode == 2 && lib->ubo_count == 1 && strstr(text, R10_DYNAMIC_UBO_DECL)) {
        const r10_lib_ubo *ubo = (const r10_lib_ubo *)r10_lib_at(lib->ubos);
        if (ubo->slot == 0) {
            uint32_t size;
            uint8_t *iface = r10_shaderlib_interface(lib, &size);
            needed = r10_cb0_bytes(iface, size);
            free(iface);
        }
    }
    r10_cb_patch(text, (uint32_t)caps.max_ubo, needed);
}

/* Text fixes the library leaves to the driver's capabilities. */
static char *shader_text_original(const r10_lib_shader *lib)
{
    char *text = r10_shaderlib_glsl(lib);
    uniform_block_text(text, lib);
    if (!text || !(lib->flags & R10_LIB_CLIP_DISTANCE)) return text;
    /* The sized redeclaration of gl_ClipDistance that GL_EXT_clip_cull_distance allows is refused by
     * Adreno's compiler ("reserved built-in name"); the built-in is used without it.  Without the
     * extension the clip plane output is dropped (water reflections then overdraw). */
    char *out = (char *)malloc(strlen(text) + 1), *o = out;
    for (char *line = text; *line;) {
        char *end = strchr(line, '\n');
        size_t n = end ? (size_t)(end - line + 1) : strlen(line);
        const char *s = line;
        while (*s == ' ') ++s;
        int keep = strncmp(s, "out float gl_ClipDistance[", 26) != 0;
        if (!caps.clip_distance && (!strncmp(s, "#extension GL_EXT_clip_cull_distance", 36) || !strncmp(s, "gl_ClipDistance[", 16))) keep = 0;
        if (keep) { memcpy(o, line, n); o += n; }
        line += n;
    }
    *o = 0;
    free(text);
    return out;
}

static char *shader_text(const r10_lib_shader *lib)
{
    char *text = shader_text_original(lib);
    if (!text || lib->type != 0 || !gles_mediump_on()) return text;
    char *at = strstr(text, "\nvec4 shader_in");
    if (!at || strstr(text, "sampler2DShadow") || strstr(text, "gl_FragDepth")) {
        ++mediump_skipped;
        return text;
    }
    static const char insert[] = "\nprecision mediump float;\nhighp ";
    size_t prefix = (size_t)(at - text), n = strlen(text);
    char *out = malloc(n + sizeof insert);
    if (!out) { ++mediump_skipped; return text; }
    memcpy(out, text, prefix);
    memcpy(out + prefix, insert, sizeof insert - 1);
    memcpy(out + prefix + sizeof insert - 1, at + 1, n - prefix);
    free(text);
    ++mediump_transformed;
    return out;
}

/* OpenGL ES skips alpha to coverage on single-sampled framebuffers (SAMPLE_BUFFERS 0); Direct3D 10
 * hardware applies it as an alpha test at 0.5, and the game draws snow, foliage and decal cards with it
 * and blending off. Pixel shaders get a uniform cryo_a2c and discard below that alpha when it is set. */
static const r10_depth_desc default_depth;
#include "r10_fragopts.h"

static char *alpha_to_coverage_text(char *text)
{
    const char *decl = "out vec4 o0;\n";
    char *at_decl = strstr(text, decl), *at_end = strrchr(text, '}');
    if (!at_decl || !at_end) return text;
    static const char uni[] = "uniform int cryo_a2c;\n";
    static const char test[] = "    if (cryo_a2c != 0 && o0.w < 0.5) discard;\n";
    size_t n = strlen(text);
    char *out = (char *)malloc(n + sizeof uni + sizeof test);
    if (!out) return text;
    size_t a = (size_t)(at_decl - text) + strlen(decl), b = (size_t)(at_end - text);
    char *o = out;
    memcpy(o, text, a); o += a;
    memcpy(o, uni, sizeof uni - 1); o += sizeof uni - 1;
    memcpy(o, text + a, b - a); o += b - a;
    memcpy(o, test, sizeof test - 1); o += sizeof test - 1;
    memcpy(o, text + b, n - b + 1);
    free(text);
    return out;
}

enum { SHADER_TEXT_CURRENT, SHADER_TEXT_NO_FRAGOPTS, SHADER_TEXT_HIGHP };

static char *shader_text_final(const r10_lib_shader *lib, uint64_t hash, int vertex, int mode)
{
    char *text = mode == SHADER_TEXT_HIGHP ? shader_text_original(lib) : shader_text(lib);
    if (!text) return NULL;
    const uint32_t opts = (uint32_t)frag_opts();
    if (!vertex && mode == SHADER_TEXT_CURRENT && (opts & (FRAG_LOOPS | FRAG_CLAMP | FRAG_CONTRACT | FRAG_DARK)))
        text = frag_text(text, hash, opts);
    if (!text) return NULL;
    if (!vertex && !(opts & FRAG_A2C)) text = alpha_to_coverage_text(text);
    if (vertex && !strstr(text, "invariant gl_Position;")) {
        char *end = strchr(text, '\n');
        if (end && !strncmp(text, "#version", 8)) {
            static const char invariant[] = "invariant gl_Position;\nprecise gl_Position;\n";
            size_t first = (size_t)(end + 1 - text), n = strlen(text);
            char *out = malloc(n + sizeof invariant);
            if (out) {
                memcpy(out, text, first);
                memcpy(out + first, invariant, sizeof invariant - 1);
                memcpy(out + first + sizeof invariant - 1, text + first, n - first + 1);
                free(text); text = out;
            }
        }
    }
    return text;
}

/* The game creates 1200 shaders with every level and draws with 130 programs of them, which come from the cache of program binaries. A shader is
 * therefore compiled when a program has to be linked from it, not when it is created: 1.4 of 20 s of a level load on a Pixel 10.
 * CRYO_GLES_LAZY_COMPILE=0: at creation as before. */
static int lazy_compile(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("CRYO_GLES_LAZY_COMPILE"); on = !e || strcmp(e, "0"); }
    return on;
}
static GLuint shader_id(r10_shader *s)
{
    gl_shader *gs = s ? (gl_shader *)s->be : NULL;
    if (!gs || !gs->waiting) return gs ? gs->id : 0;
    gs->waiting = 0;
    char what[64];
    snprintf(what, sizeof what, "%s %016llx", s->type ? "vertex shader" : "pixel shader", (unsigned long long)s->hash);
    uint64_t start = r10_now_ns();
    const int changed = !s->type && (frag_opts() & (FRAG_LOOPS | FRAG_CLAMP | FRAG_CONTRACT | FRAG_DARK));
    char *text = shader_text_final(s->lib, s->hash, s->type != 0, SHADER_TEXT_CURRENT);
    if (cb_trim_mode == 2) gs->cb_declared = r10_cb_declared(text);
    gs->id = text ? compile_final(s->type ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER, text, what) : 0;
    if (!gs->id && changed) {
        R10_LOG("GLES: fragopts: %s falls back to its old text", what);
        free(text);
        text = shader_text_final(s->lib, s->hash, 0, SHADER_TEXT_NO_FRAGOPTS);
        if (text) gs->id = compile_final(GL_FRAGMENT_SHADER, text, what);
    }
    gs->mediump = !s->type && text && strstr(text, "precision mediump float;") != NULL;
    if (!gs->id && gs->mediump) {
        R10_LOG("MEDIUMP: compile fallback %s", what);
        free(text);
        text = shader_text_final(s->lib, s->hash, 0, SHADER_TEXT_HIGHP);
        if (text) gs->id = compile_final(GL_FRAGMENT_SHADER, text, what);
        gs->mediump = 0;
    }
    if (gles_mediump_on() && ++mediump_compiles % 100 == 0) mediump_log();
    void_perf_add(VOID_PERF_SHADER_COMPILE, r10_now_ns() - start, 0);
    free(text);
    return gs->id;
}

static int gles_shader_create(r10_device *d, r10_shader *s)
{
    (void)d;
    if (s->type > 1 && !(s->type == 2 && s->lib->type == 1)) return 0;
    gl_current();
    gl_shader *gs = (gl_shader *)calloc(1, sizeof *gs);
    if (!gs) return 0;
    s->be = gs;
    gs->waiting = 1;
    if (!lazy_compile()) shader_id(s);
    if (s->lib->icb_size) {
        gs->icb = gl_name(&gl_buffer_names);
        glBindBuffer(GL_UNIFORM_BUFFER, gs->icb);
        glBufferData(GL_UNIFORM_BUFFER, s->lib->icb_size, r10_lib_at(s->lib->icb), GL_STATIC_DRAW);
        gles_invalidate_buffer(gs->icb);
        gs->icb_size = s->lib->icb_size;
    }
    gles_check("shader buffer create", NULL);
    return gs->id != 0 || gs->waiting;
}

static void gles_shader_destroy(r10_device *d, r10_shader *s)
{
    ly_sync(d);
    (void)d;
    gl_shader *gs = (gl_shader *)s->be;
    if (!gs) return;
    gl_current();
    im_gone(0, 0, s);
    for (unsigned b = 0; b < PROGRAM_BUCKETS; ++b)
        for (gl_program **p = &programs[b]; *p;) {
            if ((*p)->vs == s || (*p)->ps == s) { gl_program *e = *p; *p = e->next; gles_invalidate_program(e->id); gl_delete_program(e->id); free(e); }
            else p = &(*p)->next;
        }
    if (gs->id) glDeleteShader(gs->id);
    if (gs->solid_id) glDeleteShader(gs->solid_id);
    if (gs->ld_id) glDeleteShader(gs->ld_id);
    if (gs->early_id) glDeleteShader(gs->early_id);
    if (gs->a2c_id) glDeleteShader(gs->a2c_id);
    for (int i = 0; i < 4; ++i) if (gs->blur_id[i]) glDeleteShader(gs->blur_id[i]);
    for (int i = 0; i < 3; ++i) if (gs->zero_id[i]) glDeleteShader(gs->zero_id[i]);
    for (int i = 0; i < 5; ++i) if (gs->half_id[i]) glDeleteShader(gs->half_id[i]);
    for (int i = 0; i < 5; ++i) if (gs->ice_id[i]) glDeleteShader(gs->ice_id[i]);
    if (gs->highp_id) glDeleteShader(gs->highp_id);
    if (gs->icb) { gles_invalidate_buffer(gs->icb); glDeleteBuffers(1, &gs->icb); }
    free(gs);
    s->be = NULL;
}

typedef struct warm_gl_api {
    EGLBoolean (*make_current)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
    EGLBoolean (*destroy_surface)(EGLDisplay, EGLSurface);
    EGLBoolean (*destroy_context)(EGLDisplay, EGLContext);
    GLuint (*create_shader)(GLenum);
    void (*shader_source)(GLuint, GLsizei, const GLchar *const *, const GLint *);
    void (*compile_shader)(GLuint);
    void (*get_shader_iv)(GLuint, GLenum, GLint *);
    void (*get_shader_log)(GLuint, GLsizei, GLsizei *, GLchar *);
    void (*delete_shader)(GLuint);
    GLuint (*create_program)(void);
    void (*attach_shader)(GLuint, GLuint);
    void (*link_program)(GLuint);
    void (*get_program_iv)(GLuint, GLenum, GLint *);
    void (*get_program_log)(GLuint, GLsizei, GLsizei *, GLchar *);
    void (*get_program_binary)(GLuint, GLsizei, GLsizei *, GLenum *, void *);
    void (*delete_program)(GLuint);
    void (*program_parameter)(GLuint, GLenum, GLint);
    void (*use_program)(GLuint);
    void (*finish)(void);
} warm_gl_api;
static warm_gl_api warm_gl;
static EGLContext warm_context = EGL_NO_CONTEXT;
static EGLSurface warm_surface = EGL_NO_SURFACE;
static pthread_t warm_thread;
static int warm_thread_started, warm_stop;
static EGLBoolean (*warm_make_current)(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
static EGLBoolean (*warm_destroy_surface)(EGLDisplay, EGLSurface);
static EGLBoolean (*warm_destroy_context)(EGLDisplay, EGLContext);
extern int cryo_ls_menu_active(void);
extern pid_t gettid(void);
extern int void_cryo_warm_ui_is_ready(void);
extern void void_cryo_warm_progress(uint32_t done, uint32_t total, int visible);

static void *warm_proc(const char *name) { return (void *)eglGetProcAddress(name); }
static uint64_t glbin_program_key(uint64_t vs, uint64_t ps, uint32_t variant, uint32_t options)
{
    uint64_t key = UINT64_C(1469598103934665603);
    key = glbin_hash(&vs, sizeof vs, key);
    key = glbin_hash(&ps, sizeof ps, key);
    key = glbin_hash(&variant, sizeof variant, key);
    key = glbin_hash(&options, sizeof options, key);
    uint64_t lib = r10_shaderlib_key();
    return glbin_hash(&lib, sizeof lib, key);
}
static int glbin_has_key(uint64_t key)
{
    if (glbin_cache && r10_glbin_cache_contains(glbin_cache, key)) return 1;
    pthread_mutex_lock(&glbin_capture_lock);
    int found = 0;
    for (uint32_t i = 0; i < GLBIN_LIMIT; ++i)
        if ((glbin_captures[i].state == 1 || glbin_captures[i].state == 2 || glbin_captures[i].state == 4) && glbin_captures[i].key == key) { found = 1; break; }
    pthread_mutex_unlock(&glbin_capture_lock);
    return found;
}

static int glbin_capture_program(uint64_t key, GLuint program)
{
    if (!glbin_enabled || !glbin_supported || !glbin_cache || !program || r10_glbin_cache_contains(glbin_cache, key)) return 0;
    pthread_mutex_lock(&glbin_capture_lock);
    int free_slot = -1;
    for (uint32_t i = 0; i < GLBIN_LIMIT; ++i) {
        glbin_capture *capture = &glbin_captures[i];
        if ((capture->state == 1 || capture->state == 2 || capture->state == 4) && capture->key == key) {
            pthread_mutex_unlock(&glbin_capture_lock); return 0;
        }
        if (capture->state == 0 || capture->state == 3) free_slot = (int)i;
    }
    if (free_slot >= 0) glbin_captures[free_slot] = (glbin_capture){ key, program, 1 };
    pthread_mutex_unlock(&glbin_capture_lock);
    return free_slot >= 0;
}

static void glbin_cancel_program(GLuint program)
{
    if (!program) return;
    pthread_mutex_lock(&glbin_capture_lock);
    for (uint32_t i = 0; i < GLBIN_LIMIT; ++i) {
        glbin_capture *capture = &glbin_captures[i];
        if (capture->program != program) continue;
        if (capture->state == 1) capture->state = 3;
        else if (capture->state == 2) capture->state = 4;
    }
    pthread_mutex_unlock(&glbin_capture_lock);
}

static void gl_delete_program(GLuint program)
{
    if (!program) return;
    glbin_cancel_program(program);
    glq_glDeleteProgram(program);
}

static int glbin_capture_current(uint64_t key, GLuint program)
{
    if (!glbin_cache || !glbin_enabled || !glbin_supported || !program || r10_glbin_cache_contains(glbin_cache, key)) return 0;
    GLint size = 0;
    warm_gl.get_program_iv(program, GL_PROGRAM_BINARY_LENGTH, &size);
    if (size <= 0 || size > (GLint)(32u << 20)) return 0;
    uint8_t *bytes = malloc((size_t)size);
    if (!bytes) return 0;
    GLsizei written = 0; GLenum format = 0;
    warm_gl.get_program_binary(program, size, &written, &format, bytes);
    int inserted = written > 0 && written <= size ? r10_glbin_cache_insert(glbin_cache, key, format, bytes, (uint32_t)written) : 0;
    free(bytes);
    return inserted > 0;
}

static int glbin_capture_pending(void)
{
    int slot = -1;
    GLuint program = 0;
    pthread_mutex_lock(&glbin_capture_lock);
    for (uint32_t i = 0; i < GLBIN_LIMIT; ++i) {
        if (glbin_captures[i].state == 3) { glbin_captures[i].state = 0; continue; }
        if (glbin_captures[i].state == 1) { slot = (int)i; program = glbin_captures[i].program; break; }
    }
    if (slot >= 0) {
        /* Hold the object current in the worker context before a concurrent delete can run. */
        warm_gl.use_program(program);
        glbin_captures[slot].state = 2;
    }
    pthread_mutex_unlock(&glbin_capture_lock);
    if (slot < 0) return 0;
    int inserted = glbin_capture_current(glbin_captures[slot].key, program);
    warm_gl.use_program(0);
    pthread_mutex_lock(&glbin_capture_lock);
    glbin_captures[slot].state = 0;
    pthread_mutex_unlock(&glbin_capture_lock);
    if (inserted) R10_LOG("GLES binary captured program=%u", program);
    return 1;
}

static const r10_lib_shader *warm_find_shader(uint64_t hash, int type)
{
    for (uint32_t i = 0; ; ++i) {
        const r10_lib_shader *s = r10_shaderlib_shader(i);
        if (!s) return NULL;
        if (s->hash == hash && s->type == (uint32_t)type) return s;
    }
}



static GLuint warm_compile_attempt(const r10_lib_shader *lib, uint64_t hash, int vertex, int mode, int *mediump)
{
    char *text = shader_text_final(lib, hash, vertex, mode);
    if (!text) return 0;
    if (caps.minor < 2) {
        char *lowered = r10_lower_essl(text, vertex, caps.minor);
        free(text);
        if (!lowered) return 0;
        text = lowered;
    }
    int is_mediump = !vertex && strstr(text, "precision mediump float;") != NULL;
    GLuint shader = warm_gl.create_shader(vertex ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
    const GLchar *source = (const GLchar *)text;
    warm_gl.shader_source(shader, 1, &source, NULL);
    warm_gl.compile_shader(shader);
    GLint ok = 0; warm_gl.get_shader_iv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok && cb_trim_mode == 2 && r10_cb_restore(text, (uint32_t)caps.max_ubo)) {
        warm_gl.shader_source(shader, 1, &source, NULL);
        warm_gl.compile_shader(shader);
        warm_gl.get_shader_iv(shader, GL_COMPILE_STATUS, &ok);
    }
    free(text);
    if (!ok) { warm_gl.delete_shader(shader); return 0; }
    if (mediump) *mediump = is_mediump;
    return shader;
}

static GLuint warm_compile(const r10_lib_shader *lib, uint64_t hash, int vertex, int *mediump)
{
    if (mediump) *mediump = 0;
    int changed = !vertex && (frag_opts() & (FRAG_LOOPS | FRAG_CLAMP | FRAG_CONTRACT | FRAG_DARK));
    GLuint shader = warm_compile_attempt(lib, hash, vertex, SHADER_TEXT_CURRENT, mediump);
    if (!shader && changed) shader = warm_compile_attempt(lib, hash, 0, SHADER_TEXT_NO_FRAGOPTS, mediump);
    if (!shader && !vertex && gles_mediump_on()) shader = warm_compile_attempt(lib, hash, 0, SHADER_TEXT_HIGHP, mediump);
    return shader;
}

static GLuint warm_link_program(GLuint vs, GLuint ps)
{
    GLuint program = warm_gl.create_program();
    if (glbin_enabled && glbin_supported && warm_gl.program_parameter)
        warm_gl.program_parameter(program, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);
    warm_gl.attach_shader(program, vs);
    warm_gl.attach_shader(program, ps ? ps : null_fragment);
    warm_gl.link_program(program);
    GLint linked = 0; warm_gl.get_program_iv(program, GL_LINK_STATUS, &linked);
    if (!linked) { warm_gl.delete_program(program); return 0; }
    return program;
}

static int warm_build(const r10_warm_recipe *recipe, GLuint *program_out)
{
    if (recipe->variant != 0) return 0;
    const r10_lib_shader *vs_lib = warm_find_shader(recipe->vs_hash, 1);
    const r10_lib_shader *ps_lib = recipe->ps_hash ? warm_find_shader(recipe->ps_hash, 0) : NULL;
    if (!vs_lib || (recipe->ps_hash && !ps_lib)) return 0;
    int ignored_mediump = 0, ps_mediump = 0;
    GLuint vs = warm_compile(vs_lib, recipe->vs_hash, 1, &ignored_mediump);
    GLuint ps = ps_lib ? warm_compile(ps_lib, recipe->ps_hash, 0, &ps_mediump) : 0;
    if (!vs || (ps_lib && !ps)) { if (vs) warm_gl.delete_shader(vs); if (ps) warm_gl.delete_shader(ps); return 0; }
    GLuint program = warm_link_program(vs, ps);
    if (!program && ps_lib && ps_mediump) {
        R10_LOG("MEDIUMP: warm link fallback VS %016llx PS %016llx", (unsigned long long)recipe->vs_hash,
                (unsigned long long)recipe->ps_hash);
        int highp = 0;
        GLuint highp_ps = warm_compile_attempt(ps_lib, recipe->ps_hash, 0, SHADER_TEXT_HIGHP, &highp);
        if (highp_ps) {
            program = warm_link_program(vs, highp_ps);
            warm_gl.delete_shader(highp_ps);
        }
    }
    warm_gl.delete_shader(vs);
    if (ps) warm_gl.delete_shader(ps);
    if (!program) return 0;
    uint32_t options = glsl_variant_options();
    uint64_t key = glbin_program_key(recipe->vs_hash, recipe->ps_hash, recipe->variant, options);
    if (glbin_cache && glbin_supported) {
        warm_gl.use_program(program);
        int inserted = glbin_capture_current(key, program);
        warm_gl.use_program(0);
        if (inserted) R10_LOG("GLES binary captured warm VS %016llx PS %016llx", (unsigned long long)recipe->vs_hash,
                              (unsigned long long)recipe->ps_hash);
    }
    *program_out = program;
    return 1;
}

static void warm_sleep_ms(long ms)
{
    struct timespec delay = { ms / 1000, (ms % 1000) * 1000000 };
    nanosleep(&delay, NULL);
}

static int warm_menu_ready(void)
{
    static uint64_t menu_since;
    static int initial_menu_ready;
    if (initial_menu_ready) return cryo_ls_menu_active();
    if (!r10_renderer_has_presented() || !cryo_ls_menu_active() || !void_cryo_warm_ui_is_ready()) { menu_since = 0; return 0; }
    uint64_t now = r10_now_ns();
    if (!menu_since) { menu_since = now; return 0; }
    if (now - menu_since < UINT64_C(250000000)) return 0; /* let the first-menu status callback finish */
    initial_menu_ready = 1;
    return 1;
}

static void *warm_worker(void *unused)
{
    (void)unused;
    if (setpriority(PRIO_PROCESS, (id_t)gettid(), 10)) R10_LOG("GLES warm worker could not lower its CPU priority");
    if (!warm_make_current || !warm_make_current(egl_display, warm_surface, warm_surface, warm_context)) {
        R10_LOG("GLES warm shared context could not be made current");
        r10_warm_set_total(0);
        void_cryo_warm_progress(0, 0, 0);
        return NULL;
    }
    int was_visible = 0, completion_logged = 0, was_menu = 0;
    uint32_t logged_done = UINT32_MAX;
    uint64_t last_save = r10_now_ns();
    while (!__atomic_load_n(&warm_stop, __ATOMIC_RELAXED)) {
        int menu = warm_menu_ready();
        uint32_t done = 0, total = 0;
        r10_warm_progress(&done, &total);
        int all_done = total && done >= total;
        int visible = menu && total && done < total;
        if (total && (done != logged_done || visible != was_visible)) {
            R10_LOG("GLES warm progress=%u/%u visible=%d", done, total, visible);
            logged_done = done;
        }
        int force_save = was_menu && !menu;
        if (all_done && !completion_logged) {
            R10_LOG("GLES warm complete=%u/%u", done, total);
            completion_logged = 1;
            force_save = 1;
        }
        if (visible != was_visible || visible) {
            void_cryo_warm_progress(done, total, visible);
            was_visible = visible;
        }
        int built = 0;
        if (menu && total && done < total) {
            uint32_t index, program = 0;
            r10_warm_recipe recipe;
            if (r10_warm_next(&index, &recipe)) {
                int ok = warm_build(&recipe, &program);
                warm_gl.finish();
                if (!ok) R10_LOG("GLES warm program failed once VS %016llx PS %016llx variant %u",
                                 (unsigned long long)recipe.vs_hash, (unsigned long long)recipe.ps_hash, recipe.variant);
                r10_warm_complete(index, ok, program, glsl_variant_options());
                built = 1;
            }
        }
        if (!built && glbin_capture_pending()) warm_sleep_ms(menu ? 8 : 200);
        else if (!built) warm_sleep_ms(menu ? 10 : 40);
        uint64_t now = r10_now_ns();
        uint64_t save_period = menu ? UINT64_C(20000000000) : UINT64_C(60000000000);
        if (glbin_cache && r10_glbin_cache_dirty(glbin_cache) &&
            (force_save || now - last_save >= save_period)) {
            int saved = r10_glbin_cache_save_if_dirty(glbin_cache);
            last_save = now;
            if (saved >= 0) R10_LOG("GLES program binaries saved=%d total=%u", saved, r10_glbin_cache_count(glbin_cache));
            else R10_LOG("GLES program binary cache write failed");
        }
        was_menu = menu;
    }
    if (glbin_cache && r10_glbin_cache_dirty(glbin_cache)) {
        int saved = r10_glbin_cache_save_if_dirty(glbin_cache);
        R10_LOG("GLES program binaries final save=%d total=%u", saved, r10_glbin_cache_count(glbin_cache));
    }
    warm_make_current(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    return NULL;
}

static void warm_start(void)
{
    uint32_t count = r10_warm_schedule_count(), total = 0, cached = 0;
    const uint32_t options = glsl_variant_options();
    for (uint32_t i = 0; i < count; ++i) {
        r10_warm_recipe r;
        if (!r10_warm_recipe_at(i, &r)) continue;
        if (r.variant != 0) {
            r10_warm_skip(i);
            R10_LOG("GLES warm recipe skipped unsupported variant VS %016llx PS %016llx variant %u",
                    (unsigned long long)r.vs_hash, (unsigned long long)r.ps_hash, r.variant);
            continue;
        }
        if (!warm_find_shader(r.vs_hash, 1) || (r.ps_hash && !warm_find_shader(r.ps_hash, 0))) {
            r10_warm_skip(i);
            R10_LOG("GLES warm recipe skipped missing shader VS %016llx PS %016llx",
                    (unsigned long long)r.vs_hash, (unsigned long long)r.ps_hash);
            continue;
        }
        uint64_t key = glbin_program_key(r.vs_hash, r.ps_hash, r.variant, options);
        if (glbin_has_key(key)) { r10_warm_cached(i); ++cached; }
        else ++total;
    }
    r10_warm_set_total(total);
    if (!glbin_enabled && !total) return;
    warm_make_current = glq_egl_make_current_direct;
    warm_destroy_surface = glq_egl_destroy_surface_direct;
    warm_destroy_context = glq_egl_destroy_context_direct;
#define WARM_PROC(F, T, N) warm_gl.F = (T)warm_proc(N)
    WARM_PROC(create_shader, PFNGLCREATESHADERPROC, "glCreateShader");
    WARM_PROC(shader_source, PFNGLSHADERSOURCEPROC, "glShaderSource");
    WARM_PROC(compile_shader, PFNGLCOMPILESHADERPROC, "glCompileShader");
    WARM_PROC(get_shader_iv, PFNGLGETSHADERIVPROC, "glGetShaderiv");
    WARM_PROC(get_shader_log, PFNGLGETSHADERINFOLOGPROC, "glGetShaderInfoLog");
    WARM_PROC(delete_shader, PFNGLDELETESHADERPROC, "glDeleteShader");
    WARM_PROC(create_program, PFNGLCREATEPROGRAMPROC, "glCreateProgram");
    WARM_PROC(attach_shader, PFNGLATTACHSHADERPROC, "glAttachShader");
    WARM_PROC(link_program, PFNGLLINKPROGRAMPROC, "glLinkProgram");
    WARM_PROC(get_program_iv, PFNGLGETPROGRAMIVPROC, "glGetProgramiv");
    WARM_PROC(get_program_log, PFNGLGETPROGRAMINFOLOGPROC, "glGetProgramInfoLog");
    WARM_PROC(get_program_binary, PFNGLGETPROGRAMBINARYPROC, "glGetProgramBinary");
    WARM_PROC(delete_program, PFNGLDELETEPROGRAMPROC, "glDeleteProgram");
    WARM_PROC(program_parameter, PFNGLPROGRAMPARAMETERIPROC, "glProgramParameteri");
    WARM_PROC(use_program, PFNGLUSEPROGRAMPROC, "glUseProgram");
    WARM_PROC(finish, PFNGLFINISHPROC, "glFinish");
#undef WARM_PROC
    if (!warm_make_current || !warm_destroy_surface || !warm_destroy_context || !warm_gl.create_shader ||
        !warm_gl.shader_source || !warm_gl.compile_shader || !warm_gl.get_shader_iv || !warm_gl.delete_shader ||
        !warm_gl.create_program || !warm_gl.attach_shader || !warm_gl.link_program || !warm_gl.get_program_iv ||
        !warm_gl.delete_program || !warm_gl.finish ||
        (glbin_enabled && glbin_supported && (!warm_gl.get_program_binary || !warm_gl.use_program))) {
        R10_LOG("GLES warm shared-context entry points unavailable");
        r10_warm_set_total(0); return;
    }
    const EGLint ctx[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    const EGLint pb[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
    warm_context = eglCreateContext(egl_display, egl_config, egl_context, ctx);
    if (warm_context == EGL_NO_CONTEXT) { R10_LOG("GLES warm shared EGL context unavailable"); r10_warm_set_total(0); return; }
    warm_surface = eglCreatePbufferSurface(egl_display, egl_config, pb);
    if (warm_surface == EGL_NO_SURFACE) {
        warm_destroy_context(egl_display, warm_context); warm_context = EGL_NO_CONTEXT;
        R10_LOG("GLES warm pbuffer unavailable"); r10_warm_set_total(0); return;
    }
    warm_stop = 0;
    if (pthread_create(&warm_thread, NULL, warm_worker, NULL)) {
        warm_destroy_surface(egl_display, warm_surface); warm_destroy_context(egl_display, warm_context);
        warm_surface = EGL_NO_SURFACE; warm_context = EGL_NO_CONTEXT; r10_warm_set_total(0); return;
    }
    warm_thread_started = 1;
    R10_LOG("GLES warm worker started recipes=%u cached=%u binary=%d", total, cached, glbin_enabled && glbin_supported);
}

static void warm_stop_and_join(void)
{
    if (warm_thread_started) {
        __atomic_store_n(&warm_stop, 1, __ATOMIC_RELAXED);
        pthread_join(warm_thread, NULL);
        warm_thread_started = 0;
    }
    if (warm_surface != EGL_NO_SURFACE && warm_destroy_surface) warm_destroy_surface(egl_display, warm_surface);
    if (warm_context != EGL_NO_CONTEXT && warm_destroy_context) warm_destroy_context(egl_display, warm_context);
    warm_surface = EGL_NO_SURFACE; warm_context = EGL_NO_CONTEXT;
}


/* Forward view-model lights (viewport max z about 0.5) publish par_Lights as zero, so the
 * light buffer stays black and the later albedo multiply crushes the weapon and the
 * temperature gauge. These pixel shaders are that light pass in the traced frame. */
static int viewmodel_light_ps(uint64_t hash)
{
    return hash == UINT64_C(0x6cc377b4e54c8b37) || hash == UINT64_C(0xa8ccdd4244078ad5)
        || hash == UINT64_C(0x08c314f2c8e41ea3) || hash == UINT64_C(0x5a4f1148d4295bf2)
        || hash == UINT64_C(0x3a2b10a36f0ffbd1);
}

static GLuint viewmodel_fill_fs(void)
{
    static GLuint id;
    static int tried;
    if (tried) return id;
    tried = 1;
    id = compile(GL_FRAGMENT_SHADER,
                 "#version 320 es\nprecision highp float;\nlayout(location = 0) out vec4 o0;\n"
                 "void main() { o0 = vec4(0.06, 0.06, 0.06, 0.0); }\n",
                 "viewmodel fill");
    R10_LOG("GLES: viewmodel fill shader %s", id ? "ready" : "failed");
    return id;
}

/* QA A/B switch shared by both view-model workarounds; cached per process. */
static int viewmodel_workaround_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("CRYO_VM_WORKAROUND");
        enabled = e ? atoi(e) != 0 : 1;
        R10_LOG("viewmodel workarounds %d", enabled);
    }
    return enabled;
}

/* Skinned default.fx: par_Lights second vec4 at +240. Zero means the pass would
 * write black into the light buffer. A nonzero value is left to the real shader. */
static int viewmodel_wants_fill(const r10_state *st, const r10_shader *ps)
{
    if (!viewmodel_workaround_enabled()) return 0;
    if (!ps || !st->viewports || !viewmodel_light_ps(ps->hash)) return 0;
    float maxz = st->viewport[0].maxz;
    if (!(maxz > 0.01f && maxz <= 0.51f)) return 0;
    r10_resource *cb = st->vs.cb[0] ? st->vs.cb[0] : st->ps.cb[0];
    if (!cb || (cb->desc.width != 3840 && cb->desc.width != 3856)) return 0;
    gl_res *g = res_be(cb);
    if (!g || !g->data || cb->desc.width < 256) return 0;
    float L[4];
    memcpy(L, g->data + 240, 16);
    if (L[0] * L[0] + L[1] * L[1] + L[2] * L[2] + L[3] * L[3] >= 1.0e-8f) return 0;
    static int logged;
    if (!logged) { logged = 1; R10_LOG("GLES: viewmodel light fill, viewport z .. %g", maxz); }
    return 1;
}

/* Diffuse/snow albedo is texture * par_DiffuseColor (m[17], byte 272). A zero
 * color leaves the view-model mesh black after the light modulate. */
static void viewmodel_albedo_color(r10_state *st, const r10_shader *ps)
{
    if (!ps || !st->viewports) return;
    if (ps->hash != UINT64_C(0x16a1ce981fe5089a) && ps->hash != UINT64_C(0xefc31b47a301f008)) return;
    float maxz = st->viewport[0].maxz;
    if (!(maxz > 0.01f && maxz <= 0.51f)) return;
    r10_resource *cb = st->ps.cb[0] ? st->ps.cb[0] : st->vs.cb[0];
    if (!cb || (cb->desc.width != 3840 && cb->desc.width != 3856) || cb->desc.width < 288) return;
    gl_res *g = res_be(cb);
    if (!g || !g->data) return;
    float c[4];
    memcpy(c, g->data + 272, 16);
    static int logged;
    if (!logged) {
        logged = 1;
        R10_LOG("GLES: viewmodel albedo m17 %g %g %g %g cb %u", c[0], c[1], c[2], c[3], cb->desc.width);
    }
    if (c[0] > 0.2f || c[1] > 0.2f || c[2] > 0.2f) return;
    c[0] = c[1] = c[2] = c[3] = 1.0f;
    memcpy(g->data + 272, c, 16);
    ++g->data_version;
    static int fixed;
    if (!fixed) { fixed = 1; R10_LOG("GLES: viewmodel albedo color 0 -> 1"); }
}

/* Gauge glass (3680-byte CB, DiffuseColor at +96) is published with alpha 0.
 * The Mosin flash shares its shader but uses SRC_ALPHA/ONE: leave its alpha alone. */
static void viewmodel_overlay_alpha(r10_state *st)
{
    if (!viewmodel_workaround_enabled()) return;
    if (!st->ps.shader || st->ps.shader->hash != UINT64_C(0x10a21baea5ca01b3)) return;
    if (!st->blend || !st->blend->d.blend.enable[0] ||
        st->blend->d.blend.src != D3D10_BLEND_SRC_ALPHA ||
        st->blend->d.blend.dst != D3D10_BLEND_INV_SRC_ALPHA) return;
    if (!st->viewports) return;
    float maxz = st->viewport[0].maxz;
    if (!(maxz > 0.01f && maxz <= 0.51f)) return;
    r10_resource *cbs[2] = { st->vs.cb[0], st->ps.cb[0] };
    for (int i = 0; i < 2; ++i) {
        r10_resource *cb = cbs[i];
        if (!cb || cb->desc.width != 3680) continue;
        gl_res *g = res_be(cb);
        if (!g || !g->data) continue;
        float c[4];
        memcpy(c, g->data + 96, 16);
        if (!(c[0] > 0.5f && c[1] > 0.5f && c[2] > 0.5f && c[3] < 0.01f)) continue;
        c[3] = 1.0f;
        memcpy(g->data + 108, &c[3], 4);
        ++g->data_version;
        static int logged;
        if (!logged) { logged = 1; R10_LOG("GLES: viewmodel overlay alpha 0 -> 1"); }
    }
}

static GLuint frag_early_shader(r10_shader *ps)
{
    gl_shader *f = ps ? (gl_shader *)ps->be : NULL;
    if (!f || f->early_tried) return f ? f->early_id : 0;
    f->early_tried = 1;
    char *text = frag_text(frag_early_text(shader_text_original(ps->lib), frag_opts()), ps->hash, frag_opts());
    if (text) f->early_id = compile(GL_FRAGMENT_SHADER, text, "early particle shader");
    free(text);
    R10_LOG("GLES: early particle shader %016llx %s", (unsigned long long)ps->hash, f->early_id ? "ready" : "fallback");
    return f->early_id;
}

static GLuint frag_half_shader(r10_shader *ps, int kind)
{
    gl_shader *f = ps ? (gl_shader *)ps->be : NULL;
    if (!f || f->half_tried[kind]) return f ? f->half_id[kind] : 0;
    f->half_tried[kind] = 1;
    char *text = frag_text(frag_half_text(frag_early_text(shader_text_original(ps->lib), frag_opts()), kind & 1, kind > 2), ps->hash, frag_opts());
    if (text) f->half_id[kind] = compile(GL_FRAGMENT_SHADER, text, "half size particle shader");
    free(text);
    R10_LOG("GLES: haze shader, %s scene depth, %016llx %s %s", kind > 2 ? "small" : "full", (unsigned long long)ps->hash, kind & 1 ? "with depth test" : "without depth test", f->half_id[kind] ? "ready" : "fallback");
    return f->half_id[kind];
}

/* kind: 0 the blur of the glow, 1 and 2 the depth of field without and with a filter (FOCUS_PROGRAM), 3 small light over the picture (LIGHT_PROGRAM) */
static GLuint frag_blur_shader(r10_shader *ps, int kind)
{
    gl_shader *f = ps ? (gl_shader *)ps->be : NULL;
    if (!f || f->blur_tried[kind]) return f ? f->blur_id[kind] : 0;
    f->blur_tried[kind] = 1;
    char *text = shader_text_original(ps->lib);
    text = kind == 3 ? frag_light_text(text) : kind ? frag_focus_text(text, ps->hash, kind == 2) : frag_blur_text(text, ps->hash);
    if (text) f->blur_id[kind] = compile(GL_FRAGMENT_SHADER, text, "blur shader");
    free(text);
    R10_LOG("GLES: %s %016llx %s", kind == 3 ? "small light over the picture, shader" : kind == 2 ? "depth of field shader with 1 or 7 reads" : kind ? "depth of field shader with 1 or 13 reads" : "blur shader with 7 reads",
            (unsigned long long)ps->hash, f->blur_id[kind] ? "ready" : "fallback");
    return f->blur_id[kind];
}

static GLuint frag_a2c_shader(r10_shader *ps)
{
    gl_shader *f = ps ? (gl_shader *)ps->be : NULL;
    if (!f || f->a2c_tried) return f ? f->a2c_id : 0;
    f->a2c_tried = 1;
    char *text = frag_text(shader_text(ps->lib), ps->hash, frag_opts());
    if (text) text = alpha_to_coverage_text(text);
    if (text) f->a2c_id = compile(GL_FRAGMENT_SHADER, text, "alpha to coverage shader");
    free(text);
    R10_LOG("GLES: alpha to coverage shader %016llx %s", (unsigned long long)ps->hash, f->a2c_id ? "ready" : "fallback");
    return f->a2c_id;
}

static GLuint frag_zero_shader(r10_shader *ps, int kind)
{
    gl_shader *f = ps ? (gl_shader *)ps->be : NULL;
    if (!f || f->zero_tried[kind]) return f ? f->zero_id[kind] : 0;
    f->zero_tried[kind] = 1;
    char *text = frag_zero_text(frag_text(shader_text(ps->lib), ps->hash, frag_opts()), kind);
    if (text) f->zero_id[kind] = compile(GL_FRAGMENT_SHADER, text, "shader that drops zeros");
    free(text);
    R10_LOG("GLES: shader %016llx that drops zeros (%s) %s", (unsigned long long)ps->hash, kind == ZERO_ADD ? "add" : "alpha", f->zero_id[kind] ? "ready" : "fallback");
    return f->zero_id[kind];
}

enum { ICE_PROGRAM = 16, MASK_PROGRAM = 18 };     /* gl_program.solid, r10_icemask.h: 16 strength, 17 strength and mask; 18 to 20 the mask */
static GLuint im_fragment(r10_shader *ps, int solid);
static int shader_usable(const gl_shader *s) { return s->id || s->waiting; }
static gl_program *program_for(r10_shader *vs, r10_shader *ps, int solid)
{
    unsigned b = (unsigned)((((uintptr_t)vs >> 4) * 31u) ^ ((uintptr_t)ps >> 4)) % PROGRAM_BUCKETS;
    for (gl_program *p = programs[b]; p; p = p->next) if (p->vs == vs && p->ps == ps && p->solid == solid) return p;
    gl_program *p = (gl_program *)calloc(1, sizeof *p);
    p->vs = vs; p->ps = ps; p->solid = solid;
    if (solid == 2) {
        gl_shader *v = (gl_shader *)vs->be;
        GLuint fs = viewmodel_fill_fs();
        if (v && shader_usable(v) && fs) {
            uint32_t options = glsl_variant_options();
            uint64_t key = glbin_program_key(vs->hash, ps ? ps->hash : 0, 2, options);
            p->id = link_cached(vs, NULL, fs, key, "viewmodel fill program");
            if (r10_dev) ++r10_dev->stats.pipelines;
        }
        if (p->id) r10_warm_record(vs->hash, ps ? ps->hash : 0, glsl_variant_options(), 2);
        p->next = programs[b];
        programs[b] = p;
        return p;
    }
    gl_shader *v = (gl_shader *)vs->be, *f = ps ? (gl_shader *)ps->be : NULL;
    if (solid == LD_PROGRAM) {
        GLuint fs = ld_fragment(ps);
        if (v && shader_usable(v) && fs) {
            uint32_t options = glsl_variant_options();
            uint64_t key = glbin_program_key(vs->hash, ps ? ps->hash : 0, (uint32_t)solid, options);
            p->id = link_cached(vs, NULL, fs, key, "direct light program");
            if (r10_dev) ++r10_dev->stats.pipelines;
        }
        if (p->id) r10_warm_record(vs->hash, ps ? ps->hash : 0, glsl_variant_options(), (uint32_t)solid);
        p->next = programs[b];
        programs[b] = p;
        return p;
    }
    if (solid >= ICE_PROGRAM) {
        GLuint fs = im_fragment(ps, solid);
        if (v && shader_usable(v) && fs) {
            p->id = link(shader_id(vs), fs, solid >= MASK_PROGRAM ? "ammo mask program" : "ice program");
            if (r10_dev) ++r10_dev->stats.pipelines;
        }
        p->next = programs[b];       /* id 0 stays, so a failure is not tried again */
        programs[b] = p;
        return p;
    }
    if (solid >= EARLY_PROGRAM) {
        GLuint fs = solid >= BLUR_PROGRAM ? frag_blur_shader(ps, solid - BLUR_PROGRAM) : solid > HALF_PROGRAM ? frag_half_shader(ps, solid - HALF_PROGRAM) : solid == EARLY_PROGRAM ? frag_early_shader(ps) : solid == A2C_PROGRAM ? frag_a2c_shader(ps) : frag_zero_shader(ps, solid - ZERO_PROGRAM);
        if (v && shader_usable(v) && fs) {
            p->id = link(shader_id(vs), fs, solid >= BLUR_PROGRAM ? "blur program" : solid > HALF_PROGRAM ? "half size particle program" : solid == EARLY_PROGRAM ? "early particle program" : solid == A2C_PROGRAM ? "alpha to coverage program" : "program that drops zeros");
            if (r10_dev) ++r10_dev->stats.pipelines;
        }
        if (!p->id) { free(p); return program_for(vs, ps, 0); }
        glbin_capture_program(glbin_program_key(vs->hash, ps ? ps->hash : 0, (uint32_t)solid, glsl_variant_options()), p->id);
        r10_warm_record(vs->hash, ps ? ps->hash : 0, glsl_variant_options(), (uint32_t)solid);
        p->next = programs[b];
        programs[b] = p;
        return p;
    }
    if (solid && f && !f->solid_id) {
        char *text = shader_text_original(ps->lib);
        const char *sample = "r0 = texture(bs_ps_t2_s2, r0.xyxx.xy);";
        char *at = text ? strstr(text, sample) : NULL;
        char *declaration = text ? strstr(text, "void ps_main()") : NULL;
        if (at && declaration && declaration < at && ps->hash == UINT64_C(0x815176b653e34a22)) {
            char *out = malloc(strlen(text) + 128);
            if (out) {
                snprintf(out, strlen(text) + 128, "%.*suniform highp vec3 cryo_solid_rgb;\n%.*sr0 = vec4(cryo_solid_rgb, 1.0);%s",
                    (int)(declaration - text), text, (int)(at - declaration), declaration, at + strlen(sample));
                out = alpha_to_coverage_text(out);
                f->solid_id = compile(GL_FRAGMENT_SHADER, out, "particle solid RGB");
                R10_LOG("GLES: particle solid RGB shader %s", f->solid_id ? "ready" : "fallback");
                free(out);
            }
        }
        free(text);
    }
    if (solid && (!f || !f->solid_id)) { free(p); return program_for(vs, ps, 0); }
    if (v && shader_usable(v) && (!ps || (f && shader_usable(f)))) {
        char what[96];
        snprintf(what, sizeof what, "program %016llx + %016llx", (unsigned long long)vs->hash, (unsigned long long)(ps ? ps->hash : 0));
        uint64_t start = r10_now_ns();
        GLuint fragment = f ? (solid ? f->solid_id : 0) : null_fragment;
        uint64_t ps_hash = ps ? ps->hash : 0;
        uint32_t options = glsl_variant_options();
        uint64_t cache_key = glbin_program_key(vs->hash, ps_hash, (uint32_t)solid, options);
        uint32_t warmed = 0;
        if (r10_warm_take_program(vs->hash, ps_hash, options, (uint32_t)solid, &warmed))
            p->id = (GLuint)warmed;
        else p->id = link_cached(vs, ps, fragment, cache_key, what);
        if (!p->id && f && !solid && f->mediump) {
            R10_LOG("MEDIUMP: link fallback %s", what);
            if (!f->highp_id) {
                char *original = shader_text_original(ps->lib);
                if (original) {
                    original = alpha_to_coverage_text(original);
                    f->highp_id = compile(GL_FRAGMENT_SHADER, original, what);
                    free(original);
                }
            }
            if (f->highp_id) p->id = link(shader_id(vs), f->highp_id, what);
        }
        void_perf_add(VOID_PERF_PROGRAM_LINK, r10_now_ns() - start, 0);
        if (p->id) {
            glbin_capture_program(cache_key, p->id);
            r10_warm_record(vs->hash, ps ? ps->hash : 0, glsl_variant_options(), (uint32_t)solid);
        }
        if (r10_dev) ++r10_dev->stats.pipelines;
    }
    p->next = programs[b];
    programs[b] = p;
    return p;
}

/* ------------------------------------------------------------------ framebuffers */
static GLuint fbo_for(const GLuint *colors, const int *levels, const int *layers, GLenum *targets, int count, GLuint depth,
                      int depth_level, int depth_layer, GLenum depth_target, int depth_stencil)
{
    uint64_t key[9] = { 0 };
    for (int i = 0; i < count; ++i)
        key[i] = (uint64_t)colors[i] << 32 | (uint64_t)(uint32_t)levels[i] << 16 | (uint64_t)(uint32_t)(layers[i] & 0xFFFF);
    key[8] = (uint64_t)depth << 32 | (uint64_t)(uint32_t)depth_level << 16 | (uint64_t)(uint32_t)(depth_layer & 0xFFFF);
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 9; ++i) { h ^= key[i]; h *= 1099511628211ull; }
    unsigned b = (unsigned)(h % FBO_BUCKETS);
    for (fbo_entry *e = fbos[b]; e; e = e->next) {
        if (memcmp(e->key, key, sizeof key)) continue;
        /* A key already checked complete is not checked again. Lean off keeps the old
         * hit path, which also returned without another glCheckFramebufferStatus. */
        if (!gles_lean_on() || e->status_known) return e->fbo;
    }
    fbo_entry *e = (fbo_entry *)calloc(1, sizeof *e);
    memcpy(e->key, key, sizeof key);
    glGenFramebuffers(1, &e->fbo);
    ts_before_bind(e->fbo);
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, e->fbo);
    GLenum bufs[8];
    for (int i = 0; i < 8; ++i) bufs[i] = GL_NONE;
    for (int i = 0; i < count; ++i) {
        if (!colors[i]) continue;
        if (targets[i] == GL_TEXTURE_2D || targets[i] == GL_TEXTURE_CUBE_MAP)
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i,
                                   targets[i] == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + layers[i] : GL_TEXTURE_2D,
                                   colors[i], levels[i]);
        else glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, colors[i], levels[i], layers[i]);
        bufs[i] = GL_COLOR_ATTACHMENT0 + i;
    }
    if (depth) {
        GLenum point = depth_stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
        if (depth_target == GL_TEXTURE_2D || depth_target == GL_TEXTURE_CUBE_MAP)
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, point,
                                   depth_target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + depth_layer : GL_TEXTURE_2D,
                                   depth, depth_level);
        else glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, point, depth, depth_level, depth_layer);
    }
    glDrawBuffers(count ? count : 1, bufs);
    GLenum status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    e->status = status;
    e->status_known = 1;
    gles_check("FBO attach/status", NULL);
    if (status != GL_FRAMEBUFFER_COMPLETE) R10_LOG("GLES: framebuffer incomplete %04X (%d colors, depth %u)", status, count, depth);
    e->next = fbos[b];
    fbos[b] = e;
    return e->fbo;
}

static GLuint lh_depth(r10_view **rtv, uint32_t count, const r10_view *dsv, GLuint tex, int *half);      /* r10_lighthalf.h */
static void lh_mark(GLuint fbo);
static GLuint view_fbo(r10_view **rtv, uint32_t count, r10_view *dsv)
{
    GLuint colors[8]; int levels[8], layers[8]; GLenum targets[8];
    int half = 0;
    for (uint32_t i = 0; i < count; ++i) {
        gl_view *v = rtv[i] ? (gl_view *)rtv[i]->be : NULL;
        if (v && rtv[i]->res && rtv[i]->res->be && v->tex != res_be(rtv[i]->res)->id) v->tex = res_be(rtv[i]->res)->id;      /* new storage */
        colors[i] = v ? v->tex : 0; levels[i] = v ? v->level : 0; layers[i] = v ? v->layer : 0;
        targets[i] = v ? v->target : GL_TEXTURE_2D;
    }
    gl_view *dv = dsv ? (gl_view *)dsv->be : NULL;
    const GLuint depth = lh_depth(rtv, count, dsv, dv ? dv->tex : 0, &half);
    const GLuint fbo = fbo_for(colors, levels, layers, targets, (int)count, depth, dv ? dv->level : 0, dv ? dv->layer : 0,
                   dv ? dv->target : GL_TEXTURE_2D, dv ? dv->depth_stencil : 0);
    if (half) lh_mark(fbo);
    return fbo;
}

/* ------------------------------------------------------------------ draw state */
static GLenum gl_blend(uint32_t b)
{
    switch (b) {
    case D3D10_BLEND_ZERO: return GL_ZERO;
    case D3D10_BLEND_ONE: return GL_ONE;
    case D3D10_BLEND_SRC_COLOR: return GL_SRC_COLOR;
    case D3D10_BLEND_INV_SRC_COLOR: return GL_ONE_MINUS_SRC_COLOR;
    case D3D10_BLEND_SRC_ALPHA: return GL_SRC_ALPHA;
    case D3D10_BLEND_INV_SRC_ALPHA: return GL_ONE_MINUS_SRC_ALPHA;
    case D3D10_BLEND_DEST_ALPHA: return GL_DST_ALPHA;
    case D3D10_BLEND_INV_DEST_ALPHA: return GL_ONE_MINUS_DST_ALPHA;
    case D3D10_BLEND_DEST_COLOR: return GL_DST_COLOR;
    case D3D10_BLEND_INV_DEST_COLOR: return GL_ONE_MINUS_DST_COLOR;
    case D3D10_BLEND_SRC_ALPHA_SAT: return GL_SRC_ALPHA_SATURATE;
    case D3D10_BLEND_BLEND_FACTOR: return GL_CONSTANT_COLOR;
    case D3D10_BLEND_INV_BLEND_FACTOR: return GL_ONE_MINUS_CONSTANT_COLOR;
    default: return GL_ONE;
    }
}
static GLenum gl_blend_alpha(uint32_t b)
{
    if (b == D3D10_BLEND_SRC_COLOR) return GL_SRC_ALPHA;
    if (b == D3D10_BLEND_INV_SRC_COLOR) return GL_ONE_MINUS_SRC_ALPHA;
    if (b == D3D10_BLEND_DEST_COLOR) return GL_DST_ALPHA;
    if (b == D3D10_BLEND_INV_DEST_COLOR) return GL_ONE_MINUS_DST_ALPHA;
    if (b == D3D10_BLEND_BLEND_FACTOR) return GL_CONSTANT_ALPHA;
    if (b == D3D10_BLEND_INV_BLEND_FACTOR) return GL_ONE_MINUS_CONSTANT_ALPHA;
    return gl_blend(b);
}
static GLenum gl_blend_op(uint32_t op)
{
    switch (op) {
    case D3D10_BLEND_OP_SUBTRACT: return GL_FUNC_SUBTRACT;
    case D3D10_BLEND_OP_REV_SUBTRACT: return GL_FUNC_REVERSE_SUBTRACT;
    case D3D10_BLEND_OP_MIN: return GL_MIN;
    case D3D10_BLEND_OP_MAX: return GL_MAX;
    default: return GL_FUNC_ADD;
    }
}
static GLenum gl_stencil_op(uint32_t op)
{
    static const GLenum t[] = { GL_KEEP, GL_KEEP, GL_ZERO, GL_REPLACE, GL_INCR, GL_DECR, GL_INVERT, GL_INCR_WRAP, GL_DECR_WRAP };
    return op < 9 ? t[op] : GL_KEEP;
}

static const r10_blend_desc default_blend = { 0, { 0 }, D3D10_BLEND_ONE, D3D10_BLEND_ZERO, D3D10_BLEND_OP_ADD, D3D10_BLEND_ONE,
                                              D3D10_BLEND_ZERO, D3D10_BLEND_OP_ADD, { 15, 15, 15, 15, 15, 15, 15, 15 } };
static const r10_depth_desc default_depth = { 1, 1, D3D10_COMPARISON_LESS, 0, 0xFF, 0xFF, { 0, 0 },
                                              { 1, 1, 1, D3D10_COMPARISON_ALWAYS }, { 1, 1, 1, D3D10_COMPARISON_ALWAYS } };
static const r10_raster_desc default_raster = { D3D10_FILL_SOLID, D3D10_CULL_BACK, 0, 0, 0, 0, 1, 0, 0, 0 };

static struct {
    r10_state_object *blend, *depth, *raster;
    uint32_t stencil_ref;
    int valid;
} applied;
static r10_state_object ld_blend;        /* direct lights: output 1 (3, 5) is scaled by the blend constant that ld_run_bind sets */

/* Last per-slot blend state sent; meaningful only while applied.valid (every raw writer clears it). */
static struct { uint32_t func[6]; uint8_t on, mask, func_known; } blend_slot[8];

static void apply_fixed_state(r10_device *d)
{
    r10_state *st = &d->st;
    const int known = applied.valid;
    if (!applied.valid || applied.blend != st->blend || (st->dirty & (R10_DIRTY_BLEND | R10_DIRTY_BLEND_FACTOR))) {
        const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
        /* D3D10 exposes eight slots; GLES devices may expose only four. */
        for (int i = 0; i < (caps.minor < 2 ? 1 : caps.max_draw_buffers) && i < 8; ++i) {
            /* CRYO_GPU_OPTS bit 32: nothing is written, so nothing has to be blended (shadow volumes: colour mask 0, blending on). */
            uint8_t m = b->mask[i] & 15, on = b->enable[i] != 0 && (m || !(gpu_opts() & 32));
            if (!known || blend_slot[i].on != on) {
                gles_blend_on((GLuint)i, on);
                blend_slot[i].on = on;
            }
            if (!known) blend_slot[i].func_known = 0;
            if (on) {
                const int scaled = (i & 1) && st->blend == &ld_blend;
                const uint32_t src = scaled ? D3D10_BLEND_BLEND_FACTOR : b->src, src_alpha = scaled ? D3D10_BLEND_BLEND_FACTOR : b->src_alpha;
                const uint32_t f[6] = { src, b->dst, src_alpha, b->dst_alpha, b->op, b->op_alpha };
                if (!blend_slot[i].func_known || memcmp(blend_slot[i].func, f, sizeof f)) {
                    if (caps.minor >= 2) {
                        glBlendFuncSeparatei((GLuint)i, gl_blend(src), gl_blend(b->dst), gl_blend_alpha(src_alpha), gl_blend_alpha(b->dst_alpha));
                        glBlendEquationSeparatei((GLuint)i, gl_blend_op(b->op), gl_blend_op(b->op_alpha));
                    } else {
                        GLenum fn[] = { gl_blend(src), gl_blend(b->dst), gl_blend_alpha(src_alpha), gl_blend_alpha(b->dst_alpha) };
                        GLenum eq[] = { gl_blend_op(b->op), gl_blend_op(b->op_alpha) };
                        glq_run_async(es3_blend_func, fn, sizeof fn);
                        glq_run_async(es3_blend_equation, eq, sizeof eq);
                    }
                    memcpy(blend_slot[i].func, f, sizeof f);
                    blend_slot[i].func_known = 1;
                }
            }
            if (!known || blend_slot[i].mask != m) {
                gles_color_mask((GLuint)i, (m & 1) != 0, (m & 2) != 0, (m & 4) != 0, (m & 8) != 0);
                blend_slot[i].mask = m;
            }
        }
        if (b->alpha_to_coverage) glEnable(GL_SAMPLE_ALPHA_TO_COVERAGE); else glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
        if (st->blend != &ld_blend) glBlendColor(st->blend_factor[0], st->blend_factor[1], st->blend_factor[2], st->blend_factor[3]);
        applied.blend = st->blend;
    }
    if (!applied.valid || applied.depth != st->depth || applied.stencil_ref != st->stencil_ref) {
        const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
        int has_depth = st->dsv != NULL;
        if (z->depth_enable && has_depth) { glEnable(GL_DEPTH_TEST); glDepthFunc(gl_compare(z->depth_func)); }
        else glDisable(GL_DEPTH_TEST);
        glDepthMask(z->depth_write_mask && has_depth ? GL_TRUE : GL_FALSE);
        if (z->stencil_enable && has_depth && st->dsv->fmt->stencil) {
            glEnable(GL_STENCIL_TEST);
            /* Direct3D's front faces are OpenGL's back faces' opposite only through glFrontFace (below). */
            glStencilFuncSeparate(GL_FRONT, gl_compare(z->front.func), (GLint)st->stencil_ref, z->stencil_read_mask);
            glStencilFuncSeparate(GL_BACK, gl_compare(z->back.func), (GLint)st->stencil_ref, z->stencil_read_mask);
            glStencilOpSeparate(GL_FRONT, gl_stencil_op(z->front.fail), gl_stencil_op(z->front.depth_fail), gl_stencil_op(z->front.pass));
            glStencilOpSeparate(GL_BACK, gl_stencil_op(z->back.fail), gl_stencil_op(z->back.depth_fail), gl_stencil_op(z->back.pass));
            glStencilMask(z->stencil_write_mask);
        } else glDisable(GL_STENCIL_TEST);
        applied.depth = st->depth;
        applied.stencil_ref = st->stencil_ref;
    }
    if (!applied.valid || applied.raster != st->raster) {
        const r10_raster_desc *r = st->raster ? &st->raster->d.raster : &default_raster;
        if (r->cull == D3D10_CULL_NONE) glDisable(GL_CULL_FACE);
        else { glEnable(GL_CULL_FACE); glCullFace(r->cull == D3D10_CULL_FRONT ? GL_FRONT : GL_BACK); }
        glFrontFace(r->front_ccw ? GL_CW : GL_CCW);
        if (r->depth_bias || r->slope_scaled_depth_bias != 0.0f) {
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(r->slope_scaled_depth_bias, (float)r->depth_bias);
        } else glDisable(GL_POLYGON_OFFSET_FILL);
        if (r->scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
        if (caps.depth_clamp) { if (!r->depth_clip) glEnable(GL_DEPTH_CLAMP_EXT); else glDisable(GL_DEPTH_CLAMP_EXT); }
        applied.raster = st->raster;
    }
    applied.valid = 1;
}

/* Bytes [lo, hi) of a dynamic buffer.
 * tight=0: reserve desc.width (256-aligned), return the ring offset of byte 0.
 * tight=1: reserve only [lo, hi), return the ring offset of byte lo. A later draw reuses the slice
 * when that byte range is already inside it. */
static uint32_t stream_buffer(r10_resource *r, uint32_t lo, uint32_t hi, int tight)
{
    gl_res *g = res_be(r);
    const uint8_t *src = r10_buffer_shadow(r);
    if (!src) src = r->host_copy;
    if (hi > r->desc.width) hi = r->desc.width;
    if (lo >= hi) lo = hi = 0;
    int stale = g->slice_version != r->version || RING_STALE(g->slice_generation) || g->slice_offset == UINT32_MAX;
    if (!tight) {
        if (stale || g->slice_tight) {
            g->slice_offset = ring_alloc(r->desc.width, 256);
            g->slice_version = r->version;
            g->slice_generation = ring_generation;
            g->slice_lo = g->slice_hi = 0;
            g->slice_tight = 0;
            if (g->slice_offset == UINT32_MAX) return UINT32_MAX;
        }
        if (src && hi > lo) {
            if (g->slice_hi <= g->slice_lo) { ring_write(g->slice_offset + lo, src + lo, hi - lo); g->slice_lo = lo; g->slice_hi = hi; }
            else {
                if (lo < g->slice_lo) { ring_write(g->slice_offset + lo, src + lo, g->slice_lo - lo); g->slice_lo = lo; }
                if (hi > g->slice_hi) { ring_write(g->slice_offset + g->slice_hi, src + g->slice_hi, hi - g->slice_hi); g->slice_hi = hi; }
            }
            if (r10_dev) r10_dev->stats.uploads_kb += (hi - lo) >> 10;
        }
        return g->slice_offset;
    }
    /* Reuse only from the same start byte: that ring offset stays 256-aligned. A higher lo would
     * shift the binding off the alignment GL requires of glBindVertexBuffer. */
    if (!stale && g->slice_tight && hi > lo && lo == g->slice_lo && hi <= g->slice_hi) {
        if (r10_dev) r10_dev->stats.uploads_kb += (hi - lo) >> 10;
        return g->slice_offset;
    }
    if (hi <= lo) return UINT32_MAX;
    uint32_t n = hi - lo;
    uint32_t at = ring_alloc(n, 256);
    if (at == UINT32_MAX) return UINT32_MAX;
    if (src) ring_write(at, src + lo, n);
    if (r10_dev) r10_dev->stats.uploads_kb += n >> 10;
    g->slice_offset = at;
    g->slice_lo = lo;
    g->slice_hi = hi;
    g->slice_tight = 1;
    g->slice_version = r->version;
    g->slice_generation = ring_generation;
    return at;
}

/* Adreno 308 V@269 spends ~0.7 ms mapping even a 12-byte index range.
 * Replace the whole store of a small draw-local buffer instead. GLQ copies
 * the payload before returning and replays in draw order. Separate names for
 * each slot keep all inputs live through the draw. Never orphan the ring. */
static GLuint tiny_upload(r10_resource *r, unsigned slot, uint64_t start, uint64_t bytes)
{
    if (!bytes || bytes >= 1024 || start + bytes > r->desc.width) return 0;
    const uint8_t *src = r10_buffer_shadow(r);
    if (!src) src = r->host_copy;
    if (!src) return 0;
    GLuint *buf = &tiny_buffers[slot];
    if (!*buf) *buf = gl_name(&gl_buffer_names);
    if (!*buf) return 0;
    glBindBuffer(GL_COPY_WRITE_BUFFER, *buf);
    glBufferData(GL_COPY_WRITE_BUFFER, (GLsizeiptr)bytes, src + (uint32_t)start, GL_STREAM_DRAW);
    return *buf;
}

static void bind_constant_buffers(r10_resource *cb, uint32_t binding, gl_program *prog, unsigned mode)
{
    if (!cb) return;
    gl_res *g = res_be(cb);
    const uint8_t *data = g->data ? g->data : r10_buffer_shadow(cb);
    if (!data) return;
    /* Dynamic indexing makes the translated skinned blocks 4096 vec4s.
     * GLES requires the bound range to cover the linked block, even when
     * the D3D buffer is shorter and every index used is in its valid range.
     * Keep real bytes intact and define the unused tail as zero. */
    uint32_t bytes=cb->desc.width;
    if (bytes > (uint32_t)caps.max_ubo) {
        static unsigned logged;
        if (logged++ < 8) R10_LOG("GLES: a constant buffer of %u bytes, the driver allows %d", bytes, caps.max_ubo);
    }
    const uint32_t block = binding < 32 ? prog->ubo_bytes[binding] : 0;
    if (block > g->cb_need) g->cb_need = block;
    bytes = r10_cb_range(mode, bytes, block, g->cb_need);
    if (adreno_v269 && binding < GLES_UBO_BINDS) {
        GLuint *buf = &standalone_ubo[binding];
        if (!*buf) glGenBuffers(1, buf);
        glBindBuffer(GL_UNIFORM_BUFFER, *buf);
        if (bytes > cb->desc.width) {
            uint8_t *padded = calloc(1, bytes);
            if (!padded) return;
            memcpy(padded, data, cb->desc.width);
            glBufferData(GL_UNIFORM_BUFFER, bytes, padded, GL_STREAM_DRAW);
            free(padded);
        } else glBufferData(GL_UNIFORM_BUFFER, bytes, data, GL_STREAM_DRAW);
        gles_bind_ubo(binding, *buf, 0, bytes, 0);
        return;
    }
    uint64_t version = g->data ? g->data_version : cb->version;
    if (!g->cb_generation || g->cb_version != version || g->cb_bytes < bytes || RING_STALE(g->cb_generation)) {
        uint64_t before = ring_stat_copy_bytes;
        int stale = g->cb_generation && g->cb_version == version && g->cb_bytes >= bytes;
        if (bytes > cb->desc.width && bytes > RING_SLOT / 2 && bytes <= RING_SLOT && ring_tail_on()) {
            g->cb_offset = ring_write_slot(data, cb->desc.width);
            if (ring_detail) ring_cb_note(cb->desc.width, block, RING_SLOT, ring_stat_copy_bytes - before, stale);
            g->cb_bytes = bytes;
            g->cb_generation = ring_generation;
            g->cb_version = version;
            gles_bind_ubo(binding, ring_buffer, g->cb_offset, bytes, g->cb_generation);
            return;
        }
        uint32_t at = ring_alloc(bytes, (uint32_t)ubo_align);
        if (at == UINT32_MAX) return;
        if (bytes>cb->desc.width) {
            if (gles_lean_on()) {
                if (!ring_write_padded(at, data, cb->desc.width, bytes)) return;
            } else {
                uint8_t *padded=(uint8_t *)calloc(1,bytes);
                if(!padded) return;
                memcpy(padded,data,cb->desc.width); ring_write(at,padded,bytes); free(padded);
            }
            static unsigned logged;
            if(logged<8){++logged;R10_LOG("GLESVM UBO binding=%u source=%u block=%u padded=%u",binding,cb->desc.width,prog->ubo_bytes[binding],bytes);}
        } else ring_write(at,data,bytes);
        if (ring_detail) ring_cb_note(cb->desc.width, block, bytes, ring_stat_copy_bytes - before, stale);
        g->cb_bytes=bytes;
        g->cb_offset = at;
        g->cb_generation = ring_generation;
        g->cb_version = version;
    }
    gles_bind_ubo(binding, ring_buffer, g->cb_offset, g->cb_bytes, g->cb_generation);
}

static void bind_cb_table(r10_stage_state *stage, const r10_shader *s, gl_program *prog)
{
    /* No verified shortcut for these declarations. Preserve the legacy
     * high-water A/B path only when the caller explicitly requested mode 1. */
    const unsigned mode = cb_trim_mode == 1 ? 1 : 0;
    const r10_lib_ubo *ubos = (const r10_lib_ubo *)r10_lib_at(s->lib->ubos);
    for (uint32_t i = 0; i < s->lib->ubo_count; ++i) {
        uint32_t slot = ubos[i].slot, binding = ubos[i].binding;
        if (slot == 14 && s->lib->icb_size) {
            gl_shader *gs = (gl_shader *)s->be;
            if (!caps.minor && binding == 30) binding = 17; /* ES 3.0 guarantees only 24 UBO slots */
            gles_bind_ubo(binding, gs->icb, 0, gs->icb_size, 0);
        } else if (slot < R10_CB_SLOTS) bind_constant_buffers(stage->cb[slot], binding, prog, mode);
    }
}

static inline void bind_stage_constants(r10_stage_state *stage, const r10_shader *s, gl_program *prog, int cb0)
{
    if (cb0 >= 0) bind_constant_buffers(stage->cb[0], (uint32_t)cb0, prog, cb_trim_mode);
    else if (cb0 == R10_CB_TABLE) bind_cb_table(stage, s, prog);
}

/* Typed SRVs used by default_icicles. lower_buffer_textures emits a matching
 * 1024-texel row stride. Upload directly from the GL buffer, including just
 * the used part of the last row. PBO offsets must stay on the GL thread. */
typedef struct {
    GLuint buffer;
    GLenum format, type;
    uint32_t count, bytes;
    uintptr_t offset;
} typed_upload;

static void upload_typed_buffer(void *arg)
{
    const typed_upload *u = arg;
    GLsizei rows = (GLsizei)(u->count / 1024), tail = (GLsizei)(u->count % 1024);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, u->buffer);
    if (rows) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1024, rows, u->format, u->type, (const void *)u->offset);
    if (tail) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, rows, tail, 1, u->format, u->type,
                              (const void *)(u->offset + (uintptr_t)rows * 1024 * u->bytes));
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
}

static int bind_typed_buffer(r10_view *v, unsigned unit)
{
    r10_resource *r = v->res;
    gl_view *gv = (gl_view *)v->be;
    const r10_format *f = v->fmt;
    if (!v->buffer_count || !f->gl_internal || !format_usable(f) ||
        ((uint64_t)v->buffer_first + v->buffer_count) * f->bytes > r->desc.width) return 0;
    if (gv->tex && gv->buffer_version == r->version) {
        gles_bind_texture_sampler(unit, GL_TEXTURE_2D, gv->tex, 0, 1, 1);
        return 1;
    }
    uint32_t at = v->buffer_first * f->bytes;
    GLuint buf = res_be(r)->id;
    if (!buf || r->discards) {
        at = stream_buffer(r, at, at + v->buffer_count * f->bytes, 1);
        if (at == UINT32_MAX) return 0;
        buf = ring_buffer;
    }
    int create = !gv->tex;
    if (create) gv->tex = gl_name(&gl_texture_names);
    gles_bind_texture_sampler(unit, GL_TEXTURE_2D, gv->tex, 0, 1, 1);
    gles_active_texture(GL_TEXTURE0 + unit);
    if (create) {
        glTexStorage2D(GL_TEXTURE_2D, 1, f->gl_internal, 1024, (GLsizei)((v->buffer_count + 1023) / 1024));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    typed_upload u = { buf, f->gl_format, f->gl_type, v->buffer_count, f->bytes, at };
    glq_run_async(upload_typed_buffer, &u, sizeof u);
    gv->buffer_version = r->version;
    return 1;
}

static void bind_textures(r10_stage_state *stage, const r10_lib_combined *c, uint32_t count)
{
    /* Only these two flags are constant. Resolve each view and its mip range
     * again, even on a hit: a lazy copy may have changed the backing store. */
    int cache = gles_cache_on(), diag = gles_diag_on();
    for (uint32_t i = 0; i < count; ++i) {
        r10_view *v = c[i].texture >= 0 ? stage->srv[c[i].texture] : NULL;
        gl_view *gv = v ? (gl_view *)v->be : NULL;
        if (gv && v->res->desc.dim == R10_DIM_BUFFER) {
            if (!bind_typed_buffer(v, c[i].unit))
                gles_bind_cached(cache, c[i].unit, GL_TEXTURE_2D, 0, 0, 1, 1);
            continue;
        }
        gl_res *vg = v ? res_be(lc_source(v->res)) : NULL;
        /* A texture that left the converted pack has a new name (gles_resource_store). */
        if (gv && vg && vg->id && gv->tex != vg->id && v->res->desc.dim != R10_DIM_BUFFER) { gv->tex = vg->id; gv->target = vg->target; }
        r10_state_object *smp = c[i].sampler >= 0 ? stage->sampler[c[i].sampler] : NULL;
        gl_sampler *gs = smp ? (gl_sampler *)smp->be : NULL;
        GLuint id = gs ? gs->id : 0;
        if (gs && v && v->fmt->kind == R10_FMT_DEPTH && !gs->compare && gs->nearest) id = gs->nearest;
        else if (gs && gs->raw && v && v->res->fmt->srgb && void_bioshock_srgb_textures && !void_bioshock_srgb_textures()) id = gs->raw;
        GLuint tex = gv ? gv->tex : 0;
        GLenum target = tex ? gv->target : GL_TEXTURE_2D;
        gles_bind_cached(cache, c[i].unit, target, tex, id, 1, 1);
        if (tex) {
            int base = gv->base, max = base + gv->levels - 1;
            if (vg->base_level != base || vg->max_level != max) {
                gles_active_texture(GL_TEXTURE0 + c[i].unit);
                if (vg->base_level != base) { glTexParameteri(target, GL_TEXTURE_BASE_LEVEL, base); vg->base_level = base; }
                if (vg->max_level != max) { glTexParameteri(target, GL_TEXTURE_MAX_LEVEL, max); vg->max_level = max; }
            }
        }
        if (diag) gles_check_errors("texture/sampler bind", v ? v->res : NULL);
    }
}

static void vertex_format(uint32_t dxgi, GLint *size, GLenum *type, GLboolean *norm, int *integer)
{
    *integer = 0; *norm = GL_FALSE;
    switch (dxgi) {
    case 2: *size = 4; *type = GL_FLOAT; return;
    case 3: *size = 4; *type = GL_UNSIGNED_INT; *integer = 1; return;
    case 4: *size = 4; *type = GL_INT; *integer = 1; return;
    case 6: *size = 3; *type = GL_FLOAT; return;
    case 7: *size = 3; *type = GL_UNSIGNED_INT; *integer = 1; return;
    case 8: *size = 3; *type = GL_INT; *integer = 1; return;
    case 10: *size = 4; *type = GL_HALF_FLOAT; return;
    case 11: *size = 4; *type = GL_UNSIGNED_SHORT; *norm = GL_TRUE; return;
    case 12: *size = 4; *type = GL_UNSIGNED_SHORT; *integer = 1; return;
    case 13: *size = 4; *type = GL_SHORT; *norm = GL_TRUE; return;
    case 14: *size = 4; *type = GL_SHORT; *integer = 1; return;
    case 16: *size = 2; *type = GL_FLOAT; return;
    case 17: *size = 2; *type = GL_UNSIGNED_INT; *integer = 1; return;
    case 18: *size = 2; *type = GL_INT; *integer = 1; return;
    case 24: *size = 4; *type = GL_UNSIGNED_INT_2_10_10_10_REV; *norm = GL_TRUE; return;
    case 28: *size = 4; *type = GL_UNSIGNED_BYTE; *norm = GL_TRUE; return;
    case 30: *size = 4; *type = GL_UNSIGNED_BYTE; *integer = 1; return;
    case 31: *size = 4; *type = GL_BYTE; *norm = GL_TRUE; return;
    case 32: *size = 4; *type = GL_BYTE; *integer = 1; return;
    case 34: *size = 2; *type = GL_HALF_FLOAT; return;
    case 35: *size = 2; *type = GL_UNSIGNED_SHORT; *norm = GL_TRUE; return;
    case 36: *size = 2; *type = GL_UNSIGNED_SHORT; *integer = 1; return;
    case 37: *size = 2; *type = GL_SHORT; *norm = GL_TRUE; return;
    case 38: *size = 2; *type = GL_SHORT; *integer = 1; return;
    case 41: *size = 1; *type = GL_FLOAT; return;
    case 42: *size = 1; *type = GL_UNSIGNED_INT; *integer = 1; return;
    case 43: *size = 1; *type = GL_INT; *integer = 1; return;
    case 49: *size = 2; *type = GL_UNSIGNED_BYTE; *norm = GL_TRUE; return;
    case 54: *size = 1; *type = GL_HALF_FLOAT; return;
    case 87: *size = 4; *type = GL_UNSIGNED_BYTE; *norm = GL_TRUE; return;   /* BGRA: no ES equivalent (see draw) */
    default: *size = 4; *type = GL_FLOAT; return;
    }
}

/* First three light draws only: compare the GLES fetch contract to Vulkan. */
static void light_input_probe(r10_state *st, const r10_draw *dr)
{
    static unsigned draws;
    if (draws >= 3 || !st->layout || !st->ps.shader || st->ps.shader->hash != UINT64_C(0x6cc377b4e54c8b37)) return;
    ++draws;
    r10_shader *vs = st->vs.shader;
    r10_view *normal = st->ps.srv[0];
    R10_LOG("GLESNDL draw=%u count=%u vs=%016llx base=%d lo=%u hi=%u t0=%ux%u", draws, dr->count, (unsigned long long)vs->hash, dr->base_vertex, dr->vertex_lo, dr->vertex_hi, normal ? normal->res->desc.width : 0, normal ? normal->res->desc.height : 0);
    for (uint32_t i=0;i<st->layout->count;++i) {
        const r10_element *e=&st->layout->el[i];
        const char *name="?"; unsigned index=0;
        for (unsigned j=0;j<vs->input_count;++j) if(vs->inputs[j].reg==e->location){name=vs->inputs[j].name;index=vs->inputs[j].index;break;}
        GLint size; GLenum type; GLboolean norm; int integer;
        vertex_format(e->format,&size,&type,&norm,&integer);
        const r10_format *f=r10_format_get(e->format);
        R10_LOG("GLESNDL %s%u loc=%u fmt=%u vk=%u slot=%u rel=%u GL=%d/%04x norm=%u int=%d stride=%u off=%u div=%u",name,index,e->location,e->format,f?f->vk:0,e->slot,e->offset,size,type,norm,integer,st->vb[e->slot].stride,st->vb[e->slot].offset,e->instanced?e->step:0);
    }
    for(unsigned slot=0;slot<R10_VB_SLOTS;++slot) {
        if(!(st->layout->slot_mask&(1u<<slot)))continue;
        r10_resource *vb=st->vb[slot].buf; gl_res *g=vb?res_be(vb):NULL;
        unsigned off=st->vb[slot].offset,n=st->vb[slot].stride;
        if(n>128)n=128;
        char hex[257]; unsigned k=0;
        const uint8_t *raw=vb?r10_buffer_shadow(vb):NULL;
        if(!raw && vb)raw=vb->host_copy;
        if(!raw && g)raw=g->data;
        GLint prev=0; int bound_read=0; void *mapped=NULL;
        if(!raw && g && g->id && off+n<=vb->desc.width){
            glGetIntegerv(GL_COPY_READ_BUFFER_BINDING,&prev);
            glBindBuffer(GL_COPY_READ_BUFFER,g->id); bound_read=1;
            mapped=glMapBufferRange(GL_COPY_READ_BUFFER,off,n,GL_MAP_READ_BIT);
        }
        if(mapped)raw=(const uint8_t *)mapped; else if(raw)raw+=off;
        if(raw && off<vb->desc.width) for(;k<n && off+k<vb->desc.width;++k)snprintf(hex+2*k,3,"%02x",raw[k]);
        if(mapped)glUnmapBuffer(GL_COPY_READ_BUFFER);
        if(bound_read)glBindBuffer(GL_COPY_READ_BUFFER,(GLuint)prev);
        hex[2*k]=0;
        R10_LOG("GLESNDL stream=%u vertex0=%s",slot,hex);
    }
}

static GLenum gl_mode(uint32_t topology)
{
    switch (topology) {
    case D3D10_PRIMITIVE_TOPOLOGY_POINTLIST: return GL_POINTS;
    case D3D10_PRIMITIVE_TOPOLOGY_LINELIST: return GL_LINES;
    case D3D10_PRIMITIVE_TOPOLOGY_LINESTRIP: return GL_LINE_STRIP;
    case D3D10_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP: return GL_TRIANGLE_STRIP;
    default: return GL_TRIANGLES;
    }
}

static GLuint bound_fbo = 0xFFFFFFFFu;
static uint32_t enabled_attribs;

static int gpu_opts(void)
{
    static int flags = -1;
    if (flags < 0) { const char *e = getenv("CRYO_GPU_OPTS"); flags = e ? atoi(e) : caps.old_mali ? 3 | 64 : 7; }
    return ab_pick(AB_GPU_OPTS, flags);
}

static r10_view *draw_dsv(const r10_state *st)
{
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    if (!(gpu_opts() & 4) || !st->dsv || z->depth_enable || z->stencil_enable) return st->dsv;
    uint32_t w = UINT32_MAX, h = UINT32_MAX;
    for (uint32_t i = 0; i < st->rtv_count; ++i) if (st->rtv[i]) {
        const r10_view *v = st->rtv[i];
        uint32_t vw = v->res->desc.width >> v->first_mip, vh = v->res->desc.height >> v->first_mip;
        if (!vw) vw = 1;
        if (!vh) vh = 1;
        if (vw < w) w = vw;
        if (vh < h) h = vh;
    }
    uint32_t zw = st->dsv->res->desc.width >> st->dsv->first_mip, zh = st->dsv->res->desc.height >> st->dsv->first_mip;
    if (!zw) zw = 1;
    if (!zh) zh = 1;
    return w == UINT32_MAX || zw < w || zh < h ? st->dsv : NULL;
}

static GLuint lh_volume_fbo(void);      /* r10_lighthalf.h */
static GLuint uf_fbo(const r10_state *st);      /* r10_uifull.h */
static void bind_targets(r10_device *d)
{
    GLuint fbo = uf_fbo(&d->st);
    if (!fbo) fbo = lh_volume_fbo();
    if (!fbo) fbo = view_fbo(d->st.rtv, d->st.rtv_count, draw_dsv(&d->st));
    ts_before_bind(fbo);
    if (fbo != bound_fbo) { gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo); bound_fbo = fbo; }
}

/* Opt in at process start with CRYO_GLES_STATE_VALIDATE=1 or the private
 * files/gles-state-validate flag. No GL queries or filesystem IO when off. */
static int state_validate_enabled(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("CRYO_GLES_STATE_VALIDATE");
        FILE *f = fopen("/data/user/0/org.cryostasis.port/files/gles-state-validate", "r");
        enabled = (e && atoi(e)) || f != NULL;
        if (f) fclose(f);
        if (enabled) R10_LOG("GLESSTATE validator enabled (40 mismatches, 40 pass records)");
    }
    return enabled;
}

static unsigned state_mismatches;
static void state_difference(r10_device *d, const char *field, int slot, GLint actual, GLint expected)
{
    if (actual == expected || state_mismatches >= 40) return;
    ++state_mismatches;
    R10_LOG("GLESSTATE mismatch frame=%llu draw=%u vs=%016llx ps=%016llx field=%s[%d] actual=%08x expected=%08x",
        (unsigned long long)d->frame, d->stats.draws,
        (unsigned long long)(d->st.vs.shader ? d->st.vs.shader->hash : 0),
        (unsigned long long)(d->st.ps.shader ? d->st.ps.shader->hash : 0), field, slot, actual, expected);
}

static void validate_draw_state(r10_device *d, const r10_draw *dr)
{
    if (caps.minor < 2 || !state_validate_enabled()) return;
    r10_state *st = &d->st;
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    const r10_raster_desc *r = st->raster ? &st->raster->d.raster : &default_raster;
    GLint q;
#define CHECK_I(p, want) do { glGetIntegerv(p, &q); state_difference(d, #p, -1, q, (GLint)(want)); } while (0)
#define CHECK_E(p, want) state_difference(d, #p, -1, glIsEnabled(p), !!(want))
    CHECK_I(GL_DRAW_FRAMEBUFFER_BINDING, bound_fbo);
    for (int i = 0; i < 4 && i < caps.max_draw_buffers; ++i) {
        state_difference(d, "GL_BLEND", i, glIsEnabledi(GL_BLEND, i), !!b->enable[i]);
        /* Blend factors/equations are immaterial when blending is disabled. */
        const GLenum fields[] = { GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA,
            GL_BLEND_DST_ALPHA, GL_BLEND_EQUATION_RGB, GL_BLEND_EQUATION_ALPHA };
        const GLint wants[] = { gl_blend(b->src), gl_blend(b->dst), gl_blend_alpha(b->src_alpha),
            gl_blend_alpha(b->dst_alpha), gl_blend_op(b->op), gl_blend_op(b->op_alpha) };
        for (int j = 0; j < 6; ++j) {
            glGetIntegeri_v(fields[j], i, &q);
            if (b->enable[i]) { char name[32]; snprintf(name, sizeof name, "blend_%04x", fields[j]); state_difference(d, name, i, q, wants[j]); }
        }
        GLboolean mask[4]; glGetBooleani_v(GL_COLOR_WRITEMASK, i, mask);
        int bits = mask[0] | mask[1] << 1 | mask[2] << 2 | mask[3] << 3;
        state_difference(d, "GL_COLOR_WRITEMASK", i, bits, b->mask[i]);
        glGetIntegerv(GL_DRAW_BUFFER0 + i, &q);
        state_difference(d, "GL_DRAW_BUFFER", i, q, i < (int)st->rtv_count && st->rtv[i] ? GL_COLOR_ATTACHMENT0 + i : GL_NONE);
        if (i < (int)st->rtv_count && st->rtv[i]) {
            gl_view *v = st->rtv[i]->be;
            glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &q);
            state_difference(d, "attachment", i, q, v->tex);
        }
    }
    CHECK_E(GL_DEPTH_TEST, z->depth_enable && st->dsv);
    if (z->depth_enable && st->dsv) CHECK_I(GL_DEPTH_FUNC, gl_compare(z->depth_func));
    CHECK_I(GL_DEPTH_WRITEMASK, z->depth_write_mask && st->dsv);
    int stencil = z->stencil_enable && st->dsv && st->dsv->fmt->stencil;
    CHECK_E(GL_STENCIL_TEST, stencil);
    if (stencil) {
        const GLenum fields[2][7] = {
            { GL_STENCIL_FUNC, GL_STENCIL_REF, GL_STENCIL_VALUE_MASK, GL_STENCIL_WRITEMASK, GL_STENCIL_FAIL, GL_STENCIL_PASS_DEPTH_FAIL, GL_STENCIL_PASS_DEPTH_PASS },
            { GL_STENCIL_BACK_FUNC, GL_STENCIL_BACK_REF, GL_STENCIL_BACK_VALUE_MASK, GL_STENCIL_BACK_WRITEMASK, GL_STENCIL_BACK_FAIL, GL_STENCIL_BACK_PASS_DEPTH_FAIL, GL_STENCIL_BACK_PASS_DEPTH_PASS } };
        for (int i = 0; i < 2; ++i) {
            const r10_stencil_op_desc *s = i ? &z->back : &z->front;
            const GLint wants[] = { gl_compare(s->func), st->stencil_ref & 255, z->stencil_read_mask, z->stencil_write_mask,
                gl_stencil_op(s->fail), gl_stencil_op(s->depth_fail), gl_stencil_op(s->pass) };
            for (int j = 0; j < 7; ++j) { char name[32]; snprintf(name, sizeof name, "stencil_%04x", fields[i][j]); glGetIntegerv(fields[i][j], &q); state_difference(d, name, i, q, wants[j]); }
        }
    }
    CHECK_E(GL_CULL_FACE, r->cull != D3D10_CULL_NONE);
    if (r->cull != D3D10_CULL_NONE) CHECK_I(GL_CULL_FACE_MODE, r->cull == D3D10_CULL_FRONT ? GL_FRONT : GL_BACK);
    CHECK_I(GL_FRONT_FACE, r->front_ccw ? GL_CW : GL_CCW);
    CHECK_E(GL_SCISSOR_TEST, r->scissor);
    if (r->scissor && st->scissors) {
        GLint box[4]; glGetIntegerv(GL_SCISSOR_BOX, box);
        const r10_rect *s = &st->scissor[0]; const GLint want[] = { s->l, s->t, s->r-s->l, s->b-s->t };
        for (int i=0;i<4;++i) state_difference(d, "scissor_box", i, box[i], want[i]);
    }
    CHECK_E(GL_POLYGON_OFFSET_FILL, r->depth_bias || r->slope_scaled_depth_bias != 0.0f);
    if (r->depth_bias || r->slope_scaled_depth_bias != 0.0f) {
        GLfloat v; glGetFloatv(GL_POLYGON_OFFSET_FACTOR, &v); state_difference(d,"polygon_factor",-1,v != r->slope_scaled_depth_bias,0);
        glGetFloatv(GL_POLYGON_OFFSET_UNITS, &v); state_difference(d,"polygon_units",-1,v != (float)r->depth_bias,0);
    }
    CHECK_E(GL_SAMPLE_ALPHA_TO_COVERAGE, b->alpha_to_coverage);
    if (caps.depth_clamp) CHECK_E(GL_DEPTH_CLAMP_EXT, !r->depth_clip);
    glGetIntegeri_v(GL_SAMPLE_MASK_VALUE, 0, &q);
    state_difference(d, "sample_mask", 0, glIsEnabled(GL_SAMPLE_MASK) ? q : -1, st->sample_mask);
    GLfloat bc[4]; glGetFloatv(GL_BLEND_COLOR, bc);
    for (int i=0;i<4;++i) {
        float want = st->blend_factor[i]; if (want<0) want=0; if (want>1) want=1;
        state_difference(d, "blend_color", i, bc[i] != want, 0);
    }
#undef CHECK_I
#undef CHECK_E
    static unsigned checked, passes, light_draws;
    static int summarized;
    static uint64_t light_frame = UINT64_MAX;
    static r10_resource *light_rt[32];
    static unsigned light_targets;
    int light = st->ps.shader && st->ps.shader->hash == UINT64_C(0x6cc377b4e54c8b37)
        && st->viewports && st->viewport[0].maxz > 0.01f && st->viewport[0].maxz <= 0.51f;
    if (light && light_frame == UINT64_MAX) {
        light_frame = d->frame;
        for (unsigned i=0;i<st->rtv_count;++i) if (st->rtv[i]) light_rt[light_targets++] = st->rtv[i]->res;
    }
    int reads = -1;
    const r10_shader *ps = st->ps.shader;
    const r10_lib_combined *combined = ps && ps->lib ? (const r10_lib_combined *)r10_lib_at(ps->lib->combined) : NULL;
    if (d->frame == light_frame && combined) for (unsigned k=0;k<ps->lib->combined_count;++k) {
        int i = combined[k].texture;
        if (i>=0 && i<R10_SRV_SLOTS && st->ps.srv[i]) for (unsigned j=0;j<light_targets;++j)
            if (light_rt[j] && st->ps.srv[i]->res == light_rt[j]) reads=i;
    }
    int viewmodel = d->frame == light_frame && st->viewports && st->viewport[0].maxz > 0.01f && st->viewport[0].maxz <= 0.51f
        && ps && !viewmodel_light_ps(ps->hash);
    if (reads >= 0) for (unsigned i=0;i<st->rtv_count && light_targets<32;++i) if (st->rtv[i]) {
        unsigned j=0; for (;j<light_targets;++j) if (light_rt[j] == st->rtv[i]->res) break;
        if (j==light_targets) light_rt[light_targets++] = st->rtv[i]->res;
    }
    /* Reserve ten records for later glove/gauge albedo/overlay draws. A shared
     * scratch light RT is also reused for world lighting earlier in the frame. */
    if (passes < 40 && ((light && light_draws < 9) || viewmodel || (passes < 30 && reads >= 0))) {
        ++passes; if (light) ++light_draws;
        R10_LOG("GLESSTATE pass frame=%llu draw=%u ps=%016llx light=%d reads=%d blend=%u,%u,%u/%u,%u,%u rt0enable=%u mask=%u a2c=%u count=%u maxz=%g",
            (unsigned long long)d->frame, d->stats.draws,
            (unsigned long long)(st->ps.shader ? st->ps.shader->hash : 0),light,reads,
            b->src,b->dst,b->op,b->src_alpha,b->dst_alpha,b->op_alpha,b->enable[0],b->mask[0],b->alpha_to_coverage,dr->count,st->viewports ? st->viewport[0].maxz : 1.0);
        for (unsigned i=0;i<st->rtv_count && i<4;++i) if (st->rtv[i]) {
            r10_view *v=st->rtv[i]; gl_res *g=res_be(v->res);
            R10_LOG("GLESSTATE rt slot=%u tex=%u resource=%s view=%s internal=%04x blend=%u mask=%u",i,g->id,v->res->fmt->name,v->fmt->name,g->internal,b->enable[i],b->mask[i]);
        }
        if (combined) for (unsigned k=0;k<ps->lib->combined_count && k<4;++k) {
            int i=combined[k].texture;
            r10_view *v=i>=0 && i<R10_SRV_SLOTS ? st->ps.srv[i] : NULL;
            if (v) { gl_res *g=res_be(v->res);
                R10_LOG("GLESSTATE src slot=%d tex=%u resource=%s view=%s internal=%04x",i,g->id,v->res->fmt->name,v->fmt->name,g->internal);
            }
        }
    }
    ++checked;
    if (!summarized && light_frame != UINT64_MAX && d->frame > light_frame + 30) {
        summarized = 1; R10_LOG("GLESSTATE gameplay checked=%u mismatches=%u frame=%llu",checked,state_mismatches,(unsigned long long)d->frame);
    }
    if (checked <= 500000 && !(checked % 50000)) R10_LOG("GLESSTATE checked=%u mismatches=%u frame=%llu",checked,state_mismatches,(unsigned long long)d->frame);
}

/* Traced frames (r10-trace-now): after each draw, read render target 0 back, log its mean colour and
 * write a 1/8 scale PPM to <data>/rtdump/dNNN.ppm. Shows which draw of a frame goes wrong. */
const char *void_data_dir(void);
static void trace_dump_target(r10_device *d)
{
    r10_view *v = d->st.rtv_count ? d->st.rtv[0] : NULL;
    if (!v || !v->res || !v->fmt) return;
    ts_barrier(v->res, NULL, TS_READ);
    uint32_t w = v->res->desc.width, h = v->res->desc.height;
    if (!w || !h) return;
    int is_float = v->fmt->gl_type == GL_HALF_FLOAT || v->fmt->gl_type == GL_FLOAT;
    float *pf = is_float ? (float *)malloc((size_t)w * h * 16) : NULL;
    uint8_t *pb = is_float ? NULL : (uint8_t *)malloc((size_t)w * h * 4);
    if (!pf && !pb) return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, bound_fbo);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    while (glGetError()) {}
    if (is_float) glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_FLOAT, pf);
    else glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, pb);
    GLenum err = glGetError();
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    if (err) { R10_LOG("TRACE   dump draw %u: read error %04X (%s)", d->stats.draws, err, v->fmt->name); free(pf); free(pb); return; }
    double sum[4] = { 0 }, n = 0;
    uint32_t sw = w / 8, sh = h / 8;
    char path[512];
    snprintf(path, sizeof path, "%s/rtdump/d%03u.ppm", void_data_dir() ? void_data_dir() : ".", d->stats.draws);
    FILE *fp = fopen(path, "wb");
    if (fp) fprintf(fp, "P6\n%u %u\n255\n", sw, sh);
    for (uint32_t y = 0; y < sh; ++y) {
        uint32_t row = (h - 1 - y * 8);   /* GL rows are bottom-up; the PPM is top-down */
        for (uint32_t x = 0; x < sw; ++x) {
            size_t at = ((size_t)row * w + x * 8) * 4;
            float c[4];
            for (int k = 0; k < 4; ++k) c[k] = is_float ? pf[at + k] : pb[at + k] / 255.0f;
            uint8_t o[3];
            for (int k = 0; k < 3; ++k) { float t = c[k] < 0 ? 0 : c[k] > 1 ? 1 : c[k]; o[k] = (uint8_t)(t * 255.0f + 0.5f); }
            for (int k = 0; k < 4; ++k) sum[k] += c[k];
            n += 1;
            if (fp) fwrite(o, 1, 3, fp);
        }
    }
    if (fp) fclose(fp);
    R10_LOG("TRACE   dump draw %u: %s %ux%u@%04x mean %.3f %.3f %.3f %.3f%s", d->stats.draws, v->fmt->name, w, h, (unsigned)(((uintptr_t)v->res >> 4) & 0xFFFF), sum[0] / n, sum[1] / n,
            sum[2] / n, sum[3] / n, fp ? "" : " (ppm open failed)");
    free(pf);
    free(pb);
}

/* First occurrence of each viewmodel shader only; no queries after the cap. */
static void viewmodel_probe(r10_state *st, r10_shader *ps)
{
    static uint64_t seen[8]; static unsigned count;
    if(!ps || !ps->lib || !st->viewports || st->viewport[0].maxz!=0.5f || count>=8)return;
    for(unsigned i=0;i<count;++i)if(seen[i]==ps->hash)return;
    seen[count++]=ps->hash;
    R10_LOG("GLESVM draw ps=%016llx errors=%u",(unsigned long long)ps->hash,gles_error_hits);
    const r10_lib_combined *c=(const r10_lib_combined *)r10_lib_at(ps->lib->combined);
    for(uint32_t i=0;i<ps->lib->combined_count && i<4;++i){
        r10_view *v=c[i].texture>=0 ? st->ps.srv[c[i].texture] : NULL;
        if(!v)continue;
        gl_res *g=res_be(v->res); gl_view *gv=(gl_view *)v->be;
        glActiveTexture(GL_TEXTURE0+c[i].unit);
        GLint immutable=0,levels=0,width=0;
        glGetTexParameteriv(gv->target,GL_TEXTURE_IMMUTABLE_FORMAT,&immutable);
        glGetTexParameteriv(gv->target,GL_TEXTURE_IMMUTABLE_LEVELS,&levels);
        GLenum target=gv->target==GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : gv->target;
        if (caps.minor) glGetTexLevelParameteriv(target,gv->base,GL_TEXTURE_WIDTH,&width);
        else width = (GLint)(v->res->desc.width >> gv->base);
        R10_LOG("GLESVM tex slot=%d fmt=%s view=%s internal=%04x size=%ux%u mips=%u range=%d..%d immutable=%d/%d complete=%d decoded=%d pack=%d errors=%u",c[i].texture,v->res->fmt->name,v->fmt->name,g->internal,v->res->desc.width,v->res->desc.height,v->res->desc.mips,g->base_level,g->max_level,immutable,levels,immutable && width && g->base_level>=0 && g->max_level<levels,g->decoded,g->converted,gles_error_hits);
    }
    shadow_active = -1;
}

static void gles_set_base_vertex(gl_program *prog, int32_t value)
{
    if (prog->base_vertex_loc < 0) return;
    if (gles_lean_on() && prog->ub_bv_valid && prog->ub_bv == value) return;
    glUniform1i(prog->base_vertex_loc, value);
    prog->ub_bv_valid = 1;
    prog->ub_bv = value;
}

static void gles_set_base_instance(gl_program *prog, int32_t value)
{
    if (prog->base_instance_loc < 0) return;
    if (gles_lean_on() && prog->ub_bi_valid && prog->ub_bi == value) return;
    glUniform1i(prog->base_instance_loc, value);
    prog->ub_bi_valid = 1;
    prog->ub_bi = value;
}

static void gles_set_solid(gl_program *prog, float r, float g, float b)
{
    if (prog->solid_loc < 0) return;
    if (gles_lean_on() && prog->ub_solid_valid && prog->ub_solid_r == r && prog->ub_solid_g == g && prog->ub_solid_b == b) return;
    glUniform3f(prog->solid_loc, r, g, b);
    prog->ub_solid_valid = 1;
    prog->ub_solid_r = r;
    prog->ub_solid_g = g;
    prog->ub_solid_b = b;
}

#include "r10_lightdirect.h"
static int clip_on;              /* GL_CLIP_DISTANCE0_EXT */
/* Is the clip plane on?  A glIsEnabled goes through the GL queue as a synchronous call: the game's main thread stops until the GL
 * thread has worked off everything before it.  The clears of depth and stencil asked twice per frame, which cost 5-14 ms of waiting
 * per frame.  Every place that changes the state keeps clip_on, so it is the answer.
 * CRYO_GLES_CLIPSYNC: 0 = clip_on (default), 1 = ask the driver as before, 2 = ask, compare and log a difference. */
static int clip_enabled(void)
{
    static int mode = -1;
    if (mode < 0) { const char *e = getenv("CRYO_GLES_CLIPSYNC"); mode = e ? atoi(e) : 0; R10_LOG("GLES: clip state from %s", mode ? "the driver" : "the renderer"); }
    if (!mode) return clip_on;
    int real = glIsEnabled(GL_CLIP_DISTANCE0_EXT) != 0;
    static unsigned bad;
    if (mode == 2 && real != clip_on && bad++ < 20) R10_LOG("GLES: CLIP STATE DIFFERS: driver %d, renderer %d", real, clip_on);
    return real;
}
#include "r10_halfpart.h"
#include "r10_lighthalf.h"
#include "r10_lazycopy.h"
#include "r10_layers.h"
#include "r10_uifull.h"

/* Also check binaries from the warm worker or disk. They can come from a
 * successful retry with a full-width block. A mismatch sends this stage
 * through the untrimmed table path, without penalizing any other program. */
static void verify_cb0(gl_program *prog, const r10_shader *s, r10_gl_bindings *plan)
{
    int binding = plan->cb0;
    if (binding < 0) return;
    if (binding >= 32 || !s->be) { plan->cb0 = R10_CB_TABLE; return; }
    gl_shader *gs = (gl_shader *)s->be;
    if (!gs->cb_declared) {
        char *text = shader_text_original(s->lib);
        gs->cb_declared = r10_cb_declared(text);
        free(text);
    }
    const uint32_t linked = prog->ubo_bytes[binding];
    if (!r10_cb_verified(gs->cb_declared, &prog->ubo_bytes[binding])) {
        plan->cb0 = R10_CB_TABLE;
        static unsigned logged;
        if (linked && logged++ < 12)
            R10_LOG("GLES: full CB0 for %016llx, declared=%u linked=%u", (unsigned long long)s->hash, gs->cb_declared, linked);
    }
}

/* The locations of the uniforms, and what is known of their values. The program is in use. */
static void gles_program_params(gl_program *prog)
{
    if (prog->epoch != lh_epoch) { prog->ub_bv_valid = prog->ub_bi_valid = prog->ub_solid_valid = 0; prog->a2c_set = -1; prog->epoch = lh_epoch; }
    /* Direct3D SV_VertexID does not include BaseVertexLocation. GLES folds that
     * base into gl_VertexID, so translated shaders subtract cryo_base_vertex. */
    if (!prog->draw_params_known) {
        if (!caps.minor) glq_run_async(es3_bind_program, &prog->id, sizeof prog->id);
        prog->base_vertex_loc = glGetUniformLocation(prog->id, "cryo_base_vertex");
        prog->base_instance_loc = glGetUniformLocation(prog->id, "SPIRV_Cross_BaseInstance");
        prog->a2c_loc = glGetUniformLocation(prog->id, "cryo_a2c");
        prog->solid_loc = glGetUniformLocation(prog->id, "cryo_solid_rgb");
        prog->light_color_loc = prog->solid == LD_PROGRAM ? glGetUniformLocation(prog->id, LD_COLOR) : -1;
        prog->light_scale_loc = prog->solid == LD_PROGRAM ? glGetUniformLocation(prog->id, LD_SCALE) : -1;
        prog->ice_loc = prog->solid == ICE_PROGRAM || prog->solid == ICE_PROGRAM + 1 ? glGetUniformLocation(prog->id, "cryo_ice") : -1;
        prog->vs_bind = r10_gl_decode_bindings(prog->vs->lib);
        prog->ps_bind = r10_gl_decode_bindings(prog->ps ? prog->ps->lib : NULL);
        if (prog->vs_bind.cb0 != R10_NO_CB || prog->ps_bind.cb0 != R10_NO_CB) {
            GLint blocks = 0;
            glGetProgramiv(prog->id, GL_ACTIVE_UNIFORM_BLOCKS, &blocks);
            for (GLint i = 0; i < blocks; ++i) {
                GLint binding = 0, bytes = 0;
                glGetActiveUniformBlockiv(prog->id, (GLuint)i, GL_UNIFORM_BLOCK_BINDING, &binding);
                glGetActiveUniformBlockiv(prog->id, (GLuint)i, GL_UNIFORM_BLOCK_DATA_SIZE, &bytes);
                if (binding >= 0 && binding < 32 && bytes > 0) prog->ubo_bytes[binding] = (uint32_t)bytes;
            }
            if (cb_trim_mode == 2) {
                verify_cb0(prog, prog->vs, &prog->vs_bind);
                verify_cb0(prog, prog->ps, &prog->ps_bind);
            }
        }
        prog->a2c_set = -1;
        prog->draw_params_known = 1;
    }
}
#include "r10_icemask.h"
#include "r10_drawprobe.h"

/* CRYO_GLES_FRAMEDIAG=1 (test aid, needs no screen recording): one line per frame with what was recorded, one with the picture. */
static struct { unsigned draws, issued, depth_only, equal, clears, clear_at, clear_last; uint64_t indices; uint32_t hash; float m[4]; int has_m; } fdg;
static int fdg_on(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("CRYO_GLES_FRAMEDIAG"); on = e ? atoi(e) : 0; }
    return on;
}
static void fdg_draw(r10_state *st, const r10_draw *dr, const r10_shader *vs, const r10_shader *ps)
{
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    int color = 0;
    for (uint32_t i = 0; i < st->rtv_count; ++i) if (st->rtv[i]) color = 1;
    ++fdg.draws;
    fdg.indices += dr->count;
    fdg.hash = fdg.hash * 16777619u ^ (uint32_t)(vs ? vs->hash : 0) ^ (uint32_t)((ps ? ps->hash : 0) >> 32) ^ dr->count;
    if (z->depth_enable && z->depth_func == 3) ++fdg.equal;
    if (!color && st->dsv && z->depth_enable && z->depth_write_mask) {
        ++fdg.depth_only;
        const float *m = fdg.has_m ? NULL : ld_constants(&st->vs, 4);
        if (m) { fdg.has_m = 1; fdg.m[0] = m[0]; fdg.m[1] = m[3]; fdg.m[2] = m[7]; fdg.m[3] = m[15]; }
    }
}
typedef struct { GLuint tex; int w, h; unsigned frame; } fdg_arg;
static void fdg_picture(void *p)      /* GL thread */
{
    enum { N = 8, S = 32 };
    static GLuint pbo[N], fbo; static unsigned frame[N], n;
    const fdg_arg *a = p;
    if (!fbo) {
        glGenFramebuffers(1, &fbo); glGenBuffers(N, pbo);
        for (int i = 0; i < N; ++i) { glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo[i]); glBufferData(GL_PIXEL_PACK_BUFFER, 2 * S * S * 4, NULL, GL_STREAM_READ); }
    }
    unsigned k = n % N;
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo[k]);
    if (n >= N) {
        const uint8_t *px = glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, 2 * S * S * 4, GL_MAP_READ_BIT);
        if (px) {
            unsigned sum[2] = { 0, 0 };
            for (int i = 0; i < 2 * S * S; ++i) sum[i / (S * S)] += px[i * 4] + px[i * 4 + 1] + px[i * 4 + 2];
            glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            R10_LOG("FDP frame %u low %.1f high %.1f", frame[k], sum[0] / (3.0 * S * S), sum[1] / (3.0 * S * S));
        }
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, a->tex, 0);
    glReadPixels(a->w * 59 / 100, a->h * 13 / 100 - S / 2, S, S, GL_RGBA, GL_UNSIGNED_BYTE, (void *)0);
    glReadPixels(a->w * 59 / 100, a->h * 87 / 100 - S / 2, S, S, GL_RGBA, GL_UNSIGNED_BYTE, (void *)(uintptr_t)(S * S * 4));
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    frame[k] = a->frame; ++n;
}
static void fdg_present(r10_device *d, r10_resource *bb)
{
    if (fdg.draws > 100) {
        R10_LOG("FDR frame %u draws %u issued %u depthonly %u equal %u clears %u first %u last %u idx %llu hash %08x m %.4f %.4f %.4f %.4f", (unsigned)d->frame,
                fdg.draws, fdg.issued, fdg.depth_only, fdg.equal, fdg.clears, fdg.clear_at, fdg.clear_last, (unsigned long long)fdg.indices, fdg.hash, fdg.m[0], fdg.m[1], fdg.m[2], fdg.m[3]);
        fdg_arg a = { res_be(bb)->id, (int)bb->desc.width, (int)bb->desc.height, (unsigned)d->frame };
        glq_run_async(fdg_picture, &a, sizeof a);
    }
    memset(&fdg, 0, sizeof fdg);
}

/* build_cryo_shaders.expand_fluid replaces the typed t0 fetches with two
 * instanced attributes. A separate VAO keeps the normal IA cache intact. */
static void draw_fluid(r10_device *d, const r10_draw *dr)
{
    const r10_view *v = d->st.vs.srv[0];
    r10_resource *r = v ? v->res : NULL;
    if (!r || r->desc.dim != R10_DIM_BUFFER || !v->fmt ||
        (v->format != 2 && v->format != 10 && v->format != 11 && v->format != 13)) {
        if (!d->disabled_gs_logged++) R10_LOG("fluid: unsupported t0 buffer, format %u", v ? v->format : 0);
        return;
    }
    const uint32_t step = v->fmt->bytes;
    const uint64_t end = 2ull * ((uint64_t)dr->first + dr->count);
    if (end > v->buffer_count || (v->buffer_first + end) * step > r->desc.width) {
        if (!d->disabled_gs_logged++) R10_LOG("fluid: t0 range exceeds buffer (%u, %u, %u)",
                                              dr->first, dr->count, v->buffer_count);
        return;
    }
    uint32_t at = (v->buffer_first + 2 * dr->first) * step;
    GLuint buf = res_be(r)->id;
    if (!buf || r->discards) {
        at = stream_buffer(r, at, at + dr->count * 2 * step, 1);
        if (at == UINT32_MAX) return;
        buf = ring_buffer;
    }
    if (!uf_target(&d->st)) lc_bound(d);
    glBindVertexArray(fluid_vao);
    glBindBuffer(GL_ARRAY_BUFFER, buf);
    es3_attribute a = { .divisor = 1, .stride = (GLsizei)(2 * step) };
    int integer;
    vertex_format(v->format, &a.size, &a.type, &a.norm, &integer);
    for (a.location = 0; a.location < 2; ++a.location) {
        a.offset = at + a.location * step;
        glEnableVertexAttribArray(a.location);
        glq_run_async(es3_set_attribute, &a, sizeof a);
    }
    ++fdg.issued;
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)dr->count);
    glBindVertexArray(vao);
    static int logged;
    if (!logged++) R10_LOG("fluid: instanced %016llx, format %u, count %u",
                           (unsigned long long)d->st.gs.shader->hash, v->format, dr->count);
}

static void gles_draw_body(r10_device *d, const r10_draw *dr)
{
    gl_current();
    r10_state *st = &d->st;
    r10_shader *vs = st->gs.shader ? st->gs.shader : st->vs.shader, *ps = st->ps.shader;
    r10_view *solid_view = st->ps.srv[2];
    lh_draw(d, ps);
    if (fdg_on()) fdg_draw(st, dr, vs, ps);
    int half = !st->gs.shader && hp_mode() ? hp_wants(d, dr, ps) : 0;
    if (hp.open && (!half || hp_other(st))) hp_flush_for(d, 1);
    if (half && lc.n && st->rtv[0]) lc_clear_first(d, st->rtv[0]->res);      /* the haze goes into another target first */
    if (hp.dirty) { st->dirty = R10_DIRTY_ALL; hp.dirty = 0; }
    int fill = viewmodel_wants_fill(st, ps);
    unsigned particle_rgb = !fill && (gpu_opts() & 16) && solid_view && solid_view->res->desc.dim != R10_DIM_BUFFER ?
        r10_particle_solid(st, &res_be(solid_view->res)->solid) : 0;
    const int light = ld_flags() ? ld_draw(d, dr, ps, fill || particle_rgb) : LD_NORMAL;
    if (light == LD_DROP) return;
    int variant = light == LD_DIRECT ? LD_PROGRAM : fill ? 2 : particle_rgb != 0;
    if (half && (variant || light != LD_NORMAL || ld.quad_now || !frag_half_shader(ps, half) || !hp_begin(d))) { half = 0; hp_flush(d); }
    if (hp.dirty) { st->dirty = R10_DIRTY_ALL; hp.dirty = 0; }
    if (half) variant = HALF_PROGRAM + half;
    if (!variant && im.now) variant = ICE_PROGRAM + im.now - 1;
    if (!variant && lh_over(st, ps)) variant = LIGHT_PROGRAM;
    if (!variant && frag_opts()) {
        if ((frag_opts() & FRAG_A2C) && st->blend && st->blend->d.blend.alpha_to_coverage) variant = A2C_PROGRAM;
        else if (frag_wants_early(st, ps)) variant = EARLY_PROGRAM;
        else if (frag_wants_blur(st, ps)) variant = BLUR_PROGRAM;
        else if ((variant = frag_wants_focus(st, ps)) != 0) { }
        else if ((variant = frag_wants_zero(st, ps, dr->count)) != ZERO_NONE) variant += ZERO_PROGRAM;
    }
    gl_program *prog = program_for(vs, ps, variant);
    if (!prog->id && variant >= ICE_PROGRAM) prog = program_for(vs, ps, variant = 0);
    if (half && prog->solid != variant) {
        hp.failed = 1; half = 0; hp_flush(d);
        if (hp.dirty) { st->dirty = R10_DIRTY_ALL; hp.dirty = 0; }
    }
    if (!prog->id) { if (light == LD_DIRECT) ((gl_shader *)ps->be)->ld_k = -1; return; }
    if (light == LD_DIRECT) st->dirty &= ~(uint32_t)R10_DIRTY_SCISSOR; else
    if (ld.quad_now && ld_bind_quad(st)) applied.valid = 0; else
    if (half && hp.open) applied.valid = 0;      /* stays in the half size target: no other framebuffer in between */
    else
    if ((st->dirty & R10_DIRTY_TARGETS) || ((gpu_opts() & 4) && (st->dirty & R10_DIRTY_DEPTH))) { bind_targets(d); applied.valid = 0; }
    else if (bound_fbo == 0xFFFFFFFFu) bind_targets(d);
    if (light != LD_DIRECT) ts_draw(st, bound_fbo, draw_dsv(st));
    gles_use_program(prog->id);
    gles_program_params(prog);
    if (prog->solid && particle_rgb && prog->solid_loc >= 0) {
        unsigned bits = particle_rgb - 1;
        gles_set_solid(prog, (float)(bits & 1), (float)((bits >> 1) & 1), (float)((bits >> 2) & 1));
    }
    if (prog->a2c_loc >= 0) {
        int a2c = st->blend && st->blend->d.blend.alpha_to_coverage;
        if (a2c != prog->a2c_set) { glUniform1i(prog->a2c_loc, a2c); prog->a2c_set = a2c; }
    }
    gles_set_base_vertex(prog, dr->base_vertex);
    gles_set_base_instance(prog, (int32_t)dr->first_instance);
    gles_check("draw program/targets", st->rtv[0] ? st->rtv[0]->res : NULL);
    if (light == LD_DIRECT) {
        ld_send_color(prog->id, prog->light_color_loc, prog->light_scale_loc);
        r10_state_object *blend = st->blend;
        if (!ld_blend.d.blend.src) {
            r10_blend_desc *b = &ld_blend.d.blend;
            for (int i = 0; i < ld_outputs(); ++i) b->enable[i] = 1;
            b->src = b->dst = b->src_alpha = b->dst_alpha = D3D10_BLEND_ONE;
            b->op = b->op_alpha = D3D10_BLEND_OP_ADD;
            memset(b->mask, 15, sizeof b->mask);
        }
        st->blend = &ld_blend;
        const int known = applied.valid;
        apply_fixed_state(d);
        if (!known) ld_send_masks();
        st->blend = blend;
        glEnable(GL_SCISSOR_TEST);
    } else apply_fixed_state(d);
    gles_check("draw fixed state", st->rtv[0] ? st->rtv[0]->res : NULL);
    if (st->dirty & (R10_DIRTY_VIEWPORT | R10_DIRTY_TARGETS)) {
        const r10_viewport *v = &st->viewport[0];
        if (st->viewports) { if (uf_target(st)) uf_viewport(v); else glViewport(v->x, v->y, (GLsizei)v->w, (GLsizei)v->h); glDepthRangef(v->minz, v->maxz); }
    }
    if (light != LD_DIRECT && (st->dirty & (R10_DIRTY_SCISSOR | R10_DIRTY_TARGETS))) {
        const r10_rect *s = &st->scissor[0];
        if (st->scissors) { if (uf_target(st)) uf_scissor(s); else glScissor(s->l, s->t, s->r - s->l, s->b - s->t); }
    }
    if (caps.clip_distance) {
        int want = vs->lib && (vs->lib->flags & R10_LIB_CLIP_DISTANCE);
        if (want != clip_on) { if (want) glEnable(GL_CLIP_DISTANCE0_EXT); else glDisable(GL_CLIP_DISTANCE0_EXT); clip_on = want; }
    }
    viewmodel_albedo_color(st, ps);
    viewmodel_overlay_alpha(st);
    bind_stage_constants(&st->vs, vs, prog, prog->vs_bind.cb0);
    bind_stage_constants(&st->ps, ps, prog, prog->ps_bind.cb0);
    light_input_probe(st, dr);
    if (prog->vs_bind.texture_count) bind_textures(&st->vs, prog->vs_bind.textures, prog->vs_bind.texture_count);
    if (prog->ps_bind.texture_count) bind_textures(&st->ps, prog->ps_bind.textures, prog->ps_bind.texture_count);
    if (prog->solid == LIGHT_PROGRAM) lh_bind_over(st);
    if (prog->solid >= ICE_PROGRAM) im_bind(st, prog);
    viewmodel_probe(st, ps);
    gles_check("draw textures/constants", st->rtv[0] ? st->rtv[0]->res : NULL);
    int probe_draw = 0;
    if (st->gs.shader) {
        draw_fluid(d, dr);
        goto drawn;
    }
    /* Vertex input */
    r10_layout *l = st->layout;
    uint32_t want = 0;
    /* Tight slices start at vertex_lo, so the draw's base must drop by vertex_lo (and cryo_base_vertex with it,
     * so SV_VertexID stays the raw index). Only when every per-vertex stream is dynamic: a static stream is
     * still addressed from byte 0 and would fetch the wrong vertex. Instanced streams stay on the wide slice. */
    int vb_range = 0;
    int32_t vb_rebase = dr->base_vertex;
    /* ES 3.0 can use compact slices for arrays and for indexed meshes whose
     * first fetched vertex corresponds to raw index 0. No IB rewrite needed. */
    int compact = caps.minor >= 2 || !dr->indexed || (int64_t)dr->base_vertex == dr->vertex_lo;
    if (l && compact && gles_vb_range_on() && dr->vertex_hi != 0xFFFFFFFFu && dr->vertex_hi > dr->vertex_lo) {
        vb_range = 1;
        for (uint32_t slots = l->slot_mask & ~l->instanced_mask; slots; slots &= slots - 1) {
            uint32_t slot = __builtin_ctz(slots);
            r10_resource *vb = st->vb[slot].buf;
            if (!vb) continue;
            if (!st->vb[slot].stride) { vb_range = 0; break; }
            gl_res *g = res_be(vb);
            if (g->id && !vb->discards) { vb_range = 0; break; }
        }
        if (vb_range) {
            int64_t reb = (int64_t)dr->base_vertex - (int64_t)dr->vertex_lo;
            if (reb > 2147483647ll) reb = 2147483647ll;
            if (reb < -2147483647ll) reb = -2147483647ll;
            vb_rebase = (int32_t)reb;
        }
    }
    if (l) {
        int format_hit = gles_cache_on() && shadow_fmt_valid && shadow_fmt_layout == l && shadow_fmt_hash == l->hash;
        want = l->location_mask;
        if (!format_hit && caps.minor >= 2) for (uint32_t i = 0; i < l->count; ++i) {
            const r10_element *e = &l->el[i];
            GLint size; GLenum type; GLboolean norm; int integer;
            vertex_format(e->format, &size, &type, &norm, &integer);
            if (integer) glVertexAttribIFormat(e->location, size, type, e->offset);
            else glVertexAttribFormat(e->location, size, type, norm, e->offset);
            glVertexAttribBinding(e->location, e->slot);
        }
        for (uint32_t slots = l->slot_mask; slots; slots &= slots - 1) {
            uint32_t slot = __builtin_ctz(slots);
            r10_resource *vb = st->vb[slot].buf;
            uint32_t stride = st->vb[slot].stride, offset = st->vb[slot].offset;
            int instanced = (l->instanced_mask & (1u << slot)) != 0;
            if (!format_hit && caps.minor >= 2) glVertexBindingDivisor(slot, l->step[slot]);
            if (!vb) { gles_bind_vertex_buffer(slot, 0, 0, (GLsizei)stride); continue; }
            gl_res *g = res_be(vb);
            if (g->id && !vb->discards) gles_bind_vertex_buffer(slot, g->id, offset, (GLsizei)stride);
            else {
                uint32_t lo, hi;
                int tight = 0;
                if (instanced) { lo = offset; hi = offset + (dr->first_instance + dr->instances) * stride; }
                else if (dr->vertex_hi == 0xFFFFFFFFu) { lo = offset; hi = vb->desc.width; }
                else { lo = offset + dr->vertex_lo * stride; hi = offset + dr->vertex_hi * stride; tight = vb_range; }
                if (tiny_stream && tight) {
                    GLuint buf = tiny_upload(vb, slot, offset + (uint64_t)dr->vertex_lo * stride,
                                             (uint64_t)(dr->vertex_hi - dr->vertex_lo) * stride);
                    if (buf) { gles_bind_vertex_buffer(slot, buf, 0, (GLsizei)stride); continue; }
                }
                uint32_t at = stream_buffer(vb, lo, hi, tight);
                if (at == UINT32_MAX) return;
                /* tight: `at` is byte lo, and lo already includes the IA offset, so the binding starts there.
                 * The 256-byte ring alignment is the binding offset (GL requires a non-negative multiple of 4). */
                gles_bind_vertex_buffer(slot, ring_buffer, tight ? at : at + offset, (GLsizei)stride);
            }
        }
        shadow_fmt_valid = 1;
        shadow_fmt_layout = l;
        shadow_fmt_hash = l->hash;
    } else {
        shadow_fmt_valid = 1;
        shadow_fmt_layout = NULL;
        shadow_fmt_hash = 0;
    }
    for (uint32_t changed = want ^ enabled_attribs; changed; changed &= changed - 1) {
        uint32_t i = __builtin_ctz(changed);
        if (want & (1u << i)) glEnableVertexAttribArray(i);
        else glDisableVertexAttribArray(i);
    }
    enabled_attribs = want;
    if (caps.minor < 2 && l) {
        /* No separate vertex bindings or base vertex. Fold positive bases into
         * per-vertex byte offsets. A negative base is rebased in the IB below. */
        const unsigned base = !vb_range && dr->indexed && dr->base_vertex > 0 ? (unsigned)dr->base_vertex : 0;
        if (base) gles_set_base_vertex(prog, 0);
        for (uint32_t i = 0; i < l->count; ++i) {
            const r10_element *e = &l->el[i];
            const gles_vb_shadow *vb = &shadow_vb[e->slot];
            if (!vb->valid || !vb->buf) { glDisableVertexAttribArray(e->location); enabled_attribs &= ~(1u << e->location); continue; }
            es3_attribute a = { .location = e->location, .divisor = e->instanced ? e->step : 0, .stride = vb->stride,
                                .offset = vb->offset + e->offset + (e->instanced ? 0 : base * vb->stride) };
            int integer;
            vertex_format(e->format, &a.size, &a.type, &a.norm, &integer);
            a.integer = integer;
            glBindBuffer(GL_ARRAY_BUFFER, vb->buf);
            glq_run_async(es3_set_attribute, &a, sizeof a);
        }
    }
    if (d->frame == 120 && menu_probe_on()) {
        static unsigned probe;
        if (probe < 2) {
            const r10_state_object *ds = st->depth, *rs = st->raster;
            const r10_view *rt = st->rtv_count ? st->rtv[0] : NULL;
            gl_res *tg = rt && rt->res ? res_be(rt->res) : NULL;
            GLenum fst = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
            float xyz[3] = { 0 };
            uint32_t vbid = 0, disc = 0;
            if (l && l->count) {
                const r10_element *e = &l->el[0];
                r10_resource *vb = st->vb[e->slot].buf;
                gl_res *vg = vb ? res_be(vb) : NULL;
                vbid = vg ? vg->id : 0;
                disc = vb ? vb->discards : 0;
                const uint8_t *shadow = vb ? r10_buffer_shadow(vb) : NULL;
                if (!shadow && vb) shadow = vb->host_copy;
                uint32_t stride = st->vb[e->slot].stride;
                uint32_t at = st->vb[e->slot].offset + dr->vertex_lo * stride + e->offset;
                if (shadow && vb && at + 12 <= vb->desc.width) memcpy(xyz, shadow + at, 12);
            }
            r10_view *psv = st->ps.srv_max ? st->ps.srv[0] : NULL;
            uint32_t tw = psv && psv->res ? psv->res->desc.width : 0;
            uint32_t th = psv && psv->res ? psv->res->desc.height : 0;
            char raw[24 * 3 + 1];
            raw[0] = 0;
            if (l && l->count) {
                const r10_element *e0 = &l->el[0];
                r10_resource *vb = st->vb[e0->slot].buf;
                const uint8_t *shadow = vb ? r10_buffer_shadow(vb) : NULL;
                if (!shadow && vb) shadow = vb->host_copy;
                uint32_t stride = st->vb[e0->slot].stride;
                uint32_t at = st->vb[e0->slot].offset + dr->vertex_lo * stride;
                uint32_t n = stride < 24 ? stride : 24;
                if (shadow && vb && at + n <= vb->desc.width) {
                    for (uint32_t b = 0; b < n; ++b) sprintf(raw + b * 3, "%02X ", shadow[at + b]);
                }
            }
            char lay[96];
            lay[0] = 0;
            uint32_t stride = 0;
            if (l && l->count) {
                stride = st->vb[l->el[0].slot].stride;
                uint32_t used = 0;
                for (uint32_t i = 0; i < l->count && used + 16 < sizeof lay; ++i)
                    used += (uint32_t)snprintf(lay + used, sizeof lay - used, "%u:%u@%u ", l->el[i].location, l->el[i].format, l->el[i].offset);
            }
            const r10_viewport *vp = st->viewports ? &st->viewport[0] : NULL;
            R10_LOG("probe draw vs %016llx fbo %u status %04X tex %u depth %u scissor %u cull %u vbid %u disc %u pos %g %g %g srv %ux%u n %u idx %u first %u stride %u vp %d %d %u %u lay %s vert %s",
                    (unsigned long long)vs->hash, bound_fbo, fst, tg ? tg->id : 0,
                    ds ? ds->d.depth.depth_enable : 1, rs ? rs->d.raster.scissor : 0, rs ? rs->d.raster.cull : 3,
                    vbid, disc, xyz[0], xyz[1], xyz[2], tw, th,
                    dr->count, dr->indexed, dr->first, stride,
                    vp ? vp->x : -1, vp ? vp->y : -1, vp ? vp->w : 0, vp ? vp->h : 0,
                    lay, raw);
            ++probe;
        }
    }
    probe_draw = dp_every() > 0;
    if (probe_draw) dp_begin(st, dr);
    validate_draw_state(d, dr);
    if (half) hp_redirect(d);
    GLenum mode = gl_mode(st->topology);
    if (!uf_target(st)) lc_bound(d);
    const int dropped = ab.n && !(light == LD_NORMAL && ld.quad_now) && drop_draw(st, ps, ld.t);
    const int ammo = light == LD_NORMAL && !ld.quad_now && !half ? im_wants(d) : 0;
    if (dr->indexed) {
        r10_resource *ib = st->ib;
        if (!ib) return;
        gl_res *g = res_be(ib);
        int wide = st->ib_format == 42;
        uint32_t isize = wide ? 4 : 2;
        uintptr_t offset = st->ib_offset + (uintptr_t)dr->first * isize;
        if (caps.minor < 2 && dr->base_vertex < 0) {
            const uint8_t *src = r10_buffer_shadow(ib);
            if (!src) src = ib->host_copy;
            if (!src || offset > ib->desc.width || dr->count > (ib->desc.width - offset) / isize) return;
            uint32_t bytes = dr->count * isize;
            uint32_t at = ring_alloc(bytes, 4);
            if (at == UINT32_MAX) return;
            uint8_t *rebased = malloc(bytes);
            if (!rebased) return;
            for (uint32_t k = 0; k < bytes; k += isize) {
                uint32_t index = 0;
                memcpy(&index, src + offset + k, isize);
                if (index != (wide ? UINT32_MAX : UINT16_MAX)) index += dr->base_vertex;
                memcpy(rebased + k, &index, isize);
            }
            ring_write(at, rebased, bytes);
            free(rebased);
            gles_bind_element_buffer(ring_buffer);
            offset = at;
        } else if (g->id && !ib->discards) gles_bind_element_buffer(g->id);
        else {
            GLuint buf = tiny_stream ? tiny_upload(ib, R10_VB_SLOTS, st->ib_offset + (uint64_t)dr->first * isize,
                                                   (uint64_t)dr->count * isize) : 0;
            if (buf) { gles_bind_element_buffer(buf); offset = 0; }
            else {
                uint32_t at = stream_buffer(ib, (uint32_t)offset, (uint32_t)offset + dr->count * isize, 0);
                if (at == UINT32_MAX) return;
                gles_bind_element_buffer(ring_buffer);
                offset += at;
            }
        }
        if (vb_range && vb_rebase != dr->base_vertex)
            gles_set_base_vertex(prog, vb_rebase);
        ++fdg.issued;
        if (dropped) goto drawn;
        if(gpustats_on()) gs_draw(st, dr, half ? hp.fbo : bound_fbo, draw_dsv(st), st->rtv[0] ? res_be(st->rtv[0]->res)->internal : 0);
        if (caps.minor < 2) {
            es3_elements e = { mode, wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, (GLsizei)dr->count, (GLsizei)dr->instances, offset };
            glq_run_async(es3_draw_elements, &e, sizeof e);
        } else if (light == LD_NORMAL && ld.quad_now) {
            ld_draw_cmd c = { 0, mode, (GLsizei)dr->count, wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, offset,
                              (GLsizei)dr->instances, vb_range ? vb_rebase : dr->base_vertex };
            ld.quad = glq_hold_cmd(ld_run_draw, &c, sizeof c, "light quad");
        } else
        glDrawElementsInstancedBaseVertex(mode, (GLsizei)dr->count, wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, (const void *)offset,
                                          (GLsizei)dr->instances, vb_range ? vb_rebase : dr->base_vertex);
        if (ammo) im_note(d, ammo, dr, mode, 0, wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, offset, vb_range ? vb_rebase : dr->base_vertex);
    } else {
        if (vb_range && vb_rebase != dr->base_vertex)
            gles_set_base_vertex(prog, vb_rebase);
        ++fdg.issued;
        if (dropped) goto drawn;
        if(gpustats_on()) gs_draw(st, dr, half ? hp.fbo : bound_fbo, draw_dsv(st), st->rtv[0] ? res_be(st->rtv[0]->res)->internal : 0);
        glDrawArraysInstanced(mode, vb_range ? 0 : (GLint)dr->first, (GLsizei)dr->count, (GLsizei)dr->instances);
        if (ammo) im_note(d, ammo, dr, mode, vb_range ? 0 : (GLint)dr->first, 0, 0, vb_range ? vb_rebase : dr->base_vertex);
    }
drawn:
    if (probe_draw) dp_end();
    gles_check("draw", st->rtv[0] ? st->rtv[0]->res : NULL);
    st->dirty = 0;
    if (d->tracing) {
        glq_batch_end(); /* Trace output can perform file I/O; do not hold the queue lock. */
        trace_dump_target(d);
    }
}

static void gles_draw(r10_device *d, const r10_draw *dr)
{
    drop_stat(d, dr);
    if (im_is_ice(d->st.ps.shader) && !im_begin(d)) return;
    const int full = uf_draw(d);
    ly_draw(d, dr);
    if (!full && lc_draw(d, dr)) { im.now = 0; return; }
    glq_batch_begin();
    gles_draw_body(d, dr);
    glq_batch_end();
    im.now = 0;
}

/* ------------------------------------------------------------------ clears */
static void clear_prepare(void)
{
    glDisable(GL_SCISSOR_TEST);
    applied.valid = 0;
}

static void gles_clear_rtv(r10_device *d, r10_view *v, const float color[4])
{
    hp_flush(d);
    gl_current();
    uf_clear(d, v);
    lc_clear(d, v, color);
    if (ld_flags()) {
        ld_break(d, LD_R_CLEAR);
        res_be(v->res)->ld_alpha = 0;
        if (v->res == ld.t && !v->fmt->is_int && !color[0] && !color[1] && !color[2] && !color[3] && !(ld_flags() & 4) && ld_open(d, v)) return;
        if (v->res == ld.t) ld.stale = 0;
    }
    lh_clear_rtv(v, color);
    if (lc_clear_later(v, color)) return;
    gles_clear_rtv_now(d, v, color);
}

static void gles_clear_rtv_now(r10_device *d, r10_view *v, const float color[4])
{
    GLuint fbo = view_fbo(&v, 1, NULL);
    ts_begin(fbo, &v, 1, NULL, 1);
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    bound_fbo = 0xFFFFFFFFu;
    clear_prepare();
    gles_color_mask(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (gpu_opts() & 1) {
        const GLenum attachment = GL_COLOR_ATTACHMENT0;
        glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 1, &attachment);
    }
    gs_other(0xC1, v->res->desc.width >> v->first_mip, v->res->desc.height >> v->first_mip, ((gl_view *)v->be)->tex, 0);
    float c[4] = { color[0], color[1], color[2], color[3] };
    if (ab.n && v->res->desc.width >> v->first_mip >= DROP_FULL && (drop_bits() & DROP_CLEARS)) ;
    else if (v->fmt->is_int) {
        GLuint u[4] = { (GLuint)color[0], (GLuint)color[1], (GLuint)color[2], (GLuint)color[3] };
        glClearBufferuiv(GL_COLOR, 0, u);
    } else glClearBufferfv(GL_COLOR, 0, c);
    gs_end();
    gles_check("clear", v->res);
    d->st.dirty |= R10_DIRTY_TARGETS | R10_DIRTY_SCISSOR | R10_DIRTY_VIEWPORT;
}

/* Mali r26p0's stencil-only packed D24S8 clear resets depth to 1, even
 * without invalidation. Rasterize the stencil replacement with depth disabled:
 * this preserves scene depth for the following EQUAL light/albedo passes. */
static int clear_stencil_preserving_depth(r10_view *v,uint8_t stencil)
{
    static GLuint program;
    if(!program)program=link(present_vs,null_fragment,"stencil-only clear");
    if(!program)return 0;
    GLboolean clip=caps.clip_distance?clip_enabled():0;
    if(caps.clip_distance)glDisable(GL_CLIP_DISTANCE0_EXT);
    glDisable(GL_CULL_FACE);glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);glDisable(GL_SAMPLE_COVERAGE);if (caps.minor) glDisable(GL_SAMPLE_MASK);glDisable(GL_RASTERIZER_DISCARD);
    glEnable(GL_STENCIL_TEST);glStencilMask(255);glStencilFunc(GL_ALWAYS,stencil,255);glStencilOp(GL_REPLACE,GL_REPLACE,GL_REPLACE);
    uint32_t w=v->res->desc.width>>v->first_mip,h=v->res->desc.height>>v->first_mip;
    if(gpustats_on()){gs_key k={0};k.w=w?w:1;k.h=h?h:1;k.depth=2;k.stencil=1;k.write=1;gs_end();gs_start(k,bound_fbo);++gs_current.draws;++gs_draws;++gs_quads;++gs_stencil;}
    if(ts_enabled() && ts_active>=0) ++ts_frames[ts_slot][ts_active].draws;
    glViewport(0,0,w?w:1,h?h:1);glBindVertexArray(vao);gles_use_program(program);glDrawArrays(GL_TRIANGLES,0,3);
    gs_end();
    if(clip)glEnable(GL_CLIP_DISTANCE0_EXT);
    return 1;
}

/* Depth (and stencil) set by a full-screen triangle, not by a driver clear (CRYO_GLES_QUADCLEAR; default on Adreno).
 * Adreno 618, Android 16: when another process uses the GPU during the frame (screen recording, a system window
 * composited by the GPU), a depth buffer cleared with glClearBufferfv loses what was drawn after the clear.  All
 * depth-EQUAL light passes then fail: the whole opaque scene is black in 20-30 % of the frames.  Measured under a
 * constant screenrecord: 0 bad frames of 246 with this triangle, 43 of 164 without it; a flush after the clear, a flush
 * before the EQUAL draws, no occlusion queries or a time query over the frame do not help (gen86). */
static int quad_clear_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("CRYO_GLES_QUADCLEAR"), *gpu = (const char *)glGetString(GL_RENDERER);
        on = e ? atoi(e) != 0 : gpu && strstr(gpu, "Adreno") != NULL;
        R10_LOG("GLES: depth clear by %s", on ? "a triangle" : "the driver");
    }
    return on;
}
static int clear_depth_by_quad(r10_view *v, uint32_t flags, float depth, uint8_t stencil)
{
    static GLuint program;
    if (!program) program = link(present_vs, null_fragment, "depth clear");
    if (!program) return 0;
    GLboolean clip = caps.clip_distance ? clip_enabled() : 0;
    if (clip) glDisable(GL_CLIP_DISTANCE0_EXT);
    glDisable(GL_CULL_FACE); glEnable(GL_DEPTH_TEST); glDepthFunc(GL_ALWAYS); glDepthMask(GL_TRUE);
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE); glDisable(GL_SAMPLE_COVERAGE); if (caps.minor) glDisable(GL_SAMPLE_MASK); glDisable(GL_RASTERIZER_DISCARD);
    if ((flags & D3D10_CLEAR_STENCIL) && v->fmt->stencil) {
        glEnable(GL_STENCIL_TEST); glStencilMask(255); glStencilFunc(GL_ALWAYS, stencil, 255); glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    } else glDisable(GL_STENCIL_TEST);
    uint32_t w = v->res->desc.width >> v->first_mip, h = v->res->desc.height >> v->first_mip;
    glViewport(0, 0, w ? w : 1, h ? h : 1); glDepthRangef(depth, depth);
    glBindVertexArray(vao); gles_use_program(program); glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthRangef(0, 1);
    if (clip) glEnable(GL_CLIP_DISTANCE0_EXT);
    return 1;
}

static void gles_clear_dsv(r10_device *d, r10_view *v, uint32_t flags, float depth, uint8_t stencil)
{
    hp_flush(d);
    gl_current();
    ly_depth(d, v, flags, stencil);
    if (lh_clear_dsv(d, v, flags, depth, stencil)) return;
    GLuint fbo = view_fbo(NULL, 0, v);
    ts_begin(fbo, NULL, 0, v, ((flags & D3D10_CLEAR_DEPTH) ? 2 : 0) | ((flags & D3D10_CLEAR_STENCIL) ? 4 : 0));
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    bound_fbo = 0xFFFFFFFFu;
    clear_prepare();
    glDepthMask(GL_TRUE);
    glStencilMask(0xFF);
    if ((gpu_opts() & 1) && (flags & (D3D10_CLEAR_DEPTH | D3D10_CLEAR_STENCIL)) != D3D10_CLEAR_STENCIL) {
        GLenum attachments[2]; GLsizei count = 0;
        if (flags & D3D10_CLEAR_DEPTH) attachments[count++] = GL_DEPTH_ATTACHMENT;
        if ((flags & D3D10_CLEAR_STENCIL) && v->fmt->stencil) attachments[count++] = GL_STENCIL_ATTACHMENT;
        if (count) glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, count, attachments);
    }
    if (fdg_on() && (flags & D3D10_CLEAR_DEPTH)) { if (!fdg.clears++) fdg.clear_at = fdg.draws; fdg.clear_last = fdg.draws; }
    if (flags & D3D10_CLEAR_DEPTH) gs_other(0xC2, v->res->desc.width >> v->first_mip, v->res->desc.height >> v->first_mip, ((gl_view *)v->be)->tex, 0);
    if ((flags & D3D10_CLEAR_DEPTH) && quad_clear_on() && clear_depth_by_quad(v, flags, depth, stencil)) { }
    else if ((flags & D3D10_CLEAR_DEPTH) && (flags & D3D10_CLEAR_STENCIL) && v->fmt->stencil) glClearBufferfi(GL_DEPTH_STENCIL, 0, depth, stencil);
    else if (flags & D3D10_CLEAR_DEPTH) glClearBufferfv(GL_DEPTH, 0, &depth);
    else if ((flags & D3D10_CLEAR_STENCIL) && v->fmt->stencil) {
        if(!clear_stencil_preserving_depth(v,stencil)){glClearStencil(stencil);glClear(GL_STENCIL_BUFFER_BIT);}
    }
    gs_end();
    gles_check("clear", v->res);
    d->st.dirty |= R10_DIRTY_TARGETS | R10_DIRTY_SCISSOR | R10_DIRTY_VIEWPORT;
}

/* ------------------------------------------------------------------ queries */
typedef struct gl_query { GLuint id; GLsync fence; uint32_t flush_gen; } gl_query;
/* A Direct3D flush is needed once until new commands follow: a query ended before the last flush (or swap)
 * polls without flushing again.  Every poll flushed before, ~15 glFlush per frame of the Medical save on the
 * Adreno 735, each one able to end the tiler's render pass. */
static uint32_t flush_gen;
static int gles_query_create(r10_device *d, r10_query *q) { (void)d; q->be = calloc(1, sizeof(gl_query)); return 1; }
static void gles_query_destroy(r10_device *d, r10_query *q)
{
    (void)d;
    gl_query *g = (gl_query *)q->be;
    if (!g) return;
    gl_current();
    if (g->id) glDeleteQueries(1, &g->id);
    if (g->fence) glDeleteSync(g->fence);
    free(g);
}
static void gles_query_begin(r10_device *d, r10_query *q)
{
    hp_flush(d);
    (void)d;
    gl_query *g = (gl_query *)q->be;
    if (q->type != D3D10_QUERY_OCCLUSION && q->type != D3D10_QUERY_OCCLUSION_PREDICATE) return;
    gl_current();
    if (!g->id) glGenQueries(1, &g->id);
    glBeginQuery(GL_ANY_SAMPLES_PASSED_CONSERVATIVE, g->id);
    dp_engine_query = 1;
}
static void gles_query_end(r10_device *d, r10_query *q)
{
    hp_flush(d);
    (void)d;
    gl_query *g = (gl_query *)q->be;
    gl_current();
    if ((q->type == D3D10_QUERY_OCCLUSION || q->type == D3D10_QUERY_OCCLUSION_PREDICATE) && g->id && q->issued) {
        glEndQuery(GL_ANY_SAMPLES_PASSED_CONSERVATIVE);
        dp_engine_query = 0;
        g->flush_gen = flush_gen;
        return;
    }
    if (g->fence) glDeleteSync(g->fence);
    g->fence = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    g->flush_gen = flush_gen;
}
static int gles_query_poll_inner(r10_query *q, int flush);
/* Statistics: the poll time goes to "fence status", every flush it asks for to "submits". */
static int gles_query_poll(r10_device *d, r10_query *q, int flush)
{
    uint64_t start = r10_now_ns();
    gl_query *g = (gl_query *)q->be;
    if (flush && g->flush_gen != flush_gen) flush = 0;   /* already flushed since the query ended */
    int done = gles_query_poll_inner(q, flush);
    if (!done && flush) ++flush_gen;
    d->stats.status_us += (uint32_t)((r10_now_ns() - start) / 1000);
    if (!done && flush) ++d->stats.submits;
    return done;
}
static int gles_query_poll_inner(r10_query *q, int flush)
{
    gl_query *g = (gl_query *)q->be;
    gl_current();
    if (q->type == D3D10_QUERY_OCCLUSION || q->type == D3D10_QUERY_OCCLUSION_PREDICATE) {
        if (!g->id) { q->samples = 1; return 1; }
        GLuint ready = 0;
        glGetQueryObjectuiv(g->id, GL_QUERY_RESULT_AVAILABLE, &ready);
        if (!ready) { if (flush) glFlush(); return 0; }
        GLuint any = 0;
        glGetQueryObjectuiv(g->id, GL_QUERY_RESULT, &any);
        q->samples = any ? 1000 : 0;
        return 1;
    }
    if (q->type == D3D10_QUERY_TIMESTAMP) { q->samples = r10_now_ns(); return 1; }
    if (!g->fence) return 1;
    GLenum r = glClientWaitSync(g->fence, flush ? GL_SYNC_FLUSH_COMMANDS_BIT : 0, 0);
    return r == GL_ALREADY_SIGNALED || r == GL_CONDITION_SATISFIED;
}

static void gles_flush(r10_device *d) { (void)d; gl_current(); glFlush(); ++flush_gen; }

/* ------------------------------------------------------------------ present */
/* GPU time of a frame (GL_EXT_disjoint_timer_query): one GL_TIME_ELAPSED query from swap to swap, read
 * four frames later; reported in the statistics like the Vulkan path's.  Two GL_TIMESTAMP counters around
 * the frame gave 166-186 ms per 60 fps frame on the Adreno 735: the counter after the swap is not taken
 * where the tiler runs the frame's work. */
static GLuint gpu_timer[4];
static int gpu_timer_state[4];   /* 1 running, 2 ended */
static unsigned gpu_timer_slot;
#ifndef GL_TIME_ELAPSED_EXT
#define GL_TIME_ELAPSED_EXT 0x88BF
#endif
#ifndef GL_QUERY_RESULT_EXT
#define GL_QUERY_RESULT_EXT 0x8866
#define GL_QUERY_RESULT_AVAILABLE_EXT 0x8867
#endif
#ifndef GL_GPU_DISJOINT_EXT
#define GL_GPU_DISJOINT_EXT 0x8FBB
#endif

static void gpu_timer_frame(r10_device *d, int end)
{
    /* Timer queries would serialize the queue every present; they only feed statistics. */
    if (gpustats_on() || glq_active || !gl_query_u64) return;
    if (!gpu_timer[0]) glGenQueries(4, gpu_timer);
    unsigned s = gpu_timer_slot & 3;
    if (end) {
        if (gpu_timer_state[s] == 1) { glEndQuery(GL_TIME_ELAPSED_EXT); gpu_timer_state[s] = 2; }
        /* the oldest slot: four frames back */
        unsigned o = (gpu_timer_slot + 1) & 3;
        if (gpu_timer_state[o] == 2) {
            GLuint available = 0;
            glGetQueryObjectuiv(gpu_timer[o], GL_QUERY_RESULT_AVAILABLE_EXT, &available);
            GLint disjoint = 0;
            glGetIntegerv(GL_GPU_DISJOINT_EXT, &disjoint);
            if (available) {
                GLuint64 ns = 0;
                gl_query_u64(gpu_timer[o], GL_QUERY_RESULT_EXT, &ns);
                if (!disjoint && ns && ns < 1000000000ull) { d->stats.gpu_us += (uint32_t)(ns / 1000); ++d->stats.gpu_frames; }
                else if (ns >= 1000000000ull) {
                    /* the Adreno 618 returns such values now and then: not a frame time */
                    static unsigned logged;
                    if (logged++ < 4) R10_LOG("GLES: GPU timer sample %llu ns discarded (disjoint %d)", (unsigned long long)ns, disjoint);
                }
                gpu_timer_state[o] = 0;
            }
        }
        ++gpu_timer_slot;
    } else if (gpu_timer_state[s] == 0) {
        glBeginQuery(GL_TIME_ELAPSED_EXT, gpu_timer[s]);
        gpu_timer_state[s] = 1;
    }
}

static void gles_link_stats_tick(void)
{
    static uint64_t last;
    uint64_t now = r10_now_ns();
    if (!last) { last = now; return; }
    if (now - last < UINT64_C(1000000000)) return;
    last = now;
    uint32_t links = __atomic_exchange_n(&gles_program_links_window, 0, __ATOMIC_RELAXED);
    uint32_t hits = __atomic_exchange_n(&glbin_hits_window, 0, __ATOMIC_RELAXED);
    uint32_t misses = __atomic_exchange_n(&glbin_misses_window, 0, __ATOMIC_RELAXED);
    R10_LOG("GLES program interval links=%u binary_hits=%u binary_misses=%u retained=%u",
            links, hits, misses, glbin_cache ? r10_glbin_cache_count(glbin_cache) : 0);
}

/* The finished picture for the display once more per refresh that it stays (r10_present_count), all on the GL thread and as
 * one step of the queue: only the last swap of a frame counts there. Program, texture and viewport are still set. */
static void present_again_gl(void *count)
{
    unsigned n;
    memcpy(&n, count, sizeof n);
    while (n--) {
        (void)eglSwapBuffers(egl_display, egl_surface);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
}

static uint32_t gles_present(r10_device *d, r10_resource *bb, uint32_t interval)
{
    hp_flush(d);
    (void)interval;
    gl_current();
    ab_frame(); drop_layer = 0;
    hp_frame();
    ld_frame(d);
    lh_frame(d);
    lc_frame(d, bb);
    if (dp_every() > 0) { int every = dp_every(); glq_run_async(dp_frame_gl, &every, sizeof every); }
    static int mediump_present_logged;
    static unsigned etc_presents; static uint64_t etc_last_n;
    if(etc_stats.n && (!(etc_presents++%300) || etc_last_n!=etc_stats.n)) {
        etc_log();etc_last_n=etc_stats.n;
        R10_LOG("GLES memory: ETC2 textures %lld = %.1f MB, other textures %lld = %.1f MB, targets %lld = %.1f MB, static buffers %lld = %.1f MB, ring %u MB; kept BC blocks %.1f MB",
            live_mem[LIVE_ETC].n, live_mem[LIVE_ETC].bytes/1048576.0, live_mem[LIVE_OTHER].n, live_mem[LIVE_OTHER].bytes/1048576.0, live_mem[LIVE_TARGET].n, live_mem[LIVE_TARGET].bytes/1048576.0,
            live_mem[LIVE_BUFFER].n, live_mem[LIVE_BUFFER].bytes/1048576.0, (unsigned)((RING_SEGMENTS*RING_SEGMENT)>>20), live_mem[LIVE_BLOCKS].bytes/1048576.0);
    }
    if (gles_mediump_on() && !mediump_present_logged) { mediump_log(); mediump_present_logged = 1; }
    if (!follow_window()) return DXGI_STATUS_OCCLUDED_;
    ts_barrier(bb, NULL, TS_SAMPLE);
    gl_res *g = res_be(bb);
    EGLint w = 0, h = 0;
    eglQuerySurface(egl_display, egl_surface, EGL_WIDTH, &w);
    eglQuerySurface(egl_display, egl_surface, EGL_HEIGHT, &h);
    if (window_scale_on()) {
        static uint32_t panel_serial = 0xFFFFFFFFu; static int32_t panel_w, panel_h;
        if (!window_buf_w && w > 0 && h > 0) { panel_w = w; panel_h = h; panel_serial = egl_window_serial; }
        int32_t bw = 0, bh = 0;
        /* Another window (resume, rotation): one frame at its own size first. */
        if (panel_serial == egl_window_serial) r10_window_size(bb->desc.width, bb->desc.height, (uint32_t)panel_w, (uint32_t)panel_h, &bw, &bh);
        if (bw != window_buf_w || bh != window_buf_h) {
            window_buf_w = bw; window_buf_h = bh;
            egl_window_serial = 0xFFFFFFFFu;         /* follow_window makes the surface again */
            if (!follow_window()) {
                window_buf_w = window_buf_h = 0;
                window_scale_failed = 1;
                R10_LOG("GLES: no window buffers of %dx%d, back to the panel's size", (int)bw, (int)bh);
                return DXGI_STATUS_OCCLUDED_;
            }
            eglQuerySurface(egl_display, egl_surface, EGL_WIDTH, &w);
            eglQuerySurface(egl_display, egl_surface, EGL_HEIGHT, &h);
            R10_LOG("GLES: window buffers %dx%d for a picture of %ux%u, panel %dx%d", (int)w, (int)h, bb->desc.width, bb->desc.height, (int)panel_w, (int)panel_h);
        }
    }
    if (d->frame == 120 && menu_probe_on() && bb && bb->desc.width && bb->desc.height && g && g->id) {
        uint32_t bw = bb->desc.width, bh = bb->desc.height;
        uint8_t *px = (uint8_t *)calloc((size_t)bw * bh, 4);
        glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g->id, 0);
        GLenum status = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER);
        while (glGetError()) {}
        glReadPixels(0, 0, (GLsizei)bw, (GLsizei)bh, GL_RGBA, GL_UNSIGNED_BYTE, px);
        GLenum err = glGetError();
        uint32_t nonzero = 0, maxsum = 0, dark = 0;
        if (px && status == 0x8CD5 && !err) {
            for (uint32_t i = 0; i < bw * bh; ++i) {
                uint8_t *p = px + (size_t)i * 4;
                if (p[0] | p[1] | p[2]) {
                    ++nonzero;
                    uint32_t s = (uint32_t)p[0] + p[1] + p[2];
                    if (s > maxsum) maxsum = s;
                    if (p[0] < 200 || p[1] < 200 || p[2] < 200) ++dark;
                }
            }
        }
        uint8_t c[4] = { 0 };
        if (px) memcpy(c, px + ((size_t)(bh / 2) * bw + bw / 2) * 4, 4);
        R10_LOG("present readback %ux%u tex %u status %04X err %04X nonzero %u maxsum %u dark %u center %u %u %u %u",
                bw, bh, g->id, status, err, nonzero, maxsum, dark, c[0], c[1], c[2], c[3]);
        if (px && status == 0x8CD5 && !err) {
            char path[1200];
            int length = snprintf(path, sizeof path, "%s/menu-readback.ppm", void_data_dir());
            FILE *fp = length >= 0 && length < (int)sizeof path ? fopen(path, "wb") : NULL;
            if (fp) {
                uint32_t sw = bw / 4, sh = bh / 4;
                fprintf(fp, "P6\n%u %u\n255\n", sw, sh);
                for (uint32_t y = 0; y < sh; ++y) {
                    for (uint32_t x = 0; x < sw; ++x) {
                        uint8_t *p = px + ((size_t)(y * 4) * bw + x * 4) * 4;
                        fwrite(p, 1, 3, fp);
                    }
                }
                fclose(fp);
                R10_LOG("present readback wrote menu-readback.ppm");
            } else {
                R10_LOG("present readback ppm open failed errno %d", errno);
            }
        }
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        free(px);
    }
    if (fdg_on() && g && g->id) fdg_present(d, bb);
    ts_before_bind(0);
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    if (ts_enabled() & 1) {
        /* The existing full-surface clear proves overwrite, including bars.
         * EGL requests no depth/stencil storage for this default framebuffer. */
        const GLenum color = GL_COLOR;
        glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 1, &color);
        ++ts_inv_calls; ++ts_inv_att;
    }
    bound_fbo = 0xFFFFFFFFu;
    applied.valid = 0;
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE);
    gles_blend_on(0, 0); gles_color_mask(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, w, h);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    int32_t x, y, vw, vh;
    r10_fit(bb->desc.width, bb->desc.height, (uint32_t)w, (uint32_t)h, &x, &y, &vw, &vh);
    glViewport(x, y, vw, vh);
    const GLuint full = uf_present(d, vw, vh);
    float curve[3];
    int gamma = r10_gamma_present(curve);
    if (gamma && !gamma_attempted) {
        gamma_attempted = 1;
        GLuint fs = compile(GL_FRAGMENT_SHADER, gamma_fs_text, "gamma present fragment shader");
        gamma_program = fs ? link(present_vs, fs, "gamma present program") : 0;
        if (fs) glDeleteShader(fs);
        if (gamma_program) {
            gamma_rect_loc = glGetUniformLocation(gamma_program, "rect");
            gamma_curve_loc = glGetUniformLocation(gamma_program, "curve");
        }
    }
    gamma = gamma && gamma_program;
    gles_use_program(gamma ? gamma_program : present_program);
    glUniform4f(gamma ? gamma_rect_loc : present_rect_loc, 0, 0, 1, 1);
    if (gamma) glUniform3f(gamma_curve_loc, curve[0], curve[1], curve[2]);
    gles_bind_texture_sampler(0, GL_TEXTURE_2D, full ? full : g->id, 0, 1, 1);
    gles_active_texture(GL_TEXTURE0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    if(gpustats_on()){gs_key k={0};k.w=w;k.h=h;k.fmt=GL_RGBA8;k.mask=15;gs_start(k,0);++gs_current.draws;++gs_draws;++gs_quads;}
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (d->frame == 180) {
        uint8_t p[4] = { 0 };
        glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
        while (glGetError()) {}
        glReadPixels(w / 2, h / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
        GLenum err = glGetError();
        R10_LOG("window readback %dx%d err %04X px %u %u %u %u", (int)w, (int)h, err, p[0], p[1], p[2], p[3]);
    }
    gles_check("present draw", bb);
    ts_window((unsigned)w, (unsigned)h);
    ts_present();
    gs_present();
    gpu_timer_frame(d, 1);
    r10_pace_frame(1);
    if (r10_fps_diag_enabled() && egl_fps_timestamps_enabled) {
        if (!egl_get_next_frame_id)
            egl_get_next_frame_id = (PFNEGLGETNEXTFRAMEIDANDROIDPROC)eglGetProcAddress("eglGetNextFrameIdANDROID");
        if (!egl_get_frame_timestamps)
            egl_get_frame_timestamps = (PFNEGLGETFRAMETIMESTAMPSANDROIDPROC)eglGetProcAddress("eglGetFrameTimestampsANDROID");
    }
    EGLuint64KHR pending_frame_id = 0;
    int have_frame_id = egl_fps_timestamps_enabled && egl_get_next_frame_id && egl_get_frame_timestamps &&
        egl_get_next_frame_id(egl_display, egl_surface, &pending_frame_id);
    gl_current();
    uint64_t swap_start = r10_now_ns();
    void_machine_lend_begin();
    static unsigned swap_diagnostics;
    if (swap_diagnostics < 3) {
        glFinish();
        gles_check("present completion", bb);
    }
    uint64_t egl_swap_start = r10_now_ns();
    unsigned repeats = r10_present_count() - 1;
    if (repeats) glq_run_async(present_again_gl, &repeats, sizeof repeats);
    EGLBoolean swapped = eglSwapBuffers(egl_display, egl_surface);
    ring_stat_swap_us += (r10_now_ns() - egl_swap_start) / 1000;
    if (swapped && have_frame_id && egl_get_frame_timestamps) {
        if (fps_frame_count == FPS_FRAME_QUEUE) {
            fps_frame_head = (fps_frame_head + 1u) % FPS_FRAME_QUEUE;
            --fps_frame_count;
        }
        unsigned tail = (fps_frame_head + fps_frame_count++) % FPS_FRAME_QUEUE;
        fps_frame_ids[tail] = pending_frame_id;
        const EGLint timestamp_name = EGL_DISPLAY_PRESENT_TIME_ANDROID;
        while (fps_frame_count) {
            EGLnsecsANDROID timestamp = EGL_TIMESTAMP_PENDING_ANDROID;
            EGLuint64KHR frame_id = fps_frame_ids[fps_frame_head];
            if (egl_get_frame_timestamps(egl_display, egl_surface, frame_id, 1, &timestamp_name, &timestamp) &&
                timestamp == EGL_TIMESTAMP_PENDING_ANDROID) break;
            /* a frame that never got a time must not hold back the ones after it */
            if (timestamp > 0) r10_fps_record_actual_timestamp((uint64_t)timestamp);
            fps_frame_head = (fps_frame_head + 1u) % FPS_FRAME_QUEUE;
            --fps_frame_count;
        }
    }
    if (swap_diagnostics < 3) {
        ++swap_diagnostics;
        EGLint behavior = 0;
        eglQuerySurface(egl_display, egl_surface, EGL_SWAP_BEHAVIOR, &behavior);
        R10_LOG("GLESDBG swap ok=%d context=%d surface=%d size=%dx%d behavior=%04X", swapped,
                eglGetCurrentContext() == egl_context, eglGetCurrentSurface(EGL_DRAW) == egl_surface, w, h, behavior);
    }
    if (swapped) r10_renderer_presented();   /* the launcher's first presented frame (r10_failure.c) */
    void_machine_lend_end();
    d->stats.wait_us += (uint32_t)((r10_now_ns() - swap_start) / 1000);
    if (!swapped) {
        EGLint e = eglGetError();
        R10_LOG("GLES: eglSwapBuffers failed %04X", e);
        /* The launcher's renderer failure policy (r10_failure.c): a lost context ends the start. */
        if (e == EGL_CONTEXT_LOST) r10_renderer_failed(1, "eglSwapBuffers: EGL_CONTEXT_LOST");
        egl_window_serial = 0xFFFFFFFFu;
    }
    ring_next_segment();
    ++flush_gen;   /* the swap flushed the frame */
    gpu_timer_frame(d, 0);
    GLenum e = gles_diag_on() ? glGetError() : GL_NO_ERROR;
    if (e) {
        static unsigned logged;
        if (logged++ < 32) R10_LOG("GLES: error %04X during frame %llu", e, (unsigned long long)d->frame);
    }
    ++d->effect_binding_epoch;
    d->st.dirty = R10_DIRTY_ALL;
    gles_link_stats_tick();
    return 0;
}

static uint8_t *gles_read_rgba(r10_device *d, r10_resource *r, uint32_t sub, uint32_t *w, uint32_t *h)
{
    lc_sync(d, r);
    gl_current();
    uint32_t dd;
    r10_subresource_size(r, sub, w, h, &dd);
    uint8_t *out = (uint8_t *)malloc((size_t)*w * *h * 4);
    if (!read_texture(r, sub, out, *w * 4)) { free(out); return NULL; }
    return out;
}

static void gles_layout_destroy(r10_device *d, r10_layout *l)
{
    (void)d;
    if (shadow_fmt_layout == l) shadow_fmt_valid = 0;
}
static void gles_state_destroy(r10_device *d, r10_state_object *s)
{
    (void)d;
    if (applied.blend == s) applied.blend = NULL, applied.valid = 0;
    if (applied.depth == s) applied.depth = NULL, applied.valid = 0;
    if (applied.raster == s) applied.raster = NULL, applied.valid = 0;
}

/* ------------------------------------------------------------------ AMD FSR1 */
/* The render scale draws the scene's tonemap into the top-left sw x sh of the back buffer; EASU upscales it
 * into a texture of the back buffer's size, RCAS sharpens that back into the back buffer before the HUD. */
static GLuint fsr_easu_program, fsr_rcas_program, fsr_fbo, fsr_temp;
static GLint fsr_easu_con[4], fsr_rcas_con;
static uint32_t fsr_w, fsr_h;
static int fsr_failed;

static int fsr_prepare(void)
{
    if (fsr_easu_program) return 1;
    if (fsr_failed || !caps.minor) return 0;
    GLuint easu = compile(GL_FRAGMENT_SHADER, r10_fsr_easu_es, "FSR1 EASU");
    GLuint rcas = compile(GL_FRAGMENT_SHADER, r10_fsr_rcas_es, "FSR1 RCAS");
    GLuint pe = easu ? link(present_vs, easu, "FSR1 EASU program") : 0;
    GLuint pr = rcas ? link(present_vs, rcas, "FSR1 RCAS program") : 0;
    if (easu) glDeleteShader(easu);
    if (rcas) glDeleteShader(rcas);
    if (!pe || !pr) {
        if (pe) gl_delete_program(pe);
        if (pr) gl_delete_program(pr);
        fsr_failed = 1;
        R10_LOG("GLES: FSR1 unavailable; the render scale stretches the scene bilinearly");
        return 0;
    }
    static const char *names[4] = { "con0", "con1", "con2", "con3" };
    for (int i = 0; i < 4; ++i) fsr_easu_con[i] = glGetUniformLocation(pe, names[i]);
    fsr_rcas_con = glGetUniformLocation(pr, "con0");
    gles_use_program(pe); glUniform1i(glGetUniformLocation(pe, "src"), 0);
    gles_use_program(pr); glUniform1i(glGetUniformLocation(pr, "src"), 0);
    glGenFramebuffers(1, &fsr_fbo);
    fsr_easu_program = pe;
    fsr_rcas_program = pr;
    R10_LOG("GLES: FSR1 EASU/RCAS ready");
    return 1;
}

static int gles_upscale(r10_device *d, r10_resource *bb, uint32_t sw, uint32_t sh, float sharpness)
{
    hp_flush(d);
    lc_sync(d, bb);
    gl_current();
    ld_break(d, 1);
    if (!fsr_prepare()) return 0;
    if (!bb) return 1;
    gl_res *g = res_be(bb);
    if (!g || !g->id) return 0;
    if (ts_enabled()) { ts_barrier(bb, NULL, TS_SAMPLE); ts_mismatch(); }
    uint32_t w = bb->desc.width, h = bb->desc.height;
    if (fsr_w != w || fsr_h != h) {
        if (fsr_temp) { gles_invalidate_textures(); glDeleteTextures(1, &fsr_temp); }
        glGenTextures(1, &fsr_temp);
        glBindTexture(GL_TEXTURE_2D, fsr_temp);
        gles_invalidate_textures();
        glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, (GLsizei)w, (GLsizei)h);
        fsr_w = w; fsr_h = h;
    }
    uint32_t easu[16], rcas[4];
    r10_fsr_constants(easu, rcas, (float)sw, (float)sh, (float)w, (float)h, (float)w, (float)h, sharpness);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE);
    gles_blend_on(0, 0); gles_color_mask(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, (GLsizei)w, (GLsizei)h);
    gles_bind_texture_sampler(0, GL_TEXTURE_2D, 0, 0, 0, 1);
    /* EASU: back buffer region -> temporary texture */
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fsr_fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, fsr_temp, 0);
    gles_bind_texture_sampler(0, GL_TEXTURE_2D, g->id, 0, 1, 0);
    gles_active_texture(GL_TEXTURE0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    gles_use_program(fsr_easu_program);
    for (int i = 0; i < 4; ++i) glUniform4uiv(fsr_easu_con[i], 1, easu + 4 * i);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    /* RCAS: temporary texture -> back buffer */
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g->id, 0);
    gles_bind_texture_sampler(0, GL_TEXTURE_2D, fsr_temp, 0, 1, 0);
    gles_use_program(fsr_rcas_program);
    glUniform4uiv(fsr_rcas_con, 1, rcas);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    bound_fbo = 0xFFFFFFFFu;
    applied.valid = 0;
    ++d->effect_binding_epoch;
    d->st.dirty = R10_DIRTY_ALL;
    return 1;
}



/* Depth is sampled only while detached from the diagnostic draw FBO. Preserve every
 * changed binding/enable so diagnostics cannot alter the next game operation. */
static float *fd_depth_read(r10_view *v,uint32_t *w,uint32_t *h,unsigned *error)
{
    ts_barrier(v->res, NULL, TS_READ);
    static GLuint prog,tex,fbo,depth_sampler;static GLint size_loc;
    if(!prog){
        const char *vs="#version 320 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.0-1.0,0,1);}";
        const char *ps="#version 320 es\nprecision highp float;precision highp int;layout(binding=0) uniform highp sampler2D z;uniform ivec2 extent;layout(location=0) out vec4 o;void main(){ivec2 p=ivec2(gl_FragCoord.xy*vec2(extent)/vec2(192,88));float d=texelFetch(z,p,0).r;o=vec4(d,d,d,1);}";
        GLuint vert=compile(GL_VERTEX_SHADER,vs,"frame depth VS"),frag=compile(GL_FRAGMENT_SHADER,ps,"frame depth PS");prog=link(vert,frag,"frame depth readback");glDeleteShader(vert);glDeleteShader(frag);size_loc=glGetUniformLocation(prog,"extent");
    }
    if(!prog){*error=0xfffffffdu;return NULL;}
    GLint draw,read,program,vp[4],active,binding,sampler;GLboolean mask[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_CURRENT_PROGRAM,&program);glGetIntegerv(GL_VIEWPORT,vp);glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    glActiveTexture(GL_TEXTURE0);glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);glGetIntegerv(GL_SAMPLER_BINDING,&sampler);glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    GLenum enables[]={GL_DEPTH_TEST,GL_STENCIL_TEST,GL_SCISSOR_TEST,GL_CULL_FACE,GL_SAMPLE_ALPHA_TO_COVERAGE,GL_SAMPLE_COVERAGE,GL_SAMPLE_MASK,GL_RASTERIZER_DISCARD};GLboolean enabled[8];
    for(int i=0;i<8;++i){if (!caps.minor && enables[i] == GL_SAMPLE_MASK) { enabled[i] = 0; continue; } enabled[i]=glIsEnabled(enables[i]);glDisable(enables[i]);}
    GLboolean blend=glIsEnabled(GL_BLEND),clip=caps.clip_distance?glIsEnabled(GL_CLIP_DISTANCE0_EXT):0;
    gles_blend_on(0, 0);if(caps.clip_distance)glDisable(GL_CLIP_DISTANCE0_EXT);gles_color_mask(0,1,1,1,1);
    if(!depth_sampler){glGenSamplers(1,&depth_sampler);glSamplerParameteri(depth_sampler,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glSamplerParameteri(depth_sampler,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glSamplerParameteri(depth_sampler,GL_TEXTURE_COMPARE_MODE,GL_NONE);}
    if(!tex){glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);glTexStorage2D(GL_TEXTURE_2D,1,GL_RGBA32F,192,88);glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fbo);glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,tex,0);}
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fbo);glViewport(0,0,192,88);glUseProgram(prog);
    static int calibrated;
    if(!calibrated){
        calibrated=1;GLuint known,kf;GLboolean dm;GLint sm,back;glGetBooleanv(GL_DEPTH_WRITEMASK,&dm);glGetIntegerv(GL_STENCIL_WRITEMASK,&sm);glGetIntegerv(GL_STENCIL_BACK_WRITEMASK,&back);
        glGenTextures(1,&known);glBindTexture(GL_TEXTURE_2D,known);glTexStorage2D(GL_TEXTURE_2D,1,GL_DEPTH24_STENCIL8,2,2);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAX_LEVEL,0);
        glGenFramebuffers(1,&kf);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,kf);glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_DEPTH_STENCIL_ATTACHMENT,GL_TEXTURE_2D,known,0);GLenum none=GL_NONE;glDrawBuffers(1,&none);glDepthMask(1);glStencilMask(255);glClearBufferfi(GL_DEPTH_STENCIL,0,1.0f,0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fbo);glUniform2i(size_loc,2,2);glBindSampler(0,depth_sampler);glDrawArrays(GL_TRIANGLES,0,3);glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);float test[4]={-1,-1,-1,-1};glReadPixels(0,0,1,1,GL_RGBA,GL_FLOAT,test);GLenum e=glGetError();
        R10_LOG("FRAMEDUMP depth calibration expected=1 actual=%g,%g,%g,%g error=%04x",test[0],test[1],test[2],test[3],e);
        glDepthMask(dm);glStencilMaskSeparate(GL_FRONT,sm);glStencilMaskSeparate(GL_BACK,back);glDeleteFramebuffers(1,&kf);glDeleteTextures(1,&known);
        if(e||fabsf(test[0]-1)>0.0001f)calibrated=-1;
    }
    glUniform2i(size_loc,*w,*h);glBindTexture(GL_TEXTURE_2D,res_be(v->res)->id);glBindSampler(0,depth_sampler);glDrawArrays(GL_TRIANGLES,0,3);
    float *out=malloc(192*88*16);glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);if(out)glReadPixels(0,0,192,88,GL_RGBA,GL_FLOAT,out);*error=glGetError();
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,draw);glBindFramebuffer(GL_READ_FRAMEBUFFER,read);glUseProgram(program);glViewport(vp[0],vp[1],vp[2],vp[3]);glBindTexture(GL_TEXTURE_2D,binding);glBindSampler(0,sampler);glActiveTexture(active);gles_color_mask(0,mask[0],mask[1],mask[2],mask[3]);
    gles_shadow_reset();
    for(int i=0;i<8;++i)if(enabled[i])glEnable(enables[i]);if(blend)gles_blend_on(0, 1);if(clip)glEnable(GL_CLIP_DISTANCE0_EXT);
    *w=192;*h=88;if(calibrated<0)*error=0xfffffffcu;if(*error){free(out);return NULL;}return out;
}
/* One-frame readback uses its own FBO and restores the read binding. */
static float *fd_read(r10_device *d,r10_view *v,uint32_t *w,uint32_t *h,unsigned *error)
{
    ts_barrier(v->res, NULL, TS_READ);
    (void)d; gl_res *g=res_be(v->res);
    *w=v->res->desc.width>>v->first_mip;*h=v->res->desc.height>>v->first_mip;
    if(!*w)*w=1;if(!*h)*h=1;
    if(g&&g->id&&v->fmt->kind==R10_FMT_DEPTH&&g->target==GL_TEXTURE_2D)return fd_depth_read(v,w,h,error);
    if(!g||!g->id||v->fmt->kind==R10_FMT_DEPTH||g->compressed){*error=0xffffffffu;return NULL;}
    GLint saved,pack,row;glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&saved);glGetIntegerv(GL_PACK_ALIGNMENT,&pack);glGetIntegerv(GL_PACK_ROW_LENGTH,&row);
    GLuint fbo;glGenFramebuffers(1,&fbo);glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo);
    if(g->target==GL_TEXTURE_2D||g->target==GL_TEXTURE_CUBE_MAP)
        glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,g->target==GL_TEXTURE_CUBE_MAP?GL_TEXTURE_CUBE_MAP_POSITIVE_X+v->first_layer:GL_TEXTURE_2D,g->id,v->first_mip);
    else glFramebufferTextureLayer(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,g->id,v->first_mip,v->first_layer);
    glReadBuffer(GL_COLOR_ATTACHMENT0);glPixelStorei(GL_PACK_ALIGNMENT,1);glPixelStorei(GL_PACK_ROW_LENGTH,0);
    size_t n=(size_t)*w * *h*4;float *p=malloc(n*sizeof(float));
    int floating=g->type==GL_FLOAT||g->type==GL_HALF_FLOAT||g->internal==GL_R11F_G11F_B10F;
    uint8_t *b=floating?NULL:malloc(n);
    *error=glCheckFramebufferStatus(GL_READ_FRAMEBUFFER);
    if(*error==GL_FRAMEBUFFER_COMPLETE&&p&&(floating||b)){
        glReadPixels(0,0,*w,*h,GL_RGBA,floating?GL_FLOAT:GL_UNSIGNED_BYTE,floating?(void*)p:(void*)b);*error=glGetError();
        if(!floating&&!*error)for(size_t i=0;i<n;++i)p[i]=b[i]/255.0f;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER,saved);glDeleteFramebuffers(1,&fbo);glPixelStorei(GL_PACK_ALIGNMENT,pack);glPixelStorei(GL_PACK_ROW_LENGTH,row);free(b);
    if(*error){free(p);return NULL;}return p;
}
static void fd_actual(FILE *f)
{
    GLint vp[4],sc[4],fbo,program;GLfloat range[2];glGetIntegerv(GL_VIEWPORT,vp);glGetIntegerv(GL_SCISSOR_BOX,sc);glGetFloatv(GL_DEPTH_RANGE,range);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&fbo);glGetIntegerv(GL_CURRENT_PROGRAM,&program);
    fprintf(f,"{\"viewport\":[%d,%d,%d,%d],\"scissor\":[%d,%d,%d,%d],\"depth_range\":[%.9g,%.9g],\"fbo\":%d,\"program\":%d,\"discard\":%u,\"coverage\":%u}",vp[0],vp[1],vp[2],vp[3],sc[0],sc[1],sc[2],sc[3],range[0],range[1],fbo,program,glIsEnabled(GL_RASTERIZER_DISCARD),glIsEnabled(GL_SAMPLE_COVERAGE));
}
static const uint8_t *fd_cb(r10_resource *r) { gl_res *b=res_be(r);return b&&b->data?b->data:r10_buffer_shadow(r); }
#define FD_BACKEND "gles"
#define FD_CALL(name) gles_##name
#include "r10_framedump.h"

r10_backend r10_gles_backend = {
    "OpenGL ES", gles_init, gles_shutdown, 0,
    gles_resource_create, gles_resource_destroy, gles_resource_update, gles_resource_read, fd_copy, fd_resolve,
    fd_generate_mips, gles_view_create, gles_view_destroy, gles_sampler_create, gles_sampler_destroy, gles_shader_create,
    gles_shader_destroy, gles_layout_destroy, gles_state_destroy, fd_clear_rtv, fd_clear_dsv, fd_draw,
    gles_query_create, gles_query_destroy, gles_query_begin, gles_query_end, gles_query_poll, gles_flush, fd_present,
    gles_read_rgba, gles_upscale,
    format_usable, 0, gles_resource_store,
};
