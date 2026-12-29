/* D3DX10_39 compiles an effect with D3DCompiler_39, then asks d3d10_1.dll for
 * D3D10CreateEffectFromMemory. That DLL is the effects framework, not the
 * device. The game's .fxo files are fx_4_0 binaries: a DXBC container with one
 * FX10 chunk. effect_create parses it into techniques and passes, each pass with
 * its own inline vertex/pixel/geometry shader (snow_00: Diffuse, Point,
 * Projector, Directional, Depth). Effect_DX10 picks a technique by name or
 * index and applies pass N, and CreateInputLayout reads pass 0's input
 * signature. No d3d10_1.dll is loaded and no HLSL compiler runs. */
#include "r10.h"
#include "cryo_loadstat.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

/* The game's shader object looks variables up by name (effect+0x28) and rejects
 * one whose IsValid returns 0 (sub_0040AB64). The 0x67B6C0 wrapper then calls
 * AsShaderResource (+0x38) and SetResource (+0x64). Effect +0x88 / +0x98 / +0xD0
 * are the other writers; their pop counts follow cryostasis.exe, not the public
 * ID3D10Effect arity. A 1-slot variable that returned 0 left tDefaultMap on the
 * 1x1 white fallback. */
enum { CRYO_NUM = 1, CRYO_TEX = 2, CRYO_SAMP = 3 };
#define CRYO_VAR_MAX 160
#define CRYO_CB_SLOTS 4
#define CRYO_CB_MAX (64u * 1024u)
#define CRYO_TECH_MAX 8
#define CRYO_PASS_MAX 16
#define CRYO_NO_SLOT 0xFFu

typedef struct cryo_effect cryo_effect;
typedef struct cryo_var {
    /* Per draw the engine sets a dozen variables of ever other effects, so nearly every object is a cache miss:
     * the setters stay within the first 64 bytes, publication within the first 128 (new_var aligns the object). */
    void_com_object com;
    cryo_effect *effect;
    struct cryo_var *first_binding, *next_binding; /* same name and kind, in parse order */
    uint32_t offset, size;
    /* bind: register in the first pass that uses the variable (technique 0 is parsed first). */
    uint8_t kind, bind, stage;                 /* stage 1: vertex, 0: pixel */
    uint8_t index;                             /* position in cryo_effect.vars */
    /* RDEF type of a numeric variable: class 2 MATRIX_ROWS, 3 MATRIX_COLUMNS (the HLSL default), else 0. */
    uint8_t mclass, rows, cols;
    uint8_t publish_dirty;
    /* ID3D10EffectVectorVariable. AsVector must return this view: the base
     * table ends at +0x6C, and sub_00401E83 calls SetFloatVectorArray at +0x84. */
    void_com_object vector;
    void_com_object *srv_obj;                  /* v->srv when it is a shader resource view (the effect holds it) */
    void_com_object *sampler_obj;              /* v->sampler (held by the state cache) */
    uint32_t srv;                              /* texture: SRV guest, 0 if unset */
    uint32_t srv_src;
    uint32_t sampler;                          /* sampler: state from the FX10 sampler_state, 0: linear clamp */
    int has_samp_desc;
    uint32_t members, elements;
    struct cryo_var *slice[2][16];             /* var_slice's answers for keys below 16: [0] members, [1] elements */
    char name[64];
    /* Reflected flat float4 structs (including Light[1]); child handles own offsets. */
    uint32_t stride;
    uint32_t member_offset[16];
    char member_name[16][64];
    struct cryo_var *views, *next_view;
    uint32_t view_key, view_is_element;
    uint32_t samp_desc[13];                    /* D3D10_SAMPLER_DESC from the FX10 sampler_state */
    uint32_t name_guest;
} cryo_var;
_Static_assert(offsetof(cryo_var, vector) <= 64 && offsetof(cryo_var, slice) <= 128, "cryo_var hot lines");
_Static_assert(CRYO_VAR_MAX <= 256, "cryo_var.index");
static cryo_var *new_var(void)
{
    cryo_var *v = NULL;
    if (posix_memalign((void **)&v, 64, sizeof *v)) return NULL;
    return (cryo_var *)memset(v, 0, sizeof *v);
}

/* Stage index of a pass shader: 0 pixel, 1 vertex (as cryo_var.stage), 2 geometry. */
enum { CRYO_PS = 0, CRYO_VS = 1, CRYO_GS = 2 };

/* Effect_DX10 (sub_00449630) calls IsValid on what GetTechniqueByName returns
 * without a null check, so an unknown name or index gets the shared invalid
 * technique (effect NULL), as in the Direct3D 10 runtime. */
typedef struct cryo_tech {
    void_com_object com;
    cryo_effect *effect;
    uint32_t name;                             /* guest string */
    uint32_t first, count;                     /* range in cryo_effect.pass */
} cryo_tech;

/* The compiler numbers t#/s# per shader: snow_00 has tDiffuseMap at t0 in
 * Diffuse and tNormalMap at t0 in Point. So each pass keeps its own registers. */
typedef struct cryo_pass {
    void_com_object com;
    cryo_effect *effect;                       /* NULL: the invalid pass */
    uint32_t name;                             /* guest string */
    uint32_t code[3], size[3];                 /* guest DXBC copies by stage; code[CRYO_VS] is the input signature */
    uint32_t shader[3];
    int ready;
    uint8_t slot[CRYO_VAR_MAX];                /* texture/sampler variable -> register, CRYO_NO_SLOT if unused */
} cryo_pass;

typedef struct cryo_effect {
    void_com_object com;
    uint32_t device;
    cryo_tech tech[CRYO_TECH_MAX];
    cryo_pass pass[CRYO_PASS_MAX];
    uint32_t tech_count, pass_count;
    cryo_pass *cur;                            /* last applied pass: it places textures and samplers */
    cryo_var *vars[CRYO_VAR_MAX];
    uint32_t var_count;
    cryo_var *resource_vars[CRYO_VAR_MAX];
    uint8_t resource_index[CRYO_VAR_MAX];     /* resource_vars[i]->index: a variable the pass does not use is not touched */
    uint32_t resource_count;
    cryo_var *world_view_proj;
    int has_default_map, has_solid_parameter;
    uint8_t *cb_bytes[2][CRYO_CB_SLOTS];
    uint32_t cb_size[2][CRYO_CB_SLOTS];
    uint32_t cb_guest[2][CRYO_CB_SLOTS];
    r10_resource *cb_res[2][CRYO_CB_SLOTS];    /* the object behind cb_guest, which the effect holds */
    uint8_t cb_dirty[2][CRYO_CB_SLOTS];
    uint32_t cb_lo[2][CRYO_CB_SLOTS], cb_hi[2][CRYO_CB_SLOTS]; /* changed bytes of a dirty buffer */
    uint64_t cb_uploaded_version[2][CRYO_CB_SLOTS];
    uint64_t value_generation, published_generation, published_epoch;
    uint64_t resource_generation, published_resources;
    r10_device *published_device;
    cryo_pass *published_pass;
    int published;
    /* Non-screen par_WorldViewProj slots are already non-zero, so seeding is a no-op. */
    uint8_t wvp_stable;
    uint8_t wvp_ok;                            /* the same for CRYO_EFFECT_LAZY, exact: every write to such a slot checks it */
} cryo_effect;

static void mark_cb(cryo_effect *e, unsigned stage, unsigned slot)
{
    e->cb_dirty[stage][slot] = 1;
    e->cb_lo[stage][slot] = 0;
    e->cb_hi[stage][slot] = e->cb_size[stage][slot];
    ++e->value_generation;
}

/* Read once per process, like the other renderer environment controls. Android
 * properties support headless A/B without changing the launcher's environment. */
static int publish_all_enabled = -1;
static __attribute__((noinline)) int read_publish_all(void)
{
    const char *env = getenv("CRYO_EFFECT_PUBLISH_ALL");
    int enabled = env && !strcmp(env, "1");
#ifdef __ANDROID__
    char prop[PROP_VALUE_MAX];
    if (__system_property_get("debug.cryo.effect_publish_all", prop) > 0 && !strcmp(prop, "1")) enabled = 1;
#endif
    return publish_all_enabled = enabled;
}

static inline int publish_all(void)
{
    return publish_all_enabled >= 0 ? publish_all_enabled : read_publish_all();
}

static void effect_publish(cryo_effect *e, r10_device *d);
static inline __attribute__((always_inline)) void effect_request(cryo_effect *e, r10_device *d);
static uint32_t matrix_for_cb(const cryo_var *v, const void *src, uint32_t n, float *out, uint32_t cap);

static cryo_effect *fallback_effect;

static uint32_t guest_cstr(const char *s)
{
    uint32_t n = (uint32_t)strlen(s) + 1u;
    uint32_t va = void_galloc(n);
    if (va) memcpy(GPTR(va), s, n);
    return va;
}

static void child_keep(void_com_object *o) { (void)o; }
static cryo_tech g_bad_tech;
static cryo_pass g_bad_pass;
static void_com_class tech_class, pass_class;

static void ensure_invalid_objects(void)
{
    if (g_bad_tech.com.guest) return;
    void_com_wrap(&g_bad_tech.com, &tech_class, 0);
    g_bad_tech.com.destroy = child_keep;
    void_com_wrap(&g_bad_pass.com, &pass_class, 0);
    g_bad_pass.com.destroy = child_keep;
}

static cryo_tech *from_tech(uint32_t guest)
{
    cryo_tech *t = (cryo_tech *)void_com_host(guest);
    return t ? t : &g_bad_tech;
}
static cryo_pass *from_pass(uint32_t guest)
{
    cryo_pass *p = (cryo_pass *)void_com_host(guest);
    return p ? p : &g_bad_pass;
}

uint32_t r10_effect_epoch = 1;

static void effect_destroy(void_com_object *o)
{
    cryo_effect *e = (cryo_effect *)o;
    ++r10_effect_epoch;
    if (r10_effect_pending == e) r10_effect_flush();
    if (fallback_effect == e) fallback_effect = NULL;
    for (uint32_t i = 0; i < e->pass_count; ++i) {
        cryo_pass *p = &e->pass[i];
        for (int st = 0; st < 3; ++st) {
            if (p->shader[st]) r10_object_release_guest(p->shader[st]);
            if (p->code[st]) void_gfree(p->code[st]);
        }
        if (p->name) void_gfree(p->name);
        if (p->com.guest) void_com_release(&p->com);
    }
    for (uint32_t i = 0; i < e->tech_count; ++i) {
        if (e->tech[i].name) void_gfree(e->tech[i].name);
        if (e->tech[i].com.guest) void_com_release(&e->tech[i].com);
    }
    for (uint32_t i = 0; i < e->var_count; ++i) {
        cryo_var *v = e->vars[i];
        if (!v) continue;
        if (v->srv) r10_object_release_guest(v->srv);
        v->srv = 0;
        v->srv_obj = NULL;
        void_com_release(&v->com);
    }
    for (int stage = 0; stage < 2; ++stage)
        for (int slot = 0; slot < CRYO_CB_SLOTS; ++slot) {
            if (e->cb_guest[stage][slot]) r10_object_release_guest(e->cb_guest[stage][slot]);
            free(e->cb_bytes[stage][slot]);
        }
    free(e);
}

static void var_destroy(void_com_object *o)
{
    cryo_var *v = (cryo_var *)o;
    while (v->views) {
        cryo_var *child = v->views;
        v->views = child->next_view;
        void_com_release(&child->com);
    }
    if (v->vector.guest) {
        v->vector.destroy = child_keep;
        void_com_release(&v->vector);
    }
    if (v->name_guest) void_gfree(v->name_guest);
    free(v);
}
/* ID3D10EffectVariable has no IUnknown. Slots 10/11/12/14 are AsScalar,
 * AsVector, AsMatrix, AsShaderResource. Typed setters share one object:
 * slot 25 (+0x64) is SetFloat / SetMatrix / SetResource, slot 27 (+0x6C) is
 * SetFloatArray / SetMatrixArray / SetFloatVector depending on the cast. */
static void var_IsValid(void);
static void var_GetType(void);
static void var_GetDesc(void);
static void var_GetAnnotationByIndex(void);
static void var_GetAnnotationByName(void);
static void var_GetMemberByIndex(void);
static void var_GetMemberByName(void);
static void var_GetMemberBySemantic(void);
static void var_GetElement(void);
static void var_GetParentConstantBuffer(void);
static void var_AsScalar(void);
static void var_AsVector(void);
static void var_AsMatrix(void);
static void var_AsString(void);
static void var_AsShaderResource(void);
static void var_AsRenderTargetView(void);
static void var_AsDepthStencilView(void);
static void var_AsConstantBuffer(void);
static void var_AsShader(void);
static void var_AsBlend(void);
static void var_AsDepthStencil(void);
static void var_AsRasterizer(void);
static void var_AsSampler(void);
static void var_SetRawValue(void);
static void var_GetRawValue(void);
static void var_SetTyped(void);
static void var_GetTyped(void);
static void var_SetWide(void);
static void var_SetFloatVector(void);
static void var_SetFloatVectorArray(void);
static void vec_unused2(void);
static void vec_unused4(void);
static const void_fn var_methods[] = {
    var_IsValid, var_GetType, var_GetDesc,
    var_GetAnnotationByIndex, var_GetAnnotationByName,
    var_GetMemberByIndex, var_GetMemberByName, var_GetMemberBySemantic,
    var_GetElement, var_GetParentConstantBuffer,
    var_AsScalar, var_AsVector, var_AsMatrix, var_AsString, var_AsShaderResource,
    var_AsRenderTargetView, var_AsDepthStencilView, var_AsConstantBuffer,
    var_AsShader, var_AsBlend, var_AsDepthStencil, var_AsRasterizer, var_AsSampler,
    var_SetRawValue, var_GetRawValue, var_SetTyped, var_GetTyped, var_SetWide
};
_Static_assert(sizeof var_methods / sizeof var_methods[0] == 28, "CryoEffectVar vtable");
static void_com_class var_class = { "CryoEffectVar", (int)(sizeof var_methods / sizeof var_methods[0]), var_methods, 0 };
/* Official ID3D10EffectVectorVariable: base 0..24, then
 * SetBool/Int/FloatVector, GetBool/Int/FloatVector, then the six Array methods.
 * Slot 27 (+0x6C) is SetFloatVector. Slot 33 (+0x84) is SetFloatVectorArray. */
static const void_fn vec_methods[] = {
    var_IsValid, var_GetType, var_GetDesc,
    var_GetAnnotationByIndex, var_GetAnnotationByName,
    var_GetMemberByIndex, var_GetMemberByName, var_GetMemberBySemantic,
    var_GetElement, var_GetParentConstantBuffer,
    var_AsScalar, var_AsVector, var_AsMatrix, var_AsString, var_AsShaderResource,
    var_AsRenderTargetView, var_AsDepthStencilView, var_AsConstantBuffer,
    var_AsShader, var_AsBlend, var_AsDepthStencil, var_AsRasterizer, var_AsSampler,
    var_SetRawValue, var_GetRawValue,
    var_SetFloatVector, var_SetFloatVector, var_SetFloatVector,
    vec_unused2, vec_unused2, vec_unused2,
    var_SetFloatVectorArray, var_SetFloatVectorArray, var_SetFloatVectorArray,
    vec_unused4, vec_unused4, vec_unused4
};
_Static_assert(sizeof vec_methods / sizeof vec_methods[0] == 37, "CryoEffectVector vtable");
static void_com_class vec_class = { "CryoEffectVector", (int)(sizeof vec_methods / sizeof vec_methods[0]), vec_methods, 0 };

static int class_is(void_com_object *o, const char *name)
{
    if (!o || !o->cls || !o->cls->name) return 0;
    /* Class names are string literals; the pointer match is the common case. */
    if (o->cls->name == name) return 1;
    return strcmp(o->cls->name, name) == 0;
}

static cryo_var *as_var(uint32_t guest)
{
    void_com_object *o = (void_com_object *)void_com_try(guest);
    if (o && o->cls == &var_class) return (cryo_var *)o;
    if (o && o->cls == &vec_class)
        return (cryo_var *)((char *)o - offsetof(cryo_var, vector));
    return NULL;
}

static int guest_name(uint32_t va, char *dst, size_t n)
{
    dst[0] = 0;
    if (!va || n < 2) return 0;
    for (size_t i = 0; i + 1 < n; ++i) {
        if (!void_vm_readable(va + (uint32_t)i, 1)) return 0;
        char c = *(const char *)GPTR(va + (uint32_t)i);
        dst[i] = c;
        if (!c) return 1;
    }
    dst[n - 1] = 0;
    return 1;
}

static cryo_var *find_var(cryo_effect *e, const char *name)
{
    if (!e || !name || !name[0]) return NULL;
    for (uint32_t i = 0; i < e->var_count; ++i)
        if (e->vars[i] && strcmp(e->vars[i]->name, name) == 0) return e->vars[i];
    return NULL;
}

