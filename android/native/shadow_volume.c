/* Stencil shadow volume of a level model, body 0x4BE850 (thunk 0x409561): cdecl (model, shape, list, light, float scale).
 * The game calls it for every light and every model that the light reaches, in every frame, also when nothing moves.
 *
 * model: +0x44 vertices, +0x48 faces, +0xEC origin, +0x188 positions, +0x190 faces (0x34 bytes: 4 vertex indices of 16 bits, 4 edges at
 *        +8, the facing in the sign of +0x24), +0x1B8 edges (0x20 bytes, the two faces at +0x14, +0x18)
 * list:  {pointer, capacity, count} of 16-bit face numbers, the faces that throw the shadow
 * light: +0 place, +0x30 direction (flag 4 at +0x8C), +0x54 range
 * shape: {pointer, capacity, count} lists at +0x30 records, +0x40 positions, +0x50 (one vector per record), +0x60 normals,
 *        +0xB0 indices, +0x228 face numbers; cursors at +4 records, +8 vertices, +0xC indices
 *
 * 1. A vertex of a listed face is written twice, in place and pushed away from the light.
 * 2. Front and back cap of the face (one triangle each, or two for a face with four different neighbours in the ring of its corners).
 * 3. A quad for every edge whose other face is not in the list.
 *
 * Here the lists are written through host pointers. The guest runs only when a list has to grow, at the stack pointer of the original.
 * The bit sets of the original (0xB8F4CC faces, 0xB8F4EC and 0xB8F4FC vertices) end up with the same contents.
 * A record has four words, the original never writes the fourth on purpose: it copies what lies in the dead stack there. For the two caps
 * of a triangle that is the register esi (shape + 0x50), for all others the word at esp-52, left by the last push away from the light or
 * by the last growth. It is kept here too, so that a comparison of whole lists holds.
 *
 * Float steps: a - b, a * b, a / b and sqrt of floats in double, rounded to float at once, equal the float operation. The sum of three
 * products stays in double as in the lift.
 *
 * CRYO_NATIVE=004013C5,00409561 turns the kernel off (the first address is off by default, a list replaces that). CRYO_NATIVE_VERIFY=00409561
 * runs the lifted body after it on the same input and compares the whole shape and the bit sets: log lines "[shadow-volume]".
 *
 * The first version of this file (gen32) was taken out because it differed in every call: it read the fourth word of a record from a stack
 * that it had not written like the original, and it turned the back cap of a face with four corners the wrong way round. */
#include "native_rt.h"
#include <arm_neon.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define VA 0x00409561u
#define HEAP 0x1BC0E9Cu
#define REVERSED 0xB8F4BCu

void sub_00409561__lifted(void);
void sub_004045E3(void);
void sub_00409C64(void);
void sub_0040936D(void);
void sub_00403846(void);
void sub_00407BC6(void);
void sub_0040A583(void);
void sub_00409A34(void);
void sub_00401EFB(void);
void void_log(const char *fmt, ...);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

static uint16_t in_place[0x10000], pushed[0x10000];     /* the two places of a vertex in the shape: 16 bits, as in the original */
static int busy;                    /* a guest call may hand the machine to another guest thread */

typedef struct { uint32_t at, pointer; int32_t capacity, count; } list;

static inline void read_list(list *l)
{
    l->pointer = MEM32(l->at); l->capacity = (int32_t)MEM32(l->at + 4); l->count = (int32_t)MEM32(l->at + 8);
}

typedef struct {
    uint32_t shape, records, vertices, indices;     /* cursors */
    list record, position, plane, normal, index, face;
    uint32_t deep;                                  /* what the original leaves at esp-52 */
} builder;
enum { VERTICES = 8, INDICES = 36, RECORDS = 12 };  /* the most that one face reserves */

typedef struct {
    const uint8_t *faces, *positions, *edges;
    const uint32_t *listed;                         /* bits */
    uint32_t *front, *back;                         /* bits */
    float32x4_t origin, light;
    float range, factor;
    const float *direction;
    uint32_t deep, cap;                             /* the word at esp-52 after a push away from the light; the register at a cap of a triangle */
    int reversed;
} source;

/* The ends of the lists. */
typedef struct {
    uint8_t *position, *normal, *record, *plane;
    uint32_t *index, *face;
    uint32_t vertices;
    int32_t reserved;                               /* records; three times as many indices */
    uint32x4_t next;                                /* the next record: 3, address of its indices, cursor of its indices, copy of the dead stack */
} out;

