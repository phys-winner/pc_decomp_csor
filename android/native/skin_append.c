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
 *
 * Not every triangle names vertices of its mesh: one mesh of the first level has
 * vertex 2064 in a mesh of 84. The original marks such a vertex in its own stack
 * frame, above its alloca'd table, and appends whatever lies behind the vertex
 * arrays. Here the table is a heap block, and until b72 the mark went into a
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

/* ((c0 * x + c1 * y) + c2 * z) [+ c3], the order of 0x5EACF0 and 0x41F7F0. */
static inline __attribute__((always_inline)) void apply(const transform *t, const float *v, float *out, int point)
{
    double x = v[0], y = v[1], z = v[2];
    float64x2_t xy = vaddq_f64(vaddq_f64(vmulq_n_f64(t->xy[0], x), vmulq_n_f64(t->xy[1], y)), vmulq_n_f64(t->xy[2], z));
    double w = (t->z[0] * x + t->z[1] * y) + t->z[2] * z;
    if (point) { xy = vaddq_f64(xy, t->xy[3]); w = w + t->z[3]; }
    vst1_f32(out, vcvt_f32_f64(xy));
    out[2] = (float)w;
}

enum { INDEX, COLOUR, POSITION, BASIS0, BASIS2, BASIS1, UV0, UV1, UV2, ARRAYS };
static const uint8_t array_at[ARRAYS] = { 0x00, 0x10, 0x20, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90 };
static const uint8_t array_size[ARRAYS] = { 4, 4, 12, 12, 12, 12, 8, 8, 8 };

static void impl_00409EB7(void)
{
    const uint32_t matrix = 0x00B85DE8u;
    uint32_t builder = MEM32(g_esp + 4), mesh = MEM32(g_esp + 8), colour = MEM32(g_esp + 12);
    int basis = MEM8(g_esp + 16) != 0;
    float scale, m[16];
    memcpy(&scale, GPTR(g_esp + 20), 4);
    memcpy(m, GPTR(matrix), sizeof m);
    uint32_t vertices = MEM32(mesh + 0xE0), triangles = MEM32(mesh + 0xE4);
    uint32_t top = g_esp;
    if (triangles) {
        uint16_t *seen = calloc((size_t)vertices + 1, 2);
        if (!seen) { sub_00409EB7__lifted(); return; }
        int moved = !(m[0] == 1.0f && m[5] == 1.0f && m[10] == 1.0f);
        transform t;
        for (int i = 0; i < 4; ++i) {
            double pair[2] = { m[i * 4], m[i * 4 + 1] };
            t.xy[i] = vld1q_f64(pair);
            t.z[i] = m[i * 4 + 2];
        }
        if (MEM32(0x006D972Cu) == 10)   /* Direct3D 10: RGBA instead of BGRA */
            colour = (colour & 0xFF00FF00u) | ((colour & 0xFFu) << 16) | ((colour >> 16) & 0xFFu);
        const uint8_t *triangle = (const uint8_t *)GPTR(MEM32(mesh + 0x274));
        const uint8_t *uv = (const uint8_t *)GPTR(MEM32(mesh + 0x26C));
        const uint8_t *point = (const uint8_t *)GPTR(MEM32(mesh + 0x2A4));
        const uint8_t *side[3] = { 0, 0, 0 };
        if (basis)
            for (int i = 0; i < 3; ++i) side[i] = (const uint8_t *)GPTR(MEM32(mesh + 0x294 + (uint32_t)i * 4));
        static const uint8_t side_array[3] = { BASIS0, BASIS1, BASIS2 };
        static const float zero[2] = { 0.0f, 0.0f };
        array a[ARRAYS];
        for (int i = 0; i < ARRAYS; ++i) {
            a[i].va = builder + array_at[i];
            a[i].size = array_size[i];
            array_load(&a[i]);
        }
        for (uint32_t n = 0; n < triangles; ++n, triangle += 32, uv += 32) {
            uint8_t flags = triangle[20];
            if (flags & 2) continue;
            uint16_t named[3];
            memcpy(named, triangle, sizeof named);
            if (__builtin_expect(named[0] >= vertices || named[1] >= vertices || named[2] >= vertices, 0)) {
                bad_corner(mesh, n, named, vertices, triangles);
                continue;
            }
            uint32_t corner[3];
            for (uint32_t k = 0; k < 3; ++k) {
                uint16_t v = named[k];
                if (!seen[v]) {
                    float out[3], in[3];
                    append(&a[COLOUR], &colour, 4);
                    append(&a[UV0], uv + k * 8, 8);
                    append(&a[UV1], zero, 8);
                    append(&a[UV2], zero, 8);
                    if (basis)
                        for (int i = 0; i < 3; ++i) {
                            memcpy(in, side[i] + (size_t)v * 12, 12);
                            if (moved) apply(&t, in, out, 0);
                            append(&a[side_array[i]], moved ? out : in, 12);
                        }
                    memcpy(in, point + (size_t)v * 12, 12);
                    in[0] *= scale; in[1] *= scale; in[2] *= scale;
                    if (moved) apply(&t, in, out, 1);
                    else for (int i = 0; i < 3; ++i) out[i] = (float)((double)m[12 + i] + (double)in[i]);
                    append(&a[POSITION], out, 12);
                    seen[v] = (uint16_t)a[POSITION].count;
                }
                corner[k] = (uint32_t)seen[v] - 1u;
            }
            append(&a[INDEX], &corner[0], 4);
            append(&a[INDEX], &corner[1], 4);
            append(&a[INDEX], &corner[2], 4);
            if (flags & 1) {   /* two-sided */
                append(&a[INDEX], &corner[0], 4);
                append(&a[INDEX], &corner[2], 4);
                append(&a[INDEX], &corner[1], 4);
            }
        }
        for (int i = 0; i < ARRAYS; ++i) MEM32(a[i].va + 8) = (uint32_t)a[i].count;
        free(seen);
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
