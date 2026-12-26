/* Closed float bodies that are called from everywhere, 3x3 matrices with row vectors:
 *   0x41CCB0 (thunk 0x404A2A) cdecl (a, b, to)          product
 *   0x41E000 (thunk 0x405B69) cdecl (a, b, to)          inverse of a (0x41D230) times b; the determinant goes to 0x6D6FC8
 *   0x4E3200 (thunk 0x405CDB) thiscall (to, a)          a times this
 *   0x4D1CA0 (thunk 0x408EFE) thiscall (b)              this = this times b
 *   0x417BC0 (thunk 0x40B893) thiscall (to, v)          vector times this
 *   0x430E00 (thunk 0x403A6C) thiscall (length)         a vector gets this length
 *   0x46FB00 (thunk 0x40BE8D) thiscall (16 floats)      six planes of a view from its 4x4 matrix
 *   0x46FE70 (thunk 0x4094DA) thiscall (point)          a bit for every plane that the point is behind
 *   0x4961C0 (thunk 0x40619A) thiscall (sphere)         sphere against six planes, in al
 *   0x419E80 (thunk 0x40B44C) thiscall (point)          point in a sphere, in al
 *   0x41A030 (thunk 0x407EF0) cdecl (box, sphere)       in al
 *   0x41C130 (thunk 0x4077DE) cdecl (place, turn, box, sphere)   the same for a turned box, the sphere by value
 *   0x4F97E0 (thunk 0x4023E2) thiscall (turned box)     against six planes, in al
 *   0x4BCB70 (thunk 0x4058DF) thiscall (to)             corners of a turned box
 *   0x474080 (thunk 0x4037AB) thiscall (from)           copy of a box
 *   0x418320 (thunk 0x404A11) thiscall (point)          a box grows to a point
 *   0x5392D0 (thunk 0x4038FF) thiscall (point)          distance to an upright capsule, in st0
 *   0x4542B0 (thunk 0x401AAF) thiscall (to, a, b, weight)   positions of a pose: b + (a - b) * weight
 * What would end in a CRT error, and arguments that overlap in a way that matters, run in the lifted body. */
#include "planes.h"

#define FLOATS(va) ((float *)GPTR(va))
#define ARG(n) MEM32(g_esp + 4 * (n))
#define LIFTED(symbol) void sub_##symbol##__lifted(void);
LIFTED(00404A2A) LIFTED(00405B69) LIFTED(00405CDB) LIFTED(00408EFE) LIFTED(0040B893) LIFTED(00403A6C) LIFTED(0040BE8D) LIFTED(004094DA) LIFTED(0040619A)
LIFTED(0040B44C) LIFTED(00407EF0) LIFTED(004077DE) LIFTED(004023E2) LIFTED(004058DF) LIFTED(004037AB) LIFTED(00404A11) LIFTED(004038FF) LIFTED(00401AAF)
#define UNLESS(symbol, condition) if (!cryo_native_on(0x##symbol##u) || (condition)) { sub_##symbol##__lifted(); return; }
static const double LARGEST = 3.4028234663852886e38;    /* above it _CIsqrt reports an error */

static inline int apart(uint32_t a, uint32_t size_a, uint32_t b, uint32_t size_b) { return b - a >= size_a && a - b >= size_b; }

/* v times m: (v.x * m0 + v.y * m1) + v.z * m2 in double, rounded once */
struct rows { float64x2_t xy[3], z[3]; };
MATH struct rows load_rows(const float *m)
{
    struct rows r;
    for (int i = 0; i < 3; ++i) { float32x4_t v = load_xyz(m + 3 * i); r.xy[i] = vcvt_f64_f32(vget_low_f32(v)); r.z[i] = vcvt_high_f64_f32(v); }
    return r;
}
MATH float32x4_t times(const float *v, const struct rows *m)
{
    double x = (double)v[0], y = (double)v[1], z = (double)v[2];
    float64x2_t xy = vaddq_f64(vaddq_f64(vmulq_n_f64(m->xy[0], x), vmulq_n_f64(m->xy[1], y)), vmulq_n_f64(m->xy[2], z));
    float64x2_t zz = vaddq_f64(vaddq_f64(vmulq_n_f64(m->z[0], x), vmulq_n_f64(m->z[1], y)), vmulq_n_f64(m->z[2], z));
    return vcvt_high_f32_f64(vcvt_f32_f64(xy), zz);
}
MATH void product(float *to, const float *a, const float *b)
{
    struct rows m = load_rows(b);
    float32x4_t r0 = times(a, &m), r1 = times(a + 3, &m), r2 = times(a + 6, &m);
    store_xyz(to, r0); store_xyz(to + 3, r1); store_xyz(to + 6, r2);
}
/* element by element, for a result that is one of the factors */
static void product_in_place(float *to, const float *a, const float *b)
{
    for (int i = 0; i < 9; ++i) {
        const float *row = a + i / 3 * 3, *column = b + i % 3;
        to[i] = (float)((double)row[0] * column[0] + (double)row[1] * column[3] + (double)row[2] * column[6]);
    }
}

