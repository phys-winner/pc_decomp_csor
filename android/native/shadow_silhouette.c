/* Stencil shadow volume of a skinned or rigid mesh, body 0x4C0A10 (thunk 0x409287): cdecl (mesh, shape, light).
 *
 * mesh:  +0xE0 vertices, +0xE4 triangles, +0x274 triangles (0x20 bytes: 3 vertex and 3 edge indices, flags at +0x14, +0x18),
 *        +0x2B0 positions, +0x2B4 face normals, +0x2C0 edges (0x24 bytes, the two triangles at +0x14, +0x18; -1 = none)
 * shape: {pointer, capacity, count} lists at +0x30 records, +0x40 positions, +0x50 (one vector per record), +0x60 normals,
 *        +0xB0 indices; cursors at +4 records, +8 vertices, +0xC indices
 *
 * 1. The side of every triangle: the sign of normal * (light - vertex), or of normal * direction.
 * 2. A vertex is on the outline if it has triangles of both sides or belongs to an edge without a caster behind it.
 * 3. Front and back cap of every caster, and a quad for each of its edges with both ends on the outline.
 *
 * The lift keeps five bit sets on the stack, one read-modify-write per vertex and triangle. Here a byte per vertex and per
 * triangle holds all of them, four triangles are classified at once, and the lists are written through host pointers; the guest
 * runs only when a list has to grow, with the stack pointer of the original.
 *
 * Float steps: a - b, a * b, a / b and sqrt of floats in double, rounded to float at once, equal the float operation. The sums of
 * three products stay in double as in the lift. The bit sets of the original are not left in the dead stack.
 */
#include "native_rt.h"
#include <arm_neon.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define VA 0x00409287u
#define LIGHTS 0x6BAF08u
#define HEAP 0x1BC0E9Cu

