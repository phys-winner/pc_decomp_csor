/* Lights drawn straight into the light accumulators (CRYO_GLES_LIGHTDIRECT).
 *
 * For every light the game clears a temporary target T, draws the lit surfaces into T (blending off, depth EQUAL),
 * and then adds T to two accumulators with two quads that cover the light's rectangle on the screen:
 *   quad 1, ps a4470d3c2aa1ede2: A0 += vec4(T.a * colour, 1)      quad 2, ps df7a0491f87b63aa: A1 += T * vertex colour * (2, 2, 2, 1)
 * The 2 is in the vertex shader of quad 2 (c02e867f2358a48a). It was missing here up to b75: A1, the light that comes without the albedo (highlights, glittering ice), had half its strength.
 * Checked on a frame dump: `colour` is half the light colour in the constants of the surface
 * draws, the four vertices of quad 2 have one colour (white or 808080), no pixel of T is written twice for one light, only the quads read T.
 * So a surface draw with two outputs and additive blending gives the same sum without T and without the quads;
 * the scale of output 1 (white means 2, more than a blend constant can be) is a uniform that is filled in with the quads.
 *
 * The accumulators are known only when the quads come, after the surface draws. The GL commands of a light are
 * therefore held in the command queue (glq_hold_*). As recorded they are right without any change: the draws go to
 * T through a framebuffer that has T as its second output, and the quads follow. When both quads have come and
 * everything fits, the framebuffer and the scissor are rewritten and the clear and the quads are dropped.
 * Whatever does not fit, and any wait for the GL thread, lets the commands go as recorded.
 *
 * Bits: 1 direct lights; 2 no shading outside the light's radius; 4 test only: no light quads at all;
 * 8 a fragment whose T would round to 0 in 8 bits is dropped, not blended (the accumulator's alpha is 1 already); with 2 the exit outside the
 * radius drops too, and leaves a margin for the pixels of a group of four that still need a texture level;
 * 16 test only: the rectangle and colour of every light in one frame of 200; 32 test only: direct lights ignore the rectangle of their quads;
 * 64 test only: no stencil shadow volumes.
 *
 * CRYO_GLES_LIGHTOPTS (default 3), more lights for the direct path:
 * 1 the alpha of the accumulator is not known to be 1 (the first light of each pair): quad 1 would make it 1 in its rectangle, a clear
 *   of alpha alone in the same rectangle and framebuffer does that;
 * 2 surface shaders without a light position (the sun: its colour comes from the vertex shader). `colour` is then taken from the constants of
 *   quad 1, which come after the draws: a uniform that is filled in when the light is resolved. Only draws with depth EQUAL;
 * 4 one framebuffer for all accumulators. The lights change between two or three pairs (surface, ice, ...), and each change ends a pass of the
 *   GPU. The framebuffer holds every pair that the last frame used, the shader writes the same to all of them, and the colour masks choose the pair.
 *   The framebuffer of a dropped quad 1 is not bound either: nothing comes between two lights. */
static int lc_pending(const r10_resource *r, float colour[4]);      /* r10_lazycopy.h: a clear that waits for its first draw */
static void lc_cleared(const r10_resource *r);
static void ly_open(r10_device *d);      /* r10_layers.h */
static void ly_close(r10_device *d, r10_resource *a0, r10_resource *a1, GLuint fbo, const r10_view *dsv);
static void ly_broken(r10_device *d);
static int ly_keeping(void);
static int ly_pairs(void);
#define LD_FBO 0xFFFFFFFEu      /* bound_fbo while the recorded framebuffer of a light is bound */
#define LD_BINDS 24
#define LD_QUAD1 UINT64_C(0xa4470d3c2aa1ede2)
#define LD_QUAD2 UINT64_C(0xdf7a0491f87b63aa)
typedef struct { GLuint fbo; GLint x, y, w, h; GLfloat factor[4]; int alpha, first; int clear; GLfloat colour[2][4]; } ld_bind_cmd;     /* alpha: make the alpha of output `first` 1 first; clear: outputs 0 and 1 before that (r10_lazycopy.h) */
typedef struct { int skip, scissor, mask; GLfloat colour[4]; } ld_late_cmd;      /* the clear of an accumulator that quad 1 needs when it is not dropped */
typedef struct { int skip; GLuint fbo; } ld_clear_cmd;
typedef struct ld_color_cmd { GLuint program; GLint loc, scale_loc; float color[3], scale[3]; struct ld_color_cmd *before; } ld_color_cmd;     /* scale: of output 1, as recorded 1 */
typedef struct ld_mask_cmd { uint32_t bits; struct ld_mask_cmd *before; } ld_mask_cmd;
typedef struct { r10_resource *res[2]; gl_view gv[2]; r10_view view[2]; } ld_pair;     /* copies: a view may be gone before the resource */
#define LD_PAIRS 3
#define LD_COLOR "cryo_light_color"
#define LD_SCALE "cryo_light_scale"
#define LD_ANY (-2)             /* gl_shader.ld_k: `colour` comes from quad 1 */
typedef struct { int skip; GLenum mode; GLsizei count; GLenum type; uintptr_t offset; GLsizei instances; GLint base; } ld_draw_cmd;

