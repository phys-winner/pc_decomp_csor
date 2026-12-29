/* The ice over the screen (script GUI_Render_FrozenMask): how strong it is, and the ammo counter above it.
 * The game draws the ice with two quads at the end of the frame: froze_refract.fx (the picture, bent) and froze_screen.fx (the ice itself), both into the back
 * buffer with SRC_ALPHA, INV_SRC_ALPHA. The strength of the player is a factor of their alpha; at 0 the quads are left out, at 1 the original program runs.
 * The ammo counter is a set of models of the 3D pass and is in the picture long before. While there is ice, the draws of these models are noted (only the names of
 * buffers and textures, no GL work). The first ice quad of the frame draws them again into a mask as large as the back buffer, and the ice leaves out what the
 * mask covers. That happens where the pass of the back buffer ends anyway: the game copies it for the refraction there.
 * Frames without ice cost nothing; the first frame with ice has no mask yet. CRYO_ICE_MASK=0: the counter stays under the ice. */
#ifndef R10_ICEMASK_H
#define R10_ICEMASK_H
extern int void_cryo_viewmodel_is_ammo(void);      /* android/host/cryo_aspect.c, guest thread */
extern float void_cryo_ice_opacity(void);

#define ICE_REFRACT UINT64_C(0x3a160105924299e8)   /* the pixel shaders in shaders/sm_4_0/froze_refract_00.fxo and froze_screen_00.fxo, */
#define ICE_SCREEN UINT64_C(0x76bab175f1ea230a)    /* the same in Anisotropy/ */
#define ICE_UNIT 15
enum { IM_DRAWS = 64, IM_ELEMENTS = 16, IM_UBOS = 8, IM_TEXTURES = 16, IM_FRAMES = 8 };
typedef struct {
    r10_shader *vs, *ps;
    int kind, indexed, elements, ubos, textures;    /* kind: MASK_PROGRAM + 0 opaque, 1 blended, 2 alpha to coverage */
    r10_raster_desc raster;
    r10_viewport view;
    GLenum mode, index_type;
    GLsizei count, instances;
    GLint first;
    uintptr_t at;
    int32_t base_vertex, base_instance;
    GLuint ib;
    uint32_t generation;                            /* the oldest part of the ring that it reads */
    uint32_t slots;
    r10_element el[IM_ELEMENTS];
    gles_vb_shadow vb[16];
    struct { GLuint binding; gles_ubo_shadow b; } ub[IM_UBOS];
    struct { GLuint unit; gles_tex_shadow t; } tex[IM_TEXTURES];
} im_draw;
static struct {
    im_draw draw[IM_DRAWS];
    int n, now, seen, failed;                       /* now: the ice quad that is being drawn, 1 with the strength, 2 also with the mask */
    uint64_t noted, ice, masked;                    /* frames: of the notes, of the last ice, of the mask */
    float opacity;
    GLuint tex, fbo;
    int32_t w, h;
} im;

static int im_enabled(void)
{
    if (caps.minor < 2) return 0;
    static int on = -1;
    if (on < 0) { const char *e = getenv("CRYO_ICE_MASK"); on = e ? atoi(e) != 0 : 1; if (!on) R10_LOG("GLES: ammo counter above the ice off"); }
    return on && !im.failed;
}
static int im_is_ice(const r10_shader *ps) { return ps && (ps->hash == ICE_REFRACT || ps->hash == ICE_SCREEN); }

