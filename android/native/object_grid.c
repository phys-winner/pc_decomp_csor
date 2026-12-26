/* 0x5E77A0 (own symbol) thiscall (x first, x last, y first, y last): a line against the objects of the map, which lie in 16 x 16 lists of numbers.
 * this: from +8, to +0xC8, way +0x188, model of the object in hand +0x71C. The original asks 0x5E74D0 for each; that looks up the body of the object and
 * finds for nearly all of them that the ball around the model is not met. Here the ball comes first, for the others 0x5E74D0 is asked as before. The
 * body then only counts for what stays at +0x71C, so it is looked up for the last object alone. */
#include "engine_math.h"
#include "bodies.h"

void sub_005E77A0__lifted(void);
void sub_004010D7(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { LISTS = 0x4ACF430, OBJECTS = 0xB90068, OBJECT = 0x104, TYPES = 0xB90058, TYPE = 0xA4, WORLD = 0x87B8D7C, HELD = 0x8781104, MODEL = 0x71C, LATE = 32 };
#define FLOATS(va) ((const float *)GPTR(va))

typedef struct { float32x4_t from, to, way; } line_t;

static inline void read_line(line_t *line, uint32_t self)
{
    line->from = load_xyz(FLOATS(self + 8));
    line->to = load_xyz(FLOATS(self + 0xC8));
    line->way = load_xyz(FLOATS(self + 0x188));
}

/* 0x5EB5A0 and 0x548B90: is the line nearer to the middle than the radius, and the middle between its ends; the start is moved back by the radius */
static inline int meets_ball(const line_t *line, float32x4_t middle, float radius)
{
    float32x4_t to = vsubq_f32(middle, line->from), start, whole;
    double x = vgetq_lane_f32(to, 0), y = vgetq_lane_f32(to, 1), z = vgetq_lane_f32(to, 2);
    double ux = vgetq_lane_f32(line->way, 0), uy = vgetq_lane_f32(line->way, 1), uz = vgetq_lane_f32(line->way, 2);
    double cx = (float)(z * uy - uz * y), cy = (float)(uz * x - z * ux), cz = (float)(y * ux - uy * x);
    if (!(radius > sqrtf((float)((cx * cx + cy * cy) + cz * cz)))) return 0;
    start = vsubq_f32(line->from, vmulq_n_f32(line->way, radius));
    whole = vsubq_f32(line->to, start);
    return !(dot_xyz(vsubq_f32(middle, start), whole) < 0.0f) && !(dot_xyz(vsubq_f32(line->to, middle), whole) < 0.0f);
}

/* has the object a body that takes part */
static int alive(uint32_t object)
{
    uint32_t id = MEM32(object + 0x3C), body = find_body(MEM32(WORLD) + 0x14, (int32_t)id);
    return body && !(MEM32(body + 0x10) & 0x24000000) && MEM32(HELD) != id;
}

static void settle(uint32_t self, const uint32_t *late, uint32_t count)
{
    while (count--) {
        if (!alive(late[count])) continue;
        MEM32(self + MODEL) = MEM32(late[count] + 0x78);
        return;
    }
}

void sub_005E77A0(void)
{
    uint32_t S = g_esp, self = g_ecx, late[LATE], waiting = 0;
    int32_t x0 = (int32_t)MEM32(S + 4), x1 = (int32_t)MEM32(S + 8), y0 = (int32_t)MEM32(S + 12), y1 = (int32_t)MEM32(S + 16);
    line_t line;
    if (!cryo_native_on(0x005E77A0u) || y0 < -0x4000000 || y1 > 0x4000000) { sub_005E77A0__lifted(); return; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > 15) x1 = 15;
    if (y1 > 15) y1 = 15;
    read_line(&line, self);
    for (int32_t y = y0; y <= y1; ++y) for (int32_t x = x0; x <= x1; ++x) {
        uint32_t list = LISTS + 32 * (uint32_t)(16 * y + x);
        for (int32_t i = 0; i < (int32_t)MEM32(list + 8); ++i) {
            const uint16_t *numbers = GPTR(MEM32(list) + 2 * (uint32_t)i);
            uint32_t number = *numbers, objects = MEM32(OBJECTS), object = objects + OBJECT * number, model;
            if ((int32_t)MEM32(list + 8) - i > 8) {
                uint32_t later = objects + OBJECT * numbers[8];
                __builtin_prefetch(GPTR(later + 4));
                __builtin_prefetch(GPTR(later + 0x78));
                __builtin_prefetch(GPTR(MEM32(objects + OBJECT * numbers[4] + 0x78) + 0x224));
            }
            if (MEM8(object + 12) & 8 || !MEM32(MEM32(TYPES) + TYPE * MEM32(object + 4) + 0x40)) continue;
            model = MEM32(object + 0x78);
            if (model && !meets_ball(&line, load_xyz(FLOATS(object + 0x18)), *FLOATS(model + 0x224))) {
                if ((int32_t)MEM32(object + 0x3C) < 0) {
                    MEM32(self + MODEL) = model;
                    waiting = 0;
                } else {
                    if (waiting == LATE) { settle(self, late, waiting); waiting = 0; }
                    late[waiting++] = object;
                }
                continue;
            }
            if ((int32_t)MEM32(object + 0x3C) >= 0 && !alive(object)) continue;
            waiting = 0;
            g_esp = S - 0x18;
            PUSH32(g_esp, number);
            g_ecx = self;
            RECOMP_CALL(sub_004010D7);
            read_line(&line, self);
        }
    }
    settle(self, late, waiting);
    g_esp = S + 0x14;
}
