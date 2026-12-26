/* The game's own interface at the size of the window, the 3D scene at the render scale (CRYO_UI_FULL, port option ui_full, default on).
 * The game believes that the back buffer has the render scale's size and draws its menus, texts and subtitles there with one pair of shaders, without depth.
 * The first such draw after the last scene event of the frame scales the back buffer up into a texture of the window's size; from then on those draws go
 * there with a scaled viewport, and present shows that texture. Everything else that touches the back buffer scales the picture down into it again first
 * (uf_leave), so a wrong guess costs sharpness for one frame and nothing else. The guess: a frame ends with the same scene events as the one before it.
 * A frame without interface draws costs nothing. */
#ifndef R10_UIFULL_H
#define R10_UIFULL_H
#define UF_PS 0xF87B63AAu
#define UF_VS 0x2358A48Au
enum { UF_DRAW = 1, UF_READ, UF_COPY, UF_CLEAR };
static struct {
    int asked, enabled, on, failed;
    GLuint tex, fbo, program; GLint rect;
    int32_t w, h;                       /* of the texture */
    int32_t want_w, want_h;             /* the picture in the window, from the last present */
    r10_resource *bb;
    uint64_t last, before, prev_last, prev_before;      /* scene events of this frame and of the one before */
    unsigned frames, full, left, refused, draws, small; int refused_now;
} uf;

extern float cryo_port_option(int option); /* android/host/cryo_port_options.h, 4 = CRYO_OPTION_UI_FULL */
static int uf_enabled(void)
{
    static const char *env;
    if (!uf.asked) env = getenv("CRYO_UI_FULL");
    /* The menu switches it while the game runs: never in the middle of a frame that already draws at the window's size. */
    if (!uf.asked || !uf.on) {
        int enabled = env ? atoi(env) != 0 : cryo_port_option(4) >= .5f;
        if (!uf.asked || enabled != uf.enabled) R10_LOG("GLES: interface at the window's size %s", enabled ? "on" : "off");
        uf.enabled = enabled;
        uf.asked = 1;
    }
    return uf.enabled && !uf.failed;
}
static void uf_event(unsigned kind, uint32_t what)
{
    const uint64_t key = (uint64_t)kind << 32 | what;
    if (key != uf.last) { uf.before = uf.last; uf.last = key; }
}
static int uf_target(const r10_state *st) { return uf.on && st->rtv_count && st->rtv[0] && st->rtv[0]->res == uf.bb; }
static GLuint uf_fbo(const r10_state *st) { return uf_target(st) ? uf.fbo : 0; }

/* A draw of the interface: its shaders, only the back buffer as target, no depth or stencil, and no picture of the scene as input. */
static int uf_is_ui(const r10_state *st)
{
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    if (st->rtv_count != 1 || !st->ps.shader || !st->vs.shader || (uint32_t)st->ps.shader->hash != UF_PS || (uint32_t)st->vs.shader->hash != UF_VS ||
        z->depth_enable || z->stencil_enable) return 0;
    for (int i = 0; i < 4; ++i) if (st->ps.srv[i] && st->ps.srv[i]->res && (st->ps.srv[i]->res->desc.bind & D3D10_BIND_RENDER_TARGET)) return 0;
    return 1;
}

/* One picture over a whole target, all four channels as they are. */
static void uf_quad(r10_device *d, GLuint from, GLuint fbo, int32_t w, int32_t h)
{
    const GLenum color = GL_COLOR_ATTACHMENT0;
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    bound_fbo = 0xFFFFFFFFu;
    applied.valid = 0;
    glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 1, &color);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE);
    glDisablei(GL_BLEND, 0);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    if (clip_on) glDisable(GL_CLIP_DISTANCE0_EXT);
    glViewport(0, 0, w, h);
    gles_bind_texture_sampler(0, GL_TEXTURE_2D, from, 0, 1, 1);
    gles_active_texture(GL_TEXTURE0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindVertexArray(vao);
    gles_use_program(uf.program);
    glUniform4f(uf.rect, 0, 1, 1, -1);          /* present_vs flips the picture for the window; here it stays as it is */
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (clip_on) glEnable(GL_CLIP_DISTANCE0_EXT);
    d->st.dirty = R10_DIRTY_ALL;
}

static int uf_make(void)
{
    static const char fs_text[] =
        "#version 320 es\nprecision highp float;\nin vec2 uv;\nlayout(binding = 0) uniform highp sampler2D image;\nuniform vec4 rect;\n"
        "layout(location = 0) out vec4 color;\nvoid main() { color = texture(image, rect.xy + uv * rect.zw); }\n";
    if (!uf.program) {
        GLuint fs = compile(GL_FRAGMENT_SHADER, fs_text, "interface scale");
        uf.program = fs ? link(present_vs, fs, "interface scale") : 0;
        if (!uf.program) { uf.failed = 1; return 0; }
        uf.rect = glGetUniformLocation(uf.program, "rect");
    }
    if (uf.tex && uf.w == uf.want_w && uf.h == uf.want_h) return 1;
    gles_invalidate_textures();
    if (uf.tex) { glDeleteFramebuffers(1, &uf.fbo); glDeleteTextures(1, &uf.tex); }
    uf.w = uf.want_w; uf.h = uf.want_h;
    glGenTextures(1, &uf.tex);
    glBindTexture(GL_TEXTURE_2D, uf.tex);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, uf.w, uf.h);
    glGenFramebuffers(1, &uf.fbo);
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, uf.fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, uf.tex, 0);
    bound_fbo = 0xFFFFFFFFu;
    const GLenum status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    R10_LOG("GLES: interface picture %dx%d status %04X", (int)uf.w, (int)uf.h, status);
    if (status != GL_FRAMEBUFFER_COMPLETE) { uf.failed = 1; return 0; }
    return 1;
}

