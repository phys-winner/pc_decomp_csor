/* Light at half the width and height (game default 500 render-target lines, 300 on phones below 3.5 GB; CRYO_GLES_LIGHTHALF is a test override: 0 off, 1 means 1000 lines).
 *
 * The light surfaces are a quarter of the GPU time at render scale 0.5, and four times that at 1.0. The game adds the light of all lamps up in accumulators
 * before it goes over the picture. Here these accumulators and the temporary target T (r10_lightdirect.h) have half the width and height, so a
 * light costs a quarter; edges, textures, fog and particles stay as they are. What changes: detail that comes from the light alone (relief of the normal
 * maps, edges of shadows) is as fine as at half the render scale.
 *
 * - Which textures: T and the targets of the light quads, the depth buffer of the light surfaces, and the target of the first draws that fill that
 *   depth buffer (the scene depth packed in a colour). Learned in one frame, the same in the next: they get new storage between two frames.
 * - The surfaces compare depth with EQUAL, so the half size needs its own depth buffer with the same surfaces in it. The draws of the depth pass are recorded
 *   by the GL thread and run again into the small depth buffer (`twin`) when the pass ends (glq_capture). Everything they need must be in the
 *   recording, so all state is sent again before it starts.
 * - Framebuffers with a half size target are marked (glq_half_mark): viewports and scissors given for the full size are halved for them.
 * - Shadow volumes and stencil clears between the lights go to the twin alone; the stencil of the real buffer is stale then (`stale`), and a full size draw that
 *   tests it turns the whole thing off again.
 * - The two shaders that bring the light over the picture take the four small texels whose depth is like the one of the pixel (frag_light_text). */
#ifndef R10_LIGHTHALF_H
#define R10_LIGHTHALF_H

enum { LH_TARGETS = 10, LH_TALL = 1000, LH_IMAGE = 40, LH_SCENE = 41, LH_LOW = 42 };
#define LH_OVER UINT64_C(0x320635b294867725)
static struct {
    r10_resource *t[LH_TARGETS]; int n;         /* T and accumulators of this frame */
    r10_resource *was[LH_TARGETS]; int was_n;   /* and of the last one */
    r10_resource *d, *color;                    /* depth buffer of the lights, packed scene depth */
    r10_resource *zd, *zc;                      /* the depth buffer cleared last, and the target of the first draw into it */
    r10_resource *half_d, *half_color;          /* what the twin stands for; NULL: off */
    uint32_t w, h;
    GLuint depth_tex, low_tex, fbo, volume_fbo, clear_program;
    int failed, capture, clear, mirrored, stale, volume;
    float clear_depth, clear_color[4]; int clear_stencil;
    GLuint marks[64]; int marks_n;
    unsigned replays, volumes, lights, frames;
} lh;
static uint32_t lh_epoch = 1;       /* a program whose uniforms were sent before this gets them again */

extern int cryo_light_half_lines(void) __attribute__((weak));   /* host: the in-game Graphics option */
static int lh_lines(void)
{
    if (caps.minor < 2) return 0;
    static int env_checked, env_present, env_value;
    if (!env_checked) {
        const char *e = getenv("CRYO_GLES_LIGHTHALF");
        if (e) { env_present = 1; env_value = atoi(e); }
        env_checked = 1;
    }
    int option = env_present ? env_value : cryo_light_half_lines ? cryo_light_half_lines() : 500;
    /* Phones below 3.5 GB start with render scale 40 % (LauncherHooks.firstStart): 432 lines, below the 500 of the game option. With the light
     * at full size there 40 % was slower than 50 % (Mali-G51, bios90: 144 against 95 ms; 76 with the light at half size). */
    if (!env_present && option == 500 && low_memory()) option = 300;
    const int f = ab_pick(AB_LIGHTHALF, option);
    return f <= 0 ? 0 : f == 1 ? LH_TALL : f;
}

