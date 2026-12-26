/* Differential test of the deferred effect publication (CRYO_EFFECT_LAZY): random guest calls of the effect and the
 * device through their real method tables, over the real r10_effect.c / r10_device.c / r10_objects.c with a mock
 * backend. The program prints what each draw and each getter sees; tests/run_effect_lazy_test.py compares the
 * output of the modes. Labels, not addresses, name the objects: deferral may create the stand-ins in another order. */
#ifndef EFFECT_TEST_REAL_COM       /* tests/test_native_effect_vars.py brings android/host/com.c and more memory */
#define CRYO_COM_EXTERNAL
#endif
#include "../android/render10/r10_effect.c"
#include <assert.h>
#include <stdarg.h>
#include <sys/mman.h>

ptrdiff_t g_mem_base;
#ifdef RECOMP_GUEST_CPU
struct recomp_cpu g_cpu;
#else
uint32_t g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi, g_fs_base, g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_cur_func;
#endif
#ifndef TEST_MEMORY_SIZE
#define TEST_MEMORY_SIZE (64u * 1024u * 1024u)
#endif

/* ---- host services */
static uint32_t heap = 0x1000000;
void void_log(const char *fmt, ...) { (void)fmt; }
int void_vm_readable(uint32_t a, uint32_t n) { return a >= 0x1000 && a < TEST_MEMORY_SIZE && n <= TEST_MEMORY_SIZE - a; }
int void_vm_writable(uint32_t a, uint32_t n) { return void_vm_readable(a, n); }
uint32_t void_galloc(uint32_t n) { uint32_t a = heap; heap += (n + 15) & ~15u; assert(heap < TEST_MEMORY_SIZE); return a; }
void void_gfree(uint32_t a) { (void)a; }
const char *void_data_dir(void) { return "/nonexistent"; }
void void_lift_trap(uint32_t va, const char *what) { printf("trap %08X %s\n", va, what); exit(3); }
#ifndef EFFECT_TEST_REAL_COM
#define OBJECTS 400000u
static void_com_object **objects;
static uint32_t object_count = 1;
uint32_t void_com_wrap(void_com_object *o, void_com_class *cls, uint32_t extra)
{
    (void)extra; assert(object_count < OBJECTS);
    o->cls = cls; o->guest = 0x80000000u + 16 * object_count; o->refs = 1; objects[object_count++] = o;
    return o->guest;
}
void *void_com_try(uint32_t a)
{
    uint32_t i = (a - 0x80000000u) / 16;
    return a >= 0x80000000u && !(a & 15) && i < object_count ? objects[i] : NULL;
}
void *void_com_host(uint32_t a) { void *o = void_com_try(a); if (!o) { printf("no object %08X\n", a); exit(3); } return o; }
uint32_t void_com_addref(void_com_object *o) { return ++o->refs; }
uint32_t void_com_release(void_com_object *o)
{
    assert(o->refs > 0);
    uint32_t left = --o->refs;
    if (!left) { objects[(o->guest - 0x80000000u) / 16] = NULL; if (o->destroy) o->destroy(o); else free(o); }
    return left;
}
#endif
int cryo_ls_enabled, cryo_ls_cpu_enabled, cryo_ls_sites_enabled; pthread_t cryo_ls_main_thread;
#ifndef EFFECT_TEST_REAL_COM
int void_guid_equal(uint32_t va, const uint8_t g[16]) { (void)va; (void)g; return 0; }
#endif
int r10_env_int(const char *name, int fallback, int lo, int hi) { (void)name; (void)lo; (void)hi; return fallback; }
uint64_t r10_now_ns(void) { return 0; }
uint32_t r10_format_row_pitch(const r10_format *f, uint32_t w) { (void)f; return 4 * w; }
uint32_t r10_format_rows(const r10_format *f, uint32_t h) { (void)f; return h; }
int r10_shaderlib_open(void) { return 1; }
void r10_renderer_failure_init(void) { }
int r10_renderer_qa_start(void) { return 0; }
const char *r10_start_error_text(void) { return ""; }
void r10_pack_prepare(r10_device *d, r10_resource *r) { (void)d; (void)r; }
void r10_pack_release(r10_resource *r) { (void)r; }