static void uf_enter(r10_device *d, r10_resource *bb)
{
    hp_flush(d);
    ld_break(d, LD_R_CLEAR);
    lc_sync(d, bb);
    gl_current();
    if (!uf_make()) { d->st.dirty = R10_DIRTY_ALL; return; }
    uf_quad(d, res_be(bb)->id, uf.fbo, uf.w, uf.h);
    uf.bb = bb; uf.on = 1;
}
/* Something else needs the back buffer: the picture goes back into it. */
static void uf_leave(r10_device *d)
{
    r10_resource *bb = uf.bb;
    if (!uf.on) return;
    uf.on = 0; ++uf.left;
    d->st.dirty = R10_DIRTY_ALL;
    if (d->backbuffer != bb || !bb->be) return;
    hp_flush(d);
    ld_break(d, LD_R_CLEAR);
    lc_sync(d, bb);
    gl_current();
    GLuint colour = res_be(bb)->id; int zero = 0; GLenum target = GL_TEXTURE_2D;
    uf_quad(d, uf.tex, fbo_for(&colour, &zero, &zero, &target, 1, 0, 0, 0, GL_TEXTURE_2D, 0), (int32_t)bb->desc.width, (int32_t)bb->desc.height);
}

/* Before a draw: 1 when it goes into the full size picture. */
static int uf_draw(r10_device *d)
{
    r10_state *st = &d->st;
    if (!uf_enabled()) return 0;
    r10_resource *bb = d->backbuffer, *to = st->rtv_count && st->rtv[0] ? st->rtv[0]->res : NULL;
    if (uf.on && uf.bb != bb) { uf.on = 0; st->dirty = R10_DIRTY_ALL; }
    if (!bb) return 0;
    if (to == bb && uf_is_ui(st)) {
        ++uf.draws;
        if (uf.on) return 1;
        if (uf.want_w <= (int32_t)bb->desc.width || uf.want_h <= (int32_t)bb->desc.height || d->frame == 120) { ++uf.small; return 0; }  /* frame 120: the readback of present */
        if (uf.last != uf.prev_last || uf.before != uf.prev_before) { uf.refused_now = 1; ++uf.small; return 0; }
        uf_enter(d, bb);
        if (!uf.on) ++uf.small;
        return uf.on;
    }
    if (to == bb) { uf_event(UF_DRAW, st->ps.shader ? (uint32_t)st->ps.shader->hash : 0); uf_leave(d); }
    else if (lc_reads(&st->ps, bb)) { uf_event(UF_READ, st->ps.shader ? (uint32_t)st->ps.shader->hash : 0); uf_leave(d); }
    return 0;
}
static void uf_copy(r10_device *d, const r10_resource *dst, const r10_resource *src)
{
    if (!uf_enabled() || !d->backbuffer || (dst != d->backbuffer && src != d->backbuffer)) return;
    uf_event(UF_COPY, dst == d->backbuffer);
    uf_leave(d);
}
static void uf_clear(r10_device *d, const r10_view *v)
{
    if (!uf_enabled() || !d->backbuffer || v->res != d->backbuffer) return;
    uf_event(UF_CLEAR, 0);
    if (uf.on) { uf.on = 0; d->st.dirty = R10_DIRTY_ALL; bound_fbo = 0xFFFFFFFFu; }
}

static int32_t uf_x(int32_t x) { return (int32_t)(((int64_t)x * uf.w * 2 + uf.bb->desc.width) / (2 * (int64_t)uf.bb->desc.width)); }
static int32_t uf_y(int32_t y) { return (int32_t)(((int64_t)y * uf.h * 2 + uf.bb->desc.height) / (2 * (int64_t)uf.bb->desc.height)); }
static void uf_viewport(const r10_viewport *v)
{
    const int32_t x = uf_x((int32_t)v->x), y = uf_y((int32_t)v->y);
    glViewport(x, y, uf_x((int32_t)v->x + (int32_t)v->w) - x, uf_y((int32_t)v->y + (int32_t)v->h) - y);
}
static void uf_scissor(const r10_rect *s)
{
    const int32_t x = uf_x(s->l), y = uf_y(s->t);
    glScissor(x, y, uf_x(s->r) - x, uf_y(s->b) - y);
}

/* At present: the picture for the window, 0 for the back buffer itself. The window's picture is vw x vh this time. */
static GLuint uf_present(r10_device *d, int32_t vw, int32_t vh)
{
    const GLuint tex = uf.on && uf.bb == d->backbuffer ? uf.tex : 0;
    if (!uf_enabled()) return 0;
    uf.want_w = vw; uf.want_h = vh;
    uf.full += tex != 0; uf.refused += uf.refused_now; uf.refused_now = 0;
    uf.prev_last = uf.last; uf.prev_before = uf.before; uf.last = uf.before = 0;
    if (uf.on) { uf.on = 0; d->st.dirty = R10_DIRTY_ALL; }
    if (++uf.frames == 600) {
        if (uf.draws) R10_LOG("GLES: interface 600 frames: full size %u, guess late %u, scaled back %u, draws %u, of them small %u, last events %llx %llx", uf.full, uf.refused, uf.left,
                              uf.draws, uf.small, (unsigned long long)uf.prev_last, (unsigned long long)uf.prev_before);
        uf.frames = uf.full = uf.refused = uf.left = uf.draws = uf.small = 0;
    }
    return tex;
}
#endif
