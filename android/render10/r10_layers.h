/* Light that the ice hides (CRYO_GLES_LAYERS, 0 off, 1 on = default, 2 on with the framebuffer of both layers).
 * The game lights every surface twice: layer A is the surface, layer B the ice on it. Each layer has its own pair of accumulators:
 *     light 1: layer A into a0/a1, layer B into b0/b1; light 2 ...      picture P = albedo A * a0 + a1
 *     Q = albedo B (alpha: how much ice), Q = Q * b0                    P = P * (1 - Q.alpha) + Q * Q.alpha
 * Where Q.alpha is exactly 1 the light of layer A is multiplied by 0. At the start of the new game that is 65 % of the picture. The alpha is known only after
 * the lights, so the lights of layer A and the quads that bring a0 and a1 over P are kept in a list (r10_glq_divert.h) and run just before the quad that blends Q
 * over P, when this is known: they go into a0, a1 and P only, and nobody looks at these before. Then a pass marks alpha 1 in the stencil buffer and the lights of layer A run
 * with a stencil test: the hidden pixels are gone before their shader starts. The order of lights does not matter, they are added.
 * Shadows: a volume is drawn once and both layers test it, so volumes and stencil clears stay where they are (the list stops for them and goes on afterwards). The light of layer A that
 * tests them runs later too when nothing writes the stencil buffer after it: the mark is a number that fails its test (EQUAL or GREATER_EQUAL), 64 away from the one it compares with. Volumes nested 64 deep
 * would be needed to reach it. Other lights with shadows stay where they are, in full.
 * The clears of a0 and a1 that wait (r10_lazycopy.h) are left to the first pass that draws there: a light that was not put off, or the pass with the marks.
 * Which lights belong to layer A is taken from the frame before. When something does not fit (another number of lights, a draw, clear or copy that touches a0, a1, P or the depth,
 * no quad, a quad with other alpha), the list runs at that place without the marks: the same picture as without all this.
 * Whatever a kept light reads (textures, buffers, depth) carries the number ly.epoch: a write to it or its end runs the list first.
 * The stencil buffer holds the marks afterwards. A draw that tests it without a clear before turns this off for good. */
#ifndef R10_LAYERS_H
#define R10_LAYERS_H
enum { LY_GROUPS = 24, LY_OVER = 12, LY_LIVE = 0, LY_LIGHT, LY_QUADS };
typedef struct { r10_resource *a0, *a1; int stencil; unsigned writes; } ly_light;
static struct {
    ly_light now[LY_GROUPS]; int n;             /* the lights of this frame so far, both layers */
    struct { r10_resource *from, *to; int before, alpha; } over[LY_OVER]; int over_n;      /* accumulators brought over a picture; before the blend quad? */
    r10_resource *p, *q; int blended, odd;      /* odd: a light that did not go straight to its accumulators */
    int armed, plan_n; uint8_t later[LY_GROUPS]; r10_resource *a0, *a1, *plan_p, *plan_q;     /* from the last frame */
    int mode, have, stencil, failed, marked;
    int resume, shadow, equal, known, value;    /* the list goes on after a volume; a kept light tests the stencil, against this number; the number of the last stencil clear */
    unsigned writes, writes_end;                /* draws and clears that change the stencil buffer, all and up to the blend quad */
    GLuint fbo, program; uint32_t w, h;
    unsigned frames, hidden, plain, missed, epoch, why;
} ly = { .epoch = 1 };
static const char *const ly_reasons[] = { "", "a light on the ordinary path", "no quad of ice over the picture", "too few lights", "accumulators in other places", "a light quad writes alpha",
    "no light without shadow", "half size light", "no queue" };
static int ly_not(unsigned why)
{
    if (!(ly.why >> why & 1)) { ly.why |= 1u << why; R10_LOG("GLES: light under the ice stays in a frame: %s (%d lights)", ly_reasons[why], ly.n); }
    return 0;
}

static int ly_flag(void)
{
    if (caps.minor < 2) return 0;
    static int f = -1;
    if (f < 0) {
        const char *e = getenv("CRYO_GLES_LAYERS");
        f = e ? atoi(e) : 1;
        if (f) R10_LOG("GLES: light under the ice is left out");
    }
    return ly.failed ? 0 : ab_pick(AB_LAYERS, f);
}

/* The two layers do not share a framebuffer then: a pass would load and store the accumulators of the other one too. */
static int ly_pairs(void) { return ly.armed && ly_flag() != 2; }