static uint32_t rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static void copy_rdef_name(char *dst, size_t n, const uint8_t *base, uint32_t size, uint32_t off)
{
    dst[0] = 0;
    if (off >= size) return;
    size_t m = 0;
    while (off + m < size && base[off + m] && m + 1 < n) ++m;
    memcpy(dst, base + off, m);
    dst[m] = 0;
}

static const uint8_t *dxbc_fourcc(const uint8_t *dxbc, uint32_t size, uint32_t fourcc, uint32_t *chunk_size)
{
    if (size < 32 || memcmp(dxbc, "DXBC", 4) != 0) return NULL;
    uint32_t count = rd32(dxbc + 28);
    for (uint32_t i = 0; i < count && 32 + 4 * i + 4 <= size; ++i) {
        uint32_t at = rd32(dxbc + 32 + 4 * i);
        if ((uint64_t)at + 8 > size) continue;
        if (rd32(dxbc + at) != fourcc) continue;
        uint32_t n = rd32(dxbc + at + 4);
        if ((uint64_t)at + 8 + n > size) continue;
        *chunk_size = n;
        return dxbc + at + 8;
    }
    return NULL;
}

static uint8_t *cb_store(cryo_effect *e, int stage, uint32_t slot, uint32_t size)
{
    if (slot >= CRYO_CB_SLOTS) return NULL;
    uint32_t aligned = (size + 15u) & ~15u;
    if (aligned < 16u) aligned = 16u;
    if (aligned > CRYO_CB_MAX) aligned = CRYO_CB_MAX;
    if (e->cb_size[stage][slot] < aligned) {
        uint8_t *grown = (uint8_t *)realloc(e->cb_bytes[stage][slot], aligned);
        if (!grown) return NULL;
        memset(grown + e->cb_size[stage][slot], 0, aligned - e->cb_size[stage][slot]);
        e->cb_bytes[stage][slot] = grown;
        e->cb_size[stage][slot] = aligned;
        if (e->cb_guest[stage][slot]) {
            r10_object_release_guest(e->cb_guest[stage][slot]);
            e->cb_guest[stage][slot] = 0;
            e->cb_res[stage][slot] = NULL;
        }
        mark_cb(e, stage, slot);
    }
    return e->cb_bytes[stage][slot];
}

static cryo_var *add_var(cryo_effect *e, const char *name, uint32_t offset, uint32_t size, uint32_t kind,
                         uint32_t bind, uint32_t stage)
{
    if (!e || !name || !name[0] || e->var_count >= CRYO_VAR_MAX) return NULL;
    cryo_var *last_binding = NULL;
    for (uint32_t i = 0; i < e->var_count; ++i) {
        cryo_var *old = e->vars[i];
        if (!old || old->kind != kind || strcmp(old->name, name) != 0) continue;
        if (old->stage == stage) return old;
        last_binding = old;
    }
    cryo_var *v = new_var();
    if (!v) return NULL;
    v->effect = e;
    snprintf(v->name, sizeof v->name, "%s", name);
    v->offset = offset;
    v->size = size;
    v->kind = kind;
    v->bind = bind;
    v->stage = stage;
    v->index = e->var_count;
    void_com_wrap(&v->com, &var_class, 0);
    v->com.destroy = var_destroy;
    v->vector.destroy = child_keep;
    void_com_wrap(&v->vector, &vec_class, 0);
    v->first_binding = last_binding ? last_binding->first_binding : v;
    if (last_binding) last_binding->next_binding = v;
    if (strcmp(name, "tDefaultMap") == 0) e->has_default_map = 1;
    else if (strcmp(name, "par_DiffuseColor") == 0 || strcmp(name, "par_CameraPos") == 0 ||
             strcmp(name, "par_WorldMatrix") == 0) e->has_solid_parameter = 1;
    else if (kind == CRYO_NUM && strcmp(name, "par_WorldViewProj") == 0) e->world_view_proj = v->first_binding;
    e->vars[e->var_count++] = v;
    if (kind == CRYO_TEX || kind == CRYO_SAMP)
    {
        e->resource_index[e->resource_count] = v->index;
        e->resource_vars[e->resource_count++] = v;
    }
    return v;
}

/* `p` (may be NULL) records where this shader wants each texture and sampler. */
static void parse_rdef(cryo_effect *e, const uint8_t *dxbc, uint32_t size, uint32_t stage, cryo_pass *p)
{
    uint32_t n = 0;
    const uint8_t *r = dxbc_fourcc(dxbc, size, 0x46454452u /* RDEF */, &n);
    if (!r || n < 28) return;
    uint32_t cb_count = rd32(r), cb_off = rd32(r + 4);
    uint32_t res_count = rd32(r + 8), res_off = rd32(r + 12);
    if ((uint64_t)cb_off + 24ull * cb_count > n) cb_count = 0;
    if (cb_count > 8) cb_count = 8;
    if ((uint64_t)res_off + 32ull * res_count > n) res_count = 0;
    struct { char name[64]; uint32_t size, bind, var_off, var_count; int bound; } cb[8];
    memset(cb, 0, sizeof cb);
    for (uint32_t i = 0; i < cb_count; ++i) {
        const uint8_t *c = r + cb_off + 24 * i;
        copy_rdef_name(cb[i].name, sizeof cb[i].name, r, n, rd32(c));
        cb[i].var_count = rd32(c + 4);
        cb[i].var_off = rd32(c + 8);
        cb[i].size = rd32(c + 12);
        cb[i].bind = 0;
    }
    for (uint32_t i = 0; i < res_count; ++i) {
        const uint8_t *b = r + res_off + 32 * i;
        char name[64];
        copy_rdef_name(name, sizeof name, r, n, rd32(b));
        uint32_t type = rd32(b + 4), bind = rd32(b + 20);
        if (type == 0) {
            for (uint32_t k = 0; k < cb_count; ++k)
                if (strcmp(cb[k].name, name) == 0) { cb[k].bind = bind; cb[k].bound = 1; }
        } else if (type == 2 || type == 3) {
            cryo_var *rv = bind < 128 ? add_var(e, name, 0, 0, type == 2 ? CRYO_TEX : CRYO_SAMP, bind, stage) : NULL;
            if (rv && p && bind < CRYO_NO_SLOT) p->slot[rv->index] = (uint8_t)bind;
        }
    }
    for (uint32_t i = 0; i < cb_count; ++i) {
        if (cb[i].bind >= CRYO_CB_SLOTS || !cb[i].size) continue;
        if ((uint64_t)cb[i].var_off + 24ull * cb[i].var_count > n) continue;
        uint8_t *dst = cb_store(e, (int)stage, cb[i].bind, cb[i].size);
        for (uint32_t k = 0; k < cb[i].var_count; ++k) {
            const uint8_t *v = r + cb[i].var_off + 24 * k;
            char name[64];
            copy_rdef_name(name, sizeof name, r, n, rd32(v));
            uint32_t off = rd32(v + 4), sz = rd32(v + 8), type = rd32(v + 16), def = rd32(v + 20);
            if (!sz || off >= CRYO_CB_MAX || sz > CRYO_CB_MAX - off) continue;
            cryo_var *nv = add_var(e, name, off, sz, CRYO_NUM, cb[i].bind, stage);
            if (nv && type && (uint64_t)type + 8 <= n) {
                uint16_t cls = (uint16_t)(r[type] | r[type + 1] << 8);
                /* RDEF member records: name offset, type offset, byte offset.
                 * Validate the exact flat float4 layout before exposing slices. */
                if (cls == 5 && (uint64_t)type + 16 <= n && !nv->members) {
                    uint32_t elements = (uint16_t)(r[type + 8] | r[type + 9] << 8);
                    uint32_t members = (uint16_t)(r[type + 10] | r[type + 11] << 8);
                    uint32_t at = rd32(r + type + 12), span = 0;
                    int valid = members && members <= 16 && (uint64_t)at + 12ull * members <= n;
                    for (uint32_t m = 0; valid && m < members; ++m) {
                        uint32_t mt = rd32(r + at + 12 * m + 4);
                        uint32_t mo = rd32(r + at + 12 * m + 8);
                        if ((uint64_t)mt + 12 > n || r[mt] != 1 || r[mt + 4] != 1 ||
                                r[mt + 6] != 4 || (mo & 15u) || mo > sz || 16 > sz - mo) {
                            valid = 0; break;
                        }
                        nv->member_offset[m] = mo;
                        copy_rdef_name(nv->member_name[m], sizeof nv->member_name[m], r, n,
                                       rd32(r + at + 12 * m));
                        if (span < mo + 16) span = mo + 16;
                    }
                    if (valid && span && (uint64_t)span * (elements ? elements : 1) == sz) {
                        nv->members = members;
                        nv->elements = elements ? elements : 1;
                        nv->stride = span;
                    }
                }
                if (cls == 2 || cls == 3) {
                    nv->mclass = cls;
                    nv->rows = (uint16_t)(r[type + 4] | r[type + 5] << 8);
                    nv->cols = (uint16_t)(r[type + 6] | r[type + 7] << 8);
                }
            }
            if (dst && def && def < n && off + sz <= e->cb_size[stage][cb[i].bind]) {
                uint32_t have = n - def;
                memcpy(dst + off, r + def, sz < have ? sz : have);
                mark_cb(e, stage, cb[i].bind);
            }
        }
    }
}

static void bind_ref(void_com_object **slot, void_com_object *next)
{
    if (*slot == next) return;
    if (next) void_com_addref(next);
    if (*slot) void_com_release(*slot);
    *slot = next;
}

static uint32_t ensure_cb_guest(cryo_effect *e, r10_device *d, int stage, uint32_t slot)
{
    uint32_t *guest = &e->cb_guest[stage][slot];
    uint32_t size = e->cb_size[stage][slot];
    if (*guest || !size || !d) return *guest;
    uint32_t desc = void_galloc(20);
    if (!desc) return 0;
    memset(GPTR(desc), 0, 20);
    MEM32(desc) = size;
    MEM32(desc + 4) = D3D10_USAGE_DEFAULT;
    MEM32(desc + 8) = D3D10_BIND_CONSTANT_BUFFER;
    uint32_t created = 0;
    uint32_t hr = r10_create_buffer(d, desc, 0, &created);
    void_gfree(desc);
    if (hr || !created) return 0;
    *guest = created;
    e->cb_res[stage][slot] = r10_resource_from(created);
    mark_cb(e, stage, slot);
    return created;
}

static uint32_t white_srv(r10_device *d)
{
    static uint32_t srv, tex;
    if (srv || !d) return srv;
    if (tex) {
        if (r10_create_view(d, R10_KIND_SRV, tex, 0, &srv) || !srv) srv = 0;
        return srv;
    }
    uint32_t pixel = void_galloc(4);
    uint32_t init = void_galloc(12);
    uint32_t desc = void_galloc(44);
    if (!pixel || !init || !desc) {
        if (pixel) void_gfree(pixel);
        if (init) void_gfree(init);
        if (desc) void_gfree(desc);
        return 0;
    }
    MEM32(pixel) = 0xFFFFFFFFu;
    memset(GPTR(init), 0, 12);
    MEM32(init) = pixel;
    MEM32(init + 4) = 4;
    MEM32(init + 8) = 4;
    memset(GPTR(desc), 0, 44);
    MEM32(desc) = 1;
    MEM32(desc + 4) = 1;
    MEM32(desc + 8) = 1;
    MEM32(desc + 12) = 1;
    MEM32(desc + 16) = 28; /* R8G8B8A8_UNORM */
    MEM32(desc + 20) = 1;
    MEM32(desc + 32) = D3D10_BIND_SHADER_RESOURCE;
    uint32_t hr = r10_create_texture(d, R10_DIM_TEXTURE2D, desc, init, &tex);
    void_gfree(pixel);
    void_gfree(init);
    void_gfree(desc);
    if (hr || !tex) { tex = 0; return 0; }
    if (r10_create_view(d, R10_KIND_SRV, tex, 0, &srv) || !srv) srv = 0;
    return srv;
}

static uint32_t linear_sampler(r10_device *d)
{
    static uint32_t samp;
    if (samp || !d) return samp;
    uint32_t desc = void_galloc(52);
    if (!desc) return 0;
    memset(GPTR(desc), 0, 52);
    MEM32(desc) = 0x14; /* MIN_MAG_LINEAR_MIP_POINT */
    MEM32(desc + 4) = D3D10_TEXTURE_ADDRESS_CLAMP;
    MEM32(desc + 8) = D3D10_TEXTURE_ADDRESS_CLAMP;
    MEM32(desc + 12) = D3D10_TEXTURE_ADDRESS_CLAMP;
    MEM32(desc + 20) = 1;
    MEM32(desc + 24) = D3D10_COMPARISON_NEVER;
    *(float *)GPTR(desc + 48) = 16.0f;
    uint32_t hr = r10_create_state(d, R10_KIND_SAMPLER, desc, &samp);
    void_gfree(desc);
    if (hr) samp = 0;
    return samp;
}

/* FX10 sampler_state blocks, shared by value across effects. The game has a few
 * dozen distinct ones, and a Vulkan device caps live samplers. */
static uint32_t sampler_state(r10_device *d, const uint32_t desc[13])
{
    static struct { uint32_t desc[13]; uint32_t guest; } cache[64];
    static unsigned count, full;
    for (unsigned i = 0; i < count; ++i)
        if (memcmp(cache[i].desc, desc, sizeof cache[i].desc) == 0) return cache[i].guest;
    if (!d) return 0;
    if (count >= sizeof cache / sizeof cache[0]) {
        if (!full++) R10_LOG("effect sampler cache full: falling back to linear clamp");
        return 0;
    }
    uint32_t g = void_galloc(52), samp = 0;
    if (!g) return 0;
    memcpy(GPTR(g), desc, 52);
    uint32_t hr = r10_create_state(d, R10_KIND_SAMPLER, g, &samp);
    void_gfree(g);
    if (hr || !samp) return 0;
    memcpy(cache[count].desc, desc, sizeof cache[count].desc);
    cache[count].guest = samp;
    ++count;
    float bias, lo, hi;
    memcpy(&bias, &desc[4], 4);
    memcpy(&lo, &desc[11], 4);
    memcpy(&hi, &desc[12], 4);
    R10_LOG("effect sampler %u: filter %#x address %u %u %u bias %g aniso %u cmp %u lod %g..%g", count, desc[0], desc[1],
            desc[2], desc[3], bias, desc[5], desc[6], lo, hi);
    return samp;
}

static void bind_srv(r10_device *d, int stage, uint32_t slot, uint32_t guest)
{
    if (slot >= R10_SRV_SLOTS) return;
    r10_stage_state *s = stage ? &d->st.vs : &d->st.ps;
    void_com_object *bound = s->srv[slot] ? &s->srv[slot]->obj.com : NULL;
    if ((bound ? bound->guest : 0) != guest) {
        void_com_object *o = (void_com_object *)void_com_try(guest);
        if (guest && !class_is(o, "ID3D10ShaderResourceView")) return;
        bind_ref((void_com_object **)&s->srv[slot], o);
    }
    if (guest && slot + 1 > s->srv_max) s->srv_max = slot + 1;
    d->st.dirty |= stage ? R10_DIRTY_VS_RESOURCES : R10_DIRTY_PS_RESOURCES;
}

/* bind_srv and bind_sampler for an object of the right class that is known to be alive. */
static inline void bind_srv_object(r10_device *d, int stage, uint32_t slot, void_com_object *o)
{
    if (slot >= R10_SRV_SLOTS) return;
    r10_stage_state *s = stage ? &d->st.vs : &d->st.ps;
    bind_ref((void_com_object **)&s->srv[slot], o);
    if (slot + 1 > s->srv_max) s->srv_max = slot + 1;
    d->st.dirty |= stage ? R10_DIRTY_VS_RESOURCES : R10_DIRTY_PS_RESOURCES;
}

static inline void bind_sampler_object(r10_device *d, int stage, uint32_t slot, void_com_object *o)
{
    if (slot >= R10_SAMPLER_SLOTS) return;
    r10_stage_state *s = stage ? &d->st.vs : &d->st.ps;
    bind_ref((void_com_object **)&s->sampler[slot], o);
    d->st.dirty |= stage ? R10_DIRTY_VS_RESOURCES : R10_DIRTY_PS_RESOURCES;
}

