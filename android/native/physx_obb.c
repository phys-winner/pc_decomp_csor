/* PhysX box against a triangle mesh (OPCODE's OBBCollider): sub_18166840 walks the quantised no-leaf tree, sub_181677C0 runs a
 * whole query and tests the triangles of the leaves. The solver thread holds the machine, so the main thread waits for both.
 *
 * Roundings as in the original: products of two floats are exact in double, so a fused multiply-add of them is the same value;
 * products of values that are doubles already stay separate. Minimum, maximum and every comparison keep the operand order of the
 * original, so an unordered one goes the same way. Not kept: dead stack, flags, ecx, edx and the upper bits of eax (callers test
 * al). Models that are not a quantised no-leaf tree, triangle lists with a remap table and queries without triangle tests run
 * the lifted body. */
#include "native_rt.h"
#include <arm_neon.h>
#include <math.h>

extern void sub_18166840__lifted(void);
extern void sub_181677C0__lifted(void);
extern void sub_18163120(void);     /* thiscall (count): a container grows */
extern void sub_18163E20(void);     /* thiscall (cache, box, box pose, mesh pose), eax: the query is answered already */
extern void sub_18165CB0(void);     /* thiscall: constants of the box against box test */

#define F32(p) (*(float *)ADDR(p))
static inline void push(uint32_t v) { g_esp -= 4; MEM32(g_esp) = v; }

enum {
    FLAGS = 4, MODEL = 8, MESH = 12, HITS = 16, CENTER_SCALE = 20, EXTENT_SCALE = 32, BOX_TESTS = 44, TRIANGLE_TESTS = 48, ABS_ROT = 52, MESH_TO_BOX = 88,
    ROT = 124, MESH_TO_BOX_T = 160, CENTER = 172, EXTENT = 184, BOX_IN_MODEL = 220, CROSS = 232, FULL_TEST = 304, PRIMITIVES = 308
};

static void append(uint32_t list, uint32_t value)
{
    if (MEM32(list + 4) == MEM32(list)) { g_esp -= 0x100; push(1); push(RECOMP_RETADDR); g_ecx = list; sub_18163120(); g_esp += 0x100; }
    MEM32(MEM32(list + 8) + 4 * MEM32(list + 4)) = value;
    ++MEM32(list + 4);
}

/* Three lanes of a vector; the fourth is never looked at. */
typedef struct { float64x2_t xy, z; } vec3;
static inline vec3 widen(float32x4_t v) { return (vec3){ vcvt_f64_f32(vget_low_f32(v)), vcvt_high_f64_f32(v) }; }
static inline vec3 load(uint32_t p, uint32_t step) { return widen((float32x4_t){ F32(p), F32(p + step), F32(p + 2 * step), 0 }); }
static inline vec3 mul(vec3 a, float64x2_t b, int lane) { return lane ? (vec3){ vmulq_laneq_f64(a.xy, b, 1), vmulq_laneq_f64(a.z, b, 1) } : (vec3){ vmulq_laneq_f64(a.xy, b, 0), vmulq_laneq_f64(a.z, b, 0) }; }
static inline vec3 add(vec3 a, vec3 b) { return (vec3){ vaddq_f64(a.xy, b.xy), vaddq_f64(a.z, b.z) }; }
static inline vec3 sub(vec3 a, vec3 b) { return (vec3){ vsubq_f64(a.xy, b.xy), vsubq_f64(a.z, b.z) }; }
static inline float32x4_t narrow(vec3 a) { return vcvt_high_f32_f64(vcvt_f32_f64(a.xy), a.z); }
static inline int any3(uint32x4_t m) { return (vget_lane_u64(vreinterpret_u64_u16(vshrn_n_u32(m, 16)), 0) & 0xFFFFFFFFFFFFull) != 0; }
/* |distance| > radius, compared as integers like the original */
static inline int apart(vec3 distance, vec3 radius) { return any3(vcgtq_u32(vreinterpretq_u32_f32(vabsq_f32(narrow(distance))), vreinterpretq_u32_f32(narrow(radius)))); }

