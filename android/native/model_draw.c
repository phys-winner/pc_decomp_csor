/* Native sub_00405628 (49AD10): draws the batches of a model that belong to the current pass.
 * The original evaluates the whole material state of every batch (three or four struct copies, five table lookups) before it
 * looks whether the batch belongs to the pass, and most do not. Here a batch is judged from the few values that decide, the
 * records of the next batches are fetched early, and the state is only written out for a batch that is drawn and, as the
 * original leaves it, for the last one that was judged.
 *
 * Same guest calls with the same arguments, stack positions and memory at the time of the call. Not reproduced: dead stack
 * slots, elements above the element count of the two material arrays, the fld/fstp quieting of signalling NaNs, ecx, edx and
 * flags at return, and eax when nothing was drawn (no caller reads it). */
#include "native_rt.h"
#include <string.h>

extern void sub_00405628__lifted(void);
extern void sub_00403413(void);     /* loads the effects of a material, cdecl (material) */
extern void sub_00403715(void);
extern void sub_004012CB(void);     /* selects targets and light for a material, cdecl (material, technique), al */
extern void sub_004040B1(void);     /* variable of an effect: ecx, (type) */
extern void sub_004063ED(void);     /* restores raster, blend and depth overrides: ecx */
extern void sub_004093B8(void);     /* binds the changed variables, cdecl (effect, colour, 4 floats) */
extern void sub_004094EE(void);
extern void sub_00406FA0(void);     /* binds all variables, cdecl (effect, 4 floats, pose, 0) */
extern void sub_00407BE4(void);
extern void sub_00407E46(void);     /* binds what depends on the node, cdecl (effect) */
extern void sub_00409971(void);     /* applies the overlay material, cdecl (state), al */
extern void sub_00409DEF(void);     /* evaluates the stages of a material, cdecl (number, material, first) */
extern void sub_0040A330(void);     /* node matrices, cdecl (node) */

#define FLAGS MEM32(0x006BAFD0u)
#define MATERIALS MEM32(0x0877E148u)    /* 716 bytes each: +298 pass bits, +29C flags, +2A4 variants, +2B0 list, +2C0 effects */
#define NODES MEM32(0x076218B0u)        /* 200 bytes each: +4C flags, +54 overlay */
#define OVERLAYS MEM32(0x04AD1450u)     /* 184 bytes each */
#define LIGHTS 0x006BAF08u              /* +0xC records of 0x108 bytes, +0xCC current one */
#define OVERRIDES 0x006DC978u
#define STATE 0x006DC9BCu               /* word, word, float, 8 values + count, 6 values + count */
#define OVERLAY MEM32(0x006DC9B0u)
#define DEVICE MEM32(0x006DC890u)

static inline float f32(uint32_t va) { return *(const float *)GPTR(va); }
static inline void put(uint32_t va, float v) { *(float *)GPTR(va) = v; }
static inline int16_t s16(uint32_t va) { return *(const int16_t *)GPTR(va); }
static inline uint32_t script_at(uint32_t index_at) { return 0x087E1998u + MEM32(index_at) * 4u; }
static inline float script(uint32_t index_at) { return f32(script_at(index_at)); }
static inline void push(uint32_t v) { g_esp -= 4; MEM32(g_esp) = v; }
static inline void call(void (*f)(void)) { push(RECOMP_RETADDR); f(); }
static inline void method(uint32_t object, uint32_t slot)       /* the arguments are pushed */
{
    recomp_func_t f = RECOMP_SITE_RESOLVE(MEM32(MEM32(object) + slot));
    g_ecx = object;
    call(f);
}
static inline uint32_t material(uint32_t n) { return MATERIALS + n * 716u; }
static inline uint32_t node(uint32_t n) { return NODES + n * 200u; }

/* ---- the material state of a batch */
typedef struct { int16_t from, to; float mix; } head;