static void bind_sampler(r10_device *d, int stage, uint32_t slot, uint32_t guest)
{
    if (slot >= R10_SAMPLER_SLOTS) return;
    r10_stage_state *s = stage ? &d->st.vs : &d->st.ps;
    void_com_object *bound = s->sampler[slot] ? &s->sampler[slot]->obj.com : NULL;
    if ((bound ? bound->guest : 0) != guest) {
        void_com_object *o = (void_com_object *)void_com_try(guest);
        if (guest && !class_is(o, "ID3D10SamplerState")) return;
        bind_ref((void_com_object **)&s->sampler[slot], o);
    }
    d->st.dirty |= stage ? R10_DIRTY_VS_RESOURCES : R10_DIRTY_PS_RESOURCES;
}

static void write_numeric(cryo_var *v, const void *src, uint32_t n);

static int bytes_zero(const uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i) if (p[i]) return 0;
    return 1;
}

/* sub_00406FA0 index 6 (0x480C15) fills an identity, then
 * element 0 = 2/width, 5 = -2/height, 12 = -1, 13 = 1.
 * Width and height are the signed ints at [0x6DC890]+0x1C/+0x20.
 * A negative int is biased by 2^32, matching fild + fadd of 0x67A554.
 * That layout is HLSL's row-vector mul: translation sits in the last row.
 * screen_00's translated VS (hash c02e867f) instead dots the position with
 * the four contiguous vec4s, so those bytes give w = 1 - x + y and the
 * quad is clipped. The four vec4s below are the columns of that matrix. */
static int screen_matrix(float m[16])
{
    if (!void_vm_readable(0x6DC890u, 4)) return 0;
    uint32_t vp = MEM32(0x6DC890u);
    if (!vp || !void_vm_readable(vp, 0x24)) return 0;
    int32_t wi = (int32_t)MEM32(vp + 0x1C);
    int32_t hi = (int32_t)MEM32(vp + 0x20);
    double w = wi < 0 ? (double)wi + 4294967296.0 : (double)wi;
    double h = hi < 0 ? (double)hi + 4294967296.0 : (double)hi;
    if (w <= 0.0 || h <= 0.0) return 0;
    memset(m, 0, 16 * sizeof(float));
    m[0] = (float)(2.0 / w);
    m[3] = -1.f;
    m[5] = (float)(-2.0 / h);
    m[7] = 1.f;
    m[10] = 1.f;
    m[15] = 1.f;
    return 1;
}

/* Index 0 copies guest 0xB85E68 into par_WorldViewProj. That global is not
 * the index-6 screen matrix: its first float is 2/width and the menu stayed
 * black. Keep it for 3D materials that are still zero. screen_00 is rewritten
 * on every publish so a late viewport still lands, and a real setter is not
 * what feeds this effect today. */
static int wvp_dumped;

/* No par_WorldViewProj slot that the seeding would look at is all zero. */
static void wvp_check(cryo_effect *e)
{
    e->wvp_ok = 0;
    for (cryo_var *v = e->world_view_proj; v; v = v->next_binding) {
        if (v->size < 64) continue;
        uint8_t *dst = e->cb_bytes[v->stage][v->bind];
        if (!dst || v->bind >= CRYO_CB_SLOTS || v->offset + 64 > e->cb_size[v->stage][v->bind]) continue;
        if (bytes_zero(dst + v->offset, 64)) return;
    }
    e->wvp_ok = 1;
}

static int effect_is_screen(const cryo_effect *e) { return e->has_default_map && !e->has_solid_parameter; }

static void seed_unwritten_matrices(cryo_effect *e)
{
    static const uint32_t k_wvp = 0x00B85E68u;
    if (!e) return;
    int screen = e->has_default_map && !e->has_solid_parameter;
    /* Once the one-time wvp log has run, a non-screen effect whose matrix slots
     * are already non-zero does not read guest memory or scan those slots.
     * A later write_numeric clears wvp_stable, and the screen effect rewrites
     * its matrix on every publish (viewport). CRYO_HOST_FAST=0 skips this. */
    if (cryo_host_fast() && !screen && e->wvp_stable && wvp_dumped) return;
    const uint8_t *src = NULL;
    if (void_vm_readable(k_wvp, 64)) {
        src = (const uint8_t *)GPTR(k_wvp);
        static int dumped;
        if (!dumped && !bytes_zero(src, 64)) {
            float f[16];
            memcpy(f, src, sizeof f);
            R10_LOG("effect wvp %g %g %g %g / %g %g %g %g / %g %g %g %g / %g %g %g %g",
                    f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7],
                    f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15]);
            dumped = 1;
            wvp_dumped = 1;
        }
    }
    if (cryo_host_fast() && !screen && e->wvp_stable) return;
    float sm[16];
    int have_sm = screen && screen_matrix(sm);
    if (screen && !have_sm) {
        static unsigned missed;
        if (missed < 4) {
            uint32_t vp = void_vm_readable(0x6DC890u, 4) ? MEM32(0x6DC890u) : 0;
            R10_LOG("effect screen viewport %08X unread", vp);
            ++missed;
        }
    }
    for (cryo_var *v = e->world_view_proj; v; v = v->next_binding) {
        if (v->size < 64) continue;
        uint8_t *dst = e->cb_bytes[v->stage][v->bind];
        if (!dst || v->bind >= CRYO_CB_SLOTS || v->offset + 64 > e->cb_size[v->stage][v->bind]) continue;
        if (screen) {
            if (!have_sm) continue;
            write_numeric(v, sm, 64);
            static unsigned logged;
            if (logged < 4) {
                R10_LOG("effect screen %s col %g %g %g %g / %g %g %g %g", v->name,
                        sm[0], sm[1], sm[2], sm[3], sm[4], sm[5], sm[6], sm[7]);
                ++logged;
            }
            continue;
        }
        if (!src || bytes_zero(src, 64)) continue;
        if (!bytes_zero(dst + v->offset, 64)) continue;
        float seed[16];                       /* the guest matrix is row-major, as SetMatrix receives it */
        if (matrix_for_cb(v, src, 64, seed, sizeof seed)) write_numeric(v, seed, 64);
        else write_numeric(v, src, 64);
        static unsigned seeded;
        if (seeded < 4) {
            float f = 0;
            memcpy(&f, src, 4);
            R10_LOG("effect seed %s from %08X first %g", v->name, k_wvp, f);
            ++seeded;
        }
    }
    if (!screen && cryo_host_fast()) {
        int pending = 0;
        for (cryo_var *v = e->world_view_proj; v; v = v->next_binding) {
            if (v->size < 64) continue;
            uint8_t *dst = e->cb_bytes[v->stage][v->bind];
            if (!dst || v->bind >= CRYO_CB_SLOTS || v->offset + 64 > e->cb_size[v->stage][v->bind]) continue;
            if (bytes_zero(dst + v->offset, 64)) pending = 1;
        }
        if (!pending) e->wvp_stable = 1;
    }
    if (r10_effect_lazy > 0 && !screen) wvp_check(e);
}

/* Device updates and writable Unmap advance resource.version; effect uploads
 * bypass those entry points. Only setters restore externally modified bytes,
 * preserving the original behavior of Apply without an intervening setter. */
static int cb_shadow_current(cryo_effect *e, unsigned stage, unsigned slot)
{
    uint32_t guest = e->cb_guest[stage][slot];
    if (!guest) return 1;
    r10_resource *r = e->cb_res[stage][slot];
    if (!r) r = e->cb_res[stage][slot] = r10_resource_from(guest);
    return r && r->version == e->cb_uploaded_version[stage][slot];
}

/* Keep common unaligned guest values in registers through the bytewise
 * comparison and store. Signed zero and NaN payloads must be preserved. */
static inline int copy_numeric(uint8_t *dst, const void *src, uint32_t n, int compare)
{
    if (n == 16) {
        if (compare && !memcmp(dst, src, 16)) return 0;
        memcpy(dst, src, 16);
    } else if (n == 4) {
        if (compare && !memcmp(dst, src, 4)) return 0;
        memcpy(dst, src, 4);
    } else if (n == 64) {
        if (compare && !memcmp(dst, src, 64)) return 0;
        memcpy(dst, src, 64);
    } else {
        if (compare && !memcmp(dst, src, n)) return 0;
        memcpy(dst, src, n);
    }
    return 1;
}

/* A setter's bytes go into the effect's copy of the buffer. */
static inline __attribute__((always_inline)) void store_numeric(cryo_effect *e, const cryo_var *o, uint32_t at, const void *src, uint32_t n)
{
    unsigned stage = o->stage, slot = o->bind;
    uint8_t *dst = e->cb_bytes[stage][slot] + at;
    int current = cb_shadow_current(e, stage, slot);
    if (!copy_numeric(dst, src, n, !publish_all() && current)) return;
    if (r10_effect_lazy > 0 && current) {
        /* The device's buffer equals the copy outside the changed bytes: only those are uploaded. */
        if (!e->cb_dirty[stage][slot]) { e->cb_lo[stage][slot] = at; e->cb_hi[stage][slot] = at + n; }
        else {
            if (at < e->cb_lo[stage][slot]) e->cb_lo[stage][slot] = at;
            if (at + n > e->cb_hi[stage][slot]) e->cb_hi[stage][slot] = at + n;
        }
        e->cb_dirty[stage][slot] = 1;
        ++e->value_generation;
    } else mark_cb(e, stage, slot);
    if (e->wvp_ok)
        for (const cryo_var *v = e->world_view_proj; v; v = v->next_binding)
            if (v->stage == stage && v->bind == slot && at < v->offset + 64 && v->offset < at + n) { wvp_check(e); break; }
}

static void write_numeric(cryo_var *v, const void *src, uint32_t n)
{
    if (!v || !src || !n || v->kind != CRYO_NUM) return;
    cryo_effect *e = v->effect;
    for (cryo_var *o = v->first_binding; o; o = o->next_binding) {
        uint32_t c = n < o->size ? n : o->size;
        uint8_t *dst = e->cb_bytes[o->stage][o->bind];
        if (!dst || o->bind >= CRYO_CB_SLOTS || o->offset + c > e->cb_size[o->stage][o->bind]) continue;
        uint64_t before = e->value_generation;
        store_numeric(e, o, o->offset, src, c);
        if (e->value_generation != before) e->wvp_stable = 0;
    }
}

/* The applied pass (pass 0 before any Apply) gives each texture and sampler its register. */
static const cryo_pass *applied_pass(const cryo_effect *e)
{
    return e->cur ? e->cur : (e->pass_count ? &e->pass[0] : NULL);
}

static void_com_object *srv_object(uint32_t guest);
static void effect_publish_seeded(cryo_effect *e, r10_device *d)
{
    int all = publish_all();
    int full = all || !e->published || e->published_device != d || e->published_pass != e->cur ||
               e->published_epoch != d->effect_binding_epoch;
    if (!full && e->published_generation == e->value_generation && !d->tracing) return;
    int retry = 0;
    /* A publication may change bindings needed by another effect, even when
     * both passes use the same shaders. Record the final epoch after helpers. */
    ++d->effect_binding_epoch;
    if (d->tracing) {           /* traced frame (r10-trace-now): numeric variables as the cb will hold them */
        for (uint32_t i = 0; i < e->var_count; ++i) {
            const cryo_var *v = e->vars[i];
            if (!v || v->kind != CRYO_NUM || v->stage > 1 || v->bind >= CRYO_CB_SLOTS) continue;
            const uint8_t *cb = e->cb_bytes[v->stage][v->bind];
            float f[16] = { 0 };
            uint32_t nf = v->size >= 64 ? 16 : 4;
            if (cb && v->offset + nf * 4 <= e->cb_size[v->stage][v->bind]) memcpy(f, cb + v->offset, nf * 4);
            if (nf == 16)
                R10_LOG("TRACE   effect %p %s var %s cb%u+%u size %u class %u = %g %g %g %g | %g %g %g %g | %g %g %g %g | %g %g %g %g",
                        (void *)e, v->stage ? "vs" : "ps", v->name, v->bind, v->offset, v->size, (unsigned)v->mclass, f[0], f[1], f[2], f[3],
                        f[4], f[5], f[6], f[7], f[8], f[9], f[10], f[11], f[12], f[13], f[14], f[15]);
            else
                R10_LOG("TRACE   effect %p %s var %s cb%u+%u size %u = %g %g %g %g", (void *)e, v->stage ? "vs" : "ps",
                        v->name, v->bind, v->offset, v->size, f[0], f[1], f[2], f[3]);
        }
    }
    for (int stage = 0; stage < 2; ++stage) {
        for (uint32_t slot = 0; slot < CRYO_CB_SLOTS; ++slot) {
            if (!e->cb_size[stage][slot] || (!full && !e->cb_dirty[stage][slot])) continue;
            uint32_t guest = ensure_cb_guest(e, d, stage, slot);
            if (!guest) { retry = 1; continue; }
            r10_stage_state *state = stage ? &d->st.vs : &d->st.ps;
            r10_resource *r = e->cb_res[stage][slot];
            if (!r) r = e->cb_res[stage][slot] = r10_resource_from(guest);
            if (!r) { retry = 1; continue; }
            if (e->cb_dirty[stage][slot]) {
                uint32_t lo = e->cb_lo[stage][slot], n = e->cb_hi[stage][slot] - lo;
                d->be->resource_update(d, r, 0, lo, 0, 0, n, 1, 1, e->cb_bytes[stage][slot] + lo, n, n);
                e->cb_uploaded_version[stage][slot] = r->version;
                e->cb_dirty[stage][slot] = 0;
            }
            bind_ref((void_com_object **)&state->cb[slot], &r->obj.com);
            d->st.dirty |= stage ? R10_DIRTY_VS_CB : R10_DIRTY_PS_CB;
        }
    }
    if (full || e->published_resources != e->resource_generation) {
        /* A bare later alias preserves its incoming binding. Replay all resource
         * variables from the start whenever any resource changes. */
        int textured = 0, samp0 = 0;
        uint32_t samp = 0;
        const cryo_pass *p = applied_pass(e);
        /* This list keeps the parse order while avoiding numeric variables. */
        for (uint32_t i = 0; i < e->resource_count; ++i) {
            uint32_t slot = p ? p->slot[e->resource_index[i]] : e->resource_vars[i]->bind;
            if (slot == CRYO_NO_SLOT) continue;  /* the applied pass does not read it */
            cryo_var *v = e->resource_vars[i];
            /* Preserve fallback-sampler accounting even for unchanged variables. */
            if (v->kind == CRYO_TEX) textured = 1;
            if (v->kind == CRYO_SAMP && v->stage == 0 && slot == 0 && v->sampler) samp0 = 1;
            v->publish_dirty = 0;
            if (v->kind == CRYO_TEX) {
                /* Keep the 1x1 white stand-in until SetResource stores a real view.
                 * Do not cover a view the device already has when this variable is bare. */
                if (v->srv) {
                    if (!v->srv_obj) v->srv_obj = srv_object(v->srv);
                    if (v->srv_obj) bind_srv_object(d, (int)v->stage, slot, v->srv_obj);
                    else retry = 1;   /* not a view: the slot keeps what it holds (bind_srv) */
                    static unsigned bound;
                    if (bound < 16 && slot < R10_SRV_SLOTS) {
                        r10_stage_state *s = v->stage ? &d->st.vs : &d->st.ps;
                        r10_view *cur = s->srv[slot];
                        R10_LOG("effect tex %s stage %u slot %u bound %ux%u", v->name, v->stage, slot,
                                cur && cur->res ? cur->res->desc.width : 0,
                                cur && cur->res ? cur->res->desc.height : 0);
                        ++bound;
                    }
                } else if (slot < R10_SRV_SLOTS) {
                    r10_stage_state *s = v->stage ? &d->st.vs : &d->st.ps;
                    r10_view *cur = s->srv[slot];
                    static unsigned bare;
                    if (bare < 8) {
                        R10_LOG("effect tex %s stage %u slot %u bare current %ux%u",
                                v->name, v->stage, slot,
                                cur && cur->res ? cur->res->desc.width : 0,
                                cur && cur->res ? cur->res->desc.height : 0);
                        ++bare;
                    }
                    if (!cur) {
                        uint32_t srv = white_srv(d);
                        if (srv) bind_srv(d, (int)v->stage, slot, srv);
                        else retry = 1;
                    }
                }
            } else {
                if (v->sampler_obj) {
                    bind_sampler_object(d, (int)v->stage, slot, v->sampler_obj);
                    if (v->stage == 0 && slot == 0) samp0 = 1;
                    continue;
                }
                if (!v->sampler && v->has_samp_desc) v->sampler = sampler_state(d, v->samp_desc);
                uint32_t st = v->sampler;
                if (st) {
                    void_com_object *o = (void_com_object *)void_com_try(st);
                    if (class_is(o, "ID3D10SamplerState")) v->sampler_obj = o;
                }
                if (!st) {
                    if (!samp) samp = linear_sampler(d);
                    st = samp;
                }
                if (st) bind_sampler(d, (int)v->stage, slot, st);
                else retry = 1;
                if (st && v->stage == 0 && slot == 0) samp0 = 1;
            }
        }
        if (textured && !samp0) {
            if (!samp) samp = linear_sampler(d);
            if (samp) bind_sampler(d, 0, 0, samp);
            else retry = 1;
        }
    }
    e->published_resources = e->resource_generation;
    e->published = !retry;
    e->published_device = d;
    e->published_pass = e->cur;
    e->published_epoch = d->effect_binding_epoch;
    e->published_generation = e->value_generation;
}

