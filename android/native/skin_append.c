/* Native mesh append (guest 0x0049C690 via thunk sub_00409EB7), cdecl
 * (builder, mesh, colour, with_basis, scale).
 *
 * The engine rebuilds every CPU-skinned model into growable arrays for each
 * pass that draws it: ~100k vertices per frame with one enemy in view, 26 % of
 * the main thread in the lifted form (SM7150, gen90). Each vertex went through
 * nine append calls.
 *
 * Ground truth is the lifted C: x87 values are double and round to float at
 * each fstp dword, so the arithmetic here is double without fused operations.
 * An append that does not fit goes to the guest's own append, which keeps the
 * growth steps, the heap calls and the heap statistics unchanged.
 * CRYO_NATIVE=004013C5,0049C690 selects the old per-append capacity
 * checks. Disabling 00409EB7 instead selects the original lifted code.
 *
 * Not every triangle names vertices of its mesh: one mesh of the first level has
 * vertex 2064 in a mesh of 84. The original marks such a vertex in its own stack
 * frame, above its alloca'd table, and appends whatever lies behind the vertex
 * arrays. Until b72 the mark in the native version went into a
 * block of somebody else: the crashes of the RenderThread after a load (a freed
 * or used pointer that is a small number, tombstones 17-21 of 2026-12-23). A
 * triangle with such a corner is left out.
 */
#include <arm_neon.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "native_rt.h"
#pragma STDC FP_CONTRACT OFF

/* RECOMP_CALL publishes these; lifted bodies keep them as locals. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

extern void sub_00409EB7__lifted(void);
extern void sub_0040B145(void);   /* append 4 bytes */
extern void sub_00405560(void);   /* append 8 bytes */
extern void sub_004044C6(void);   /* append 12 bytes */

/* Guest array {data, capacity, count}; the count lives here between the guest calls. */
typedef struct { uint32_t va, size; int32_t cap, count; uint8_t *data; } array;

static void array_load(array *a)
{
    a->data = (uint8_t *)GPTR(MEM32(a->va));
    a->cap = (int32_t)MEM32(a->va + 4);
    a->count = (int32_t)MEM32(a->va + 8);
}

static __attribute__((noinline)) void append_guest(array *a, const void *value)
{
    uint32_t top = g_esp;
    g_esp -= 16;
    uint32_t temp = g_esp;
    memcpy(GPTR(temp), value, a->size);
    MEM32(a->va + 8) = (uint32_t)a->count;
    PUSH32(esp, temp);
    g_ecx = a->va;
    if (a->size == 4) RECOMP_CALL(sub_0040B145);
    else if (a->size == 8) RECOMP_CALL(sub_00405560);
    else RECOMP_CALL(sub_004044C6);
    g_esp = top;
    array_load(a);
}

void void_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static __attribute__((noinline, cold)) void bad_corner(uint32_t mesh, uint32_t n, const uint16_t *corner, uint32_t vertices, uint32_t triangles)
{
    static uint32_t told[8];
    static unsigned count;
    for (unsigned i = 0; i < count; ++i) if (told[i] == mesh) return;
    if (count >= 8) return;
    told[count++] = mesh;
    char name[65];
    const uint8_t *text = (const uint8_t *)GPTR(mesh);
    for (int i = 0; i < 64; ++i) name[i] = text[i] >= 32 && text[i] < 127 ? (char)text[i] : '.';
    name[64] = 0;
    void_log("[mesh] %08x \"%s\": triangle %u of %u has the corners %u %u %u, the mesh has %u vertices; left out",
             mesh, name, n, triangles, corner[0], corner[1], corner[2], vertices);
}

/* `size` is a constant at every call, so the copy is one or two stores. */
static inline __attribute__((always_inline)) void append(array *a, const void *value, uint32_t size)
{
    if (__builtin_expect(a->count >= a->cap, 0)) { append_guest(a, value); return; }
    memcpy(a->data + (size_t)(uint32_t)a->count * size, value, size);
    ++a->count;
}

typedef struct { float64x2_t xy[4]; float64_t z[4]; } transform;