static inline void open_lists(const builder *b, out *o)
{
    o->position = (uint8_t *)GPTR(b->position.pointer) + b->vertices * 12ul;
    o->normal = (uint8_t *)GPTR(b->normal.pointer) + b->vertices * 12ul;
    o->record = (uint8_t *)GPTR(b->record.pointer) + b->records * 16ul;
    o->plane = (uint8_t *)GPTR(b->plane.pointer) + b->records * 12ul;
    o->index = (uint32_t *)GPTR(b->index.pointer) + b->indices;
    o->face = (uint32_t *)GPTR(b->face.pointer) + b->records;
    o->vertices = b->vertices;
    o->reserved = 0;
    o->next = (uint32x4_t){3, b->index.pointer + b->indices * 4, b->indices, b->deep};
}
static inline void close_lists(builder *b, const out *o)
{
    b->vertices = o->vertices;
    b->indices = vgetq_lane_u32(o->next, 2);
    b->records = (uint32_t)((o->record - (uint8_t *)GPTR(b->record.pointer)) >> 4);
    b->deep = vgetq_lane_u32(o->next, 3);
}

static __attribute__((noinline)) void grow(builder *b, out *o, list *l, uint32_t n, recomp_func_t reserve)
{
    close_lists(b, o);
    MEM32(b->shape + 4) = b->records; MEM32(b->shape + 8) = b->vertices; MEM32(b->shape + 12) = b->indices;
    MEM32(l->at + 8) = (uint32_t)l->count;
    MEM32(g_esp - 52) = b->deep;
    g_ecx = l->at;
    PUSH32(g_esp, n);
    RECOMP_CALL(reserve);
    b->deep = MEM32(g_esp - 52);
    read_list(l);
    open_lists(b, o);
}
static inline __attribute__((always_inline)) void take(builder *b, out *o, list *l, int32_t n, recomp_func_t reserve)
{
    if ((int32_t)((uint32_t)l->count + (uint32_t)n) < l->capacity) l->count += n;
    else grow(b, o, l, (uint32_t)n, reserve);
}
/* How many times n more elements surely fit without a growth. */
static inline int32_t room(const list *l, int32_t n)
{
    return l->count >= 0 && l->capacity > l->count ? (l->capacity - 1 - l->count) / n : 0;
}

static inline float32x4_t load3(const void *p)
{
    return vld1q_lane_f32((const float *)p + 2, vcombine_f32(vld1_f32(p), vdup_n_f32(0)), 2);
}

/* 0x4BD690, 0x4BD130: the point pushed away from the light to its range times the engine's factor. */
static inline float32x4_t extrude(float32x4_t point, const source *s)
{
    float32x4_t d = vsubq_f32(point, s->light);
    float64x2_t xy = vcvt_f64_f32(vget_low_f32(d));
    double z = (double)vgetq_lane_f32(d, 2);
    float length = sqrtf((float)(vaddvq_f64(vmulq_f64(xy, xy)) + z * z));
    if (__builtin_expect(s->direction != NULL, 0)) {
        float rest = s->range - length;
        if (rest < 0.0f) rest = 0.0f;
        return vaddq_f32(point, vmulq_n_f32(vmulq_n_f32(load3(s->direction), rest), s->factor));
    }
    if (s->range < length) return point;
    return vaddq_f32(s->light, vmulq_n_f32(vmulq_n_f32(vdivq_f32(d, vdupq_n_f32(length)), s->range), s->factor));
}

static inline __attribute__((always_inline)) void add_vertex(builder *b, out *o, int checked, uint64_t normal_xy, float32x4_t position)
{
    if (checked) {
        take(b, o, &b->normal, 1, sub_0040A583);
        take(b, o, &b->position, 1, sub_0040A583);
    }
    memcpy(o->normal, &normal_xy, 8);
    memset(o->normal + 8, 0, 4);
    vst1_f32((float *)o->position, vget_low_f32(position));
    vst1q_lane_f32((float *)(o->position + 8), position, 2);
    o->normal += 12;
    o->position += 12;
    ++o->vertices;
}
static inline __attribute__((always_inline)) void add_triangle(out *o, uint32_t i, uint32_t j, uint32_t k)
{
    o->index[0] = i; o->index[1] = j; o->index[2] = k;
    o->index += 3;
    vst1q_u32((uint32_t *)o->record, o->next);
    o->record += 16;
    o->next = vaddq_u32(o->next, (uint32x4_t){0, 12, 3, 0});
}

