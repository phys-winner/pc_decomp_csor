/* CRYO_GLES_PASSTIME=N (measurements only): one of N frames is run pass by pass on the GL thread, with a glFinish at every change of the framebuffer, and the log
 * gets one line per pass with its time. For GPUs without timer queries (PowerVR). The times contain the wait for the GPU to start and stop (about the same for every
 * pass), and what the driver would have joined is separate here: good for comparing passes, not for adding them up. N < 0: every -N frames the list alone, no glFinish.
 * Included by r10_glq.c only, after r10_glq_half.h: all binds, draws and clears of the queue come through here on the thread that owns the context. */
#ifndef R10_PASSTIME_H
#define R10_PASSTIME_H
enum { PT_MAX = 400 };
static struct {
    int every, on, wait; unsigned frame;
    int n; uint64_t start;
    struct { GLuint fbo, color[2], depth; int att, w, h, draws, vertices, clears, other, blend, stencil, finish_first; GLint program; float ms; } p[PT_MAX];
} pt = { .every = INT_MIN };

static void pt_end(void)
{
    if (!pt.n || pt.n > PT_MAX) return;
    if (pt.wait) glFinish();
    const uint64_t now = glq_now();
    pt.p[pt.n - 1].ms = (float)((now - pt.start) / 1e6);
    pt.start = now;
}
static void pt_begin(GLuint fbo)
{
    if (pt.n && pt.n <= PT_MAX && pt.p[pt.n - 1].fbo == fbo) return;
    pt_end();
    if (pt.n >= PT_MAX) return;
    __typeof__(pt.p[0]) *p = &pt.p[pt.n++];
    memset(p, 0, sizeof *p);
    p->fbo = fbo;
    if (fbo) {
        GLint name = 0, type = 0;
        for (int i = 0; i < 4; ++i) {
            glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
            if (type == GL_NONE) continue;
            ++p->att;
            glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
            if (i < 2) p->color[i] = (GLuint)name;
        }
        glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
        if (type != GL_NONE) {
            glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &name);
            p->depth = (GLuint)name;
        }
    }
    pt.start = glq_now();
}
static __typeof__(&pt.p[0]) pt_now(void)
{
    if (!pt.n) { GLint fbo = 0; glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo); pt_begin((GLuint)fbo); }
    return &pt.p[(pt.n > PT_MAX ? PT_MAX : pt.n) - 1];
}
static void pt_draw(GLsizei count)
{
    __typeof__(&pt.p[0]) p = pt_now();
    if (!p->draws++) {
        GLint v[4]; glGetIntegerv(GL_VIEWPORT, v); p->w = v[2]; p->h = v[3];
        glGetIntegerv(GL_CURRENT_PROGRAM, &p->program);
        p->blend = glIsEnabled(GL_BLEND); p->stencil = glIsEnabled(GL_STENCIL_TEST);
    }
    p->vertices += count;
}
static void pt_swap(void)
{
    if (pt.every == INT_MIN) { const char *e = getenv("CRYO_GLES_PASSTIME"); pt.every = e ? atoi(e) : 0; }
    if (!pt.every) return;
    if (pt.on) {
        pt_end();
        float sum = 0;
        for (int i = 0; i < pt.n; ++i) sum += pt.p[i].ms;
        R10_LOG("PASSTIME frame=%u passes=%d ms=%.2f", pt.frame, pt.n, sum);
        for (int i = 0; i < pt.n; ++i) {
            const __typeof__(pt.p[0]) *p = &pt.p[i];
            R10_LOG("PASSTIME %d fbo=%u c=%u,%u z=%u att=%d vp=%dx%d draws=%d verts=%d clears=%d%s other=%d prog=%d blend=%d stencil=%d ms=%.3f", i, p->fbo, p->color[0], p->color[1],
                    p->depth, p->att, p->w, p->h, p->draws, p->vertices, p->clears, p->finish_first ? "(first)" : "", p->other, p->program, p->blend, p->stencil, p->ms);
        }
        pt.on = 0;
    }
    ++pt.frame;
    const int every = pt.every < 0 ? -pt.every : pt.every;
    if (pt.frame % (unsigned)every == 0) {
        pt.on = 1; pt.wait = pt.every > 0; pt.n = 0;
        if (pt.wait) glFinish();
        pt.start = glq_now();
    }
}
static void pt_clear(void) { __typeof__(&pt.p[0]) p = pt_now(); if (!p->clears++ && !p->draws) p->finish_first = 1; }

static void pt_real_bind(GLenum target, GLuint fbo) { glq_real_bind(target, fbo); if (__builtin_expect(pt.on, 0) && target != GL_READ_FRAMEBUFFER) pt_begin(fbo); }
static void pt_arrays(GLenum m, GLint first, GLsizei n) { if (__builtin_expect(pt.on, 0)) pt_draw(n); glDrawArrays(m, first, n); }
static void pt_elements(GLenum m, GLsizei n, GLenum t, const void *o, GLsizei inst, GLint base)
{ if (__builtin_expect(pt.on, 0)) pt_draw(n); glDrawElementsInstancedBaseVertex(m, n, t, o, inst, base); }
static void pt_clear_fv(GLenum b, GLint i, const GLfloat *v) { if (__builtin_expect(pt.on, 0)) pt_clear(); glClearBufferfv(b, i, v); }
static void pt_clear_fi(GLenum b, GLint i, GLfloat d, GLint s) { if (__builtin_expect(pt.on, 0)) pt_clear(); glClearBufferfi(b, i, d, s); }
static void pt_copy_image(GLuint a, GLenum at, GLint al, GLint ax, GLint ay, GLint az, GLuint b, GLenum bt, GLint bl, GLint bx, GLint by, GLint bz, GLsizei w, GLsizei h, GLsizei d)
{ if (__builtin_expect(pt.on, 0)) ++pt_now()->other; glCopyImageSubData(a, at, al, ax, ay, az, b, bt, bl, bx, by, bz, w, h, d); }
static void pt_blit(GLint a, GLint b, GLint c, GLint d, GLint e, GLint f, GLint g, GLint h, GLbitfield m, GLenum x) { if (__builtin_expect(pt.on, 0)) ++pt_now()->other; glBlitFramebuffer(a, b, c, d, e, f, g, h, m, x); }
#undef glBindFramebuffer
#define glBindFramebuffer pt_real_bind
#define glDrawArrays pt_arrays
#define glDrawElementsInstancedBaseVertex pt_elements
#define glClearBufferfv pt_clear_fv
#define glClearBufferfi pt_clear_fi
#define glCopyImageSubData pt_copy_image
#define glBlitFramebuffer pt_blit
#endif
