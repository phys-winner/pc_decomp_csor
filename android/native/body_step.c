/* 0x575FA0 (own symbol) thiscall (seconds): one step of the physics from the engine's side. Longer steps than [0x681628] become [0x68147C]; the
 * variables of 0x877DE48 (on) and 0x877DE58 (held) decide whether there is a step. Before it the bodies are checked (0x5748B0, 0x5745E0) and
 * counted: awake ones (flag 26 of +0x10 clear) in 0x877C5C8, kinematic ones (flag 30, or 0x58A3B0: flag 7 of the actor's core) in 0x877C5CC. Then
 * 0x581E00 starts the step and 0x56DDE0 runs for every joint. Three stopwatches add up in 0x877C5B0 to 0x877C5B8.
 * In the original the count of the kinematic bodies cost more than all the rest: four calls and two cache misses a body. */
#include "engine_math.h"
#include "physx_actor.h"

void sub_00575FA0__lifted(void);
void sub_00401451(void);
void sub_00401B3B(void);
void sub_004053DF(void);
void sub_004057EF(void);
void sub_00405925(void);
void sub_00408517(void);
void sub_0040BD52(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { BODY = 0xAC, JOINT = 0x6C };
#define FLOATS(va) ((float *)GPTR(va))
#define VARIABLE(name) (*FLOATS(0x87E1998u + 4 * MEM32(name)))

/* 0x452820 (watch, 1): the seconds since the last call */
static double elapsed(uint32_t watch, uint32_t sp)
{
    g_esp = sp;
    PUSH32(g_esp, 1);
    g_ecx = watch;
    RECOMP_CALL(sub_00405925);
    return fp_pop();
}

static int kinematic(uint32_t body, uint32_t sp)
{
    uint32_t actor = MEM32(body + 8), core;
    if (MEM32(body + 0x10) >> 30 & 1) return 1;
    if (!actor) return 0;
    core = core_of(actor);
    if (core != OTHER_CLASS) return core && MEM32(core + 0x114) >> 7 & 1;
    g_esp = sp;
    g_ecx = body;
    RECOMP_CALL(sub_004053DF);
    return LO8(g_eax) != 0;
}

void sub_00575FA0(void)
{
    if (!cryo_native_on(0x00575FA0u)) { sub_00575FA0__lifted(); return; }
    uint32_t S = g_esp, self = g_ecx, sp = S - 0x38, watch = S - 0x28, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    float seconds = *FLOATS(S + 4);
    if (seconds > *(const double *)GPTR(0x681628)) seconds = *FLOATS(0x68147C);
    g_esp = S - 0x2C;
    RECOMP_CALL(sub_0040BD52);
    if (VARIABLE(0x877DE48u) != 0.0f && VARIABLE(0x877DE58u) == 0.0f) {
        MEM32(watch + 0x20) = 0;
        elapsed(watch, sp);
        *FLOATS(0x877C5B0) = (float)(elapsed(watch, sp) + *FLOATS(0x877C5B0));
        g_esp = sp;
        g_ecx = self;
        RECOMP_CALL(sub_00401451);
        g_esp = sp;
        g_ecx = self;
        RECOMP_CALL(sub_00401B3B);
        *FLOATS(0x877C5B4) = (float)(elapsed(watch, sp) + *FLOATS(0x877C5B4));
        for (uint32_t i = 0; i < MEM32(MEM32(self + 4) + 0x1C); ++i) {
            uint32_t world = MEM32(self + 4), body = MEM32(world + 0x14) + BODY * i, later;
            if (i + 5 < MEM32(world + 0x1C) && (later = MEM32(body + 5 * BODY + 8)) != 0 && (later = MEM32(later + 0x20)) != 0) {
                __builtin_prefetch(GPTR(later));
                __builtin_prefetch(GPTR(later + 0x114));
            }
            if (!(MEM32(body + 0x10) & 0x4000000)) MEM32(0x877C5C8) += 1;
            if (kinematic(body, sp)) MEM32(0x877C5CC) += 1;
        }
        *FLOATS(self + 0x1458) = seconds;
        g_esp = sp;
        PUSH32(g_esp, MEM32(self + 0x1458));
        g_ecx = MEM32(self + 4);
        RECOMP_CALL(sub_004057EF);
        for (uint32_t i = 0, joints = MEM32(MEM32(self + 4) + 0x6C); i < joints; ++i) {
            uint32_t joint = MEM32(MEM32(self + 4) + 0x64) + JOINT * i;
            if (!joint) continue;
            g_esp = sp;
            g_ecx = joint;
            RECOMP_CALL(sub_00408517);
        }
        *FLOATS(0x877C5B8) = (float)(elapsed(watch, sp) + *FLOATS(0x877C5B8));
    }
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 8;
}