static inline int has(const uint32_t *bits, uint32_t i) { return bits[i >> 5] >> (i & 31) & 1; }

/* b only if checked */
static inline __attribute__((always_inline)) void add_face(builder *b, out *o, const source *s, uint32_t face, const uint8_t *f, const uint32_t n,
                                                           int reversed, int checked)
{
    const uint16_t *v = (const uint16_t *)f;
    const uint32_t *e = (const uint32_t *)(f + 8);
    uint32_t c[4], edge[4], fresh = 0;
    for (uint32_t k = 0; k < n; ++k) {
        c[k] = v[reversed ? n - 1 - k : k];
        edge[k] = e[reversed ? (2 * n - 2 - k) % n : k];
    }
    /* x and y of (0, 1, 0), or of (0, 0, 0) for a face with the sign */
    uint64_t up = (uint64_t)(~*(const uint32_t *)(f + 0x24) >> 31) * 0x3F80000000000000ull;

    /* The two bit sets of vertices are always equal between two faces: what is new to the first is new to the second. */
    for (uint32_t k = 0; k < n; ++k) {
        uint32_t *word = s->front + (c[k] >> 5), bit = 1u << (c[k] & 31), old = *word;
        if (old & bit) continue;
        *word = old | bit;
        fresh |= 1u << k;
        in_place[c[k]] = (uint16_t)o->vertices;
        add_vertex(b, o, checked, 0, vaddq_f32(s->origin, load3(s->positions + c[k] * 12ul)));
    }
    if (fresh) {
        for (uint32_t k = 0; k < n; ++k) {
            if (!(fresh >> k & 1)) continue;
            s->back[c[k] >> 5] |= 1u << (c[k] & 31);
            pushed[c[k]] = (uint16_t)o->vertices;
            o->next = vsetq_lane_u32(s->deep, o->next, 3);
            add_vertex(b, o, checked, up, extrude(vaddq_f32(load3(s->positions + c[k] * 12ul), s->origin), s));
        }
    }

    if (checked) {
        take(b, o, &b->index, 12 * (int32_t)n - 12, sub_00409A34);
        take(b, o, &b->record, 4 * (int32_t)n - 4, sub_00401EFB);
        take(b, o, &b->face, 4 * (int32_t)n - 4, sub_00409A34);
        take(b, o, &b->plane, 4 * (int32_t)n - 4, sub_0040A583);
    } else o->reserved += 4 * (int32_t)n - 4;
    uint32_t p[4], a[4];
    for (uint32_t k = 0; k < n; ++k) { p[k] = in_place[c[k]]; a[k] = pushed[c[k]]; }

    if (n == 4) {
        uint64_t caps[6] = {0, 0, 0, up, 0, up >> 32};       /* two times (0, 0, 0), two times (0, up, 0) */
        memcpy(o->plane, caps, 48);
        o->plane += 48;
        o->face[0] = o->face[1] = o->face[2] = o->face[3] = face;
        o->face += 4;
        add_triangle(o, p[0], p[1], p[2]);
        add_triangle(o, p[0], p[2], p[3]);
        add_triangle(o, a[3], a[2], a[1]);
        add_triangle(o, a[3], a[1], a[0]);
    } else {
        uint64_t caps[3] = {0, 0, up >> 32};
        uint32_t deep = vgetq_lane_u32(o->next, 3);
        memcpy(o->plane, caps, 24);
        o->plane += 24;
        o->face[0] = o->face[1] = face;
        o->face += 2;
        o->next = vsetq_lane_u32(s->cap, o->next, 3);
        add_triangle(o, p[0], p[1], p[2]);
        add_triangle(o, a[0], a[2], a[1]);
        o->next = vsetq_lane_u32(deep, o->next, 3);
    }
    for (uint32_t k = 0; k < n; ++k) {
        const uint32_t *sides = (const uint32_t *)(s->edges + edge[k] * 32ul + 0x14);
        uint32_t one = sides[0], two = sides[1], other = one == face ? two : two == face ? one : ~0u, next = k + 1 == n ? 0 : k + 1;
        if ((int32_t)other >= 0 && has(s->listed, other)) continue;
        memset(o->plane, 0, 24);
        o->plane += 24;
        o->face[0] = o->face[1] = face;
        o->face += 2;
        add_triangle(o, p[next], p[k], a[k]);
        add_triangle(o, p[next], a[k], a[next]);
    }
}