static struct {
    r10_resource *t;            /* the temporary target, learned from quad 1 */
    int held, stale;            /* stale: the last light skipped T */
    int draws, binds, quad_now, touched, set_alpha;
    ld_bind_cmd *bind[LD_BINDS];
    ld_clear_cmd *clear;
    ld_draw_cmd *quad; ld_clear_cmd *quad_fbo; ld_late_cmd *late; int late_asked;
    ld_color_cmd *colors; GLuint color_program; float quad_color[3];
    ld_mask_cmd *masks;
    ld_pair set[LD_PAIRS], seen[LD_PAIRS];      /* accumulators of the last frame, and of this one so far */
    int set_n, seen_n;
    float color[3]; int has_color;
    r10_view *tv, *dsv, *a0;
    int rect[4];
    unsigned groups, direct, alphas, suns, joined, reason[10], frames;
} ld;
enum { LD_R_SYNC, LD_R_OTHER, LD_R_SHADER, LD_R_STATE, LD_R_COLOR, LD_R_ALPHA, LD_R_RECT, LD_R_QUAD2, LD_R_COPY, LD_R_CLEAR };

static int ld_flags(void)
{
    if (caps.minor < 2) return 0;
    static int f = -1;
    if (f < 0) {
        const char *e = getenv("CRYO_GLES_LIGHTDIRECT");
        f = e ? atoi(e) : 1;
        if (caps.max_draw_buffers < 2 || ts_enabled()) f = 0;
        R10_LOG("GLES: lightdirect flags %d", f);
    }
    return ab_pick(AB_LIGHTDIRECT, f);
}

static int ld_opts(void)
{
    static int f = -1;
    if (f < 0) {
        const char *e = getenv("CRYO_GLES_LIGHTOPTS");
        f = e ? atoi(e) : 3;                               /* 4 was slower on the phone (r13l7) */
        R10_LOG("GLES: lightopts %d", f);
    }
    return ab_pick(AB_LIGHTOPTS, f);
}

static int ld_outputs(void) { return (ld_opts() & 4) && caps.max_draw_buffers >= 2 * LD_PAIRS ? 2 * LD_PAIRS : 2; }