static void lh_mark(GLuint fbo)
{
    for (int i = 0; i < lh.marks_n; ++i) if (lh.marks[i] == fbo) return;
    if (lh.marks_n == 64) { lh.failed = 1; return; }
    lh.marks[lh.marks_n++] = fbo;
    glq_half_mark(fbo, 1);
}
static void lh_unmark(GLuint fbo)       /* deleted */
{
    for (int i = 0; i < lh.marks_n; ++i) if (lh.marks[i] == fbo) { lh.marks[i] = lh.marks[--lh.marks_n]; glq_half_mark(fbo, 0); return; }
}

static int lh_same(const r10_resource *a, const r10_resource *b) { return a->desc.width == b->desc.width && a->desc.height == b->desc.height; }

static void lh_off(r10_device *d, const char *why)
{
    if (!lh.half_d) return;
    R10_LOG("GLES: light at full size again: %s (replays %u, volumes %u, lights %u)", why, lh.replays, lh.volumes, lh.lights);
    if (lh.capture) { glq_capture(0); lh.capture = 0; }
    for (int i = 0; i < lh.was_n; ++i) {
        gl_res *g = res_be(lh.was[i]);
        if (!g || !g->half) continue;
        g->half = 0;
        ld_forget(d, lh.was[i]);
        gles_resource_store(d, lh.was[i]);
        g->ld_alpha = 0;
    }
    gles_invalidate_textures();
    lh_unmark(lh.fbo); lh_unmark(lh.volume_fbo);      /* GL gives the names out again */
    glDeleteFramebuffers(1, &lh.fbo); glDeleteFramebuffers(1, &lh.volume_fbo);
    glDeleteTextures(1, &lh.depth_tex); glDeleteTextures(1, &lh.low_tex);
    lh.half_d = lh.half_color = NULL;
    lh.was_n = lh.n = lh.mirrored = lh.stale = lh.volume = 0;
    bound_fbo = 0xFFFFFFFFu;
    d->st.dirty = R10_DIRTY_ALL;
}

/* One of the textures is deleted. */
static void lh_forget(r10_device *d, r10_resource *r)
{
    int uses = r == lh.half_d || r == lh.half_color;
    for (int i = 0; i < lh.was_n; ++i) uses |= lh.was[i] == r && lh.half_d;
    if (uses) lh_off(d, "a target is deleted");
    for (int i = 0; i < lh.was_n; ++i) if (lh.was[i] == r) lh.was[i--] = lh.was[--lh.was_n];
    for (int i = 0; i < lh.n; ++i) if (lh.t[i] == r) lh.t[i--] = lh.t[--lh.n];
    if (lh.d == r) lh.d = NULL;
    if (lh.color == r) lh.color = NULL;
    if (lh.zd == r || lh.zc == r) lh.zd = lh.zc = NULL;
}

static GLuint lh_texture(GLenum format, uint32_t w, uint32_t h, GLenum filter)
{
    GLuint tex;
    glGenTextures(1, &tex);
    gles_active_texture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    gles_invalidate_textures();
    glTexStorage2D(GL_TEXTURE_2D, 1, format, (GLsizei)w, (GLsizei)h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, (GLint)filter);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return tex;
}

static void lh_shrink(r10_device *d, r10_resource *r)
{
    gl_res *g = res_be(r);
    const uint32_t w = r->desc.width, h = r->desc.height;
    ld_forget(d, r);
    r->desc.width = (w + 1) / 2; r->desc.height = (h + 1) / 2;
    gles_resource_store(d, r);
    r->desc.width = w; r->desc.height = h;
    g->half = 1;
    g->ld_alpha = 0;
    gles_active_texture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g->id);
    gles_invalidate_textures();
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static int lh_plain(const r10_resource *r, int color)
{
    const gl_res *g = r ? res_be((r10_resource *)r) : NULL;
    return g && g->id && g->target == GL_TEXTURE_2D && r->desc.mips == 1 && !r->is_backbuffer && (color ? r->desc.format == 28 : r->fmt->stencil);
}

