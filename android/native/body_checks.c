/* Two walks over the physics bodies in every frame:
 *   0x574310 thiscall ()  the objects in the 3 x 3 sectors around the camera: a body that moves or was moved gets its place again
 *   0x5748B0 thiscall ()  bodies whose position is not finite are marked, marked ones are removed
 *
 * bodies, sorted by id: {array +0x14, count +0x1C} of the container at this +4. body, 0xAC bytes: id +0, actor +8, flags +0x10, place
 * +0x5C and +0x60, last position +0x7C. objects, 0x104 bytes at [0xB90068]: flags +0xC, place +0x10 and +0x4C, body id +0x3C.
 * sectors, 16 x 16 at 0x4ACF420, 0x20 bytes: indices of objects (u16) {array +0x10, count +0x18}.
 *
 * The actor's virtual functions (+0x28 position, +0x74 is it dynamic, +0xE8 velocity) are read straight from the objects of PhysXCore; other
 * classes are called. Most of the time goes into waiting for objects, bodies, actors and their cores, so the loops look ahead: the actor of
 * the object four places on is looked for by its id now, and its core is asked for two steps later. A guest call ends what was looked up. 0x5748B0 only reads as long as there is nothing to mark or to remove;
 * at the first such body the lifted function runs from the start. */
#include "engine_math.h"
#include "bodies.h"
#include "physx_actor.h"

void sub_00574310__lifted(void);
void sub_005748B0__lifted(void);
void sub_0040ABC3(void);
void sub_00402D2E(void);

/* RECOMP_CALL and RECOMP_ICALL publish these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { OBJECT = 0x104, SECTORS = 0x4ACF420, GRID = 16 };
#define FLOATS(va) ((float *)GPTR(va))

/* 0x58A8B0: no actor, no position */
static inline float32x4_t position_of(uint32_t body, uint32_t sp, uint32_t out)
{
    uint32_t actor = MEM32(body + 8);
    if (!actor) return vdupq_n_f32(0.0f);
    uint32_t core = core_of(actor);
    if (core != OTHER_CLASS) return load_xyz(FLOATS(position_in(actor, core)));
    g_esp = sp;
    PUSH32(g_esp, out);
    g_ecx = actor;
    RECOMP_ICALL(MEM32(MEM32(actor) + 0x28));
    return load_xyz(FLOATS(out));
}

/* 0x58A800 */
static inline float32x4_t velocity_of(uint32_t body, uint32_t sp, uint32_t out)
{
    uint32_t actor = MEM32(body + 8);
    if (!actor) return vdupq_n_f32(0.0f);
    uint32_t core = core_of(actor);
    if (core != OTHER_CLASS) return core ? load_xyz(FLOATS(core + 0x170)) : vdupq_n_f32(0.0f);
    g_esp = sp;
    g_ecx = actor;
    RECOMP_ICALL(MEM32(MEM32(actor) + 0x74));
    if (!LO8(g_eax)) return vdupq_n_f32(0.0f);
    actor = MEM32(body + 8);
    g_esp = sp;
    PUSH32(g_esp, out);
    g_ecx = actor;
    RECOMP_ICALL(MEM32(MEM32(actor) + 0xE8));
    return load_xyz(FLOATS(g_eax));
}

/* At rest and where it was when it got its place. */
static inline int unmoved(uint32_t body, uint32_t sp)
{
    float32x4_t velocity = vabsq_f32(velocity_of(body, sp, sp + 0x40)), way;
    if (!vminvq_u32(vcleq_f32(velocity, vdupq_n_f32(*FLOATS(0x684E34))))) return 0;
    if (MEM32(body + 0x5C) == 0xFFFFFF80u) return 0;
    float32x4_t last = load_xyz(FLOATS(body + 0x7C));
    way = vsubq_f32(position_of(body, sp, sp + 0x50), last);
    return !((double)dot_xyz(way, way) * *(const double *)GPTR(0x680218) > *(const double *)GPTR(0x6883C8));
}

/* 0x574180 for a body that is still in its sector: nothing happens. 0: not so, or its position has to be asked for. */
static inline int stays(uint32_t body, uint32_t x, uint32_t z)
{
    uint32_t actor = MEM32(body + 8), core = actor ? core_of(actor) : OTHER_CLASS;
    if (core == OTHER_CLASS) return 0;
    const float *at = FLOATS(position_in(actor, core));
    double scale = *(const double *)GPTR(0x680218);
    float px = (float)(scale * at[0]), py = (float)(at[1] * scale), pz = (float)(at[2] * scale), limit = *FLOATS(0x6805F8);
    if (!(px >= 0.0f && py >= *FLOATS(0x67A514) && pz >= 0.0f && px < limit && pz < limit)) return 0;      /* 0x4965D0 */
    return (uint32_t)((int32_t)px / 512 / 32) == x && (uint32_t)((int32_t)pz / 512 / 32) == z;
}