/* 496D40 on the first three values: what `src` states replaces what was there. */
static inline void over(head *h, uint32_t src)
{
    int16_t a = s16(src), b = s16(src + 2);
    float m = f32(src + 4);
    if (a >= 0) h->from = a;
    if (b >= 0) h->to = b;
    if (m >= 0.0f) h->mix = m;
}
static void over_all(uint32_t src)
{
    int16_t a = s16(src), b = s16(src + 2);
    float m = f32(src + 4);
    if (a >= 0) MEM16(STATE) = (uint16_t)a;
    if (b >= 0) MEM16(STATE + 2) = (uint16_t)b;
    if (m >= 0.0f) put(STATE + 4, m);
    if (m > 0.0f && a != b && b >= 0) {
        uint32_t n = MEM32(src + 0x28), k = MEM32(src + 0x44);
        memcpy(GPTR(STATE + 8), GPTR(src + 8), 4 * n); MEM32(STATE + 0x28) = n;
        memcpy(GPTR(STATE + 0x2C), GPTR(src + 0x2C), 4 * k); MEM32(STATE + 0x44) = k;
    }
}
/* Overlay record of the node of a batch, 0 = none. */
static inline uint32_t node_overlay(uint32_t batch, uint32_t *number)
{
    uint32_t n = MEM32(batch + 0x4C);
    if (!n) return 0;
    *number = MEM32(node(n) + 0x54);
    return (int32_t)*number < 0 ? 0 : OVERLAYS + *number * 184u + 0x70u;
}
static inline head judge(uint32_t batch, uint32_t flags, int blended)
{
    head h = { s16(batch + 0x48), -1, -1.0f };
    if (!(flags & 0x60u) || !blended) over(&h, 0x006DCA04u);
    else {
        if (flags & 0x20u) over(&h, 0x006DCA4Cu);
        if (flags & 0x40u) over(&h, 0x006DCA94u);
    }
    uint32_t number = 0, src = node_overlay(batch, &number);
    if (src) over(&h, src);
    return h;
}
/* A pass without fading only consumes one signed material index. Read the
 * overrides in reverse application order and stop at the first valid one.
 * The full state is still written before drawing or returning to the guest. */
static inline int16_t variant_index(uint32_t batch, uint32_t flags, int blended, uint32_t offset)
{
    uint32_t number, src = node_overlay(batch, &number);
    int16_t index;
    if (src && (index = s16(src + offset)) >= 0) return index;
    if (!(flags & 0x60u) || !blended) {
        if ((index = s16(0x006DCA04u + offset)) >= 0) return index;
    } else {
        if ((flags & 0x40u) && (index = s16(0x006DCA94u + offset)) >= 0) return index;
        if ((flags & 0x20u) && (index = s16(0x006DCA4Cu + offset)) >= 0) return index;
    }
    return offset ? -1 : s16(batch + 0x48);
}
/* 4996B0, 471980, 4985C0 and 496D40 of the node, written out */
static void write_state(uint32_t batch, uint32_t flags, int blended)
{
    static const float none[8] = { 1.0f, 0, 0, 1.0f, 0, 1.0f, 0, 0 }, colour[5] = { 0, 0, 0, 1.0f, 0 };
    MEM16(STATE) = MEM16(batch + 0x48); MEM16(STATE + 2) = 0xFFFFu; put(STATE + 4, -1.0f);
    memcpy(GPTR(STATE + 8), none, 32); MEM32(STATE + 0x28) = 8;
    memcpy(GPTR(STATE + 0x2C), colour, 20); MEM32(STATE + 0x44) = 5;
    if (!(flags & 0x60u) || !blended) over_all(0x006DCA04u);
    else {
        if (flags & 0x20u) { OVERLAY = MEM32(0x006DC9B4u); over_all(0x006DCA4Cu); }
        if (flags & 0x40u) { OVERLAY = MEM32(0x006DC9B8u); over_all(0x006DCA94u); }
    }
    uint32_t number = 0, src = node_overlay(batch, &number);
    if (src) { OVERLAY = number; over_all(src); }
}

/* ---- the smaller routines around a material */
static int blend_set(uint32_t at) { int16_t to = s16(at + 2); return 0.0f < f32(at + 4) && s16(at) != to && to >= 0; }
static inline int lit(uint32_t batch)       /* the batch takes the light in its own space */
{
    return (MEM32(batch + 0x60) & 0x100u) && !(MEM32(MEM32(LIGHTS + 0xC) + 264u * MEM32(LIGHTS + 0xCC) + 0x8C) & 0x4000u);
}
static inline void restore(void)
{
    if (!MEM8(OVERRIDES + 0x1D8) && !MEM8(OVERRIDES + 0x1D9) && !MEM8(OVERRIDES + 0x1DB)) return;
    g_ecx = OVERRIDES;
    call(sub_004063ED);
}
static void prepare_material(int32_t n)     /* 5B17E0; the guest routine only when it has something to load */
{
    uint32_t m = material((uint32_t)n);
    if ((MEM8(m + 0x29C) & 1) || MEM32(m + 0x2C0)) return;
    uint32_t stage = MEM32(m + 0x2C4);
    for (int32_t k = 0, c = (int32_t)MEM32(m + 0x294); k < c; ++k, stage += 48)
        if (MEM32(stage) == 132 && MEM32(stage + 28)) { push((uint32_t)n); call(sub_00403413); g_esp += 4; return; }
}
static uint32_t technique(uint32_t m, int soft, int lit_now)    /* 46CBA0, 496270 */
{
    uint32_t effects = MEM32(m + 0x2C0), flags = FLAGS, k = soft ? 1u + (lit_now != 0) : 0;
    if ((MEM8(m + 0x29C) & 0x10) && !(flags & 0x01000400u) && 0.0f < f32(0x08826AF8u)) k += 3;
    if (flags & 8u) k += 6;
    if (k > 11u || !MEM32(effects + 4 * k + 0x44)) { --k; if (k > 11u || !MEM32(effects + 4 * k + 0x44)) k = 0; }
    return k;
}
static inline void push_colour(uint32_t colour)
{
    g_esp -= 16;
    memmove(GPTR(g_esp), GPTR(colour), 16);
}
static inline int apply_overlay(void) { push(STATE); call(sub_00409971); g_esp += 4; return g_eax & 0xFF; }

