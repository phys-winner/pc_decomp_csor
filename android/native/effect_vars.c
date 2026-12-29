/* Native parameter binders of the renderer: sub_00406FA0 (4808F0, all variables of an effect for a mesh) and
 * sub_004093B8 (477430, those that changed since the previous mesh of the same effect).
 * The engine walks the effect's list of EffectVar_DX10 objects (one heap block each) and stores each value through a
 * virtual setter that makes two COM calls (AsVector, SetFloatVector): four or five dependent cache misses per value.
 * Here the list is resolved once to host handles and the setters of r10_effect.c are called directly.
 *
 * Same order of the values, same bytes, same guest calls for what is computed elsewhere (bones, lights, texture loads,
 * random). The frame of the original is kept: matrices that it builds on its stack are built at the same addresses.
 * Not reproduced: other dead stack slots, the engine's fld/fstp quieting of signalling NaNs, ecx, edx and flags at return.
 * An effect that is not loaded, an unknown variable type or a table index outside its table goes to the lifted body. */
#include "native_rt.h"
#include <arm_neon.h>
#include <string.h>

extern void sub_00406FA0__lifted(void);
extern void sub_004093B8__lifted(void);
extern void sub_00401528(void);     /* 4x4 product, cdecl (a, b, out) */
extern void sub_00402C66(void);     /* light position in object space: ecx, (out, light) */
extern void sub_004051D2(void);     /* glass parameters (effect) */
extern void sub_004055F1(void);     /* fade factor, st0 */
extern void sub_00405B50(void);     /* hardware shadow maps in use */
extern void sub_00406384(void);     /* light array: ecx, (0, rows) */
extern void sub_00406456(void);     /* water parameters (effect) */
extern void sub_004071A3(void);     /* lights: ecx, (0) */
extern void sub_004076B2(void);     /* 4x4 product: ecx = out, (a, b) */
extern void sub_004078DD(void);     /* random in [-x, x), st0 */
extern void sub_00407F59(void);     /* EffectVar_DX10::SetStructs */
extern void sub_0040817F(void);     /* sun position on the screen, cdecl (out) */
extern void sub_0040A59C(void);     /* bones: ecx, (model, model + 780, pose) */
extern void sub_0040A9D4(void);     /* plane in object space, cdecl (out, matrix, plane) */
extern void sub_0040B40B(void);     /* texture view, cdecl (texture, type) */
extern void sub_0040B6FE(void);     /* light on the screen, cdecl (out) */

/* android/render10/r10_effect.c */
extern uint32_t r10_effect_epoch;
void *r10_effect_var(uint32_t guest);
void r10_effect_set_typed(void *v, uint32_t value);
void r10_effect_set_vector(void *v, const void *four);
void r10_effect_set_vectors(void *v, uint32_t src, uint32_t count);
void r10_effect_set_floats(void *v, uint32_t src, uint32_t count);
void r10_effect_set_matrices(void *v, uint32_t src, uint32_t count);
int r10_effect_set_structs(void *v, uint32_t src, int32_t elements, int32_t rows);

#define EFFECT_VAR_DX10 0x0067B6C0u     /* vtable */
#define FLAGS MEM32(0x006BAFD0u)
#define WORLD 0x00B85DE8u               /* object matrix */
#define SCRATCH 0x00B887A4u             /* vectors that the light and bone routines produce */
#define SCRATCH_COUNT ((int32_t)MEM32(0x00B897A4u))
#define LIGHTS 0x006BAF08u              /* light list: +0xC records of 0x108 bytes, +0xCC current one */
#define SKINNER 0x00B862E0u

static inline float f32(uint32_t va) { return *(const float *)GPTR(va); }
static inline void put(uint32_t va, float v) { *(float *)GPTR(va) = v; }
static inline float script(uint32_t index_at) { return f32(0x087E1998u + MEM32(index_at) * 4u); }    /* script variable by its number */
static inline void push(uint32_t v) { g_esp -= 4; MEM32(g_esp) = v; }
static inline void call(void (*f)(void)) { push(RECOMP_RETADDR); f(); }

