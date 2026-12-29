/* Copies of a whole picture that never happen, and passes that do not load what they overwrite (CRYO_GLES_LAZYCOPY, a sum of bits, default 7).
 * 1  The game copies the back buffer six to eight times per frame (for the glow, the depth of field, the bloom, the last overlay). Each copy costs its own memory
 *    traffic and splits the pass of the back buffer: store, copy, load again. Here a copy of a whole texture is only noted. Until one of the two textures is
 *    written both have the same content, so reads of the copy use the source. When the source is cleared or covered by an opaque quad, the two textures change
 *    their storage (GL names): the copy keeps the picture, the source goes on with memory whose content does not matter. When the copy itself is overwritten
 *    before that, it was never needed. In all other cases the copy is made then, just before the write.
 * 2  An opaque quad over the whole target (depth of field, copy back, bloom) does not need the old content: it is invalidated, so the tiles are not loaded.
 * 4  A clear waits for the first draw into its target and runs inside that pass. The game clears the four light accumulators in a row, each was a pass of its own:
 *    store, and load again for the first light. A clear that an opaque quad over the whole target follows is dropped.
 * 8  With 1: the quad that puts the picture back after the depth of field (all vertices grey 128, times 2 in the vertex shader: a factor of 256/255) is a copy as
 *    well, and only noted. Not the same bit for bit: values from 128 to 254 are up to 1 lower, and the gain is about 0.1 ms: off.
 * With 1, 2 and 4 the result is the same bit for bit. One copy is open at a time; every other use of the two textures (map, update, read, present ...) makes it first. */
#ifndef R10_LAZYCOPY_H
#define R10_LAZYCOPY_H
enum { LC_COPIES = 1, LC_NOLOAD = 2, LC_CLEARS = 4, LC_BACK = 8, LC_ALL = 15 };
#define LC_WAIT 8
static struct { r10_resource *dst, *src; unsigned noted, swapped, unused, made, noload, back, frames, waited, inside, early, dropped; int overwrite;
                struct { r10_resource *res; r10_view view; gl_view gv; float colour[4]; } wait[LC_WAIT]; int n; } lc;
static void gles_copy_now(r10_device *d, r10_resource *dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, r10_resource *src, uint32_t src_sub, const uint32_t *box);
static void gles_clear_rtv(r10_device *d, r10_view *v, const float color[4]);
static void gles_clear_rtv_now(r10_device *d, r10_view *v, const float color[4]);

static int lc_flags(void)
{
    if (caps.minor < 2) return 0;
    static int f = -1;
    if (f < 0) {
        const char *e = getenv("CRYO_GLES_LAZYCOPY");
        f = (e ? atoi(e) : LC_COPIES | LC_NOLOAD | LC_CLEARS) & LC_ALL;
        if (ts_enabled()) f = 0;
        if (f) R10_LOG("GLES: lazy copies %d", f);
    }
    return ab_pick(AB_LAZYCOPY, f);
}

static int lc_plain(const r10_resource *r)
{
    const gl_res *g = r->be ? res_be((r10_resource *)r) : NULL;
    return g && g->id && g->target == GL_TEXTURE_2D && r->desc.dim == R10_DIM_TEXTURE2D && r->desc.mips == 1 && r->subresources == 1 && r->desc.usage == D3D10_USAGE_DEFAULT &&
           (r->desc.bind & D3D10_BIND_RENDER_TARGET) && r->desc.samples <= 1 && !g->compressed && !g->etc2 && !g->half && r != ld.t;
}
static int lc_alike(const r10_resource *a, const r10_resource *b)
{
    return a != b && lc_plain(a) && lc_plain(b) && a->desc.width == b->desc.width && a->desc.height == b->desc.height && a->desc.format == b->desc.format &&
           res_be((r10_resource *)a)->internal == res_be((r10_resource *)b)->internal;
}
static void lc_changed(r10_device *d) { lc.dst = lc.src = NULL; d->st.dirty |= R10_DIRTY_TARGETS | R10_DIRTY_VS_RESOURCES | R10_DIRTY_PS_RESOURCES; }