void sub_00405628(void)
{
    if (!cryo_native_on(0x00405628u)) { sub_00405628__lifted(); return; }
    const uint32_t S = g_esp, model = MEM32(S + 4), colour = MEM32(S + 8), avoid = MEM32(S + 16);
    const int32_t count = (int32_t)MEM32(model + 8);
    if (!count) { g_eax = model; g_esp = S + 4; return; }
    if (!MEM32(S + 12)) MEM32(S + 12) = 64;
    const uint32_t need = MEM32(S + 12), batches = MEM32(model);
    const uint32_t keep_b = g_ebx, keep_s = g_esi, keep_d = g_edi, keep_f = g_ebp;
    const float alpha = f32(colour + 12);
    for (int32_t i = 0; i < count && i < 8; ++i) __builtin_prefetch(GPTR(batches + 108u * (uint32_t)i + 0x54));

    uint32_t flags = FLAGS;
    const int soft = (flags & 0x802u) && !(flags & 0x214u), faded = (flags & 0x200000u) && (flags & 0x100000u);
    const int fixed = script(0x0877DEFCu) >= 0.0f;                      /* a script sets the material state of everything */
    const uint32_t skip = (flags & 0x40000000u ? 0x800u : 0x400u) | (flags & 2u ? 0x800u : 0);
    int32_t pose = (int32_t)MEM32(batches + 0x2C);
    uint32_t last_node = 0, last_material = ~0u, last_overlay = ~0u, effect = 0;
    int lit_now = 0, near_now = 1;
    float save_AF4 = 0, save_AEC = 0, save_AF0 = 0, save_ACC = 0, save_A8C = 0;

    g_esp = S - 0xCCu;
    MEM16(STATE) = MEM16(0x006BAFC8u); MEM16(STATE + 2) = MEM16(0x006BAFCCu); put(STATE + 4, script(0x0877DEFCu));
    if ((int32_t)MEM32(0x006DCAF0u) >= 0) prepare_material((int32_t)MEM32(0x006DCAF0u));
    const uint32_t overlay = OVERLAY;
    const int blended = blend_set(0x006DCA4Cu) || blend_set(0x006DCA94u);
    uint32_t judged = 0;                                                /* batch whose state is not written out yet */

#define WRITE_STATE() do { if (judged) { OVERLAY = overlay; if (!fixed) write_state(judged, MEM32(material(MEM16(judged + 0x44)) + 0x29C), blended); judged = 0; } } while (0)
    for (int32_t i = 0; i < count; ++i) {
        const uint32_t batch = batches + 108u * (uint32_t)i;
        if (i + 8 < count) __builtin_prefetch(GPTR(batch + 8 * 108u + 0x54));
        if (i + 4 < count && !(MEM32(batch + 4 * 108u + 0x60) & skip)) {
            uint32_t next = batch + 4 * 108u, n = MEM32(next + 0x4C);
            __builtin_prefetch(GPTR(material(MEM16(next + 0x44)) + 0x29C));
            if (n) __builtin_prefetch(GPTR(node(n) + 0x54));
        }
        ++g_backedges;
        if (MEM32(batch + 0x60) & skip) continue;
        const uint32_t marked = MEM32(0x006B5488u);
        if (marked && marked == MEM32(0x01F81010u) && MEM32(0x006B548Cu) != ~0u && MEM32(0x006B548Cu) == MEM32(batch + 0x44)) continue;
        const uint32_t own = MEM16(batch + 0x44);
        judged = batch;
        flags = FLAGS;
        if ((flags & 0x10000000u) && MEM32(0x01F81010u)) {
            uint32_t n = MEM32(batch + 0x4C), shape;
            if (!n || !MEM8(shape = node(n) + 0x60)) continue;
            push(shape); g_ecx = 0x006DCB0Cu; call(sub_00403715);
        }
        if ((int32_t)(MEM32(batch + 0x58) & MEM32(0x006DC99Cu)) > 0) continue;
        uint32_t mat = own, m = material(own);
        const int variants = MEM32(m + 0x2A4) == ~0u;
        if (variants || faded) {
            uint32_t offset = (flags & 0x100000u) ? 2 : 0;
            int32_t index;
            if (faded) {
                head h = fixed ? (head){ s16(STATE), s16(STATE + 2), f32(STATE + 4) } : judge(batch, MEM32(m + 0x29C), blended);
                if (!(0.0f < h.mix && h.from != h.to && h.to >= 0)) continue;
                index = offset ? h.to : h.from;
            } else index = fixed ? s16(STATE + offset) : variant_index(batch, MEM32(m + 0x29C), blended, offset);
            if (variants) { mat = MEM32(MEM32(m + 0x2B0) + 4u * (uint32_t)index); m = material(mat); }
        }
        uint32_t bits = MEM32(m + 0x298);
        if (MEM32(batch + 0x64) & 0x2000u) bits |= 8u;
        if ((bits & 0x10u) || (bits & avoid) || (bits & need) != need) continue;

        /* the batch is drawn */
        uint32_t replacement = MEM32(0x006DCAE4u);
        if (replacement) { mat = replacement; m = material(mat); }
        WRITE_STATE();
        int new_material = last_material != mat, bound = 0, scaled = 0;
        const int new_node = last_node != MEM32(batch + 0x4C);
        if (lit_now != lit(batch)) { lit_now = !lit_now; new_material = 1; }
        MEM32(0x0877C6B0u) += (uint32_t)new_material;
        MEM32(0x0877C6A8u) += (uint32_t)new_node;
        if (new_node) {
            last_node = MEM32(batch + 0x4C);
            if (MEM32(node(last_node) + 0x4C) & 0x20u) { last_material = ~0u; continue; }
            float scale = f32(0x006DC980u);
            if (!(scale == 0.0f)) {
                float old = f32(colour + 12), now = (float)((double)scale * (double)alpha * (double)f32(node(last_node) + 0x50));
                put(colour + 12, now);
                scaled = !(old == now);
            }
            push(last_node); call(sub_0040A330); g_esp += 4;
            MEM32(0x0877C6B8u) += 1;
        }
        int new_range = 0;
        if (!(script(0x0877DF10u) == 0.0f)) {
            int now = 768.0f < f32(batch + 0x28);
            new_range = now != near_now;
            near_now = now;
        }
        if (new_material || new_range) {
            last_material = mat;
            if (lit_now && !(MEM32(batch + 0x64) & 0x10000u)) {
                g_ecx = MEM32(LIGHTS + 0xC) + 264u * MEM32(LIGHTS + 0xCC);
                call(sub_004094EE);
                if ((int32_t)g_eax > 0) { g_ecx = MEM32(LIGHTS + 0xC) + 264u * MEM32(LIGHTS + 0xCC); call(sub_004094EE); }
            }
            memset(GPTR(0x006DC820u), 0, 0x70); MEM32(0x006DC844u) = MEM32(0x01BB2070u);
            put(script_at(0x0877DE24u), (float)(int32_t)OVERLAY);
            restore();
            push(1); push(m); push(mat); call(sub_00409DEF); g_esp += 12;
            if (MEM32(0x006DCAE8u)) {
                mat = MEM32(0x006DCAE8u); m = material(mat);
                push(0); push(m); push(mat); call(sub_00409DEF); g_esp += 12;
            }
            if (MEM32(0x006DCAECu)) { MEM32(0x006DCAE8u) = MEM32(0x006DCAECu); MEM32(0x006DCAECu) = 0; }
            if (faded) {
                double mix = f32(STATE + 4);
                if (FLAGS & 1u) put(0x08826ACCu, (float)(f32(0x08826ACCu) * mix));
                put(0x08826AECu, (float)(f32(0x08826AECu) * mix));
                put(0x08826AF0u, (float)(mix * f32(0x08826AF0u)));
            }
            save_AF4 = f32(0x08826AF4u); save_AEC = f32(0x08826AECu); save_AF0 = f32(0x08826AF0u);
            save_ACC = f32(0x08826ACCu); save_A8C = f32(0x08826A8Cu);
            if (mat != own) apply_overlay();
            if (MEM32(0x006DCAF0u)) m = material(MEM32(0x006DCAF0u));
            uint32_t k = technique(m, soft, lit_now);
            uint32_t next = MEM32(MEM32(m + 0x2C0) + 4u * k + 0x44);
            if (MEM32(0x006DCB4Cu)) next = MEM32(0x006DCB4Cu);
            if (!next) { last_material = ~0u; continue; }
            push(k); push(m); call(sub_004012CB); g_esp += 8;
            if (!(g_eax & 0xFF)) { last_material = ~0u; continue; }
            if (next != effect && effect) { method(effect, 0x2C); method(effect, 0x30); }
            if (MEM32(0x006DC88Cu)) {
                push(MEM32(0x006DC88Cu)); g_ecx = DEVICE;
                MEM8(0x006DCB53u) = 1;
                call(sub_00407BE4);
                MEM32(0x006DC88Cu) = 0;
            }
            if (MEM32(0x006DCAF8u)) {
                MEM32(0x08826B50u) = MEM32(0x006DCB04u); MEM32(0x006DC824u) = MEM32(0x006DCAF8u); MEM32(0x006DC828u) = MEM32(0x006DCAFCu);
            }
            if (next != effect) {
                pose = 0;
                effect = next;
                int hide = (bits & 0x40000u) && !(script(0x0877E0D8u) == 0.0f);
                if (hide) put(script_at(0x0877E0D8u), 0.0f);
                push(0); push(MEM32(batch + 0x2C)); push_colour(colour); push(effect);
                call(sub_00406FA0);
                if (hide) put(script_at(0x0877E0D8u), 1.0f);
                g_esp += 28;
                memcpy(GPTR(0x08826B78u), GPTR(0x088269A8u), 460);
                push(0); push(0); method(effect, 0x24);
                push(0); method(effect, 0x28);
                MEM32(0x0877C6B8u) += 1;
                bound = 1;
            }
        }
        const uint32_t overlay_now = OVERLAY;
        int overlaid = 0;
        if (overlay_now != last_overlay && !new_material) {
            put(0x08826AF4u, save_AF4); put(0x08826AECu, save_AEC); put(0x08826AF0u, save_AF0); put(0x08826ACCu, save_ACC); put(0x08826A8Cu, save_A8C);
            if (mat != own) overlaid = apply_overlay();
        }
        last_overlay = overlay_now;
        if ((overlaid || new_material) && !bound) {
            push_colour(colour); push(effect);
            call(sub_004093B8);
            g_esp += 20;
            MEM32(0x0877C6B8u) += 1;
        }
        if (scaled) {
            push(0x22); g_ecx = effect; call(sub_004040B1);
            if (g_eax) { uint32_t var = g_eax; push(colour); method(var, 0x14); }
            push(0x0D); g_ecx = effect; call(sub_004040B1);
            if (g_eax) { uint32_t var = g_eax; push(colour); method(var, 0x14); }
        }
        if (new_node && !bound) { push(effect); call(sub_00407E46); g_esp += 4; }
        if (MEM32(0x01BB2084u)) {
            float only = script(0x0877E084u);
            if (!(only == 0.0f) && !((double)only - 1.0 == (double)pose)) continue;
        }
        if (MEM32(node(last_node) + 0x4C) & 0x20u) continue;
        uint32_t points = MEM32(batch + 0x40) - MEM32(batch + 0x3C) + 1, indices = MEM32(batch + 0x34);
        if (MEM32(0x006DCBACu)) {
            uint32_t part = MEM32(0x006DCBACu), whole = MEM32(0x006DCBB0u);
            indices = part * indices / whole;
            points = (uint32_t)((int32_t)(part * points) / (int32_t)whole);
        }
        if (effect) { push(0); method(effect, 0x34); }
        push(MEM32(batch + 0x3C)); push(MEM32(0x00B8E6CCu)); push(indices); push(MEM32(batch + 0x38) + MEM32(0x00B8E6D0u)); push(points);
        method(DEVICE, 0x15C);
    }
    WRITE_STATE();
    g_ecx = OVERRIDES;
    restore();
    if (effect) method(effect, 0x2C);
    g_ebx = keep_b; g_esi = keep_s; g_edi = keep_d; g_ebp = keep_f;
    if (effect) {                                                       /* tail call with the arguments of the model */
        g_esp = S;
        recomp_func_t f = RECOMP_SITE_RESOLVE(MEM32(MEM32(effect) + 0x30));
        g_ecx = effect;
        f();
        return;
    }
    g_esp = S + 4;
}