/* ---- the variables of an effect */
#define MAX_VARS 40
typedef struct { void *var; uint32_t object; uint32_t type; } binding;
typedef struct {
    uint32_t effect, epoch, list, count;
    uint8_t known, splits, ramp, n_changed;
    uint8_t changed[MAX_VARS];
    binding var[MAX_VARS];
} program;
static program programs[512];
static unsigned checks, stale;

static int build(program *p, uint32_t effect, uint32_t list, uint32_t count)
{
    p->effect = effect; p->epoch = r10_effect_epoch; p->list = list; p->count = count;
    p->known = p->splits = p->ramp = p->n_changed = 0;
    if (count > MAX_VARS) return 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t object = MEM32(list + 4 * i);
        if (!object || MEM32(object) != EFFECT_VAR_DX10) return 0;
        uint32_t type = MEM32(object + 4);
        void *var = r10_effect_var(MEM32(object + 16));
        if (type > 0x58u || !var) return 0;
        /* Preselect slots, never the values. bind_changed must still read
         * the live flags and make the calls in the effect's original order. */
        int per_mesh = type == 0x0D || (type >= 0x18 && type <= 0x24) || (type >= 0x27 && type <= 0x29);
        p->var[i] = (binding){ var, object, type };
        if (per_mesh || (type >= 0x3C && type <= 0x4F)) p->changed[p->n_changed++] = (uint8_t)i;
        if (type == 0x0B || type == 0x0C) p->splits = 1;
        if (type == 0x3D || type == 0x3E) p->ramp = 1;
    }
    p->known = 1;
    return 1;
}

/* NULL: the lifted body must run. */
static program *find(uint32_t effect)
{
    if (MEM8(effect + 172) == 0) return NULL;       /* loads itself on first use */
    uint32_t list = MEM32(effect + 156), count = MEM32(effect + 164);
    program *p = &programs[(effect * 0x9E3779B1u) >> 23];
    if (__builtin_expect(p->effect != effect || p->epoch != r10_effect_epoch || p->list != list || p->count != count, 0)) build(p, effect, list, count);
    if (!p->known) return NULL;
    /* The list is only built after a load and only dropped with the D3D effect; look at one entry now and then. */
    if (__builtin_expect((++checks & 63) == 0 && count, 0)) {
        const binding *b = &p->var[(checks >> 6) % count];
        if (MEM32(list + 4 * (uint32_t)(b - p->var)) != b->object || MEM32(b->object + 4) != b->type || r10_effect_var(MEM32(b->object + 16)) != b->var) {
            extern void void_log(const char *fmt, ...);
            if (stale++ < 8) void_log("[native] effect %08X changed its variable list in place", effect);
            if (!build(p, effect, list, count)) return NULL;
        }
    }
    if (p->splits) { float n = script(0x0877DF94u); if (!(n >= 0.0f && n < 64.0f)) return NULL; }
    if (p->ramp) { float n = f32(0x006DD588u); if (!(n >= 0.0f && n < 4.0f)) return NULL; }
    return p;
}

/* What the iterator (44EDE0, 44EE20) leaves in the effect object. */
static inline void iterated(uint32_t effect, uint32_t count)
{
    if (MEM32(effect + 60)) MEM32(effect + 56) = 1;
    MEM32(effect + 52) = (int32_t)count > 0 ? count : 0;
}

/* ---- setters */
static inline void vec(const binding *b, uint32_t va) { r10_effect_set_vector(b->var, GPTR(va)); }
static inline void vec4(const binding *b, float x, float y, float z, float w) { float v[4] = { x, y, z, w }; r10_effect_set_vector(b->var, v); }
static inline void scalar(const binding *b, float v) { uint32_t bits; memcpy(&bits, &v, 4); r10_effect_set_typed(b->var, bits); }
static inline void typed(const binding *b, uint32_t v) { r10_effect_set_typed(b->var, v); }