void sub_00409287__lifted(void);
void sub_004032C9(void);
void sub_004099E9(void);
void sub_00409C64(void);
void sub_0040936D(void);
void sub_00403846(void);
void sub_00407BC6(void);
void sub_0040A583(void);
void sub_00409A34(void);
void sub_00401EFB(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { CASTER = 1, DARK = 2 };              /* per triangle */
enum { LIT_SIDE = 1, DARK_SIDE = 2, OPEN = 4 }; /* per vertex */
static uint8_t vertex_side[0x10000 + 16];   /* an index is 16 bits */
static uint32_t *caster;                    /* the triangles with CASTER */
static uint8_t *triangle_side;              /* in the same block */
static uint32_t triangle_room;
static int busy;                            /* a guest call may hand the machine to another guest thread */

typedef struct { uint32_t at, pointer; int32_t capacity, count; } list;

static inline float32x4_t load3(uint32_t va)
{
    return vcombine_f32(vld1_f32((const float *)GPTR(va)), vld1_lane_f32((const float *)GPTR(va + 8), vdup_n_f32(0), 0));
}
static inline void read_list(list *l)
{
    l->pointer = MEM32(l->at); l->capacity = (int32_t)MEM32(l->at + 4); l->count = (int32_t)MEM32(l->at + 8);
}

typedef struct {
    uint32_t shape, records, vertices, indices;   /* cursors */
    list record, position, plane, normal, index;
    uint32_t deep;      /* what the original leaves at esp-52; the triangles of a quad copy it as padding */
} builder;
enum { VERTICES = 6, INDICES = 24, RECORDS = 8 };  /* the most that one caster appends */

static void grow(builder *b, list *l, uint32_t n, recomp_func_t reserve)
{
    MEM32(b->shape + 4) = b->records; MEM32(b->shape + 8) = b->vertices; MEM32(b->shape + 12) = b->indices;
    MEM32(l->at + 8) = (uint32_t)l->count;
    MEM32(g_esp - 52) = b->deep;
    g_ecx = l->at;
    g_esi = b->shape;
    PUSH32(g_esp, n);
    RECOMP_CALL(reserve);
    b->deep = MEM32(g_esp - 52);
    read_list(l);
}
static inline void take(builder *b, list *l, int32_t n, recomp_func_t reserve)
{
    if ((int32_t)((uint32_t)l->count + (uint32_t)n) < l->capacity) l->count += n;
    else grow(b, l, (uint32_t)n, reserve);
}
/* How many times n more elements surely fit without a growth. */
static inline int32_t room(const list *l, int32_t n)
{
    return l->count >= 0 && l->capacity > l->count ? (l->capacity - 1 - l->count) / n : 0;
}
static inline void vector(uint32_t list, uint32_t index, uint64_t xy, uint32_t z)
{
    uint8_t *to = (uint8_t *)GPTR(list) + index * 12ul;
    memcpy(to, &xy, 8);
    memcpy(to + 8, &z, 4);
}
#define UP_XY 0x3F80000000000000ull                 /* (0, 1, 0) */
static inline __attribute__((always_inline)) void add_vertex(builder *b, int checked, uint64_t normal_xy, float32x4_t position)
{
    if (checked) {
        take(b, &b->normal, 1, sub_0040A583);
        take(b, &b->position, 1, sub_0040A583);
    }
    vector(b->normal.pointer, b->vertices, normal_xy, 0);
    uint8_t *to = (uint8_t *)GPTR(b->position.pointer) + b->vertices * 12ul;
    vst1_f32((float *)to, vget_low_f32(position));
    vst1q_lane_f32((float *)(to + 8), position, 2);
    ++b->vertices;
}
static inline __attribute__((always_inline)) void add_triangle(builder *b, uint32_t i0, uint32_t i1, uint32_t i2, uint32_t padding)
{
    uint32_t at = b->index.pointer + b->indices * 4;
    uint32_t *to = GPTR(at), *r = (uint32_t *)GPTR(b->record.pointer) + b->records * 4ul;
    to[0] = i0; to[1] = i1; to[2] = i2;
    r[0] = 3; r[1] = at; r[2] = b->indices; r[3] = padding;
    b->indices += 3;
    ++b->records;
}

/* 0x4BD690: the vertex pushed away from the light to its range times the engine's factor. */
static inline float32x4_t extrude(float32x4_t point, float32x4_t light, float range, float factor, const float *direction)
{
    float32x4_t d = vsubq_f32(point, light);
    float64x2_t xy = vcvt_f64_f32(vget_low_f32(d));
    double z = (double)vgetq_lane_f32(d, 2);
    float length = sqrtf((float)(vaddvq_f64(vmulq_f64(xy, xy)) + z * z));
    if (direction) {
        float rest = range - length;
        if (rest < 0.0f) rest = 0.0f;
        return vaddq_f32(point, vmulq_n_f32(vmulq_n_f32(load3(GVA(direction)), rest), factor));
    }
    if (range < length) return point;
    return vaddq_f32(light, vmulq_n_f32(vmulq_n_f32(vdivq_f32(d, vdupq_n_f32(length)), range), factor));
}

static void classify(uint32_t mesh, uint32_t count, float32x4_t light, const float *direction)
{
    const uint8_t *t = GPTR(MEM32(mesh + 0x274));
    const float *normal = GPTR(MEM32(mesh + 0x2B4));
    const uint8_t *position = GPTR(MEM32(mesh + 0x2B0));
    uint32x4_t skip = vdupq_n_u32(MEM32(0x6DC99Cu));
    float32x4_t ex, ey, ez;
    float tail_normal[12];

    if (direction) {
        ex = vdupq_n_f32(-direction[0]); ey = vdupq_n_f32(-direction[1]); ez = vdupq_n_f32(-direction[2]);
    }
    for (uint32_t i = 0; i < count; i += 4) {
        const uint8_t *a = t, *b = t + 0x20, *c = t + 0x40, *d = t + 0x60;
        if (__builtin_expect(count - i < 4, 0)) {       /* repeat the last one; its extra bits change nothing */
            const uint8_t *last = t + (count - i - 1) * 0x20;
            if (count - i < 2) b = last;
            if (count - i < 3) c = last;
            d = last;
            for (uint32_t k = 0; k < 4; ++k) memcpy(tail_normal + 3 * k, normal + 3 * (k < count - i ? k : count - i - 1), 12);
            normal = tail_normal;
        }
        if (!direction) {
            const uint8_t *p = position + *(const uint16_t *)a * 12ul, *q = position + *(const uint16_t *)b * 12ul;
            const uint8_t *r = position + *(const uint16_t *)c * 12ul, *s = position + *(const uint16_t *)d * 12ul;
            float32x4_t pq = vcombine_f32(vld1_f32((const float *)p), vld1_f32((const float *)q));
            float32x4_t rs = vcombine_f32(vld1_f32((const float *)r), vld1_f32((const float *)s));
            float32x4_t z = vld1q_dup_f32((const float *)(p + 8));
            z = vld1q_lane_f32((const float *)(q + 8), z, 1);
            z = vld1q_lane_f32((const float *)(r + 8), z, 2);
            z = vld1q_lane_f32((const float *)(s + 8), z, 3);
            ex = vsubq_f32(vdupq_laneq_f32(light, 0), vuzp1q_f32(pq, rs));
            ey = vsubq_f32(vdupq_laneq_f32(light, 1), vuzp2q_f32(pq, rs));
            ez = vsubq_f32(vdupq_laneq_f32(light, 2), z);
        }
        float32x4x3_t n = vld3q_f32(normal);
        float64x2_t low = vaddq_f64(vmulq_f64(vcvt_f64_f32(vget_low_f32(ey)), vcvt_f64_f32(vget_low_f32(n.val[1]))),
                                    vmulq_f64(vcvt_f64_f32(vget_low_f32(ex)), vcvt_f64_f32(vget_low_f32(n.val[0]))));
        float64x2_t high = vaddq_f64(vmulq_f64(vcvt_high_f64_f32(ey), vcvt_high_f64_f32(n.val[1])),
                                     vmulq_f64(vcvt_high_f64_f32(ex), vcvt_high_f64_f32(n.val[0])));
        low = vaddq_f64(low, vmulq_f64(vcvt_f64_f32(vget_low_f32(ez)), vcvt_f64_f32(vget_low_f32(n.val[2]))));
        high = vaddq_f64(high, vmulq_f64(vcvt_high_f64_f32(ez), vcvt_high_f64_f32(n.val[2])));
        uint32x4_t lit = vcltzq_f32(vcvt_high_f32_f64(vcvt_f32_f64(low), high));

        uint32x4_t ab = vcombine_u32(vld1_u32((const uint32_t *)(a + 0x14)), vld1_u32((const uint32_t *)(b + 0x14)));
        uint32x4_t cd = vcombine_u32(vld1_u32((const uint32_t *)(c + 0x14)), vld1_u32((const uint32_t *)(d + 0x14)));
        uint32x4_t flags = vuzp1q_u32(ab, cd), groups = vuzp2q_u32(ab, cd);
        uint32x4_t used = vceqzq_u32(vorrq_u32(vandq_u32(flags, vdupq_n_u32(0x40000)), vandq_u32(groups, skip)));
        /* lit: LIT_SIDE, a caster only if it has two sides; dark or unordered: DARK_SIDE and a dark caster */
        uint32x4_t side = vandq_u32(used, vbslq_u32(lit, vdupq_n_u32(LIT_SIDE), vdupq_n_u32(DARK_SIDE)));
        uint32x4_t kind = vandq_u32(used, vbslq_u32(lit, vandq_u32(flags, vdupq_n_u32(CASTER)), vdupq_n_u32(CASTER | DARK)));
        uint16x4_t half = vmovn_u32(kind);
        uint32_t bytes = vget_lane_u32(vreinterpret_u32_u8(vmovn_u16(vcombine_u16(half, half))), 0);
        memcpy(triangle_side + i, &bytes, 4);

        uint64_t s01 = vgetq_lane_u64(vreinterpretq_u64_u32(side), 0), s23 = vgetq_lane_u64(vreinterpretq_u64_u32(side), 1);
        const uint16_t *v = (const uint16_t *)a;
        uint8_t s = (uint8_t)s01;
        vertex_side[v[0]] |= s; vertex_side[v[1]] |= s; vertex_side[v[2]] |= s;
        v = (const uint16_t *)b; s = (uint8_t)(s01 >> 32);
        vertex_side[v[0]] |= s; vertex_side[v[1]] |= s; vertex_side[v[2]] |= s;
        v = (const uint16_t *)c; s = (uint8_t)s23;
        vertex_side[v[0]] |= s; vertex_side[v[1]] |= s; vertex_side[v[2]] |= s;
        v = (const uint16_t *)d; s = (uint8_t)(s23 >> 32);
        vertex_side[v[0]] |= s; vertex_side[v[1]] |= s; vertex_side[v[2]] |= s;
        t += 0x80;
        normal += 12;
    }
    memset(triangle_side + count, 0, 8);
}

/* Marks the ends of the edges without a caster on the other side; lists the casters. */
static uint32_t open_edges(uint32_t mesh, uint32_t count)
{
    const uint8_t *triangles = GPTR(MEM32(mesh + 0x274));
    const uint8_t *edges = GPTR(MEM32(mesh + 0x2C0));
    uint32_t casters = 0;
    for (uint32_t base = 0; base < count; base += 8) {
        uint64_t left;
        memcpy(&left, triangle_side + base, 8);
        for (left &= 0x0101010101010101ull; left; left &= left - 1) {
            uint32_t t = base + ((uint32_t)__builtin_ctzll(left) >> 3);
            const uint16_t *v = (const uint16_t *)(triangles + t * 0x20ul);
            for (int k = 0; k < 3; ++k) {
                const uint32_t *sides = (const uint32_t *)(edges + v[3 + k] * 36ul + 0x14);
                uint32_t a = sides[0], b = sides[1], other = b == t ? a : ~0u;
                other = a == t ? b : other;
                if (!(other < count && triangle_side[other] & CASTER)) vertex_side[v[k]] |= OPEN;
            }
            caster[casters++] = t;
        }
    }
    return casters;
}

static inline uint32_t on_outline(uint32_t v)
{
    uint32_t s = vertex_side[v];
    return (s >> 2 | (s & s >> 1)) & 1;
}

typedef struct {
    const uint8_t *triangles;
    uint32_t positions;
    float32x4_t centre, one;
    float range, factor;
    const float *direction;
    uint16_t *front, *back;                       /* new index + 1 of a vertex */
} source;

static inline __attribute__((always_inline)) void add_caster(builder *b, const source *s, uint32_t t, int checked)
{
    const uint16_t *v = (const uint16_t *)(s->triangles + t * 0x20ul);
    uint32_t dark = triangle_side[t] & DARK, first = v[0], last = v[2];
    uint32_t c[3] = {dark ? first : last, v[1], dark ? last : first}, outline[3];
    for (int k = 0; k < 3; ++k) {
        if (s->front[c[k]]) continue;
        s->front[c[k]] = (uint16_t)(b->vertices + 1);
        /* times 1.0: a signalling NaN becomes a quiet one, as in a pass through the x87 */
        add_vertex(b, checked, 0, vmulq_f32(load3(s->positions + c[k] * 12), s->one));
    }
    for (int k = 0; k < 3; ++k) {
        if (s->back[c[k]]) continue;
        s->back[c[k]] = (uint16_t)(b->vertices + 1);
        b->deep = s->direction ? b->shape : *(const uint32_t *)&s->factor;
        add_vertex(b, checked, UP_XY, vmulq_f32(extrude(load3(s->positions + c[k] * 12), s->centre, s->range, s->factor, s->direction), s->one));
    }
    if (checked) {
        take(b, &b->index, INDICES, sub_00409A34);
        take(b, &b->record, RECORDS, sub_00401EFB);
        take(b, &b->plane, RECORDS, sub_0040A583);
    }
    uint32_t f0 = s->front[c[0]] - 1u, f1 = s->front[c[1]] - 1u, f2 = s->front[c[2]] - 1u;
    uint32_t b0 = s->back[c[0]] - 1u, b1 = s->back[c[1]] - 1u, b2 = s->back[c[2]] - 1u;
    uint32_t f[3] = {f0, f1, f2}, e[3] = {b0, b1, b2};
    vector(b->plane.pointer, b->records, 0, 0);
    vector(b->plane.pointer, b->records + 1, UP_XY, 0);
    add_triangle(b, f0, f1, f2, b->shape);
    add_triangle(b, b0, b2, b1, b->shape);
    for (int k = 0; k < 3; ++k) outline[k] = on_outline(c[k]);
    for (int k = 0; k < 3; ++k) {
        int next = k == 2 ? 0 : k + 1;
        if (!(outline[k] & outline[next])) continue;
        vector(b->plane.pointer, b->records, 0, 0);
        vector(b->plane.pointer, b->records + 1, 0, 0);
        add_triangle(b, f[next], f[k], e[k], b->deep);
        add_triangle(b, f[next], e[k], e[next], b->deep);
    }
}
static __attribute__((noinline)) void add_caster_checked(builder *b, const source *s, uint32_t t) { add_caster(b, s, t, 1); }

static void write_back(const builder *b)
{
    MEM32(b->shape + 4) = b->records; MEM32(b->shape + 8) = b->vertices; MEM32(b->shape + 12) = b->indices;
    MEM32(b->record.at + 8) = (uint32_t)b->record.count; MEM32(b->position.at + 8) = (uint32_t)b->position.count;
    MEM32(b->plane.at + 8) = (uint32_t)b->plane.count; MEM32(b->normal.at + 8) = (uint32_t)b->normal.count;
    MEM32(b->index.at + 8) = (uint32_t)b->index.count;
}

static void build(uint32_t shape, source from, uint32_t count)
{
    builder kept = {.shape = shape, .records = MEM32(shape + 4), .vertices = MEM32(shape + 8), .indices = MEM32(shape + 12)};
    kept.record.at = shape + 0x30; kept.position.at = shape + 0x40; kept.plane.at = shape + 0x50;
    kept.normal.at = shape + 0x60; kept.index.at = shape + 0xB0;
    read_list(&kept.record); read_list(&kept.position); read_list(&kept.plane); read_list(&kept.normal); read_list(&kept.index);
    kept.deep = MEM32(g_esp - 52);
    for (uint32_t i = 0; i < count;) {
        int32_t sure = room(&kept.position, VERTICES), more;
        if ((more = room(&kept.normal, VERTICES)) < sure) sure = more;
        if ((more = room(&kept.index, INDICES)) < sure) sure = more;
        if ((more = room(&kept.record, RECORDS)) < sure) sure = more;
        if ((more = room(&kept.plane, RECORDS)) < sure) sure = more;
        if (sure <= 0) { add_caster_checked(&kept, &from, caster[i++]); continue; }
        if ((uint32_t)sure > count - i) sure = (int32_t)(count - i);
        builder b = kept;       /* its address never leaves this loop: the cursors stay in registers */
        for (const uint32_t *t = caster + i, *end = t + sure; t != end; ++t) add_caster(&b, &from, *t, 0);
        i += (uint32_t)sure;
        b.position.count += (int32_t)(b.vertices - kept.vertices);
        b.normal.count += (int32_t)(b.vertices - kept.vertices);
        b.index.count += INDICES * sure; b.record.count += RECORDS * sure; b.plane.count += RECORDS * sure;
        kept = b;
    }
    write_back(&kept);
}

static void impl_004C0A10(void)
{
    uint32_t entry = g_esp, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    uint32_t mesh = MEM32(entry + 4), shape = MEM32(entry + 8), light = MEM32(entry + 12);
    uint32_t vertices = MEM32(mesh + 0xE0), triangles = MEM32(mesh + 0xE4), casters = 0;
    float range = *(const float *)GPTR(light + 0x54);
    const float *direction = NULL;
    float32x4_t centre;

    g_esp = entry - 0x140;
    PUSH32(g_esp, entry - 0x3C);
    g_ecx = LIGHTS;
    RECOMP_CALL(sub_004032C9);
    centre = load3(g_eax);
    if (MEM8(light + 0x8C) & 4) {
        PUSH32(g_esp, entry - 0x130);
        g_ecx = LIGHTS;
        RECOMP_CALL(sub_004099E9);
        direction = GPTR(g_eax);
    }
    memset(vertex_side, 0, vertices < 0x10000 ? vertices : 0x10000);
    if (triangles) {
        classify(mesh, triangles, centre, direction);
        casters = open_edges(mesh, triangles);
    }

    /* the original's allocas: 16-byte aligned */
    g_esp = (g_esp - ((triangles >> 5) * 4 + 4)) & ~15u;
    g_esp = (g_esp - ((triangles >> 5) * 4 + 4)) & ~15u;
    g_esp = (g_esp - ((vertices >> 5) * 4 + 4)) & ~15u;
    g_esp = (g_esp - ((vertices >> 5) * 4 + 4)) & ~15u;
    g_esp = (g_esp - ((vertices >> 5) * 4 + 4)) & ~15u;
    g_esi = shape;
    g_ecx = shape;
    RECOMP_CALL(sub_00409C64);
    PUSH32(g_esp, 0x1BC0E8Cu);
    g_ecx = shape;
    RECOMP_CALL(sub_0040936D);
    g_ecx = shape;
    RECOMP_CALL(sub_00403846);
    vertices = MEM32(mesh + 0xE0);
    g_esp = (g_esp - vertices * 2) & ~15u;
    uint16_t *front = GPTR(g_esp);
    g_esp = (g_esp - vertices * 2) & ~15u;
    uint16_t *back = GPTR(g_esp);
    memset(front, 0, vertices * 2);
    memset(back, 0, vertices * 2);
    if (casters) {
        source from = {GPTR(MEM32(mesh + 0x274)), MEM32(mesh + 0x2B0), centre, vdupq_n_f32(1.0f), range,
                       *(const float *)GPTR(0x87E1998u + MEM32(0x877DFA8u) * 4), direction, front, back};
        __asm__("" : "+w"(from.one));
        build(shape, from, casters);
    }
    g_ecx = shape;
    RECOMP_CALL(sub_00407BC6);
    g_eax = MEM32(HEAP);
    g_esp = entry + 4;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_backedges += triangles * 3 + casters * 6;
    if (__builtin_expect(g_backedges >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
}

void sub_00409287(void)
{
    uint32_t count = MEM32(MEM32(g_esp + 4) + 0xE4);
    if (!cryo_native_on(VA) || busy || count > 0x1000000u) { sub_00409287__lifted(); return; }
    busy = 1;
    if (count + 16 > triangle_room) {
        uint32_t most = count + count / 2 + 1024;
        uint32_t *memory = realloc(caster, most * 5ul);
        if (!memory) { busy = 0; sub_00409287__lifted(); return; }
        caster = memory;
        triangle_side = (uint8_t *)(memory + most);
        triangle_room = most;
    }
    impl_004C0A10();
    busy = 0;
}