/* node: int16 center[3], uint16 extents[3], leaf bit, "two primitives" or "no children" bit and primitive index, nodes to skip */
static void walk(uint32_t self, uint32_t node, uint32_t end)
{
    const vec3 center_scale = load(self + CENTER_SCALE, 4), extent_scale = load(self + EXTENT_SCALE, 4), center = load(self + CENTER, 4), box = load(self + BOX_IN_MODEL, 4), extent = load(self + EXTENT, 4);
    const vec3 rx = load(self + ROT, 12), ry = load(self + ROT + 4, 12), rz = load(self + ROT + 8, 12);
    const vec3 ax = load(self + ABS_ROT, 12), ay = load(self + ABS_ROT + 4, 12), az = load(self + ABS_ROT + 8, 12);
    const vec3 cross_x = load(self + CROSS, 4), cross_y = load(self + CROSS + 12, 4), cross_z = load(self + CROSS + 24, 4);
    const uint32_t always = MEM8(self + FULL_TEST);
    uint32_t tests = MEM32(self + BOX_TESTS), flags;
    for (; node < end; node += 20) {
        const int16x8_t raw = vld1q_s16((const int16_t *)ADDR(node));
        const vec3 c = widen(vcvtq_f32_s32(vmovl_s16(vget_low_s16(raw)))), e0 = widen(vcvtq_f32_u32(vmovl_u16(vget_low_u16(vextq_u16(vreinterpretq_u16_s16(raw), vreinterpretq_u16_s16(raw), 3)))));
        const vec3 e = { vmulq_f64(e0.xy, extent_scale.xy), vmulq_f64(e0.z, extent_scale.z) };
        const vec3 t = { vfmsq_f64(center.xy, c.xy, center_scale.xy), vfmsq_f64(center.z, c.z, center_scale.z) };
        flags = MEM32(node + 12);
        ++tests;
        if (apart(t, add(box, e))) goto miss;
        if (apart(add(add(mul(rx, t.xy, 0), mul(ry, t.xy, 1)), mul(rz, t.z, 0)), add(add(add(mul(ax, e.xy, 0), mul(ay, e.xy, 1)), mul(az, e.z, 0)), extent))) goto miss;
        if (always || tests == 1) {
            if (apart(sub(mul(ry, t.z, 0), mul(rz, t.xy, 1)), add(add(mul(az, e.xy, 1), mul(ay, e.z, 0)), cross_x))) goto miss;
            if (apart(sub(mul(rz, t.xy, 0), mul(rx, t.z, 0)), add(add(mul(az, e.xy, 0), mul(ax, e.z, 0)), cross_y))) goto miss;
            if (apart(sub(mul(rx, t.xy, 1), mul(ry, t.xy, 0)), add(add(mul(ay, e.xy, 0), mul(ax, e.xy, 1)), cross_z))) goto miss;
        }
        if (flags & 0x80000000u) {
            const uint32_t hits = MEM32(self + HITS), index = flags & 0x3FFFFFFFu;
            MEM32(self + FLAGS) |= 4;
            append(hits, index);
            if (flags & 0x40000000u) append(hits, index + 1);
        }
        continue;
    miss:
        if (!(flags & 0x40000000u)) node += 20 * MEM32(node + 16);
    }
    MEM32(self + BOX_TESTS) = tests;
}

void sub_18166840(void)             /* thiscall (first node, end), ret 8 */
{
    if (!cryo_native_on(0x18166840u)) { sub_18166840__lifted(); return; }
    walk(g_ecx, MEM32(g_esp + 4), MEM32(g_esp + 8));
    g_esp += 12;
}

/* the projection a..b of a triangle on an axis against -r..r; the original keeps the upper end of some axes as a float */
static inline int outside(double a, double b, double r) { const double low = a > b ? b : a, high = a > b ? a : b; return (low > r) | (-r > high); }
static inline int outside_f(double a, double b, double r) { const double low = b < a ? b : a, high = (float)(b < a ? a : b); return (r < low) | (-r > high); }