static void effect_publish(cryo_effect *e, r10_device *d)
{
    if (!e || !d || !d->be || !d->be->resource_update) return;
    if (!(r10_effect_lazy > 0 && e->wvp_ok && wvp_dumped && !effect_is_screen(e))) seed_unwritten_matrices(e);
    effect_publish_seeded(e, d);
}

/* ------------------------------------------------------------------ deferred publication
 * Direct3D 10 commits effect variables in Apply; this renderer published on every setter, so that a variable set
 * after Apply still reaches the draw. One draw sets 10-20 variables: each copied the whole constant buffer to the
 * backend and walked the textures again, and all but the last result were never drawn.
 * A setter now leaves a request; r10_effect_flush runs it before the next reader or writer of the published state
 * (list in r10.h). Between two requests of one effect only its setters ran, so the last publication gives the state
 * of the whole sequence, with these cases handled where they arise:
 * - another effect's request or Apply: the older request runs first (the last one to publish owns the slots);
 * - a texture set to NULL: a bare variable keeps what is bound, so the earlier value has to be bound before;
 * - Apply of another pass: the request belongs to the registers of the old pass;
 * - the world matrix seeding reads guest memory: it stays at the setter (and the screen effect, which rewrites its
 *   matrix on every publication, is not deferred). */
struct cryo_effect *r10_effect_pending;
int r10_effect_lazy;

void r10_effect_lazy_init(void)
{
    const char *env = getenv("CRYO_EFFECT_LAZY");
    r10_effect_lazy = env && *env ? atoi(env) & 3 : 3;
    R10_LOG("effect publication: CRYO_EFFECT_LAZY=%d", r10_effect_lazy);
}

void r10_effect_flush_slow(void)
{
    cryo_effect *e = r10_effect_pending;
    r10_effect_pending = NULL;
    if (e && r10_dev) effect_publish_seeded(e, r10_dev);
}

static inline __attribute__((always_inline)) void effect_request(cryo_effect *e, r10_device *d)
{
    if (!(r10_effect_lazy & 1) || d->tracing || publish_all() || effect_is_screen(e)) {
        r10_effect_flush();
        effect_publish(e, d);
        return;
    }
    if (r10_effect_pending != e) { r10_effect_flush(); r10_effect_pending = e; }
    if (!e->wvp_ok || !wvp_dumped) seed_unwritten_matrices(e);
}
static void_com_object *srv_object(uint32_t guest)
{
    void_com_object *o = guest ? (void_com_object *)void_com_try(guest) : NULL;
    return class_is(o, "ID3D10ShaderResourceView") ? o : NULL;
}

/* `take_create_ref` consumes the reference r10_create_view already returned. */
static void assign_srv(cryo_var *v, uint32_t srv, int take_create_ref)
{
    if (!v) {
        if (take_create_ref && srv) r10_object_release_guest(srv);
        return;
    }
    if (v->srv == srv) {
        if (take_create_ref && srv) r10_object_release_guest(srv);
        return;
    }
    if (v->srv) r10_object_release_guest(v->srv);
    if (srv && !take_create_ref) r10_object_addref_guest(srv);
    v->srv = srv;
    v->srv_obj = srv_object(srv);
    v->publish_dirty = 1;
    if (v->effect) { ++v->effect->value_generation; ++v->effect->resource_generation; }
}

static void remember_resource(cryo_var *v, r10_device *d, uint32_t p)
{
    if (!v || v->kind != CRYO_TEX) return;
    if (p == v->srv_src && (v->srv || !p)) {
        if (v->effect && d) effect_request(v->effect, d);
        return;
    }
    uint32_t srv = 0;
    int owned = 0;
    void_com_object *o = (void_com_object *)void_com_try(p);
    if (class_is(o, "ID3D10ShaderResourceView")) srv = p;
    else if (d && (class_is(o, "ID3D10Texture2D") || class_is(o, "ID3D10Texture1D") || class_is(o, "ID3D10Texture3D"))) {
        if (!r10_create_view(d, R10_KIND_SRV, p, 0, &srv)) owned = 1;
        else srv = 0;
    } else if (p && void_vm_readable(p, 4)) {
        uint32_t inner = MEM32(p);
        o = (void_com_object *)void_com_try(inner);
        if (class_is(o, "ID3D10ShaderResourceView")) srv = inner;
    }
    if (!srv && p) {
        static unsigned logged;
        if (logged < 8) {
            uint32_t a = 0, b = 0;
            if (void_vm_readable(p, 8)) { a = MEM32(p); b = MEM32(p + 4); }
            R10_LOG("effect resource %s <- %08X (%08X %08X) unresolved", v->name, p, a, b);
            ++logged;
        }
        /* Leave srv_src alone so the same pointer is tried again once the device can see it. */
        if (v->effect && d) effect_request(v->effect, d);
        return;
    }
    cryo_effect *e = v->effect;
    int took = 0;
    if (!srv && r10_effect_pending == e) r10_effect_flush();
    if (e) {
        for (cryo_var *o2 = v->first_binding; o2; o2 = o2->next_binding) {
            assign_srv(o2, srv, owned && !took);
            if (owned && !took) took = 1;
            o2->srv_src = p;
        }
    }
    if (owned && !took) r10_object_release_guest(srv);
    if (e && d) effect_request(e, d);
}

static void publish_numeric(cryo_var *v, const void *src, uint32_t n)
{
    if (!v || v->kind != CRYO_NUM || !src || !n) return;
    write_numeric(v, src, n);
    if (r10_dev && v->effect) effect_request(v->effect, r10_dev);
}

/* SetMatrix / SetMatrixArray take row-major 4x4 floats. Like the Direct3D 10 effect runtime, store them
 * transposed in a column_major variable (the HLSL default: register j holds column j, which the shader
 * reads with dot(position, c[j])). SetRawValue stays a byte copy. Returns the bytes in `out`. */
static uint32_t matrix_for_cb(const cryo_var *v, const void *src, uint32_t n, float *out, uint32_t cap)
{
    if (!v || v->mclass != 3 || v->rows != 4 || v->cols != 4 || n < 64) return 0;
    uint32_t count = n / 64u;
    if (count * 64u > cap) count = cap / 64u;
    const float *m = (const float *)src;
    for (uint32_t k = 0; k < count; ++k)
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c) out[k * 16 + c * 4 + r] = m[k * 16 + r * 4 + c];
    return count * 64u;
}

static void publish_matrix(cryo_var *v, const void *src, uint32_t n)
{
    static float tmp[1024];
    uint32_t t = matrix_for_cb(v, src, n, tmp, sizeof tmp);
    if (t) publish_numeric(v, tmp, t);
    else publish_numeric(v, src, n);
}

/* byte_off is within the variable. Constant-buffer float4 arrays are 16 bytes
 * per element, which is also the stride sub_00407F59 walks. */
static inline __attribute__((always_inline)) void publish_bytes(cryo_var *v, uint32_t byte_off, const void *src, uint32_t n)
{
    if (!v || v->kind != CRYO_NUM || !src || !n || !v->effect) return;
    cryo_effect *e = v->effect;
    for (cryo_var *o = v->first_binding; o; o = o->next_binding) {
        if (byte_off >= o->size) continue;
        uint32_t room = o->size - byte_off;
        uint32_t c = n < room ? n : room;
        uint8_t *dst = e->cb_bytes[o->stage][o->bind];
        if (!dst || o->bind >= CRYO_CB_SLOTS || o->offset + byte_off + c > e->cb_size[o->stage][o->bind]) continue;
        store_numeric(e, o, o->offset + byte_off, src, c);
    }
    if (r10_dev) effect_request(e, r10_dev);
}
static void publish_at(cryo_var *v, uint32_t byte_off, const void *src, uint32_t n) { publish_bytes(v, byte_off, src, n); }

static uint32_t var_self(void)
{
    cryo_var *v = as_var(THIS_);
    return v ? v->com.guest : 0;
}

COM_METHOD(var, IsValid, 1)
{
    cryo_var *v = as_var(THIS_);
    if (v && v->kind == CRYO_TEX) {
        static unsigned n;
        if (n < 12) {
            R10_LOG("var valid tex %s", v->name);
            ++n;
        }
    }
    return v ? 1u : 0u;
}
COM_METHOD(var, GetType, 1) { return 0; }
COM_METHOD(var, GetDesc, 2)
{
    cryo_var *v = as_var(THIS_);
    uint32_t d = ARG(1);
    if (v && d && void_vm_writable(d, 24)) {
        memset(GPTR(d), 0, 24);
        if (!v->name_guest) v->name_guest = guest_cstr(v->name);
        MEM32(d + 0) = v->name_guest;
        MEM32(d + 16) = v->offset;
        MEM32(d + 20) = v->bind;
    }
    return 0;
}
COM_METHOD(var, GetAnnotationByIndex, 2) { (void)ARG(1); return 0; }
COM_METHOD(var, GetAnnotationByName, 2) { (void)ARG(1); return 0; }
/* A child has a stable COM identity and a binding chain of its own. Never
 * append these views to e->vars: resource slots and root lookup stay unchanged. */
static cryo_var *var_slice(cryo_var *v, uint32_t key, int element)
{
    if (!v || !v->members || key >= (element ? v->elements : v->members)) return NULL;
    if (key < 16 && v->slice[element][key]) return v->slice[element][key];
    cryo_var *first = NULL, *last = NULL;
    for (cryo_var *p = v->first_binding; p; p = p->next_binding) {
        if (!p->members || key >= (element ? p->elements : p->members)) return NULL;
        cryo_var *c;
        for (c = p->views; c; c = c->next_view)
            if (c->view_key == key && c->view_is_element == (uint32_t)element) break;
        if (!c) {
            c = new_var();
            if (!c) return NULL;
            c->effect = p->effect;
            c->kind = CRYO_NUM;
            c->stage = p->stage;
            c->bind = p->bind;
            c->offset = p->offset + (element ? key * p->stride : p->member_offset[key]);
            c->size = element ? p->stride : 16;
            snprintf(c->name, sizeof c->name, "%s", element ? p->name : p->member_name[key]);
            if (element) {
                c->members = p->members;
                c->elements = 1;
                c->stride = p->stride;
                memcpy(c->member_offset, p->member_offset, sizeof c->member_offset);
                memcpy(c->member_name, p->member_name, sizeof c->member_name);
            }
            c->view_key = key;
            c->view_is_element = (uint32_t)element;
            void_com_wrap(&c->com, &var_class, 0);
            c->com.destroy = var_destroy;
            void_com_wrap(&c->vector, &vec_class, 0);
            c->vector.destroy = child_keep;
            c->next_view = p->views;
            p->views = c;
        }
        if (!first) first = c;
        c->first_binding = first;
        if (last) last->next_binding = c;
        last = c;
    }
    if (last) last->next_binding = NULL;
    static unsigned slice_diag;
    if (first && !strcmp(v->name, "par_Lights") && slice_diag < 8) {
        ++slice_diag;
        R10_LOG("vmconst child name=%s key=%u element=%d offset=%u", first->name, key, element, first->offset);
    }
    if (key < 16) v->slice[element][key] = first;   /* the chain is complete: bindings are only added while parsing */
    return first;
}
COM_METHOD(var, GetMemberByIndex, 2)
{
    cryo_var *v = as_var(THIS_);
    cryo_var *c = var_slice(v, ARG(1), 0);
    return c ? c->com.guest : (v && !v->members ? var_self() : 0);
}
COM_METHOD(var, GetMemberByName, 2)
{
    cryo_var *v = as_var(THIS_);
    char name[64];
    if (v && guest_name(ARG(1), name, sizeof name))
        for (uint32_t i = 0; i < v->members; ++i)
            if (!strcmp(v->member_name[i], name)) {
                cryo_var *c = var_slice(v, i, 0);
                return c ? c->com.guest : 0;
            }
    return 0;
}
COM_METHOD(var, GetMemberBySemantic, 2) { (void)ARG(1); return 0; }
COM_METHOD(var, GetElement, 2)
{
    cryo_var *v = as_var(THIS_);
    cryo_var *c = var_slice(v, ARG(1), 1);
    return c ? c->com.guest : (v && !v->members ? var_self() : 0);
}
COM_METHOD(var, GetParentConstantBuffer, 1) { return 0; }
COM_METHOD(var, AsScalar, 1) { return var_self(); }
COM_METHOD(var, AsVector, 1)
{
    cryo_var *v = as_var(THIS_);
    return v && v->vector.guest ? v->vector.guest : 0;
}
static void vec_unused2(void)
{
    static unsigned n;
    if (n < 8) { R10_LOG("vec unused 2-arg caller %08X", g_cur_func); ++n; }
    g_eax = 0;
    g_esp += 12;
}
static void vec_unused4(void)
{
    static unsigned n;
    if (n < 8) { R10_LOG("vec unused 4-arg caller %08X", g_cur_func); ++n; }
    g_eax = 0;
    g_esp += 20;
}
/* Vector vtable slot 27 (+0x6C). Wrappers 00406A0A, 00407860 and 00407F59
 * pass a pointer to one 16-byte vector. */
COM_METHOD(var, SetFloatVector, 2)
{
    cryo_var *v = as_var(THIS_);
    uint32_t src = ARG(1);
    if (v && src && void_vm_readable(src, 16)) publish_at(v, 0, GPTR(src), 16);
    return 0;
}
/* Vector vtable slot 33 (+0x84). sub_00401E83: SetFloatVectorArray(data, offset, count). */
static void set_vectors(cryo_var *v, uint32_t src, uint32_t elem, uint32_t count)
{
    static unsigned n;
    if (n < 8) {
        R10_LOG("vec array %s off %u count %u src %08X", v ? v->name : "?", elem, count, src);
        ++n;
    }
    if (!v || !src || !count || count > 1024u) return;
    uint32_t bytes = count * 16u;
    uint32_t skip = elem * 16u;
    if (skip > (1u << 20) || !void_vm_readable(src, bytes)) return;
    publish_at(v, skip, GPTR(src), bytes);
}
COM_METHOD(var, SetFloatVectorArray, 4)
{
    set_vectors(as_var(THIS_), ARG(1), ARG(2), ARG(3));
    return 0;
}
COM_METHOD(var, AsMatrix, 1) { return var_self(); }
COM_METHOD(var, AsString, 1) { return var_self(); }
COM_METHOD(var, AsShaderResource, 1) { return var_self(); }
COM_METHOD(var, AsRenderTargetView, 1) { return var_self(); }
COM_METHOD(var, AsDepthStencilView, 1) { return var_self(); }
COM_METHOD(var, AsConstantBuffer, 1) { return var_self(); }
COM_METHOD(var, AsShader, 1) { return var_self(); }
COM_METHOD(var, AsBlend, 1) { return var_self(); }
COM_METHOD(var, AsDepthStencil, 1) { return var_self(); }
COM_METHOD(var, AsRasterizer, 1) { return var_self(); }
COM_METHOD(var, AsSampler, 1) { return var_self(); }
COM_METHOD(var, SetRawValue, 4)
{
    cryo_var *v = as_var(THIS_);
    uint32_t src = ARG(1), off = ARG(2), count = ARG(3);
    if (v && v->kind == CRYO_NUM && off <= v->size && count <= v->size - off &&
            src && count && count <= 4096 && void_vm_readable(src, count))
        publish_at(v, off, GPTR(src), count);
    return 0;
}
COM_METHOD(var, GetRawValue, 4)
{
    cryo_var *v = as_var(THIS_);
    uint32_t out = ARG(1), off = ARG(2), count = ARG(3);
    if (v && v->kind == CRYO_NUM && out && count && off <= v->size && count <= v->size - off && void_vm_writable(out, count)) {
        uint8_t *src = v->effect->cb_bytes[v->stage][v->bind];
        if (src && v->offset + off + count <= v->effect->cb_size[v->stage][v->bind])
            memcpy(GPTR(out), src + v->offset + off, count);
    }
    return 0;
}
/* Slot 25. sub_0040745F passes the float bits. sub_00401D20 and sub_0040AC90
 * pass a pointer (matrix, or the SRV/texture). */