static inline __attribute__((always_inline)) uint32_t corners(const uint8_t *f)
{
    const uint16_t *v = (const uint16_t *)f;
    return 3u + ((v[2] != v[3]) & (v[0] != v[3]) & (v[0] != v[1]) & (v[1] != v[2]));
}
static __attribute__((noinline)) void add_face_checked(builder *b, const source *s, uint32_t face)
{
    const uint8_t *f = s->faces + face * 52ul;
    out o;
    open_lists(b, &o);
    if (corners(f) == 4) add_face(b, &o, s, face, f, 4, s->reversed, 1);
    else add_face(b, &o, s, face, f, 3, s->reversed, 1);
    close_lists(b, &o);
}
/* The lists have room for all of these faces. */
static inline __attribute__((always_inline)) void add_faces(builder *b, const source *from, const uint16_t *at, const uint16_t *end, int reversed)
{
    const source s = *from;         /* these two stay in registers: their address never leaves this function */
    out o;
    uint32_t vertices = b->vertices;
    open_lists(b, &o);
    for (; at != end; ++at) {
        const uint8_t *f = s.faces + *at * 52ul;
        if (__builtin_expect(corners(f) == 4, 1)) add_face(NULL, &o, &s, *at, f, 4, reversed, 0);
        else add_face(NULL, &o, &s, *at, f, 3, reversed, 0);
    }
    close_lists(b, &o);
    b->position.count += (int32_t)(b->vertices - vertices);
    b->normal.count += (int32_t)(b->vertices - vertices);
    b->index.count += 3 * o.reserved;
    b->record.count += o.reserved; b->face.count += o.reserved; b->plane.count += o.reserved;
}
static __attribute__((noinline)) void add_faces_forward(builder *b, const source *s, const uint16_t *at, const uint16_t *end) { add_faces(b, s, at, end, 0); }
static __attribute__((noinline)) void add_faces_reversed(builder *b, const source *s, const uint16_t *at, const uint16_t *end) { add_faces(b, s, at, end, 1); }

static void write_back(const builder *b)
{
    MEM32(b->shape + 4) = b->records; MEM32(b->shape + 8) = b->vertices; MEM32(b->shape + 12) = b->indices;
    MEM32(b->record.at + 8) = (uint32_t)b->record.count; MEM32(b->position.at + 8) = (uint32_t)b->position.count;
    MEM32(b->plane.at + 8) = (uint32_t)b->plane.count; MEM32(b->normal.at + 8) = (uint32_t)b->normal.count;
    MEM32(b->index.at + 8) = (uint32_t)b->index.count; MEM32(b->face.at + 8) = (uint32_t)b->face.count;
}

static void build(uint32_t shape, const source *s, const uint16_t *numbers, uint32_t count)
{
    builder b = {.shape = shape, .records = MEM32(shape + 4), .vertices = MEM32(shape + 8), .indices = MEM32(shape + 12)};
    b.record.at = shape + 0x30; b.position.at = shape + 0x40; b.plane.at = shape + 0x50;
    b.normal.at = shape + 0x60; b.index.at = shape + 0xB0; b.face.at = shape + 0x228;
    read_list(&b.record); read_list(&b.position); read_list(&b.plane); read_list(&b.normal); read_list(&b.index); read_list(&b.face);
    b.deep = MEM32(g_esp - 52);
    for (uint32_t i = 0; i < count;) {
        int32_t sure = room(&b.position, VERTICES), more;
        if ((more = room(&b.normal, VERTICES)) < sure) sure = more;
        if ((more = room(&b.index, INDICES)) < sure) sure = more;
        if ((more = room(&b.record, RECORDS)) < sure) sure = more;
        if ((more = room(&b.face, RECORDS)) < sure) sure = more;
        if ((more = room(&b.plane, RECORDS)) < sure) sure = more;
        if (sure <= 0) { add_face_checked(&b, s, numbers[i++]); continue; }
        if ((uint32_t)sure > count - i) sure = (int32_t)(count - i);
        (__builtin_expect(s->reversed, 0) ? add_faces_reversed : add_faces_forward)(&b, s, numbers + i, numbers + i + sure);
        i += (uint32_t)sure;
    }
    write_back(&b);
}