/* ---- commands, on the GL thread */
static void ld_run_bind(void *p)
{
    const ld_bind_cmd *c = p;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, c->fbo);
    if (c->clear) {
        glDisable(GL_SCISSOR_TEST);
        for (int i = 0; i < 2; ++i) if (c->clear >> i & 1) { glColorMaski((GLuint)i, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE); glClearBufferfv(GL_COLOR, i, c->colour[i]); }
        glEnable(GL_SCISSOR_TEST);
    }
    glScissor(c->x, c->y, c->w, c->h);
    glBlendColor(c->factor[0], c->factor[1], c->factor[2], c->factor[3]);
    if (c->alpha) {         /* ld_bind() cleared applied.valid: the draw sends the colour masks again */
        static const GLfloat one[4] = { 0, 0, 0, 1 };
        glEnable(GL_SCISSOR_TEST);
        glColorMaski((GLuint)c->first, GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
        glClearBufferfv(GL_COLOR, c->first, one);
        glColorMaski((GLuint)c->first, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
}
static void ld_run_late(void *p)
{
    const ld_late_cmd *c = p;
    if (c->skip) return;
    glDisable(GL_SCISSOR_TEST);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearBufferfv(GL_COLOR, 0, c->colour);
    glColorMaski(0, c->mask & 1, c->mask >> 1 & 1, c->mask >> 2 & 1, c->mask >> 3 & 1);
    if (c->scissor) glEnable(GL_SCISSOR_TEST);
}
static void ld_run_fbo(void *p)
{
    const ld_clear_cmd *c = p;
    if (!c->skip) glBindFramebuffer(GL_DRAW_FRAMEBUFFER, c->fbo);
}
static void ld_run_masks(void *p)
{
    const ld_mask_cmd *c = p;
    for (int i = 0; i < 2 * LD_PAIRS; ++i) {
        const GLboolean on = c->bits >> i & 1 ? GL_TRUE : GL_FALSE;
        glColorMaski((GLuint)i, on, on, on, on);
    }
}
static void ld_run_clear(void *p)
{
    const ld_clear_cmd *c = p;
    static const GLfloat zero[4];
    if (c->skip) return;
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, c->fbo);
    glDisable(GL_SCISSOR_TEST);
    glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glClearBufferfv(GL_COLOR, 0, zero);
}
static void ld_run_color(void *p)
{
    const ld_color_cmd *c = p;
    if (c->loc >= 0) glProgramUniform3fv(c->program, c->loc, 1, c->color);
    if (c->scale_loc >= 0) glProgramUniform3fv(c->program, c->scale_loc, 1, c->scale);
}
static void ld_run_draw(void *p)
{
    const ld_draw_cmd *c = p;
    if (!c->skip) glDrawElementsInstancedBaseVertex(c->mode, c->count, c->type, (const void *)c->offset, c->instances, c->base);
}

/* ---- shader variant */
/* Constant register of the light position (w: near radius; next register: colour, far radius), LD_ANY or -1. */
static GLuint ld_fragment(r10_shader *ps)
{
    gl_shader *f = ps ? (gl_shader *)ps->be : NULL;
    if (!f) return 0;
    if (f->ld_k) return f->ld_id;
    f->ld_k = -1;
    char *text = frag_text(shader_text_original(ps->lib), ps->hash, frag_opts());      /* takes the text over */
    if (!text) return 0;
    int in = 0, k = -1;
    for (char *s = text; (s = strstr(s, "(-shader_in[")) != NULL; ++s) {
        int a, b, c, e, used = 0;
        char far_radius[64];
        if (sscanf(s, "(-shader_in[%d].xyz) + vec3(cb0.m[%d].x, cb0.m[%d].y, cb0.m[%d].z)%n", &a, &b, &c, &e, &used) < 4 || !used || b != c || b != e) continue;
        snprintf(far_radius, sizeof far_radius, "(-cb0.m[%d].w) + cb0.m[%d].w", b, b + 1);
        if (!strstr(text, far_radius)) continue;
        in = a; k = b;
        break;
    }
    const int any = k <= 0 && (ld_opts() & 2);
    char *decl = k > 0 || any ? strstr(text, "out vec4 o0;\n") : NULL;
    char *body = decl ? strstr(decl, "void main()") : NULL, *call = body ? strstr(body, "ps_main();") : NULL;
    char *out = call ? (char *)malloc(strlen(text) + 2560) : NULL;
    if (out) {
        char *line = decl;
        while (line > text && line[-1] != '\n') --line;
        char early[320] = "";
        char color[64], more[200] = "";
        if (ld_outputs() > 2) snprintf(more, sizeof more, "ld_o2 = ld_o4 = ld_o0; ld_o3 = ld_o5 = ld_o1;");
        if (any) snprintf(color, sizeof color, LD_COLOR);
        else snprintf(color, sizeof color, "(cb0.m[%d].xyz * 0.5)", k + 1);
        if (any) { }
        else if ((ld_flags() & 10) == 10)
            snprintf(early, sizeof early, "{ float ld_r = length(shader_in[%d].xyz - cb0.m[%d].xyz) / cb0.m[%d].w; "
                     "if (ld_r - 2.0 * (abs(dFdx(ld_r)) + abs(dFdy(ld_r))) > 1.0001) discard; }\n    ", in, k, k + 1);
        else if (ld_flags() & 2)
            snprintf(early, sizeof early, "{ vec3 ld_d = shader_in[%d].xyz - cb0.m[%d].xyz; if (dot(ld_d, ld_d) >= cb0.m[%d].w * cb0.m[%d].w) "
                     "{ ld_o0 = vec4(0.0); ld_o1 = vec4(0.0); %s return; } }\n    ", in, k, k + 1, k + 1, more);
        sprintf(out, "%.*slayout(location = 0) out highp vec4 ld_o0;\nlayout(location = 1) out highp vec4 ld_o1;\n%s%svec4 o0;\n%.*s%sps_main();\n"
                "    ld_o1 = min(max(o0, vec4(0.0)), vec4(1.0));\n%s    ld_o0 = vec4(ld_o1.a * %s, 1.0); ld_o1.rgb *= " LD_SCALE ";%s%s",
                (int)(line - text), text, any ? "uniform highp vec3 " LD_COLOR ";\nuniform highp vec3 " LD_SCALE ";\n" : "uniform highp vec3 " LD_SCALE ";\n",
                *more ? "layout(location = 2) out highp vec4 ld_o2;\nlayout(location = 3) out highp vec4 ld_o3;\nlayout(location = 4) out highp vec4 ld_o4;\nlayout(location = 5) out highp vec4 ld_o5;\n" : "", (int)(call - (decl + 13)), decl + 13, early,
                ld_flags() & 8 ? "    if (all(lessThan(ld_o1, vec4(0.00195)))) discard;\n" : "", color, more, call + 10);
        char what[64];
        snprintf(what, sizeof what, "direct light %016llx", (unsigned long long)ps->hash);
        f->ld_id = compile(GL_FRAGMENT_SHADER, out, what);
        if (f->ld_id) f->ld_k = any ? LD_ANY : k;
        free(out);
    }
    R10_LOG("GLES: direct light shader %016llx register %d %s", (unsigned long long)ps->hash, f->ld_k, f->ld_id ? "ready" : "not used");
    free(text);
    return f->ld_id;
}

/* ---- state checks */
static const float *ld_constants(const r10_stage_state *stage, uint32_t registers)
{
    r10_resource *cb = stage->cb[0];
    if (!cb || cb->desc.width < registers * 16) return NULL;
    gl_res *g = res_be(cb);
    return (const float *)(g->data ? g->data : r10_buffer_shadow(cb));
}

static int ld_additive(const r10_state *st)
{
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    const r10_raster_desc *r = st->raster ? &st->raster->d.raster : &default_raster;
    return b->enable[0] && b->src == 2 && b->dst == 2 && b->op == 1 && b->src_alpha == 2 && b->dst_alpha == 2 && b->op_alpha == 1 &&
        (b->mask[0] & 15) == 15 && !b->alpha_to_coverage && !z->depth_enable && !z->stencil_enable && !r->scissor;
}

/* 1, 2: a light quad that reads T; 0: another draw. */
static int ld_quad(const r10_state *st, const r10_shader *ps)
{
    if (!ps || (ps->hash != LD_QUAD1 && ps->hash != LD_QUAD2) || !st->ps.srv[0] || !st->rtv_count || !st->rtv[0] || !ld_additive(st)) return 0;
    if (ps->hash == LD_QUAD1) { ld.t = st->ps.srv[0]->res; return 1; }
    return st->ps.srv[0]->res == ld.t ? 2 : 0;
}

/* Pixels the quad covers; with `factor` also the colour that all its vertices share. 0: not a plain rectangle. */
static int ld_quad_rect(const r10_state *st, const r10_draw *dr, float *factor, int out[4])
{
    const r10_layout *l = st->layout;
    const float *m = ld_constants(&st->vs, 4);
    if (!l || !m || !st->viewports || !dr->indexed || dr->count != 6 || dr->instances != 1 || dr->vertex_hi - dr->vertex_lo != 4) return 0;
    uint8_t colour[4];
    float x[4], y[4], lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };
    for (uint32_t n = 0; n < 4; ++n) {
        int have = 0;
        for (uint32_t i = 0; i < l->count; ++i) {
            const r10_element *e = &l->el[i];
            if (e->location > (uint32_t)(factor != NULL)) continue;
            r10_resource *vb = st->vb[e->slot].buf;
            const uint8_t *data = vb ? r10_buffer_shadow(vb) : NULL;
            if (!data && vb) data = vb->host_copy;
            uint64_t at = (uint64_t)st->vb[e->slot].offset + (uint64_t)(dr->vertex_lo + n) * st->vb[e->slot].stride + e->offset;
            if (!data || at + 12 > vb->desc.width) return 0;
            if (e->location == 0) {
                float p[3], c[4];
                if (e->format != 6 && e->format != 2) return 0;
                memcpy(p, data + at, 12);
                for (int k = 0; k < 4; ++k) c[k] = p[0] * m[k * 4] + p[1] * m[k * 4 + 1] + p[2] * m[k * 4 + 2] + m[k * 4 + 3];
                if (!(c[3] > 1e-6f)) return 0;
                x[n] = c[0] / c[3]; y[n] = c[1] / c[3];
                have |= 1;
            } else {
                if (e->format != 28 && e->format != 87) return 0;
                if (!n) memcpy(colour, data + at, 4);
                else if (memcmp(colour, data + at, 4)) return 0;
                for (int k = 0; k < 4; ++k) factor[k] = (float)colour[e->format == 87 && k < 3 ? 2 - k : k] / 255.0f;
                have |= 2;
            }
        }
        if (have != (factor ? 3 : 1)) return 0;
        if (x[n] < lo[0]) lo[0] = x[n];
        if (x[n] > hi[0]) hi[0] = x[n];
        if (y[n] < lo[1]) lo[1] = y[n];
        if (y[n] > hi[1]) hi[1] = y[n];
    }
    for (int n = 0; n < 4; ++n)
        if ((x[n] - lo[0] > 1e-5f && hi[0] - x[n] > 1e-5f) || (y[n] - lo[1] > 1e-5f && hi[1] - y[n] > 1e-5f)) return 0;
    const r10_viewport *v = &st->viewport[0];
    float x0 = v->x + (lo[0] + 1) * 0.5f * v->w, x1 = v->x + (hi[0] + 1) * 0.5f * v->w;
    float y0 = v->y + (1 - hi[1]) * 0.5f * v->h, y1 = v->y + (1 - lo[1]) * 0.5f * v->h;
    float edge[4] = { x0, y0, x1, y1 };
    for (int i = 0; i < 4; ++i) {
        float limit = i & 1 ? (float)v->y + (float)v->h : (float)v->x + (float)v->w, base = i & 1 ? (float)v->y : (float)v->x;
        float e = edge[i] < base ? base : edge[i] > limit ? limit : edge[i];
        out[i] = (int)ceilf(e - 0.5f);      /* first pixel whose centre is at or past the edge */
    }
    return out[2] >= out[0] && out[3] >= out[1];
}