/* ---- shaders */
static char *im_append(char *text, const char *line)
{
    char *end = text ? strrchr(text, '}') : NULL, *out = end ? (char *)malloc(strlen(text) + strlen(line) + 1) : NULL;
    if (out) sprintf(out, "%.*s%s%s", (int)(end - text), text, line, end);
    free(text);
    return out;
}
static char *im_ice_text(char *text, uint64_t hash, int mask)
{
    text = frag_replace(text, "out vec4 o0;\n", mask ? "out vec4 o0;\nlayout(binding = 15) uniform highp sampler2D cryo_ice_mask;\nuniform highp vec4 cryo_ice;\n"
                                                    : "out vec4 o0;\nuniform highp vec4 cryo_ice;\n");
    /* The bent picture has the counter in it: next to the counter it must not be fetched, or there are pieces of it around the real one. */
    if (mask && hash == ICE_REFRACT)
        text = frag_replace(text, "r0 = texture(bs_ps_t0_s0, r0.xyxx.xy);",
                            "if (texture(cryo_ice_mask, r0.xy).x > 0.0) r0.xy = gl_FragCoord.xy * cryo_ice.xy;\n    r0 = textureLod(bs_ps_t0_s0, r0.xyxx.xy, 0.0);");
    return im_append(text, mask ? "    o0.w *= cryo_ice.z * (1.0 - texture(cryo_ice_mask, gl_FragCoord.xy * cryo_ice.xy).x);\n" : "    o0.w *= cryo_ice.z;\n");
}
static GLuint im_fragment(r10_shader *ps, int solid)
{
    static GLuint plain;
    static const char *const names[5] = { "ice with a strength", "ice around the ammo counter", "mask, opaque", "mask, blended", "mask, alpha to coverage" };
    gl_shader *f = ps ? (gl_shader *)ps->be : NULL;
    const int i = solid - ICE_PROGRAM;
    if (!ps) {
        if (!plain) plain = compile(GL_FRAGMENT_SHADER, "#version 320 es\nprecision highp float;\nlayout(location = 0) out vec4 o0;\nvoid main() { o0 = vec4(1.0); }\n", "mask without shader");
        return plain;
    }
    if (!f || f->ice_tried[i]) return f ? f->ice_id[i] : 0;
    f->ice_tried[i] = 1;
    char *text;
    if (solid < MASK_PROGRAM) text = im_ice_text(frag_text(shader_text(ps->lib), ps->hash, frag_opts()), ps->hash, i);
    else {      /* its own discards (alpha test) stay */
        text = shader_text_original(ps->lib);
        if (text && !strstr(text, "out vec4 o0;\n")) { free(text); text = NULL; }
        text = im_append(text, solid == MASK_PROGRAM ? "    o0 = vec4(1.0);\n" : solid == MASK_PROGRAM + 1 ? "    o0 = vec4(o0.w);\n" : "    o0 = vec4(o0.w < 0.5 ? 0.0 : 1.0);\n");
    }
    if (text) f->ice_id[i] = compile(GL_FRAGMENT_SHADER, text, names[i]);
    free(text);
    R10_LOG("GLES: shader %016llx, %s: %s", (unsigned long long)ps->hash, names[i], f->ice_id[i] ? "ready" : "fallback");
    return f->ice_id[i];
}

/* ---- the draws of the counter */
/* Something with a GL name goes away; a shader comes with s. */
static void im_gone(int buffer, GLuint id, const r10_shader *s)
{
    for (int i = 0; i < im.n; ++i) {
        const im_draw *c = &im.draw[i];
        int hit = s && (c->vs == s || c->ps == s);
        if (!s && buffer) {
            hit |= c->indexed && c->ib == id;
            for (int k = 0; k < 16; ++k) hit |= (c->slots >> k & 1) && c->vb[k].buf == id;
        } else if (!s) for (int k = 0; k < c->textures; ++k) hit |= c->tex[k].t.tex == id;
        if (hit) { im.n = 0; return; }
    }
}
static void im_sampler_gone(GLuint id)
{
    for (int i = 0; i < im.n; ++i) for (int k = 0; k < im.draw[i].textures; ++k) if (id && im.draw[i].tex[k].t.sampler == id) { im.n = 0; return; }
}

/* Is this a draw of an ammo model that covers pixels? The program for the mask, else 0. The engine sets the lens of a model in hand, then the depth range 0 to 0.5,
 * draws the model and takes both back (android/native/draw_body.c), so at a draw with this range the lens is the one of the model. */