static void set_typed(cryo_var *v, uint32_t arg)
{
    static unsigned n;
    if (n < 24) {
        R10_LOG("var set %s kind %u size %u arg %08X caller %08X",
                v ? v->name : "?", v ? v->kind : 0, v ? v->size : 0, arg, g_cur_func);
        ++n;
    }
    if (!v) return;
    if (v->kind == CRYO_TEX) {
        remember_resource(v, r10_dev, arg);
        return;
    }
    if (v->kind != CRYO_NUM) return;
    if (v->size == 4) {
        publish_numeric(v, &arg, 4);
    } else if (arg && v->size && v->size <= 4096 && void_vm_readable(arg, v->size)) {
        publish_matrix(v, GPTR(arg), v->size);   /* SetMatrix on a matrix, a plain copy otherwise */
    }
}
COM_METHOD(var, SetTyped, 2)
{
    set_typed(as_var(THIS_), ARG(1));
    return 0;
}
/* Slot 26 is GetFloat / GetMatrix / GetResource, or SetIntVector on the vector
 * interface. Every one of those callers pushes this plus one dword. */
COM_METHOD(var, GetTyped, 2) { (void)ARG(1); return 0; }
/* Slot 27. Vector wrappers (0x407860, 0x406A0A) push this and a pointer to 16
 * bytes. Scalar SetFloatArray (0x406852) and matrix SetMatrixArray (0x40232E)
 * push this, data, offset, count. */
static void set_wide(cryo_var *v, uint32_t src, uint32_t bytes, int matrices)
{
    if (!v || v->kind != CRYO_NUM || !src || !bytes || !void_vm_readable(src, bytes)) return;
    uint32_t nwrite = v->size && bytes > v->size ? v->size : bytes;
    if (matrices) publish_matrix(v, GPTR(src), nwrite);   /* SetMatrixArray */
    else publish_numeric(v, GPTR(src), nwrite);
}
static void var_SetWide(void)
{
    cryo_var *v = as_var(THIS_);
    uint32_t caller = g_cur_func;
    uint32_t src = ARG(1);
    uint32_t bytes = 16;
    uint32_t pop = 8;
    if (caller == 0x00406852u) {
        pop = 16;
        uint32_t count = ARG(3);
        bytes = count > 1024u ? 4096u : count * 4u;
    } else if (caller == 0x0040232Eu) {
        pop = 16;
        uint32_t count = ARG(3);
        bytes = count ? count * 64u : 64u;
        if (bytes > 4096u) bytes = 4096u;
    }
    static unsigned n;
    if (n < 16) {
        R10_LOG("var wide %s caller %08X src %08X bytes %u", v ? v->name : "?", caller, src, bytes);
        ++n;
    }
    set_wide(v, src, bytes, caller == 0x0040232Eu);
    g_eax = 0;
    g_esp += 4u + pop;
}

/* The setters above for the native parameter binder (android/native/effect_vars.c), without the two COM calls that the
 * engine's EffectVar_DX10 wrappers make per value. A handle from r10_effect_var is good while r10_effect_epoch stays. */
void *r10_effect_var(uint32_t guest)
{
    cryo_var *v = as_var(guest);
    return v && v->com.guest == guest && v->vector.guest && v->effect ? v : NULL;
}
void r10_effect_set_typed(void *v, uint32_t value) { set_typed((cryo_var *)v, value); }              /* SetFloat, SetMatrix, SetResource */
void r10_effect_set_vector(void *v, const void *four) { publish_bytes((cryo_var *)v, 0, four, 16); } /* SetFloatVector */
void r10_effect_set_vectors(void *v, uint32_t src, uint32_t count) { set_vectors((cryo_var *)v, src, 0, count); }
void r10_effect_set_floats(void *v, uint32_t src, uint32_t count) { set_wide((cryo_var *)v, src, count > 1024u ? 4096u : count * 4u, 0); }
void r10_effect_set_matrices(void *v, uint32_t src, uint32_t count)
{
    uint32_t bytes = count ? count * 64u : 64u;
    set_wide((cryo_var *)v, src, bytes > 4096u ? 4096u : bytes, 1);
}
/* GetElement(i) -> GetMemberByIndex(j) -> AsVector -> SetFloatVector over an array of structs. 0: the variable has no such
 * members, nothing was written and the engine's own loop must run. */
int r10_effect_set_structs(void *p, uint32_t src, int32_t elements, int32_t rows)
{
    cryo_var *v = (cryo_var *)p;
    if (elements <= 0 || rows <= 0) return 1;
    if (!v->members || (uint32_t)elements > v->elements || rows > 16 || !void_vm_readable(src, (uint32_t)elements * (uint32_t)rows * 16u)) return 0;
    for (int32_t i = 0; i < elements; ++i) {
        cryo_var *one = var_slice(v, (uint32_t)i, 1);
        if (!one || (uint32_t)rows > one->members) return 0;
        for (int32_t j = 0; j < rows; ++j) {
            cryo_var *row = var_slice(one, (uint32_t)j, 0);
            if (!row || !row->vector.guest) return 0;
        }
    }
    for (int32_t i = 0; i < elements; ++i) {
        cryo_var *one = var_slice(v, (uint32_t)i, 1);
        for (int32_t j = 0; j < rows; ++j, src += 16) publish_bytes(var_slice(one, (uint32_t)j, 0), 0, GPTR(src), 16);
    }
    return 1;
}

/* ID3D10Effect : IUnknown, then IsValid ... GetTechniqueByIndex at slot 12. */
COM_METHOD(fx, QueryInterface, 3)
{
    cryo_effect *e = (cryo_effect *)void_com_host(THIS_);
    void_com_addref(&e->com);
    if (ARG(2)) MEM32(ARG(2)) = THIS_;
    return 0;
}
COM_METHOD(fx, AddRef, 1) { return void_com_addref((void_com_object *)void_com_host(THIS_)); }
COM_METHOD(fx, Release, 1) { return void_com_release((void_com_object *)void_com_host(THIS_)); }
COM_METHOD(fx, IsValid, 1) { return 1; }
/* Registration (sub_00407324) calls +0x10 as (effect, variable, desc) and reads
 * desc+0xC == 5 to mean "texture". Every other caller is the 1-arg IsPool. */
static void fx_IsPool(void)
{
    g_eax = 0;
    if (g_cur_func == 0x00407324u) {
        cryo_var *v = as_var(ARG(1));
        uint32_t desc = ARG(2);
        if (v && v->kind == CRYO_TEX && desc && void_vm_writable(desc, 0x2C)) MEM32(desc + 0xC) = 5;
        static unsigned nreg;
        if (nreg < 12) {
            R10_LOG("effect reg %s kind %d", v ? v->name : "?", v ? (int)v->kind : -1);
            ++nreg;
        }
        g_esp += 4u + 12u;
        return;
    }
    g_esp += 4u + 4u;
}
/* The shader validator calls this slot with (this, technique, out). It only
 * tests the HRESULT. A 2-arg GetDevice would leave one dword on the guest stack. */
COM_METHOD(fx, GetDevice, 3)
{
    (void)void_com_host(THIS_);
    return 0;
}
COM_METHOD(fx, GetDesc, 2)
{
    uint32_t d = ARG(1);
    if (!d) return E_INVALIDARG_;
    cryo_effect *e = (cryo_effect *)void_com_host(THIS_);
    memset(GPTR(d), 0, 24);
    MEM32(d + 20) = e ? e->tech_count : 0; /* Techniques */
    return 0;
}
COM_METHOD(fx, GetConstantBufferByIndex, 2) { (void)ARG(1); return 0; }
/* Texture registration (sub_0040BE42) calls +0x20 as (effect, 0, index) and
 * compares the pointer to the variable it is classifying. A real name lookup
 * is the 2-arg GetConstantBufferByName and still returns null. */
static void fx_GetConstantBufferByName(void)
{
    g_eax = 0;
    if (g_cur_func == 0x0040BE42u) {
        cryo_effect *e = (cryo_effect *)void_com_host(THIS_);
        uint32_t index = ARG(2);
        if (e && index < 128) {
            for (uint32_t i = 0; i < e->var_count; ++i) {
                cryo_var *v = e->vars[i];
                /* The search stores index>>1 as the texture slot, so tN is reported at index 2N. */
                if (v && v->kind == CRYO_TEX && index == (v->bind << 1)) { g_eax = v->com.guest; break; }
            }
        }
        g_esp += 4u + 12u;
        return;
    }
    g_esp += 4u + 8u;
}
/* Shader::bind calls +0x24 as (this, 0, name) and treats a null return as "missing". */
COM_METHOD(fx, GetVariableByIndex, 3)
{
    cryo_effect *e = (cryo_effect *)void_com_host(THIS_);
    char name[64];
    (void)ARG(1);
    if (!guest_name(ARG(2), name, sizeof name)) return 0;
    cryo_var *v = find_var(e, name);
    static unsigned nlook;
    if (nlook < 20) {
        R10_LOG("effect lookup %s -> %08X", name, v ? v->com.guest : 0);
        ++nlook;
    }
    return v ? v->com.guest : 0;
}
COM_METHOD(fx, GetVariableByName, 2)
{
    cryo_effect *e = (cryo_effect *)void_com_host(THIS_);
    char name[64];
    if (!guest_name(ARG(1), name, sizeof name)) return 0;
    cryo_var *v = find_var(e, name);
    return v ? v->com.guest : 0;
}
COM_METHOD(fx, GetVariableBySemantic, 2) { (void)ARG(1); return 0; }
static int name_is(uint32_t guest, const char *want)
{
    char name[64];
    return guest_name(guest, name, sizeof name) && strcmp(name, want) == 0;
}
COM_METHOD(fx, GetTechniqueByIndex, 2)
{
    cryo_effect *e = (cryo_effect *)void_com_host(THIS_);
    uint32_t i = ARG(1);
    ensure_invalid_objects();
    return e && i < e->tech_count ? e->tech[i].com.guest : g_bad_tech.com.guest;
}
COM_METHOD(fx, GetTechniqueByName, 2)
{
    cryo_effect *e = (cryo_effect *)void_com_host(THIS_);
    char name[64];
    ensure_invalid_objects();
    if (!e || !guest_name(ARG(1), name, sizeof name)) return g_bad_tech.com.guest;
    for (uint32_t i = 0; i < e->tech_count; ++i)
        if (name_is(e->tech[i].name, name)) return e->tech[i].com.guest;
    static unsigned missed;
    if (missed < 16) {
        R10_LOG("effect %p has no technique %s (%u techniques)", (void *)e, name, e->tech_count);
        ++missed;
    }
    return g_bad_tech.com.guest;
}
COM_METHOD(fx, Optimize, 1) { return 0; }
COM_METHOD(fx, IsOptimized, 1) { return 1; }

/* ID3D10EffectTechnique has no IUnknown. GetPassByIndex is slot 4. */
COM_METHOD(tech, IsValid, 1) { return from_tech(THIS_)->effect ? 1 : 0; }
COM_METHOD(tech, GetDesc, 2)
{
    cryo_tech *t = from_tech(THIS_);
    uint32_t d = ARG(1);
    if (!d) return E_INVALIDARG_;
    if (!t->effect) return E_FAIL_;
    MEM32(d + 0) = t->name;
    MEM32(d + 4) = t->count; /* Passes */
    MEM32(d + 8) = 0;
    return 0;
}
COM_METHOD(tech, GetAnnotationByIndex, 2) { (void)ARG(1); return 0; }
COM_METHOD(tech, GetAnnotationByName, 2) { (void)ARG(1); return 0; }
COM_METHOD(tech, GetPassByIndex, 2)
{
    cryo_tech *t = from_tech(THIS_);
    uint32_t i = ARG(1);
    ensure_invalid_objects();
    if (!t->effect || i >= t->count) return g_bad_pass.com.guest;
    return t->effect->pass[t->first + i].com.guest;
}
COM_METHOD(tech, GetPassByName, 2)
{
    cryo_tech *t = from_tech(THIS_);
    char name[64];
    ensure_invalid_objects();
    if (!t->effect || !guest_name(ARG(1), name, sizeof name)) return g_bad_pass.com.guest;
    for (uint32_t i = 0; i < t->count; ++i)
        if (name_is(t->effect->pass[t->first + i].name, name)) return t->effect->pass[t->first + i].com.guest;
    return g_bad_pass.com.guest;
}
COM_METHOD(tech, ComputeStateBlockMask, 2) { (void)ARG(1); return E_FAIL_; }

/* ID3D10EffectPass has no IUnknown. GetDesc is slot 1 and fills D3D10_PASS_DESC. */
COM_METHOD(pass, IsValid, 1) { return from_pass(THIS_)->effect ? 1 : 0; }
COM_METHOD(pass, GetDesc, 2)
{
    cryo_pass *p = from_pass(THIS_);
    uint32_t d = ARG(1);
    if (!d) return E_INVALIDARG_;
    if (!p->effect) return E_FAIL_;
    MEM32(d + 0) = p->name;
    MEM32(d + 4) = 0;
    MEM32(d + 8) = p->code[CRYO_VS];
    MEM32(d + 12) = p->size[CRYO_VS];
    MEM32(d + 16) = 0;
    MEM32(d + 20) = 0xFFFFFFFFu;
    MEM32(d + 24) = 0x3f800000u;
    MEM32(d + 28) = 0x3f800000u;
    MEM32(d + 32) = 0x3f800000u;
    MEM32(d + 36) = 0x3f800000u;
    return 0;
}
COM_METHOD(pass, GetVertexShaderDesc, 2) { (void)ARG(1); return E_FAIL_; }
COM_METHOD(pass, GetGeometryShaderDesc, 2) { (void)ARG(1); return E_FAIL_; }
COM_METHOD(pass, GetPixelShaderDesc, 2) { (void)ARG(1); return E_FAIL_; }
COM_METHOD(pass, GetAnnotationByIndex, 2) { (void)ARG(1); return 0; }
COM_METHOD(pass, GetAnnotationByName, 2) { (void)ARG(1); return 0; }
static uint32_t take_shader(r10_device *d, int type, uint32_t code, uint32_t size)
{
    uint32_t guest = 0;
    if (!d || !code || size < 32) return 0;
    if (r10_create_shader(d, type, code, size, &guest) || !guest) return 0;
    r10_shader *s = (r10_shader *)r10_object_from(guest, type == 1 ? R10_KIND_VS : R10_KIND_PS);
    if (!s || !s->lib) {
        r10_object_release_guest(guest);
        return 0;
    }
    return guest;
}

/* Keep the GS object bound even if the library lacks an expansion. A pass
 * must never feed unexpanded point data directly to the pixel shader. */
static void ensure_pass_shaders(cryo_pass *p, r10_device *d)
{
    if (!p || !p->effect || !d || p->ready) return;
    p->shader[CRYO_VS] = take_shader(d, 1, p->code[CRYO_VS], p->size[CRYO_VS]);
    p->shader[CRYO_PS] = take_shader(d, 0, p->code[CRYO_PS], p->size[CRYO_PS]);
    if (p->code[CRYO_GS] && (r10_create_shader(d, 2, p->code[CRYO_GS], p->size[CRYO_GS], &p->shader[CRYO_GS]) ||
                             !p->shader[CRYO_GS]))
        p->shader[CRYO_GS] = 0;
    p->ready = 1;
    if (p->shader[CRYO_VS] && !fallback_effect) fallback_effect = p->effect;
}

static void ensure_shaders(cryo_effect *e, r10_device *d)
{
    if (!e || !d) return;
    for (uint32_t i = 0; i < e->pass_count; ++i) ensure_pass_shaders(&e->pass[i], d);
}

COM_METHOD(pass, Apply, 2)
{
    cryo_pass *p = from_pass(THIS_);
    (void)ARG(1);
    r10_device *d = r10_dev;
    cryo_effect *e = p->effect;
    if (!e) return E_FAIL_;
    if (!d) return 0;
    if (r10_effect_pending == e && e->cur == p) r10_effect_pending = NULL;   /* the publication below is the same one */
    else r10_effect_flush();
    ensure_pass_shaders(p, d);
    e->cur = p;
    if (p->shader[CRYO_VS]) fallback_effect = e;
    r10_bind_program(d, p->shader[CRYO_VS], p->shader[CRYO_PS]);
    r10_bind_geometry_shader(d, p->shader[CRYO_GS]);
    effect_publish(e, d);
    static unsigned logged;
    if (logged++ < 8)
        R10_LOG("pass Apply %u vs %08X ps %08X gs %08X vars %u", (unsigned)(p - e->pass), p->shader[CRYO_VS],
                p->shader[CRYO_PS], p->shader[CRYO_GS], e->var_count);
    if (d->tracing) {
        char tn[32] = "", pn[32] = "";
        uint32_t pi = (uint32_t)(p - e->pass);
        for (uint32_t t = 0; t < e->tech_count; ++t)
            if (pi >= e->tech[t].first && pi < e->tech[t].first + e->tech[t].count) guest_name(e->tech[t].name, tn, sizeof tn);
        guest_name(p->name, pn, sizeof pn);
        R10_LOG("TRACE   effect %p apply %s/%s vs %08X ps %08X gs %08X", (void *)e, tn, pn, p->shader[CRYO_VS],
                p->shader[CRYO_PS], p->shader[CRYO_GS]);
    }
    return 0;
}