static int ld_covers(const r10_view *v, const int rect[4])
{
    return rect[0] <= 0 && rect[1] <= 0 && rect[2] >= (int)v->res->desc.width && rect[3] >= (int)v->res->desc.height;
}

static int ld_near(const float *a, const float *b, float scale)
{
    for (int i = 0; i < 3; ++i) if (!(fabsf(a[i] - b[i] * scale) < 1e-3f)) return 0;
    return 1;
}

/* ---- the group of one light */
static void ld_restore(r10_state *st)
{
    if (!ld.touched) return;
    ld.touched = 0;
    glDisable(GL_SCISSOR_TEST);
    applied.valid = 0;
    bound_fbo = 0xFFFFFFFFu;
    st->dirty |= R10_DIRTY_TARGETS | R10_DIRTY_SCISSOR | R10_DIRTY_VIEWPORT;
}

/* Let the commands go as recorded: from here on the light takes the ordinary path. */
static void ld_break(r10_device *d, int reason)
{
    if (!ld.held) return;
    ld.held = 0;
    if (ld.late_asked) { lc_cleared(ld.a0->res); ld.late_asked = 0; ld.late = NULL; }      /* it ran as recorded */
    ++ld.reason[glq_hold_end(NULL, NULL) ? reason : LD_R_SYNC];
    ly_broken(d);
    if (d) ld_restore(&d->st);
}