/* The plane of the triangle and nine edge axes, after its box touched the query's. a and b are doubles, c is rounded. */
static __attribute__((noinline)) int touches(const float *extent, double ax, double ay, double az, double bx, double by, double bz, double cx, double cy, double cz)
{
    const double ex = extent[0], ey = extent[1], ez = extent[2], axf = (float)ax, ayf = (float)ay, bxf = (float)bx, byf = (float)by, bzf = (float)bz;
    const double ux = bx - ax, uy = by - ay, uz = bz - az, vx = (float)(cx - bx), vy = cy - by, vz = cz - bz, vyf = (float)vy;
    const double nx = (float)(uy * vz - uz * vy), ny = (float)(uz * vx - vz * ux), nzd = vy * ux - uy * vx, nz = (float)nzd;
    const double d = (float)((-ny * ayf + -nx * axf) + az * -nz);
    const double lx = 0 < nx ? -ex : ex, hx = 0 < nx ? ex : -ex, ly = 0 < ny ? -ey : ey, hy = 0 < ny ? ey : -ey, lz = 0 < nz ? -ez : ez, hz = 0 < nz ? ez : -ez;
    if (((ly * ny + lx * nx) + lz * nz) + d > 0) return 0;
    if (!(((hy * ny + hx * nx) + hz * nz) + d >= 0)) return 0;

    double fx, fy = (float)fabs(uy), fz = (float)fabs(uz), r;
    const double p0 = (float)(uz * ayf - uy * az), p2 = uz * cy - uy * cz;
    const double low = p0 > p2 ? (float)p2 : p0, high = p0 > p2 ? p0 : p2;
    r = fz * ey + fy * ez;
    if ((r < low) | (-(double)(float)r > high)) return 0;
    fx = (float)fabs(ux);
    if (outside_f(az * ux - uz * axf, cz * ux - uz * cx, ez * fx + fz * ex)) return 0;
    if (outside(uy * bxf - byf * ux, uy * cx - cy * ux, ey * fx + fy * ex)) return 0;

    fx = fabs(vx); fy = fabs(vyf); fz = (float)fabs(vz);
    if (outside_f(ayf * vz - az * vyf, cy * vz - cz * vyf, ez * fy + ey * fz)) return 0;
    if (outside_f(az * vx - axf * vz, cz * vx - cx * vz, ez * fx + ex * fz)) return 0;
    if (outside(axf * vyf - ayf * vx, bxf * vyf - byf * vx, ey * fx + ex * fy)) return 0;

    const double wx = axf - cx, wy = ayf - cy, wz = az - cz;
    fx = fabs(wx); fy = (float)fabs(wy); fz = fabs(wz);
    if (outside_f(ayf * wz - az * wy, byf * wz - bzf * wy, ey * fz + ez * fy)) return 0;
    if (outside(az * wx - axf * wz, bzf * wx - bxf * wz, ez * fx + ex * (float)fz)) return 0;
    return !outside(bxf * wy - byf * wx, cx * wy - cy * wx, ey * fx + ex * fy);
}