static const r10_format test_format = { .dxgi = 28, .name = "test" };
const r10_format *r10_format_get(uint32_t f) { (void)f; return &test_format; }
uint32_t r10_format_resource_typed(uint32_t f, uint32_t bind) { (void)bind; return f; }

/* ---- labels */
typedef struct { const void *p; char name[24]; } label;
static label labels[4096];
static void name_it(const void *p, const char *fmt, ...)
{
    unsigned at = 4096;
    for (unsigned i = 0; i < 4096; ++i) { if (labels[i].p == p) { at = i; break; } if (!labels[i].p && at == 4096) at = i; }
    assert(at < 4096);
    va_list a; va_start(a, fmt); vsnprintf(labels[at].name, sizeof labels[at].name, fmt, a); va_end(a);
    labels[at].p = p;
}
static const char *name_of(const void *p)
{
    if (!p) return "-";
    for (unsigned i = 0; i < 4096; ++i) if (labels[i].p == p) return labels[i].name;
    return NULL;
}

/* ---- backend */
static void label_cbs(void);
static int quiet;
static int be_init(r10_device *d) { (void)d; return 1; }
static unsigned updates; static unsigned long long update_bytes;
static int be_create(r10_device *d, r10_resource *r, const uint32_t *init) { (void)d; (void)init; r->be = calloc(1, r->desc.dim == R10_DIM_BUFFER ? r->desc.width : 16); return 1; }
static char gone[8192];
static void be_destroy(r10_device *d, r10_resource *r)
{
    (void)d; const char *n = name_of(r);
    if (n && strlen(gone) < sizeof gone - 64) { strcat(gone, " "); strcat(gone, n); for (unsigned i = 0; i < 4096; ++i) if (labels[i].p == r) labels[i].p = NULL; }
    free(r->be);
}
static void be_update(r10_device *d, r10_resource *r, uint32_t sub, uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h, uint32_t dep, const void *data, uint32_t pitch, uint32_t slice)
{
    (void)d; (void)sub; (void)y; (void)z; (void)h; (void)dep; (void)pitch; (void)slice;
    if (r->desc.dim != R10_DIM_BUFFER) return;
    assert(x + w <= r->desc.width && w);
    memcpy((uint8_t *)r->be + x, data, w); ++updates; update_bytes += w;
    if (!quiet && !name_of(r)) label_cbs();       /* a buffer that its effect has just made */
}
void r10_texture_write(r10_device *d, r10_resource *r, uint32_t s, uint32_t x, uint32_t y, uint32_t z, uint32_t w, uint32_t h, uint32_t dep, const void *p, uint32_t a, uint32_t b)
{ (void)d;(void)r;(void)s;(void)x;(void)y;(void)z;(void)w;(void)h;(void)dep;(void)p;(void)a;(void)b; }
const uint32_t *r10_area_copy_box(const r10_resource *dst, uint32_t s, uint32_t x, uint32_t y, uint32_t z, const r10_resource *src, uint32_t q, const uint32_t *box, uint32_t area[6])
{ (void)dst;(void)s;(void)x;(void)y;(void)z;(void)src;(void)q;(void)area; return box; }
void r10_texture_copy(r10_device *d, r10_resource *dst, uint32_t s, uint32_t x, uint32_t y, uint32_t z, r10_resource *src, uint32_t q, const uint32_t *box)
{
    (void)d;(void)s;(void)x;(void)y;(void)z;(void)q;(void)box;
    if (dst->desc.dim != R10_DIM_BUFFER || src->desc.dim != R10_DIM_BUFFER) return;
    memmove(dst->be, src->be, dst->desc.width < src->desc.width ? dst->desc.width : src->desc.width);
}
static int be_view(r10_device *d, r10_view *v) { (void)d; (void)v; return 1; }
static void be_view_destroy(r10_device *d, r10_view *v)
{
    (void)d; const char *n = name_of(v);
    if (n && strlen(gone) < sizeof gone - 64) { strcat(gone, " "); strcat(gone, n); for (unsigned i = 0; i < 4096; ++i) if (labels[i].p == v) labels[i].p = NULL; }
}
static int be_sampler(r10_device *d, r10_state_object *s) { (void)d; (void)s; return 1; }
static void be_state_destroy(r10_device *d, r10_state_object *s) { (void)d; (void)s; }
static void be_clear_rtv(r10_device *d, r10_view *v, const float c[4]) { (void)d; (void)v; (void)c; }