int r10_effect_bind_latest(r10_device *d)
{
    if (!d || !fallback_effect || !fallback_effect->pass_count) return 0;
    cryo_pass *p = fallback_effect->cur ? fallback_effect->cur : &fallback_effect->pass[0];
    ensure_pass_shaders(p, d);
    if (!p->shader[CRYO_VS]) return 0;
    r10_bind_program(d, p->shader[CRYO_VS], p->shader[CRYO_PS]);
    r10_bind_geometry_shader(d, p->shader[CRYO_GS]);
    return d->st.vs.shader && d->st.vs.shader->lib ? 1 : 0;
}
COM_METHOD(pass, ComputeStateBlockMask, 2) { (void)ARG(1); return E_FAIL_; }

/* Slots past the public ID3D10Effect prefix. The validator calls +0xE8 and +0xF0
 * with (this, technique) and treats a non-negative return as success. */
#define FX_SLOT(n) \
    static void fx_slot_##n(void) { \
        static int once; \
        if (!once++) R10_LOG("effect slot %d caller %08X", n, g_cur_func); \
        g_eax = 0; \
        g_esp += 4u + 8u; \
    }
/* Wrappers in cryostasis.exe call these with the variable we handed back.
 * +0x50 copies out, +0x88 copies in (matrix is 64 bytes, float4 is 16), +0x98
 * is the texture pointer. The pop is the return slot plus every dword the
 * caller pushed and did not clean. */
static void fx_get_raw(void)
{
    cryo_var *v = as_var(ARG(1));
    uint32_t out = ARG(2), count = ARG(3);
    if (v && v->kind == CRYO_NUM && out && count && count <= 256 && count <= v->size && void_vm_writable(out, count)) {
        uint8_t *src = v->effect->cb_bytes[v->stage][v->bind];
        if (src && v->offset + count <= v->effect->cb_size[v->stage][v->bind]) memcpy(GPTR(out), src + v->offset, count);
    }
    g_eax = 0;
    g_esp += 4u + 16u;
}
static void fx_set_raw(void)
{
    cryo_var *v = as_var(ARG(1));
    uint32_t src = ARG(2);
    static unsigned logged;
    if (v && v->kind == CRYO_NUM && src && v->size && v->size <= 4096 && void_vm_readable(src, v->size)) {
        write_numeric(v, GPTR(src), v->size);
        if (logged < 12) {
            float f = 0;
            memcpy(&f, GPTR(src), v->size >= 4 ? 4 : v->size);
            R10_LOG("effect set %s +%u %u bytes first %g", v->name, v->offset, v->size, f);
            ++logged;
        }
        if (r10_dev) effect_request(v->effect, r10_dev);
    }
    g_eax = 0;
    g_esp += 4u + 12u;
}
/* Wrapper slot 8 (sub_00409FE8) is the path the material uploader uses for
 * both textures and matrices: index 0/2/6 in sub_00406FA0 push a matrix
 * pointer and call effect+0x98. A numeric write here is what fills the menu
 * projection. Textures stay on the SRV path. */
static void fx_set_resource(void)
{
    cryo_var *v = as_var(ARG(1));
    uint32_t src = ARG(2);
    static unsigned entered;
    if (entered < 16) {
        R10_LOG("fx98 cur %08X v %08X kind %d src %08X", g_cur_func, ARG(1), v ? (int)v->kind : -1, src);
        ++entered;
    }
    if (v && v->kind == CRYO_NUM) {
        static unsigned logged, missed;
        if (src && v->size && v->size <= 4096 && void_vm_readable(src, v->size)) {
            write_numeric(v, GPTR(src), v->size);
            if (logged < 12) {
                float f = 0;
                memcpy(&f, GPTR(src), v->size >= 4 ? 4 : v->size);
                R10_LOG("effect set %s +%u %u bytes first %g", v->name, v->offset, v->size, f);
                ++logged;
            }
            if (r10_dev) effect_request(v->effect, r10_dev);
        } else if (missed < 8) {
            R10_LOG("effect set miss %s size %u src %08X", v->name, v->size, src);
            ++missed;
        }
    } else {
        remember_resource(v, r10_dev, src);
    }
    g_eax = 0;
    g_esp += 4u + 12u;
}
static void fx_set_wide(void)
{
    static int once;
    if (!once++) R10_LOG("effect slot 36 caller %08X", g_cur_func);
    g_eax = 0;
    g_esp += 4u + 16u;
}
static void fx_set_pair(void)
{
    static int once;
    if (!once++) R10_LOG("effect slot 40 caller %08X", g_cur_func);
    g_eax = 0;
    g_esp += 4u + 16u;
}
static void fx_set_alt(void)
{
    cryo_var *v = as_var(ARG(1));
    if (v && v->kind == CRYO_TEX) remember_resource(v, r10_dev, ARG(2));
    else if (!v) {
        static int once;
        if (!once++) R10_LOG("effect slot 52 caller %08X", g_cur_func);
    }
    g_eax = 0;
    g_esp += 4u + 12u;
}
FX_SLOT(16) FX_SLOT(17) FX_SLOT(18) FX_SLOT(19) FX_SLOT(21) FX_SLOT(22) FX_SLOT(23)
FX_SLOT(24) FX_SLOT(25) FX_SLOT(26) FX_SLOT(27) FX_SLOT(28) FX_SLOT(29) FX_SLOT(30) FX_SLOT(31)
FX_SLOT(32) FX_SLOT(33) FX_SLOT(35) FX_SLOT(37) FX_SLOT(39)
FX_SLOT(41) FX_SLOT(42) FX_SLOT(43) FX_SLOT(44) FX_SLOT(45) FX_SLOT(46) FX_SLOT(47)
FX_SLOT(48) FX_SLOT(49) FX_SLOT(50) FX_SLOT(51) FX_SLOT(53) FX_SLOT(54) FX_SLOT(55)
FX_SLOT(56) FX_SLOT(57)
static void fx_slot_58(void) { g_eax = 0; g_esp += 4u + 8u; }
FX_SLOT(59)
static void fx_slot_60(void) { g_eax = 0; g_esp += 4u + 8u; }
FX_SLOT(61) FX_SLOT(62) FX_SLOT(64) FX_SLOT(66)
/* sub_00402919 calls +0xFC as (effect, arg, 6). +0x104 and +0x10C are (effect) only. */
static void fx_slot_63(void)
{
    static int once;
    g_eax = 0;
    if (g_cur_func == 0x00402919u) { g_esp += 4u + 12u; return; }
    if (!once++) R10_LOG("effect slot 63 caller %08X", g_cur_func);
    g_esp += 4u + 8u;
}
static void fx_slot_65(void)
{
    g_eax = 0;
    g_esp += 4u + (g_cur_func == 0x00408C92u ? 4u : 8u);
}
static void fx_slot_67(void)
{
    g_eax = 0;
    g_esp += 4u + (g_cur_func == 0x00405DC6u ? 4u : 8u);
}
FX_SLOT(68) FX_SLOT(69) FX_SLOT(70) FX_SLOT(71) FX_SLOT(72) FX_SLOT(73) FX_SLOT(74) FX_SLOT(75)
#undef FX_SLOT
static const void_fn fx_methods[] = {
    fx_QueryInterface, fx_AddRef, fx_Release, fx_IsValid, fx_IsPool, fx_GetDevice, fx_GetDesc,
    fx_GetConstantBufferByIndex, fx_GetConstantBufferByName, fx_GetVariableByIndex, fx_GetVariableByName,
    fx_GetVariableBySemantic, fx_GetTechniqueByIndex, fx_GetTechniqueByName, fx_Optimize, fx_IsOptimized,
    fx_slot_16, fx_slot_17, fx_slot_18, fx_slot_19, fx_get_raw, fx_slot_21, fx_slot_22, fx_slot_23,
    fx_slot_24, fx_slot_25, fx_slot_26, fx_slot_27, fx_slot_28, fx_slot_29, fx_slot_30, fx_slot_31,
    fx_slot_32, fx_slot_33, fx_set_raw, fx_slot_35, fx_set_wide, fx_slot_37, fx_set_resource, fx_slot_39,
    fx_set_pair, fx_slot_41, fx_slot_42, fx_slot_43, fx_slot_44, fx_slot_45, fx_slot_46, fx_slot_47,
    fx_slot_48, fx_slot_49, fx_slot_50, fx_slot_51, fx_set_alt, fx_slot_53, fx_slot_54, fx_slot_55,
    fx_slot_56, fx_slot_57, fx_slot_58, fx_slot_59, fx_slot_60, fx_slot_61, fx_slot_62, fx_slot_63,
    fx_slot_64, fx_slot_65, fx_slot_66, fx_slot_67, fx_slot_68, fx_slot_69, fx_slot_70, fx_slot_71,
    fx_slot_72, fx_slot_73, fx_slot_74, fx_slot_75
};
static const void_fn tech_methods[] = {
    tech_IsValid, tech_GetDesc, tech_GetAnnotationByIndex, tech_GetAnnotationByName,
    tech_GetPassByIndex, tech_GetPassByName, tech_ComputeStateBlockMask
};
static const void_fn pass_methods[] = {
    pass_IsValid, pass_GetDesc, pass_GetVertexShaderDesc, pass_GetGeometryShaderDesc, pass_GetPixelShaderDesc,
    pass_GetAnnotationByIndex, pass_GetAnnotationByName, pass_Apply, pass_ComputeStateBlockMask
};
static void_com_class fx_class = { "ID3D10Effect", (int)(sizeof fx_methods / sizeof fx_methods[0]), fx_methods, 0 };
static void_com_class tech_class = { "ID3D10EffectTechnique", 7, tech_methods, 0 };
static void_com_class pass_class = { "ID3D10EffectPass", 9, pass_methods, 0 };

/* First nested vertex DXBC. Real FX10 stores those containers at odd offsets
 * (diffuse_simple_00.fxo puts the first one at byte 497), so a 4-byte stride misses them. */
static int dxbc_is_container(const uint8_t *b, uint32_t size, uint32_t i, uint32_t *n)
{
    if (i + 32 > size || memcmp(b + i, "DXBC", 4) != 0) return 0;
    uint32_t ver, chunks;
    memcpy(&ver, b + i + 20, 4);
    memcpy(n, b + i + 24, 4);
    memcpy(&chunks, b + i + 28, 4);
    return ver == 1 && *n >= 32 && i + *n <= size && chunks >= 1 && chunks <= 16;
}
static int signature_has_position(const uint8_t *blob, uint32_t n)
{
    r10_sig *sig = NULL;
    uint32_t count = 0;
    int ok = r10_shader_input_signature(blob, n, &sig, &count);
    int pos = 0;
    if (ok) for (uint32_t k = 0; k < count; ++k)
        if (strcmp(sig[k].name, "POSITION") == 0) pos = 1;
    free(sig);
    return pos;
}
/* SHEX/SHDR version token: bits 16..31 are the program type (0 pixel, 1 vertex, 2 geometry). */
static int dxbc_stage(const uint8_t *blob, uint32_t n)
{
    if (n < 32) return -1;
    uint32_t chunks = 0;
    memcpy(&chunks, blob + 28, 4);
    if (chunks < 1 || chunks > 16 || 32u + chunks * 4u > n) return -1;
    for (uint32_t c = 0; c < chunks; ++c) {
        uint32_t at = 0, sz = 0, ver = 0;
        memcpy(&at, blob + 32 + c * 4, 4);
        if ((uint64_t)at + 12 > n) continue;
        if (memcmp(blob + at, "SHEX", 4) != 0 && memcmp(blob + at, "SHDR", 4) != 0) continue;
        memcpy(&sz, blob + at + 4, 4);
        if (sz < 4 || (uint64_t)at + 8 + sz > n) continue;
        memcpy(&ver, blob + at + 8, 4);
        return (int)((ver >> 16) & 0xFFFFu);
    }
    return -1;
}

static int locate_signature(const uint8_t *b, uint32_t size, uint32_t *off, uint32_t *len)
{
    if (size < 64 || memcmp(b, "DXBC", 4) != 0) return 0;
    uint32_t fallback_off = 0, fallback_len = 0;
    for (uint32_t i = 4; i + 32 <= size; ++i) {
        uint32_t n = 0;
        if (!dxbc_is_container(b, size, i, &n)) continue;
        r10_sig *sig = NULL;
        uint32_t count = 0;
        int ok = r10_shader_input_signature(b + i, n, &sig, &count);
        free(sig);
        if (!ok || !count) continue;
        if (!fallback_len) { fallback_off = i; fallback_len = n; }
        if (signature_has_position(b + i, n)) { *off = i; *len = n; return 1; }
    }
    if (!fallback_len) return 0;
    *off = fallback_off;
    *len = fallback_len;
    return 1;
}

/* fx_4_0 binary (the FX10 chunk), laid out as Effects11 EffectBinaryFormat.h:
 * a 19-dword header (version, then counts), the unstructured blob U (strings,
 * types, constants, shader bytecode; every offset points into U), then the
 * structured dwords: cbuffers with their numeric variables, object variables,
 * techniques with passes. Checked against all 630 .fxo files of the game
 * (one $Globals cbuffer, no pools, passes assign only VS/PS/GS). */
typedef struct fx_reader {
    const uint8_t *u, *s;
    uint32_t ulen, slen, at;
    int bad;
} fx_reader;

typedef struct fx_shader_ref { uint32_t off, size; } fx_shader_ref;
typedef struct fx_pass_ref {
    uint32_t name;
    fx_shader_ref sh[3];
} fx_pass_ref;
typedef struct fx_sampler_ref {
    uint32_t name;
    uint32_t desc[13];
} fx_sampler_ref;
typedef struct fx_numeric_ref {
    uint32_t name, type, offset, def, size, cb_size; /* offsets into U, except cbuffer offsets/sizes */
} fx_numeric_ref;
/* Offsets are into the FX10 chunk. */
typedef struct fx_layout {
    uint32_t tech_name[CRYO_TECH_MAX], tech_first[CRYO_TECH_MAX], tech_count[CRYO_TECH_MAX];
    uint32_t techs, passes, samplers, numerics;
    fx_numeric_ref numeric[CRYO_VAR_MAX];
    fx_pass_ref pass[CRYO_PASS_MAX];
    fx_sampler_ref sampler[32];
} fx_layout;

static uint32_t fx_next(fx_reader *r)
{
    if (r->bad || (uint64_t)r->at + 4 > r->slen) { r->bad = 1; return 0; }
    uint32_t v = rd32(r->s + r->at);
    r->at += 4;
    return v;
}
static uint32_t fx_u(fx_reader *r, uint32_t off)
{
    if ((uint64_t)off + 4 > r->ulen) { r->bad = 1; return 0; }
    return rd32(r->u + off);
}
/* Type record: name, var type (1 numeric, 2 object, 3 struct), elements, sizes, then the object type. */
static void fx_type(fx_reader *r, uint32_t off, uint32_t *vt, uint32_t *elems, uint32_t *obj)
{
    *vt = fx_u(r, off + 4);
    *elems = fx_u(r, off + 8);
    *obj = *vt == 2 ? fx_u(r, off + 24) : 0;
}
static void fx_skip(fx_reader *r, uint32_t n)
{
    if ((uint64_t)r->at + 4ull * n > r->slen) { r->bad = 1; return; }
    r->at += 4 * n;
}
/* Annotation: name, type, then one value offset (strings: one per element). */
static void fx_annotations(fx_reader *r)
{
    uint32_t n = fx_next(r);
    if (n > 1024) { r->bad = 1; return; }
    for (uint32_t i = 0; i < n && !r->bad; ++i) {
        uint32_t vt, elems, obj;
        fx_next(r);
        fx_type(r, fx_next(r), &vt, &elems, &obj);
        fx_skip(r, vt == 2 && obj == 1 && elems ? elems : 1);
    }
}
/* Constant initializer: count, then (scalar type 1 float / 2 int / 3 uint / 4 bool, value) pairs. */
static int fx_const(fx_reader *r, uint32_t off, uint32_t k, int want_float, uint32_t *out)
{
    uint32_t n = fx_u(r, off);
    if (r->bad || k >= n || n > 16) return 0;
    uint32_t type = fx_u(r, off + 4 + 8 * k), v = fx_u(r, off + 8 + 8 * k);
    if (r->bad) return 0;
    if (want_float && type != 1) {
        float f = type == 3 ? (float)v : (float)(int32_t)v;
        memcpy(out, &f, 4);
    } else if (!want_float && type == 1) {
        float f;
        memcpy(&f, &v, 4);
        *out = (uint32_t)(int32_t)f;
    } else {
        *out = v;
    }
    return 1;
}
/* Sampler block assignments use the Effects11 LVALUE ids 45..55 (Filter .. Texture).
 * Unassigned fields keep the Direct3D 10 default sampler. */