/* the triangles of the leaves in this+PRIMITIVES, hits to this+HITS */
static void triangles(uint32_t self, uint32_t model)
{
    const uint32_t mesh = MEM32(self + MESH), corners = MEM32(mesh + 16), vertices = MEM32(mesh + 20), leaves = MEM32(model + 24);
    uint32_t left = MEM32(self + PRIMITIVES + 4), list = MEM32(self + PRIMITIVES + 8), tests = MEM32(self + TRIANGLE_TESTS);
    const float *m = (const float *)ADDR(self + MESH_TO_BOX), *t = (const float *)ADDR(self + MESH_TO_BOX_T), *half = (const float *)ADDR(self + EXTENT);
    const float64x2_t mx = vcvt_f64_f32(vld1_f32(m)), my = vcvt_f64_f32(vld1_f32(m + 3)), mz = vcvt_f64_f32(vld1_f32(m + 6)), move = vcvt_f64_f32(vld1_f32(t));
    const double mxz = m[2], myz = m[5], mzz = m[8], movez = t[2];
    const float32x4_t extent = { half[0], half[1], half[2], 0 }, minus = vnegq_f32(extent);
#define CORNER(k) \
    const float *const v##k = (const float *)ADDR(vertices + 12 * MEM32(corner + 4 * k)); \
    const float64x2_t xy##k = vcvt_f64_f32(vld1_f32(v##k)); const double z##k = v##k[2]; \
    const float64x2_t p##k = vfmaq_n_f64(vfmaq_laneq_f64(vfmaq_laneq_f64(move, mx, xy##k, 0), my, xy##k, 1), mz, z##k); \
    const double q##k = fma(z##k, mzz, fma(vgetq_lane_f64(xy##k, 1), myz, fma(vgetq_lane_f64(xy##k, 0), mxz, movez))); \
    const float32x4_t f##k = vcombine_f32(vcvt_f32_f64(p##k), vcvt_f32_f64(vdupq_n_f64(q##k)));
    for (; left; --left, list += 4) {
        const uint32_t leaf = MEM32(leaves + 4 * MEM32(list));
        uint32_t index = leaf >> 4, end = index + (leaf & 15) + 1;
        tests += end - index;
        for (; index != end; ++index) {
            const uint32_t corner = corners + 12 * index;
            CORNER(0) CORNER(1) CORNER(2)
            const float32x4_t low = vbslq_f32(vcltq_f32(f1, f0), f1, f0), high = vbslq_f32(vcgtq_f32(f1, f0), f1, f0);
            const uint32x4_t out = vorrq_u32(vcltq_f32(extent, vbslq_f32(vcltq_f32(f2, low), f2, low)), vcgtq_f32(minus, vbslq_f32(vcltq_f32(high, f2), f2, high)));
            if (any3(out)) continue;
            if (!touches(half, vgetq_lane_f64(p0, 0), vgetq_lane_f64(p0, 1), q0, vgetq_lane_f64(p1, 0), vgetq_lane_f64(p1, 1), q1, f2[0], f2[1], f2[2])) continue;
            MEM32(self + FLAGS) |= 4;
            append(MEM32(self + HITS), index);
        }
    }
#undef CORNER
    MEM32(self + TRIANGLE_TESTS) = tests;
}

/* thiscall (cache, box, model, box pose, mesh pose), ret 14h, al: the query ran */
void sub_181677C0(void)
{
    const uint32_t a = g_esp + 4, self = g_ecx, cache = MEM32(a), model = MEM32(a + 8), was = MEM32(self + FLAGS);
    if (!cryo_native_on(0x181677C0u) || !model || !MEM32(model + 4) || (MEM32(model + 8) & 7) != 3 || MEM32(model + 32) || (was & 0x10)) { sub_181677C0__lifted(); return; }
    MEM32(self + FLAGS) = (was & ~1u) | 0x10;
    MEM32(self + MODEL) = model;
    MEM32(self + MESH) = MEM32(model + 4);
    g_esp -= 0x100;
    push(MEM32(a + 16)); push(MEM32(a + 12)); push(MEM32(a + 4)); push(cache); push(RECOMP_RETADDR); g_ecx = self;
    sub_18163E20();
    if (!g_eax) {
        push(RECOMP_RETADDR); g_ecx = self;
        sub_18165CB0();
        const uint32_t tree = MEM32(model + 16), nodes = MEM32(tree + 8);
        if (MEM32(self + PRIMITIVES + 4)) MEM32(self + PRIMITIVES + 4) = 0;
        MEM32(self + HITS) = self + PRIMITIVES;
        for (uint32_t k = 0; k < 24; k += 4) MEM32(self + CENTER_SCALE + k) = MEM32(tree + 12 + k);
        if (cryo_native_on(0x18166840u)) walk(self, nodes, nodes + 20 * MEM32(tree + 4));
        else { push(nodes + 20 * MEM32(tree + 4)); push(nodes); push(RECOMP_RETADDR); g_ecx = self; sub_18166840__lifted(); }
        const uint32_t now = MEM32(self + FLAGS);
        if (now & 4) {
            const uint32_t hits = MEM32(cache);
            MEM32(self + FLAGS) = (now & ~12u) | (was & 1);
            if (MEM32(hits + 4)) MEM32(hits + 4) = 0;
            MEM32(self + HITS) = hits;
            triangles(self, model);
        }
    }
    g_esp += 0x100 + 24;
    g_eax = 1;
}