void sub_00404A2A(void)
{
    UNLESS(00404A2A, 0)
    uint32_t a = ARG(1), b = ARG(2), to = ARG(3);
    if (apart(to, 36, a, 36) && apart(to, 36, b, 36)) product(FLOATS(to), FLOATS(a), FLOATS(b));
    else product_in_place(FLOATS(to), FLOATS(a), FLOATS(b));
    g_eax = a;
    g_esp += 4;
}

void sub_00405B69(void)
{
    UNLESS(00405B69, 0)
    const float *m = FLOATS(ARG(1));
    float r[9];
#define PART(a, b, c, d) (float)((double)m[a] * m[b] - (double)m[c] * m[d])
    r[0] = PART(8, 4, 7, 5); r[1] = -PART(8, 1, 7, 2); r[2] = PART(5, 1, 2, 4);
    r[3] = -PART(3, 8, 6, 5); r[4] = PART(0, 8, 6, 2); r[5] = -PART(5, 0, 3, 2);
    r[6] = PART(7, 3, 6, 4); r[7] = -PART(7, 0, 6, 1); r[8] = PART(0, 4, 3, 1);
#undef PART
    float determinant = (float)((double)m[0] * r[0] + (double)r[3] * m[1] + (double)m[2] * r[6]), one = 1.0f / determinant;
    uint32_t b = ARG(2), to = ARG(3);
    *FLOATS(0x6D6FC8) = determinant;
    for (int i = 0; i < 9; ++i) r[i] *= one;
    if (apart(to, 36, b, 36)) product(FLOATS(to), r, FLOATS(b));
    else product_in_place(FLOATS(to), r, FLOATS(b));
    g_esp += 4;
}

void sub_00405CDB(void)
{
    uint32_t to = ARG(1), a = ARG(2);
    UNLESS(00405CDB, !apart(to, 36, a, 36) || !apart(to, 36, g_ecx, 36))
    product(FLOATS(to), FLOATS(a), FLOATS(g_ecx));
    g_eax = to;
    g_esp += 12;
}

void sub_00408EFE(void)
{
    UNLESS(00408EFE, 0)
    product(FLOATS(g_ecx), FLOATS(g_ecx), FLOATS(ARG(1)));
    g_esp += 8;
}

void sub_0040B893(void)
{
    uint32_t to = ARG(1), v = ARG(2);
    UNLESS(0040B893, !apart(to, 12, v, 12) || !apart(to, 12, g_ecx, 36))
    struct rows m = load_rows(FLOATS(g_ecx));
    store_xyz(FLOATS(to), times(FLOATS(v), &m));
    g_eax = to;
    g_esp += 12;
}

void sub_00403A6C(void)
{
    float32x4_t v = load_xyz(FLOATS(g_ecx));
    float square = (float)((double)dot_xyz(v, v) + 1.1920928955078125e-07);
    UNLESS(00403A6C, !(square <= LARGEST))
    store_xyz(FLOATS(g_ecx), vmulq_n_f32(v, *FLOATS(g_esp + 4) / sqrtf(square)));
    g_esp += 8;
}

void sub_0040BE8D(void)
{
    float32x4x4_t c = vld4q_f32(FLOATS(g_esp + 4));       /* the columns of the matrix */
    float32x4_t w = c.val[3], plane[6] = {vaddq_f32(c.val[0], w), vsubq_f32(w, c.val[0]), vsubq_f32(w, c.val[1]), vaddq_f32(c.val[1], w), vaddq_f32(c.val[2], w), vsubq_f32(w, c.val[2])};
    static const float signs[4] = {1.0f, 1.0f, 1.0f, -1.0f};
    int odd = 0;
    for (int i = 0; i < 6; ++i) {
        float square = dot_xyz(plane[i], plane[i]);
        odd |= !(square <= LARGEST);
        plane[i] = vmulq_f32(plane[i], vmulq_n_f32(vld1q_f32(signs), 1.0f / sqrtf(square)));
    }
    UNLESS(0040BE8D, odd)
    for (int i = 0; i < 6; ++i) vst1q_f32(FLOATS(g_ecx) + 4 * i, plane[i]);
    g_esp += 68;
}

void sub_004094DA(void)
{
    UNLESS(004094DA, 0)
    float32x4_t point = load_xyz(FLOATS(ARG(1)));
    const float *plane = FLOATS(g_ecx);
    uint32_t behind = 0;
    for (int i = 0; i < 6; ++i, plane += 4) behind |= (uint32_t)(dot_xyz(vld1q_f32(plane), point) - plane[3] <= 0.0f) << i;
    g_eax = behind;
    g_esp += 8;
}

void sub_0040619A(void)
{
    UNLESS(0040619A, 0)
    const float *sphere = FLOATS(ARG(1)), *plane = FLOATS(g_ecx);
    float32x4_t centre = load_xyz(sphere + 1);
    float edge = -sphere[0];
    int in = 1;
    for (int i = 0; i < 6 && in; ++i, plane += 4) in = !(dot_xyz(vld1q_f32(plane), centre) - plane[3] <= edge);
    SET_LO8(g_eax, in);
    g_esp += 8;
}

