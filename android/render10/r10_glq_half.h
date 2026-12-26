/* Framebuffers that have half the width and height of what their users think (r10_lighthalf.h). Included by r10_glq.c only, before the generated calls: from
 * there every glBindFramebuffer, glViewport and glScissor comes through here on the thread that owns the context, with the numbers of the full size.
 * glq_half_mark() says which framebuffers are half; while one is bound for drawing, viewport and scissor are halved (a scissor grows to whole pixels).
 *
 * Capture: glq_capture(1) starts to copy the state and draw commands that the GL thread runs, glq_capture(0) stops it, glq_capture_replay(fbo) binds `fbo` and runs
 * the copy again. Framebuffer binds, clears, uploads and queries are not copied. A command that relies on state from before the capture would see
 * other state in the replay: whoever starts a capture has to send all state again. */
#ifndef R10_GLQ_HALF_H
#define R10_GLQ_HALF_H

enum { HALF_FBOS = 64, HALF_CAPTURE = 4 << 20 };
static struct {
    GLuint fbo[HALF_FBOS]; int n;
    GLuint bound; int on, have_v, have_s;
    GLint v[4], s[4];
    int capture, overflow;
    uint8_t *data; uint32_t used, size;
} glq_half;

static void glq_half_send(int viewport, int scissor)
{
    const GLint *v = glq_half.v, *s = glq_half.s;
    if (viewport && glq_half.have_v) {
        if (glq_half.on) glViewport(v[0] / 2, v[1] / 2, (v[2] + 1) / 2, (v[3] + 1) / 2);
        else glViewport(v[0], v[1], v[2], v[3]);
    }
    if (scissor && glq_half.have_s) {
        if (glq_half.on) {
            const GLint x = s[0] >> 1, y = s[1] >> 1;
            glScissor(x, y, ((s[0] + s[2] + 1) >> 1) - x, ((s[1] + s[3] + 1) >> 1) - y);
        } else glScissor(s[0], s[1], s[2], s[3]);
    }
}
static void glq_half_update(void)
{
    int on = 0;
    for (int i = 0; i < glq_half.n; ++i) if (glq_half.fbo[i] == glq_half.bound) on = 1;
    if (on == glq_half.on) return;
    glq_half.on = on;
    glq_half_send(1, 1);
}
static void glq_real_bind(GLenum target, GLuint fbo)
{
    glBindFramebuffer(target, fbo);
    if (target == GL_READ_FRAMEBUFFER) return;
    glq_half.bound = fbo;
    if (glq_half.n) glq_half_update();
}
static void glq_real_viewport(GLint x, GLint y, GLsizei w, GLsizei h)
{
    glq_half.v[0] = x; glq_half.v[1] = y; glq_half.v[2] = w; glq_half.v[3] = h; glq_half.have_v = 1;
    glq_half_send(1, 0);
}
static void glq_real_scissor(GLint x, GLint y, GLsizei w, GLsizei h)
{
    glq_half.s[0] = x; glq_half.s[1] = y; glq_half.s[2] = w; glq_half.s[3] = h; glq_half.have_s = 1;
    glq_half_send(0, 1);
}
#define glBindFramebuffer glq_real_bind
#define glViewport glq_real_viewport
#define glScissor glq_real_scissor

typedef struct { GLuint fbo; int on; } glq_half_arg;
static void glq_half_run_mark(void *p)
{
    const glq_half_arg *a = p;
    int i = 0;
    while (i < glq_half.n && glq_half.fbo[i] != a->fbo) ++i;
    if (a->on && i == glq_half.n && i < HALF_FBOS) glq_half.fbo[glq_half.n++] = a->fbo;
    else if (!a->on && i < glq_half.n) glq_half.fbo[i] = glq_half.fbo[--glq_half.n];
    glq_half_update();
}
void glq_half_mark(GLuint fbo, int on)
{
    glq_half_arg a = { fbo, on };
    glq_run_async(glq_half_run_mark, &a, (uint32_t)sizeof a);
}
#endif