/* 5EAC80: the rows of the 3x3 part by a vector, in double like the FPU at 53 bits */
static inline void turn(float out[3], uint32_t matrix, const float v[3])
{
    const float *m = (const float *)GPTR(matrix);
    float x = (float)(((double)m[1] * v[1] + (double)m[0] * v[0]) + (double)m[2] * v[2]);
    float y = (float)(((double)m[4] * v[0] + (double)m[5] * v[1]) + (double)m[6] * v[2]);
    float z = (float)(((double)m[8] * v[0] + (double)m[9] * v[1]) + (double)m[10] * v[2]);
    out[0] = x; out[1] = y; out[2] = z;
}
static inline void turned(const binding *b, uint32_t matrix, uint32_t v, float w)
{
    float r[3];
    turn(r, matrix, (const float *)GPTR(v));
    vec4(b, r[0], r[1], r[2], w);
}

/* 46F2D0 */
static int shadow_maps(void)
{
    if (MEM32(0x006D9734u) != 1u) return 0;
    float mode = script(0x0877DFE8u);
    if (!(mode > -1e9f && mode < 1e9f)) { call(sub_00405B50); return (int)g_eax; }
    return (int32_t)mode == 1 && (int32_t)MEM32(0x006D9730u) > 2;
}

/* 476DA0: 1, or the distance fade of the drawn model */
static float fade(void)
{
    if (0.0f == script(0x0877E0D8u) || MEM32(0x01BB2084u) == 0u) return 1.0f;
    call(sub_004055F1);
    return (float)fp_pop();
}

/* 475EC0 for a loaded texture without a special source; it also stamps the texture as used in this frame. */
static uint32_t texture(uint32_t index, uint32_t type)
{
    if ((int32_t)index <= 0) return 0;
    uint32_t entry = MEM32(0x006BA24Cu) + index * 0x110u, flags = MEM32(entry + 0x108u);
    if (!(flags & 0x1000u)) {
        uint32_t slot = MEM32(entry + 0xF8u), view = MEM32(0x01BC9AE4u) + slot * 32u;
        if (slot && MEM32(view)) {
            MEM32(view + 0x18u) = MEM32(0x0877C524u);
            if (flags & 0x2000u) MEM8(view + 0x1Du) = 1;
            return MEM32(view + 4u);
        }
    }
    push(type); push(index);
    call(sub_0040B40B);
    g_esp += 8;
    return g_eax;
}
static void bind_texture(const binding *b, uint32_t index_at) { typed(b, texture(MEM32(index_at), b->type)); }

/* the view of a render target: virtual slot 5 of the object */
static uint32_t target(uint32_t object_at)
{
    uint32_t object = MEM32(object_at), fn = MEM32(MEM32(object) + 0x14u);
    recomp_func_t f = RECOMP_SITE_RESOLVE(fn);
    g_ecx = object;
    call(f);
    return g_eax;
}

static void structs(const binding *b, int32_t elements, uint32_t bytes)
{
    if (r10_effect_set_structs(b->var, SCRATCH, elements, (int32_t)(bytes >> 4))) return;
    push(bytes); push((uint32_t)elements); push(SCRATCH);
    g_ecx = b->object;
    call(sub_00407F59);
}

static void product(uint32_t out, uint32_t a, uint32_t b)
{
    push(b); push(a);
    g_ecx = out;
    call(sub_004076B2);
}
static void identity(uint32_t m)
{
    memset(GPTR(m), 0, 64);
    put(m, 1.0f); put(m + 20, 1.0f); put(m + 40, 1.0f); put(m + 60, 1.0f);
}

static inline uint32_t light(void) { return MEM32(LIGHTS + 0xCCu) * 0x108u + MEM32(LIGHTS + 0xCu); }

/* The colour of the draw: the engine scales its own arguments in place. */
static void colour(const binding *b, uint32_t args)
{
    for (uint32_t i = 0; i < 16; i += 4) put(args + i, (float)((double)f32(0x006DCB3Cu + i) * f32(0x08826AC0u + i) * f32(args + i)));
    vec(b, args);
}