/* Keep the 12-byte values as a pair and a scalar through the conversion.
 * The split copies allow unaligned data and do not touch the next vertex.
 * ((c0 * x + c1 * y) + c2 * z) [+ c3] is the order of 0x5EACF0 and 0x41F7F0. */
static inline __attribute__((always_inline)) void put_xyz(
    array *a, uint8_t *dst, const uint8_t *src, uint32_t added, int fast,
    const transform *t, float scale, int moved, int point)
{
    float32x2_t pair;
    float last;
    memcpy(&pair, src, 8);
    memcpy(&last, src + 8, 4);
    if (point) { pair = vmul_n_f32(pair, scale); last *= scale; }
    if (moved) {
        float64x2_t v = vcvt_f64_f32(pair);
        double x = vgetq_lane_f64(v, 0), y = vgetq_lane_f64(v, 1), z = last;
        float64x2_t xy = vaddq_f64(vaddq_f64(vmulq_n_f64(t->xy[0], x), vmulq_n_f64(t->xy[1], y)), vmulq_n_f64(t->xy[2], z));
        double w = (t->z[0] * x + t->z[1] * y) + t->z[2] * z;
        if (point) { xy = vaddq_f64(xy, t->xy[3]); w += t->z[3]; }
        pair = vcvt_f32_f64(xy);
        last = (float)w;
    } else if (point) {
        pair = vcvt_f32_f64(vaddq_f64(t->xy[3], vcvt_f64_f32(pair)));
        last = (float)(t->z[3] + (double)last);
    }
    uint8_t temp[12];
    uint8_t *to = fast ? dst + (size_t)added * 12 : temp;
    memcpy(to, &pair, 8);
    memcpy(to + 8, &last, 4);
    if (!fast) append(a, temp, 12);
}

enum { INDEX, COLOUR, POSITION, BASIS0, BASIS2, BASIS1, UV0, UV1, UV2, ARRAYS };
static const uint8_t array_at[ARRAYS] = { 0x00, 0x10, 0x20, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90 };
static const uint8_t array_size[ARRAYS] = { 4, 4, 12, 12, 12, 12, 8, 8, 8 };

/* A full pass normally fits in the capacity left from the previous frame.
 * The checked path still handles any growth at the exact original append. */
static inline uint32_t room(const array *a)
{
    return a->count >= 0 && a->cap > a->count ? (uint32_t)(a->cap - a->count) : 0;
}

static inline __attribute__((always_inline)) void put_attribute(array *a, uint8_t *dst, const void *value, uint32_t size, uint32_t added, int fast)
{
    if (fast) memcpy(dst + (size_t)added * size, value, size);
    else append(a, value, size);
}

static inline __attribute__((always_inline)) void put_indices(array *a, uint8_t *dst, uint32_t *indices, const uint32_t corner[3], int fast)
{
    if (fast) {
        memcpy(dst + (size_t)*indices * 4, corner, 12);
        *indices += 3;
    } else {
        append(a, &corner[0], 4);
        append(a, &corner[1], 4);
        append(a, &corner[2], 4);
    }
}

typedef struct {
    uint32_t mesh, vertices, triangles, colour;
    const uint8_t *triangle, *uv, *point, *side[3];
    int basis, moved;
    transform t;
    float scale, m[16];
} skin_input;

static inline int attribute_used(int i, int basis)
{
    return basis || i < BASIS0 || i > BASIS1;
}

/* At most three new vertices and six indices per triangle. Until one
 * destination runs low, all vertex attributes advance in lockstep. */