/* 0 if a bit set has no memory: then nothing was changed that the lifted body does not set again. */
static int impl_004BE850(void)
{
    uint32_t entry = g_esp, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    uint32_t model = MEM32(entry + 4), shape = MEM32(entry + 8), faces = MEM32(entry + 12), light = MEM32(entry + 16);
    uint32_t vertices = MEM32(model + 0x44), all = MEM32(model + 0x48);

    g_esp = entry - 0x114;
    PUSH32(g_esp, vertices);
    PUSH32(g_esp, all);
    RECOMP_CALL(sub_004045E3);
    g_esp = entry - 0x114;
    uint32_t listed = MEM32(0xB8F4CCu), front = MEM32(0xB8F4ECu), back = MEM32(0xB8F4FCu);
    if (!listed || !front || !back) { g_esp = entry; g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0; return 0; }
    memset(GPTR(listed), 0, (all >> 5) * 4ul + 4);
    memset(GPTR(front), 0, (vertices >> 5) * 4ul + 4);
    memset(GPTR(back), 0, (vertices >> 5) * 4ul + 4);
    int reversed = MEM8(REVERSED) != 0;

    /* the original's allocas for the two maps of the vertices: 16-byte aligned */
    g_esp = (g_esp - vertices * 2) & ~15u;
    g_esp = (g_esp - vertices * 2) & ~15u;
    g_ebx = shape; g_esi = model; g_edi = 0;
    g_ecx = shape;
    RECOMP_CALL(sub_00409C64);
    PUSH32(g_esp, 0x1BC0E8Cu);
    g_ecx = shape;
    RECOMP_CALL(sub_0040936D);
    g_ecx = shape;
    RECOMP_CALL(sub_00403846);

    int32_t count = (int32_t)MEM32(faces + 8);
    if (count > 0) {
        const uint16_t *numbers = GPTR(MEM32(faces));
        uint32_t *bits = GPTR(listed);
        for (int32_t i = 0; i < count; ++i) bits[numbers[i] >> 5] |= 1u << (numbers[i] & 31);
        source from = {
            .faces = GPTR(MEM32(model + 0x190)), .positions = GPTR(MEM32(model + 0x188)), .edges = GPTR(MEM32(model + 0x1B8)),
            .listed = bits, .front = GPTR(front), .back = GPTR(back),
            .origin = load3(GPTR(model + 0xEC)), .light = load3(GPTR(light)),
            .range = *(const float *)GPTR(light + 0x54) * *(const float *)GPTR(entry + 20),
            .factor = *(const float *)GPTR(0x87E1998u + MEM32(0x877DFA8u) * 4),
            .direction = MEM8(light + 0x8C) & 4 ? GPTR(light + 0x30) : NULL, .cap = shape + 0x50, .reversed = reversed,
        };
        from.deep = from.direction ? model : *(const uint32_t *)&from.factor;
        build(shape, &from, numbers, (uint32_t)count);
    }
    g_ecx = shape;
    RECOMP_CALL(sub_00407BC6);
    MEM8(REVERSED) = 0;
    g_eax = MEM32(HEAP);
    g_esp = entry + 4;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    if (count > 0) g_backedges += (uint32_t)count * 16;
    if (__builtin_expect(g_backedges >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
    return 1;
}

/* CRYO_NATIVE_VERIFY=00409561: the lifted body after the kernel, on the same input; the game goes on with what the lifted body left.
 * The fourth word of a record depends on the memory of the lists that grew: it is compared only if none did. A list that was filled up to its
 * last element by the first run grows in the second (only possible for a list that was empty before): such a call is counted, not compared. */
enum { SHAPE_WORDS = 0x2E4 / 4, KINDS = 9 };
static const struct { uint16_t at, bytes, cursor; const char *name; } parts[KINDS - 3] = {
    {0x30, 16, 4, "record"}, {0x40, 12, 8, "position"}, {0x50, 12, 4, "plane"}, {0x60, 12, 8, "normal"}, {0xB0, 4, 12, "index"}, {0x228, 4, 4, "face"}};
static const uint32_t sets[3] = {0xB8F4CCu, 0xB8F4ECu, 0xB8F4FCu};

static const uint32_t *part(int k, uint32_t shape, uint32_t model, size_t *words)
{
    if (k < KINDS - 3) { *words = (size_t)MEM32(shape + parts[k].cursor) * parts[k].bytes / 4; return GPTR(MEM32(shape + parts[k].at)); }
    *words = (MEM32(model + (k == KINDS - 3 ? 0x48 : 0x44)) >> 5) + 1;
    return GPTR(MEM32(sets[k - (KINDS - 3)]));
}
static uint32_t capacities(uint32_t shape)
{
    uint32_t sum = 0;
    for (int k = 0; k < KINDS - 3; ++k) sum = sum * 31 + MEM32(shape + parts[k].at + 4);
    return sum;
}
static int same_word(uint32_t a, uint32_t b) { return a == b || ((a & 0x7FFFFFFFu) > 0x7F800000u && (b & 0x7FFFFFFFu) > 0x7F800000u); }

static int verified(void)
{
    static uint32_t *kept, calls, wrong, padding, empty, again;
    static size_t room_now;
    static uint64_t faces, records;
    static CryoNativeState before, after, lifted;
    uint32_t model = MEM32(g_esp + 4), shape = MEM32(g_esp + 8), listed = MEM32(MEM32(g_esp + 12) + 8), light = MEM32(g_esp + 16);
    uint32_t capacity = capacities(shape), reversed = MEM8(REVERSED), own[SHAPE_WORDS];
    size_t words[KINDS], all = 0;

    cryo_native_state_save(&before);
    if (!impl_004BE850()) return 0;
    cryo_native_state_save(&after);
    memcpy(own, GPTR(shape), sizeof own);
    for (int k = 0; k < KINDS; ++k) { part(k, shape, model, &words[k]); all += words[k]; }
    if (all > room_now) {
        uint32_t *more = realloc(kept, all * 8);
        if (!more) return 1;
        kept = more;
        room_now = all * 2;
    }
    for (size_t k = 0, at = 0; k < KINDS; at += words[k++]) memcpy(kept + at, part((int)k, shape, model, &words[k]), words[k] * 4);

    uint32_t capacity_after = capacities(shape);
    int grown = capacity != capacity_after, bad = 0;
    cryo_native_state_restore(&before);
    MEM8(REVERSED) = (uint8_t)reversed;
    sub_00409561__lifted();
    cryo_native_state_save(&lifted);
    if (capacity_after != capacities(shape)) { ++again; return 1; }
    ++calls; faces += (int32_t)listed > 0 ? listed : 0; records += own[1]; empty += (int32_t)listed <= 0;
    if (after.eax != lifted.eax || after.esp != lifted.esp || after.ebx != lifted.ebx || after.esi != lifted.esi || after.edi != lifted.edi ||
        after.ebp != lifted.ebp || after.fp_top != lifted.fp_top || MEM8(REVERSED)) {
        bad = 1;
        if (wrong < 20) void_log("[shadow-volume] call %u: registers, eax %x esp %x, lifted eax %x esp %x", calls, after.eax, after.esp, lifted.eax, lifted.esp);
    }
    for (int i = 0; i < SHAPE_WORDS && !bad; ++i) {
        uint32_t now = MEM32(shape + i * 4);
        if (own[i] == now) continue;
        bad = 1;
        if (wrong < 20) void_log("[shadow-volume] call %u: shape +%x is %x, lifted %x (model %x, light %x, %u listed)", calls, i * 4, own[i], now, model, light, listed);
    }
    for (size_t k = 0, at = 0; k < KINDS && !bad; at += words[k++]) {
        size_t same;
        const uint32_t *now = part((int)k, shape, model, &same);
        for (size_t i = 0; i < words[k] && !bad; ++i) {
            if (same_word(kept[at + i], now[i])) continue;
            if (k == 0 && i % 4 == 3) { padding += !grown; continue; }
            bad = 1;
            if (wrong < 20) void_log("[shadow-volume] call %u: %s word %u of %u is %08x, lifted %08x (model %x, light %x, %u listed, reversed %u)", calls,
                                     k < KINDS - 3 ? parts[k].name : "bit set", (unsigned)i, (unsigned)words[k], kept[at + i], now[i], model, light, listed, reversed);
        }
    }
    wrong += (uint32_t)bad;
    if (calls == 1 || calls % 2000 == 0)
        void_log("[shadow-volume] verify calls=%u mismatch=%u padding=%u empty=%u skipped=%u faces=%llu triangles=%llu", calls, wrong, padding, empty, again,
                 (unsigned long long)faces, (unsigned long long)records);
    return 1;
}

void sub_00409561(void)
{
    if (!cryo_native_on(VA) || busy) { sub_00409561__lifted(); return; }
    busy = 1;
    int done = __builtin_expect(cryo_native_verify(VA), 0) ? verified() : impl_004BE850();
    busy = 0;
    if (!done) sub_00409561__lifted();
}