/* Types that both binders set in the same way. */
static int common(const binding *b, uint32_t flags)
{
    switch (b->type) {
    case 0x3C: bind_texture(b, 0x006DD564u); return 1;
    case 0x3D: bind_texture(b, 0x006DD568u + 4u * (uint32_t)f32(0x006DD588u)); return 1;
    case 0x3E: bind_texture(b, 0x006DD578u + 4u * (uint32_t)f32(0x006DD588u)); return 1;
    case 0x3F: if (!(flags & 2) || (flags & 0x40000800u)) bind_texture(b, 0x006DC824u); return 1;
    case 0x40: if (!(flags & 2) || (flags & 0x800u)) bind_texture(b, 0x006DC828u); return 1;
    case 0x41: if (!(flags & 0x100u)) bind_texture(b, 0x006DC82Cu); return 1;
    case 0x42: if (!(flags & 0x100u)) bind_texture(b, 0x006DC830u); return 1;
    case 0x43: if (!(flags & 0x100u)) bind_texture(b, 0x006DC834u); return 1;
    case 0x44: if (!(flags & 0x100u)) bind_texture(b, 0x006DC838u); return 1;
    case 0x47: bind_texture(b, 0x006DC844u); return 1;
    case 0x48: bind_texture(b, 0x006DC874u); return 1;
    case 0x49: bind_texture(b, 0x006DC878u); return 1;
    case 0x4A: bind_texture(b, 0x006DC87Cu); return 1;
    case 0x4B: bind_texture(b, 0x006DC880u); return 1;
    case 0x4D: bind_texture(b, 0x006DC884u); return 1;
    case 0x4E: typed(b, target(0x006DC8DCu)); return 1;
    case 0x4F: bind_texture(b, 0x006DC870u); return 1;
    default: return 0;
    }
}