/* The renderer sends all state again: the commands before and after this place do not run one after the other. */
static void ly_fresh(r10_device *d)
{
    gles_shadow_reset();
    applied.valid = 0;
    clip_on = -1;
    for (GLuint i = 0; i < 16; ++i) glDisableVertexAttribArray(i);
    enabled_attribs = 0;
    ++lh_epoch;
    bound_fbo = 0xFFFFFFFFu;
    d->st.dirty = R10_DIRTY_ALL;
}
#define ly_flush(d, marks) ly_flush_at(d, marks, __LINE__)
static void ly_start(r10_device *d, int mode)
{
    if (ly.mode == mode) return;
    if (ly.mode == LY_LIVE) { glq_divert(1); ly_fresh(d); }
    ly.mode = mode; ly.have = 1;
}
static void ly_stop(r10_device *d)
{
    if (ly.mode == LY_LIVE) return;
    glq_divert(0);
    ly_fresh(d);
    ly.mode = LY_LIVE;
}

static void ly_marks(int mark, int wipe)
{
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ly.fbo);
    float c[2][4];
    r10_resource *a[2] = { ly.a0, ly.a1 };
    for (int i = 0; i < 2; ++i) if (lc_pending(a[i], c[i])) {
        glDisable(GL_SCISSOR_TEST);
        glColorMaski((GLuint)i, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearBufferfv(GL_COLOR, i, c[i]);
        lc_cleared(a[i]);
    }
    if (caps.clip_distance) glDisable(GL_CLIP_DISTANCE0_EXT);
    glDisable(GL_CULL_FACE); glDisable(GL_DEPTH_TEST); glDepthMask(GL_FALSE); glDisable(GL_SCISSOR_TEST);
    glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE); glDisable(GL_SAMPLE_COVERAGE); glDisable(GL_SAMPLE_MASK); glDisable(GL_RASTERIZER_DISCARD);
    for (int i = 0; i < caps.max_draw_buffers && i < 8; ++i) glColorMaski((GLuint)i, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glEnable(GL_STENCIL_TEST); glStencilMask(255); glStencilOp(GL_REPLACE, GL_REPLACE, GL_REPLACE);
    glViewport(0, 0, (GLsizei)ly.w, (GLsizei)ly.h);
    glBindVertexArray(vao);
    gles_bind_texture_sampler(0, GL_TEXTURE_2D, res_be(ly.q)->id, 0, 1, 0);
    gles_use_program(ly.program);
    if (wipe) { glStencilFunc(GL_ALWAYS, 0, 255); glUniform1i(0, 0); glDrawArrays(GL_TRIANGLES, 0, 3); }
    glStencilFunc(GL_ALWAYS, mark, 255); glUniform1i(0, 1); glDrawArrays(GL_TRIANGLES, 0, 3);
}
/* CRYO_GLES_LAYERCHECK=1: every 300 frames the list runs twice from the same start, with and without the marks. Where the ice is not opaque the picture has to be the same. */
static int ly_check(r10_device *d, int marks)
{
    static int on = -1; static unsigned long long last;
    if (on < 0) { const char *e = getenv("CRYO_GLES_LAYERCHECK"); on = e && atoi(e); }
    if (!on || d->frame < last + 300) return 0;
    last = d->frame;
    r10_resource *r[3] = { ly.a0, ly.a1, ly.plan_p };
    GLuint keep[3];
    uint32_t w = 0, h = 0, n = 0, wrong = 0, clear = 0, alpha = 0, hidden = 0; int most = 0;
    const GLsizei W = (GLsizei)ly.plan_p->desc.width, H = (GLsizei)ly.plan_p->desc.height;
    for (int i = 0; i < 3; ++i) if (r[i]->desc.width != (uint32_t)W || r[i]->desc.height != (uint32_t)H) return 0;
    glGenTextures(3, keep);
    for (int i = 0; i < 3; ++i) {
        glBindTexture(GL_TEXTURE_2D, keep[i]); glTexStorage2D(GL_TEXTURE_2D, 1, res_be(r[i])->internal, W, H);
        glCopyImageSubData(res_be(r[i])->id, GL_TEXTURE_2D, 0, 0, 0, 0, keep[i], GL_TEXTURE_2D, 0, 0, 0, 0, W, H, 1);
    }
    ly.have = 0;
    ly_fresh(d); glq_divert_flush(marks | 2); ly_fresh(d);
    uint8_t *a = gles_read_rgba(d, ly.plan_p, 0, &w, &h);
    for (int i = 0; i < 3; ++i) glCopyImageSubData(keep[i], GL_TEXTURE_2D, 0, 0, 0, 0, res_be(r[i])->id, GL_TEXTURE_2D, 0, 0, 0, 0, W, H, 1);
    glDeleteTextures(3, keep);
    ly_fresh(d); glq_divert_flush(0); ly_fresh(d);
    uint8_t *b = gles_read_rgba(d, ly.plan_p, 0, &w, &h), *q = gles_read_rgba(d, ly.plan_q, 0, &w, &h);
    for (size_t i = 0; a && b && q && i < (size_t)w * h; ++i, ++n) {
        int off = 0;
        for (int k = 0; k < 3; ++k) { const int x = abs(a[4 * i + k] - b[4 * i + k]); if (x > off) off = x; }
        alpha += a[4 * i + 3] != b[4 * i + 3];
        if (q[4 * i + 3] == 255) { ++hidden; clear += off != 0; } else { wrong += off != 0; if (off > most) most = off; }
    }
    free(a); free(b); free(q);
    R10_LOG("GLES: layer check frame %llu: %u pixels, %u under opaque ice (%u of them really without the light), others that differ: %u, by up to %d; alpha differs: %u", (unsigned long long)d->frame, n, hidden,
            clear, wrong, most, alpha);
    return 1;
}
/* Run what is kept, here. marks: the alpha of Q is final and will be used as it is. */
static void ly_flush_at(r10_device *d, int marks, int line)
{
    static unsigned told;
    ly_stop(d);
    if (!ly.have) return;
    hp_flush(d);
    if (marks) {
        const int wipe = !ly.shadow && !ly.known, mark = wipe ? 1 : (ly.shadow ? ly.equal : ly.value) ^ 64;
        if (!ly_pairs()) { lc_clear_first(d, ly.a0); lc_clear_first(d, ly.a1); }
        ly_marks(mark, wipe); ly.marked = 1; ++ly.hidden;
        marks = 1 | mark << 2;
    } else {
        lc_clear_first(d, ly.a0); lc_clear_first(d, ly.a1);
        ++ly.plain;
        if (told < 12) { ++told; R10_LOG("GLES: light under the ice runs in full, from line %d of r10_layers.h", line); } }
    if (!marks || !ly_check(d, marks)) glq_divert_flush(marks);
    ly_fresh(d);
    ly.have = ly.shadow = 0; ++ly.epoch;
}
static void ly_sync(r10_device *d) { if (ly.have) ly_flush(d, 0); }      /* a shader or sampler goes away */

