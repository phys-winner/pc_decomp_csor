/* CRYO_GLES_DRAWPROBE=N (test aid): an occlusion query around every draw. Every N frames the log gets one frame of draws ("DP" lines: pass state, light and
 * model of the engine, indices, any sample or none) and the totals per pass since the last time ("DPT"). Everything runs on the GL thread. */
typedef struct { uint32_t light, model, flags, rt, z, blend, ps, vs, count; uint16_t vw, vh; uint32_t off; } dp_key;
enum { DP_SLOTS = 6, DP_MAX = 4096 };
static struct { GLuint q[DP_MAX]; dp_key k[DP_MAX]; unsigned n; } *dp_slot;
static unsigned dp_at, dp_frames; static int dp_engine_query, dp_open;
typedef struct { uint32_t rt, z, blend, flags, draws, none; uint64_t idx, idx_none; } dp_sum;
static dp_sum dp_sums[64];
static int dp_every(void)
{
    static int n = -1;
    if (n < 0) { const char *e = getenv("CRYO_GLES_DRAWPROBE"); n = e ? atoi(e) : 0; }
    return n;
}
static void dp_end_gl(void *p);
static void dp_begin_gl(void *p)
{
    if (dp_open) dp_end_gl(NULL);   /* a draw that returned early */
    if (!dp_slot) { dp_slot = calloc(DP_SLOTS, sizeof *dp_slot); for (int i = 0; i < DP_SLOTS; ++i) glGenQueries(DP_MAX, dp_slot[i].q); }
    unsigned n = dp_slot[dp_at].n;
    if (n >= DP_MAX) return;
    dp_slot[dp_at].k[n] = *(const dp_key *)p;
    glBeginQuery(GL_ANY_SAMPLES_PASSED, dp_slot[dp_at].q[n]);
    dp_open = 1;
}
static void dp_end_gl(void *p)
{
    (void)p;
    if (!dp_open) return;
    dp_open = 0; glEndQuery(GL_ANY_SAMPLES_PASSED); ++dp_slot[dp_at].n;
}
static void dp_frame_gl(void *p)
{
    int every = *(const int *)p;
    if (!dp_slot) return;
    ++dp_frames; dp_at = (dp_at + 1) % DP_SLOTS;
    int full = dp_frames % (unsigned)every == 0;
    for (unsigned i = 0; i < dp_slot[dp_at].n; ++i) {
        GLuint any = 0; dp_key *k = &dp_slot[dp_at].k[i]; dp_sum *s = NULL;
        glGetQueryObjectuiv(dp_slot[dp_at].q[i], GL_QUERY_RESULT, &any);
        if (full) R10_LOG("DP %u light %d model %x flags %x rt %u z %u bl %u ps %08x vs %08x n %u vp %ux%u any %u off %x", i, (int)k->light, k->model, k->flags, k->rt, k->z, k->blend, k->ps, k->vs, k->count, k->vw, k->vh, any, k->off);
        for (int j = 0; j < 64 && !s; ++j) {
            if (!dp_sums[j].draws) { dp_sums[j].rt = k->rt; dp_sums[j].z = k->z; dp_sums[j].blend = k->blend; dp_sums[j].flags = k->flags; }
            if (dp_sums[j].rt == k->rt && dp_sums[j].z == k->z && dp_sums[j].blend == k->blend && dp_sums[j].flags == k->flags) s = &dp_sums[j];
        }
        if (s) { ++s->draws; s->idx += k->count; if (!any) { ++s->none; s->idx_none += k->count; } }
    }
    dp_slot[dp_at].n = 0;
    if (full) {
        for (int j = 0; j < 64 && dp_sums[j].draws; ++j)
            R10_LOG("DPT rt %u z %u bl %u flags %x: draws/frame %.1f none %.1f indices/frame %.0f none %.0f", dp_sums[j].rt, dp_sums[j].z, dp_sums[j].blend, dp_sums[j].flags,
                    (double)dp_sums[j].draws / every, (double)dp_sums[j].none / every, (double)dp_sums[j].idx / every, (double)dp_sums[j].idx_none / every);
        memset(dp_sums, 0, sizeof dp_sums);
    }
}
/* Where the vertices of the draw lie, with the engine's world * view * projection at B85E68. Bits: 1 all outside one plane of the view (row vectors), 2 the same
 * with the matrix transposed, 4 / 8 the same for the eight corners of their box, 0x10 / 0x20 all outside the scissor rectangle, 0x100 not known (no copy of the
 * vertices, skinned, or not three floats). */