/* ---- 4808F0 (effect, r, g, b, a, pose, later): `later` leaves out what stays the same for all lights of a mesh */
static void bind_all(uint32_t effect, program *p, uint32_t S)
{
    const uint32_t later = MEM8(S + 0x1Cu);
    const uint32_t count = p->count;
    for (uint32_t i = 0; i < count; ++i) {
        const binding *b = &p->var[i];
        if (i + 3 < count) __builtin_prefetch(p->var[i + 3].var);
        const uint32_t type = b->type, flags = FLAGS;
        /* not for the first light only: 0D 18-24 27-29 31-33 37 38 3A 3C-58 */
        static const uint8_t always[0x59] = { [0x0D] = 1, [0x18 ... 0x24] = 1, [0x27 ... 0x29] = 1, [0x31 ... 0x33] = 1, [0x37] = 1, [0x38] = 1,
                                              [0x3A] = 1, [0x3C ... 0x58] = 1 };
        if (later && !always[type]) continue;
        switch (type) {
        case 0x00: typed(b, 0x00B85E68u); break;
        case 0x01: typed(b, 0x00B85E28u); break;
        case 0x02:
            identity(S - 0x14Cu);
            put(S - 0x14Cu, 0.5f); put(S - 0x138u, -0.5f); put(S - 0x11Cu, -0.5f); put(S - 0x118u, 0.5f);
            push(S - 0x14Cu); push(S - 0x14Cu); push(0x00B85E68u);
            call(sub_00401528);
            g_esp += 12;
            typed(b, S - 0x14Cu);
            break;
        case 0x03: typed(b, 0x00B85EE8u); break;
        case 0x04: typed(b, 0x00B85F28u); break;
        case 0x05: typed(b, shadow_maps() ? 0x00B85E28u : WORLD); break;
        case 0x06: {
            uint32_t screen = MEM32(0x006DC890u);
            identity(S - 0x14Cu);
            put(S - 0x14Cu, (float)(1.0 / ((double)MEM32(screen + 0x1Cu) * 0.5)));
            put(S - 0x138u, (float)(1.0 / (0.5 * -(double)MEM32(screen + 0x20u))));
            put(S - 0x11Cu, -1.0f); put(S - 0x118u, 1.0f);
            typed(b, S - 0x14Cu);
            break;
        }
        case 0x07:
            if (shadow_maps()) { typed(b, 0x00B860E8u); break; }
            product(S - 0x80u, WORLD, 0x00B860A8u);
            typed(b, S - 0x80u);
            break;
        case 0x08: typed(b, 0x00B860A8u); break;
        case 0x09: typed(b, 0x00B860E8u); break;
        case 0x0A:
            if (!shadow_maps()) { typed(b, 0x00B86028u); break; }
            product(S - 0x40u, 0x00B85E28u, 0x00B86028u);
            typed(b, S - 0x40u);
            break;
        case 0x0B: r10_effect_set_matrices(b->var, 0x006DD5B8u, (uint32_t)script(0x0877DF94u)); break;
        case 0x0C: {
            int32_t n = (int32_t)script(0x0877DF94u);
            uint32_t out = S - 0x1A0u;
            MEM32(out) = MEM32(0x006DD84Cu); MEM32(out + 4) = MEM32(0x006DD850u); MEM32(out + 8) = MEM32(0x006DD854u); MEM32(out + 12) = MEM32(0x006DD858u);
            for (int32_t k = 1; k < n; ++k) MEM32(out + 12 + 4 * (uint32_t)k) = MEM32(0x006DD858u + 16 * (uint32_t)k);
            r10_effect_set_floats(b->var, out, (uint32_t)n + 3);
            break;
        }
        case 0x0D: case 0x22: colour(b, S + 8); break;
        case 0x0E: case 0x10: {
            float r[3];
            turn(r, WORLD, (const float *)GPTR(0x006B5584u));
            vec4(b, r[0], r[1], r[2], fade());
            break;
        }
        case 0x0F: { float x = f32(0x006B5584u), y = f32(0x006B5588u), z = f32(0x006B558Cu); vec4(b, x, y, z, fade()); break; }
        case 0x11: typed(b, MEM32(0x00680198u)); break;
        case 0x12: {
            float r[3] = { (float)((double)f32(0x006D69E0u) - f32(0x00B85E18u)), (float)((double)f32(0x006D69E4u) - f32(0x00B85E1Cu)),
                           (float)((double)f32(0x006D69E8u) - f32(0x00B85E20u)) };
            turn(r, WORLD, r);
            vec4(b, r[0], r[1], r[2], (float)((double)f32(0x006DC894u) * 512.0));
            break;
        }
        case 0x13: vec4(b, f32(0x006DC9A4u), f32(0x006DC9A8u), f32(0x006DC9ACu), 0.0f); break;
        case 0x14:
            if (0.0f == script(0x0877E0D8u)) vec4(b, 65535.0f, 1.0f, 0.0f, 0.0f);
            else vec4(b, script(0x0877DF6Cu), (float)((double)script(0x0877DF70u) - script(0x0877DF6Cu)), 0.0f, 0.0f);
            break;
        case 0x15:
            if (!(flags & 0x42)) break;
            push(0);
            g_ecx = SKINNER;
            call(sub_004071A3);
            structs(b, SCRATCH_COUNT / 2, 0x20);
            break;
        case 0x16:
            push(MEM32(0x006D9730u) != 2u ? 4 : 2); push(0);
            g_ecx = SKINNER;
            call(sub_00406384);
            structs(b, SCRATCH_COUNT / 3, 0x30);
            break;
        case 0x17: {
            uint32_t model = MEM32(0x01BB2084u);
            if (!model) break;
            push(MEM32(S + 0x18u)); push(model + 0x30Cu); push(model);
            g_ecx = SKINNER;
            call(sub_0040A59C);
            r10_effect_set_vectors(b->var, SCRATCH, MEM32(0x00B897A4u));
            break;
        }
        case 0x18: vec(b, 0x08826AD0u); break;
        case 0x19: {
            const float *m = (const float *)GPTR(WORLD);
            int plain = 1;
            for (int k = 0; plain && k < 16; ++k) plain = m[k] == (k % 5 ? 0.0f : 1.0f);
            if (plain) { vec(b, 0x006D6A3Cu); break; }
            push(0x006D6A3Cu); push(WORLD); push(S - 0x10Cu);
            call(sub_0040A9D4);
            g_esp += 12;
            vec(b, S - 0x10Cu);
            break;
        }
        case 0x1A: vec(b, 0x08826AA0u); break;
        case 0x1B: vec(b, 0x08826A74u); break;
        case 0x1C: vec(b, 0x08826AB0u); break;
        case 0x1D: turned(b, WORLD, 0x08826A94u, 0.0f); break;
        case 0x1E: turned(b, WORLD, 0x08826A88u, f32(0x08826A84u)); break;
        case 0x1F: vec4(b, f32(0x08826B00u), f32(0x08826B04u), f32(0x08826AB8u), f32(0x08826ABCu)); break;
        case 0x20: vec(b, 0x08826B08u); break;
        case 0x21: vec4(b, f32(0x08826B20u), f32(0x08826B24u), 0.0f, 0.0f); break;
        case 0x23: vec4(b, f32(0x08826AFCu), f32(0x08826AECu), f32(0x08826AF8u), f32(0x08826AF4u)); break;
        case 0x24: vec4(b, f32(0x08826AF0u), 0.0f, 0.0f, 0.0f); break;
        case 0x25: if (0.0f == script(0x0877E0D8u)) vec4(b, 0.0f, 0.0f, 0.0f, 0.0f); else vec(b, 0x006B55A8u); break;
        case 0x26: scalar(b, (float)((double)f32(0x08826AE8u) * f32(0x08826AE4u))); break;
        case 0x27: vec(b, 0x088269A8u); break;
        case 0x28: r10_effect_set_vectors(b->var, 0x088269C8u, 2); break;
        case 0x29: vec(b, 0x088269E8u); break;
        case 0x2A: { uint32_t screen = MEM32(0x006DC890u); vec4(b, 0.0f, 0.0f, (float)(double)MEM32(screen + 0x1Cu), (float)(double)MEM32(screen + 0x20u)); break; }
        case 0x2B:
            push(MEM32(LIGHTS + 0xCCu)); push(S - 0xFCu);
            g_ecx = LIGHTS;
            call(sub_00402C66);
            vec4(b, f32(S - 0xFCu), f32(S - 0xF8u), f32(S - 0xF4u), (float)((double)f32(light() + 0x54u) + 64.0));
            break;
        case 0x2C: if (flags & 2) turned(b, shadow_maps() ? 0x00B85E28u : WORLD, light() + 0x30u, 0.0f); break;
        case 0x2D: push(effect); call(sub_00406456); g_esp += 4; break;
        case 0x2E: push(effect); call(sub_004051D2); g_esp += 4; break;
        case 0x2F: {
            float x = 0.0f;
            if (flags & 2) x = (float)((double)f32(light() + 0x58u) * script(0x0877DF80u) * 4.0);
            vec4(b, x, script(0x0877DF24u), script(0x0877DF28u), flags & 0x4000u ? script(0x0877DF18u) : flags & 0x8000u ? script(0x0877DF1Cu) : f32(0x08826B70u));
            break;
        }
        case 0x30:
            if (flags & 0x8000u) {
                push(S - 0xE4u);
                call(sub_0040B6FE);
                g_esp += 4;
                uint32_t v = g_eax;
                vec4(b, f32(v), f32(v + 4), f32(v + 8), 0.0f);
            } else {
                push(S - 0x1B0u);
                call(sub_0040817F);
                g_esp += 4;
                vec4(b, f32(S - 0x1B0u), f32(S - 0x1ACu), 0.0f, 0.0f);
            }
            break;
        case 0x31: if (MEM8(0x006DCB0Cu)) scalar(b, MEM8(0x006DCB0Du) ? 1.0f : 0.0f); break;
        case 0x32:
            if (MEM8(0x006DCB0Cu)) vec4(b, f32(0x006DCB14u), f32(0x006DCB18u), f32(0x006DCB1Cu), f32(0x006DCB10u));
            else vec4(b, 0.0f, 0.0f, 0.0f, 0.0f);
            break;
        case 0x33:
            if (MEM8(0x006DCB0Cu)) vec4(b, f32(0x006DCB24u), f32(0x006DCB28u), f32(0x006DCB2Cu), f32(0x006DCB20u));
            else vec4(b, 0.0f, 0.0f, 0.0f, 0.0f);
            break;
        case 0x34: {
            float r[3];
            for (int k = 0; k < 3; ++k) {
                push(MEM32(0x0067D04Cu));
                call(sub_004078DD);
                g_esp += 4;
                r[k] = (float)(fp_pop() / *(const double *)GPTR(0x00680188u));
            }
            vec4(b, r[0], r[1], r[2], script(0x0877DF34u));
            break;
        }
        case 0x35: vec(b, 0x08826B50u); break;
        case 0x36: vec4(b, f32(0x08826B60u), 0.0f, 0.0f, 0.0f); break;
        case 0x37: typed(b, MEM32(0x08826B38u)); break;
        case 0x38: vec(b, 0x08826B3Cu); break;
        case 0x39: typed(b, MEM32(0x006DD588u)); break;
        case 0x3A: typed(b, MEM32(0x08826B4Cu)); break;
        case 0x3B: break;
        case 0x45: if (!(flags & 0x100u) && (shadow_maps() == 1 || (flags & 2))) bind_texture(b, 0x006DC83Cu); break;
        case 0x46: if (!(flags & 0x100u) && (shadow_maps() == 1 || (flags & 2))) bind_texture(b, 0x006DC840u); break;
        case 0x4C: if (flags & 0xC2u) bind_texture(b, 0x006DCB00u); break;
        case 0x50: typed(b, target(0x006DC914u)); break;
        case 0x51: typed(b, target(0x006DC8F8u)); break;
        case 0x52: typed(b, target(0x006DC8C8u)); break;
        case 0x53: typed(b, target(0x006DC8CCu)); break;
        case 0x54: if (shadow_maps() == 1) typed(b, target(0x006DC938u)); break;
        case 0x55: typed(b, target(flags & 0x400u ? 0x006DC8ECu : 0x006DC8E4u)); break;
        case 0x56: if (shadow_maps() == 1) typed(b, target(0x006DC92Cu)); break;
        case 0x57: if (shadow_maps() == 1) typed(b, target(flags & 0x200000u ? 0x006DC934u : 0x006DC930u)); break;
        case 0x58: if (MEM8(0x006DC991u)) typed(b, target(0x006DC8E8u)); else bind_texture(b, 0x01BB2068u); break;
        default: common(b, flags); break;
        }
    }
}