static void ly_tag(r10_resource *r) { if (r && r->be) res_be(r)->ly_read = ly.epoch; }
static int ly_read(const r10_resource *r) { return r && r->be && ((const gl_res *)r->be)->ly_read == ly.epoch; }
static void ly_tag_stage(const r10_stage_state *stage)
{
    const r10_shader *s = stage->shader;
    if (!s || !s->lib) return;
    const r10_lib_combined *c = (const r10_lib_combined *)r10_lib_at(s->lib->combined);
    for (uint32_t i = 0; i < s->lib->combined_count; ++i) if (c[i].texture >= 0 && stage->srv[c[i].texture] && stage->srv[c[i].texture]->res != ld.t) ly_tag(stage->srv[c[i].texture]->res);      /* T is not used by a light that goes straight */
}
/* The mark, ref ^ 64, fails this test for sure: EQUAL, or ref >= stencil (the engine: 128 >= number of volumes + 128) when the mark is the larger number. */
static int ly_mark_fails(uint32_t func, int ref) { return func == 3 || (func == 7 && (ref ^ 64) > ref); }
static int ly_keeps_stencil(const r10_depth_desc *z)
{
    const r10_stencil_op_desc *f = &z->front, *b = &z->back;
    return !z->stencil_write_mask || (f->fail == 1 && f->depth_fail == 1 && f->pass == 1 && b->fail == 1 && b->depth_fail == 1 && b->pass == 1);
}
/* GL thread, before every draw of a kept light */
static void ly_run_stencil(void *unused)
{
    (void)unused;
    if (!glq_divert_marks) { glDisable(GL_STENCIL_TEST); return; }
    glEnable(GL_STENCIL_TEST); glStencilMask(0); glStencilFunc(GL_NOTEQUAL, glq_divert_marks >> 2, 255); glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
}
static void ly_bound(const r10_state *st)
{
    if (ly.mode != LY_LIVE) {
        ly_tag_stage(&st->ps); ly_tag_stage(&st->vs); ly_tag(st->ib);
        for (uint32_t i = 0; i < R10_VB_SLOTS; ++i) ly_tag(st->vb[i].buf);
        if (st->dsv) ly_tag(st->dsv->res);
    }
    if (bound_fbo != LD_FBO) return;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    if (z->stencil_enable) {
        /* Kept only when the test changes nothing and the mark is sure to fail it. Back faces (the engine: ALWAYS) may pass: light on a hidden pixel is no error, only wasted. */
        const int ref = (int)st->stencil_ref & 255;
        const int plain = ly_mark_fails(z->front.func, ref) && z->stencil_read_mask == 255 && ly_keeps_stencil(z) && (ly.stencil != 1 || ly.equal == ref);
        static int told;
        if (!plain && told < 6) { ++told; R10_LOG("GLES: a light with shadows is not put off: func %u/%u ref %d (before %d) read %u write %u, ops %u %u %u / %u %u %u", z->front.func, z->back.func, ref, ly.stencil == 1 ? ly.equal : -1,
            z->stencil_read_mask, z->stencil_write_mask, z->front.fail, z->front.depth_fail, z->front.pass, z->back.fail, z->back.depth_fail, z->back.pass); }
        ly.stencil = plain && ly.stencil != 2 ? 1 : 2;
        ly.equal = (int)st->stencil_ref & 255;
    }
    else if (ly.mode == LY_LIGHT) { int none = 0; glq_run_async(ly_run_stencil, &none, sizeof none); }
}