static int ld_open(r10_device *d, r10_view *v)
{
    ly_open(d);
    GLuint fbo = view_fbo(&v, 1, NULL);
    if (!glq_hold_begin()) { ly_broken(d); return 0; }
    ld_clear_cmd c = { 0, fbo };
    ld.held = 1; ld.stale = ld.draws = ld.binds = ld.has_color = ld.quad_now = ld.set_alpha = 0; ld.colors = NULL; ld.color_program = 0; ld.masks = NULL; ld.quad_fbo = NULL; ld.late = NULL; ld.late_asked = 0;
    ld.quad = NULL; ld.a0 = ld.dsv = NULL; ld.tv = v;
    ld.clear = glq_hold_cmd(ld_run_clear, &c, sizeof c, "light clear");
    bound_fbo = 0xFFFFFFFFu;
    clear_prepare();
    d->st.dirty |= R10_DIRTY_TARGETS | R10_DIRTY_SCISSOR | R10_DIRTY_VIEWPORT;
    ++ld.groups;
    return 1;
}

static GLuint ld_pair_fbo(r10_view *first, r10_view *second, r10_view *dsv)
{
    r10_view *pair[2] = { first, second };
    return view_fbo(pair, 2, dsv);
}

static void ld_pair_set(ld_pair *p, r10_view *a0, r10_view *a1)
{
    r10_view *v[2] = { a0, a1 };
    for (int i = 0; i < 2; ++i) { p->res[i] = v[i]->res; p->gv[i] = *(const gl_view *)v[i]->be; }
}
static int ld_pair_is(const ld_pair *p, const r10_view *a0, const r10_view *a1)
{
    return p->res[0] == a0->res && p->res[1] == a1->res && !memcmp(&p->gv[0], a0->be, sizeof p->gv[0]) && !memcmp(&p->gv[1], a1->be, sizeof p->gv[1]);
}

/* The framebuffer of a light whose accumulators are a0 and a1; *first: the output that a0 is. */
static GLuint ld_light_fbo(r10_view *a0, r10_view *a1, r10_view *dsv, int *first)
{
    *first = 0;
    if (ld_outputs() == 2) return ld_pair_fbo(a0, a1, dsv);
    int i = 0, at = -1;
    while (i < ld.seen_n && !ld_pair_is(&ld.seen[i], a0, a1)) ++i;
    if (i == ld.seen_n && i < LD_PAIRS) ld_pair_set(&ld.seen[ld.seen_n++], a0, a1);
    r10_view *views[2 * LD_PAIRS];
    for (i = 0; i < ld.set_n; ++i) {
        ld_pair *p = &ld.set[i];
        if (ld_pair_is(p, a0, a1)) at = i;
        for (int k = 0; k < 2; ++k) {
            p->view[k].res = p->res[k];
            p->view[k].be = &p->gv[k];
            views[2 * i + k] = &p->view[k];
            if (p->res[k]->desc.width != a0->res->desc.width || p->res[k]->desc.height != a0->res->desc.height) return ld_pair_fbo(a0, a1, dsv);
        }
    }
    if (at < 0 || ld.set_n < 2 || ly_pairs()) return ld_pair_fbo(a0, a1, dsv);
    *first = 2 * at;
    ++ld.joined;
    return view_fbo(views, 2 * (uint32_t)ld.set_n, dsv);
}