static void check_sector(uint32_t self, uint32_t sector, uint32_t x, uint32_t z, uint32_t sp)
{
    enum { AHEAD = 4 };
    uint32_t found[AHEAD], sure = 0;                    /* found: bodies of the next objects, right for the numbers below sure */
    for (uint32_t i = 0; (int32_t)i < (int32_t)MEM32(sector + 0x18); ++i) {
        const uint16_t *index = GPTR(MEM32(sector + 0x10));
        uint32_t objects = MEM32(0xB90068), object = objects + OBJECT * index[i], count = MEM32(sector + 0x18), body, later = i + AHEAD;
        if ((int32_t)(i + 8) < (int32_t)count) __builtin_prefetch(GPTR(objects + OBJECT * index[i + 8] + 0x3C));
        body = i < sure ? found[i % AHEAD] : find_body(MEM32(self + 4) + 0x14, (int32_t)MEM32(object + 0x3C));
        if (i + 2 < sure && found[(i + 2) % AHEAD]) ask_for_core(MEM32(found[(i + 2) % AHEAD] + 8));
        if (sure < i + 1) sure = i + 1;
        while (sure <= later && (int32_t)sure < (int32_t)count) {
            uint32_t next = objects + OBJECT * index[sure], at = 0;
            if (!(MEM8(next + 0x0C) & 8)) at = find_body(MEM32(self + 4) + 0x14, (int32_t)MEM32(next + 0x3C));
            if (at) ask_for_actor(MEM32(at + 8));
            found[sure++ % AHEAD] = at;
        }
        if ((int32_t)MEM32(object + 0x3C) <= 0 || (MEM8(object + 0x0C) & 8) || !body) continue;
        if (!unmoved(body, sp)) {
            g_esp = sp;
            PUSH32(g_esp, body);
            g_ecx = self;
            RECOMP_CALL(sub_0040ABC3);
            sure = 0;
        }
        MEM32(object + 0x10) = MEM32(body + 0x5C);
        MEM32(object + 0x4C) = MEM32(body + 0x60);
        if (MEM32(body + 0x10) & 0x10 && !stays(body, x, z)) {
            g_esp = sp;
            PUSH32(g_esp, z);
            PUSH32(g_esp, x);
            PUSH32(g_esp, i);
            PUSH32(g_esp, body);
            g_ecx = self;
            RECOMP_CALL(sub_00402D2E);
            sure = 0;
        }
    }
}

void sub_00574310(void)
{
    uint32_t entry = g_esp, self = g_ecx, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    float at_x = *FLOATS(0x6D69E0), at_z = *FLOATS(0x6D69E8);
    if (!cryo_native_on(0x00574310u) || !(fabsf(at_x) < 2.0e9f) || !(fabsf(at_z) < 2.0e9f)) { sub_00574310__lifted(); return; }
    int32_t x = (int32_t)at_x / 512 / 32, z = (int32_t)at_z / 512 / 32;
    for (int32_t row = z - 1; row <= z + 1; ++row)
        for (int32_t column = x - 1; column <= x + 1; ++column)
            if (row >= 0 && row < GRID && column >= 0 && column < GRID)
                check_sector(self, SECTORS + 0x20 * (uint32_t)(GRID * row + column), (uint32_t)column, (uint32_t)row, entry - 0x60);
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 4;
}

static int all_well(uint32_t bodies, uint32_t sp)
{
    for (uint32_t i = 0; (int32_t)i < (int32_t)MEM32(bodies + 8); ++i) {
        uint32_t body = MEM32(bodies) + BODY * i;
        ask_for_bodies(body, MEM32(bodies + 8) - i);
        if (!body) continue;
        if (MEM32(body + 0x10) & 0x1000) return 0;
        float32x4_t position = vabsq_f32(position_of(body, sp, sp + 0x40));
        if (!vminvq_u32(vcleq_f32(position, vdupq_n_f32(3.4028234663852886e38f)))) return 0;
    }
    return 1;
}

void sub_005748B0(void)
{
    uint32_t entry = g_esp, self = g_ecx;
    if (cryo_native_on(0x005748B0u) && all_well(MEM32(self + 4) + 0x14, entry - 0xC0)) {
        g_esp = entry + 4;
        return;
    }
    g_esp = entry;
    g_ecx = self;
    sub_005748B0__lifted();
}
