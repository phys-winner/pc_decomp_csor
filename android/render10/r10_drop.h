/* What a part of the frame costs (measurements only, the picture is wrong): CRYO_GLES_AB=DROP:0:<bits> leaves these draws out in half of the frames. The state
 * is set as always, only the last GL call is missing, so everything around it stays as in the game. Unlike CRYO_GLES_GPUSTATS this works with the command queue,
 * the direct lights and the half-size light, and it counts what a pass costs around its draws (loads and stores of the tiles). */
#ifndef R10_DROP_H
#define R10_DROP_H
enum { DROP_VOLUME = 1, DROP_HAZE = 2, DROP_FOCUS = 4, DROP_COPYBACK = 8, DROP_GLOW = 16, DROP_LIT = 32, DROP_ALBEDO = 64, DROP_LIGHT_QUADS = 128,
       DROP_COPIES = 256, DROP_CLEARS = 512, DROP_OVERLAY = 1024,
       DROP_LAYER_A = 2048, DROP_LAYER_B = 4096,      /* lit surfaces of the first and of the second material layer (surface, ice) */
       DROP_FLAKES = 8192 };
static int drop_layer, drop_in_layer;      /* every light: draws of layer A into T, quads, draws of layer B into T, quads */
#define DROP_FULL 1000u          /* targets at least this wide are "full size"; the measurements are made at 1200 and 2400 */
static int drop_bits(void) { return ab_pick(AB_DROP, 0); }

static int drop_draw(const r10_state *st, const r10_shader *ps, const r10_resource *t)
{
    const int bits = drop_bits();
    const r10_view *to = st->rtv_count ? st->rtv[0] : NULL;
    const int lit = to && to->res == t;
    if (lit && !drop_in_layer) ++drop_layer;
    if (to) drop_in_layer = lit;
    if (!bits) return 0;
    if (lit && (bits & (drop_layer & 1 ? DROP_LAYER_A : DROP_LAYER_B))) return 1;
    if (ps && (bits & DROP_FLAKES) && (uint32_t)(ps->hash >> 32) == 0x815176B6) return 1;
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : NULL;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : NULL;
    const uint32_t name = ps ? (uint32_t)(ps->hash >> 32) : 0;
    const int blend = b && b->enable[0], mask = b ? b->mask[0] : 15;
    if (z && z->stencil_enable && st->dsv && !mask) return bits & DROP_VOLUME;
    if (!to) return 0;
    const uint32_t w = to->res->desc.width >> to->first_mip;
    if (name == 0xC5E88718 || name == 0x1C7ECC33 || name == 0x815176B6) return bits & DROP_HAZE;
    if (name == 0x3FF01838 || name == 0xB30D5717) return bits & DROP_FOCUS;
    if (w < DROP_FULL && w > 64) return bits & DROP_GLOW;
    if (name == 0xDF7A0491) return bits & (blend ? DROP_LIGHT_QUADS : DROP_COPYBACK);
    if (name == 0x320635B2) return bits & DROP_LIGHT_QUADS;
    if (name == 0x3A160105 || name == 0x76BAB175) return bits & DROP_OVERLAY;
    if (z && st->dsv && z->depth_enable && z->depth_func == 3)
        return bits & (to->res->is_backbuffer ? DROP_ALBEDO : DROP_LIT);
    return 0;
}

/* CRYO_GLES_LAYERSTAT=1: every 300 frames, how much of the ice layer's alpha is exactly 1 or 0, read back before the quad that blends it over the picture. */
static uint8_t *gles_read_rgba(r10_device *d, r10_resource *r, uint32_t sub, uint32_t *w, uint32_t *h);
static void drop_stat(r10_device *d, const r10_draw *dr)
{
    static int on = -1; static unsigned long long last;
    if (on < 0) { const char *e = getenv("CRYO_GLES_LAYERSTAT"); on = e && atoi(e); }
    const r10_state *st = &d->st;
    if (!on || d->frame < last + 300 || dr->count != 6 || !st->ps.shader || (st->ps.shader->hash >> 32) != 0xDF7A0491 || !st->blend || !st->ps.srv[0] || !st->rtv[0]) return;
    const r10_blend_desc *b = &st->blend->d.blend;
    if (!b->enable[0] || b->src != 5 || b->dst != 6 || st->rtv[0]->res->desc.width < DROP_FULL) return;
    uint32_t w = 0, h = 0, n[6] = { 0 };
    uint8_t *p = gles_read_rgba(d, st->ps.srv[0]->res, 0, &w, &h);
    last = d->frame;
    if (!p) return;
    for (size_t i = 0; i < (size_t)w * h; ++i) { const uint8_t a = p[4 * i + 3]; ++n[a == 255 ? 0 : a >= 250 ? 1 : a >= 128 ? 2 : a > 5 ? 3 : a ? 4 : 5]; }
    free(p);
    const double all = (double)w * h / 100;
    R10_LOG("GLES: ice layer frame %llu %ux%u: alpha 255: %.1f %%, 250-254: %.1f %%, 128-249: %.1f %%, 6-127: %.1f %%, 1-5: %.1f %%, 0: %.1f %%", (unsigned long long)d->frame, w, h,
            n[0] / all, n[1] / all, n[2] / all, n[3] / all, n[4] / all, n[5] / all);
}
#endif
