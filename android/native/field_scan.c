/* 0x537180 (thunk 0x4072CA) thiscall (): a field of force looks for what it reaches: the player, the bodies of the physics, the models, the
 * lights and the parts of the level around it. Scripts call it for each field in each frame, and mostly nothing is in reach. This asks the same
 * questions first, in the same order and without a side effect; only when one of them is answered with yes, or cannot be judged here, does the
 * original run, from its start. With nothing in reach the original writes one variable and returns.
 * Only for the round field (vtable 0x6942BC): +4 centre, +0x10 number of the model it belongs to, +0x1C asks for the player, +0x20 reach,
 * +0x24 the same strength everywhere. */
#include "engine_math.h"

void sub_00537180__lifted(void);
void sub_0040BECE(void);
void sub_004072E8(void);
extern unsigned cryo_sphere_hits;       /* sphere_field.c */

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { ROUND = 0x6942BC, PHYSICS = 0x87B8D78, BODY = 0xAC, MODELS = 0x8782C24, MODEL_COUNT = 0x8782C2C, MODEL = 0x1F8C, KINDS = 0x8782C14, KIND = 0x2E78,
       LAMPS = 0x6BD89C, LAMP_COUNT = 0x6BD8A4, LAMP = 0x648, OBJECTS = 0x76218C0, OBJECT = 0x564, CELLS = 0x4ACF420, FIRST = 0x1BBF654, NUMBER = 0x1BBFA50, PART = 0x268 };
/* PhysXCore 2.7: methods of an actor and of its body whose results are one field */
enum { IS_DYNAMIC = 0x18114630, HAS_BODY_FLAG = 0x18112960, POSITION = 0x18113E90, BODY_FLAGS = 0x181CD840, BODY_POSITION = 0x180264C0 };

typedef struct { float x, y, z, reach; } field;

/* 0x538290 with a radius of 0: 0 = out of reach. A NaN counts as in reach, the original decides then. */
MATH int touches(const field *f, float px, float py, float pz)
{
    const float x = px - f->x, y = py - f->y, z = pz - f->z, square = (float)((double)y * y + (double)x * x + (double)z * z);
    return !(f->reach < sqrtf(square));
}

