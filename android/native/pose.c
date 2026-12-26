/* Points of a model from its bones:
 *   0x5D41C0 (thunk 0x4075E0) thiscall (model)               every point by its first bone, the ones with a weight below 1 by both
 *   0x5D6580 (thunk 0x40A475) thiscall (actor, model)        bones, points, then all points turned by the actor's matrix
 *   0x5D4720 (thunk 0x40993A) cdecl (actor, model)           the bones' origins turned and moved to the actor
 *   0x5D4E40 (thunk 0x4094E4) thiscall (box, model, moved)   box around the bones' origins, the result in eax
 *
 * bones (this): 196 rotations 3x3, moved origins +0x1B90. model: points +0xE0, bones +0xE8, flags +0xEC, rest points +0x2A0, turned
 * points +0x2A4, points relative to the bone +0x2A8, posed points +0x2AC, first bone of each point (u8) +0x2D0, second one +0x2D4,
 * weight of the first +0x2D8, points with one bone +0x2E0, per bone (0x30 bytes): origin +0x2658, rest origin +0x4B18.
 *
 * The original copies all points, moves them, and for the second bone does all of it again, also for the points that do not have one.
 * The sums stay in double, rounded once. A product of two floats is exact in double, so a fused multiply-add gives the same bits here. */
#include "engine_math.h"

