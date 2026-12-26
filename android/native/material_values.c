/* The values that every effect gets before its surfaces are drawn:
 *   0x480370 (thunk 0x407E46) cdecl (effect)       matrices, eye, light and bones, each only when the effect has a variable for it
 *   0x4986C0 (thunk 0x4071A3) thiscall (-)         place, reach and colour of the light as two rows behind the bones
 * The variables are objects of the host; setting one stays a call, in the old order. */
#include "frames.h"

void sub_00407E46__lifted(void);
void sub_004071A3__lifted(void);
void sub_00404DDB(void);
void sub_00405B50(void);
void sub_00406456(void);
void sub_004051D2(void);
void sub_00405AE7(void);

/* RECOMP_CALL and RECOMP_ICALL publish these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

#define FLOATS(va) ((float *)GPTR(va))
enum { SCENE = 0x6BAF08, FLAGS = 0x6BAFD0, LIGHTS = 0x6BAF14, LIGHT_NUMBER = 0x6BAFD4, VIEW = 0xB85DE8, WORLD_VIEW = 0xB85E28, WORLD = 0xB85E68, ALL = 0xB85EE8,
       LIGHT_MATRIX = 0xB86128, VIEW_EYE = 0xB85E18, EYE = 0x6D69E0, PLANE = 0x6D6A3C, BONES = 0xB862E0, ROWS = 0x24C4, ROW_COUNT = 0x34C4 };
enum { SET_FLOATS = 16, SET_FOUR = 24, SET_MATRIX = 32, SET_ARRAY = 44 };      /* methods of a variable */

/* 0x44EE60; the names are looked up already */
static inline uint32_t variable(uint32_t effect, unsigned name)
{
    uint32_t number = MEM8(effect + 0x40 + name);
    return number ? MEM32(MEM32(effect + 0x9C) + 4 * number - 4) : 0;
}

static inline void method(uint32_t object, uint32_t which) { g_ecx = object; RECOMP_ICALL(MEM32(MEM32(object) + which)); }
static void set_matrix(uint32_t to, uint32_t matrix) { PUSH32(g_esp, matrix); method(to, SET_MATRIX); }
static void set_vector(uint32_t to, uint32_t at, float32x4_t v, float w)
{
    uint32_t last;
    store_xyz(FLOATS(at), v);
    memcpy(&last, &w, 4);
    PUSH32(g_esp, last);
    PUSH32(g_esp, at);
    method(to, SET_FLOATS);
}

/* 0x5EAC80: the three rows of a 4x4 matrix times a vector */
static float32x4_t turned(uint32_t matrix, float32x4_t v)
{
    const float *m = FLOATS(matrix);
    float32x4_t r = vdupq_n_f32(dot_xyz(vld1q_f32(m), v));
    r = vsetq_lane_f32(dot_xyz(vld1q_f32(m + 4), v), r, 1);
    return vsetq_lane_f32(dot_xyz(vld1q_f32(m + 8), v), r, 2);
}