/* Between two frames. */
static void lh_frame(r10_device *d)
{
    if (lh.capture) { glq_capture(0); lh.capture = 0; }
    lh.volume = 0;
    const int lines = lh_lines();
    if (!lines && !lh.half_d) { lh.n = 0; return; }
    if (lh.half_d && (!lines || lh.failed)) lh_off(d, lh.failed ? "it does not fit" : "switched off");
    if (!lines || lh.failed) { lh.n = 0; return; }
    if (lh.half_d) {
        for (int i = 0; i < lh.n && !lh.failed; ++i) {
            gl_res *g = res_be(lh.t[i]);
            if (g->half) continue;
            if (!lh_plain(lh.t[i], 1) || !lh_same(lh.t[i], lh.half_d) || lh.was_n == LH_TARGETS) { lh.failed = 1; continue; }
            lh_shrink(d, lh.t[i]);
            lh.was[lh.was_n++] = lh.t[i];
            bound_fbo = 0xFFFFFFFFu; d->st.dirty = R10_DIRTY_ALL;
        }
        if (++lh.frames == 600) { R10_LOG("GLES: light at half size, 600 frames: replays %u, volumes %u, lights %u, targets %d", lh.replays, lh.volumes, lh.lights, lh.was_n); lh.frames = lh.replays = lh.volumes = lh.lights = 0; }
        lh.n = 0;
        return;
    }
    int ready = lh.d && lh.color && lh.n >= 3 && lh.n == lh.was_n && glq_active && caps.buffer_storage && !gpustats_on() && !ts_enabled() && !d->tracing;
    for (int i = 0; i < lh.n && ready; ++i) ready = lh.t[i] == lh.was[i] && lh_plain(lh.t[i], 1) && lh_same(lh.t[i], lh.d);
    ready = ready && lh_plain(lh.color, 1) && lh_plain(lh.d, 0) && lh_same(lh.color, lh.d) && (int)lh.d->desc.height >= lines;
    if (ready) {
        lh.w = lh.d->desc.width; lh.h = lh.d->desc.height;
        const uint32_t w = (lh.w + 1) / 2, h = (lh.h + 1) / 2;
        if (!lh.clear_program) lh.clear_program = link(present_vs, null_fragment, "small depth clear");
        lh.depth_tex = lh_texture(res_be(lh.d)->internal, w, h, GL_NEAREST);
        lh.low_tex = lh_texture(GL_RGBA8, w, h, GL_NEAREST);
        glGenFramebuffers(1, &lh.fbo); glGenFramebuffers(1, &lh.volume_fbo);
        GLenum status[2];
        for (int i = 0; i < 2; ++i) {
            const GLenum buffer = i ? GL_NONE : GL_COLOR_ATTACHMENT0;
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, i ? lh.volume_fbo : lh.fbo);
            if (!i) glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, lh.low_tex, 0);
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, lh.depth_tex, 0);
            glDrawBuffers(1, &buffer);
            status[i] = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
        }
        lh_mark(lh.fbo); lh_mark(lh.volume_fbo);
        lh.half_d = lh.d; lh.half_color = lh.color;
        lh.mirrored = lh.stale = 0; lh.clear = 0;
        lh.frames = lh.replays = lh.volumes = lh.lights = 0;
        for (int i = 0; i < lh.n; ++i) lh_shrink(d, lh.t[i]);
        bound_fbo = 0xFFFFFFFFu; applied.valid = 0; d->st.dirty = R10_DIRTY_ALL;
        if (status[0] != GL_FRAMEBUFFER_COMPLETE || status[1] != GL_FRAMEBUFFER_COMPLETE || !lh.clear_program) lh.failed = 1;
        R10_LOG("GLES: light at half size: %d targets of %ux%u, framebuffers %04X %04X%s", lh.n, w, h, status[0], status[1], lh.failed ? ", failed" : "");
    }
    memcpy(lh.was, lh.t, sizeof lh.was); lh.was_n = lh.n;
    lh.n = 0;
}