#define EFFECTS 4
#define TEXTURES 10
#define BUFFERS 3
static cryo_effect *fx[EFFECTS]; static unsigned fx_life[EFFECTS];
static uint32_t tex[TEXTURES], view[TEXTURES], rtv[TEXTURES]; static unsigned tex_life[TEXTURES];
static uint32_t buf[BUFFERS], samp[3];
static void label_cbs(void)
{
    for (unsigned i = 0; i < EFFECTS; ++i) if (fx[i])
        for (unsigned st = 0; st < 2; ++st) for (unsigned s = 0; s < CRYO_CB_SLOTS; ++s)
            if (fx[i]->cb_guest[st][s]) name_it(void_com_try(fx[i]->cb_guest[st][s]), "E%u.%u.cb%u%u", i, fx_life[i], st, s);
}
static uint64_t fnv(const void *p, size_t n) { uint64_t h = 1469598103934665603ull; for (size_t i = 0; i < n; ++i) h = (h ^ ((const uint8_t *)p)[i]) * 1099511628211ull; return h; }
static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static void print_gone(void)
{
    char *part[512]; unsigned n = 0;
    for (char *t = strtok(gone, " "); t && n < 512; t = strtok(NULL, " ")) part[n++] = t;
    qsort(part, n, sizeof *part, by_name);
    if (n) { printf("gone"); for (unsigned i = 0; i < n; ++i) printf(" %s", part[i]); printf("\n"); }
    gone[0] = 0;
}
static void show_view(const r10_view *v)
{
    if (!v) { printf(" -"); return; }
    const char *n = name_of(v);
    printf(" %s/%d/%d", n ? n : "white", n ? v->obj.com.refs : 0, n ? v->res->obj.com.refs : 0);
}
static void show_state(r10_device *d)
{
    label_cbs();
    for (unsigned st = 0; st < 2; ++st) {
        const r10_stage_state *s = st ? &d->st.vs : &d->st.ps;
        printf(" |%s sh%d max%u cb", st ? "vs" : "ps", s->shader ? (int)s->shader->hash : -1, s->srv_max);
        for (unsigned i = 0; i < 5; ++i) {
            const r10_resource *r = s->cb[i];
            if (!r) printf(" -"); else { const char *n = name_of(r); printf(" %s/%d:%llx", n ? n : "?", r->obj.com.refs, (unsigned long long)fnv(r->be, r->desc.width)); }
        }
        printf(" srv"); for (unsigned i = 0; i < 7; ++i) show_view(s->srv[i]);
        printf(" smp"); for (unsigned i = 0; i < 7; ++i) printf(" %llx", s->sampler[i] ? (unsigned long long)fnv(&s->sampler[i]->d, 52) & 0xFFFF : 0ull);
    }
}
static void be_draw(r10_device *d, const r10_draw *dr) { if (quiet) return; printf("draw %u", dr->count); show_state(d); printf("\n"); print_gone(); }
r10_backend r10_gles_backend = { .name = "mock", .init = be_init, .resource_create = be_create, .resource_destroy = be_destroy, .resource_update = be_update,
    .view_create = be_view, .view_destroy = be_view_destroy, .sampler_create = be_sampler, .sampler_destroy = be_state_destroy, .state_destroy = be_state_destroy,
    .clear_rtv = be_clear_rtv, .draw = be_draw };
