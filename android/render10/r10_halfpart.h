/* Haze and smoke in a smaller picture: the player's setting (port_haze). 0 original, 1 half width and height (default), 2 a quarter of width and height.
 * 1 and 2 change the picture a little. Needs bit 1 of CRYO_GLES_FRAGOPTS. For tests CRYO_GLES_HALFPART=0, 1, 2 or 3 fixes the quality.
 * 3 = off: the haze of the weather is not drawn, the rest (smoke, steam, breath, dust) as with 2. A draw here can hold weather and breath together, they have
 * one texture and one shader; so android/native/sprites.c leaves the weather out before the game makes draws of it, and here 3 is 2.
 * Reason: the particle shader takes 16 of 28 ms GPU time in the snow storm of m1 (CRYO_GLES_GPUSTATS=2), in two or three draws that follow each other.
 * They go into a smaller target that starts as (0, 0, 0, 1): colour as before, alpha = how much of the picture behind stays. hp_flush() blends it over the
 * picture, target.rgb + picture * target.a, before anything else touches the picture. A pixel takes the haze of the small texels whose scene depth is like its own
 * (no haze on the edge of a near object). The target has no depth buffer: the shader compares with the scene depth texture that it reads anyway; with a
 * small copy of it, made when the first haze of a frame comes (HP_SMALL off: only at quarter size). Textures over 64 texels (snowflakes: small and sharp) stay at full size.
 * The quality is asked for once per frame, between two frames (hp_frame); another one drops the targets. */
#ifndef R10_HALFPART_H
#define R10_HALFPART_H

extern int cryo_haze_quality(void) __attribute__((weak));   /* host: the setting port_haze */

static struct {
    GLuint tex, fbo, low_tex, low_fbo;
    GLuint program[4], low_program[4];  /* over the picture; the small scene depth: by quality, 3 at half and 0 at quarter size with HP_SMALL (hp_kind) */
    uint32_t w, h, sw, sh;              /* of the picture and of the target */
    int asked, quality;                 /* for the current frame */
    int open, dirty, failed;
    GLuint picture, scene;              /* framebuffer of the picture, scene depth texture */
    const r10_resource *res, *scene_res;
    const r10_view *view;
    unsigned draws, flushes;
} hp;

/* The value that counts now, 0 to 3. Any thread. */
int cryo_haze_value(void)
{
    static int fixed = -2;
    if (fixed == -2) {
        const char *e = getenv("CRYO_GLES_HALFPART");
        fixed = e && e[0] >= '0' && e[0] <= '3' && !e[1] ? e[0] - '0' : -1;
    }
    int q = fixed >= 0 ? fixed : cryo_haze_quality ? cryo_haze_quality() : 1;
    return q < 0 || q > 3 ? 1 : q;
}
static int hp_ask(void) { const int q = cryo_haze_value(); return q == 3 ? 2 : q; }

/* CRYO_GLES_HALFOPTS, a sum, default all: what makes quality 1 and 2 cheaper. 1: a draw without depth test (the two quads right before the eye) does not
 * open the target for itself alone: at full size it costs about 0.5 ms on an Adreno 618, less than the way over the target. 2: a draw into the same picture
 * follows (snowflakes): the haze goes over the picture in the framebuffer of that draw, with its depth buffer, not in one without; one pass less, so a
 * tile GPU stores and loads the picture once less. 4: a small scene depth at half size too, and as one number in a texel at both sizes: the pass over the
 * picture reads 3 texels for a pixel, not 9 at half size and 4 at quarter size, and the haze shader reads 4 bytes for a texel, not every second one of 4. */
enum { HP_ALONE = 1, HP_NEXT = 2, HP_SMALL = 4, HP_ALL = 7 };
static int hp_opts(void)
{
    static int opts = -1;
    if (opts < 0) {
        const char *e = getenv("CRYO_GLES_HALFOPTS");
        opts = e && e[0] >= '0' && e[0] <= '7' && !e[1] ? (e[0] - '0') & HP_ALL : HP_ALL;
        if (e) R10_LOG("GLES: haze options %d", opts);
    }
    return ab_pick(AB_HALFOPTS, opts);
}

static int hp_kind(void) { return !(hp_opts() & HP_SMALL) ? hp.quality : hp.quality == 2 ? 0 : 3; }

static int hp_mode(void)
{
    if (caps.minor < 2) return 0;
    if (!hp.asked) {
        hp.asked = 1;
        hp.quality = hp_ask();
        R10_LOG("GLES: haze quality %d", hp.quality);
    }
    return hp.failed ? 0 : hp.quality;
}

static void hp_drop(void)
{
    if (hp.tex) {
        gles_invalidate_textures();
        glDeleteFramebuffers(1, &hp.fbo); glDeleteTextures(1, &hp.tex);
        if (hp.low_tex) { glDeleteFramebuffers(1, &hp.low_fbo); glDeleteTextures(1, &hp.low_tex); }
        hp.dirty = 1;                   /* a unit may have had one of them */
        bound_fbo = 0xFFFFFFFFu;
    }
    hp.tex = hp.fbo = hp.low_tex = hp.low_fbo = 0;
    hp.w = hp.h = 0;
}