static int player(uint32_t self, const field *f)
{
    if (!MEM8(self + 0x1C)) return 0;
    return MEM8(self + 0x24) || touches(f, MEMF(0x8781080u), (float)((double)MEMF(0x8781084u) + 168.0), MEMF(0x8781088u));
}
static int bodies(const field *f)
{
    const uint32_t table = MEM32(PHYSICS + 4), first = MEM32(table + 0x14);
    const int32_t count = (int32_t)MEM32(table + 0x1C);
    for (int32_t i = 0; i < count; ++i) {
        const uint32_t body = first + BODY * (uint32_t)i;
        if (!body || (MEM32(body + 0x10) & 0x48000000u)) continue;
        const uint32_t actor = MEM32(body + 8);
        const float *at;
        if (!actor) { if (touches(f, 0, 0, 0)) return 1; continue; }
        const uint32_t methods = MEM32(actor), moving = MEM32(actor + 0x20);
        if (MEM32(methods + 0x74) != IS_DYNAMIC || MEM32(methods + 0x16C) != HAS_BODY_FLAG || MEM32(methods + 0x28) != POSITION) return 1;
        if (moving) {
            const uint32_t own = MEM32(moving);
            if (MEM32(own + 0x78) != BODY_FLAGS || MEM32(own + 4) != BODY_POSITION) return 1;
            if (MEM32(moving + 0x114) & 0x80) continue;                                                         /* moved by a script, not by forces */
            at = (const float *)GPTR(moving + 0x19C);
        } else at = (const float *)GPTR(actor + 0x64);
        if (touches(f, at[0] * 128.0f, at[1] * 128.0f, at[2] * 128.0f)) return 1;
    }
    return 0;
}
static int models(uint32_t self, uint32_t S)
{
    const int32_t own = (int32_t)MEM32(self + 0x10), count = (int32_t)MEM32(MODEL_COUNT);
    const uint32_t first = MEM32(MODELS), box = S - 0x40, strength = S - 0x44, direction = S - 0x50;
    if (own >= 0 && (own >= count || !(MEM8(first + MODEL * (uint32_t)own + 0xD0) & 1))) return 0;
    for (int32_t i = 0; i < count; ++i) {
        if (i == own) continue;
        const uint32_t model = first + MODEL * (uint32_t)i, state = MEM32(model + 0xC6C), flags = MEM32(model + 0xD0);
        const int32_t rides = (int32_t)MEM32(model + 0xC7C);
        if (rides >= 0 && MEM8(MEM32(OBJECTS) + OBJECT * (uint32_t)rides + 0x10D)) continue;
        if (!state || state == 2) continue;
        if (MEM32(MEM32(KINDS) + KIND * MEM32(model + 0x164) + 0x2E68) & 2) continue;
        if (own >= 0 && (flags & 1) && !(flags & 0x180000)) continue;
        g_esp = S - 0xC0;
        PUSH32(g_esp, box); g_ecx = model;
        RECOMP_CALL(sub_0040BECE);
        g_esp = S - 0xC0;
        PUSH32(g_esp, direction); PUSH32(g_esp, strength); PUSH32(g_esp, g_eax); g_ecx = self;
        RECOMP_CALL(sub_004072E8);
        if (g_eax & 0xFF) return 1;
    }
    return 0;
}
static int lamps(const field *f)
{
    const uint32_t first = MEM32(LAMPS);
    const int32_t count = (int32_t)MEM32(LAMP_COUNT);
    for (int32_t i = 0; i < count; ++i) {
        const uint32_t lamp = first + LAMP * (uint32_t)i;
        if ((MEM32(lamp + 0x1E4) & 0x1810) == 0x10 && touches(f, MEMF(lamp + 0x10), MEMF(lamp + 0x14), MEMF(lamp + 0x18))) return 1;
    }
    return 0;
}
/* 0x5385E0: does the box around the field, seen from a cell's origin, meet the box of an object there? */
MATH int meets(const field *f, const float *box, const float *origin)
{
    const double r = f->reach, x = f->x - origin[0], y = f->y - origin[1], z = f->z - origin[2];
    return !(x + r < box[0] || box[3] < x - r || y + r < box[1] || box[4] < y - r || z + r < box[2] || box[5] < z - r);
}
static int parts(const field *f, int32_t column, int32_t row)
{
    for (int32_t r = row - 2; r <= row + 2; ++r) for (int32_t c = column - 2; c <= column + 2; ++c) {
        if (r < 0 || r > 15 || c < 0 || c > 15) continue;
        const uint32_t cell = 32u * (uint32_t)(16 * r + c), list = MEM32(CELLS + cell);
        const int32_t entries = (int32_t)MEM32(CELLS + 8 + cell);
        for (int32_t e = 0; e < entries; ++e) {
            const uint32_t entry = list + 44u * (uint32_t)e;
            if (MEM16(entry) != 1) continue;
            const uint32_t set = 4u * (uint32_t)(int32_t)(int16_t)MEM16(entry + 2);
            const int32_t number = (int32_t)MEM32(NUMBER + set);
            for (int32_t k = 0; k < number; ++k) {
                const uint32_t object = MEM32(OBJECTS) + OBJECT * (MEM32(FIRST + set) + (uint32_t)k);
                if (!(MEM32(object + 0x54) & 0x4000000) || MEM8(object + 0x10D) || !meets(f, (const float *)GPTR(object + 0x8C), (const float *)GPTR(entry + 0x1C))) continue;
                const int32_t count = (int32_t)MEM32(object + 0x240);
                for (int32_t p = 1; p < count; ++p) {
                    const uint32_t part = MEM32(object + 0x238) + PART * (uint32_t)p;
                    if ((MEM32(part + 0x40) & 0x8000) && touches(f, MEMF(part + 0x150) + MEMF(object + 0xEC), MEMF(part + 0x154) + MEMF(object + 0xF0), MEMF(part + 0x158) + MEMF(object + 0xF4))) return 1;
                }
            }
        }
    }
    return 0;
}
static int32_t cell_of(float at)
{
    const int32_t n = (int32_t)(float)((double)at * 0.00390625);
    return n < 8 ? 8 : n;
}

void sub_00537180(void)
{
    const uint32_t S = g_esp, self = g_ecx, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    const field f = { MEMF(self + 4), MEMF(self + 8), MEMF(self + 12), MEMF(self + 0x20) };
    if (!cryo_native_on(0x00537180u) || MEM32(self) != ROUND || !(fabsf(f.x) < 1e9f && fabsf(f.z) < 1e9f)) { sub_00537180__lifted(); return; }
    const int32_t column = (cell_of(f.x) > 1016 ? 1016 : cell_of(f.x)) / 64, row = cell_of(f.z) / 64;
    const int found = player(self, &f) || bodies(&f) || models(self, S) || lamps(&f) || parts(&f, column, row);
    g_esp = S; g_ecx = self; g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    if (cryo_native_verify(0x00537180u)) {
        static unsigned calls, wrong, quiet;
        const unsigned hits = cryo_sphere_hits; const uint8_t mark = MEM8(self + 0x1D);
        sub_00537180__lifted();
        const int real = hits != cryo_sphere_hits || (!mark && MEM8(self + 0x1D));
        quiet += !found; wrong += !found && real;
        if (++calls % 20000 == 0 || (!found && real)) { char text[64]; snprintf(text, sizeof text, "nothing in reach %u", quiet); cryo_native_report(0x00537180u, calls, wrong, text); }
        return;
    }
    if (found) { sub_00537180__lifted(); return; }
    const uint32_t kept = 0x87E1998u + 4u * MEM32(0x877D21Cu);
    const float before = MEMF(kept);
    MEMF(0x87E1998u + 4u * MEM32(0x877D1BCu)) = 1.0f;
    MEMF(kept) = before;
    g_eax = (uint32_t)column + 3;
    g_edx = MEM32(0x877D21Cu);
    g_esp = S + 4;
}