void sub_00406FA0(void)
{
    uint32_t S = g_esp, effect = MEM32(S + 4);
    program *p = cryo_native_on(0x00406FA0u) ? find(effect) : NULL;
    if (!p) { sub_00406FA0__lifted(); return; }
    uint32_t keep_b = g_ebx, keep_s = g_esi, keep_d = g_edi;
    iterated(effect, p->count);
    g_esp = S - 0x1FCu;
    MEM32(S - 0x1F4u) = keep_s; MEM32(S - 0x1F8u) = keep_b; MEM32(S - 0x1FCu) = keep_d;
    bind_all(effect, p, S);
    g_backedges += p->count;
    g_ebx = keep_b; g_esi = keep_s; g_edi = keep_d;
    g_eax = 0;
    g_esp = S + 4;
}

/* ---- 477430 (effect, r, g, b, a): the previous mesh's values are 460 bytes at 8826B78 */
static inline int same2(uint32_t a, uint32_t b) { return f32(a) == f32(b) && f32(a + 4) == f32(b + 4); }
static inline int same3(uint32_t a, uint32_t b) { return same2(a, b) && f32(a + 8) == f32(b + 8); }
static inline int same4(uint32_t a, uint32_t b)
{
    /* Numeric equality preserves signed zero and treats NaNs as changed. */
    return vminvq_u32(vceqq_f32(vld1q_f32((const float *)GPTR(a)), vld1q_f32((const float *)GPTR(b)))) != 0;
}