void sub_0040B44C(void)
{
    const float *sphere = FLOATS(g_ecx);
    float32x4_t away = vsubq_f32(load_xyz(FLOATS(ARG(1))), load_xyz(sphere + 1));
    float square = dot_xyz(away, away);
    UNLESS(0040B44C, !(square <= LARGEST))
    SET_LO8(g_eax, !(sphere[0] < sqrtf(square)));
    g_esp += 8;
}

void sub_00407EF0(void)
{
    UNLESS(00407EF0, 0)
    const float *sphere = FLOATS(ARG(2));
    SET_LO8(g_eax, box_meets_sphere(FLOATS(ARG(1)), load_xyz(sphere + 1), sphere[0]));
    g_esp += 4;
}

void sub_004077DE(void)
{
    UNLESS(004077DE, 0)
    const float *sphere = FLOATS(g_esp + 16);
    SET_LO8(g_eax, box_meets_sphere(FLOATS(ARG(3)), rotate_rows(FLOATS(ARG(2)), vsubq_f32(load_xyz(sphere + 1), load_xyz(FLOATS(ARG(1))))), sphere[0]));
    g_esp += 4;
}

void sub_004023E2(void)
{
    UNLESS(004023E2, 0)
    const float *box = FLOATS(ARG(1));
    struct corners corner;
    oriented_corners(box, box + 6, box + 15, &corner);
    SET_LO8(g_eax, !oriented_outside(&corner, FLOATS(g_ecx)));
    g_esp += 8;
}

void sub_004058DF(void)
{
    uint32_t to = ARG(1);
    UNLESS(004058DF, !apart(to, 96, g_ecx, 72))
    const float *box = FLOATS(g_ecx);
    struct corners corner;
    oriented_corners(box, box + 6, box + 15, &corner);
    for (int i = 0; i < 4; ++i) {
        float32x2x3_t two = {{vcvt_f32_f64(corner.x[i]), vcvt_f32_f64(corner.y[i]), vcvt_f32_f64(corner.z[i])}};
        vst3_f32(FLOATS(to) + 6 * i, two);
    }
    g_esp += 8;
}

void sub_004037AB(void)
{
    uint32_t to = g_ecx, from = ARG(1);
    UNLESS(004037AB, to != from && !apart(to, 24, from, 24))
    memmove(GPTR(to), GPTR(from), 24);
    g_eax = to;
    g_esp += 8;
}

void sub_00404A11(void)
{
    uint32_t box = g_ecx, point = ARG(1);
    UNLESS(00404A11, !apart(box, 24, point, 12))
    float32x4_t low = load_xyz(FLOATS(box)), high = load_xyz(FLOATS(box + 12));
    grow_box(&low, &high, load_xyz(FLOATS(point)));
    store_xyz(FLOATS(box), low);
    store_xyz(FLOATS(box + 12), high);
    g_esp += 8;
}

/* capsule: x, y, z, radius, height */
void sub_004038FF(void)
{
    const float *capsule = FLOATS(g_ecx), *point = FLOATS(ARG(1));
    float x = point[0] - capsule[0], z = point[2] - capsule[2], square = (float)((double)x * x + (double)z * z), radius = capsule[3], result;
    double top = (double)capsule[4] + capsule[1];
    float over = (float)(point[1] - top), under = point[1] - capsule[1], flat = sqrtf(square);
    int odd = !(square <= LARGEST);
    if (!(over > 0.0f || under < 0.0f)) result = flat - radius;
    else if (radius > flat) result = 0.0f < over ? over : -under;
    else {
        float part = (float)(((double)flat - radius) / flat);
        float from_x = point[0] + (capsule[0] - point[0]) * part, from_z = point[2] + (capsule[2] - point[2]) * part;
        float32x4_t away = {point[0] - from_x, point[1] - (over > 0.0f ? (float)top : capsule[1]), point[2] - from_z, 0.0f};
        square = dot_xyz(away, away);
        odd |= !(square <= LARGEST);
        result = sqrtf(square);
    }
    UNLESS(004038FF, odd)
    fp_push((double)result);
    g_esp += 8;
}

void sub_00401AAF(void)
{
    UNLESS(00401AAF, 0)
    uint32_t count = MEM32(g_ecx + 0x108);
    float weight = *FLOATS(g_esp + 16);
    if (count) {
        float *to = FLOATS(MEM32(ARG(1) + 4));
        const float *a = FLOATS(MEM32(ARG(2) + 4)), *b = FLOATS(MEM32(ARG(3) + 4));
        for (uint32_t i = 0; i < count; ++i, to += 7, a += 7, b += 7) {
            float32x4_t start = load_xyz(b);
            store_xyz(to, vaddq_f32(start, vmulq_n_f32(vsubq_f32(load_xyz(a), start), weight)));
        }
    }
    g_esp += 20;
}