/* ---- clears that wait */
static int lc_waits(const r10_resource *r) { int i = lc.n - 1; while (i >= 0 && lc.wait[i].res != r) --i; return i; }
static int lc_pending(const r10_resource *r, float colour[4])
{
    const int i = lc_waits(r);
    if (i >= 0) memcpy(colour, lc.wait[i].colour, sizeof lc.wait[i].colour);
    return i >= 0;
}
static void lc_remove(int i) { lc.wait[i] = lc.wait[--lc.n]; if (i < lc.n) lc.wait[i].view.be = &lc.wait[i].gv; }
static void lc_cleared(const r10_resource *r) { const int i = lc_waits(r); if (i >= 0) { lc_remove(i); ++lc.inside; } }
/* Something else than a draw into the target needs it cleared. */
static void lc_clear_first(r10_device *d, const r10_resource *r)
{
    const int i = lc.n ? lc_waits(r) : -1;
    if (i < 0) return;
    r10_view v = lc.wait[i].view; gl_view gv = lc.wait[i].gv;
    float colour[4];
    memcpy(colour, lc.wait[i].colour, sizeof colour);
    v.be = &gv;
    lc_remove(i); ++lc.early;
    gles_clear_rtv_now(d, &v, colour);
}
/* 1: the clear is noted and nothing is to be done now. */
static int lc_clear_later(r10_view *v, const float colour[4])
{
    int i = lc_waits(v->res);
    if (i >= 0) { lc_remove(i); ++lc.dropped; }
    const gl_res *g = v->res->be ? res_be(v->res) : NULL;
    if (!(lc_flags() & LC_CLEARS) || lc.n == LC_WAIT || !g || !g->id || !v->be || g->target != GL_TEXTURE_2D || v->res->desc.mips != 1 || v->res->subresources != 1 || v->res->desc.samples > 1 ||
        v->fmt->is_int || v->res == ld.t || ld_outputs() != 2) return 0;
    i = lc.n++;
    lc.wait[i].res = v->res; lc.wait[i].view = *v; lc.wait[i].gv = *(const gl_view *)v->be; lc.wait[i].view.be = &lc.wait[i].gv;
    memcpy(lc.wait[i].colour, colour, sizeof lc.wait[i].colour);
    ++lc.waited;
    return 1;
}

/* The noted copy is needed after all. */
static void lc_make(r10_device *d)
{
    r10_resource *a = lc.dst, *b = lc.src;
    if (!a) return;
    lc_changed(d); ++lc.made;
    gles_copy_now(d, a, 0, 0, 0, 0, b, 0, NULL);
    res_be(a)->alpha_known = res_be(b)->alpha_known; res_be(a)->alpha = res_be(b)->alpha;
}
/* Something outside of draws, clears and copies uses the texture. */
static void ly_uses(r10_device *d, const r10_resource *r);      /* r10_layers.h */
static void ly_gone(r10_device *d, const r10_resource *r);
static void ly_bound(const r10_state *st);
static int ly_holds(const r10_resource *r);
static int ly_keeping(void);
static void lc_sync(r10_device *d, const r10_resource *r) { ly_uses(d, r); if (r->desc.dim == R10_DIM_BUFFER) return; lc_clear_first(d, r); if (lc.dst && (r == lc.dst || r == lc.src)) lc_make(d); }
static void lc_gone(r10_device *d, const r10_resource *r)
{
    ly_gone(d, r);
    if (r->desc.dim == R10_DIM_BUFFER) return;
    const int i = lc_waits(r);
    if (i >= 0) lc_remove(i);
    if (!lc.dst) return;
    if (r == lc.dst) lc_changed(d); else if (r == lc.src) lc_make(d);
}

