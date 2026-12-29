/* The original blocks of a converted BC texture (CRYO_GLES_KEEP_BC). The game loads a texture and copies it, level by level, into the one it keeps; the first
 * is released. The blocks are needed while that copy runs: source and target can have different ETC2 formats, then the target is converted from the blocks again.
 * They were also kept for every target, for the whole level: 235 MB on a phone with 2.7 GB. Now a copy does not remember them for its target.
 * If such a texture ever becomes the source of a copy into another format, or gets an update that cuts through blocks, its texels are read back from the GPU
 * (etc_read_back): the picture is right, with the loss of one more conversion. CRYO_GLES_KEEP_BC=1: as before.
 * CRYO_GLES_KEEP_BC=2: test, every copy into another format goes the way through the GPU and its texels are compared with the blocks. Included by r10_gles.c. */
#ifndef R10_ETCBACK_H
#define R10_ETCBACK_H
static GLuint compile(GLenum stage, const char *text, const char *what);
static GLuint link(GLuint vs, GLuint fs, const char *what);

static int keep_bc_on(void)
{
    static int on = -1;
    if (on < 0) { const char *e = getenv("CRYO_GLES_KEEP_BC"); on = e && (e[0] == '1' || e[0] == '2') && !e[1] ? e[0] - '0' : 0; }
    return on;
}

/* What lives now, for the log: textures by kind and the blocks kept in memory. */
enum { LIVE_ETC, LIVE_OTHER, LIVE_TARGET, LIVE_BUFFER, LIVE_BLOCKS, LIVE_KINDS };
static struct { long long n, bytes; } live_mem[LIVE_KINDS];
static void live_add(int kind, long long n, long long bytes) { live_mem[kind].n += n; live_mem[kind].bytes += bytes; }

static void live_texture(r10_resource *r, gl_res *g, int sign)
{
    long long bytes = 0;
    if (sign > 0) {
        for (uint32_t m = 0; m < r->desc.mips; ++m) {
            uint32_t w, h, dd;
            r10_subresource_size(r, m, &w, &h, &dd);
            bytes += (long long)(g->decoded && !g->etc2 ? w * 4u : r10_format_row_pitch(r->fmt, w)) * (g->decoded && !g->etc2 ? h : r10_format_rows(r->fmt, h)) * dd;
        }
        if (r->desc.dim != R10_DIM_TEXTURE3D) bytes *= r->desc.layers;
        g->live_kind = g->etc2 ? LIVE_ETC : (r->desc.bind & (0x20u | 0x40u)) ? LIVE_TARGET : LIVE_OTHER;
        g->live_bytes = bytes;
    }
    if (g->live_bytes) live_add(g->live_kind, sign, sign * g->live_bytes);
    if (sign < 0) g->live_bytes = 0;
}

static void etc_blocks_free(r10_resource *r, gl_res *g)
{
    if (!g->etc_bc) return;
    for (unsigned i = 0; i < r->subresources; i++) if (g->etc_bc[i]) {
        uint32_t w, h, dd;
        r10_subresource_size(r, i, &w, &h, &dd);
        live_add(LIVE_BLOCKS, -1, -(long long)((w + 3) / 4) * r->fmt->bytes * ((h + 3) / 4));
        free(g->etc_bc[i]);
    }
    free(g->etc_bc); g->etc_bc = NULL;
}

/* KEEP_BC=2: how far the texels read back are from the original ones (0-255). */
static void etc_read_back_check(r10_resource *r, const uint8_t *texels, const uint8_t *bc, unsigned pitch, uint32_t w, uint32_t h)
{
    static unsigned n; static double worst;
    uint8_t *want = malloc((size_t)w * h * 4);
    if (!want || !texels) { R10_LOG("ETC2: read back check failed for %ux%u", w, h); free(want); return; }
    r10_bc_decode(r->fmt->bc, 0, bc, w, h, pitch, want, w * 4);
    double sum = 0;
    for (size_t i = 0; i < (size_t)w * h * 4; ++i) if ((i & 3) != 3) sum += abs(want[i] - texels[i]);
    sum /= (double)w * h * 3;
    if (sum > worst) worst = sum;
    if (n++ < 6 || !(n & (n - 1))) R10_LOG("ETC2: read back check %u: %ux%u differs by %.2f of 255 on average, worst texture %.2f", n, w, h, sum, worst);
    free(want);
}

