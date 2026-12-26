/* Work of the fragment shaders that no pixel shows (CRYO_GLES_FRAGOPTS, a sum of bits, default 525 = 1 + 4 + 8 + 512, on a Mali before Valhall also 256):
 * 1  Particles (particle.fx: snow, haze, smoke) with SRC_ALPHA blending and no depth, stencil or alpha write: the shader samples the particle's
 *    texture first and stops where the final alpha stays below half a step of an 8 bit target. dst + a * (src - dst) is dst there after rounding.
 *    gfx/snow/snowflakes01.tga is empty in 99 % of its texels, snowyhaze01.tga in 60 %, the smoke textures in 23-61 %. Both textures with a mip
 *    level from derivatives are sampled before the discard, the depth texture has one level and is read by textureLod.
 * 2  The emulation of alpha to coverage puts a discard into every pixel shader. With this bit only draws that use alpha to coverage get it. No
 *    gain expected: the shaders that fill the depth buffer have the game's own alpha test, so they write depth late with and without it.
 * 4  The relief loop of the surface shaders (128 shaders, always two passes, proven by tools/frag_loops.py) written out: no branches. Same results.
 * 8  saturate as clamp() in the place of four comparisons and selections. Same results for all numbers, NaN is left to the GPU.
 * 16 Without `precise`: a product and a sum may become one instruction. Changes the last bits of a colour.
 * 128 With bit 1: the tests of the particle shader are branches, not discards in a row, because a driver may run a shader to its end after a discard. A
 *    fragment without alpha reads one texture, one that the depth hides two, and the light map is read (with the same derivatives) only for the rest.
 * 32 Lit surfaces (62 shaders) multiply all of their result with the projected image of the light. It is read first, and where it is black (outside the
 *    cone of a lamp) the shader ends with 0 before the relief loop and the other textures. At the rim of the black part the level of detail of the other
 *    textures can differ, where the light is close to 0.
 * 256 The blur of the glow and of the bloom takes 7 reads between texels, not 13 at texels. The filter's fraction has 8 bits: a value can be off by one.
 * 512 Depth of field (two passes over the whole picture, 13 reads each): one read where the picture is sharp; where it is blurred in full 7 reads if the
 *    game samples it with a filter, else the game's 13. A value can be off by one where it is blurred, the same where it is sharp.
 * 64 Quads and boxes that are blended into an 8 bit target (light accumulation, fog, screen effects) drop the fragments that add nothing. */
#ifndef R10_FRAGOPTS_H
#define R10_FRAGOPTS_H

#include "r10_fragtext.h"
enum { EARLY_PROGRAM = 4, A2C_PROGRAM = 5, ZERO_PROGRAM = 5, HALF_PROGRAM = 7, BLUR_PROGRAM = 12, FOCUS_PROGRAM = 13, LIGHT_PROGRAM = 15 };   /* ZERO_PROGRAM + ZERO_ALPHA or ZERO_ADD, HALF_PROGRAM + 1 to 4 (hp_wants), FOCUS_PROGRAM + 1 with a filter */    /* gl_program.solid */

static int frag_opts(void)
{
    static int flags = -1;
    if (flags < 0) {
        const char *e = getenv("CRYO_GLES_FRAGOPTS");
        flags = e ? atoi(e) : caps.old_mali ? 525 | 256 : 525;
        if (flags) R10_LOG("GLES: fragopts %d", flags);
    }
    return ab_pick(AB_FRAGOPTS, flags);
}

static int frag_is_particle(uint64_t hash)      /* particle_00.fxo, particle_06.fxo */
{
    return hash == UINT64_C(0x815176b653e34a22) || hash == UINT64_C(0x32d6f7c7dc6c2e21);
}

static int frag_view_unorm8(const r10_view *v)
{
    return v && v->res && (v->format == 28 || (!v->format && v->res->desc.format == 28));       /* R8G8B8A8_UNORM */
}

/* Does this draw leave every pixel alone where the shader's alpha is 0? */
static int frag_wants_early(const r10_state *st, const r10_shader *ps)
{
    if (!(frag_opts() & FRAG_EARLY) || !ps || !frag_is_particle(ps->hash) || !st->blend || st->rtv_count < 1 || !frag_view_unorm8(st->rtv[0])) return 0;
    for (uint32_t i = 1; i < st->rtv_count; ++i) if (st->rtv[i]) return 0;
    const r10_blend_desc *b = &st->blend->d.blend;
    if (!b->enable[0] || b->alpha_to_coverage || b->src != D3D10_BLEND_SRC_ALPHA || b->op != D3D10_BLEND_OP_ADD || (b->mask[0] & 8) ||
        (b->dst != D3D10_BLEND_INV_SRC_ALPHA && b->dst != D3D10_BLEND_ONE)) return 0;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    if (st->dsv && ((z->depth_enable && z->depth_write_mask) || z->stencil_enable)) return 0;
    const r10_view *depth = st->ps.srv[0];
    const r10_state_object *s = st->ps.sampler[0];
    /* one level, and the same filter for smaller and larger: the level of detail makes no difference */
    if (!depth || !depth->res || depth->res->desc.mips != 1 || !s) return 0;
    uint32_t filter = s->d.sampler.filter;
    return filter == 0 || filter == 1 || filter == 0x14 || filter == 0x15;
}

