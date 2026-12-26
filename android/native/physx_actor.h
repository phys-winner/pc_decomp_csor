/* What the getters of PhysXCore read, for loops over the physics bodies of the engine. An actor (method table 0x182B1FD4) has a core at +0x20
 * (method table 0x182A5E1C); without one it never moves: rotation +0x40, position +0x64. core: flags +0x114, velocity +0x170, rotation as a
 * quaternion +0x18C, position +0x19C. Every other class goes through its methods.
 *   actor +0x28 0x18113E90 position (core +4 0x180264C0), +0x2C 0x18116270 rotation (core +8 0x180264F0), +0x74 0x18114630 has a core,
 *   +0xE8 0x18114300 velocity (core +0x18 0x18026AD0), +0x16C 0x18112960 one of the flags (core +0x78 0x181CD840) */
#ifndef CRYO_PHYSX_ACTOR_H
#define CRYO_PHYSX_ACTOR_H
#include "native_rt.h"

enum { ACTOR_METHODS = 0x182B1FD4, CORE_METHODS = 0x182A5E1C, NO_CORE = 0, OTHER_CLASS = 1 };

/* the core, NO_CORE or OTHER_CLASS */
static inline uint32_t core_of(uint32_t actor)
{
    if (MEM32(actor) != ACTOR_METHODS) return OTHER_CLASS;
    uint32_t core = MEM32(actor + 0x20);
    return core == NO_CORE || MEM32(core) == CORE_METHODS ? core : OTHER_CLASS;
}

static inline uint32_t position_in(uint32_t actor, uint32_t core)
{
    return core ? core + 0x19C : actor + 0x64;
}

/* Position, then the rotation of 0x18116270 (0x180264F0) changed from columns to rows, as 0x58B0B0 gives it. 0: other classes. */
static inline int own_pose(uint32_t actor, float *to)
{
    uint32_t core = core_of(actor);
    if (core == OTHER_CLASS) return 0;
    if (!core) {
        const float *m = GPTR(actor + 0x40);
        memcpy(to, GPTR(position_in(actor, core)), 12);
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) to[3 + 3 * r + c] = m[3 * c + r];
        return 1;
    }
    const float *q = GPTR(core + 0x18C);
    double x = q[0], y = q[1], z = q[2], w = q[3];
    double xx = x * x * 2.0, yy = y * y * 2.0, zz = z * z * 2.0, xy = x * y * 2.0, xz = x * z * 2.0, yz = y * z * 2.0;
    double xw = x * w * 2.0, yw = y * w * 2.0, zw = z * w * 2.0, one = 1.0 - xx;
    memcpy(to, GPTR(position_in(actor, core)), 12);
    to[3] = (float)(1.0 - yy - zz);
    to[4] = (float)((double)(float)zw + (float)xy);     /* four of the sums take numbers that were rounded before */
    to[5] = (float)((double)(float)xz - (float)yw);
    to[6] = (float)(xy - zw);
    to[7] = (float)(one - (float)zz);
    to[8] = (float)(yz + xw);
    to[9] = (float)(xz + yw);
    to[10] = (float)(yz - xw);
    to[11] = (float)((float)one - yy);
    return 1;
}

static inline void ask_for_actor(uint32_t actor)
{
    if (!actor) return;
    __builtin_prefetch(GPTR(actor));
    __builtin_prefetch(GPTR(actor + 0x64));
}

/* some steps after ask_for_actor */
static inline void ask_for_core(uint32_t actor)
{
    uint32_t core;
    if (!actor || !(core = MEM32(actor + 0x20))) return;
    __builtin_prefetch(GPTR(core));
    __builtin_prefetch(GPTR(core + 0x170));
    __builtin_prefetch(GPTR(core + 0x1A4));
}

/* for a loop over an array of bodies: 0xAC bytes, actor +8; left: how many there are from this one on */
static inline void ask_for_bodies(uint32_t body, uint32_t left)
{
    if (left > 10) ask_for_actor(MEM32(body + 10 * 0xAC + 8));
    if (left > 5) ask_for_core(MEM32(body + 5 * 0xAC + 8));
}

#endif