typedef struct { GLuint fbo, program, vao; GLsizei w, h; float depth, color[4]; int stencil, clip; } lh_clear_cmd;
/* GL thread. The recording that runs next sends all state again. A triangle, not a driver clear: see clear_depth_by_quad. */
static void lh_run_clear(void *p)
{
    const lh_clear_cmd *c = p;
    const GLenum all[] = { GL_COLOR_ATTACHMENT0, GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT };
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, c->fbo);
    glDisable(GL_SCISSOR_TEST);
    glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 3, all);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearBufferfv(GL_COLOR, 0, c->color);
    glColorMaski(0, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    if (c->clip) glDisable(GL_CLIP_DISTANCE0_EXT);
    glDisablei(GL_BLEND, 0);
    glDisable(GL_CULL_FACE); glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE); glDisable(GL_POLYGON_OFFSET_FILL);
    glEnable(GL_DEPTH_TEST); glDepthFunc(GL_ALWAYS); glDepthMask(GL_TRUE);
    glEnable(GL_STENCIL_TEST); glStencilMask(255); glStencilFunc(GL_ALWAYS, c->stencil, 255); glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glViewport(0, 0, c->w, c->h); glDepthRangef(c->depth, c->depth);
    glBindVertexArray(c->vao); glUseProgram(c->program);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

/* The depth pass ends: the same surfaces go into the small depth buffer. The GL state is then the one after the last recorded draw, as the renderer knows it. */
static void lh_replay(r10_device *d)
{
    glq_capture(0);
    lh.capture = 0;
    if (lh.clear) {
        lh_clear_cmd c = { lh.fbo, lh.clear_program, vao, (GLsizei)lh.w, (GLsizei)lh.h, lh.clear_depth, { lh.clear_color[0], lh.clear_color[1], lh.clear_color[2], lh.clear_color[3] }, lh.clear_stencil, caps.clip_distance };
        glq_run_async(lh_run_clear, &c, (uint32_t)sizeof c);
        lh.clear = 0;
    }
    glq_capture_replay(lh.fbo);
    ++lh.replays;
    lh.mirrored = 1;
    bound_fbo = 0xFFFFFFFFu;
    d->st.dirty |= R10_DIRTY_TARGETS;
}

/* A clear of a depth buffer: 1 when it went to the small one alone. */
static int clear_stencil_preserving_depth(r10_view *v, uint8_t stencil);
static int lh_clear_dsv(r10_device *d, r10_view *v, uint32_t flags, float depth, uint8_t stencil)
{
    if (!lh_lines() && !lh.half_d) return 0;
    if (flags & D3D10_CLEAR_DEPTH) { lh.zd = v->res; lh.zc = NULL; }
    if (!lh.half_d || v->res != lh.half_d) return 0;
    if (lh.capture) lh_replay(d);
    if (flags & D3D10_CLEAR_DEPTH) {
        lh.clear = 1; lh.clear_depth = depth; lh.mirrored = lh.stale = 0;
        if (flags & D3D10_CLEAR_STENCIL) lh.clear_stencil = stencil;
        return 0;
    }
    if (!lh.mirrored) { lh.clear_stencil = stencil; return 0; }
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, lh.volume_fbo);
    bound_fbo = 0xFFFFFFFFu;
    clear_prepare();
    glDepthMask(GL_TRUE);
    glStencilMask(0xFF);
    clear_stencil_preserving_depth(v, stencil);
    lh.stale = 1;
    d->st.dirty |= R10_DIRTY_TARGETS | R10_DIRTY_SCISSOR | R10_DIRTY_VIEWPORT;
    return 1;
}
static void lh_clear_rtv(const r10_view *v, const float color[4]) { if (lh.half_d && v->res == lh.half_color) memcpy(lh.clear_color, color, sizeof lh.clear_color); }

/* A copy between a small target and a full one cannot be a copy. */
static void lh_copy(r10_device *d, r10_resource *a, r10_resource *b)
{
    if (!lh.half_d || a->desc.dim == R10_DIM_BUFFER || b->desc.dim == R10_DIM_BUFFER) return;
    if (res_be(a)->half || res_be(b)->half || a == lh.half_d || b == lh.half_d) { lh.failed = 1; lh_off(d, "a target of the lights is copied"); }
}

static GLuint lh_volume_fbo(void) { return lh.half_d && lh.volume ? lh.volume_fbo : 0; }
static int lh_is_half(const r10_view *v) { return v && v->res && v->res->be && res_be(v->res)->half; }