/* A light begins (T is cleared). */
static void ly_open(r10_device *d)
{
    ly.stencil = ly.resume = 0;
    if (!ly.armed || ly.n >= ly.plan_n || !ly.later[ly.n]) { ly_stop(d); return; }
    if (lc.dst) lc_make(d);
    ly_start(d, LY_LIGHT);
}
/* It went into a0 and a1. */
static void ly_close(r10_device *d, r10_resource *a0, r10_resource *a1, GLuint fbo, const r10_view *dsv)
{
    if (ly.n < LY_GROUPS) { ly.now[ly.n].a0 = a0; ly.now[ly.n].a1 = a1; ly.now[ly.n].stencil = ly.stencil; ly.now[ly.n].writes = ly.writes; ++ly.n; } else ly.odd = 1;
    ly.resume = 0;
    if (ly.mode != LY_LIGHT) return;
    const int fits = a0 == ly.a0 && a1 == ly.a1 && ly.stencil != 2 && !(ly.stencil && ly.shadow) && (!fbo || (dsv && dsv->fmt->stencil));
    ly.shadow |= ly.stencil;
    if (fbo) { ly.fbo = fbo; ly.w = a0->desc.width; ly.h = a0->desc.height; }
    ly_stop(d);
    if (!fits) { ++ly.missed; ly.armed = 0; ly_flush(d, 0); }
}
/* It takes the ordinary path: everything so far runs in the order as given, no state is lost. */
static void ly_broken(r10_device *d)
{
    ly.odd = 1; ly.resume = 0;
    if (ly.mode != LY_LIGHT) return;
    glq_divert(0);
    ly.mode = LY_LIVE;
    lc_clear_first(d, ly.a0); lc_clear_first(d, ly.a1);       /* before the list, which sets all state itself */
    glq_divert_flush(0);
    ly.have = ly.shadow = 0; ++ly.epoch; ly.armed = 0; ++ly.missed;
}

static int ly_ours(const r10_resource *r) { return r && (r == ly.a0 || r == ly.a1 || r == ly.plan_p); }
static void ly_uses(r10_device *d, const r10_resource *r)       /* clears, copies, reads, updates */
{
    if (ly.mode == LY_QUADS) ly_stop(d);
    if (ly.have && (ly_ours(r) || ly_read(r))) ly_flush(d, 0);
}
/* The stencil buffer is about to change, not in the list. */
static void ly_changes_stencil(r10_device *d)
{
    ++ly.writes;
    if (ly.have && ly.shadow) ly_flush(d, 0);
    if (ly.mode == LY_LIGHT) { ly_stop(d); ly.resume = 1; }
}
static void ly_depth(r10_device *d, const r10_view *v, uint32_t flags, uint8_t stencil)
{
    if (ly.mode == LY_QUADS) ly_stop(d);
    if (ly.have && (flags & D3D10_CLEAR_DEPTH) && (ly.mode == LY_LIGHT || ly_read(v->res))) ly_flush(d, 0);
    if (flags & D3D10_CLEAR_STENCIL) { ly_changes_stencil(d); ly.marked = 0; ly.known = 1; ly.value = stencil; }
}
static int ly_keeping(void) { return ly.mode == LY_LIGHT; }
static int ly_holds(const r10_resource *r) { return ly.mode == LY_QUADS && (r == ly.a0 || r == ly.a1); }      /* a kept quad reads it: its clear belongs before the list */