/* The source is about to lose its content: the copy takes over the storage that holds it. */
static void lc_swap(r10_device *d)
{
    ly_sync(d);
    gl_res *a = res_be(lc.dst), *b = res_be(lc.src);
    hp_flush(d);
    ld_break(d, 8);                                  /* light quads that still wait name the old storage */
    const GLuint id = a->id; a->id = b->id; b->id = id;
    int level = a->base_level; a->base_level = b->base_level; b->base_level = level;
    level = a->max_level; a->max_level = b->max_level; b->max_level = level;
    a->solid.valid = b->solid.valid = 0; a->ld_alpha = b->ld_alpha = 0;
    a->alpha_known = b->alpha_known; a->alpha = b->alpha;
    bound_fbo = 0xFFFFFFFFu;
    lc_changed(d); ++lc.swapped;
}

static int lc_copy(r10_device *d, r10_resource *dst, uint32_t dst_sub, uint32_t x, uint32_t y, uint32_t z, r10_resource *src, uint32_t src_sub, const uint32_t *box)
{
    if (dst->desc.dim == R10_DIM_BUFFER) return 0;
    ly_uses(d, src); ly_uses(d, dst);
    const int whole = !dst_sub && !src_sub && !x && !y && !z && lc_alike(dst, src) &&
                      (!box || (!box[0] && !box[1] && !box[2] && box[3] == src->desc.width && box[4] == src->desc.height));
    lc_clear_first(d, src);
    if (whole && lc.dst && dst == lc.src && src == lc.dst) return 1;      /* the same content already */
    if (whole) { const int i = lc_waits(dst); if (i >= 0) { lc_remove(i); ++lc.dropped; } } else lc_clear_first(d, dst);
    if (dst == lc.dst && src == lc.src && whole) { hp_flush(d); if (lc.dst) return 1; }      /* nothing was written since */
    if (lc.dst) {
        if (dst == lc.dst && whole) { lc_changed(d); ++lc.unused; }
        else if (dst == lc.dst || dst == lc.src || src == lc.dst || (whole && (lc_flags() & LC_COPIES))) lc_make(d);
    }
    if (dst->be) res_be(dst)->alpha_known = 0;
    if (!whole || !(lc_flags() & LC_COPIES) || d->tracing) return 0;
    hp_flush(d);
    gl_current();
    lh_copy(d, src, dst);
    ld_break(d, 8);
    lc_changed(d);
    lc.dst = dst; lc.src = src; ++lc.noted;
    return 1;
}

static void lc_clear(r10_device *d, r10_view *v, const float color[4])
{
    ly_uses(d, v->res);
    if (lc.dst && v->res == lc.dst) { lc_changed(d); ++lc.unused; }
    else if (lc.dst && v->res == lc.src) lc_swap(d);
    if (v->res->be) { gl_res *g = res_be(v->res); g->alpha_known = lc_plain(v->res) && !v->fmt->is_int; g->alpha = color[3]; }
}

static int lc_reads(const r10_stage_state *stage, const r10_resource *r)
{
    const r10_shader *s = stage->shader;
    if (!s || !s->lib) return 0;
    const r10_lib_combined *c = (const r10_lib_combined *)r10_lib_at(s->lib->combined);
    for (uint32_t i = 0; i < s->lib->combined_count; ++i)
        if (c[i].texture >= 0 && stage->srv[c[i].texture] && stage->srv[c[i].texture]->res == r) return 1;
    return 0;
}