/* Before every draw, before anything of it is set up. */
static void lh_draw(r10_device *d, r10_shader *ps)
{
    r10_state *st = &d->st;
    if (!lh.half_d && !lh_lines()) return;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    r10_view *to = st->rtv_count ? st->rtv[0] : NULL;
    const int writes = st->dsv && z->depth_enable && z->depth_write_mask;
    if (writes && to && st->dsv->res == lh.zd && !lh.zc) lh.zc = to->res;
    if (!lh.half_d) {       /* learn */
        const int quad = ld_quad(st, ps);
        if (quad && ld.t) {
            r10_resource *r[2] = { ld.t, to->res };
            for (int k = 0; k < 2; ++k) {
                int i = 0;
                while (i < lh.n && lh.t[i] != r[k]) ++i;
                if (i == lh.n && i < LH_TARGETS) lh.t[lh.n++] = r[k];
            }
        } else if (to && ld.t && to->res == ld.t && st->dsv && st->dsv->res == lh.zd) { lh.d = lh.zd; lh.color = lh.zc; }
        return;
    }
    const int ours = st->dsv && st->dsv->res == lh.half_d;
    if (ours && writes && to && to->res == lh.half_color && st->rtv_count == 1) {       /* also a second time, after some lights */
        if (!lh.capture) {      /* everything the first draw needs is sent again and recorded */
            gles_shadow_reset();
            applied.valid = 0;
            clip_on = -1;
            for (GLuint i = 0; i < 16; ++i) glDisableVertexAttribArray(i);
            enabled_attribs = 0;
            ++lh_epoch;
            st->dirty = R10_DIRTY_ALL;
            glq_capture(2);
            lh.capture = 1;
        }
        return;
    }
    if (lh.capture) lh_replay(d);
    const int stencil = ours && z->stencil_enable;
    const int volume = stencil && z->depth_enable && !z->depth_write_mask && lh.mirrored && (!to || !(b->mask[0] & 15));
    if (volume != lh.volume) { st->dirty |= R10_DIRTY_TARGETS; lh.volume = volume; }
    if (volume) { lh.stale = 1; ++lh.volumes; return; }
    if (lh_is_half(to)) {
        ++lh.lights;
        if (!lh.failed && st->dsv && (!ours || !lh.mirrored) && (z->depth_enable || z->stencil_enable)) { R10_LOG("GLES: light at half size: a light without the small depth, ps %016llx", ps ? (unsigned long long)ps->hash : 0ull); lh.failed = 1; }
    } else {
        if (ld_quad(st, ps) && lh.n < LH_TARGETS) lh.t[lh.n++] = to->res;      /* a new accumulator: small from the next frame on */
        if (stencil && lh.stale && !lh.failed && (z->front.func != 8 || z->back.func != 8)) {
            R10_LOG("GLES: light at half size: ps %016llx tests the stencil at full size", ps ? (unsigned long long)ps->hash : 0ull);
            lh.failed = 1;
        }
    }
}

/* The depth buffer that goes with these targets: the small one when a target is small. */
static GLuint lh_depth(r10_view **rtv, uint32_t count, const r10_view *dsv, GLuint tex, int *half)
{
    for (uint32_t i = 0; i < count; ++i) *half |= lh_is_half(rtv[i]);
    return *half && dsv && dsv->res == lh.half_d ? lh.depth_tex : tex;
}

/* Does this draw bring light over the full size picture? */
static int lh_over(const r10_state *st, const r10_shader *ps)
{
    return lh.half_d && ps && (ps->hash == LH_OVER || ps->hash == LD_QUAD2) && lh_is_half(st->ps.srv[0]) && st->rtv_count && st->rtv[0] && !lh_is_half(st->rtv[0]);
}
static void lh_bind_over(const r10_state *st)
{
    gles_bind_texture_sampler(LH_IMAGE, GL_TEXTURE_2D, res_be(st->ps.srv[0]->res)->id, 0, 1, 1);
    gles_bind_texture_sampler(LH_SCENE, GL_TEXTURE_2D, res_be(lh.half_color)->id, 0, 1, 1);
    gles_bind_texture_sampler(LH_LOW, GL_TEXTURE_2D, lh.low_tex, 0, 1, 1);
}
#endif
