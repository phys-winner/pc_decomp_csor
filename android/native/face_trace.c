/* A segment against the faces of one leaf: 0x5E09A0 thiscall (query, leaf), and the face test that it shares with other callers:
 * triangle 0x407225 (the quad 0x403224 is in float_leaves.c), and both with a look at the front side first, 0x409791 and 0x4015F5.
 *
 * Most faces fall out at their plane: the start behind it, or both ends in front. The lift needs four calls, a dozen copies and
 * two rounds of the same distance for that; here it is two dot products. Results that nobody reads stay unwritten: the
 * distances of the leaf's own segment object and the stack below. */
#include "engine_math.h"

void sub_005E09A0__lifted(void);
void sub_00407225__lifted(void);
void sub_00409791__lifted(void);
void sub_004015F5__lifted(void);
void sub_004051E6(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

#define FLOATS(va) ((float *)GPTR(va))
enum { MATERIALS = 0x877E148, MATERIAL = 716, FACE = 52, VERTEX = 12, SURFACE = 616 };

MATH float cross(float ax, float ay, float bx, float by) { return (float)((double)ay * (double)bx - (double)by * (double)ax); }

/* The point in the polygon, seen along the largest axis of the normal: the signs around the edges, in the original's order. */
static int inside(const float *point, const float *const *corner, int corners, const float *normal)
{
    float nx = fabsf(normal[0]), ny = fabsf(normal[1]), nz = fabsf(normal[2]);
    float most = ny < nx ? nx : ny, first, last;
    int u, v;
    most = nz < most ? most : nz;
    if (most == ny) { u = 0; v = 2; }
    else if (most == nx) { u = 1; v = 2; }
    else if (most == nz) { u = 0; v = 1; }
    else return -1;                             /* a NaN: the original goes on with unset corners */
#define EDGE(a, b) cross(point[u] - corner[a][u], point[v] - corner[a][v], corner[b][u] - corner[a][u], corner[b][v] - corner[a][v])
    first = EDGE(0, 1);
    last = EDGE(1, 2);
    if ((double)last * (double)first < 0.0) return 0;
    for (int i = 2; i < corners; ++i) {
        float next = EDGE(i, i + 1 == corners ? 0 : i + 1);
        if ((double)last * (double)next < 0.0) return 0;
        last = next;
    }
#undef EDGE
    return !((double)last * (double)first < 0.0);
}

struct meeting { float start, end; float32x4_t point; };

/* The segment passes through the plane, from the front only if asked. m->end is unset when the start is behind. */
MATH int crosses(struct meeting *m, float32x4_t start, float32x4_t end, const float *corner, const float *normal, int front)
{
    float32x4_t n = load_xyz(normal), c = load_xyz(corner);
    m->start = dot_xyz(n, vsubq_f32(start, c));
    if (front && m->start < 0.0f) return 0;
    m->end = dot_xyz(n, vsubq_f32(end, c));
    return !((double)m->end * (double)m->start > 0.0) && !(m->start == 0.0f && m->end == 0.0f);
}

MATH void find_point(struct meeting *m, float32x4_t start, float32x4_t end)
{
    m->point = vaddq_f32(vdivq_f32(vmulq_n_f32(vsubq_f32(end, start), m->start), vdupq_n_f32(m->start - m->end)), start);
}

/* The face test as a function: segment object ecx (start, end +0xC, point +0x18, distances +0x28 +0x2C), corners, normal. */
MATH int face_test(int corners, int front)
{
    uint32_t object = g_ecx, sp = g_esp;
    const float *corner[4];
    float32x4_t start = load_xyz(FLOATS(object)), end = load_xyz(FLOATS(object + 12));
    const float *normal = FLOATS(MEM32(sp + 4 + 4 * (uint32_t)corners));
    struct meeting m;
    int crossed, result = 0;
    for (int i = 0; i < corners; ++i) corner[i] = FLOATS(MEM32(sp + 4 + 4 * (uint32_t)i));
    crossed = crosses(&m, start, end, corner[0], normal, front);
    if (crossed) {
        float point[3];
        find_point(&m, start, end);
        store_xyz(point, m.point);
        result = inside(point, corner, corners, normal);
        if (result < 0) return 0;
        store_xyz(FLOATS(object + 0x18), m.point);
    }
    if (!front || !(m.start < 0.0f)) {
        FLOATS(object + 0x28)[0] = m.start;
        FLOATS(object + 0x28)[1] = m.end;
    }
    g_eax = (uint32_t)result;
    g_esp = sp + 8 + 4 * (uint32_t)corners;
    return 1;
}

void sub_00407225(void) { if (!cryo_native_on(0x00407225u) || !face_test(3, 0)) sub_00407225__lifted(); }
void sub_00409791(void) { if (!cryo_native_on(0x00409791u) || !face_test(3, 1)) sub_00409791__lifted(); }
void sub_004015F5(void) { if (!cryo_native_on(0x004015F5u) || !face_test(4, 1)) sub_004015F5__lifted(); }

void sub_005E09A0(void)
{
    uint32_t query = g_ecx, entry = g_esp, leaf = MEM32(entry + 4), mesh, refused, wanted;
    uint32_t ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    float32x4_t origin, start, end;
    int32_t i;
    if (!cryo_native_on(0x005E09A0u)) { sub_005E09A0__lifted(); return; }
    mesh = MEM32(leaf + 0x80);
    if (!(MEM32(leaf + 0x84) & 2) || !mesh) { g_esp = entry + 8; return; }
    MEM32(leaf + 0x84) |= 8;
    origin = load_xyz(FLOATS(query + 0x60));
    start = vsubq_f32(load_xyz(FLOATS(query + 0x38)), origin);
    end = vsubq_f32(load_xyz(FLOATS(query + 0x44)), origin);
    refused = MEM32(query + 0x50) | 0x40000000u;
    wanted = MEM32(query + 0x58);
    for (i = 0; i < (int32_t)MEM32(leaf + 0x44); ++i) {
        uint32_t number = MEM16(MEM32(leaf + 0x3C) + 2 * (uint32_t)i), face = MEM32(mesh + 0x190) + FACE * number, material, kind;
        uint32_t vertices = MEM32(mesh + 0x188);
        const uint16_t *v = (const uint16_t *)GPTR(face);
        const float *corner[4], *normal = FLOATS(face + 0x18);
        float point[3];
        struct meeting m;
        int corners;
        if (MEM32(face + 0x24) & refused) continue;
        if (!crosses(&m, start, end, FLOATS(vertices + VERTEX * v[0]), normal, 1)) continue;
        material = MATERIAL * MEM32(face + 0x28);
        if (wanted == 24 && !(MEM8(material + MEM32(MATERIALS) + 0x2A0) & 0x18)) continue;
        corners = v[2] != v[3] && v[0] != v[3] && v[0] != v[1] && v[1] != v[2] ? 4 : 3;
        for (int k = 0; k < corners; ++k) corner[k] = FLOATS(vertices + VERTEX * v[k]);
        find_point(&m, start, end);
        store_xyz(point, m.point);
        if (!inside(point, corner, corners, normal)) continue;      /* -1, a normal with a NaN: every sign is a NaN or zero, that is met */
        material += MEM32(MATERIALS);
        kind = MEM32(material + 0x2A0);
        if (MEM8(query + 0x5C) == 0 && (MEM8(material + 0x29C) & 0x80)) {      /* the kind comes from a texel */
            g_esp = entry - 0x70;
            MEM32(g_esp) = mesh;
            MEM32(g_esp + 4) = number;
            store_xyz(FLOATS(g_esp + 8), m.point);
            RECOMP_CALL(sub_004051E6);
            if ((int32_t)g_eax >= 0) kind = g_eax;
        }
        if (kind == 0 || (wanted != 0 && wanted != kind)) continue;
        MEM32(query) = 8;
        MEM32(query + 4) = MEM32(mesh + 0x114);
        MEM32(query + 0xC) = MEM16(MEM32(leaf + 0x3C) + 2 * (uint32_t)i);
        end = m.point;
        store_xyz(FLOATS(query + 0x20), vaddq_f32(origin, end));
        store_xyz(FLOATS(query + 0x2C), load_xyz(normal));
        MEM32(query + 0x10) = MEM32(face + 0x28);
        MEM32(query + 8) = MEM32(MEM32(mesh + 0x238) + SURFACE * (MEM8(face + 0x27) & 0x3Fu) + 0x70);
        MEM32(query + 0x14) = kind;
        store_xyz(FLOATS(query + 0x44), vaddq_f32(origin, end));
    }
    g_eax = (uint32_t)i;
    g_esp = entry + 8;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_backedges += (uint32_t)i;
    if (__builtin_expect(g_backedges >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
}