/* Can this draw into T go straight to the accumulators? */
static int ld_fits(r10_state *st, r10_shader *ps, int *reason)
{
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    const r10_raster_desc *r = st->raster ? &st->raster->d.raster : &default_raster;
    *reason = LD_R_STATE;
    if (st->rtv[0] != ld.tv || !st->dsv || (ld.dsv && ld.dsv != st->dsv) || r->scissor || b->alpha_to_coverage || (b->mask[0] & 15) != 15) return 0;
    if (b->enable[0] && !(b->src == 2 && b->dst == 1 && b->op == 1 && b->src_alpha == 2 && b->dst_alpha == 1 && b->op_alpha == 1)) return 0;
    if (z->depth_enable && z->depth_write_mask) return 0;
    for (uint32_t i = 1; i < st->rtv_count; ++i) if (st->rtv[i]) return 0;
    *reason = LD_R_SHADER;
    if (!ps || !ld_fragment(ps)) return 0;
    int k = ((gl_shader *)ps->be)->ld_k;
    if (k == LD_ANY) { *reason = LD_R_STATE; return z->depth_enable && z->depth_func == D3D10_COMPARISON_EQUAL; }
    const float *m = ld_constants(&st->ps, (uint32_t)k + 2);
    if (!m) return 0;
    *reason = LD_R_COLOR;
    if (ld.has_color) { if (!ld_near(ld.color, m + (k + 1) * 4, 1)) return 0; }
    else { memcpy(ld.color, m + (k + 1) * 4, 12); ld.has_color = 1; }
    return 1;
}

/* Quad 1 of a held light: its framebuffer in a command that can be dropped with the quad. 0: the renderer binds it itself. */
static int ld_bind_quad(r10_state *st)
{
    if (ld_outputs() == 2 || !ld.quad_now) return 0;
    ld_clear_cmd c = { 0, view_fbo(st->rtv, st->rtv_count, st->dsv) };
    gs_end();
    ld.quad_fbo = glq_hold_cmd(ld_run_fbo, &c, sizeof c, "light quad framebuffer");
    bound_fbo = c.fbo;
    return 1;
}

/* Bind the framebuffer of the light: T as output 1 until the quads tell the accumulators. */
static void ld_bind(r10_state *st)
{
    if (bound_fbo == LD_FBO) return;
    ld_bind_cmd c = { ld_pair_fbo(NULL, ld.tv, st->dsv), 0, 0, 16384, 16384, { 1, 1, 1, 1 }, 0, 0 };
    ld.dsv = st->dsv;
    gs_end();
    ld_bind_cmd *at = glq_hold_cmd(ld_run_bind, &c, sizeof c, "light framebuffer");
    if (ld.binds < LD_BINDS) ld.bind[ld.binds] = at;
    ++ld.binds;
    bound_fbo = LD_FBO;
    applied.valid = 0;
    ld.touched = 1;
}

/* Before a direct draw: the uniform of an LD_ANY program (loc -1: the program has none). */
static void ld_send_color(GLuint program, GLint loc, GLint scale_loc)
{
    if (ld.color_program == program) return;
    ld_color_cmd c = { program, loc, scale_loc, { 0, 0, 0 }, { 1, 1, 1 }, ld.colors }, *at = glq_hold_cmd(ld_run_color, &c, sizeof c, "light colour");
    if (at) { ld.colors = at; ld.color_program = program; }
}

/* After the fixed state of a direct draw was sent as a whole: it writes to all outputs. */
static void ld_send_masks(void)
{
    if (ld_outputs() == 2) return;
    ld_mask_cmd c = { 0xFF, ld.masks }, *at = glq_hold_cmd(ld_run_masks, &c, sizeof c, "light masks");
    if (at) ld.masks = at;
}

typedef struct { GLuint fbo; float factor[4]; int first, clear; float colour[2][4]; } ld_patch_arg;
static void ld_patch(void *p)
{
    const ld_patch_arg *a = p;
    for (int i = 0; i < ld.binds; ++i) {
        ld_bind_cmd c = { a->fbo, ld.rect[0], ld.rect[1], ld.rect[2] - ld.rect[0], ld.rect[3] - ld.rect[1] };
        if (ld_flags() & 32) { c.x = c.y = 0; c.w = c.h = 16384; }
        c.factor[0] = c.factor[1] = c.factor[2] = 1.0f; c.factor[3] = a->factor[3];
        c.alpha = !i && ld.set_alpha;
        c.first = a->first;
        if (!i && a->clear) { c.clear = a->clear; memcpy(c.colour, a->colour, sizeof c.colour); }
        *ld.bind[i] = c;
    }
    for (ld_color_cmd *c = ld.colors; c; c = c->before) {
        memcpy(c->color, ld.quad_color, sizeof c->color);
        for (int i = 0; i < 3; ++i) c->scale[i] = 2.0f * a->factor[i];
    }
    for (ld_mask_cmd *c = ld.masks; c; c = c->before) c->bits = 3u << a->first;
    ld.clear->skip = 1;
    ld.quad->skip = 1;
    if (ld.quad_fbo) ld.quad_fbo->skip = 1;
    if (ld.late) ld.late->skip = 1;
}