static void bind_changed(program *p, uint32_t args)
{
    for (uint32_t i = 0; i < p->n_changed; ++i) {
        const binding *b = &p->var[p->changed[i]];
        switch (b->type) {
        case 0x0D: case 0x22: if (!same4(0x08826C90u, 0x08826AC0u)) colour(b, args); break;
        case 0x18: if (!same4(0x08826CA0u, 0x08826AD0u)) vec(b, 0x08826AD0u); break;
        case 0x1A: if (!same4(0x08826C70u, 0x08826AA0u)) vec(b, 0x08826AA0u); break;
        case 0x1B: if (memcmp(GPTR(0x08826C44u), GPTR(0x08826A74u), 16)) vec(b, 0x08826A74u); break;
        case 0x1C: if (!same4(0x08826C80u, 0x08826AB0u)) vec(b, 0x08826AB0u); break;
        case 0x1D: if (!same3(0x08826C64u, 0x08826A94u)) turned(b, WORLD, 0x08826A94u, 0.0f); break;
        case 0x1E: if (!same3(0x08826C58u, 0x08826A88u)) turned(b, WORLD, 0x08826A88u, f32(0x08826A84u)); break;
        case 0x1F: if (!same2(0x08826CD0u, 0x08826B00u)) vec4(b, f32(0x08826B00u), f32(0x08826B04u), f32(0x08826AB8u), f32(0x08826ABCu)); break;
        case 0x20: if (!same4(0x08826CD8u, 0x08826B08u)) vec(b, 0x08826B08u); break;
        case 0x21: if (!same2(0x08826CF0u, 0x08826B20u)) vec4(b, f32(0x08826B20u), f32(0x08826B24u), 0.0f, 0.0f); break;
        case 0x23:
            if (f32(0x08826AFCu) != f32(0x08826CCCu) || f32(0x08826AECu) != f32(0x08826CBCu) || f32(0x08826AF4u) != f32(0x08826CC4u) || f32(0x08826AF8u) != f32(0x08826CC8u))
                vec4(b, f32(0x08826AFCu), f32(0x08826AECu), f32(0x08826AF8u), f32(0x08826AF4u));
            break;
        case 0x24: if (f32(0x08826AF0u) != f32(0x08826CC0u)) vec4(b, f32(0x08826AF0u), 0.0f, 0.0f, 0.0f); break;
        case 0x27: if (!same4(0x08826B78u, 0x088269A8u)) vec(b, 0x088269A8u); break;
        case 0x28: if (!same4(0x08826B98u, 0x088269C8u) || !same4(0x08826BA8u, 0x088269D8u)) r10_effect_set_vectors(b->var, 0x088269C8u, 2); break;
        case 0x29: if (!same4(0x08826BB8u, 0x088269E8u)) vec(b, 0x088269E8u); break;
        case 0x45: if (!(FLAGS & 0x100u)) bind_texture(b, 0x006DC83Cu); break;
        case 0x46: if (!(FLAGS & 0x100u)) bind_texture(b, 0x006DC840u); break;
        case 0x4C: bind_texture(b, 0x006DCB00u); break;
        default: common(b, FLAGS); break;
        }
    }
}

void sub_004093B8(void)
{
    uint32_t S = g_esp, effect = MEM32(S + 4);
    program *p = cryo_native_on(0x004093B8u) ? find(effect) : NULL;
    if (!p) { sub_004093B8__lifted(); return; }
    uint32_t keep_b = g_ebx, keep_s = g_esi, keep_d = g_edi, keep_f = g_ebp;
    iterated(effect, p->count);
    g_esp = S - 0x50u;
    bind_changed(p, S + 8);
    memcpy(GPTR(0x08826B78u), GPTR(0x088269A8u), 460);
    g_backedges += p->count;
    g_ebx = keep_b; g_esi = keep_s; g_edi = keep_d; g_ebp = keep_f;
    g_eax = 0;
    g_esp = S + 4;
}
