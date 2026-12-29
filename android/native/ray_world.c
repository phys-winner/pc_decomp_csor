/* A segment through the world: 0x5E52F0 thiscall (query, byte skip_flagged), and the walk of one mesh tree, 0x5E5250
 * thiscall (query, node). Also the box test 0x41AE10 (thunk 0x403445) alone.
 *
 * The query collects the instances in the cells of a 16x16 grid, sorts them by the distance of their middle from the start,
 * and tests each: its box, the tree of its first part (boxes down to the leaves), and the oriented boxes of the other parts.
 * What passes goes to the triangle test 0x40236F, a guest call; it moves the end of the query, not the prepared segment at
 * 0x6D6F50. In the lift, each box is copied four times and tested by six calls.
 *
 * The first phase only reads. If it meets a distance that is no ordinary number, everything runs in the lifted body. */
#include "engine_math.h"
#include "engine_sort.h"
#include <string.h>

void sub_00403445__lifted(void);
void sub_005E5250__lifted(void);
void sub_005E52F0__lifted(void);
void sub_0040236F(void);
void sub_0040AE16(void);
void sub_00403445(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

#define FLOATS(va) ((float *)GPTR(va))
enum { SEGMENT = 0x6D6F50, INSTANCE = 1380, PART = 616, INSTANCES = 0x76218C0, CELLS = 0x4ACF420, TYPE_COUNT = 0x1BBFA50, TYPE_FIRST = 0x1BBF654 };

/* The prepared segment: start +4, end +0x10, direction +0x1C, faces turned to it +0x28 (3 at most), their count +0x34,
 * the end of the last test +0x38, bounds +0x48. Faces: 0-2 the low x y z planes of a box, 3-5 the high ones. */
struct segment { float32x4_t start, end, direction, low, high; uint32_t faces; };

/* Not done (0) for coordinates that would spread through the zeros of the plane normals, or a face list of another shape. */
MATH int load_segment(struct segment *s, uint32_t at)
{
    const float *f = FLOATS(at);
    uint32_t count = MEM32(at + 0x34);
    s->start = load_xyz(f + 1);
    s->end = load_xyz(f + 4);
    s->direction = load_xyz(f + 7);
    s->low = load_xyz(f + 18);
    s->high = load_xyz(f + 21);
    if (__builtin_expect(count == 3, 1)) {
        uint32_t x = MEM32(at + 0x28), y = MEM32(at + 0x2C), z = MEM32(at + 0x30);
        if (x > 5 || y > 5 || z > 5) return 0;
        s->faces = (1u << x) | (1u << y) | (1u << z);
    } else {
        s->faces = 0;
        if ((int32_t)count > 3) return 0;
        for (int32_t i = 0; i < (int32_t)count; ++i) {
            uint32_t face = MEM32(at + 0x28 + 4 * i);
            if (face > 5) return 0;
            s->faces |= 1u << face;
        }
    }
    return vmaxvq_f32(vmaxq_f32(vabsq_f32(s->start), vabsq_f32(s->end))) < 1.0e37f;
}

/* Keep single precision for each delta, and double for the quotient. */
MATH int clip_axis(const struct segment *s, int face, int axis, float plane, float *along)
{
    if (!(s->faces & (1u << face))) return 1;
    double from = s->start[axis] - plane;
    if (face < 3) from = -from;
    if (from > 0.0) {
        double to = s->end[axis] - plane;
        if (face < 3) to = -to;
        if (to > 0.0) return 0;
        float t = (float)(from / (from - to));
        if (!(t < *along)) *along = t;
    }
    return 1;
}

/* 0x41AE10 for a box that lies at low, high. -1: not done, nothing written. */
MATH int segment_meets_box(const struct segment *s, uint32_t at, float32x4_t low, float32x4_t high)
{
    float along = 0.0f;
    float32x4_t p;
    if (!(vmaxvq_f32(vmaxq_f32(vabsq_f32(low), vabsq_f32(high))) < 1.0e37f)) return -1;
    if (!vminvq_u32(vandq_u32(vcgeq_f32(high, s->low), vcleq_f32(low, s->high)))) return 0;
    /* Each face is visited at most once. Keep the bit order and the
     * float deltas, but avoid the indirect branch for each plane. */
    if (!clip_axis(s, 0, 0, low[0], &along) || !clip_axis(s, 1, 1, low[1], &along) ||
        !clip_axis(s, 2, 2, low[2], &along) || !clip_axis(s, 3, 0, high[0], &along) ||
        !clip_axis(s, 4, 1, high[1], &along) || !clip_axis(s, 5, 2, high[2], &along)) return 0;
    along = (float)((double)along + 9.999999747378752e-06);
    *FLOATS(at + 0x38) = along;
    p = vaddq_f32(s->start, vmulq_n_f32(s->direction, along));
    return !vmaxvq_u32(vorrq_u32(vcgtq_f32(low, p), vcltq_f32(high, p)));
}

/* The same through the original, for what the fast path leaves out: the moved box goes to the guest stack. */
static __attribute__((noinline, cold)) int ask_original(float32x4_t low, float32x4_t high)
{
    uint32_t sp = g_esp;
    g_esp = sp - 32;
    store_xyz(FLOATS(g_esp), low);
    store_xyz(FLOATS(g_esp + 12), high);
    PUSH32(g_esp, g_esp);
    g_ecx = SEGMENT;
    RECOMP_CALL(sub_00403445);
    g_esp = sp;
    return LO8(g_eax) != 0;
}

struct query { uint32_t at; struct segment segment; int ready; };

MATH int query_meets_box(struct query *q, uint32_t box)
{
    float32x4_t origin = load_xyz(FLOATS(q->at + 0x60)), low = vaddq_f32(load_xyz(FLOATS(box)), origin), high = vaddq_f32(load_xyz(FLOATS(box + 12)), origin);
    int meets = q->ready ? segment_meets_box(&q->segment, SEGMENT, low, high) : -1;
    return __builtin_expect(meets < 0, 0) ? ask_original(low, high) : meets;
}

static void test_triangles(struct query *q, uint32_t leaf)
{
    PUSH32(g_esp, leaf);
    g_ecx = q->at;
    RECOMP_CALL(sub_0040236F);
    q->ready = load_segment(&q->segment, SEGMENT);
}

static void walk(struct query *q, uint32_t node)
{
    uint32_t sp = g_esp;
    if (MEM32(node + 0x84) & 1) {
        if (MEM32(node + 0x44)) { g_esp = sp - 0x20; test_triangles(q, node); }
    } else {
        g_esp = sp - 0x30;                      /* the frame, the argument and the return address of the original */
        for (int i = 0; i < 8; ++i) {
            uint32_t child = MEM32(node + 4 * i);
            if (child && query_meets_box(q, child + 0x24)) walk(q, child);
        }
    }
    g_esp = sp;
}

/* The oriented box of a part: its own box, its rotation, the origin of the instance plus its own. */
static int query_meets_part(struct query *q, uint32_t part, uint32_t frame)
{
    float32x4_t origin = vaddq_f32(load_xyz(FLOATS(part + 0x150)), load_xyz(FLOATS(q->at + 0x60)));
    uint32_t box = frame - 0xC4;
    int meets = segment_meets_oriented(FLOATS(part + 0x9C), FLOATS(part + 0x18C), origin, FLOATS(SEGMENT + 4), FLOATS(SEGMENT + 0x10));
    if (__builtin_expect(meets >= 0, 1)) return meets;
    memcpy(GPTR(box), GPTR(part + 0x9C), 24);
    memcpy(GPTR(box + 24), GPTR(part + 0x18C), 36);
    store_xyz(FLOATS(box + 60), origin);
    PUSH32(g_esp, box);
    g_ecx = SEGMENT;
    RECOMP_CALL(sub_0040AE16);
    return LO8(g_eax) != 0;
}

/* Instances near the segment as {index, distance} pairs. -1: a distance is no ordinary number. */
static int collect(uint32_t query, int skip_flagged, uint32_t list, uint32_t most)
{
    uint32_t found = 0;
    int kind24 = MEM32(query + 0x58) == 24;
    float32x4_t start = load_xyz(FLOATS(query + 0x38));
    for (int32_t y = (int32_t)MEM32(query + 0x7C), y1 = (int32_t)MEM32(query + 0x84); y <= y1; ++y) {
        if (y < 0 || y > 15) continue;
        for (int32_t x = (int32_t)MEM32(query + 0x78), x1 = (int32_t)MEM32(query + 0x80); x <= x1; ++x) {
            uint32_t cell = 32u * (uint32_t)(16 * y + x), items;
            if (x < 0 || x > 15) continue;
            items = MEM32(CELLS + cell);
            for (int32_t i = 0, n = (int32_t)MEM32(CELLS + 8 + cell); i < n; ++i, items += 0x2C) {
                uint32_t type, first;
                if (MEM16(items) != 1) continue;
                type = 4u * (uint32_t)(int32_t)(int16_t)MEM16(items + 2);
                first = MEM32(TYPE_FIRST + type);
                for (int32_t k = 0, count = (int32_t)MEM32(TYPE_COUNT + type); k < count; ++k) {
                    uint32_t index = first + (uint32_t)k, instance = MEM32(INSTANCES) + index * INSTANCE;
                    float32x4_t middle;
                    float distance;
                    if (MEM8(instance + 0x10D) || (kind24 && !(MEM32(instance + 0x54) & 0x200)) || (skip_flagged && MEM32(instance + 0x54) & 0x10000)) continue;
                    middle = vmulq_n_f32(vaddq_f32(load_xyz(FLOATS(instance + 0x2C8)), load_xyz(FLOATS(instance + 0x2BC))), 0.5f);
                    middle = vsubq_f32(vsubq_f32(start, middle), load_xyz(FLOATS(instance + 0xEC)));
                    distance = sqrtf(dot_xyz(middle, middle));
                    if (!(distance < 0x1p30f) || found >= most) return -1;
                    MEM32(list + 8 * found) = index;
                    *FLOATS(list + 8 * found + 4) = distance;
                    ++found;
                }
            }
        }
    }
    return (int)found;
}

static int impl_005E52F0(void)
{
    uint32_t entry = g_esp, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp, most = MEM32(0x76218C8u), list;
    struct query q;
    int count;
    if (most > 0x10000u) return 0;
    q.at = g_ecx;
    /* push ebp, 0xC0 bytes, three registers, then __alloca_probe_16 */
    list = (entry - 4 - 0xC0 - 12 - 8 * most) & ~15u;
    count = collect(q.at, MEM8(entry + 4) != 0, list, most);
    if (count < 0 || !load_segment(&q.segment, SEGMENT)) return 0;
    q.ready = 1;
    engine_sort(GPTR(list), (uint32_t)count, 8, KEY_FLOAT, 4);
    g_esp = list;
    for (int i = 0; i < count; ++i) {
        uint32_t instance = MEM32(INSTANCES) + MEM32(list + 8 * (uint32_t)i) * INSTANCE;
        store_xyz(FLOATS(q.at + 0x60), load_xyz(FLOATS(instance + 0xEC)));
        if (!query_meets_box(&q, instance + 0x2BC)) continue;
        g_esp = list - 8;
        walk(&q, instance + 0x298);
        g_esp = list;
        for (int32_t j = 1; j < (int32_t)MEM32(instance + 0x240); ++j) {
            uint32_t part = MEM32(instance + 0x238) + PART * (uint32_t)j;
            if (MEM32(part + 0x64) && query_meets_part(&q, part, entry)) test_triangles(&q, MEM32(instance + 0x238) + PART * (uint32_t)j + 0x78);
        }
    }
    g_esp = entry + 8;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_backedges += (uint32_t)count;
    if (__builtin_expect(g_backedges >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
    return 1;
}

void sub_005E52F0(void)
{
    if (!cryo_native_on(0x005E52F0u) || !impl_005E52F0()) sub_005E52F0__lifted();
}

void sub_005E5250(void)
{
    uint32_t entry = g_esp;
    struct query q;
    if (!cryo_native_on(0x005E5250u) || !load_segment(&q.segment, SEGMENT)) { sub_005E5250__lifted(); return; }
    q.at = g_ecx;
    q.ready = 1;
    walk(&q, MEM32(entry + 4));
    g_esp = entry + 8;
}

void sub_00403445(void)
{
    struct segment s;
    uint32_t box = MEM32(g_esp + 4);
    int meets = -1;
    if (cryo_native_on(0x00403445u) && load_segment(&s, g_ecx)) meets = segment_meets_box(&s, g_ecx, load_xyz(FLOATS(box)), load_xyz(FLOATS(box + 12)));
    if (meets < 0) { sub_00403445__lifted(); return; }
    SET_LO8(g_eax, meets);
    g_esp += 8;
}