static const float *ld_constants(const r10_stage_state *stage, uint32_t registers);
/* The 7 reads are the same as the 13 only when a step of the blur is one texel and the sampler filters. */
static int frag_wants_blur(const r10_state *st, const r10_shader *ps)
{
    if (!(frag_opts() & FRAG_BLUR) || !ps || (ps->hash != FRAG_BLUR_ROWS && ps->hash != FRAG_BLUR_COLUMNS) || !st->viewports) return 0;
    const r10_view *v = st->ps.srv[0];
    const r10_state_object *s = st->ps.sampler[0];
    const float *window = ld_constants(&st->vs, 6);        /* register 5: the vertex shader's step is 1 / window.zw */
    if (!v || !v->res || !s || !window || v->res->desc.mips != 1 || (s->d.sampler.filter != 0x14 && s->d.sampler.filter != 0x15)) return 0;
    const float w = (float)v->res->desc.width, h = (float)v->res->desc.height;
    return window[22] == w && window[23] == h && (float)st->viewport[0].w == w && (float)st->viewport[0].h == h;
}

/* The kernel, the step of one texel and a picture drawn 1:1 are what frag_focus_text() was written for. 0: no, or the program: it depends on the filter. The
 * first draw that does not fit is logged with the reason. */
static int frag_wants_focus(const r10_state *st, const r10_shader *ps)
{
    if (!(frag_opts() & FRAG_FOCUS) || !ps || (ps->hash != FRAG_FOCUS_ROWS && ps->hash != FRAG_FOCUS_COLUMNS)) return 0;
    static int logged;
    const char *why = NULL;
    const r10_view *v = st->ps.srv[1], *z = st->ps.srv[0];
    const r10_state_object *s = st->ps.sampler[1];
    const float *window = ld_constants(&st->vs, 7), *m = ld_constants(&st->ps, FRAG_FOCUS_KERNEL + 13);     /* register 6 of the vertex shader: v2.zw = 1 / window.zw */
    const uint32_t filter = s ? s->d.sampler.filter : 0xFFFFu;
    if (!v || !v->res || !z || !z->res || !st->viewports) why = "textures";
    else if (!window || !m) why = "constants";
    else if (filter != 0 && filter != 1 && filter != 0x14 && filter != 0x15) why = "filter";
    else {
        const float w = (float)v->res->desc.width, h = (float)v->res->desc.height;
        if (v->res->desc.mips != 1 || z->res->desc.mips != 1) why = "mip levels";
        else if (window[26] != w || window[27] != h) why = "step";
        else if (z->res->desc.width != v->res->desc.width || z->res->desc.height != v->res->desc.height || (float)st->viewport[0].w != w || (float)st->viewport[0].h != h) why = "size";
        for (int i = -6; i <= 6 && !why; ++i) {
            const float *k = m + (FRAG_FOCUS_KERNEL + 6 + i) * 4;
            if (k[0] != (float)i || fabsf(k[1] - frag_focus_weight[i < 0 ? -i : i]) > 1e-6f) why = "kernel";
        }
    }
    if (!why) return FOCUS_PROGRAM + (filter >= 0x14);
    if (!logged++) R10_LOG("GLES: depth of field as in the game: %s (filter %#x, window %g %g)", why, filter, window ? window[26] : 0.0, window ? window[27] : 0.0);
    return 0;
}

/* Kind of frag_zero_text for a small blended draw, or ZERO_NONE. Quad 1 of a light always adds 1 to the alpha: no fragment to drop. */
static int frag_wants_zero(const r10_state *st, const r10_shader *ps, uint32_t count)
{
    if (!(frag_opts() & FRAG_ZERO) || !ps || !st->blend || st->rtv_count < 1 || !frag_view_unorm8(st->rtv[0])) return ZERO_NONE;
    if ((count > 36 && ps->hash != UINT64_C(0x10a21baea5ca01b3)) || ps->hash == UINT64_C(0xa4470d3c2aa1ede2)) return ZERO_NONE;
    for (uint32_t i = 1; i < st->rtv_count; ++i) if (st->rtv[i]) return ZERO_NONE;
    const r10_blend_desc *b = &st->blend->d.blend;
    if (!b->enable[0] || b->alpha_to_coverage || b->op != D3D10_BLEND_OP_ADD || !(b->mask[0] & 7)) return ZERO_NONE;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    if (st->dsv && ((z->depth_enable && z->depth_write_mask) || z->stencil_enable)) return ZERO_NONE;
    if (b->src == D3D10_BLEND_SRC_ALPHA && (b->dst == D3D10_BLEND_INV_SRC_ALPHA || b->dst == D3D10_BLEND_ONE)) return b->mask[0] & 8 ? ZERO_NONE : ZERO_ALPHA;
    if (b->src != D3D10_BLEND_ONE || b->dst != D3D10_BLEND_ONE) return ZERO_NONE;
    return !(b->mask[0] & 8) || (b->op_alpha == D3D10_BLEND_OP_ADD && b->src_alpha == D3D10_BLEND_ONE && b->dst_alpha == D3D10_BLEND_ONE) ? ZERO_ADD : ZERO_NONE;
}
#endif
