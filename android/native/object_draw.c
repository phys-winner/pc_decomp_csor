/* The objects of the map around the camera, for every picture (the frame and each shadow):
 *   0x491900 (thunk 0x408EE5) cdecl ()         every object of the 3 x 3 cells that is drawn on its own, then the script of the objects
 *   0x4A0D80 (thunk 0x40680C) cdecl (object)   one of them: takes the place of its body, asks whether it is in sight, and draws it
 * Most of them are not in sight. What is done until that is known is done here, with the place, the turn and the velocity read straight from the actor of
 * PhysXCore. An object in sight runs in the lifted body from the start: that writes the same place, velocity and flag again. */
#include "engine_math.h"
#include "bodies.h"
#include "physx_actor.h"

void sub_00408EE5__lifted(void);
void sub_0040680C__lifted(void);
void sub_00401591(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { LISTS = 0x4ACF430, OBJECTS = 0xB90068, OBJECT = 0x104, TYPES = 0xB90058, TYPE = 0xA4, MODELS = 0x6BA474, MODEL_COUNT = 0x6BA47C, MODEL = 0x8E5C,
       WORLD = 0x87B8D7C, HELD = 0x8781104, PLACES = 0x76218C0, PLACE_COUNT = 0x76218C8, PLACE = 0x564, HERE = 0x1F80DD0, ON_ITS_OWN = 0x80000,
       SPEED = 0x6DCB6C, SIGHT = 0x6D69EC, VALUES = 0x87E1998 };
#define FLOATS(va) ((float *)GPTR(va))

static inline float value(uint32_t number) { return *FLOATS(VALUES + 4 * MEM32(number)); }

/* 0x4961C0 */
static inline int in_sight(uint32_t planes, float32x4_t middle, float radius)
{
    const float *plane = FLOATS(planes);
    for (int i = 0; i < 6; ++i, plane += 4) if ((float)((double)dot_xyz(vld1q_f32(plane), middle) - plane[3]) <= -radius) return 0;
    return 1;
}

/* 0x497010: a place is seen through some openings, and the point through none of them */
static inline int hidden(uint32_t place, float32x4_t point)
{
    int32_t count = (int32_t)MEM32(place + 0x250);
    uint32_t planes = MEM32(place + 0x248);
    if (!count) return 0;
    for (int32_t i = 0; i < count; ++i) if (in_sight(planes + 0x64 * (uint32_t)i, point, 0.0f)) return 0;
    return 1;
}

/* no rotation makes more of a middle at the origin than zero: true for one of ordinary numbers */
static inline int ordinary(uint32_t actor, uint32_t core)
{
    const float *turn = FLOATS(core ? core + 0x18C : actor + 0x40);
    float32x4_t most = vabsq_f32(vld1q_f32(turn));
    if (!core) most = vmaxq_f32(most, vmaxq_f32(vabsq_f32(vld1q_f32(turn + 4)), vabsq_f32(vld1q_f32(turn + 5))));
    return vminvq_u32(vcleq_f32(most, vdupq_n_f32(1e6f))) != 0;
}

/* The middle of an object with a body; 0: a body of another kind, nothing is written then. */
static int follow_body(uint32_t object, uint32_t type, uint32_t body, float32x4_t *middle)
{
    uint32_t actor = MEM32(body + 8), core;
    int32_t part = (int32_t)MEM32(type + 0xA0);
    float32x4_t place, off = vdupq_n_f32(0.0f), scale = vdupq_n_f32(128.0f);
    if (!actor || (core = core_of(actor)) == OTHER_CLASS || !ordinary(actor, core)) return 0;
    place = vmulq_f32(load_xyz(FLOATS(position_in(actor, core))), scale);
    if (part >= 0) {
        uint32_t parts = MEM32(0x6BEB94) + 0xF0 * (uint32_t)part;
        int32_t first = (int32_t)MEM32(parts + 0xE0);
        if (first <= (int32_t)MEM32(parts + 0xE4)) off = load_xyz(FLOATS(MEM32(0x87B8D54) + 0x1140 * (uint32_t)first + 0x24));
    }
    if ((vmaxvq_u32(vtstq_u32(vreinterpretq_u32_f32(off), vdupq_n_u32(0x7FFFFFFF))) | vmaxvq_u32(vsetq_lane_u32(0, vceqzq_f32(place), 3))) != 0) {
        float pose[12], *r = pose + 3;
        own_pose(actor, pose);
        double x = vgetq_lane_f32(off, 0), y = vgetq_lane_f32(off, 1), z = vgetq_lane_f32(off, 2);
        off = (float32x4_t){(float)((r[3] * y + r[0] * x) + r[6] * z), (float)((r[1] * x + r[4] * y) + r[7] * z), (float)((r[2] * x + r[5] * y) + r[8] * z), 0.0f};
        place = vsubq_f32(place, off);
    }
    *middle = place;
    store_xyz(FLOATS(object + 0x18), place);
    if (MEM32(HELD) == MEM32(object + 0x3C)) *FLOATS(SPEED + 4) = -1.0f;
    else store_xyz(FLOATS(SPEED), core ? vmulq_f32(load_xyz(FLOATS(core + 0x170)), scale) : vdupq_n_f32(0.0f));
    MEM32(body + 0x10) &= 0xF7FFFFFFu;
    return 1;
}

/* Is there something to draw? */
static int wanted(uint32_t object)
{
    uint32_t type = MEM32(TYPES) + TYPE * MEM32(object + 4), name, model, body;
    int32_t number, place;
    float32x4_t middle;
    if (value(0x877E098) == 0.0f) return 0;
    if (!(name = MEM32(type + 0x40))) return 0;
    number = (int32_t)MEM32(type + 0x44);
    if (number < 0 || number >= (int32_t)MEM32(MODEL_COUNT)) return 1;
    model = MEM32(MODELS) + MODEL * (uint32_t)number;
    if (strcmp(GPTR(model), GPTR(name))) return 1;
    body = find_body(MEM32(WORLD) + 0x14, (int32_t)MEM32(object + 0x3C));
    if (!body) middle = load_xyz(FLOATS(object + 0x18));
    else if (!follow_body(object, type, body, &middle)) return 1;
    place = (int32_t)MEM32(object + 0x10);
    if (place >= 0 && place < (int32_t)MEM32(PLACE_COUNT)) {
        uint32_t at = MEM32(PLACES) + PLACE * (uint32_t)place;
        if (body) { if (!(MEM32(at + 0x54) & ON_ITS_OWN)) return 0; }
        else if ((uint32_t)place != MEM32(HERE) && hidden(at, middle)) return 0;
    }
    return in_sight(SIGHT, middle, *FLOATS(model + 0x224));
}

void sub_0040680C(void)
{
    if (!cryo_native_on(0x0040680Cu) || wanted(MEM32(g_esp + 4))) sub_0040680C__lifted();
    else g_esp += 4;
}

void sub_00408EE5(void)
{
    uint32_t S = g_esp, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi, always;
    if (!cryo_native_on(0x00408EE5u)) { sub_00408EE5__lifted(); return; }
    int32_t column = (int32_t)MEM32(0x6DC8A4) / 32, row = (int32_t)MEM32(0x6DC8A0) / 32;
    for (int32_t y = row - 1; y <= row + 1; ++y) for (int32_t x = column - 1; x <= column + 1; ++x) {
        uint32_t list = LISTS + 32 * (uint32_t)(16 * y + x);
        if (x < 0 || y < 0 || x > 15 || y > 15) continue;
        for (int32_t i = 0; i < (int32_t)MEM32(list + 8); ++i) {
            const uint16_t *numbers = GPTR(MEM32(list) + 2 * (uint32_t)i);
            uint32_t objects = MEM32(OBJECTS), object = objects + OBJECT * numbers[0];
            int32_t place = (int32_t)MEM32(object + 0x10);
            if ((int32_t)MEM32(list + 8) - i > 6) {
                __builtin_prefetch(GPTR(objects + OBJECT * numbers[6] + 4));
                __builtin_prefetch(GPTR(objects + OBJECT * numbers[6] + 0x3C), 1);
            }
            if (MEM8(object + 12) & 8 || place < 0 || place >= (int32_t)MEM32(PLACE_COUNT)) continue;
            if (!(MEM32(MEM32(PLACES) + PLACE * (uint32_t)place + 0x54) & ON_ITS_OWN)) continue;
            g_esp = S - 0x1C;
            PUSH32(g_esp, object);
            RECOMP_CALL(sub_0040680C);
        }
    }
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 4;
    always = (MEM32(0x6DC988) & 0x80) || value(0x877E020) == 0.0f;
    if (always && MEM32(0x6D972C) != 10) return;
    MEM8(0x6DE1F8) = (uint8_t)always;
    g_esp = S - 0xC;
    PUSH32(g_esp, 1);
    PUSH32(g_esp, MEM32(0x877CF90));
    RECOMP_CALL(sub_00401591);
    g_esp = S + 4;
}