/* Between two frames, nothing is open. */
static void hp_frame(void)
{
    if (!hp.asked) return;
    const int q = hp_ask();
    if (q == hp.quality) return;
    R10_LOG("GLES: haze quality %d -> %d", hp.quality, q);
    hp.quality = q;
    hp.failed = 0;
    hp_drop();
}

/* next: the draw that is set in the device comes right after it */
static void hp_flush_for(r10_device *d, int next)
{
    if (!hp.open) return;
    r10_state *st = &d->st;
    if (next && (hp_opts() & HP_NEXT) && st->rtv_count == 1 && st->rtv[0] == hp.view && hp.view->res == hp.res) {
        r10_view *z = draw_dsv(st);     /* a smaller depth buffer would cut the picture */
        if (z && !z->first_mip && z->res->desc.width >= hp.w && z->res->desc.height >= hp.h) hp.picture = view_fbo(st->rtv, 1, z);
    }
    hp.open = 0;
    hp.dirty = 1;
    ++hp.flushes;
    gl_current();
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, hp.picture);
    bound_fbo = 0xFFFFFFFFu;
    applied.valid = 0;
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glEnablei(GL_BLEND, 0);
    glBlendFuncSeparatei(0, GL_ONE, GL_SRC_ALPHA, GL_ZERO, GL_ONE);
    glBlendEquationSeparatei(0, GL_FUNC_ADD, GL_FUNC_ADD);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    if (clip_on) glDisable(GL_CLIP_DISTANCE0_EXT);
    glViewport(0, 0, (GLsizei)hp.w, (GLsizei)hp.h);
    gles_bind_texture_sampler(0, GL_TEXTURE_2D, hp.tex, 0, 1, 1);
    gles_bind_texture_sampler(1, GL_TEXTURE_2D, hp.scene, 0, 1, 1);
    if (hp.low_tex) gles_bind_texture_sampler(2, GL_TEXTURE_2D, hp.low_tex, 0, 1, 1);
    glBindVertexArray(vao);
    gles_use_program(hp.program[hp_kind()]);
    if (gpustats_on()) { gs_key k = { 0 }; k.w = hp.w; k.h = hp.h; k.fmt = GL_RGBA8; k.mask = 7; k.blend = 1; k.ps = 0x4841; gs_start(k, hp.picture); ++gs_current.draws; ++gs_draws; ++gs_quads; }
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (clip_on) glEnable(GL_CLIP_DISTANCE0_EXT);
    gles_check("half size particles over the picture", hp.res);
}
static void hp_flush(r10_device *d) { hp_flush_for(d, 0); }

/* The picture or the scene depth is read, written or deleted. */
static void hp_touch(r10_device *d, const r10_resource *r)
{
    if (hp.open && (r == hp.res || r == hp.scene_res)) hp_flush(d);
}

/* The open target belongs to another picture or another scene depth. */
static int hp_other(const r10_state *st) { return hp.res != st->rtv[0]->res || hp.scene_res != st->ps.srv[0]->res; }

/* 0: no; 1: with the comparison with the scene depth; 2: the draw has no depth test; 3, 4: the same with the small scene depth */
static int hp_wants(const r10_device *d, const r10_draw *dr, const r10_shader *ps)
{
    const r10_state *st = &d->st;
    if (!hp_mode() || !frag_wants_early(st, ps) || st->blend->d.blend.dst != D3D10_BLEND_INV_SRC_ALPHA || d->tracing || ts_enabled() || !dr->indexed) return 0;
    const r10_view *to = st->rtv[0], *scene = st->ps.srv[0], *image = st->ps.srv[1];
    if (!image || !image->res || image->res->desc.width > 64 || image->res->desc.height > 64 || !image->be || !scene->be) return 0;
    const uint32_t w = to->res->desc.width, h = to->res->desc.height;
    if (w < 16 || h < 16 || to->first_mip || to->res->desc.mips != 1 || to->res == scene->res || scene->res->desc.width != w || scene->res->desc.height != h) return 0;
    const r10_viewport *v = &st->viewport[0];
    if (!st->viewports || v->x || v->y || v->w != w || v->h != h) return 0;
    if (st->raster && st->raster->d.raster.scissor) return 0;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    const int first = hp_mode() == 2 || (hp_opts() & HP_SMALL) ? 2 : 0;
    if (!st->dsv || !z->depth_enable || z->depth_func == 8) return (hp_opts() & HP_ALONE) && (!hp.open || hp_other(st)) ? 0 : first + 2;
    return z->depth_func == 2 || z->depth_func == 4 ? first + 1 : 0;
}

static GLuint hp_target(GLuint *tex, GLenum format, GLenum filter)
{
    GLuint fbo = 0;
    glGenTextures(1, tex);
    gles_active_texture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, *tex);
    gles_invalidate_textures();
    glTexStorage2D(GL_TEXTURE_2D, 1, format, (GLsizei)hp.sw, (GLsizei)hp.sh);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, *tex, 0);
    bound_fbo = 0xFFFFFFFFu;
    hp.dirty = 1;                       /* unit 0 has another texture now */
    const GLenum status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    R10_LOG("GLES: haze %s %ux%u status %04X", format == GL_RGBA8 ? "target" : "depth", hp.sw, hp.sh, status);
    if (status != GL_FRAMEBUFFER_COMPLETE) hp.failed = 1;
    return fbo;
}