static int im_wants(const r10_device *d)
{
    const r10_state *st = &d->st;
    if (!im.seen || d->frame - im.ice > IM_FRAMES || !im_enabled() || !st->viewports || !(st->viewport[0].maxz > 0.01f && st->viewport[0].maxz <= 0.51f)) return 0;
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    const r10_depth_desc *z = st->depth ? &st->depth->d.depth : &default_depth;
    const r10_view *to = st->rtv_count ? st->rtv[0] : NULL;
    const int equal = z->depth_enable && z->depth_func == D3D10_COMPARISON_EQUAL;      /* light and colour over the surface that is there already */
    int kind = 0;
    if (!to || !d->backbuffer || (!(b->mask[0] & 7) && !(z->depth_enable && z->depth_write_mask))) return 0;
    if (!b->enable[0] || (b->src == D3D10_BLEND_ONE && b->dst == D3D10_BLEND_ZERO)) kind = equal ? 0 : b->alpha_to_coverage ? MASK_PROGRAM + 2 : MASK_PROGRAM;
    else if (b->src == D3D10_BLEND_SRC_ALPHA && b->dst == D3D10_BLEND_INV_SRC_ALPHA) kind = MASK_PROGRAM + 1;
    if (!kind || !void_cryo_viewmodel_is_ammo()) return 0;
    if (to->first_mip || to->res->desc.width != d->backbuffer->desc.width || to->res->desc.height != d->backbuffer->desc.height) {
        static int told;
        if (!told) { told = 1; R10_LOG("GLES: ammo model in a target of %ux%u, not used for the mask", to->res->desc.width, to->res->desc.height); }
        return 0;
    }
    return kind;
}
static void im_textures(im_draw *c, const r10_shader *s)
{
    if (!s || !s->lib) return;
    const r10_lib_combined *u = (const r10_lib_combined *)r10_lib_at(s->lib->combined);
    for (uint32_t i = 0; i < s->lib->combined_count && c->textures < IM_TEXTURES; ++i)
        if (u[i].unit < GLES_TEX_UNITS && shadow_tex[u[i].unit].valid) { c->tex[c->textures].unit = u[i].unit; c->tex[c->textures++].t = shadow_tex[u[i].unit]; }
}
static void im_ubos(im_draw *c, const r10_shader *s)
{
    if (!s || !s->lib) return;
    const r10_lib_ubo *u = (const r10_lib_ubo *)r10_lib_at(s->lib->ubos);
    for (uint32_t i = 0; i < s->lib->ubo_count && c->ubos < IM_UBOS; ++i) if (u[i].binding < GLES_UBO_BINDS && shadow_ubo[u[i].binding].valid) {
        const gles_ubo_shadow *b = &shadow_ubo[u[i].binding];
        c->ub[c->ubos].binding = u[i].binding; c->ub[c->ubos++].b = *b;
        if (b->buf == ring_buffer && b->gen < c->generation) c->generation = b->gen;
    }
}
static void im_ring(im_draw *c, GLuint name, r10_resource *r)
{
    if (name == ring_buffer && r && r->be && res_be(r)->slice_generation < c->generation) c->generation = res_be(r)->slice_generation;
}
/* After the draw: everything it needs is bound and in the shadows. */
static void im_note(r10_device *d, int kind, const r10_draw *dr, GLenum mode, GLint first, GLenum index_type, uintptr_t at, int32_t base_vertex)
{
    r10_state *st = &d->st;
    const r10_layout *l = st->layout;
    if (im.noted != d->frame) { im.noted = d->frame; im.n = 0; }
    if (im.n == IM_DRAWS || (l && l->count > IM_ELEMENTS)) {
        static int told;
        if (!told) { told = 1; R10_LOG("GLES: ammo mask: a draw left out (%d noted, %u vertex elements)", im.n, l ? l->count : 0); }
        return;
    }
    im_draw *c = &im.draw[im.n++];
    memset(c, 0, sizeof *c);
    c->vs = st->vs.shader; c->ps = st->ps.shader; c->kind = kind;
    c->raster = st->raster ? st->raster->d.raster : default_raster;
    c->view = st->viewport[0];
    c->mode = mode; c->count = (GLsizei)dr->count; c->instances = (GLsizei)dr->instances; c->first = first;
    c->indexed = dr->indexed != 0; c->index_type = index_type; c->at = at; c->ib = shadow_ib;
    c->base_vertex = base_vertex; c->base_instance = (int32_t)dr->first_instance;
    c->generation = ring_generation;
    if (l) {
        c->elements = (int)l->count;
        memcpy(c->el, l->el, l->count * sizeof *c->el);
        for (uint32_t k = 0; k < 16 && k < R10_VB_SLOTS; ++k) if (l->slot_mask >> k & 1) { c->slots |= 1u << k; c->vb[k] = shadow_vb[k]; im_ring(c, shadow_vb[k].buf, st->vb[k].buf); }
    }
    if (c->indexed) im_ring(c, c->ib, st->ib);
    im_ubos(c, c->vs); im_ubos(c, c->ps);
    im_textures(c, c->vs); im_textures(c, c->ps);
}