r10_backend r10_vulkan_backend = { .name = "none" };
int r10_vulkan_robust_static(r10_device *d, int32_t base) { (void)d; (void)base; return 0; }
int r10_gles_vb_all_static(const r10_device *d) { (void)d; return 1; }

/* ---- guest calls */
static uint32_t rng;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
#define STACK 0x200000u
static uint32_t call_fn(void_fn fn, uint32_t caller, unsigned n, const uint32_t *arg)
{
    g_esp = STACK; g_cur_func = caller;
    for (unsigned i = 0; i < n; ++i) MEM32(STACK + 4 + 4 * i) = arg[i];
    fn();
    if (g_esp != STACK + 4 + 4 * n) { printf("pop %u for %u args\n", g_esp - STACK, n); exit(3); }
    return g_eax;
}
#define CALL(guest, slot, caller, ...) ({ uint32_t a_[] = { guest, ##__VA_ARGS__ }; void_com_object *o_ = void_com_host(a_[0]); \
    call_fn(o_->cls->methods[slot], caller, sizeof a_ / 4, a_); })
enum { D_VSSetCB = 3, D_PSSetSRV = 4, D_PSSetSampler = 6, D_VSSetShader = 7, D_DrawIndexed = 8, D_Draw = 9, D_PSSetCB = 10, D_IASetInputLayout = 11, D_IASetVB = 12, D_IASetIB = 13,
       D_IASetTopology = 18, D_VSSetSRV = 19, D_VSSetSampler = 20, D_OMSetRT = 24, D_OMSetBlend = 25, D_OMSetDepth = 26, D_RSSetState = 29, D_CopyResource = 33,
       D_UpdateSubresource = 34, D_ClearRTV = 35, D_VSGetCB = 39, D_PSGetSRV = 40, D_PSGetSampler = 42, D_PSGetCB = 44, D_VSGetSRV = 51, D_VSGetSampler = 52, D_ClearState = 69 };
#define DATA 0x210000u
#define DEV (r10_dev->obj.com.guest)