static inline __attribute__((always_inline)) uint32_t fill_mesh(
    const skin_input s, array *a, uint16_t *seen, uint32_t n, int fast)
{
    uint8_t *dst[ARRAYS] = {0};
    uint32_t vertex_room = 0, index_room = 0, added = 0, indices = 0;
    if (fast) {
        index_room = room(&a[INDEX]);
        vertex_room = room(&a[POSITION]);
        for (int i = 0; i < ARRAYS; ++i) {
            if (!attribute_used(i, s.basis)) continue;
            uint32_t available = room(&a[i]);
            if (!available) return n;
            if (i != INDEX && available < vertex_room) vertex_room = available;
            dst[i] = a[i].data + (size_t)(uint32_t)a[i].count * array_size[i];
        }
    }
    const uint8_t *triangle = s.triangle + (size_t)n * 32, *uv = s.uv + (size_t)n * 32;
    static const uint8_t side_array[3] = { BASIS0, BASIS1, BASIS2 };
    static const float zero[2] = { 0.0f, 0.0f };
    uint32_t stop = n;
    for (; n < s.triangles; ++n, triangle += 32, uv += 32) {
        if (fast && n == stop) {
            uint32_t by_vertices = (vertex_room - added) / 3;
            uint32_t by_indices = (index_room - indices) / 6;
            if (!by_vertices || !by_indices) break;
            stop = n + (by_vertices < by_indices ? by_vertices : by_indices);
        }
        uint8_t flags = triangle[20];
        if (flags & 2) continue;
        uint16_t named[3];
        memcpy(named, triangle, sizeof named);
        if (__builtin_expect(named[0] >= s.vertices || named[1] >= s.vertices || named[2] >= s.vertices, 0)) {
            bad_corner(s.mesh, n, named, s.vertices, s.triangles);
            continue;
        }
        uint32_t corner[3];
        /* Interior triangles often reuse all three vertices. A partially
         * seen triangle still needs ordered inserts (its indices can repeat). */
        if (fast && seen[named[0]] && seen[named[1]] && seen[named[2]]) {
            for (int k = 0; k < 3; ++k) corner[k] = (uint32_t)seen[named[k]] - 1u;
        } else for (uint32_t k = 0; k < 3; ++k) {
            uint16_t v = named[k];
            if (!seen[v]) {
                put_attribute(&a[COLOUR], dst[COLOUR], &s.colour, 4, added, fast);
                put_attribute(&a[UV0], dst[UV0], uv + k * 8, 8, added, fast);
                put_attribute(&a[UV1], dst[UV1], zero, 8, added, fast);
                put_attribute(&a[UV2], dst[UV2], zero, 8, added, fast);
                if (s.basis)
                    for (int i = 0; i < 3; ++i) {
                        put_xyz(&a[side_array[i]], dst[side_array[i]], s.side[i] + (size_t)v * 12,
                                added, fast, &s.t, s.scale, s.moved, 0);
                    }
                put_xyz(&a[POSITION], dst[POSITION], s.point + (size_t)v * 12,
                        added, fast, &s.t, s.scale, s.moved, 1);
                if (fast) ++added;
                seen[v] = (uint16_t)((uint32_t)a[POSITION].count + added);
            }
            corner[k] = (uint32_t)seen[v] - 1u;
        }
        put_indices(&a[INDEX], dst[INDEX], &indices, corner, fast);
        if (flags & 1) {
            uint32_t reverse[] = {corner[0], corner[2], corner[1]};
            put_indices(&a[INDEX], dst[INDEX], &indices, reverse, fast);
        }
    }
    if (fast) {
        a[INDEX].count += (int32_t)indices;
        for (int i = 1; i < ARRAYS; ++i)
            if (attribute_used(i, s.basis)) a[i].count += (int32_t)added;
    }
    return n;
}

