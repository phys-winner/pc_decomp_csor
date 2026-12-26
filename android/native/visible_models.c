/* The table of models: records of 0x1F8C bytes at [0x8782C24], their number at 0x8782C2C.
 *   0x494670 (thunk 0x403238) cdecl ()        draws every model that can be seen: 0x494100 (index) for each
 *   0x494320 (thunk 0x40AF0B) cdecl ()        gathers the bodies and models that throw a shadow: 0x4A1690 and 0x493F90 for each
 *   0x549820 (thunk 0x4094B7) cdecl (number)  the first active record with this number, -1 without one
 * Of a record they read: number +0xDC, flags +0xD8 and +0x17C, kind +0x164 (records of 0x2E78 bytes at [0x8782C14], flags +0x2E68), state +0xC6C
 * (0 and 2: not there), +0xC78, place +0xC7C, box +0xED4, middle +0xF10. The records are two pages long, so nothing of the next one is ever
 * in the cache: both loops ask for it ahead of time. The boxes go to the guest's tests where they lie, the original copied them first. */
#include "engine_math.h"

void sub_00403238__lifted(void);
void sub_004094B7__lifted(void);
void sub_0040AF0B__lifted(void);
void sub_00405925(void);
void sub_00409C55(void);
void sub_0040B230(void);
void sub_0060E030(void);
void sub_00404C96(void);
void sub_004069FB(void);
void sub_00402685(void);
void sub_00401276(void);
void sub_0040ABD2(void);
void sub_00406C6C(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { MODEL = 0x1F8C, KIND = 0x2E78, PLACE = 0x564, VOLUME = 0x64, PORTAL = 0x34 };
#define MODELS MEM32(0x8782C24u)
#define MODEL_COUNT MEM32(0x8782C2Cu)
#define FLOATS(va) ((float *)GPTR(va))
#define VARIABLE(slot) (*FLOATS(0x87E1998u + 4 * MEM32(slot)))
#define BIT(word, n) ((word) >> (n) & 1)

/* 0x491380: the box is in the volume of six planes */
static int box_in(uint32_t planes, uint32_t box, uint32_t sp)
{
    g_esp = sp;
    PUSH32(g_esp, box);
    g_ecx = planes;
    RECOMP_CALL(sub_00409C55);
    return LO8(g_eax);
}

/* 0x4785E0, 0x418A00: the box lies inside the box of a place, without touching it */
static int inside(const float *box, const float *place)
{
    const float *low = place + 0x74 / 4, *origin = place + 0xEC / 4;
    for (int i = 0; i < 3; ++i)
        if (!(low[i] + origin[i] < box[i]) || !(low[i + 3] + origin[i] > box[i + 3])) return 0;
    return 1;
}

/* 0x4916A0: every portal of the place has flag 1 */
static int all_shut(uint32_t place)
{
    int32_t portals = (int32_t)MEM32(place + 0x230);
    uint32_t flags = MEM32(place + 0x190) + 0x24;
    for (int32_t i = 0; i < portals; ++i, flags += PORTAL)
        if (!(MEM8(flags) & 1)) return 0;
    return 1;
}

/* 0x4915C0: the place was seen, but the box is in none of the volumes it was seen through */
static int out_of_sight(uint32_t place, uint32_t box, uint32_t sp)
{
    if (!MEM32(place + 0x250)) return 0;
    for (int32_t i = 0; i < (int32_t)MEM32(place + 0x250); ++i)
        if (box_in(MEM32(place + 0x248) + VOLUME * (uint32_t)i, box, sp)) return 0;
    return 1;
}

static int to_draw(uint32_t model, float distance, uint32_t sp)
{
    uint32_t kind = MEM32(MEM32(0x8782C14u) + KIND * MEM32(model + 0x164) + 0x2E68), flags = MEM32(model + 0xD8), place, at;
    if (BIT(kind, 13) || BIT(flags, 18)) return 1;
    if (*FLOATS(0x6DC894u) * 512.0f < distance) return 0;
    if (BIT(kind, 4)) {
        if (VARIABLE(0x877DECCu) == 0.0f || (int32_t)MEM32(0x8781104u) >= 0 || *FLOATS(0x8781074u) <= 0.0f) return 0;
        MEM32(model + 0xC7C) = MEM32(0x1F80DD0u);
    } else {
        int32_t only = (int32_t)MEM32(0x1F80EF4u);
        if ((only < 0 || (int32_t)MEM32(model + 0xDC) != only) && !box_in(0x6D69ECu, model + 0xED4, sp)) return 0;
    }
    place = MEM32(model + 0xC7C);
    at = MEM32(0x76218C0u) + PLACE * place;
    if (place != ~0u && !(MEM32(at + 0x54) & 0x80000)) {
        if (BIT(flags, 14)) {
            if (inside(FLOATS(model + 0xED4), FLOATS(at))) return 0;
        } else {
            if (!BIT(flags, 9) && !BIT(kind, 3)) return 0;
            if (BIT(MEM32(model + 0x17C), 11)) return 0;
            if (!BIT(kind, 11) && inside(FLOATS(model + 0xED4), FLOATS(at))) return 0;
            if (all_shut(at)) return 0;
        }
    }
    if (place == ~0u && MEM8(0x6DC988u) & 0x40) return 0;
    if ((int32_t)place < 0 || place == MEM32(0x1F80DD0u) || BIT(flags, 9) || BIT(kind, 3)) return 1;
    return !out_of_sight(at, model + 0xED4, sp);
}

static float stopwatch(uint32_t watch, uint32_t sp)
{
    g_esp = sp;
    PUSH32(g_esp, 1);
    g_ecx = watch;
    RECOMP_CALL(sub_00405925);
    return (float)fp_pop();
}

/* 0x54A790: the model is there, and not in a place that is switched off */
static inline int present(uint32_t model)
{
    uint32_t place = MEM32(model + 0xC7C);
    if ((int32_t)place >= 0 && MEM8(MEM32(0x76218C0u) + PLACE * place + 0x10D)) return 0;
    return (MEM32(model + 0xC6C) & ~2u) != 0;           /* 0 and 2 */
}

static inline void fetch_next(uint32_t model)
{
    const uint8_t *next = GPTR(model + 2 * MODEL);
    __builtin_prefetch(next + 0xC7C);
    __builtin_prefetch(next + 0xF10 - MODEL);
    __builtin_prefetch(next + 0xD8 - MODEL);
    __builtin_prefetch(next + 0x164 - MODEL);
}

static inline float distance_to_eye(uint32_t model, uint32_t sp)
{
    float32x4_t way = vsubq_f32(load_xyz(FLOATS(model + 0xF10)), load_xyz(FLOATS(0x6D69E0u)));
    float square = dot_xyz(way, way);
    if (__builtin_expect(square == square, 1)) return sqrtf(square);
    g_esp = sp;                                         /* the guest's square root reports the error */
    fp_push(square);
    RECOMP_CALL(sub_0060E030);
    return (float)fp_pop();
}

void sub_00403238(void)
{
    uint32_t entry = g_esp, frame = ((entry - 4) & ~7u) - 0x7C, sp = frame - 12, watch = sp + 0x88 - 0x28;
    uint32_t ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    if (!cryo_native_on(0x00403238u)) { sub_00403238__lifted(); return; }
    if (VARIABLE(0x877DDE4u) == 0.0f || !(VARIABLE(0x877E0A0u) == 0.0f)) { g_esp = entry + 4; return; }
    MEM32(watch + 0x20) = 0;
    stopwatch(watch, sp);
    for (uint32_t i = 0; (int32_t)i < (int32_t)MODEL_COUNT; ++i) {
        uint32_t model = MODELS + MODEL * i;
        fetch_next(model);
        if (!present(model)) continue;
        float distance = distance_to_eye(model, sp);
        if (!to_draw(model, distance, sp)) continue;
        float part = (float)((double)distance / (double)VARIABLE(0x877D2A0u));
        uint32_t to = MEM32(0x877D1D4u), number = MEM32(0x877D21Cu);
        ++MEM32(0x877C54Cu);
        *FLOATS(0x87E1998u + 4 * to) = part;
        *FLOATS(0x87E1998u + 4 * number) = (float)(int32_t)i;
        g_esp = sp;
        PUSH32(g_esp, i);
        RECOMP_CALL(sub_0040B230);
    }
    *FLOATS(0x877C56Cu) = stopwatch(watch, sp);
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 4;
}

void sub_0040AF0B(void)
{
    enum { LIST = 0x6DE258, BODY = 0x104, MESH = 0x8E5C };
    uint32_t entry = g_esp, sp = entry - 0x94, box = sp + 0x1C, corners = sp + 0x34;
    uint32_t ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    if (!cryo_native_on(0x0040AF0Bu)) { sub_0040AF0B__lifted(); return; }
    g_esp = sp;
    g_ecx = LIST;
    RECOMP_CALL(sub_00404C96);
    for (uint32_t i = 0; (int32_t)i < (int32_t)MEM32(0xB90070u); ++i) {
        uint32_t body = MEM32(0xB90068u) + BODY * i, place = MEM32(body + 0x10);
        __builtin_prefetch(GPTR(body + 4 * BODY + 0x0C));
        if (MEM8(body + 0x0C) & 8 || (int32_t)place < 0 || (int32_t)place >= (int32_t)MEM32(0x76218C8u)) continue;
        if (!(MEM32(MEM32(0x76218C0u) + PLACE * place + 0x54) & 0x80000)) continue;
        g_esp = sp;
        PUSH32(g_esp, body);
        PUSH32(g_esp, LIST);
        RECOMP_CALL(sub_004069FB);
    }
    int wanted = !(VARIABLE(0x877DDE4u) == 0.0f) && VARIABLE(0x877E0A0u) == 0.0f;
    for (uint32_t i = 0; wanted && (int32_t)i < (int32_t)MODEL_COUNT; ++i) {
        uint32_t model = MODELS + MODEL * i, kind, place, mesh;
        fetch_next(model);
        if (!present(model)) continue;
        kind = MEM32(0x8782C14u) + KIND * MEM32(model + 0x164);
        place = MEM32(model + 0xC7C);
        if (BIT(MEM32(kind + 0x2E68), 4)) continue;
        if (place != ~0u && MEM32(MEM32(0x76218C0u) + PLACE * place + 0x54) & 0x10000) continue;
        mesh = MEM32(kind + 0xE48);                     /* 0x54D8F0 */
        if (!mesh) continue;
        mesh = MEM32(0x6BA474u) + MESH * mesh;
        if (!mesh || MEM32(mesh + 0xEC) & 0x400000) continue;
        float distance = distance_to_eye(model, sp);
        memcpy(GPTR(box), GPTR(model + 0xED4), 24);
        g_esp = sp;
        PUSH32(g_esp, corners);
        PUSH32(g_esp, box);
        RECOMP_CALL(sub_00402685);                      /* the corners of its shadow */
        PUSH32(g_esp, box);
        RECOMP_CALL(sub_00401276);                      /* some of it is in view */
        if (!LO8(g_eax)) continue;
        place = MEM32(model + 0xC7C);
        if (place == ~0u && MEM8(0x6DC988u) & 0x40) continue;
        kind = MEM32(0x8782C14u) + KIND * MEM32(model + 0x164);
        if (!((int32_t)place < 0 || place == MEM32(0x1F80DD0u) || BIT(MEM32(model + 0xD8), 9) || BIT(MEM32(kind + 0x2E68), 3))) {
            g_esp = sp;
            PUSH32(g_esp, 8);
            PUSH32(g_esp, corners);
            g_ecx = MEM32(0x76218C0u) + PLACE * place;
            RECOMP_CALL(sub_0040ABD2);
            if (LO8(g_eax)) continue;
        }
        *FLOATS(0x87E1998u + 4 * MEM32(0x877D1D4u)) = (float)((double)distance / (double)VARIABLE(0x877D2A0u));
        g_esp = sp;
        PUSH32(g_esp, i);
        PUSH32(g_esp, LIST);
        RECOMP_CALL(sub_00406C6C);
    }
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 4;
}

void sub_004094B7(void)
{
    uint32_t count = MODEL_COUNT, number = MEM32(g_esp + 4), i;
    if (!cryo_native_on(0x004094B7u)) { sub_004094B7__lifted(); return; }
    const uint8_t *model = GPTR(MODELS);
    for (i = 0; i < count; ++i, model += MODEL) {
        uint32_t own, state, other;
        __builtin_prefetch(model + 4 * MODEL + 0xDC);
        memcpy(&own, model + 0xDC, 4);
        if (own != number) continue;
        memcpy(&state, model + 0xC6C, 4);
        memcpy(&other, model + 0xC78, 4);
        if (state != 2 && other != 0x4D2) break;
    }
    g_eax = i < count ? i : ~0u;
    g_esp += 4;
}