static unsigned dp_outcode(const float *m, int t, const float *p, const r10_rect *sc, const r10_viewport *vp, unsigned *scode)
{
    float c[4];
    for (int i = 0; i < 4; ++i) c[i] = t ? p[0] * m[i * 4] + p[1] * m[i * 4 + 1] + p[2] * m[i * 4 + 2] + m[i * 4 + 3] : p[0] * m[i] + p[1] * m[4 + i] + p[2] * m[8 + i] + m[12 + i];
    unsigned o = (c[0] < -c[3] ? 1u : 0u) | (c[0] > c[3] ? 2u : 0u) | (c[1] < -c[3] ? 4u : 0u) | (c[1] > c[3] ? 8u : 0u) | (c[2] < 0 ? 16u : 0u) | (c[2] > c[3] ? 32u : 0u);
    if (scode) {
        *scode = o;
        if (sc && vp && c[3] > 0) {
            float x = (float)vp->x + (c[0] / c[3] * .5f + .5f) * (float)vp->w, y = (float)vp->y + (.5f - c[1] / c[3] * .5f) * (float)vp->h;
            *scode |= (x < (float)sc->l ? 64u : 0u) | (x > (float)sc->r ? 128u : 0u) | (y < (float)sc->t ? 256u : 0u) | (y > (float)sc->b ? 512u : 0u);
        }
    }
    return o;
}
static uint32_t dp_where(r10_state *st, const r10_draw *dr)
{
    const r10_layout *l = st->layout; r10_resource *ib = st->ib;
    if (!l || !l->count || !dr->indexed || !ib) return 0x100;
    const r10_element *e = &l->el[0];
    r10_resource *vb = st->vb[e->slot].buf;
    const uint8_t *v = vb ? r10_buffer_shadow(vb) : NULL, *x = r10_buffer_shadow(ib);
    if (!v && vb) v = vb->host_copy;
    if (!x) x = ib->host_copy;
    if (!v || !x || e->format != 6) return 0x100;
    uint32_t stride = st->vb[e->slot].stride, base = st->vb[e->slot].offset + e->offset, isize = st->ib_format == 42 ? 4 : 2, at = st->ib_offset + dr->first * isize;
    if (at + dr->count * isize > ib->desc.width) return 0x100;
    const float *m = (const float *)GPTR(0x00B85E68u);
    const r10_rect *sc = st->raster && st->raster->d.raster.scissor && st->scissors ? &st->scissor[0] : NULL;
    const r10_viewport *vp = st->viewports ? &st->viewport[0] : NULL;
    unsigned a[4] = { ~0u, ~0u, ~0u, ~0u }, s[2] = { ~0u, ~0u }; float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    for (uint32_t i = 0; i < dr->count; ++i) {
        uint32_t n = isize == 4 ? ((const uint32_t *)(x + at))[i] : ((const uint16_t *)(x + at))[i], o = base + (uint32_t)((int32_t)n + dr->base_vertex) * stride;
        float p[3]; unsigned c;
        if (o + 12 > vb->desc.width) return 0x100;
        memcpy(p, v + o, 12);
        for (int j = 0; j < 3; ++j) { if (p[j] < lo[j]) lo[j] = p[j]; if (p[j] > hi[j]) hi[j] = p[j]; }
        a[0] &= dp_outcode(m, 0, p, sc, vp, &c); s[0] &= c;
        a[1] &= dp_outcode(m, 1, p, sc, vp, &c); s[1] &= c;
    }
    for (int i = 0; i < 8; ++i) {
        float p[3] = { i & 1 ? hi[0] : lo[0], i & 2 ? hi[1] : lo[1], i & 4 ? hi[2] : lo[2] };
        a[2] &= dp_outcode(m, 0, p, NULL, NULL, NULL); a[3] &= dp_outcode(m, 1, p, NULL, NULL, NULL);
    }
    return (a[0] ? 1u : 0u) | (a[1] ? 2u : 0u) | (a[2] ? 4u : 0u) | (a[3] ? 8u : 0u) | (s[0] ? 16u : 0u) | (s[1] ? 32u : 0u) | (sc ? 64u : 0u);
}
static void dp_begin(r10_state *st, const r10_draw *dr)
{
    if (dp_engine_query) return;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    dp_key k = { MEM32(0x6BAFD4), MEM32(0x1F81010), MEM32(0x6BAFD0), st->rtv[0] ? res_be(st->rtv[0]->res)->id : 0,
                 z->depth_enable ? (uint32_t)z->depth_func + (z->depth_write_mask ? 100u : 0u) : 0u, b->enable[0] ? 1u : 0u,
                 (uint32_t)(st->ps.shader ? st->ps.shader->hash : 0), (uint32_t)(st->vs.shader ? st->vs.shader->hash : 0), dr->count,
                 st->viewports ? (uint16_t)st->viewport[0].w : 0, st->viewports ? (uint16_t)st->viewport[0].h : 0, 0 };
    if (MEM32(0x6BAFD0) & 2) k.off = dp_where(st, dr);
    glq_run_async(dp_begin_gl, &k, sizeof k);
}
static void dp_end(void) { int x = 0; if (!dp_engine_query) glq_run_async(dp_end_gl, &x, sizeof x); }
