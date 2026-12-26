"""android/native/body_step.c (0x575FA0) against the lifted body, aarch64 under an emulator: up to 40 bodies without an actor, with actors of
PhysXCore (its lifted getters) and with other classes. The stopwatch, the checks, the step and the joints are stand-ins that log and change things."""
from native_case import run

NAMES = ["sub_00575FA0"]
HARNESS = r"""
#define SELF 0x20000000u
#define SCENE 0x20002000u
#define BODIES 0x20003000u
#define ACTORS 0x20010000u
#define CORES 0x20020000u
#define JOINTS 0x20030000u
#define END_OF_WORLD 0x20031000u
#define OTHER_ACTOR 0x20040000u
#define OTHER_CORE 0x20040800u
#define ACTOR_TABLE 0x182B1FD4u
#define CORE_TABLE 0x182A5E1Cu
#define SP 0x90000u
void sub_00575FA0(void); void sub_00575FA0__lifted(void);
static uint32_t said[4000], first[4000], logged, mix, cost;
static void note(uint32_t v) { if (logged < 4000) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void done(int arguments) { g_eax = g_ecx = g_edx = mix; g_esp += 4 + 4 * arguments; }
static void meddle(void) {                                  /* what a check or the step may change */
    uint32_t r = mix * 0x9E3779B1u, body = BODIES + 0xAC * (r >> 8 & 31);
    if (cost) return;
    if (r % 4 == 0) MEM32(SCENE + 0x1C) = r >> 4 & 31;
    else if (r % 4 == 1) MEM32(body + 0x10) ^= r & 0x44000000;
    else if (r % 4 == 2) MEM32(SCENE + 0x6C) = r >> 4 & 7;
}
void sub_00405925(void) { note(1); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); note(MEM32(g_ecx + 0x20)); fp_push((double)(mix & 0xFFFF) * 1.0000001e-6); if (mix % 5 == 0) MEM32(g_ecx + 0x20) = mix; done(1); }
void sub_0040BD52(void) { note(2); note(g_ecx); note(g_esp); if (mix % 9 == 0) MEM32(0x87E1998 + 4 * 2) = mix & 1 ? 0x80000000u : 0x7FC00000u; done(0); }
void sub_00401451(void) { note(3); note(g_ecx); note(g_esp); meddle(); done(0); }
void sub_00401B3B(void) { note(4); note(g_ecx); note(g_esp); meddle(); done(0); }
void sub_004057EF(void) { note(5); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); note(MEM32(SELF + 0x1458)); note(MEM32(0x877C5C8)); note(MEM32(0x877C5CC)); meddle(); done(1); }
void sub_00408517(void) { note(6); note(g_ecx); note(g_esp); if (mix % 7 == 0) meddle(); done(0); }
static void is_dynamic(void) { note(7); note(g_ecx); note(g_esp); done(0); }
static void body_flag(void) { note(8); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); done(1); }
static recomp_func_t played(uint32_t va) { return va == 0xF0000074u ? is_dynamic : va == 0xF000016Cu ? body_flag : NULL; }
int main(int argc, char **argv) {
    enum { SIZE = END_OF_WORLD - SELF };
    static uint8_t before[SIZE], want[SIZE];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, steps = 0, counted = 0;
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = played;
    MEM32(ACTOR_TABLE + 0x74) = 0x18114630u; MEM32(ACTOR_TABLE + 0x16C) = 0x18112960u; MEM32(CORE_TABLE + 0x78) = MEM32(OTHER_CORE + 0x78) = 0x181CD840u;
    MEM32(OTHER_ACTOR + 0x74) = 0xF0000074u; MEM32(OTHER_ACTOR + 0x16C) = 0xF000016Cu;
    for (uint32_t i = 0; i < SIZE; i += 4) MEM32(SELF + i) = rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t all, start = rnd(), totals[5], after[5], variables[4];
        MEM32(SELF + 4) = SCENE; MEM32(SCENE + 0x14) = BODIES; MEM32(SCENE + 0x1C) = cost ? 40 : below(41); MEM32(SCENE + 0x64) = below(20) ? JOINTS : -0x6Cu; MEM32(SCENE + 0x6C) = cost ? 0 : below(9);
        MEM32(0x877DE48) = 1; MEM32(0x877DE58) = 2;
        MEM32(0x87E1998 + 4) = below(8) ? bits_of(1.0f) : below(3) ? below(2) << 31 : bits_of(coordinate(2));
        MEM32(0x87E1998 + 8) = below(8) ? below(2) << 31 : bits_of(coordinate(2));
        for (int i = 0; i < 4; ++i) variables[i] = MEM32(0x87E1998 + 4 * i);
        for (uint32_t i = 0; i < 3; ++i) MEM32(0x877C5B0 + 4 * i) = bits_of((float)below(1000) * 0.001f);
        MEM32(0x877C5C8) = rnd(); MEM32(0x877C5CC) = rnd();
        for (uint32_t i = 0; i < 40; ++i) {
            uint32_t body = BODIES + 0xAC * i, actor = ACTORS + 0x80 * i, core = CORES + 0x200 * i;
            MEM32(body + 8) = cost || below(9) ? actor : 0;
            MEM32(body + 0x10) = cost ? 0 : rnd() & (below(3) ? ~0x40000000u : ~0u);
            MEM32(actor) = cost || below(7) ? ACTOR_TABLE : OTHER_ACTOR; MEM32(actor + 0x20) = cost || below(5) ? core : 0;
            MEM32(core) = cost || below(7) ? CORE_TABLE : OTHER_CORE; MEM32(core + 0x114) = rnd() & (below(2) ? ~0x80u : ~0u);
        }
        g_eax = rnd(); g_ecx = SELF; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = bits_of(cost ? 0.02f : below(9) ? (float)below(300) * 0.001f : coordinate(2));
        uint32_t seconds = MEM32(SP + 4);
        for (int i = 0; i < 5; ++i) totals[i] = MEM32(0x877C5B0 + (i < 3 ? 4 * i : 12 + 4 * i - 0));
        totals[3] = MEM32(0x877C5C8); totals[4] = MEM32(0x877C5CC);
        memcpy(before, GPTR(SELF), SIZE);
        logged = 0; mix = start;
        BEGIN(0); sub_00575FA0__lifted(); END(0);
        nc_save(&a);
        all = logged; memcpy(first, said, sizeof said); memcpy(want, GPTR(SELF), SIZE); memcpy(GPTR(SELF), before, SIZE);
        for (int i = 0; i < 3; ++i) { after[i] = MEM32(0x877C5B0 + 4 * i); MEM32(0x877C5B0 + 4 * i) = totals[i]; }
        after[3] = MEM32(0x877C5C8); after[4] = MEM32(0x877C5CC); MEM32(0x877C5C8) = totals[3]; MEM32(0x877C5CC) = totals[4];
        for (int i = 0; i < 4; ++i) MEM32(0x87E1998 + 4 * i) = variables[i];
        steps += after[0] != totals[0]; counted += after[4] - totals[4];
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = seconds;
        logged = 0; mix = start;
        BEGIN(1); sub_00575FA0(); END(1);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first, said, 4 * (all < 4000 ? all : 4000)))) why = "log";
        for (int i = 0; i < 3 && !why; ++i) if (!same_float(after[i], MEM32(0x877C5B0 + 4 * i))) why = "times";
        if (!why && (after[3] != MEM32(0x877C5C8) || after[4] != MEM32(0x877C5CC))) why = "counts";
        for (uint32_t i = 0; i < SIZE && !why; i += 4) if (!same_float(*(uint32_t *)(want + i), MEM32(SELF + i)) && *(uint32_t *)(want + i) != MEM32(SELF + i)) why = "memory";
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u with a step, %u kinematic bodies, %u mismatches\n", cases, steps, counted, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("body_step", HARNESS, NAMES, ["body_step.c"], ["40 bodies, stand-ins in both"], cases=8000, cost_cases=200,
        plain=["sub_00406EC4", "sub_004053DF", "sub_18114630", "sub_18112960", "sub_181CD840"], modules=["physxcore"])