static void impl_00409EB7(void)
{
    const uint32_t matrix = 0x00B85DE8u;
    skin_input s = {0};
    uint32_t builder = MEM32(g_esp + 4);
    s.mesh = MEM32(g_esp + 8);
    s.colour = MEM32(g_esp + 12);
    s.basis = MEM8(g_esp + 16) != 0;
    memcpy(&s.scale, GPTR(g_esp + 20), 4);
    memcpy(s.m, GPTR(matrix), sizeof s.m);
    s.vertices = MEM32(s.mesh + 0xE0);
    s.triangles = MEM32(s.mesh + 0xE4);
    uint32_t top = g_esp;
    if (s.triangles) {
        int fast = cryo_native_on(0x0049C690u);
        uint16_t local[4096];
        uint16_t *seen;
        if (fast && s.vertices <= sizeof local / sizeof *local)
            seen = memset(local, 0, (size_t)s.vertices * sizeof *local);
        else
            seen = calloc((size_t)s.vertices + 1, sizeof *seen);
        if (!seen) { sub_00409EB7__lifted(); return; }
        s.moved = !(s.m[0] == 1.0f && s.m[5] == 1.0f && s.m[10] == 1.0f);
        for (int i = 0; i < 4; ++i) {
            double pair[2] = { s.m[i * 4], s.m[i * 4 + 1] };
            s.t.xy[i] = vld1q_f64(pair);
            s.t.z[i] = s.m[i * 4 + 2];
        }
        if (MEM32(0x006D972Cu) == 10)   /* Direct3D 10: RGBA instead of BGRA */
            s.colour = (s.colour & 0xFF00FF00u) | ((s.colour & 0xFFu) << 16) | ((s.colour >> 16) & 0xFFu);
        s.triangle = (const uint8_t *)GPTR(MEM32(s.mesh + 0x274));
        s.uv = (const uint8_t *)GPTR(MEM32(s.mesh + 0x26C));
        s.point = (const uint8_t *)GPTR(MEM32(s.mesh + 0x2A4));
        if (s.basis)
            for (int i = 0; i < 3; ++i) s.side[i] = (const uint8_t *)GPTR(MEM32(s.mesh + 0x294 + (uint32_t)i * 4));
        array a[ARRAYS];
        for (int i = 0; i < ARRAYS; ++i) {
            a[i].va = builder + array_at[i];
            a[i].size = array_size[i];
            array_load(&a[i]);
        }
        uint32_t n = fast ? fill_mesh(s, a, seen, 0, 1) : 0;
        if (n < s.triangles) fill_mesh(s, a, seen, n, 0);
        for (int i = 0; i < ARRAYS; ++i) MEM32(a[i].va + 8) = (uint32_t)a[i].count;
        if (seen != local) free(seen);
    }
    g_esp = top + 4;
}

/* Lifted first (it also grows the arrays), then the same input again natively; the appended bytes must match. */
static void verify_00409EB7(void)
{
    static unsigned calls, mismatches;
    uint32_t builder = MEM32(g_esp + 4), before[ARRAYS], after[ARRAYS];
    uint8_t *copy[ARRAYS];
    CryoNativeState in;
    const char *bad = NULL;
    for (int i = 0; i < ARRAYS; ++i) before[i] = MEM32(builder + array_at[i] + 8);
    cryo_native_state_save(&in);
    uint32_t args[6];
    memcpy(args, GPTR(g_esp), sizeof args);
    sub_00409EB7__lifted();
    for (int i = 0; i < ARRAYS; ++i) {
        uint32_t at = builder + array_at[i], size = array_size[i];
        after[i] = MEM32(at + 8);
        size_t bytes = (size_t)(after[i] - before[i]) * size;
        copy[i] = malloc(bytes + 1);
        uint8_t *live = (uint8_t *)GPTR(MEM32(at)) + (size_t)before[i] * size;
        if (copy[i] && bytes) { memcpy(copy[i], live, bytes); memset(live, 0xA5, bytes); }
        MEM32(at + 8) = before[i];
    }
    cryo_native_state_restore(&in);
    memcpy(GPTR(g_esp), args, sizeof args);
    impl_00409EB7();
    if (g_esp != in.esp + 4 || g_ebx != in.ebx || g_esi != in.esi || g_edi != in.edi || g_ebp != in.ebp) bad = "registers";
    for (int i = 0; i < ARRAYS; ++i) {
        uint32_t at = builder + array_at[i], size = array_size[i];
        if (MEM32(at + 8) != after[i]) bad = "count";
        else if (copy[i] && after[i] != before[i] &&
                 memcmp(copy[i], (uint8_t *)GPTR(MEM32(at)) + (size_t)before[i] * size, (size_t)(after[i] - before[i]) * size))
            bad = i == INDEX ? "index bytes" : i == POSITION ? "position bytes" : "attribute bytes";
        free(copy[i]);
    }
    ++calls;
    mismatches += bad != NULL;
    cryo_native_report(0x00409EB7u, calls, mismatches, bad ? bad : "match");
}

void sub_00409EB7(void)
{
    if (!cryo_native_on(0x00409EB7u)) { sub_00409EB7__lifted(); return; }
    if (cryo_native_verify(0x00409EB7u)) { verify_00409EB7(); return; }
    impl_00409EB7();
}