/* The small scene depth, before the first haze goes into the target. All state it changes is set again (dirty). */
static void hp_low_depth(GLuint scene)
{
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, hp.low_fbo);
    bound_fbo = 0xFFFFFFFFu;
    applied.valid = 0;
    hp.dirty = 1;
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glDisablei(GL_BLEND, 0);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (clip_on) glDisable(GL_CLIP_DISTANCE0_EXT);
    glViewport(0, 0, (GLsizei)hp.sw, (GLsizei)hp.sh);
    const GLenum color = GL_COLOR_ATTACHMENT0;
    glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 1, &color);
    gles_bind_texture_sampler(0, GL_TEXTURE_2D, scene, 0, 1, 1);
    glBindVertexArray(vao);
    gles_use_program(hp.low_program[hp_kind()]);
    if (gpustats_on()) { gs_key k = { 0 }; k.w = hp.sw; k.h = hp.sh; k.fmt = hp_opts() & HP_SMALL ? GL_R32F : GL_RG8; k.mask = 3; k.ps = 0x4842; gs_start(k, hp.low_fbo); ++gs_current.draws; ++gs_draws; ++gs_quads; }
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (clip_on) glEnable(GL_CLIP_DISTANCE0_EXT);
}

/* Before the draw is set up: the programs, the targets and the small scene depth. 0: not possible. */
static int hp_begin(r10_device *d)
{
    r10_view *to = d->st.rtv[0];
    const uint32_t w = to->res->desc.width, h = to->res->desc.height;
    const int q = hp.quality, k = hp_kind(), small = k != 1;
    if (!hp.program[k] && !hp.failed) {
        GLuint fs = compile(GL_FRAGMENT_SHADER, k == 1 ? frag_half_near : k == 2 ? frag_quarter_near : frag_haze_over, "haze over the picture");
        hp.program[k] = present_vs && fs ? link(present_vs, fs, "haze over the picture") : 0;
    }
    if (small && !hp.low_program[k] && !hp.failed) {
        GLuint fs = compile(GL_FRAGMENT_SHADER, k == 2 ? frag_quarter_depth : k == 0 ? frag_quarter_depth_float : frag_half_depth_float, "small scene depth");
        hp.low_program[k] = present_vs && fs ? link(present_vs, fs, "small scene depth") : 0;
    }
    if (!hp.program[k] || (small && !hp.low_program[k])) hp.failed = 1;
    if (!hp.failed && (!hp.tex || hp.w != w || hp.h != h)) {
        const uint32_t s = q == 2 ? 4 : 2;
        hp_drop();
        hp.w = w; hp.h = h; hp.sw = (w + s - 1) / s; hp.sh = (h + s - 1) / s;
        hp.fbo = hp_target(&hp.tex, GL_RGBA8, GL_LINEAR);
        if (small) hp.low_fbo = hp_target(&hp.low_tex, k == 2 ? GL_RG8 : GL_R32F, GL_NEAREST);
        if (k != 1 && k != 2) {
            gles_use_program(hp.program[k]);
            glUniform4f(0, (GLfloat)hp.sw / (GLfloat)w, (GLfloat)hp.sh / (GLfloat)h, 1.0f / (GLfloat)hp.sw, 1.0f / (GLfloat)hp.sh);
        }
    }
    if (hp.failed) return 0;
    if (small && !hp.open) hp_low_depth(((const gl_view *)d->st.ps.srv[0]->be)->tex);
    return 1;
}

/* The draw is set up for the picture; the target, its size and its blending take the place of the picture. */
static void hp_redirect(r10_device *d)
{
    r10_state *st = &d->st;
    if (!hp.open) hp.picture = view_fbo(st->rtv, 1, NULL);      /* may bind a framebuffer that it makes */
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, hp.fbo);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (!hp.open) {
        static const GLfloat clear[4] = { 0, 0, 0, 1 };
        hp.open = 1;
        hp.view = st->rtv[0];
        hp.res = hp.view->res;
        hp.scene_res = st->ps.srv[0]->res;
        hp.scene = ((const gl_view *)st->ps.srv[0]->be)->tex;
        glClearBufferfv(GL_COLOR, 0, clear);
    }
    glBlendFuncSeparatei(0, GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE_MINUS_SRC_ALPHA);
    glViewport(0, 0, (GLsizei)hp.sw, (GLsizei)hp.sh);
    if (hp.low_tex) gles_bind_texture_sampler(0, GL_TEXTURE_2D, hp.low_tex, 0, 1, 1);     /* t0: the small scene depth */
    bound_fbo = 0xFFFFFFFFu;
    applied.valid = 0;
    hp.dirty = 1;
    ++hp.draws;
}
#endif