static void new_texture(unsigned i)
{
    uint32_t t[11] = { 8u << (i & 3), 8, 1, 1, 28, 1, 0, 0, D3D10_BIND_SHADER_RESOURCE | 32 /* render target */, 0, 0 };
    memcpy(GPTR(DATA), t, sizeof t);
    assert(!r10_create_texture(r10_dev, R10_DIM_TEXTURE2D, DATA, 0, &tex[i]) && !r10_create_view(r10_dev, R10_KIND_SRV, tex[i], 0, &view[i]) &&
           !r10_create_view(r10_dev, R10_KIND_RTV, tex[i], 0, &rtv[i]));
    ++tex_life[i];
    name_it(void_com_host(tex[i]), "T%u.%u", i, tex_life[i]); name_it(void_com_host(view[i]), "V%u.%u", i, tex_life[i]); name_it(void_com_host(rtv[i]), "R%u.%u", i, tex_life[i]);
}
static void_com_class shader_class = { "test shader" };
static void shader_gone(void_com_object *o) { free(o); }
static uint32_t new_shader(r10_kind kind, uint64_t hash)
{
    static int lib; r10_shader *s = calloc(1, sizeof *s);
    s->lib = (const struct r10_lib_shader *)&lib; s->hash = hash;
    r10_object_wrap(&s->obj, &shader_class, kind); s->obj.com.destroy = shader_gone;
    return s->obj.com.guest;
}
static void new_effect(unsigned i)
{
    static const char *const num[] = { "par_WorldViewProj", "par_Color", "par_Bones", "par_Alpha", "par_WorldMatrix", "par_Params" };
    static const char *const res[] = { "tA", "tB", "tDefaultMap", "tC", "sA", "sB", "tD" };
    cryo_effect *e = calloc(1, sizeof *e);
    void_com_wrap(&e->com, &fx_class, 0); e->com.destroy = effect_destroy;
    unsigned kinds = i == 3 ? 0 : 1;                       /* effect 3: the screen effect (tDefaultMap, no solid parameter) */
    for (unsigned st = 0; st < 2; ++st) {
        uint32_t at[CRYO_CB_SLOTS] = { 0 };
        for (unsigned k = 0; k < 6; ++k) {
            if ((rnd() & 3) == 0 || (!kinds && k == 4)) continue;
            uint32_t size = k == 0 || k == 4 ? 64 : k == 1 ? 16 : k == 2 ? 64 * (1 + rnd() % 8) : k == 3 ? 4 : 48, slot = rnd() % 3;
            uint32_t offset = k == 3 ? at[slot] : (at[slot] + 15) & ~15u;
            cryo_var *v = add_var(e, num[k], offset, size, CRYO_NUM, slot, st);
            if (k == 0 || k == 4) { v->mclass = 2 + (rnd() & 1); v->rows = v->cols = 4; }
            at[slot] = offset + size;
        }
        for (unsigned s = 0; s < CRYO_CB_SLOTS; ++s) if (at[s]) cb_store(e, st, s, at[s] + (rnd() & 1 ? 64 : 0));
        for (unsigned k = 0; k < 7; ++k) {
            if ((rnd() & 3) == 0 || (kinds && k == 2)) continue;
            cryo_var *v = add_var(e, res[k], 0, 0, res[k][0] == 't' ? CRYO_TEX : CRYO_SAMP, rnd() % 5, st);   /* aliases of a slot are frequent */
            if (v->kind == CRYO_SAMP && (rnd() & 1)) {
                uint32_t desc[13] = { 0x15, 1 + rnd() % 3, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0x41800000 };
                memcpy(v->samp_desc, desc, sizeof desc); v->has_samp_desc = 1;
            }
        }
    }
    e->pass_count = 1 + rnd() % 3;
    for (unsigned p = 0; p < e->pass_count; ++p) {
        cryo_pass *q = &e->pass[p];
        q->effect = e; q->ready = 1;
        q->shader[CRYO_VS] = new_shader(R10_KIND_VS, 1000 * i + 10 * p); q->shader[CRYO_PS] = new_shader(R10_KIND_PS, 1000 * i + 10 * p + 1);
        void_com_wrap(&q->com, &pass_class, 0); q->com.destroy = child_keep;
        memset(q->slot, CRYO_NO_SLOT, sizeof q->slot);
        for (unsigned v = 0; v < e->var_count; ++v)
            if (e->vars[v]->kind != CRYO_NUM && (rnd() & 7)) q->slot[v] = p && (rnd() & 1) ? rnd() % 5 : e->vars[v]->bind;
    }
    fx[i] = e; ++fx_life[i];
}
static void fill(uint32_t bytes)
{
    unsigned how = rnd() % 8;
    for (uint32_t i = 0; i < bytes; i += 4) MEM32(DATA + i) = how == 0 ? 0 : how < 5 ? 0x3F800000u + (how << 8) : how == 5 ? 0x80000000u : 0x3F000000u + rnd() % 5 * (i + 4);
}
static cryo_var *pick_var(cryo_effect *e, int kind)
{
    for (unsigned n = 0; n < 40 && e->var_count; ++n) { cryo_var *v = e->vars[rnd() % e->var_count]; if (kind < 0 || v->kind == kind) return v; }
    return NULL;
}
static void set_number(cryo_effect *e)
{
    cryo_var *v = pick_var(e, CRYO_NUM);
    if (!v) return;
    fill(1024);
    switch (rnd() % 8) {
    case 0: if (v->size >= 16) CALL(v->vector.guest, 27, 0, DATA); break;
    case 1: if (v->size >= 16) CALL(v->vector.guest, 33, 0, DATA, rnd() % 3, 1 + rnd() % 6); break;
    case 2: CALL(v->com.guest, 25, 0, v->size == 4 ? MEM32(DATA) : DATA); break;
    case 3: CALL(v->com.guest, 27, 0x00406852u, DATA, 0, 1 + rnd() % 8); break;
    case 4: CALL(v->com.guest, 27, 0x0040232Eu, DATA, 0, 1 + rnd() % 3); break;
    case 5: { uint32_t off = (rnd() % v->size) & ~3u; CALL(v->com.guest, 23, 0, DATA, off, 4 + ((rnd() % (v->size - off)) & ~3u)); break; }
    case 6: { uint32_t a[] = { fx[0] ? fx[0]->com.guest : 0, v->com.guest, DATA }; call_fn(fx_set_raw, 0, 3, a); break; }
    default: { uint32_t a[] = { 0, v->com.guest, DATA }; call_fn(fx_set_resource, 0, 3, a); }
    }
}
static void set_texture(cryo_effect *e)
{
    cryo_var *v = pick_var(e, CRYO_TEX);
    if (!v) return;
    unsigned i = rnd() % TEXTURES, how = rnd() % 8;
    uint32_t p = how == 0 ? 0 : how == 1 ? tex[i] : how == 2 ? 0x123450u /* unresolved */ : view[i];
    if (how == 3) { MEM32(DATA + 0x800) = view[i]; p = DATA + 0x800; }
    if (rnd() & 1) CALL(v->com.guest, 25, 0, p);
    else { uint32_t a[] = { 0, v->com.guest, p }; call_fn(rnd() & 1 ? fx_set_resource : fx_set_alt, 0, 3, a); }
}
static void getters(void)
{
    static const uint8_t slot[] = { D_VSGetCB, D_PSGetCB, D_VSGetSRV, D_PSGetSRV, D_VSGetSampler, D_PSGetSampler };
    unsigned k = rnd() % 6;
    CALL(DEV, slot[k], 0, 0, 4, DATA);
    printf("get %u", k); show_state(r10_dev); printf("\n");
    for (unsigned i = 0; i < 4; ++i) if (MEM32(DATA + 4 * i)) printf(" r%u", k < 4 && name_of(void_com_host(MEM32(DATA + 4 * i))) ? CALL(MEM32(DATA + 4 * i), 2, 0) : (CALL(MEM32(DATA + 4 * i), 2, 0), 99));
    printf("\n"); print_gone();
}
static uint32_t effect_cb(void)     /* the guest reaches an effect's buffer through the device */
{
    CALL(DEV, rnd() & 1 ? D_VSGetCB : D_PSGetCB, 0, rnd() % 3, 1, DATA + 0x900);
    uint32_t g = MEM32(DATA + 0x900);
    if (g) CALL(g, 2, 0);
    return g;
}
static void op(void)
{
    unsigned pick = rnd() % EFFECTS, what = rnd() % 100, i = rnd() % TEXTURES;
    static unsigned hot;                /* runs of setters on one effect, as the engine does */
    if (rnd() & 7) pick = hot;
    hot = pick;
    cryo_effect *e = fx[pick];
    if (what < 30) set_number(e);
    else if (what < 44) set_texture(e);
    else if (what < 54) CALL(e->pass[rnd() % e->pass_count].com.guest, 7, 0, 0);
    else if (what < 66) { if (rnd() & 1) CALL(DEV, D_DrawIndexed, 0, 3 + rnd() % 9, 0, 0); else CALL(DEV, D_Draw, 0, 3 + rnd() % 9, 0); }
    else if (what < 70) { cryo_var *v = pick_var(e, CRYO_NUM); if (v) { CALL(v->com.guest, 24, 0, DATA, 0, v->size); printf("raw %llx\n", (unsigned long long)fnv(GPTR(DATA), v->size)); } }
    else if (what < 72) getters();
    else if (what < 74) {
        for (unsigned k = 0; k < 3; ++k) MEM32(DATA + 4 * k) = rnd() & 1 ? view[rnd() % TEXTURES] : 0;
        CALL(DEV, rnd() & 1 ? D_VSSetSRV : D_PSSetSRV, 0, rnd() % 4, 1 + rnd() % 3, DATA);
    } else if (what < 75) { for (unsigned k = 0; k < 2; ++k) MEM32(DATA + 4 * k) = rnd() & 1 ? buf[rnd() % BUFFERS] : 0; CALL(DEV, rnd() & 1 ? D_VSSetCB : D_PSSetCB, 0, rnd() % 4, 1 + rnd() % 2, DATA); }
    else if (what < 76) { for (unsigned k = 0; k < 2; ++k) MEM32(DATA + 4 * k) = rnd() & 1 ? samp[rnd() % 3] : 0; CALL(DEV, rnd() & 1 ? D_VSSetSampler : D_PSSetSampler, 0, rnd() % 5, 1 + rnd() % 2, DATA); }
    else if (what < 80) { MEM32(DATA) = rnd() & 1 ? rtv[i] : 0; CALL(DEV, D_OMSetRT, 0, rnd() & 1, DATA, 0); }
    else if (what < 86) {
        switch (rnd() % 8) {
        case 0: CALL(DEV, D_IASetInputLayout, 0, 0); break;
        case 1: MEM32(DATA) = buf[0]; MEM32(DATA + 4) = 16; MEM32(DATA + 8) = 0; CALL(DEV, D_IASetVB, 0, 0, 1, DATA, DATA + 4, DATA + 8); break;
        case 2: CALL(DEV, D_IASetIB, 0, rnd() & 1 ? buf[1] : 0, 57, 0); break;
        case 3: CALL(DEV, D_IASetTopology, 0, 4 + (rnd() & 1)); break;
        case 4: CALL(DEV, D_OMSetBlend, 0, 0, 0, 0xFFFFFFFFu); break;
        case 5: CALL(DEV, D_OMSetDepth, 0, 0, rnd() & 3); break;
        case 6: CALL(DEV, D_RSSetState, 0, 0); break;
        default: CALL(DEV, D_VSSetShader, 0, e->pass[0].shader[CRYO_VS]);
        }
    } else if (what < 88) {
        uint32_t g = rnd() & 1 ? effect_cb() : buf[rnd() % BUFFERS];
        if (g) { fill(1024); CALL(DEV, D_UpdateSubresource, 0, g, 0, 0, DATA, 0, 0); }
    } else if (what < 89) { uint32_t a = effect_cb(), b = effect_cb(); if (a && b) CALL(DEV, D_CopyResource, 0, a, b); }
    else if (what < 90) CALL(DEV, D_ClearRTV, 0, rtv[i], DATA);
    else if (what < 91) { if (!(rnd() & 3)) CALL(DEV, D_ClearState, 0); }
    else if (what < 93) { printf("ref %u", CALL(view[i], 1, 0)); printf(" %u\n", CALL(view[i], 2, 0)); }
    else if (what < 95) {               /* the guest drops a texture that variables and slots may still hold */
        printf("drop %u", CALL(rtv[i], 2, 0)); printf(" %u", CALL(view[i], 2, 0)); printf(" %u\n", CALL(tex[i], 2, 0));
        new_texture(i);
    } else if (what < 96) {
        unsigned k = rnd() % EFFECTS;
        label_cbs(); printf("effect %u left %u\n", k, CALL(fx[k]->com.guest, 2, 0));
        new_effect(k);
    } else if (what < 98) { uint32_t at = 0xB85E68u + 4 * (rnd() % 16); MEM32(at) = rnd() & 3 ? 0x3F800000u + rnd() % 7 : 0; }
    else if (what < 99) { MEM32(0x6DC890) = rnd() & 7 ? 0x20000 : 0; MEM32(0x2001C) = 640 + rnd() % 4 * 320; MEM32(0x20020) = 480; }
    else ++r10_dev->frame;
}
/* The engine's sequence for one mesh (4808F0): input assembly and states, 3 textures, 8 numbers, Apply, DrawIndexed. */
static void bench(unsigned draws)
{
    cryo_effect *e[3] = { fx[0], fx[1], fx[2] };
    cryo_var *num[3][8], *t[3][3]; cryo_pass *pass[3];
    for (unsigned k = 0; k < 3; ++k) {
        for (unsigned i = 0, n = 0; i < 8; ++n) { cryo_var *v = e[k]->vars[n % e[k]->var_count]; if (v->kind == CRYO_NUM) num[k][i++] = v; }
        for (unsigned i = 0, n = 0; i < 3; ++n) { cryo_var *v = e[k]->vars[n % e[k]->var_count]; if (v->kind == CRYO_TEX) t[k][i++] = v; }
        pass[k] = &e[k]->pass[0];
    }
    for (unsigned n = 0; n < draws; ++n) {
        unsigned k = n / 4 % 3;
        CALL(DEV, D_IASetInputLayout, 0, 0); MEM32(DATA) = buf[0]; MEM32(DATA + 4) = 16; MEM32(DATA + 8) = 0;
        CALL(DEV, D_IASetVB, 0, 0, 1, DATA, DATA + 4, DATA + 8); CALL(DEV, D_IASetIB, 0, buf[1], 57, 0); CALL(DEV, D_IASetTopology, 0, 4);
        CALL(DEV, D_OMSetBlend, 0, 0, 0, 0xFFFFFFFFu); CALL(DEV, D_OMSetDepth, 0, 0, 0);
        for (unsigned i = 0; i < 3; ++i) CALL(t[k][i]->com.guest, 25, 0, view[(n / 2 + i) % TEXTURES]);
        for (unsigned i = 0; i < 8; ++i) {
            cryo_var *v = num[k][i];
            if (i < 3) MEM32(DATA) = 0x3F800000u + n; else MEM32(DATA) = 0x3F800000u;
            CALL(v->com.guest, 25, 0, v->size == 4 ? MEM32(DATA) : DATA);
        }
        CALL(pass[k]->com.guest, 7, 0, 0);
        CALL(DEV, D_DrawIndexed, 0, 3, 0, 0);
    }
}
int main(int argc, char **argv)
{
    if (argc == 4) { setenv("CRYO_EFFECT_LAZY", argv[2], 1); quiet = 1; argv[1] = "5"; }
    unsigned seed = (unsigned)atoi(argv[1]), rounds = (unsigned)atoi(argv[2]);
    rng = seed * 2654435761u + 12345;
#ifndef EFFECT_TEST_REAL_COM
    objects = calloc(OBJECTS, sizeof *objects);
#endif
    void *m = mmap((void *)VOID_GUEST_BASE, TEST_MEMORY_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    assert(m == (void *)VOID_GUEST_BASE); g_mem_base = (ptrdiff_t)m;
    r10_device *d = NULL;
    assert(!r10_device_create(0, &d) && d == r10_dev);
    for (unsigned i = 0; i < TEXTURES; ++i) new_texture(i);
    for (unsigned i = 0; i < BUFFERS; ++i) { uint32_t b[5] = { 1024, 0, 4, 0, 0 }; memcpy(GPTR(DATA), b, sizeof b); assert(!r10_create_buffer(d, DATA, 0, &buf[i])); name_it(void_com_host(buf[i]), "B%u", i); }
    for (unsigned i = 0; i < 3; ++i) { uint32_t s[13] = { 0x15, 1 + i, 1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 0x41800000 }; memcpy(GPTR(DATA), s, sizeof s); assert(!r10_create_state(d, R10_KIND_SAMPLER, DATA, &samp[i])); }
    for (unsigned i = 0; i < EFFECTS; ++i) new_effect(i);
    if (quiet) { MEM32(0xB85E68) = 0x3F800000u; bench((unsigned)atoi(argv[3])); }
    else for (unsigned n = 0; n < rounds; ++n) op();
    fprintf(stderr, "seed %u lazy %d: %u uploads, %llu bytes, epoch %llu\n", seed, r10_effect_lazy, updates, update_bytes, (unsigned long long)d->effect_binding_epoch);
    return 0;
}