void sub_004075E0__lifted(void);
void sub_0040A475__lifted(void);
void sub_0040993A__lifted(void);
void sub_004094E4__lifted(void);
void sub_004075E0(void);
void sub_00402568(void);
void sub_00403D82(void);
void sub_004022C5(void);
void sub_0040A731(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { TURN = 0x8860A9C };
#define FLOATS(va) ((float *)GPTR(va))

struct turn { float64x2_t xy[3], z[3]; };              /* the columns of a 3x3 */

MATH struct turn load_turn(const float *m)
{
    struct turn t;
    float32x4x3_t column = vld3q_f32(m);                /* reads 3 floats behind the matrix */
    for (int i = 0; i < 3; ++i) {
        t.xy[i] = vcvt_f64_f32(vget_low_f32(column.val[i]));
        t.z[i] = vcvt_high_f64_f32(column.val[i]);
    }
    return t;
}

/* ((x * column 0 + y * column 1) + z * column 2) + move */
MATH float32x4_t turned(const struct turn *t, float32x4_t point, float64x2_t move_xy, float64x2_t move_z)
{
    float64x2_t xy = vcvt_f64_f32(vget_low_f32(point)), z = vcvt_high_f64_f32(point);
    float64x2_t a = vfmaq_laneq_f64(vfmaq_laneq_f64(vmulq_laneq_f64(t->xy[0], xy, 0), t->xy[1], xy, 1), t->xy[2], z, 0);
    float64x2_t b = vfmaq_laneq_f64(vfmaq_laneq_f64(vmulq_laneq_f64(t->z[0], xy, 0), t->z[1], xy, 1), t->z[2], z, 0);
    return vcvt_high_f32_f64(vcvt_f32_f64(vaddq_f64(a, move_xy)), vaddq_f64(b, move_z));
}

struct bone { struct turn turn; float64x2_t xy, z; float32x4_t rest; uint32_t index; };

MATH void load_bone(struct bone *b, const float *bones, const uint8_t *model, uint32_t index)
{
    float32x4_t origin = load_xyz((const float *)(model + 0x2658 + 0x30 * index));
    b->turn = load_turn(bones + 9 * index);
    b->xy = vcvt_f64_f32(vget_low_f32(origin));
    b->z = vcvt_high_f64_f32(origin);
    b->rest = load_xyz((const float *)(model + 0x4B18 + 0x30 * index));
    b->index = index;
}

static inline int apart(uint32_t a, uint32_t a_size, uint32_t b, uint32_t b_size) { return a + (uint64_t)a_size <= b || b + (uint64_t)b_size <= a; }

static void pose(const float *bones, const uint8_t *model, uint32_t count)
{
    const uint32_t *field = (const uint32_t *)model;
    const uint8_t *first = GPTR(field[0x2D0 / 4]), *second = GPTR(field[0x2D4 / 4]);
    const float *weight = GPTR(field[0x2D8 / 4]);
    int relative = (field[0xEC / 4] & 0x2000) != 0, two = field[0x2E0 / 4] < count;
    const float *from = GPTR(field[(relative ? 0x2A8 : 0x2A0) / 4]);
    float *to = GPTR(field[0x2AC / 4]);
    struct bone a, b;
    load_bone(&a, bones, model, first[0]);
    if (two) load_bone(&b, bones, model, second[0]);
    for (uint32_t i = 0; i < count; ++i, from += 3, to += 3) {
        float32x4_t point = load_xyz(from), posed;
        if (first[i] != a.index) load_bone(&a, bones, model, first[i]);
        if (relative) point = vaddq_f32(a.rest, point);
        posed = turned(&a.turn, vsubq_f32(point, a.rest), a.xy, a.z);
        if (two && weight[i] < 1.0f) {
            if (second[i] != b.index) load_bone(&b, bones, model, second[i]);
            posed = vaddq_f32(vmulq_n_f32(posed, weight[i]), vmulq_n_f32(turned(&b.turn, vsubq_f32(point, b.rest), b.xy, b.z), 1.0f - weight[i]));
        }
        store_xyz(to, posed);
    }
}

void sub_004075E0(void)
{
    uint32_t sp = g_esp, model = MEM32(sp + 4), count = MEM32(model + 0xE0), to = MEM32(model + 0x2AC), size = 12 * count;
    if (!cryo_native_on(0x004075E0u) || count > 0x100000 || !apart(to, size, model, 0x6FD8) || !apart(to, size, g_ecx, 0x1B90) ||
        !apart(to, size, MEM32(model + ((MEM32(model + 0xEC) & 0x2000) ? 0x2A8 : 0x2A0)), size) || !apart(to, size, MEM32(model + 0x2D0), count) ||
        !apart(to, size, MEM32(model + 0x2D4), count) || !apart(to, size, MEM32(model + 0x2D8), 4 * count)) {
        sub_004075E0__lifted();
        return;
    }
    if (count) pose(GPTR(g_ecx), GPTR(model), count);
    g_esp = sp + 8;
}

static void turn_all(uint32_t model)
{
    uint32_t count = MEM32(model + 0xE0);
    const float *from = GPTR(MEM32(model + 0x2AC));
    float *to = GPTR(MEM32(model + 0x2A4));
    struct turn turn = load_turn(GPTR(TURN));
    float64x2_t zero = vdupq_n_f64(-0.0);              /* adding it changes nothing, not even the sign of a zero */
    for (uint32_t i = 0; i < count; ++i, from += 3, to += 3) store_xyz(to, turned(&turn, load_xyz(from), zero, zero));
}

void sub_0040A475(void)
{
    uint32_t entry = g_esp, actor = MEM32(entry + 4), model = MEM32(entry + 8), bones = g_ecx, sp = entry - 0x40;
    uint32_t ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp, size = 12 * MEM32(model + 0xE0);
    if (!cryo_native_on(0x0040A475u) || !apart(MEM32(model + 0x2A4), size, MEM32(model + 0x2AC), size) || !apart(MEM32(model + 0x2A4), size, TURN, 36) ||
        !apart(MEM32(model + 0x2A4), size, model, 0x6FD8)) { sub_0040A475__lifted(); return; }
    g_esp = sp;
    PUSH32(g_esp, 1);
    PUSH32(g_esp, model);
    PUSH32(g_esp, actor);
    RECOMP_CALL(sub_00402568);
    g_esp = sp;
    PUSH32(g_esp, model);
    g_ecx = bones;
    RECOMP_CALL(sub_004075E0);
    g_esp = sp;
    PUSH32(g_esp, 0);
    PUSH32(g_esp, TURN);
    g_ecx = actor;
    RECOMP_CALL(sub_00403D82);
    float scale = *FLOATS(actor + 0x1AC), *turn = FLOATS(TURN);
    for (int i = 0; i < 9; ++i) turn[i] *= scale;
    turn_all(model);
    g_eax = MEM32(model + 0xE0) ? entry - 0x30 : TURN;
    if ((int32_t)MEM32(actor + 0x20C) > 0) {
        memcpy(GPTR(entry - 0x24), turn, 36);
        g_esp = sp;
        g_ecx = entry - 0x24;
        RECOMP_CALL(sub_004022C5);
        g_esp = sp - 0x0C;
        memcpy(GPTR(g_esp), GPTR(actor + 0x1DF0), 12);
        PUSH32(g_esp, entry - 0x24);
        PUSH32(g_esp, MEM32(actor + 0x20C));
        PUSH32(g_esp, model);
        g_ecx = 0x87B8D78;
        RECOMP_CALL(sub_0040A731);
    }
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 12;
}

void sub_0040993A(void)
{
    uint32_t sp = g_esp, actor = MEM32(sp + 4), model = MEM32(sp + 8), count = MEM32(model + 0xE8);
    if (!cryo_native_on(0x0040993Au) || count > 196 || !apart(actor, 0x1E00, model, 0x6FD8)) { sub_0040993A__lifted(); return; }
    struct turn turn = load_turn(GPTR(TURN));
    float64x2_t zero = vdupq_n_f64(-0.0);
    float32x4_t move = load_xyz(FLOATS(actor + 0x1DF0));
    const float *from = FLOATS(model + 0x2658);
    float *to = FLOATS(actor + 0x24C);
    for (uint32_t i = 0; i < count; ++i, from += 12, to += 3) store_xyz(to, vaddq_f32(turned(&turn, load_xyz(from), zero, zero), move));
    MEM32(actor + 0x17C) |= 0x10000;
    g_esp = sp + 4;
}

void sub_004094E4(void)
{
    uint32_t sp = g_esp, box = MEM32(sp + 4), model = MEM32(sp + 8), count = MEM32(model + 0xE8), moved = MEM8(sp + 12);
    const float *at = moved ? FLOATS(g_ecx + 0x1B90) : FLOATS(model + 0x2658);
    float32x4_t low = vdupq_n_f32(3.4028234663852886e38f), high = vnegq_f32(low);
    if (!cryo_native_on(0x004094E4u) || count > 196 || !apart(box, 24, moved ? g_ecx + 0x1B90 : model, moved ? 0x930 : 0x6FD8) || !apart(box, 24, model + 0xE8, 4)) {
        sub_004094E4__lifted();
        return;
    }
    for (uint32_t i = 0; i < count; ++i, at += moved ? 3 : 12) grow_box(&low, &high, load_xyz(at));
    store_xyz(FLOATS(box), low);
    store_xyz(FLOATS(box) + 3, high);
    g_eax = box;
    g_esp = sp + 16;
}
