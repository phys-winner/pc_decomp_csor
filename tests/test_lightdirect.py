"""Direct lights (CRYO_GLES_LIGHTDIRECT, CRYO_GLES_LIGHTOPTS): runs the unchanged android/render10/r10_lightdirect.h with the renderer's own state code
(apply_fixed_state and what it calls, cut out of r10_gles.c) on the PC's OpenGL driver. A small queue stands in for r10_glq.c: while commands are held, every GL
call waits in it. Random frames: up to four pairs of accumulators, cleared to random values; lights with surfaces (depth EQUAL over a depth pass), some with a stencil
shadow volume in the middle, then the two quads; draws that do not fit, draws into an accumulator between lights, and queues that let go in the middle of a light.
The colours of the surfaces are whole 255ths, so the direct path has to give the same bytes in all accumulators as the frame without it.
usage: test_lightdirect.py [frames]   needs zig, moderngl and the shader texts (see test_fragopts.py)"""
import ctypes
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

import moderngl
import numpy as np

sys.path.insert(0, str(Path(__file__).parent))
import test_fragopts as F

ROOT = F.ROOT
SOURCE = (ROOT / "android/render10/r10_gles.c").read_text(encoding="utf-8").replace("\r\n", "\n")
HEADER = (ROOT / "android/render10/r10_lightdirect.h").read_text(encoding="utf-8").replace("\r\n", "\n")
SYSROOT = Path(os.environ.get("CRYO_CLANG_BIN", Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin")).parent / "sysroot/usr/include"
W, H, PAIRS = 160, 90, 4
FLOATS = {"glBlendColor": 4, "glPolygonOffset": 2, "glUniform3f": 3, "glProgramUniform3f": 3}


def cut(start, end="\n}\n"):
    at = SOURCE.index(start)
    return SOURCE[at:SOURCE.index(end, at) + len(end)]


STUB = r"""
#include <stdio.h>
#define PAIRS %(pairs)d
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define GL_GLES_PROTOTYPES 1
#include <GLES3/gl32.h>
#define GL_DEPTH_CLAMP_EXT 0x864F
#include "r10.h"
#undef R10_LOG
static char log_text[1 << 16]; static size_t log_used;
#define R10_LOG(...) (log_used += log_used < sizeof log_text - 600 ? (size_t)snprintf(log_text + log_used, 500, __VA_ARGS__) + 1 : 0, log_used && (log_text[log_used - 1] = '\n'))
/* ---- the queue: all GL calls of the renderer go through it, like r10_glq_gen.h */
typedef struct { void (*fn)(void *); uint32_t size, pad; } cmd;
static char arena[1 << 22]; static size_t arena_used; static int held, running, let_go;
static void run_all(void)
{
    char *p = arena, *end = arena + arena_used;
    held = 0; running = 1;
    while (p < end) { cmd *c = (cmd *)p; c->fn(p + sizeof *c); p += sizeof *c + c->size; }
    running = 0; arena_used = 0;
}
static void *rec(void (*fn)(void *), const void *arg, uint32_t size)
{
    if (!held) { int was = running; running = 1; fn((void *)arg); running = was; return NULL; }
    cmd c = { fn, (size + 15) & ~15u, 0 };
    char *at = arena + arena_used;
    memcpy(at, &c, sizeof c); memcpy(at + sizeof c, arg, size);
    arena_used += sizeof c + c.size;
    if (let_go && !--let_go) { run_all(); return NULL; }
    return at + sizeof c;
}
static int glq_hold_begin(void) { if (held || running) return 0; held = 1; arena_used = 0; return 1; }
static int glq_hold_active(void) { return held; }
static void *glq_hold_cmd(void (*fn)(void *), const void *arg, uint32_t size, const char *name) { (void)name; return rec(fn, arg, size); }
static int glq_hold_end(void (*patch)(void *), void *arg) { if (!held) return 0; if (patch) patch(arg); run_all(); return 1; }
static unsigned passes; static void count_pass(void);
typedef struct { void *fn; uint64_t a[8]; } icall;
static void run_i(void *p) { icall *c = p; ((void (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t))c->fn)(c->a[0], c->a[1], c->a[2], c->a[3], c->a[4], c->a[5], c->a[6], c->a[7]); }
#define Q(fn, ...) do { icall c_ = { (void *)fn, { __VA_ARGS__ } }; rec(run_i, &c_, sizeof c_); } while (0)
%(pointers)s
/* ---- what stands around the header in r10_gles.c */
typedef struct gl_res { GLuint id; uint8_t *data; int ld_alpha; } gl_res;
typedef struct gl_view { GLuint tex; } gl_view;
typedef struct gl_shader { GLuint id, ld_id; int ld_k; } gl_shader;
#define res_be(r) ((gl_res *)(r)->be)
static struct { int max_draw_buffers, depth_clamp; } caps = { 8, 0 };
static GLuint bound_fbo;
static int ts_enabled(void) { return 0; } static void gs_end(void) {} static int gpu_opts(void) { return 7; } static int frag_opts(void) { return 0; }
const uint8_t *r10_buffer_shadow(r10_resource *r) { return r->host_copy; }
static char *shader_text_original(const struct r10_lib_shader *lib) { return strdup((const char *)lib); }
static char *frag_text(char *text, uint64_t hash, int opts) { return text; }
static unsigned failed; static char *last_text;
static GLuint compile(GLenum kind, const char *text, const char *what)
{
    GLuint s = p_glCreateShader(kind); GLint ok = 0;
    free(last_text); last_text = strdup(text);
    p_glShaderSource(s, 1, &text, NULL); p_glCompileShader(s); p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char m[400] = ""; p_glGetShaderInfoLog(s, 400, NULL, m); R10_LOG("%%s: %%s", what, m); ++failed; return 0; }
    return s;
}
static struct { GLuint tex[9], fbo; } known[512]; static int n;
static GLuint view_fbo(r10_view **rtv, uint32_t count, r10_view *dsv)
{
    GLuint t[9] = { 0 };
    for (uint32_t i = 0; i < count; ++i) t[i] = rtv[i] ? ((gl_view *)rtv[i]->be)->tex : 0;
    t[8] = dsv ? ((gl_view *)dsv->be)->tex : 0;
    for (int i = 0; i < n; ++i) if (!memcmp(known[i].tex, t, sizeof t)) return known[i].fbo;
    GLuint f; GLenum bufs[8]; GLint was;
    for (int i = 0; i < 8; ++i) bufs[i] = t[i] ? GL_COLOR_ATTACHMENT0 + i : GL_NONE;
    p_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &was);
    p_glGenFramebuffers(1, &f); p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, f);
    for (int i = 0; i < 8; ++i) if (t[i]) p_glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, t[i], 0);
    if (t[8]) p_glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, t[8], 0);
    p_glDrawBuffers(count ? (GLsizei)count : 1, bufs);
    if (p_glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { R10_LOG("framebuffer"); ++failed; }
    p_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, was);
    memcpy(known[n].tex, t, sizeof t);
    return known[n++].fbo = f;
}
%(real)s
#include "r10_lightdirect.h"

/* ---- a small renderer: gles_draw_body() and gles_clear_rtv() as far as the lights need them */
enum { T, A0, A1, LAST = 2 * PAIRS, NTEX, DEPTH = NTEX };     /* A0, A1, B0, B1, ... */
static void count_pass(void) { static GLint last; GLint now; p_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &now); passes += now != last; last = now; }
static r10_device dev; static r10_resource res[NTEX + 1]; static gl_res be[NTEX + 1]; static r10_view view[NTEX + 1]; static gl_view gv[NTEX + 1];
static r10_shader vs_box, vs_quad, ps[7]; static gl_shader gs[7]; static GLuint vs_id[2], ubo, vao; static uint32_t ubo_at;
static struct { GLuint vs, fs, id; } progs[64]; static int nprogs;
static r10_layout layout; static r10_resource vb, cb; static gl_res cb_be, vb_be; static float regs[16 * 4], verts[24];
static r10_state_object b_off, b_one_zero, b_add, b_mix, b_none, z_write, z_equal, z_stencil, z_volume, z_off, r_any;
static unsigned rng; static unsigned rnd(unsigned n) { rng = rng * 1664525u + 1013904223u; return (unsigned)(((uint64_t)rng * n) >> 32); }
static float frnd(void) { return (float)rnd(1 << 20) / (float)(1 << 20); }
static GLuint program(GLuint vs, GLuint fs)
{
    for (int i = 0; i < nprogs; ++i) if (progs[i].vs == vs && progs[i].fs == fs) return progs[i].id;
    GLuint p = p_glCreateProgram(); GLint ok = 0;
    p_glAttachShader(p, vs); p_glAttachShader(p, fs); p_glLinkProgram(p); p_glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) { char m[400] = ""; p_glGetProgramInfoLog(p, 400, NULL, m); R10_LOG("link: %%s", m); ++failed; }
    progs[nprogs].vs = vs; progs[nprogs].fs = fs;
    return progs[nprogs++].id = p;
}
typedef struct { GLuint program, texture; uint32_t at; int quad, count; } draw_cmd;
static void run_draw(void *p)
{
    const draw_cmd *c = p;
    if (!c->quad) count_pass();
    p_glUseProgram(c->program); p_glBindVertexArray(vao); p_glViewport(0, 0, res[T].desc.width, res[T].desc.height);
    p_glActiveTexture(GL_TEXTURE0); p_glBindTexture(GL_TEXTURE_2D, c->texture);
    p_glBindBufferRange(GL_UNIFORM_BUFFER, 0, ubo, c->at, sizeof regs);
    if (!c->quad) p_glDrawArrays(GL_TRIANGLES, 0, 6);
}
static void draw(r10_shader *vs, r10_shader *fs)
{
    r10_state *st = &dev.st; r10_draw dr = { 1, 6, 1, 0, 0, 0, 0, 4 };
    st->vs.shader = vs; st->ps.shader = fs;
    /* constants and vertices of this draw: written once, never changed later */
    uint32_t at = ubo_at; ubo_at += (sizeof regs + 255) & ~255u;
    p_glBindBuffer(GL_UNIFORM_BUFFER, ubo); p_glBufferSubData(GL_UNIFORM_BUFFER, at, sizeof regs, regs);
    int quad = vs == &vs_quad;
    const int light = ld_flags() ? ld_draw(&dev, &dr, fs, 0) : LD_NORMAL;
    if (light == LD_DROP) return;
    GLuint id = program(vs_id[quad], light == LD_DIRECT ? ld_fragment(fs) : ((gl_shader *)fs->be)->id);
    if (light == LD_DIRECT) st->dirty &= ~(uint32_t)R10_DIRTY_SCISSOR;
    else if (ld.quad_now && ld_bind_quad(st)) applied.valid = 0;
    else if ((st->dirty & R10_DIRTY_TARGETS) || bound_fbo == 0xFFFFFFFFu) {
        GLuint f = view_fbo(st->rtv, st->rtv_count, st->dsv);
        if (f != bound_fbo) { glBindFramebuffer(GL_DRAW_FRAMEBUFFER, f); bound_fbo = f; }
        applied.valid = 0;
    }
    if (light == LD_DIRECT) {
%(direct_state)s
    } else apply_fixed_state(&dev);
    draw_cmd c = { id, st->ps.srv[0] ? ((gl_view *)st->ps.srv[0]->be)->tex : 0, at, quad, 6 };
    rec(run_draw, &c, sizeof c);
    if (quad) {
        ld_draw_cmd q = { 0, GL_TRIANGLES, 6, GL_UNSIGNED_SHORT, 0, 1, 0 };
        void *held_cmd = glq_hold_cmd(ld_run_draw, &q, sizeof q, "light quad");
        if (light == LD_NORMAL && ld.quad_now) ld.quad = held_cmd;
    }
    st->dirty = 0;
}
static void clear_color(int target, const float color[4])
{
    r10_view *v = &view[target];
    GLuint fbo = view_fbo(&v, 1, NULL);
    if (ld_flags()) {
        ld_break(&dev, LD_R_CLEAR);
        res_be(v->res)->ld_alpha = 0;
        if (v->res == ld.t && !color[0] && !color[1] && !color[2] && !color[3] && ld_open(&dev, v)) return;
        if (v->res == ld.t) ld.stale = 0;
    }
    ld_clear_cmd c = { 0, fbo };
    (void)c;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo); bound_fbo = 0xFFFFFFFFu;
    clear_prepare();
    glColorMaski(0, 1, 1, 1, 1);
    p_glClearBufferfv(GL_COLOR, 0, color);          /* nothing is held here */
    dev.st.dirty |= R10_DIRTY_TARGETS | R10_DIRTY_SCISSOR | R10_DIRTY_VIEWPORT;
}
static void targets(int color, int depth) { dev.st.rtv[0] = color >= 0 ? &view[color] : NULL; dev.st.rtv_count = color >= 0; dev.st.dsv = depth ? &view[DEPTH] : NULL; dev.st.dirty |= R10_DIRTY_TARGETS; }
static void states(r10_state_object *b, r10_state_object *z) { dev.st.blend = b; dev.st.depth = z; dev.st.raster = &r_any; dev.st.dirty |= R10_DIRTY_BLEND | R10_DIRTY_DEPTH; }
typedef struct { float box[4], z; } surface;
/* the game destroys a target and makes it again (with the same picture in it, so that it can be compared) */
static void replace_target(int i)
{
    GLuint old = gv[i].tex, now;
    ld_forget(&dev, &res[i]);
    p_glGenTextures(1, &now); p_glBindTexture(GL_TEXTURE_2D, now); p_glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, res[i].desc.width, res[i].desc.height);
    p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    p_glCopyImageSubData(old, GL_TEXTURE_2D, 0, 0, 0, 0, now, GL_TEXTURE_2D, 0, 0, 0, 0, res[i].desc.width, res[i].desc.height, 1);
    for (int k = 0; k < n; ++k) for (int j = 0; j < 9; ++j) if (known[k].tex[j] == old) { p_glDeleteFramebuffers(1, &known[k].fbo); known[k] = known[--n]; --k; break; }     /* forget_fbos_of() */
    p_glDeleteTextures(1, &old);
    be[i].id = gv[i].tex = now; bound_fbo = 0xFFFFFFFFu; dev.st.dirty |= R10_DIRTY_TARGETS;
}

static void light_quads(int a0, int a1, const float half_color[3], const float edge[4], uint32_t color)
{
    static const float identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    memcpy(regs, identity, sizeof identity);
    memcpy(regs + 20, half_color, 12);
    for (int i = 0; i < 4; ++i) {
        float v[3] = { edge[i & 1 ? 2 : 0], edge[i & 2 ? 3 : 1], 0 };
        memcpy(verts + i * 4, v, 12); memcpy(verts + i * 4 + 3, &color, 4);
        regs[32 + i * 4] = v[0]; regs[33 + i * 4] = v[1];
    }
    for (int k = 0; k < 4; ++k) regs[24 + k] = (float)((color >> (8 * k)) & 255) / 255.0f;
    dev.st.ps.srv[0] = &view[T]; dev.st.ps.srv_max = 1;
    states(&b_add, &z_off);
    targets(a0, 0); draw(&vs_quad, &ps[2]);
    targets(a1, 0); draw(&vs_quad, &ps[3]);
    dev.st.ps.srv[0] = NULL; dev.st.ps.srv_max = 0;
}
static void put(const surface *s, unsigned seed, const float *light) { memset(regs, 0, sizeof regs); memcpy(regs, s->box, 16); regs[4] = s->z; regs[5] = (float)seed; if (light) memcpy(regs + 14 * 4, light, 32); }

/* mode: bits of what may happen. 1 shadow volumes, 2 draws that do not fit, 4 draws into an accumulator, 8 the queue lets go, 16 shaders without a light position,
 * 256 four pairs, more than the shared framebuffer takes, 512 targets are destroyed, 32 quads that do not cover the target, 64 coloured vertices, 128 lights without surfaces */
__declspec(dllexport) void frame(unsigned seed, int mode, uint8_t *out)
{
    rng = seed; ubo_at = 0; let_go = 0;
    surface s[6];
    applied.valid = 0; bound_fbo = 0xFFFFFFFFu; dev.st.dirty = R10_DIRTY_ALL;
    dev.st.stencil_ref = 128;
    for (int i = A0; i <= LAST; ++i) { float c[4] = { (float)rnd(40) / 255, (float)rnd(40) / 255, (float)rnd(40) / 255, rnd(3) ? (float)rnd(256) / 255 : 0 }; clear_color(i, c); }
    /* depth pass */
    { r10_view *none = NULL; GLuint f = view_fbo(&none, 0, &view[DEPTH]); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, f); bound_fbo = f; clear_prepare(); p_glDepthMask(1); p_glStencilMask(255); p_glClearBufferfi(GL_DEPTH_STENCIL, 0, 1.0f, 128); }
    targets(-1, 1); states(&b_none, &z_write);
    for (int i = 0; i < 6; ++i) {
        float x = frnd() * 2 - 1, y = frnd() * 2 - 1;
        surface n = { { x, y, x + 0.2f + frnd(), y + 0.2f + frnd() }, (float)(1 + i * 32 + (int)rnd(30)) / 256 };      /* no two at one depth: both would pass EQUAL */
        s[i] = n; put(&s[i], 0, NULL); draw(&vs_box, &ps[4]);
    }
    int lights = 2 + (int)rnd(8);
    if (mode & 512) rnd(1);
    for (int l = 0; l < lights; ++l) {
        int b = (int)rnd((mode & 256) ? PAIRS : 3) * 2;
        if ((mode & 512) && !rnd(8)) replace_target(A0 + (int)rnd(2 * PAIRS));
        static const float zero[4];
        float light[8] = { frnd(), frnd(), frnd(), 0.1f, frnd(), frnd(), frnd(), 2 + frnd() }, half_color[3] = { light[4] * 0.5f, light[5] * 0.5f, light[6] * 0.5f };
        if ((mode & 4) && !rnd(5)) { int deep = (int)rnd(2); targets(A0 + b, deep); states(&b_mix, deep ? &z_equal : &z_off); put(&s[rnd(6)], 1 + rnd(1000), light); draw(&vs_box, &ps[0]); }
        clear_color(T, zero);
        { int k = 1 + (int)rnd(120); let_go = (mode & 8) && !rnd(4) && held ? k : 0; }
        targets(T, 1);
        int volume = (mode & 1) && !rnd(3), n = (mode & 128) && !rnd(5) ? 0 : 1 + (int)rnd(5), sun = (mode & 16) && !rnd(2);
        r10_state_object *z = &z_equal;
        for (int i = 0; i < n; ++i) {
            if (volume && i == n / 2) {         /* a stencil-only draw in the middle of the light, like the game's */
                surface v = s[rnd(6)]; v.z = 0;
                targets(-1, 1); states(&b_none, &z_volume); put(&v, 0, NULL); draw(&vs_box, &ps[4]);
                targets(T, 1); z = &z_stencil;
            }
            int odd = (mode & 2) && !rnd(12);
            int no_depth = odd && sun && rnd(2);          /* such draws can cover each other: not for bit 2 */
            states(odd && !no_depth ? &b_mix : rnd(2) ? &b_one_zero : &b_off, no_depth ? &z_off : z);
            put(&s[i], 1 + rnd(1000), light); draw(&vs_box, &ps[sun ? 5 + rnd(2) : rnd(8) ? 0 : 1]);
        }
        float edge[4] = { -1, -1, 1, 1 };
        if ((mode & 32) && rnd(2)) { for (int k = 0; k < 4; ++k) {          /* sixteenths of a pixel, never within 1/16 of a pixel centre: the GPU's own rounding decides there */
                int size = (int)(k & 1 ? res[T].desc.height : res[T].desc.width), at = 16 * (int)rnd((unsigned)size / 2) + (int)rnd(7) + (rnd(2) ? 9 : 0);
                edge[k] = (float)(k < 2 ? at : 16 * size - at) / (float)(8 * size) - 1;
            }
        }
        light_quads(A0 + b, A1 + b, half_color, edge, (mode & 64) && !rnd(2) ? 0xFF808080u : 0xFFFFFFFFu);
        let_go = 0;
    }
    ld_frame(&dev);
    if (held) { ++failed; run_all(); }
    /* the renderer's idea of the state has to be right after all this: one plain draw with nothing announced */
    targets(LAST, 1); states(&b_mix, &z_equal); put(&s[0], 77, NULL); draw(&vs_box, &ps[0]);
    for (int i = 0; i < 2 * PAIRS; ++i) { p_glBindTexture(GL_TEXTURE_2D, gv[A0 + i].tex); p_glPixelStorei(GL_PACK_ALIGNMENT, 1); p_glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, out + (size_t)i * res[T].desc.width * res[T].desc.height * 4); }
    if (p_glGetError()) ++failed;
}
static const char *env_direct, *env_opts;
__declspec(dllexport) void setup(int w, int h, const char **texts)
{
    static GLuint tex[NTEX + 1];
    p_glGenTextures(NTEX + 1, tex);
    for (int i = 0; i <= NTEX; ++i) {
        p_glBindTexture(GL_TEXTURE_2D, tex[i]);
        p_glTexStorage2D(GL_TEXTURE_2D, 1, i == DEPTH ? GL_DEPTH24_STENCIL8 : GL_RGBA8, w, h);
        p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        static r10_format depth_format; depth_format.stencil = 1;
        res[i].desc.width = (uint32_t)w; res[i].desc.height = (uint32_t)h; res[i].desc.dim = R10_DIM_TEXTURE2D; be[i].id = gv[i].tex = tex[i];
        res[i].be = &be[i]; view[i].be = &gv[i]; view[i].res = &res[i]; view[i].fmt = &depth_format;
    }
    vs_id[0] = compile(GL_VERTEX_SHADER, texts[0], "boxes"); vs_id[1] = compile(GL_VERTEX_SHADER, texts[1], "quads");
    for (int i = 0; i < 7; ++i) { gs[i].id = compile(GL_FRAGMENT_SHADER, texts[2 + i], "surface"); ps[i].be = &gs[i]; ps[i].lib = (const struct r10_lib_shader *)strdup(texts[2 + i]); }
    ps[0].hash = 100; ps[1].hash = 101; ps[2].hash = LD_QUAD1; ps[3].hash = LD_QUAD2; ps[4].hash = 104; ps[5].hash = 105; ps[6].hash = 106;
    p_glGenBuffers(1, &ubo); p_glBindBuffer(GL_UNIFORM_BUFFER, ubo); p_glBufferData(GL_UNIFORM_BUFFER, 1 << 20, NULL, GL_DYNAMIC_DRAW); p_glGenVertexArrays(1, &vao);
    { static const uint16_t index[6] = { 0, 1, 2, 2, 1, 3 }; GLuint ib; p_glBindVertexArray(vao); p_glGenBuffers(1, &ib); p_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ib); p_glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof index, index, GL_STATIC_DRAW); }
    p_glDisable(GL_DITHER);
    layout.count = 2; layout.el[0].location = 0; layout.el[0].format = 6; layout.el[1].location = 1; layout.el[1].format = 28; layout.el[1].offset = 12;
    vb.be = &vb_be; vb.desc.width = sizeof verts; vb.host_copy = (uint8_t *)verts; cb.be = &cb_be; cb.desc.width = sizeof regs; cb.host_copy = (uint8_t *)regs;
    dev.st.layout = &layout; dev.st.vb[0].buf = &vb; dev.st.vb[0].stride = 16; dev.st.vs.cb[0] = dev.st.ps.cb[0] = &cb;
    dev.st.viewports = 1; dev.st.viewport[0].w = (uint32_t)w; dev.st.viewport[0].h = (uint32_t)h; dev.st.viewport[0].maxz = 1;
    r10_blend_desc b = default_blend; b_off.d.blend = b; memset(b.mask, 0, 8); b_none.d.blend = b; b = default_blend; b.enable[0] = 1; b_one_zero.d.blend = b;
    b.src = b.dst = b.src_alpha = b.dst_alpha = D3D10_BLEND_ONE; b_add.d.blend = b; b.src = b.src_alpha = D3D10_BLEND_SRC_ALPHA; b.dst = b.dst_alpha = D3D10_BLEND_INV_SRC_ALPHA; b_mix.d.blend = b;
    r10_depth_desc z = default_depth; z.depth_func = D3D10_COMPARISON_LESS_EQUAL; z_write.d.depth = z; z.depth_write_mask = 0; z.depth_func = D3D10_COMPARISON_EQUAL; z_equal.d.depth = z;
    z.stencil_enable = 1; z.front.func = z.back.func = D3D10_COMPARISON_EQUAL; z.front.fail = z.front.depth_fail = z.front.pass = z.back.fail = z.back.depth_fail = z.back.pass = 1; z_stencil.d.depth = z;
    z.depth_func = D3D10_COMPARISON_LESS_EQUAL; z.front.func = z.back.func = D3D10_COMPARISON_ALWAYS; z.front.pass = z.back.pass = 7; z_volume.d.depth = z;
    z = default_depth; z.depth_enable = 0; z.depth_write_mask = 0; z_off.d.depth = z;
    r_any.d.raster = default_raster; r_any.d.raster.cull = D3D10_CULL_NONE;
}
__declspec(dllexport) void set_env(const char *direct, const char *opts) { env_direct = strdup(direct); env_opts = strdup(opts); }
static char *stub_getenv(const char *n) { return (char *)(strstr(n, "LIGHTOPTS") ? env_opts : env_direct); }
__declspec(dllexport) void set_pointer(int i, void *p) { *table[i] = p; }
__declspec(dllexport) unsigned failures(void) { return failed; }
__declspec(dllexport) const char *messages(void) { return log_text; }
/* the text of the direct variant of a shader, or NULL; *k: what ld_fragment() found (register, LD_ANY, -1) */
__declspec(dllexport) const char *variant(const char *text, int *k)
{
    gl_shader g = { 0 }; r10_shader s = { 0 };
    s.be = &g; s.lib = (const struct r10_lib_shader *)text;
    GLuint id = ld_fragment(&s);
    *k = g.ld_k;
    if (id) p_glDeleteShader(id);
    return id ? last_text : NULL;
}
/* 0 lights, 1 direct, 2 with the alpha set, 3 with the quad's colour, 10.. reasons */
__declspec(dllexport) unsigned count(int i) { ld.frames = 0; /* or the header starts to count again after 600 frames */ return i == 0 ? ld.groups : i == 1 ? ld.direct : i == 5 ? passes : i >= 10 ? ld.reason[i - 10] : %(counts)s; }
"""

BOX = """#version 320 es
layout(std140, binding = 0) uniform b { vec4 m[16]; };
layout(location = 4) out highp vec3 v4;
void main() { vec2 c = vec2(gl_VertexID == 1 || gl_VertexID > 3 ? 1.0 : 0.0, gl_VertexID == 2 || gl_VertexID == 3 || gl_VertexID == 5 ? 1.0 : 0.0);
    vec2 at = mix(m[0].xy, m[0].zw, c); gl_Position = vec4(at, m[1].x * 2.0 - 1.0, 1.0); v4 = vec3(at, m[1].x); }"""
QUAD = """#version 320 es
layout(std140, binding = 0) uniform b { vec4 m[16]; };
layout(location = 2) out highp vec4 v2;
void main() { gl_Position = vec4(m[8 + gl_VertexID].x, -m[8 + gl_VertexID].y, 0.0, 1.0);        /* the first row of a texture is the top, as in the renderer */ v2 = m[6]; }"""
HEAD = """#version 320 es
precision highp float; precision highp int;
layout(std140, binding = 0) uniform cb { vec4 m[16]; } cb0;
"""
NOISE = """float noise(float k) { uvec3 p = uvec3(uvec2(gl_FragCoord.xy), uint(cb0.m[1].y + 1024.0 * k)); p = p * 1664525u + 1013904223u; p.x += p.y * p.z; p.y += p.z * p.x; p.z += p.x * p.y;
    p ^= p >> 16u; p.x += p.y * p.z; p.y += p.z * p.x; p.z += p.x * p.y; return float(p.x >> 24u) / 255.0; }
"""
LIT = HEAD + """layout(location = 4) in vec3 v4;
layout(location = 0) out vec4 o0;
vec4 shader_in[5];
""" + NOISE + """void ps_main()
{
    vec3 d = (-shader_in[4].xyz) + vec3(cb0.m[14].x, cb0.m[14].y, cb0.m[14].z);
    float range = (-cb0.m[14].w) + cb0.m[15].w;
    if (HOLES && noise(5.0) < 0.3) discard;
    float near = step(length(d), range);
    o0 = vec4(noise(1.0) * near, noise(2.0), noise(3.0), noise(4.0)) * (dot(d, d) < cb0.m[15].w * cb0.m[15].w ? 1.0 : 0.0);
}
void main()
{
    shader_in[4] = vec4(v4, 1.0);
    ps_main();
}
"""
SUN = LIT.replace("(-shader_in[4].xyz) + vec3(cb0.m[14].x, cb0.m[14].y, cb0.m[14].z)", "shader_in[4].xyz").replace("(-cb0.m[14].w) + cb0.m[15].w", "1.2").replace("cb0.m[15].w * cb0.m[15].w", "1.5")
FIRST = HEAD + """layout(binding = 0) uniform highp sampler2D t0;
layout(location = 0) out vec4 o0;
void main() { o0 = vec4(texelFetch(t0, ivec2(gl_FragCoord.xy), 0).www * cb0.m[5].xyz, 1.0); }"""
SECOND = """#version 320 es
precision highp float;
layout(binding = 0) uniform highp sampler2D t0;
layout(location = 2) in highp vec4 v2;
layout(location = 0) out vec4 o0;
void main() { o0 = texelFetch(t0, ivec2(gl_FragCoord.xy), 0) * v2; }"""
NOTHING = "#version 320 es\nprecision highp float;\nvoid main() { }"
TEXTS = [BOX, QUAD, LIT.replace("HOLES", "false"), LIT.replace("HOLES", "true"), FIRST, SECOND, NOTHING, SUN.replace("HOLES", "false"),
         SUN.replace("HOLES", "true")]


def library(header=None, where=None):
    """compiles the test renderer around the header (or around another text of it); returns the path of the DLL"""
    header = header or HEADER
    where = where or Path(tempfile.mkdtemp(prefix="cryo-lightdirect-"))
    (where / "r10_lightdirect.h").write_text(header, encoding="utf-8")
    (where / "com.h").write_text("#include <stdint.h>\n#include <stdlib.h>\ntypedef struct { int x; } void_com_object; typedef struct { int x; } void_com_class; typedef void (*void_fn)(void);\n"
                                 "static inline void void_log(const char *f, ...) { }\n")
    shutil.copy(ROOT / "android/render10/r10.h", where / "r10.h")
    real = "\n".join([cut("static GLenum gl_compare("), cut("static GLenum gl_blend("), cut("static GLenum gl_blend_alpha("), cut("static GLenum gl_blend_op("), cut("static GLenum gl_stencil_op("),
                      SOURCE[SOURCE.index("static const r10_blend_desc default_blend = "):SOURCE.index("static void apply_fixed_state(")].replace("static int gpu_opts(void);", ""),
                      cut("static void apply_fixed_state("), cut("static void clear_prepare(void)\n{")])
    direct = SOURCE[SOURCE.index("    if (light == LD_DIRECT) {\n") + len("    if (light == LD_DIRECT) {\n"):]
    direct = direct[:direct.index("    } else apply_fixed_state(d);")].replace("apply_fixed_state(d)", "apply_fixed_state(&dev)")
    if "prog->light_color_loc" in direct:
        direct = direct.replace("prog->id, prog->light_color_loc", "id, p_glGetUniformLocation(id, LD_COLOR)")
    used = "\n".join([header, real, direct, STUB])
    names = sorted(set(re.findall(r"\b(?:p_)?(gl[A-Z]\w+)(?=\()", used)))
    pointers = "".join(f"static __typeof__({n}) *p_{n};\n" for n in names if n != "glGetTexImage")
    pointers += "static void (*p_glGetTexImage)(GLenum, GLint, GLenum, GLenum, void *);\nstatic void **const table[] = { " + ", ".join(f"(void **)&p_{n}" for n in names) + " };\n"
    for n in names:
        if n in FLOATS:
            k = FLOATS[n]
            ints = 0 if n in ("glBlendColor", "glPolygonOffset") else 1 if n == "glUniform3f" else 2
            pars = [f"GLuint i{j}" for j in range(ints)] + [f"GLfloat f{j}" for j in range(k)]
            pointers += f"typedef struct {{ {' '.join(p + ';' for p in pars)} }} s_{n}; static void r_{n}(void *p) {{ s_{n} *c = p; p_{n}({', '.join('c->' + p.split()[1] for p in pars)}); }}\n"
            pointers += f"static void q_{n}({', '.join(pars)}) {{ s_{n} c = {{ {', '.join(p.split()[1] for p in pars)} }}; rec(r_{n}, &c, sizeof c); }}\n#define {n} q_{n}\n"
        elif n.startswith(("glGet", "glCreate", "glClearBuffer", "glProgramUniform3fv")):
            pointers += f"#define {n} p_{n}\n"
        elif n == "glDrawElementsInstancedBaseVertex":
            pointers += f"#define {n}(...) do {{ count_pass(); Q(p_{n}, __VA_ARGS__); }} while (0)         /* only ld_run_draw() */\n"
        else:
            pointers += f"#define {n}(...) Q(p_{n}, __VA_ARGS__)\n"
    pointers += "static char *stub_getenv(const char *n);\n#define getenv stub_getenv\n"
    counts = "".join(f"i == {i} ? {n} : " for i, n in ((2, "ld.alphas"), (3, "ld.suns"), (4, "ld.joined")) if n in header) + "0u"
    (where / "test.c").write_text(STUB % {"pairs": PAIRS, "pointers": pointers, "real": real, "direct_state": direct, "counts": counts}, encoding="utf-8")
    out = where / "lights.dll"
    r = subprocess.run(["zig", "cc", "-target", "x86_64-windows-gnu", "-shared", "-O1", "-w", "-Wno-int-conversion", "-fno-sanitize=undefined", f"-I{where}", "-idirafter", str(SYSROOT), str(where / "test.c"), "-o", str(out)],
                       capture_output=True, text=True)
    if r.returncode:
        raise SystemExit(r.stderr[-6000:])
    return out, names


def load(built, direct, opts):
    """an own copy of the DLL, because the header reads its switches once"""
    out, names = built
    copy = out.with_name(f"lights_{direct}_{opts}_{len(list(out.parent.glob('lights_*.dll')))}.dll")
    shutil.copy(out, copy)
    lib = ctypes.CDLL(str(copy))
    lib.set_pointer.argtypes = [ctypes.c_int, ctypes.c_void_p]
    lib.messages.restype = lib.variant.restype = ctypes.c_char_p
    gl32 = ctypes.WinDLL("opengl32")
    gl32.wglGetProcAddress.restype, gl32.wglGetProcAddress.argtypes = ctypes.c_void_p, [ctypes.c_char_p]
    for i, n in enumerate(names):
        p = gl32.wglGetProcAddress(n.encode()) or ctypes.cast(getattr(gl32, n), ctypes.c_void_p).value
        lib.set_pointer(i, p)
    lib.set_env(str(direct).encode(), str(opts).encode())
    lib.setup(W, H, (ctypes.c_char_p * len(TEXTS))(*(t.encode() for t in TEXTS)))
    return lib


def frame(lib, seed, mode):
    out = np.zeros((2 * PAIRS, H, W, 4), np.uint8)
    lib.frame(seed, mode, out.ctypes.data_as(ctypes.c_void_p))
    return out


def compare(plain, lib, frames, mode, first=0):
    """pictures that are wrong, values that differ, and the largest difference. A sum that ends within a hair of a half may round the other way (off by one);
    grey quads: the blend unit scales with the constant, not the shader, so each light may be off by one"""
    bad = most = values = 0
    for seed in range(first, first + frames):
        a, b = frame(plain, seed * 7919 + 13, mode), frame(lib, seed * 7919 + 13, mode)
        d = np.abs(a.astype(int) - b)
        most, values = max(most, int(d.max())), values + int((d > 0).sum())
        bad += d.max() > (4 if mode & 64 else 1) or not mode & 64 and (d > 0).mean() > 1e-3
    return bad, values, most


def shaders(gl, built, rounds=12):
    """the game's own shaders: which of them get a direct variant only with bit 2, and for the three that the phone refused at m1 and c1 that the variant writes
    (o0.a * colour, 1) and o0, both clamped, for random textures, inputs and constants"""
    change, libs, wrong = F.text_functions(), [load(built, 1, 0), load(built, 1, 2)], 0
    k, count = ctypes.c_int(), {}
    for name, text in F.frag_loops.shaders(F.ROWS):
        if name[:8] not in ("4248eadb", "78d65743", "d1354da0", "e8d1425d"):
            continue
        text = change(text, name, 12)             # FRAGOPTS 13: bit 1 is for particles only
        off, on = [lib.variant(text.encode(), ctypes.byref(k)) and (lib.variant(text.encode(), ctypes.byref(k)).decode(), k.value) for lib in libs]
        assert (off is None) == (name[:8] != "e8d1425d") and on, name
        sun = on[1] == -2
        inputs = re.findall(r"layout\(location = (\d+)\) in (?:\w+ )?(vec\d) v\d+;", text)
        vertex = "#version 320 es\nlayout(location = 0) in vec2 at; uniform vec4 a[40];\n" + "".join(f"layout(location = {n}) out {t} v{n};\n" for n, t in inputs)
        vertex += "void main() { gl_Position = vec4(at, 0.0, 1.0); vec4 q;\n"
        vertex += "".join(f"q = a[{4 * i} + gl_VertexID]; v{n} = {'q' if t == 'vec4' else 'q.' + 'xyz'[:int(t[3])]};\n" for i, (n, t) in enumerate(inputs)) + "}"
        old, new = gl.program(vertex_shader=vertex, fragment_shader=text), gl.program(vertex_shader=vertex, fragment_shader=on[0])
        size, rng, most = (128, 64), np.random.default_rng(5), 0.0
        one = gl.framebuffer([gl.texture(size, 4, dtype="f4")]); two = gl.framebuffer([gl.texture(size, 4, dtype="f4"), gl.texture(size, 4, dtype="f4")])
        square = gl.buffer(np.array([-1, -1, 1, -1, -1, 1, 1, 1], "f4"))
        seen = 0
        for _ in range(rounds):
            textures = [gl.texture((64, 64), 4, rng.integers(0, 256, (64, 64, 4), np.uint8)) for _ in range(8)]
            for i, t in enumerate(textures): t.use(i)
            values = rng.normal(0, 1, (240, 4)).astype("f4"); values[6] = [1, 1, 0.02, 8]
            values[14] = [*rng.normal(0, 1, 3), 0.1]; values[15] = [*rng.random(3), 4]
            block, colour = gl.buffer(values), rng.random(3).astype("f4")
            block.bind_to_uniform_block(0)
            a = rng.normal(0, 1, (40, 4)).astype("f4")
            outs = []
            for prog, target in ((old, one), (new, two)):
                for m in prog:
                    if isinstance(prog[m], moderngl.UniformBlock): prog[m].binding = 0
                if "a" in prog: prog["a"].write(a.tobytes()) if prog["a"].array_length == 40 else prog["a"].write(a[:prog["a"].array_length].tobytes())
                if "cryo_light_color" in prog: prog["cryo_light_color"].value = tuple(colour)
                target.use(); target.clear()
                gl.vertex_array(prog, [(square, "2f", "at")]).render(moderngl.TRIANGLE_STRIP)
                outs += [np.frombuffer(c.read(), "f4").reshape(-1, 4) for c in target.color_attachments]
            full = np.clip(np.nan_to_num(outs[0], nan=0.0, posinf=1.0, neginf=0.0), 0, 1)
            scale = colour if sun else values[15][:3] * 0.5
            ok = ~np.isnan(outs[0]).any(axis=1)
            most = max(most, float(np.abs(outs[2] - full)[ok].max()), float(np.abs(outs[1][:, :3] - full[:, 3:] * scale)[ok].max()), float(np.abs(outs[1][:, 3] - 1).max()))
            seen += int((full[ok] > 0).any(axis=1).sum())
            for x in (*textures, block): x.release()
        print(f"shader {name}: {'colour of quad 1' if sun else 'register %d' % on[1]}, largest difference {most:.2g}, lit pixels {seen}")
        wrong += most > 1e-6 or not seen
    return wrong + sum(lib.failures() for lib in libs)


MODES = {"plain": 0, "volumes": 1, "misfits": 2, "drawn over": 4, "let go": 8, "small quads": 32, "no surfaces": 128, "over, empty": 4 | 128, "all": 1 | 2 | 4 | 8 | 32 | 128, "suns": 16, "suns, all": 1023 - 64, "grey quads": 64, "four pairs": 256, "destroyed": 512}


def main():
    frames = int(sys.argv[1]) if len(sys.argv) > 1 else 40
    gl = moderngl.create_standalone_context(require=430)
    built = library()
    wrong = shaders(gl, built)             # before the frames: they leave blending on
    plain = load(built, 0, 0)
    for direct, opts in ((1, 0), (1, 1), (1, 2), (1, 3), (1, 4), (1, 7), (9, 7), (3, 7)):
        lib = load(built, direct, opts)
        for name, mode in MODES.items():
            before = [lib.count(i) for i in (0, 1, 2, 3, 4, 5)] + [lib.count(10 + i) for i in range(10)]
            n_frames = frames * 10 if name == "over, empty" and opts & 4 else frames         # rare: a light without surfaces, then a draw over its accumulator
            bad, values, most = compare(plain, lib, n_frames, mode)
            now = [lib.count(i) for i in (0, 1, 2, 3, 4, 5)] + [lib.count(10 + i) for i in range(10)]
            n = [b - a for a, b in zip(before, now)]
            print(f"direct {direct} opts {opts} {name:12} wrong {bad} of {n_frames} ({values} values off by up to {most}); lights {n[0]} direct {n[1]} alpha set {n[2]} quad's colour {n[3]} one framebuffer {n[4]}, passes {n[5]}; not:",
                  *(f"{r} {c}" for r, c in zip("sync other shader state colour alpha rect quad2 copy clear".split(), n[6:]) if c), flush=True)
            wrong += bad
        wrong += lib.failures()
        if lib.failures(): print(lib.messages().decode(errors="replace")[:3000])
    wrong += plain.failures()
    print("wrong", wrong, "GL", gl.info["GL_RENDERER"])
    return bool(wrong)


if __name__ == "__main__":
    sys.exit(main())
