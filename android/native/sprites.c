/* The sprites of one frame: 0x492140 (thunk 0x409039) () asks the render script of every sprite object that can be seen,
 * 0x492800 (thunk 0x40798C) cdecl (position, size x, size y, red, green, blue, alpha) is how a script adds a sprite to the list.
 *
 * sprite object, 0x114 bytes at [0x1BC0E7C]: kind +0, flags +4, position +0x18, last position +0x24, distance +0x60 (0: any), colour of
 * the fog +0x94, its part +0xA4, place +0xD4.
 * list at 0x8FAAB0: count, kinds {count, ids +0x10, number of each +0x810}, flags or +8, and +0xC, two arrays of indices {pointer,
 * capacity, count} +0x4810 and +0x4820, largest kind +0x4830, records of 0x34 bytes +0x24834, at most 0x8000. */
#include "engine_math.h"
#include "emitter_ids.h"

void sub_00409039__lifted(void);
void sub_0040798C__lifted(void);
void sub_00409DEF(void);
void sub_004063ED(void);
void sub_0040134D(void);
void sub_0040883C(void);
void sub_004064E7(void);
void sub_004092A0(void);
void sub_0040A772(void);
void sub_00409DA9(void);
void sub_00404E08(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { OBJECT = 0x114, RECORD = 0x34, LIST = 0x8FAAB0, ORDER = 0x6DE278, FULL = 0x8000 };
#define F32(va) (*(float *)GPTR(va))
#define SCRIPT_VALUE(index_at) F32(0x87E1998u + 4 * MEM32(index_at))

typedef struct {
    float position[3], size[2];
    uint32_t colour, kind;
    uint16_t material, unused;
    float extra;
    uint32_t id, value, object;
    uint8_t late;
} sprite;

/* fistp qword with truncation, the low half */
static inline uint32_t whole(float v) { return fabsf(v) < 9.2233720368547758e18f ? (uint32_t)(int64_t)v : 0; }

void sub_0040798C(void)
{
    uint32_t sp = g_esp;
    const float *at = GPTR(MEM32(sp + 4)), *in = GPTR(sp + 8);
    if (!cryo_native_on(0x0040798Cu)) { sub_0040798C__lifted(); return; }
    /* closer than its distance times the opening of the view: outside. An unordered comparison counts as inside. */
    if (in[0] - at[2] < fabsf(at[0] * F32(0x6D6A68)) || in[1] - at[2] < fabsf(at[1] * F32(0x6D6A6C))) { g_esp = sp + 4; return; }
    const uint8_t *object = GPTR(MEM32(0x6DCB78));
    float red = in[2], green = in[3], blue = in[4], fog = *(const float *)(object + 0xA4);
    if (fog > 0.0f) {
        const float *c = (const float *)(object + 0x94);
        float part = 1.0f - fog, rest = 1.0f - part;
        red *= c[0] * rest + part;
        green *= c[1] * rest + part;
        blue *= c[2] * rest + part;
    }
    uint32_t material = MEM32(0x6DC994), count = MEM32(LIST);
    if ((int32_t)material < 0) { g_esp = sp + 4; return; }
    uint32_t flags = *(const uint32_t *)(object + 4), late = flags >> 5 & 1, use = MEM32(MEM32(0x877E148) + 0x2CC * (material & 0xFFFF) + 0x298);
    MEM32(LIST + 0x0C) &= use;
    MEM32(LIST + 8) |= use;
    if ((int32_t)count < FULL) {
        sprite *to = GPTR(LIST + 0x24834 + RECORD * count);
        MEM32(LIST) = count + 1;
        memcpy(to->position, at, 12);
        memcpy(to->size, in, 8);
        to->colour = (((whole(255.0f * in[5]) << 8 | whole(red * 255.0f)) << 8) | whole(green * 255.0f)) << 8 | whole(blue * 255.0f);
        uint32_t kind = to->kind = *(const uint32_t *)object;
        to->material = (uint16_t)material;
        to->extra = F32(0x6DCBA8);
        to->id = *(const uint32_t *)(object + 0x64);
        to->value = *(const uint32_t *)(object + 0x68);
        to->object = MEM32(0x6DCB90);
        to->late = (uint8_t)late;
        if (!late) {
            uint32_t number = LIST + 0x810 + 4 * kind;
            if (kind > MEM32(LIST + 0x4830)) MEM32(LIST + 0x4830) = kind;
            if (MEM32(number) == 0) {
                uint32_t kinds = MEM32(LIST + 4);
                MEM32(LIST + 0x10 + 4 * kinds) = kind;
                MEM32(LIST + 4) = kinds + 1;
            }
            MEM32(number) += 1;
        } else {
            uint32_t list = LIST + (flags & 4 ? 0x4820 : 0x4810), n = MEM32(list + 8);
            if ((int32_t)n < (int32_t)MEM32(list + 4)) {
                MEM32(MEM32(list) + 4 * n) = count;
                MEM32(list + 8) = n + 1;
            } else {
                MEM32(sp - 4) = count;
                g_esp = sp - 0x74;
                PUSH32(g_esp, sp - 4);
                g_ecx = list;
                RECOMP_CALL(sub_00404E08);
            }
        }
    }
    g_esp = sp + 4;
}

/* 0x5EAD60: the rows of the camera at 0x8860AC0 times a vector */
static inline float32x4_t to_view(float32x4_t v) { return rotate_rows(GPTR(0x8860AC0), v); }

static inline int seen(const uint8_t *object, float32x4_t view)
{
    float distance = *(const float *)(object + 0x60), z = vgetq_lane_f32(view, 2);
    double before = (double)distance - z;
    if (distance == 0.0f) return 1;
    return !((double)distance - 8.0 < z || (double)fabsf(vgetq_lane_f32(view, 0)) * F32(0x6D6A68) > before ||
             (double)fabsf(vgetq_lane_f32(view, 1)) * F32(0x6D6A6C) > before);
}

/* The player's setting "haze off" (cryo_haze_value() 3): the haze of the weather is treated like a sprite outside the view.
 *
 * Its texture and its material do not tell: breath, the cold steam of creatures, dust of breaking ice, flares and the frost beam use the same ones, and
 * the game puts all of them into one draw. Two names do. The kind gfx_snowyhaze_around fills the air around the camera, only levels use it. The kind
 * gfx_snowyhaze is weather when an emitter with one of the names below threw it; these are the ones of all levels that are wind, drifting snow or haze
 * wherever the name is used (checked: every emitter of every level). Without an emitter (breath, hits, creatures) or with another name it is drawn.
 *
 * kinds: 0x70 bytes at [0x1BC0E5C], name +0. emitter of a sprite: its id at +0xA8; ids {data, -, count} at 0x4AD1470; records of 0x484 bytes at
 * [0x4AD1460], name +0xB0 (32 bytes), as in the engine's own search by name, 0x4FD8C0. */
extern int cryo_haze_value(void) __attribute__((weak));       /* r10_halfpart.h */
extern void void_log(const char *fmt, ...);

static int is_name(uint32_t at, const char *name)
{
    for (const uint8_t *p = GPTR(at);; ++p, ++name) {
        uint32_t c = *p;
        if (c - 'A' < 26u) c += 'a' - 'A';
        if (c != (uint8_t)*name) return 0;
        if (!c) return 1;
    }
}

static int weather_haze(const uint8_t *object)
{
    static const char *const weather[] = {
        "blizzard", "snow_blizzard", "wind01", "wind01_haze", "wind_snow_dust", "haze", "haze_beyond", "name_haze", "snow_haze", "snow_haze_flow", "vent_snow_haze",
        "snowdust", "snow_dust", "side_snow", "canion_snow01", "canion_snow02", "canion_snow03_", "emitter12", "emitter13", "emitter14", "emitter15",
    };
    const uint32_t kind = MEM32(0x1BC0E5C) + 0x70 * *(const uint32_t *)object;
    if (is_name(kind, "gfx_snowyhaze_around")) return 1;
    if (!is_name(kind, "gfx_snowyhaze")) return 0;
    const int32_t place = place_of_id(GPTR(MEM32(0x4AD1470)), (int32_t)MEM32(0x4AD1478), *(const int32_t *)(object + 0xA8));
    if (place < 0) return 0;
    for (unsigned i = 0; i < sizeof weather / sizeof *weather; ++i)
        if (is_name(MEM32(0x4AD1460) + 0x484 * (uint32_t)place + 0xB0, weather[i])) return 1;
    return 0;
}

static void report(int off, unsigned hidden)
{
    static int was;
    static unsigned frames, sum;
    if (off != was) void_log("[cryo] haze of the weather %s", off ? "off" : "on");
    if (off != was || !off) frames = sum = 0;
    was = off;
    if (!off) return;
    sum += hidden;
    if (++frames % 600 == 0) { void_log("[cryo] haze of the weather off: %u sprites per frame not drawn", sum / 600); sum = 0; }
}

static void draw(uint32_t at, uint32_t index, float32x4_t view, uint32_t sp)
{
    uint8_t *object = GPTR(at);
    const float *f = (const float *)object;
    float *values = GPTR(0x6DCB54);
    uint32_t first = MEM32(0x877D0A4), second = MEM32(0x877D0A8), third = MEM32(0x877D1D4);
    MEM32(0x6DCB78) = at;
    MEM32(0x6DCB90) = index;
    store_xyz(values + 6, load_xyz(f + 9));         /* 6DCB6C */
    store_xyz(values + 3, load_xyz(f + 6));         /* 6DCB60 */
    MEM32(0x6DCB80) = at + 0x80;
    MEM32(0x6DCB88) = at + 0x7C;
    MEM32(0x6DCB8C) = at + 0xE8;
    store_xyz(values, view);
    store_xyz(values + 19, load_xyz(f + 21));       /* 6DCBA0 */
    store_xyz(values + 16, load_xyz(f + 18));       /* 6DCB94 */
    MEM32(0x877C518) = *(uint32_t *)(object + 0x64);
    F32(0x87E1998u + 4 * first) = (float)*(int32_t *)(object + 0x64);
    F32(0x87E1998u + 4 * second) = (float)*(int32_t *)(object + 0x68);
    F32(0x87E1998u + 4 * third) = -vgetq_lane_f32(view, 2);
    MEM32(0x6DCB7C) = *(uint32_t *)(object + 0x74);
    *(uint32_t *)(object + 4) |= 0x100;
    g_esp = sp;
    PUSH32(g_esp, 1);
    PUSH32(g_esp, MEM32(0x877E168) + 0x2CC * MEM32(MEM32(0x1BC0E5C) + 0x70 * *(uint32_t *)object + 0x48));
    PUSH32(g_esp, 0);
    RECOMP_CALL(sub_00409DEF);
    if (MEM8(0x6DCB50) | MEM8(0x6DCB51) | MEM8(0x6DCB53)) {     /* the render states that the script has changed */
        g_esp = sp;
        g_ecx = 0x6DC978;
        RECOMP_CALL(sub_004063ED);
    }
    MEM8(0x6DC987) = 0;
}

/* 0x490F70: the records in the order of their kinds */
static void order(uint32_t list)
{
    uint32_t sum = 0;
    for (int32_t i = 0; i < (int32_t)MEM32(list + 4); ++i) {
        uint32_t kind = list + 4 * MEM32(list + 0x10 + 4 * (uint32_t)i);
        MEM32(kind + 0x1010) = sum;
        sum += MEM32(kind + 0x810);
    }
    for (uint32_t i = 0; (int32_t)i < (int32_t)MEM32(list); ++i) {
        uint32_t kind = list + 4 * MEM32(list + 0xC834 + 0x108 * i);
        MEM32(list + 0x4834 + 4 * (MEM32(kind + 0x1010) + MEM32(kind + 0x1810))) = i;
        MEM32(kind + 0x1810) += 1;
    }
}

void sub_00409039(void)
{
    uint32_t entry = g_esp, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp, i;
    if (!cryo_native_on(0x00409039u)) { sub_00409039__lifted(); return; }
    if (SCRIPT_VALUE(0x877E0A4) != 0.0f) { g_esp = entry + 4; return; }
    MEM8(0x6DC987) = 0;
    const int off = cryo_haze_value && cryo_haze_value() == 3;
    unsigned hidden = 0;
    for (i = 0; (int32_t)i < (int32_t)MEM32(0x1BC0E84); ++i) {
        uint32_t at = MEM32(0x1BC0E7C) + OBJECT * i;
        const uint8_t *object = GPTR(at);
        int32_t place = *(const int32_t *)(object + 0xD4);
        uint32_t flags = *(const uint32_t *)(object + 4);
        __builtin_prefetch(object + 2 * OBJECT + 4);
        __builtin_prefetch(object + 2 * OBJECT + 0x60);
        __builtin_prefetch(object + 2 * OBJECT + 0xD4);
        SCRIPT_VALUE(0x877D21C) = (float)(int32_t)i;
        if (!(flags & 8) && place >= 0 && (MEM32(MEM32(0x76218C0) + 0x564 * (uint32_t)place + 0x54) & 0x10000)) continue;
        if (MEM8(0x6BAFE0) && (flags & 0x1000000)) continue;
        float32x4_t view = to_view(vsubq_f32(load_xyz((const float *)(object + 0x18)), load_xyz(GPTR(0x6D69E0))));
        if (!seen(object, view)) continue;
        if (off && weather_haze(object)) ++hidden;
        else draw(at, i, view, entry - 0x2C);
    }
    report(off, hidden);
    MEM32(0x6DCB78) = 0;
    MEM32(0x6DCB7C) = 0;
    g_ebx = 0;
    g_edi = i;
    g_esp = entry - 0x24;
    RECOMP_CALL(sub_0040134D);
    g_esp = entry - 0x24;
    PUSH32(g_esp, 0x490D20);
    PUSH32(g_esp, MEM32(0x8FF2D8) - 1);
    PUSH32(g_esp, 0);
    PUSH32(g_esp, MEM32(0x8FF2D0));
    RECOMP_CALL(sub_0040883C);
    static void (*const step[])(void) = {sub_004064E7, sub_004092A0, sub_0040A772, sub_00409DA9};
    static const uint32_t self[] = {LIST, LIST, 0, ORDER};
    for (int k = 0; k < 4; ++k) {
        g_esp = entry - 0x24;
        if (self[k]) g_ecx = self[k];
        RECOMP_CALL(step[k]);
    }
    order(ORDER);
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 4;
}