/* Does this draw change the depth that the kept lights are tested against? With EQUAL it writes what is there already. */
static int ly_moves_depth(const r10_state *st, const r10_depth_desc *z) { return st->dsv && z->depth_enable && z->depth_write_mask && z->depth_func != 3 && ly_read(st->dsv->res); }

/* Before every draw. */
static void ly_draw(r10_device *d, const r10_draw *dr)
{
    r10_state *st = &d->st;
    if (!ly.have && !ly.marked && !ly_flag()) return;
    const r10_shader *ps = st->ps.shader;
    const r10_view *to = st->rtv_count ? st->rtv[0] : NULL, *from = st->ps.srv[0];
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    if (ly.marked && st->dsv && z->stencil_enable) {
        ly.failed = 1; ly.armed = 0; ly.marked = 0;
        R10_LOG("GLES: light under the ice: off, ps %016llx tests the stencil buffer without a clear", ps ? (unsigned long long)ps->hash : 0ull);
    }
    if ((to && to->res == ld.t) || ld_quad(st, (r10_shader *)ps)) {      /* a light */
        if (ly.resume && ld.held) { ly.resume = 0; ly_start(d, LY_LIGHT); }
        return;
    }
    if (st->dsv && z->stencil_enable && !ly_keeps_stencil(z)) ly_changes_stencil(d);
    if (!to || !(b->mask[0] & 15)) { if (ly.mode == LY_QUADS) ly_stop(d); if (ly.have && ly_moves_depth(st, z)) ly_flush(d, 0); return; }
    if (ps && from && (ps->hash == LH_OVER || ps->hash == LD_QUAD2)) {
        int light = 0, rect[4];
        for (int i = 0; i < ly.n; ++i) light |= from->res == ly.now[i].a0 || from->res == ly.now[i].a1;
        if (light) {
            if (ly.over_n < LY_OVER) { ly.over[ly.over_n].from = from->res; ly.over[ly.over_n].to = to->res; ly.over[ly.over_n].alpha = ps->hash == LD_QUAD2 && (b->mask[0] & 8);      /* the other one writes alpha 1 whatever the light is */
                ly.over[ly.over_n++].before = !ly.blended; } else ly.odd = 1;
            if (ly.have && ly.armed && to->res == ly.plan_p && (from->res == ly.a0 || from->res == ly.a1) && !(st->dsv && (z->depth_enable || z->stencil_enable))) { ly_start(d, LY_QUADS); return; }
        } else if (ps->hash == LD_QUAD2 && b->enable[0] && b->src == 5 && b->dst == 6 && b->op == 1 && (b->mask[0] & 15) == 7 && from->res != to->res && lc_is_copy(st, dr) &&
                   ld_quad_rect(st, dr, NULL, rect) && ld_covers(to, rect) && !(st->dsv && (z->depth_enable || z->stencil_enable))) {
            ly.p = to->res; ly.q = from->res; ly.blended = 1; ly.writes_end = ly.writes;
            if (ly.have) ly_flush(d, ly.armed && ly.fbo && ly.program && to->res == ly.plan_p && from->res == ly.plan_q);
            return;
        }
    }
    if (ly.mode == LY_QUADS) ly_stop(d);
    if (!ly.have) return;
    int touch = ly_moves_depth(st, z);
    for (uint32_t i = 0; i < st->rtv_count; ++i) if (st->rtv[i]) touch |= ly_ours(st->rtv[i]->res) << 1 | ly_read(st->rtv[i]->res) << 2;
    r10_resource *ours[3] = { ly.a0, ly.a1, ly.plan_p };
    for (int i = 0; i < 3 && !touch; ++i) touch = (lc_reads(&st->ps, ours[i]) || lc_reads(&st->vs, ours[i])) << (3 + i);
    if (!touch) return;
    static unsigned told;
    if (told < 8) { ++told; R10_LOG("GLES: light under the ice: ps %016llx %u indices touches: %d (1 depth, 2 draws into a0 a1 P, 4 into something a light reads, 8 16 32 reads a0 a1 P), depth func %u write %u",
                                   ps ? (unsigned long long)ps->hash : 0ull, (unsigned)dr->count, touch, z->depth_func, z->depth_write_mask); }
    ly_flush(d, 0);
}