/* An opaque quad over the whole target, by one of the shaders that have no discard: 2, 1 when it leaves alpha alone. */
static int lc_covers(const r10_state *st, const r10_draw *dr)
{
    static const uint64_t whole[] = { 0xdf7a0491f87b63aaull, 0x3ff0183826a9285dull, 0xb30d571786a9bb25ull, 0x2bfe3b04b2d54d95ull, 0xebf8a4cccdd70436ull, 0x5587117bef1a27cfull };
    const r10_shader *ps = st->ps.shader;
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    const r10_raster_desc *r = st->raster ? &st->raster->d.raster : &default_raster;
    int rect[4], known = 0;
    if (!ps || st->rtv_count != 1 || !st->rtv[0] || b->enable[0] || b->alpha_to_coverage || r->scissor || r->fill != D3D10_FILL_SOLID) return 0;
    if (st->dsv && (z->depth_enable || z->stencil_enable)) return 0;
    for (unsigned i = 0; i < sizeof whole / sizeof whole[0]; ++i) known |= ps->hash == whole[i];
    const int mask = b->mask[0] & 15;
    if (!known || (mask != 15 && mask != 7) || !lc_plain(st->rtv[0]->res) || !ld_quad_rect(st, dr, NULL, rect) || !ld_covers(st->rtv[0], rect)) return 0;
    return mask == 15 ? 2 : 1;
}

/* The quad that puts a picture of the same size back: grey 128, texture coordinates 0 to 1. */
static int lc_is_copy(const r10_state *st, const r10_draw *dr)
{
    const r10_view *from = st->ps.srv[0], *to = st->rtv[0];
    const r10_layout *l = st->layout;
    float factor[4];
    int rect[4];
    if (st->ps.shader->hash != 0xdf7a0491f87b63aaull || !from || !lc_alike(to->res, from->res) || !ld_quad_rect(st, dr, factor, rect)) return 0;
    for (int i = 0; i < 3; ++i) if (factor[i] != 128.0f / 255.0f) return 0;
    if (factor[3] != 1.0f) return 0;
    const float w = (float)to->res->desc.width, h = (float)to->res->desc.height;
    for (uint32_t n = 0; n < 4; ++n) {
        float p[2] = { -1, -1 }, t[2] = { -2, -2 };
        for (uint32_t i = 0; i < l->count; ++i) {
            const r10_element *e = &l->el[i];
            if (e->location != 0 && e->location != 2) continue;
            r10_resource *vb = st->vb[e->slot].buf;
            const uint8_t *data = vb ? r10_buffer_shadow(vb) : NULL;
            if (!data && vb) data = vb->host_copy;
            const uint64_t at = (uint64_t)st->vb[e->slot].offset + (uint64_t)(dr->vertex_lo + n) * st->vb[e->slot].stride + e->offset;
            if (!data || at + 8 > vb->desc.width || (e->location == 2 && e->format != 16)) return 0;
            memcpy(e->location ? t : p, data + at, 8);
        }
        if (!(fabsf(t[0] * w - p[0]) < 0.01f) || !(fabsf(t[1] * h - p[1]) < 0.01f)) return 0;
    }
    return 1;
}

/* Before every draw, outside of the queue's batch. 1: the draw is a copy that was noted. */
static int lc_draw(r10_device *d, const r10_draw *dr)
{
    r10_state *st = &d->st;
    const int flags = lc_flags();
    lc.overwrite = 0;
    if (!flags && !lc.dst && !lc.n) return 0;
    for (int i = lc.n - 1; i >= 0; --i) {
        r10_resource *r = lc.wait[i].res;
        if (!ly_holds(r) && (lc_reads(&st->ps, r) || lc_reads(&st->vs, r) || d->tracing)) lc_clear_first(d, r);
    }
    if ((flags & LC_BACK) && (flags & LC_COPIES) && lc_covers(st, dr) == 2 && lc_is_copy(st, dr) && lc_copy(d, st->rtv[0]->res, 0, 0, 0, 0, st->ps.srv[0]->res, 0, NULL)) { ++lc.back; return 1; }
    if (d->tracing || (ld.t && st->rtv_count && st->rtv[0] && st->rtv[0]->res == ld.t)) lc_make(d);      /* a direct light draws into another target than the bound one */
    int to_dst = 0, to_src = 0, covers = -1;
    for (uint32_t i = 0; i < st->rtv_count && lc.dst; ++i) if (st->rtv[i]) { to_dst |= st->rtv[i]->res == lc.dst; to_src |= st->rtv[i]->res == lc.src; }
    if (to_dst || to_src) {
        covers = lc_covers(st, dr);
        if (to_dst && !to_src && covers == 2 && !lc_reads(&st->ps, lc.dst)) { lc_changed(d); ++lc.unused; }
        else if (to_src && !to_dst && covers && !lc_reads(&st->ps, lc.src) && (covers == 2 || res_be(lc.src)->alpha_known)) {
            r10_view *v = st->rtv[0];
            const float c[4] = { 0, 0, 0, res_be(lc.src)->alpha };
            lc_swap(d);
            if (covers == 1) { gles_clear_rtv(d, v, c); covers = 0; }      /* only the alpha of the old content is still needed */
        } else lc_make(d);
    }
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    for (uint32_t i = 0; i < st->rtv_count; ++i) if (st->rtv[i] && st->rtv[i]->res->be && (b->mask[i] & 8)) res_be(st->rtv[i]->res)->alpha_known = 0;
    if (flags & LC_NOLOAD) {
        if (covers < 0) covers = lc_covers(st, dr);
        lc.overwrite = covers == 2 && !lc_reads(&st->ps, st->rtv[0]->res);
    }
    return 0;
}