static int is_unit(uint32_t matrix)     /* 0x46B6C0 */
{
    static const float unit[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    const float *m = FLOATS(matrix);
    uint32x4_t same = vceqq_f32(vld1q_f32(m), vld1q_f32(unit));
    for (int i = 4; i < 16; i += 4) same = vandq_u32(same, vceqq_f32(vld1q_f32(m + i), vld1q_f32(unit + i)));
    return vminvq_u32(same) != 0;
}

/* 0x5F0970: a plane (normal, distance) in the space of the matrix; the distance is returned */
static float turned_plane(uint32_t matrix, const float *plane, float32x4_t *normal)
{
    float32x4_t n = load_xyz(plane), at = vaddq_f32(vmulq_n_f32(n, -plane[3]), load_xyz(FLOATS(matrix) + 12));
    at = turned(matrix, at);
    n = turned(matrix, n);
    float k = 1.0f / root_of(dot_xyz(n, n));
    *normal = vmulq_n_f32(n, k);
    return -k * dot_xyz(n, at);
}

static inline uint32_t light(void) { return MEM32(LIGHTS) + 264 * MEM32(LIGHT_NUMBER); }
static float32x4_t light_from(uint32_t matrix, uint32_t eye) { return turned(matrix, vsubq_f32(load_xyz(FLOATS(light())), load_xyz(FLOATS(eye)))); }

static int split_view(void)             /* 0x46F2D0 */
{
    if (MEM32(0x6D9734) != 1) return 0;
    RECOMP_CALL(sub_00405B50);
    return g_eax != 0;
}

static void light_rows(uint32_t to, uint32_t frame)
{
    uint32_t flags = MEM32(FLAGS);
    MEM32(to + ROW_COUNT) = 0;
    if ((flags & 1) || !(flags & 0x842)) return;
    float32x4_t place;
    if (flags & 0x40) place = load_xyz(FLOATS(light() + 12));
    else if (split_view()) place = light_from(WORLD_VIEW, EYE);
    else place = light_from(VIEW, VIEW_EYE);
    float *rows = FLOATS(to + ROWS);
    store_xyz(rows, place);
    rows[3] = *FLOATS(light() + 0x60);
    MEM32(to + ROW_COUNT) = 1;
    g_ecx = SCENE;
    PUSH32(g_esp, frame);
    RECOMP_CALL(sub_00404DDB);
    vst1q_f32(rows + 4, vmulq_n_f32(vld1q_f32(FLOATS(g_eax)), 2.0f));
    rows[7] = *FLOATS(light() + 0x54);
    MEM32(to + ROW_COUNT) = 2;
}

void sub_004071A3(void)
{
    uint32_t start = g_esp;
    if (!cryo_native_on(0x004071A3u)) { sub_004071A3__lifted(); return; }
    uint32_t to = g_ecx;
    g_esp = start - 0x28;
    light_rows(to, start - 0x20);
    g_esp = start + 8;
}

void sub_00407E46(void)
{
    uint32_t start = g_esp, effect = MEM32(start + 4), to;
    if (!cryo_native_on(0x00407E46u) || !effect || !MEM8(effect + 0xAC)) { sub_00407E46__lifted(); return; }
    uint32_t vector = start - 0x84;
    if (MEM32(effect + 0x3C)) MEM32(effect + 0x38) = 1;
    uint32_t world = variable(effect, 0), all = variable(effect, 3), view = variable(effect, 5), projected = variable(effect, 2), by_light = variable(effect, 7),
             eye_in_view = variable(effect, 14), factors = variable(effect, 19), eye = variable(effect, 18), light_place = variable(effect, 43), bones = variable(effect, 21),
             light_way = variable(effect, 44), sun = variable(effect, 30), second_sun = variable(effect, 29);
    g_esp = start - 0x94;
    if (view) set_matrix(view, VIEW);
    if (all) set_matrix(all, ALL);
    if (world) set_matrix(world, WORLD);
    if ((to = variable(effect, 25)) != 0) {
        if (is_unit(VIEW)) {
            PUSH32(g_esp, MEM32(PLANE + 12));
            PUSH32(g_esp, PLANE);
            method(to, SET_FLOATS);
        } else {
            float32x4_t normal;
            float distance = turned_plane(VIEW, FLOATS(PLANE), &normal);
            *FLOATS(vector + 12) = distance;
            set_vector(to, vector, normal, distance);
        }
    }
    if (!(MEM32(FLAGS) & 2)) bones = light_place = eye_in_view = by_light = light_way = 0;
    if (projected) {
        static const float half[16] = {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, -0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, -0.5f, 0.5f, 0.0f, 1.0f};
        float *m = FLOATS(start - 0x40);
        multiply_4x4(m, FLOATS(WORLD), half);
        set_matrix(projected, start - 0x40);
    }
    if (by_light) set_matrix(by_light, LIGHT_MATRIX);
    if (factors) {
        g_esp -= 16;
        memcpy(GPTR(g_esp), GPTR(0x6DC9A4), 12);
        MEM32(g_esp + 12) = 0;
        method(factors, SET_FOUR);
    }
    if (sun) set_vector(sun, vector, turned(VIEW, load_xyz(FLOATS(0x8826A88))), 0.0f);
    if (second_sun) set_vector(second_sun, vector, turned(VIEW, load_xyz(FLOATS(0x8826A94))), 0.0f);
    if (eye_in_view) set_vector(eye_in_view, vector, turned(VIEW, load_xyz(FLOATS(0x6B5584))), 0.0f);
    if (eye) set_vector(eye, vector, turned(VIEW, vsubq_f32(load_xyz(FLOATS(EYE)), load_xyz(FLOATS(VIEW_EYE)))), *FLOATS(0x6DC894) * 512.0f);
    if (light_way) set_vector(light_way, vector, turned(VIEW, load_xyz(FLOATS(light() + 0x30))), 0.0f);
    if (light_place) {
        float32x4_t place = light_from(VIEW, VIEW_EYE);
        set_vector(light_place, vector, place, *FLOATS(light() + 0x54) + 64.0f);
    }
    if (bones) {
        g_ecx = BONES;
        PUSH32(g_esp, 0);
        RECOMP_CALL(sub_004071A3);
        PUSH32(g_esp, 32);
        PUSH32(g_esp, (uint32_t)((int32_t)MEM32(BONES + ROW_COUNT) / 2));
        PUSH32(g_esp, BONES + ROWS);
        method(bones, SET_ARRAY);
    }
    PUSH32(g_esp, effect);
    RECOMP_CALL(sub_00406456);
    PUSH32(g_esp, effect);
    RECOMP_CALL(sub_004051D2);
    PUSH32(g_esp, effect);
    RECOMP_CALL(sub_00405AE7);
    g_esp = start + 4;
}