/* Quad 2 came: 1 when the light went straight to the accumulators and both quads are dropped. */
static int ld_resolve(r10_device *d, r10_state *st, const r10_draw *dr)
{
    int rect[4] = { 0 }, plain[4] = { 0 };
    ld_patch_arg a = { 0 };
    int one_colour = ld_quad_rect(st, dr, a.factor, rect), lost = 0;
    for (int i = 0; i < ld.binds && i < LD_BINDS; ++i) lost += !ld.bind[i];
    if (!one_colour || memcmp(rect, ld.rect, sizeof rect) || !ld.clear || !ld.quad || ld.binds > LD_BINDS || lost || (ld.late_asked && !ld.late)) {
        static unsigned logged;
        if (logged++ < 12) {
            char el[256] = "";
            int n = 0, plain_ok = ld_quad_rect(st, dr, NULL, plain);
            for (uint32_t i = 0; st->layout && i < st->layout->count && n < 200; ++i) {
                const r10_element *e = &st->layout->el[i];
                r10_resource *vb = st->vb[e->slot].buf;
                const uint8_t *data = vb ? r10_buffer_shadow(vb) : NULL;
                if (!data && vb) data = vb->host_copy;
                uint64_t at = (uint64_t)st->vb[e->slot].offset + (uint64_t)dr->vertex_lo * st->vb[e->slot].stride + e->offset;
                uint32_t v = 0;
                if (data && at + 4 <= vb->desc.width) memcpy(&v, data + at, 4);
                n += snprintf(el + n, sizeof el - n, " loc%u fmt%u %08x", (unsigned)e->location, (unsigned)e->format, v);
            }
            R10_LOG("GLES: lightdirect quad2: one colour %d plain %d rect %d,%d,%d,%d quad1 %d,%d,%d,%d clear %d quad %d binds %d lost %d count %u lo %u hi %u;%s",
                    one_colour, plain_ok, plain[0], plain[1], plain[2], plain[3], ld.rect[0], ld.rect[1], ld.rect[2], ld.rect[3], ld.clear != NULL, ld.quad != NULL,
                    ld.binds, lost, (unsigned)dr->count, (unsigned)dr->vertex_lo, (unsigned)dr->vertex_hi, el);
        }
        return 0;
    }
    if (ld.quad_fbo) { bound_fbo = 0xFFFFFFFFu; st->dirty |= R10_DIRTY_TARGETS; }
    if (ld.binds) {
        a.fbo = ld_light_fbo(ld.a0, st->rtv[0], ld.dsv, &a.first);
        bound_fbo = 0xFFFFFFFFu;            /* a new framebuffer was bound to build it */
        st->dirty |= R10_DIRTY_TARGETS;
    }
    if (ld.binds && !ly_keeping()) a.clear = lc_pending(ld.a0->res, a.colour[0]) | lc_pending(st->rtv[0]->res, a.colour[1]) << 1;
    if (!glq_hold_end(ld_patch, &a)) return 0;
    if (a.clear & 1) lc_cleared(ld.a0->res);
    if (a.clear & 2) lc_cleared(st->rtv[0]->res);
    ld.late = NULL; ld.late_asked = 0;
    ld.held = 0;
    ld.stale = 1;
    ++ld.direct;
    ld.alphas += (unsigned)ld.set_alpha;
    for (ld_color_cmd *c = ld.colors; c; c = c->before) if (c->loc >= 0) { ++ld.suns; break; }
    ly_close(d, ld.a0->res, st->rtv[0]->res, ld.binds ? a.fbo : 0, ld.dsv);
    return 1;
}