static void fx_sampler(fx_reader *r, uint32_t count, uint32_t desc[13])
{
    static const float k_max = 3.402823466e+38f, k_min = -3.402823466e+38f;
    memset(desc, 0, 13 * 4);
    desc[0] = 0x15;                               /* MIN_MAG_MIP_LINEAR */
    desc[1] = desc[2] = desc[3] = D3D10_TEXTURE_ADDRESS_CLAMP;
    desc[5] = 16;
    desc[6] = D3D10_COMPARISON_NEVER;
    memcpy(&desc[11], &k_min, 4);
    memcpy(&desc[12], &k_max, 4);
    for (uint32_t i = 0; i < count && !r->bad; ++i) {
        uint32_t state = fx_next(r), index = fx_next(r), atype = fx_next(r), value = fx_next(r);
        (void)index;
        if (atype != 1) continue;                 /* only constants occur in the game files */
        switch (state) {
        case 45: fx_const(r, value, 0, 0, &desc[0]); break;
        case 46: fx_const(r, value, 0, 0, &desc[1]); break;
        case 47: fx_const(r, value, 0, 0, &desc[2]); break;
        case 48: fx_const(r, value, 0, 0, &desc[3]); break;
        case 49: fx_const(r, value, 0, 1, &desc[4]); break;
        case 50: fx_const(r, value, 0, 0, &desc[5]); break;
        case 51: fx_const(r, value, 0, 0, &desc[6]); break;
        case 52: for (uint32_t k = 0; k < 4; ++k) fx_const(r, value, k, 1, &desc[7 + k]); break;
        case 53: fx_const(r, value, 0, 1, &desc[11]); break;
        case 54: fx_const(r, value, 0, 1, &desc[12]); break;
        default: break;
        }
    }
}

static int fx10_layout(const uint8_t *fx, uint32_t n, fx_layout *L)
{
    memset(L, 0, sizeof *L);
    if (n < 76) return 0;
    uint32_t h[19];
    for (int i = 0; i < 19; ++i) h[i] = rd32(fx + 4 * i);
    if ((h[0] != 0xFEFF1001u && h[0] != 0xFEFF1011u) || h[4] || h[5] || h[6]) return 0; /* fx_4_0/4_1, no pool */
    if (h[8] > n - 76) return 0;
    fx_reader r = { fx + 76, fx + 76 + h[8], h[8], n - 76 - h[8], 0, 0 };
    const uint32_t ubase = 76;
    for (uint32_t c = 0; c < h[1] && !r.bad; ++c) {
        fx_skip(&r, 1);                           /* name */
        uint32_t cb_size = fx_next(&r);
        fx_skip(&r, 1);                           /* flags */
        uint32_t vars = fx_next(&r);
        fx_skip(&r, 1);                           /* explicit bind point */
        fx_annotations(&r);
        for (uint32_t k = 0; k < vars && !r.bad; ++k) {
            uint32_t name = fx_next(&r), type = fx_next(&r);
            fx_skip(&r, 1);                       /* semantic */
            uint32_t offset = fx_next(&r), def = fx_next(&r);
            fx_skip(&r, 1);                       /* flags */
            /* A default that does not fit is skipped; it must not fail the whole effect. */
            if (def && L->numerics < CRYO_VAR_MAX && name < r.ulen && (uint64_t)type + 24 <= r.ulen) {
                uint32_t span = fx_u(&r, type + 12), packed = fx_u(&r, type + 20);
                if ((uint64_t)def + packed <= r.ulen && offset <= cb_size && span <= cb_size - offset)
                    L->numeric[L->numerics++] = (fx_numeric_ref){ name, type, offset, def, span, cb_size };
            }
            fx_annotations(&r);
        }
    }
    for (uint32_t o = 0; o < h[3] && !r.bad; ++o) {
        uint32_t name = fx_next(&r), type = fx_next(&r), vt, elems, obj;
        fx_skip(&r, 2);                           /* semantic, explicit bind point */
        fx_type(&r, type, &vt, &elems, &obj);
        for (uint32_t k = 0; k < (elems ? elems : 1) && !r.bad; ++k) {
            if (obj == 1 || (obj >= 5 && obj <= 7)) fx_skip(&r, 1);
            else if (obj == 8) fx_skip(&r, 2);
            else if (obj == 2 || obj == 3 || obj == 4 || obj == 21) {
                uint32_t count = fx_next(&r);
                if (count > 64) { r.bad = 1; break; }
                if (obj == 21 && k == 0 && L->samplers < sizeof L->sampler / sizeof L->sampler[0]) {
                    fx_sampler_ref *sr = &L->sampler[L->samplers++];
                    sr->name = ubase + name;
                    fx_sampler(&r, count, sr->desc);
                } else {
                    fx_skip(&r, 4 * count);
                }
            }
        }
        fx_annotations(&r);
    }
    for (uint32_t t = 0; t < h[7] && !r.bad; ++t) {
        uint32_t name = fx_next(&r), passes = fx_next(&r);
        fx_annotations(&r);
        if (L->techs >= CRYO_TECH_MAX || L->passes + passes > CRYO_PASS_MAX) return 0;
        L->tech_name[L->techs] = ubase + name;
        L->tech_first[L->techs] = L->passes;
        L->tech_count[L->techs] = passes;
        ++L->techs;
        for (uint32_t p = 0; p < passes && !r.bad; ++p) {
            fx_pass_ref *pr = &L->pass[L->passes++];
            pr->name = ubase + fx_next(&r);
            uint32_t assigns = fx_next(&r);
            fx_annotations(&r);
            if (assigns > 256) return 0;
            for (uint32_t a = 0; a < assigns && !r.bad; ++a) {
                uint32_t state = fx_next(&r), index = fx_next(&r), atype = fx_next(&r), value = fx_next(&r);
                (void)index;
                int st = state == 6 ? CRYO_VS : state == 7 ? CRYO_PS : state == 8 ? CRYO_GS : -1;
                if (st < 0 || atype != 7) continue;  /* 7: inline shader {shader offset, SO decl}; offset 0 is NULL */
                uint32_t so = fx_u(&r, value);
                if (!so) continue;
                uint32_t len = fx_u(&r, so);
                if (r.bad || len < 32 || (uint64_t)so + 4 + len > r.ulen) return 0;
                pr->sh[st].off = ubase + so + 4;
                pr->sh[st].size = len;
            }
        }
    }
    return !r.bad && L->techs;
}

static uint32_t guest_copy(const uint8_t *src, uint32_t n)
{
    uint32_t va = n ? void_galloc(n) : 0;
    if (va) memcpy(GPTR(va), src, n);
    return va;
}
static const char *chunk_str(const uint8_t *fx, uint32_t n, uint32_t off)
{
    if (off >= n || !memchr(fx + off, 0, n - off)) return "";
    return (const char *)fx + off;
}

/* FX10 initializers are tightly packed, in row-major source order even for
 * column-major matrices. The type supplies array strides and struct offsets.
 * A NULL destination validates the complete layout before any bytes are written. */
static int fx_default_pack(const uint8_t *u, uint32_t ulen, uint32_t type,
                           const uint8_t *src, uint32_t packed, uint8_t *dst, uint32_t span, unsigned depth)
{
    if (depth >= 32 || (uint64_t)type + 28 > ulen) return 0;
    const uint8_t *t = u + type;
    uint32_t kind = rd32(t + 4), elems = rd32(t + 8), size = rd32(t + 12);
    uint32_t stride = rd32(t + 16), count = elems ? elems : 1;
    if (!packed || packed != rd32(t + 20) || packed % count || size > span) return 0;
    if (elems && (!stride || (stride & 15u))) return 0;
    uint32_t step = packed / count, info = rd32(t + 24);
    if (kind == 3 && (uint64_t)type + 28 + 16ull * info > ulen) return 0;
    if (kind != 1 && kind != 3) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t base = (uint64_t)i * stride;
        if (base >= size) return 0;
        uint32_t room = size - (uint32_t)base;
        if (elems && room > stride) room = stride;
        uint8_t *out = dst ? dst + (uint32_t)base : NULL;
        const uint8_t *in = src + i * step;
        if (kind == 3) {
            uint32_t used = 0;
            for (uint32_t m = 0; m < info; ++m) {
                const uint8_t *member = t + 28 + 16 * m;
                uint32_t off = rd32(member + 8), mt = rd32(member + 12);
                if ((uint64_t)mt + 24 > ulen || off > room) return 0;
                uint32_t bytes = rd32(u + mt + 20);
                if (bytes > step - used || !fx_default_pack(u, ulen, mt, in + used, bytes,
                        out ? out + off : NULL, room - off, depth + 1)) return 0;
                used += bytes;
            }
            if (used != step) return 0;
        } else {
            uint32_t cls = info & 7u, rows = (info >> 8) & 7u, cols = (info >> 11) & 7u;
            if (cls < 1 || cls > 3 || !rows || rows > 4 || !cols || cols > 4 ||
                    (cls != 3 && rows != 1) || step != rows * cols * 4u) return 0;
            for (uint32_t row = 0; row < rows; ++row)
                for (uint32_t col = 0; col < cols; ++col) {
                    uint32_t at = cls == 3 && (info & 0x4000u) ? col * 16u + row * 4u : row * 16u + col * 4u;
                    if (at > room || 4u > room - at) return 0;
                    if (out) memcpy(out + at, in + (row * cols + col) * 4u, 4);
                }
        }
    }
    return 1;
}

/* RDEF initializes shader fallbacks first. Effect defaults then win for every
 * reflected stage binding, without changing variables that have no FX10 default. */
static void fx_defaults(cryo_effect *e, const uint8_t *bytes, uint32_t size, const fx_layout *L)
{
    if (!L->numerics) return;
    uint32_t n = 0;
    const uint8_t *fx = dxbc_fourcc(bytes, size, 0x30315846u /* FX10 */, &n);
    if (!fx || n < 76) return;
    const uint8_t *u = fx + 76;
    uint32_t ulen = rd32(fx + 32);
    if (ulen > n - 76) return;
    for (uint32_t k = 0; k < L->numerics; ++k) {
        const fx_numeric_ref *nr = &L->numeric[k];
        const char *name = chunk_str(fx, n, 76 + nr->name);
        uint32_t packed = rd32(u + nr->type + 20);
        if (!fx_default_pack(u, ulen, nr->type, u + nr->def, packed, NULL, nr->size, 0)) continue;
        for (uint32_t i = 0; i < e->var_count; ++i) {
            cryo_var *v = e->vars[i];
            if (!v || v->kind != CRYO_NUM || strcmp(v->name, name) || v->offset != nr->offset ||
                    v->size < nr->size || v->stage >= 2 || v->bind >= CRYO_CB_SLOTS) continue;
            uint32_t cap = e->cb_size[v->stage][v->bind];
            uint8_t *dst = e->cb_bytes[v->stage][v->bind];
            if (!dst || nr->offset > cap || nr->size > cap - nr->offset || nr->offset > nr->cb_size ||
                    nr->size > nr->cb_size - nr->offset) continue;
            fx_default_pack(u, ulen, nr->type, u + nr->def, packed, dst + nr->offset, nr->size, 0);
            mark_cb(e, v->stage, v->bind);
        }
    }
}

/* An effect without a readable FX10 chunk: one technique, one pass, the first
 * vertex DXBC with POSITION and the pixel DXBC after it. */
static int effect_legacy(cryo_effect *e, const uint8_t *bytes, uint32_t size)
{
    uint32_t off = 0, len = 0;
    if (!locate_signature(bytes, size, &off, &len)) return 0;
    cryo_pass *p = &e->pass[0];
    p->code[CRYO_VS] = guest_copy(bytes + off, len);
    if (!p->code[CRYO_VS]) return 0;
    p->size[CRYO_VS] = len;
    e->tech_count = e->pass_count = 1;
    e->tech[0].count = 1;
    for (uint32_t i = off + len; i + 32 <= size; ++i) {
        uint32_t n = 0;
        if (!dxbc_is_container(bytes, size, i, &n)) continue;
        int stage = dxbc_stage(bytes + i, n);
        if (stage == 1) break;
        if (stage != 0) continue;
        p->code[CRYO_PS] = guest_copy(bytes + i, n);
        if (p->code[CRYO_PS]) p->size[CRYO_PS] = n;
        break;
    }
    p->name = guest_cstr("P0");
    e->tech[0].name = guest_cstr("Default");
    return 1;
}

/* Fills techniques and passes from the FX10 chunk; sampler names come back as pointers into it. */
static int effect_from_fx10(cryo_effect *e, const uint8_t *bytes, uint32_t size, fx_layout *L, const char **samp_name)
{
    uint32_t n = 0;
    const uint8_t *fx = dxbc_fourcc(bytes, size, 0x30315846u /* FX10 */, &n);
    if (!fx || !fx10_layout(fx, n, L)) return 0;
    e->tech_count = L->techs;
    e->pass_count = L->passes;
    for (uint32_t t = 0; t < L->techs; ++t) {
        e->tech[t].name = guest_cstr(chunk_str(fx, n, L->tech_name[t]));
        e->tech[t].first = L->tech_first[t];
        e->tech[t].count = L->tech_count[t];
    }
    for (uint32_t i = 0; i < L->passes; ++i) {
        cryo_pass *p = &e->pass[i];
        p->name = guest_cstr(chunk_str(fx, n, L->pass[i].name));
        for (int st = 0; st < 3; ++st) {
            const fx_shader_ref *sr = &L->pass[i].sh[st];
            if (!sr->size || (uint64_t)sr->off + sr->size > n) continue;
            p->code[st] = guest_copy(fx + sr->off, sr->size);
            if (p->code[st]) p->size[st] = sr->size;
        }
    }
    for (uint32_t k = 0; k < L->samplers; ++k) samp_name[k] = chunk_str(fx, n, L->sampler[k].name);
    return 1;
}

/* Set by the d3dx10_39 shim for the duration of effect_create. The lifted path leaves them NULL. */
static const char *d3dx10_effect_name;
static const char *d3dx10_effect_kind;

static void effect_count_log(const char *fallback, uint32_t hr)
{
    static unsigned seq;
    const char *name = (d3dx10_effect_name && d3dx10_effect_name[0]) ? d3dx10_effect_name : fallback;
    if (d3dx10_effect_kind)
        void_log("[d3dx10shim] effect #%u %s hr=%08X (%s)", ++seq, name && name[0] ? name : "?", hr, d3dx10_effect_kind);
    else
        void_log("[d3dx10shim] effect #%u %s hr=%08X", ++seq, name && name[0] ? name : "?", hr);
}