static void ly_frame(r10_device *d)
{
    static const char mark[] = "#version 320 es\nprecision highp float;\nlayout(binding = 0) uniform highp sampler2D q;\nlayout(location = 0) uniform int marks;\n"
        "void main() { if (marks != 0 && texelFetch(q, ivec2(gl_FragCoord.xy), 0).a < 1.0) discard; }\n";
    ly_flush(d, 0);
    ly.armed = 0; ly.fbo = 0;
    if (ly_flag() && !gpustats_on() && !ts_enabled() && !d->tracing &&
        (ly.odd ? ly_not(1) : !ly.blended || ly.p == ly.q ? ly_not(2) : ly.n < 2 ? ly_not(3) : lh.half_d || lh_lines() ? ly_not(7) : !glq_active || !caps.buffer_storage ? ly_not(8) : 1)) {
        r10_resource *a0 = NULL, *a1 = NULL;
        int ok = 1, some = 0, alpha = 0;
        for (int i = 0; i < ly.n && !a0; ++i)
            for (int k = 0; k < ly.over_n; ++k) if (ly.over[k].from == ly.now[i].a0 && ly.over[k].to == ly.p && ly.over[k].before) { a0 = ly.now[i].a0; a1 = ly.now[i].a1; }
        for (int i = 0; i < ly.n; ++i) {
            const int mine = ly.now[i].a0 == a0 && ly.now[i].a1 == a1, any = ly.now[i].a0 == a0 || ly.now[i].a1 == a1 || ly.now[i].a0 == a1 || ly.now[i].a1 == a0;
            ok &= mine || !any;
            ly.later[i] = mine && (!ly.now[i].stencil || (ly.now[i].stencil == 1 && ly.now[i].writes == ly.writes_end));
            some |= ly.later[i];
        }
        for (int k = 0; k < ly.over_n; ++k) if (ly.over[k].from == a0 || ly.over[k].from == a1) { ok &= ly.over[k].to == ly.p && ly.over[k].before; alpha |= ly.over[k].alpha; }
        if (!a0 || !a1 || !ok ? ly_not(4) : alpha ? ly_not(5) : !some ? ly_not(6) : 1) {
            ly.a0 = a0; ly.a1 = a1; ly.plan_p = ly.p; ly.plan_q = ly.q; ly.plan_n = ly.n;
            if (!ly.program) ly.program = link(present_vs, compile(GL_FRAGMENT_SHADER, mark, "ice mask shader"), "ice mask program");
            ly.armed = 1;
        }
    }
    ly.n = ly.over_n = ly.blended = ly.odd = ly.known = 0;
    ly.writes = ly.writes_end = 0;
    if (++ly.frames % 600 || !(ly.hidden + ly.plain + ly.missed)) return;
    R10_LOG("GLES: light under the ice in 600 frames: left out %u, in full %u, other lights than before %u; the last frame had %d lights, %u of them later", ly.hidden, ly.plain, ly.missed, ly.plan_n,
            (unsigned)({ unsigned s = 0; for (int i = 0; i < ly.plan_n; ++i) s += ly.later[i]; s; }));
    ly.hidden = ly.plain = ly.missed = 0;
}
/* A resource goes away. */
static void ly_gone(r10_device *d, const r10_resource *r)
{
    if (ly.have && (ly_ours(r) || ly_read(r) || r->desc.dim != R10_DIM_BUFFER)) ly_flush(d, 0);
    if (r->desc.dim == R10_DIM_BUFFER) return;
    if (ly_ours(r) || r == ly.plan_q) { ly.armed = 0; ly.a0 = ly.a1 = ly.plan_p = ly.plan_q = NULL; }
    for (int i = 0; i < ly.n; ++i) if (ly.now[i].a0 == r || ly.now[i].a1 == r) ly.odd = 1;
    if (ly.p == r || ly.q == r) ly.blended = 0;
}
#endif