/* The draw's framebuffer is bound and its state is set. */
static void lc_bound(r10_device *d)
{
    static const GLenum colour = GL_COLOR_ATTACHMENT0;
    r10_state *st = &d->st;
    ly_bound(st);
    if (lc.n && bound_fbo != LD_FBO) {
        const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
        const int scissor = st->raster ? st->raster->d.raster.scissor != 0 : 0;
        for (uint32_t i = 0; i < st->rtv_count; ++i) {
            const int k = st->rtv[i] && (b->mask[i] & 15) ? lc_waits(st->rtv[i]->res) : -1, mask = b->mask[i] & 15;
            if (k < 0) continue;
            if (lc.overwrite) { lc_remove(k); ++lc.dropped; continue; }
            if (ly_keeping()) continue;      /* the clear comes before the list */
            if (ld.quad_now) {      /* quad 1 of a light: only when it is not dropped */
                ld_late_cmd c = { 0, scissor, mask, { 0, 0, 0, 0 } };
                memcpy(c.colour, lc.wait[k].colour, sizeof c.colour);
                ld.late = glq_hold_cmd(ld_run_late, &c, sizeof c, "late clear"); ld.late_asked = 1;
                continue;
            }
            glDisable(GL_SCISSOR_TEST);
            gles_color_mask(i, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            glClearBufferfv(GL_COLOR, (GLint)i, lc.wait[k].colour);
            gles_color_mask(i, mask & 1, mask >> 1 & 1, mask >> 2 & 1, mask >> 3 & 1);
            if (scissor) glEnable(GL_SCISSOR_TEST);
            lc_remove(k); ++lc.inside;
        }
    }
    if (!lc.overwrite) return;
    lc.overwrite = 0; ++lc.noload;
    glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, 1, &colour);
}

/* What a view of the noted copy reads. */
static r10_resource *lc_source(r10_resource *r) { return lc.dst && r == lc.dst ? lc.src : r; }

static void ly_frame(r10_device *d);
static void lc_frame(r10_device *d, r10_resource *bb)
{
    ly_frame(d);
    lc_sync(d, bb);
    if (bb && bb->be) res_be(bb)->alpha_known = 0;
    if (++lc.frames % 600 || !(lc.noted + lc.noload + lc.waited)) return;
    R10_LOG("GLES: lazy copies in 600 frames: noted %u, by change of storage %u, never needed %u, made later %u; %u passes without a load, %u quads as copies; clears: %u waited, %u inside a pass, %u alone, %u dropped",
            lc.noted, lc.swapped, lc.unused, lc.made, lc.noload, lc.back, lc.waited, lc.inside, lc.early, lc.dropped);
    lc.noted = lc.swapped = lc.unused = lc.made = lc.noload = lc.back = lc.waited = lc.inside = lc.early = lc.dropped = 0;
}
#endif