static uint32_t effect_create(uint32_t data, uint32_t size, uint32_t device, uint32_t out)
{
    CRYO_LS_SCOPE(CLS_FX, size);
    CRYO_LS_SITE("render.fx", 0, 0);
    if (out) MEM32(out) = 0;
    if (!out || !data || size < 64 || !void_vm_readable(data, size)) return E_INVALIDARG_;
    const uint8_t *bytes = (const uint8_t *)GPTR(data);
    static fx_layout L;
    const char *samp_name[sizeof L.sampler / sizeof L.sampler[0]];
    cryo_effect *e = (cryo_effect *)calloc(1, sizeof *e);
    if (!e) return E_OUTOFMEMORY_;
    e->device = device;
    for (uint32_t i = 0; i < CRYO_PASS_MAX; ++i) memset(e->pass[i].slot, CRYO_NO_SLOT, sizeof e->pass[i].slot);
    int fx10 = effect_from_fx10(e, bytes, size, &L, samp_name);
    if (!fx10) {
        L.samplers = 0;
        for (uint32_t i = 0; i < e->pass_count; ++i)  /* a layout that failed halfway */
            for (int st = 0; st < 3; ++st) {
                if (e->pass[i].code[st]) void_gfree(e->pass[i].code[st]);
                e->pass[i].code[st] = 0;
                e->pass[i].size[st] = 0;
            }
        for (uint32_t i = 0; i < e->pass_count; ++i) {
            if (e->pass[i].name) void_gfree(e->pass[i].name);
            e->pass[i].name = 0;
        }
        for (uint32_t t = 0; t < e->tech_count; ++t) {
            if (e->tech[t].name) void_gfree(e->tech[t].name);
            e->tech[t].name = 0;
        }
        e->tech_count = e->pass_count = 0;
        if (!effect_legacy(e, bytes, size)) {
            R10_LOG("D3D10CreateEffectFromMemory: %u bytes, no FX10 layout and no input signature", size);
            effect_count_log("?", E_FAIL_);
            effect_destroy(&e->com);
            return E_FAIL_;
        }
    }
    /* Technique 0 first: its registers become each variable's `bind`, as before. */
    for (uint32_t i = 0; i < e->pass_count; ++i) {
        cryo_pass *p = &e->pass[i];
        p->effect = e;
        if (p->code[CRYO_VS]) parse_rdef(e, (const uint8_t *)GPTR(p->code[CRYO_VS]), p->size[CRYO_VS], 1, p);
        /* The five fluid effects use only t0 in VS and only cb0 in GS.
         * Their fused vertex shader receives both through the VS slots. */
        if (p->code[CRYO_GS]) parse_rdef(e, (const uint8_t *)GPTR(p->code[CRYO_GS]), p->size[CRYO_GS], 1, p);
        if (p->code[CRYO_PS]) parse_rdef(e, (const uint8_t *)GPTR(p->code[CRYO_PS]), p->size[CRYO_PS], 0, p);
    }
    if (fx10) fx_defaults(e, bytes, size, &L);
    for (uint32_t k = 0; k < L.samplers; ++k)
        for (uint32_t i = 0; i < e->var_count; ++i) {
            cryo_var *v = e->vars[i];
            if (!v || v->kind != CRYO_SAMP || strcmp(v->name, samp_name[k]) != 0) continue;
            memcpy(v->samp_desc, L.sampler[k].desc, sizeof v->samp_desc);
            v->has_samp_desc = 1;
        }
    for (uint32_t t = 0; t < e->tech_count; ++t) e->tech[t].effect = e;
    ensure_shaders(e, r10_dev);
    void_com_wrap(&e->com, &fx_class, 0);
    e->com.destroy = effect_destroy;
    ++r10_effect_epoch;
    for (uint32_t t = 0; t < e->tech_count; ++t) {
        void_com_wrap(&e->tech[t].com, &tech_class, 0);
        e->tech[t].com.destroy = child_keep;
    }
    for (uint32_t i = 0; i < e->pass_count; ++i) {
        void_com_wrap(&e->pass[i].com, &pass_class, 0);
        e->pass[i].com.destroy = child_keep;
    }
    MEM32(out) = e->com.guest;
    char tn[40] = "";
    if (e->tech_count) guest_name(e->tech[0].name, tn, sizeof tn);
    effect_count_log(tn, 0);
    static unsigned logged;
    if (logged++ < 12) {
        R10_LOG("D3D10CreateEffectFromMemory %u bytes, %s, %u techniques (first %s) %u passes, pass 0 vs %08X ps %08X vars %u samplers %u",
                size, fx10 ? "fx10" : "legacy", e->tech_count, tn, e->pass_count, e->pass[0].shader[CRYO_VS],
                e->pass[0].shader[CRYO_PS], e->var_count, L.samplers);
    }
    if (logged <= 4) {
        for (uint32_t i = 0; i < e->var_count && i < 8; ++i) {
            cryo_var *v = e->vars[i];
            if (!v) continue;
            R10_LOG("  var %s stage %u kind %u bind %u +%u size %u", v->name, v->stage, v->kind, v->bind, v->offset, v->size);
        }
    }
    return 0;
}

/* d3dx10 tries d3d10_1.dll, then d3d10.dll. The export has to answer on whichever loaded. */
WINAPI_EXPORT("d3d10_1.dll", D3D10CreateEffectFromMemory, 6)
{
    return effect_create(ARG(0), ARG(1), ARG(3), ARG(5));
}
WINAPI_EXPORT_AS("d3d10.dll", D3D10CreateEffectFromMemory_on_d3d10, "D3D10CreateEffectFromMemory", 0, 6)
{
    return effect_create(ARG(0), ARG(1), ARG(3), ARG(5));
}

static uint32_t effect_pool_create(uint32_t out)
{
    if (out) MEM32(out) = 0;
    R10_LOG("D3D10CreateEffectPoolFromMemory is not implemented");
    return E_FAIL_;
}
WINAPI_EXPORT("d3d10_1.dll", D3D10CreateEffectPoolFromMemory, 5)
{
    return effect_pool_create(ARG(4));
}
WINAPI_EXPORT_AS("d3d10.dll", D3D10CreateEffectPoolFromMemory_on_d3d10, "D3D10CreateEffectPoolFromMemory", 0, 5)
{
    return effect_pool_create(ARG(4));
}

static uint32_t blob_create(uint32_t nbytes, uint32_t out)
{
    if (!out) return E_INVALIDARG_;
    MEM32(out) = 0;
    uint8_t *zero = nbytes ? (uint8_t *)calloc(1, nbytes) : NULL;
    uint32_t blob = 0;
    uint32_t hr = r10_blob_create(zero, nbytes, &blob);
    free(zero);
    if (!hr) MEM32(out) = blob;
    return hr;
}
/* cryostasis.exe delay-imports these two by name (DLL ordinals 24 and 26). */
static void d3dx10_outs(uint32_t pp_errors, uint32_t p_hresult, uint32_t hr)
{
    if (pp_errors && void_vm_writable(pp_errors, 4)) MEM32(pp_errors) = 0;
    if (p_hresult && void_vm_writable(p_hresult, 4)) MEM32(p_hresult) = hr;
}

static void d3dx10_fail(const char *why, const char *name, uint32_t hr)
{
    void_log("[d3dx10shim] E_FAIL %s hr=%08X: %s", why, hr, name && name[0] ? name : "?");
}

/* NULL pInclude: d3dx10 builds a file include (sub_1C01B17A / Open sub_1C01C8F3) whose directory is
 * the source path with the leaf cut off, then joins "%s%s". compile_memory only calls a guest
 * ID3D10Include, so the same join is done here and the text is expanded before compile. */
static int d3dx10_join_include(const char *parent, const char *file, char *out, size_t cap)
{
    const char *base = parent ? parent : "";
    const char *slash = base;
    for (const char *s = base; *s; ++s)
        if (*s == '\\' || *s == '/') slash = s + 1;
    size_t dir = (size_t)(slash - base);
    int abs = file[0] == '\\' || file[0] == '/' || (file[0] && file[1] == ':');
    if (abs) dir = 0;
    size_t fl = strlen(file);
    if (dir + fl + 1 > cap) return -1;
    memcpy(out, base, dir);
    memcpy(out + dir, file, fl + 1);
    return 0;
}

static int d3dx10_expand_includes(const char *text, size_t len, const char *parent, char **out, size_t *out_n, int depth)
{
    char *buf = (char *)malloc(len + 1);
    size_t cap = len + 1, n = 0;
    int any = 0;
    if (!buf) return -1;
    size_t at = 0;
    while (at < len) {
        size_t end = at;
        while (end < len && text[end] != '\n') ++end;
        size_t next = end < len ? end + 1 : end;
        const char *p = text + at, *stop = text + end;
        while (p < stop && (*p == ' ' || *p == '\t')) ++p;
        int handled = 0;
        if (depth < 16 && p < stop && *p == '#') {
            ++p;
            while (p < stop && (*p == ' ' || *p == '\t')) ++p;
            if (stop - p > 7 && !memcmp(p, "include", 7)) {
                p += 7;
                while (p < stop && (*p == ' ' || *p == '\t')) ++p;
                char open = p < stop ? *p : 0, close = open == '<' ? '>' : '"';
                const char *name = p + 1, *name_end = name;
                while (name_end < stop && *name_end != close) ++name_end;
                if ((open == '"' || open == '<') && name_end < stop && name_end > name && name_end - name < 260) {
                    char file[260], path[1024];
                    memcpy(file, name, (size_t)(name_end - name));
                    file[name_end - name] = 0;
                    void *inc = NULL;
                    uint32_t inc_n = 0;
                    if (!d3dx10_join_include(parent, file, path, sizeof path) && !void_slurp_win_file(path, &inc, &inc_n)) {
                        char *nested = NULL;
                        size_t nn = 0;
                        int er = d3dx10_expand_includes((const char *)inc, inc_n, path, &nested, &nn, depth + 1);
                        free(inc);
                        if (er) { free(buf); free(nested); return -1; }
                        size_t add = nn + 2;
                        if (n + add + (len - next) + 1 > cap) {
                            size_t nc = cap ? cap : 4096;
                            while (n + add + (len - next) + 1 > nc) nc *= 2;
                            char *nb = (char *)realloc(buf, nc);
                            if (!nb) { free(buf); free(nested); return -1; }
                            buf = nb;
                            cap = nc;
                        }
                        buf[n++] = '\n';
                        memcpy(buf + n, nested, nn);
                        n += nn;
                        buf[n++] = '\n';
                        free(nested);
                        handled = 1;
                        any = 1;
                    }
                }
            }
        }
        if (!handled) {
            size_t chunk = next - at;
            if (n + chunk + 1 > cap) {
                size_t nc = cap * 2;
                while (n + chunk + 1 > nc) nc *= 2;
                char *nb = (char *)realloc(buf, nc);
                if (!nb) { free(buf); return -1; }
                buf = nb;
                cap = nc;
            }
            memcpy(buf + n, text + at, chunk);
            n += chunk;
        }
        at = next;
    }
    buf[n] = 0;
    if (!any) { free(buf); *out = NULL; *out_n = 0; return 0; }
    *out = buf;
    *out_n = n;
    return 0;
}

static int d3dx10_is_binary(uint32_t data, uint32_t size)
{
    if (!data || size < 8 || !void_vm_readable(data, size)) return 0;
    const uint8_t *b = (const uint8_t *)GPTR(data);
    return b[0] == 'D' && b[1] == 'X' && b[2] == 'B' && b[3] == 'C';
}

static uint32_t d3dx10_fx40(void)
{
    static uint32_t va;
    if (!va) va = void_gstrdup("fx_4_0");
    return va;
}

static void d3dx10_note_pool(uint32_t pool, const char *name)
{
    static int logged;
    if (!pool || logged) return;
    logged = 1;
    void_log("[d3dx10shim] pool non-NULL (ignored): %s", name && name[0] ? name : "?");
}

/* Lifted CreateEffect releases the compile blob from the processor destructor (sub_1C01A109,
 * Release on object+0x34) after GetBufferPointer/Size have been copied into the effect.
 * effect_create copies the bytes, so the blob is released here the same way. *ppErrors keeps
 * the compile error blob (caller-owned); success leaves it NULL. */
static uint32_t d3dx10_from_memory(uint32_t data, uint32_t size, const char *name,
                                   uint32_t defines, uint32_t include, uint32_t profile,
                                   uint32_t hlsl_flags, uint32_t pump, uint32_t device,
                                   uint32_t pp_effect, uint32_t pp_errors, uint32_t p_hresult)
{
    if (pp_effect && void_vm_writable(pp_effect, 4)) MEM32(pp_effect) = 0;
    if (pump) {
        d3dx10_fail("pump", name, E_FAIL_);
        d3dx10_outs(pp_errors, p_hresult, E_FAIL_);
        return E_FAIL_;
    }
    uint32_t src = data, src_n = size, owned = 0;
    const char *kind = "dxbc";
    if (!d3dx10_is_binary(data, size)) {
        kind = "text";
        if (!include && data && size && void_vm_readable(data, size)) {
            char *exp = NULL;
            size_t exp_n = 0;
            if (!d3dx10_expand_includes((const char *)GPTR(data), size, name, &exp, &exp_n, 0) && exp) {
                owned = void_galloc((uint32_t)exp_n ? (uint32_t)exp_n : 1);
                if (!owned) {
                    free(exp);
                    d3dx10_fail("file", name, E_OUTOFMEMORY_);
                    d3dx10_outs(pp_errors, p_hresult, E_OUTOFMEMORY_);
                    return E_OUTOFMEMORY_;
                }
                memcpy(GPTR(owned), exp, exp_n);
                free(exp);
                src = owned;
                src_n = (uint32_t)exp_n;
            }
        }
        uint32_t blob = 0, errs = 0;
        uint32_t prof = profile ? profile : d3dx10_fx40();
        uint32_t slot_b = void_galloc(4), slot_e = pp_errors ? pp_errors : void_galloc(4);
        if (!slot_b || !slot_e || !prof) {
            if (slot_b) void_gfree(slot_b);
            if (slot_e && slot_e != pp_errors) void_gfree(slot_e);
            if (owned) void_gfree(owned);
            d3dx10_fail("compile", name, E_OUTOFMEMORY_);
            d3dx10_outs(pp_errors, p_hresult, E_OUTOFMEMORY_);
            return E_OUTOFMEMORY_;
        }
        MEM32(slot_b) = 0;
        if (slot_e != pp_errors) MEM32(slot_e) = 0;
        /* entry NULL (lifted passes "" at 0x1C004020), flags1 = HLSLFlags, flags2 dropped. */
        uint32_t chr = r10_d3d_compile_memory(src, src_n, defines, include, 0, prof, hlsl_flags, slot_b, slot_e);
        blob = MEM32(slot_b);
        errs = MEM32(slot_e);
        void_gfree(slot_b);
        if (slot_e != pp_errors) void_gfree(slot_e);
        if (owned) void_gfree(owned);
        if (chr || !blob) {
            if (pp_errors && void_vm_writable(pp_errors, 4)) MEM32(pp_errors) = errs;
            if (!errs && pp_errors && void_vm_writable(pp_errors, 4)) MEM32(pp_errors) = 0;
            d3dx10_fail("compile", name, chr ? chr : E_FAIL_);
            if (p_hresult && void_vm_writable(p_hresult, 4)) MEM32(p_hresult) = chr ? chr : E_FAIL_;
            return chr ? chr : E_FAIL_;
        }
        uint32_t bdata = 0, bsize = 0;
        void_com_object *bobj = (void_com_object *)void_com_host(blob);
        int got = r10_blob_bytes(blob, &bdata, &bsize);
        d3dx10_effect_name = name;
        d3dx10_effect_kind = kind;
        uint32_t hr = (!got && bdata && bsize) ? effect_create(bdata, bsize, device, pp_effect) : E_FAIL_;
        d3dx10_effect_name = NULL;
        d3dx10_effect_kind = NULL;
        if (bobj) void_com_release(bobj);
        if (pp_errors && void_vm_writable(pp_errors, 4)) MEM32(pp_errors) = 0;
        if (p_hresult && void_vm_writable(p_hresult, 4)) MEM32(p_hresult) = hr;
        return hr;
    }
    d3dx10_effect_name = name;
    d3dx10_effect_kind = kind;
    uint32_t hr = effect_create(src, src_n, device, pp_effect);
    d3dx10_effect_name = NULL;
    d3dx10_effect_kind = NULL;
    d3dx10_outs(pp_errors, p_hresult, hr);
    return hr;
}

WINAPI_EXPORT_AS("d3dx10_39.dll", D3DX10CreateEffectFromMemory, "D3DX10CreateEffectFromMemory", 26, 14)
{
    char *name = ARG(2) ? void_astr_utf8(ARG(2)) : NULL;
    d3dx10_note_pool(ARG(9), name);
    uint32_t hr = d3dx10_from_memory(ARG(0), ARG(1), name, ARG(3), ARG(4), ARG(5), ARG(6),
                                     ARG(10), ARG(8), ARG(11), ARG(12), ARG(13));
    free(name);
    return hr;
}

WINAPI_EXPORT_AS("d3dx10_39.dll", D3DX10CreateEffectFromFileA, "D3DX10CreateEffectFromFileA", 24, 12)
{
    char *path = ARG(0) ? void_astr_utf8(ARG(0)) : NULL;
    void *bytes = NULL;
    uint32_t n = 0;
    uint32_t hr = E_FAIL_;
    d3dx10_note_pool(ARG(7), path);
    if (!path || void_slurp_win_file(path, &bytes, &n)) {
        d3dx10_fail("file", path, E_FAIL_);
        if (ARG(9) && void_vm_writable(ARG(9), 4)) MEM32(ARG(9)) = 0;
        d3dx10_outs(ARG(10), ARG(11), E_FAIL_);
    } else {
        uint32_t va = void_galloc(n ? n : 1);
        if (!va) {
            d3dx10_fail("file", path, E_OUTOFMEMORY_);
            if (ARG(9) && void_vm_writable(ARG(9), 4)) MEM32(ARG(9)) = 0;
            d3dx10_outs(ARG(10), ARG(11), E_OUTOFMEMORY_);
            hr = E_OUTOFMEMORY_;
        } else {
            if (n) memcpy(GPTR(va), bytes, n);
            hr = d3dx10_from_memory(va, n, path, ARG(1), ARG(2), ARG(3), ARG(4),
                                    ARG(8), ARG(6), ARG(9), ARG(10), ARG(11));
            void_gfree(va);
        }
    }
    free(bytes);
    free(path);
    return hr;
}

WINAPI_EXPORT("d3d10_1.dll", D3D10CreateBlob, 2) { return blob_create(ARG(0), ARG(1)); }
WINAPI_EXPORT_AS("d3d10.dll", D3D10CreateBlob_on_d3d10, "D3D10CreateBlob", 0, 2) { return blob_create(ARG(0), ARG(1)); }