/* ---- the mask */
static int im_make(int32_t w, int32_t h)
{
    if (im.tex && im.w == w && im.h == h) return 1;
    gles_active_texture(GL_TEXTURE0);
    if (im.tex) { glDeleteFramebuffers(1, &im.fbo); glDeleteTextures(1, &im.tex); }
    im.w = w; im.h = h;
    glGenTextures(1, &im.tex);
    glBindTexture(GL_TEXTURE_2D, im.tex);
    gles_invalidate_textures();
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_R8, w, h);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glGenFramebuffers(1, &im.fbo);
    gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, im.fbo);
    bound_fbo = 0xFFFFFFFFu;
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, im.tex, 0);
    const GLenum status = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
    R10_LOG("GLES: ammo mask %dx%d status %04X", (int)w, (int)h, status);
    if (status != GL_FRAMEBUFFER_COMPLETE) im.failed = 1;
    return !im.failed;
}
static int im_replay(const im_draw *c)
{
    if (RING_STALE(c->generation)) return 0;
    gl_program *prog = program_for(c->vs, c->ps, c->kind);
    if (!prog->id || prog->solid != c->kind) return 0;
    gles_use_program(prog->id);
    gles_program_params(prog);
    gles_set_base_vertex(prog, c->base_vertex);
    gles_set_base_instance(prog, c->base_instance);
    const r10_raster_desc *r = &c->raster;
    if (r->cull == D3D10_CULL_NONE) glDisable(GL_CULL_FACE);
    else { glEnable(GL_CULL_FACE); glCullFace(r->cull == D3D10_CULL_FRONT ? GL_FRONT : GL_BACK); }
    glFrontFace(r->front_ccw ? GL_CW : GL_CCW);
    glViewport(c->view.x, c->view.y, (GLsizei)c->view.w, (GLsizei)c->view.h);
    if (caps.clip_distance) {
        const int want = c->vs->lib && (c->vs->lib->flags & R10_LIB_CLIP_DISTANCE);
        if (want != clip_on) { if (want) glEnable(GL_CLIP_DISTANCE0_EXT); else glDisable(GL_CLIP_DISTANCE0_EXT); clip_on = want; }
    }
    for (int i = 0; i < c->ubos; ++i) gles_bind_ubo(c->ub[i].binding, c->ub[i].b.buf, c->ub[i].b.offset, c->ub[i].b.size, c->ub[i].b.gen);
    for (int i = 0; i < c->textures; ++i) gles_bind_texture_sampler(c->tex[i].unit, c->tex[i].t.target, c->tex[i].t.tex, c->tex[i].t.sampler, 1, 1);
    uint32_t want = 0;
    for (int i = 0; i < c->elements; ++i) {
        const r10_element *e = &c->el[i];
        GLint size; GLenum type; GLboolean norm; int integer;
        vertex_format(e->format, &size, &type, &norm, &integer);
        if (integer) glVertexAttribIFormat(e->location, size, type, e->offset);
        else glVertexAttribFormat(e->location, size, type, norm, e->offset);
        glVertexAttribBinding(e->location, e->slot);
        glVertexBindingDivisor(e->slot, e->instanced ? e->step : 0);
        want |= 1u << e->location;
    }
    for (GLuint i = 0; i < 16; ++i) {
        if (c->slots >> i & 1) gles_bind_vertex_buffer(i, c->vb[i].buf, c->vb[i].offset, c->vb[i].stride);
        if ((want & ~enabled_attribs) >> i & 1) glEnableVertexAttribArray(i);
        if ((enabled_attribs & ~want) >> i & 1) glDisableVertexAttribArray(i);
    }
    enabled_attribs = want;
    if (c->indexed) {
        gles_bind_element_buffer(c->ib);
        glDrawElementsInstancedBaseVertex(c->mode, c->count, c->index_type, (const void *)c->at, c->instances, c->base_vertex);
    } else glDrawArraysInstanced(c->mode, c->first, c->count, c->instances);
    return 1;
}
/* 1: the mask of this frame is ready. */
static int im_mask(r10_device *d)
{
    const r10_resource *bb = d->backbuffer;
    if (!im_enabled() || !bb || im.noted != d->frame) return 0;
    if (im.masked == d->frame && im.tex) return 1;
    if (!im.n) return 0;
    hp_flush(d);
    ld_break(d, LD_R_CLEAR);
    ly_sync(d);
    gl_current();
    glq_batch_begin();
    int drawn = 0;
    if (im_make((int32_t)bb->desc.width, (int32_t)bb->desc.height)) {
        static const float zero[4];
        ts_before_bind(im.fbo);
        gs_end(); glBindFramebuffer(GL_DRAW_FRAMEBUFFER, im.fbo);
        glDisable(GL_SCISSOR_TEST); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_SAMPLE_ALPHA_TO_COVERAGE); glDisable(GL_POLYGON_OFFSET_FILL);
        glColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearBufferfv(GL_COLOR, 0, zero);
        glEnablei(GL_BLEND, 0);
        glBlendFuncSeparatei(0, GL_ONE, GL_ONE, GL_ONE, GL_ONE);
        glBlendEquationSeparatei(0, GL_MAX, GL_MAX);
        glDepthRangef(0.0f, 1.0f);
        glBindVertexArray(vao);
        for (int i = 0; i < im.n; ++i) drawn += im_replay(&im.draw[i]);
    }
    shadow_fmt_valid = 0;
    bound_fbo = 0xFFFFFFFFu;
    applied.valid = 0;
    d->st.dirty = R10_DIRTY_ALL;
    gles_check("ammo mask", NULL);
    glq_batch_end();
    static int told, missed;
    if (drawn && !told) { told = 1; R10_LOG("GLES: ammo counter above the ice: %d of %d draws in the mask, frame %llu", drawn, im.n, (unsigned long long)d->frame); }
    if (drawn < im.n && missed < 5) { ++missed; R10_LOG("GLES: ammo mask: only %d of %d draws", drawn, im.n); }
    im.n = 0;
    if (drawn) im.masked = d->frame;
    return drawn != 0;
}