enum { LD_NORMAL, LD_DIRECT, LD_DROP };
/* Before every draw. */
static int ld_draw(r10_device *d, const r10_draw *dr, r10_shader *ps, int special)
{
    r10_state *st = &d->st;
    int quad = ld_quad(st, ps), rect[4], reason = LD_R_OTHER;
    ld.quad_now = 0;
    if (quad && (ld_flags() & 4)) return LD_DROP;
    if (ld_flags() & (16 | 64)) {
        const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
        const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
        if (z->stencil_enable && z->depth_enable && !z->depth_write_mask && (!(b->mask[0] & 15) || !st->rtv_count || !st->rtv[0])) {
            if ((ld_flags() & 16) && d->frame % 200 == 0) R10_LOG("GLES: shadow volume frame %u: count %u", (unsigned)d->frame, (unsigned)dr->count);
            if (ld_flags() & 64) return LD_DROP;
        }
    }
    if (quad == 1 && (ld_flags() & 16) && d->frame % 200 == 0) {
        const float *m = ld_constants(&st->ps, 6);
        int ok = ld_quad_rect(st, dr, NULL, rect);
        R10_LOG("GLES: light rect frame %u: %d %d,%d,%d,%d colour %.3f %.3f %.3f draws %d held %d", (unsigned)d->frame, ok, rect[0], rect[1], rect[2], rect[3],
                m ? m[20] : -1.0f, m ? m[21] : -1.0f, m ? m[22] : -1.0f, ld.draws, ld.held);
    }
    if (ld.stale && !quad)
        for (uint32_t i = 0; i < st->ps.srv_max; ++i) if (st->ps.srv[i] && st->ps.srv[i]->res == ld.t) {
            static unsigned logged;
            if (logged++ < 8) R10_LOG("GLES: lightdirect: ps %016llx reads the skipped light target", ps ? (unsigned long long)ps->hash : 0ull);
        }
    if (ld.held && !glq_hold_active()) ld_break(d, LD_R_SYNC);
    if (ld.held) {
        if (quad == 1 && !ld.a0) {
            const float *m = ld_constants(&st->ps, 6);
            gl_res *g = res_be(st->rtv[0]->res);
            if (!g->ld_alpha && (!(ld_opts() & 1) || !ld.binds)) reason = LD_R_ALPHA;
            else if (!ld_quad_rect(st, dr, NULL, ld.rect)) reason = LD_R_RECT;
            else if (!m || (ld.has_color && !ld_near(m + 5 * 4, ld.color, 0.5f))) reason = LD_R_COLOR;
            else {
                ld.a0 = st->rtv[0]; ld.quad_now = 1; ld.set_alpha = !g->ld_alpha;
                memcpy(ld.quad_color, m + 5 * 4, sizeof ld.quad_color);
                if (ld_covers(st->rtv[0], ld.rect)) g->ld_alpha = 1;        /* by the quad or by the clear, whichever runs */
                ld_restore(st);
                return LD_NORMAL;
            }
        } else if (quad == 2 && ld.a0) {
            if (ld_resolve(d, st, dr)) return LD_DROP;
            reason = LD_R_QUAD2;
        } else if (!quad && !ld.a0 && st->rtv_count && st->rtv[0] && st->rtv[0]->res == ld.t) {
            if (!special && ld_fits(st, ps, &reason)) {
                ld_bind(st);
                ++ld.draws;
                return LD_DIRECT;
            }
        } else if (!ld.a0 && !(st->rtv_count && st->rtv[0]) && st->dsv) { ld_restore(st); return LD_NORMAL; }  /* shadow volumes */
        ld_break(d, reason);
    }
    ld_restore(st);
    /* Is the alpha of the accumulator 1 everywhere? Every direct light would have to add it otherwise. */
    for (uint32_t i = 0; i < st->rtv_count; ++i) if (st->rtv[i]) {
        gl_res *g = res_be(st->rtv[i]->res);
        if (quad == 1) {
            if (ld_quad_rect(st, dr, NULL, rect) && ld_covers(st->rtv[i], rect)) g->ld_alpha = 1;
        } else if (!quad && g->ld_alpha) g->ld_alpha = 0;
    }
    return LD_NORMAL;
}

static void ld_forget(r10_device *d, r10_resource *r)
{
    ld_break(d, LD_R_COPY);
    if (r == ld.t) { ld.t = NULL; ld.stale = 0; }
    for (int i = 0; i < LD_PAIRS; ++i)
        if ((i < ld.set_n && (ld.set[i].res[0] == r || ld.set[i].res[1] == r)) || (i < ld.seen_n && (ld.seen[i].res[0] == r || ld.seen[i].res[1] == r))) ld.set_n = ld.seen_n = 0;
}

static void ld_frame(r10_device *d)
{
    ld_break(d, LD_R_OTHER);
    memcpy(ld.set, ld.seen, sizeof ld.set);
    ld.set_n = ld.seen_n; ld.seen_n = 0;
    if (!ld_flags() || ++ld.frames < 600) return;
    R10_LOG("GLES: lightdirect 600 frames: lights %u direct %u, not: sync %u other %u shader %u state %u colour %u alpha %u rect %u quad2 %u copy %u clear %u; alpha set %u, quad's colour %u, one framebuffer %u",
            ld.groups, ld.direct, ld.reason[0], ld.reason[1], ld.reason[2], ld.reason[3], ld.reason[4], ld.reason[5], ld.reason[6], ld.reason[7], ld.reason[8], ld.reason[9], ld.alphas, ld.suns, ld.joined);
    ld.frames = ld.groups = ld.direct = ld.alphas = ld.suns = ld.joined = 0;
    memset(ld.reason, 0, sizeof ld.reason);
}
