/* ES 3.0/3.1 draw equivalents. Included by r10_gles.c after the GL queue
 * wrappers. Any calls not wrapped by r10_glq.h live in GL-thread closures. */
#ifndef R10_ES3_CALLS_H
#define R10_ES3_CALLS_H

/* A binary load also resets uniforms and uniform block bindings. Assign them
 * once, on first use, before querying GL_UNIFORM_BLOCK_BINDING. */
static void es3_bind_program(void *arg)
{
    GLuint program = *(const GLuint *)arg;
    static const char *blocks[] = { "bs_vs_cb0", "bs_ps_cb0", "bs_ps_cb14" };
    static const GLuint bindings[] = { 0, 16, 17 };
    for (unsigned i = 0; i < 3; ++i) {
        GLuint block = glGetUniformBlockIndex(program, blocks[i]);
        if (block != GL_INVALID_INDEX) glUniformBlockBinding(program, block, bindings[i]);
    }
    for (int i = 1; i < 16; ++i) {
        char name[24];
        snprintf(name, sizeof name, "cryo_unit%d", i);
        GLint loc = glGetUniformLocation(program, name);
        if (loc >= 0) glUniform1i(loc, i);
    }
}

typedef struct {
    GLuint location, divisor;
    GLint size;
    GLenum type;
    GLsizei stride;
    GLboolean norm, integer;
    uintptr_t offset;
} es3_attribute;

static void es3_set_attribute(void *arg)
{
    const es3_attribute *a = arg;
    if (a->integer)
        glVertexAttribIPointer(a->location, a->size, a->type, a->stride, (const void *)a->offset);
    else
        glVertexAttribPointer(a->location, a->size, a->type, a->norm, a->stride, (const void *)a->offset);
    glVertexAttribDivisor(a->location, a->divisor);
}

typedef struct {
    GLenum mode, type;
    GLsizei count, instances;
    uintptr_t offset;
} es3_elements;

static void es3_draw_elements(void *arg)
{
    const es3_elements *e = arg;
    glDrawElementsInstanced(e->mode, e->count, e->type, (const void *)e->offset, e->instances);
}

static void es3_blend_equation(void *arg)
{
    const GLenum *p = arg;
    glBlendEquationSeparate(p[0], p[1]);
}
static void es3_blend_func(void *arg)
{
    const GLenum *p = arg;
    glBlendFuncSeparate(p[0], p[1], p[2], p[3]);
}
static void es3_color_mask(void *arg)
{
    const GLboolean *p = arg;
    glColorMask(p[0], p[1], p[2], p[3]);
}

/* D3D10 uses one blend equation. Its direct-light optimization uses different
 * equations per target and is disabled along with indexed blend state. */
static void gles_color_mask(GLuint i, GLboolean r, GLboolean g, GLboolean b, GLboolean a)
{
    if (caps.minor >= 2) glColorMaski(i, r, g, b, a);
    else if (!i) {
        GLboolean p[] = { r, g, b, a };
        glq_run_async(es3_color_mask, p, sizeof p);
    }
}
static void gles_blend_on(GLuint i, int on)
{
    if (caps.minor >= 2) {
        if (on) glEnablei(GL_BLEND, i); else glDisablei(GL_BLEND, i);
    } else if (!i) {
        if (on) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    }
}
#endif