/* Before a quad of the ice. 0: there is nothing to draw. */
static int im_begin(r10_device *d)
{
    static uint64_t told;
    const r10_state *st = &d->st;
    const r10_blend_desc *b = st->blend ? &st->blend->d.blend : &default_blend;
    const uint64_t bit = st->ps.shader->hash == ICE_REFRACT ? 1 : 2;
    float k = void_cryo_ice_opacity();
    k = !(k < 1.0f) ? 1.0f : k > 0.0f ? k : 0.0f;
    const int blended = b->enable[0] && b->src == D3D10_BLEND_SRC_ALPHA && b->dst == D3D10_BLEND_INV_SRC_ALPHA && b->op == D3D10_BLEND_OP_ADD;
    if (!(told & bit)) {
        told |= bit;
        R10_LOG("GLES: ice shader %016llx (%s), blend %u %u/%u, strength %.2f%s", (unsigned long long)st->ps.shader->hash, bit == 1 ? "refraction" : "screen", b->enable[0], b->src, b->dst, k,
                blended ? "" : ": unexpected blending, drawn as it is");
    }
    im.now = 0;
    if (k < 0.002f) return 0;
    im.ice = d->frame; im.seen = 1; im.opacity = k;
    if (blended) im.now = im_mask(d) ? 2 : k < 1.0f;
    return 1;
}
static void im_bind(const r10_state *st, const gl_program *prog)
{
    const r10_resource *to = st->rtv[0]->res;
    if (uf_target(st)) glUniform4f(prog->ice_loc, 1.0f / (float)uf.w, 1.0f / (float)uf.h, im.opacity, 0.0f);
    else glUniform4f(prog->ice_loc, 1.0f / (float)to->desc.width, 1.0f / (float)to->desc.height, im.opacity, 0.0f);
    if (prog->solid == ICE_PROGRAM + 1) gles_bind_texture_sampler(ICE_UNIT, GL_TEXTURE_2D, im.tex, 0, 1, 1);
}
#endif