/* Texels of one level of a converted 2D texture as RGBA8 (malloc), read back through a draw. NULL: not possible. */
static uint8_t *etc_read_back(r10_resource *r, gl_res *g, uint32_t sub, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    static GLuint program; static GLint where, level;      /* glUniform2i: glUniform3i does not go through the GL queue (r10_glq_gen.h) */
    static unsigned logged;
    if (g->target != GL_TEXTURE_2D) return NULL;
    if (!program) {
        const char *vs = "#version 320 es\nvoid main(){vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);gl_Position=vec4(p*2.0-1.0,0,1);}";
        const char *ps = "#version 320 es\nprecision highp float;precision highp int;layout(binding=0) uniform highp sampler2D t;uniform ivec2 at;uniform ivec2 level;"
                         "layout(location=0) out vec4 o;void main(){o=texelFetch(t,ivec2(gl_FragCoord.xy)+at,level.x);}";
        GLuint v = compile(GL_VERTEX_SHADER, vs, "ETC2 read back VS"), f = compile(GL_FRAGMENT_SHADER, ps, "ETC2 read back PS");
        program = link(v, f, "ETC2 read back"); glDeleteShader(v); glDeleteShader(f);
        if (!program) return NULL;
        where = glGetUniformLocation(program, "at"); level = glGetUniformLocation(program, "level");
    }
    uint8_t *out = malloc((size_t)w * h * 4);
    if (!out) return NULL;
    while (glGetError()) {}
    GLint draw, read, used, vp[4], active, bound, sampler, base, top, pack; GLboolean mask[4];
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw); glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read); glGetIntegerv(GL_CURRENT_PROGRAM, &used);
    glGetIntegerv(GL_VIEWPORT, vp); glGetIntegerv(GL_ACTIVE_TEXTURE, &active); glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound); glGetIntegerv(GL_SAMPLER_BINDING, &sampler); glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    const GLenum enables[8] = { GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_SAMPLE_ALPHA_TO_COVERAGE, GL_SAMPLE_COVERAGE, GL_SAMPLE_MASK, GL_RASTERIZER_DISCARD };
    GLboolean enabled[8], blend = glIsEnabled(GL_BLEND), clip = caps.clip_distance ? glIsEnabled(GL_CLIP_DISTANCE0_EXT) : 0;
    for (int i = 0; i < 8; ++i) { if (!caps.minor && enables[i] == GL_SAMPLE_MASK) { enabled[i] = 0; continue; } enabled[i] = glIsEnabled(enables[i]); glDisable(enables[i]); }
    gles_blend_on(0, 0); if (clip) glDisable(GL_CLIP_DISTANCE0_EXT);
    gles_color_mask(0, 1, 1, 1, 1);
    GLuint tex, fbo;
    glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, r->fmt->srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8, (GLsizei)w, (GLsizei)h);
    glGenFramebuffers(1, &fbo); gs_end(); glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    glViewport(0, 0, (GLsizei)w, (GLsizei)h); glUseProgram(program); glUniform2i(where, (GLint)x, (GLint)y); glUniform2i(level, (GLint)(sub % r->desc.mips), 0);
    glBindTexture(GL_TEXTURE_2D, g->id); glBindSampler(0, 0);
    glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, &base); glGetTexParameteriv(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, &top);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)r->desc.mips - 1);
    glBindVertexArray(vao); glDrawArrays(GL_TRIANGLES, 0, 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1); glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, out); glPixelStorei(GL_PACK_ALIGNMENT, pack);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, base); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, top);
    GLenum e = glGetError();
    glDeleteFramebuffers(1, &fbo); glDeleteTextures(1, &tex);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw); glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read); glUseProgram((GLuint)used);
    glViewport(vp[0], vp[1], vp[2], vp[3]); glBindTexture(GL_TEXTURE_2D, (GLuint)bound); glBindSampler(0, (GLuint)sampler); glActiveTexture((GLenum)active);
    gles_color_mask(0, mask[0], mask[1], mask[2], mask[3]);
    for (int i = 0; i < 8; ++i) if (enabled[i]) glEnable(enables[i]);
    if (blend) gles_blend_on(0, 1);
    if (clip) glEnable(GL_CLIP_DISTANCE0_EXT);
    gles_shadow_reset();
    if (logged++ < 8) R10_LOG("ETC2: level %u of a %ux%u %s read back from the GPU, error %04X", sub, r->desc.width, r->desc.height, r->fmt->name, e);
    if (e) { free(out); return NULL; }
    return out;
}
#endif
