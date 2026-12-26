/* 0x525100 (own symbol) cdecl (what, forced): one frame of all emitters, records of 0x484 bytes at [0x4AD1460], their number at 0x4AD1468.
 * what: 1 the lights and lasting effects, 2 the objects they throw, 4 the particles; forced (a byte): shown or not by the visibility alone.
 *
 * 0x5335D0 (own symbol) thiscall (): how far an emitter has moved and turned since the last frames, called at the end of each emitter's frame.
 * For an emitter that is switched off, or in a place that is, the original starts a stopwatch, reads two cache lines and goes on; here it costs
 * the two lines, asked for ahead of time. For the others the order of all calls, reads and writes is the original one, and so are the statistics
 * (0x877C608 - 0x877C618, 0x877C6D4 - 0x877C6E0); the stopwatch starts when the emitter turns out to be on.
 * The small bodies in between are written out: 0x5AD4D0 0x440FF0 0x517B70 0x5CD630 0x5AD780 0x5AD750 0x5179E0 0x418F40 0x417A90 0x509A80 0x517BA0
 * 0x517BD0 0x4BC3F0 0x517A20 0x417BC0 0x41F1C0 0x418FF0. */
#include "engine_math.h"
#include <string.h>

void sub_00525100__lifted(void);
void sub_005335D0__lifted(void);
void sub_00404A2A(void);
void sub_00405B69(void);
void sub_0060E030(void);
void sub_00401591(void);
void sub_00401780(void);
void sub_00401E5B(void);
void sub_00401EEC(void);
void sub_004021A3(void);
void sub_00404386(void);
void sub_00405925(void);
void sub_00406870(void);
void sub_004068DE(void);
void sub_00406AC3(void);
void sub_0040706D(void);
void sub_00407194(void);
void sub_00408030(void);
void sub_0040876A(void);
void sub_0040A006(void);
void sub_0040AC5E(void);
void sub_0040B1C7(void);
void sub_0040B55A(void);
void sub_0040BAAA(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { EMITTER = 0x484, PLACE = 0x564, FRAME = 0x268, OBJECT = 0x17FC, THROWN = 0x114, SCRIPT = 0x883BF00, WORLD = 0x1F81020 };
enum { FLAGS = 0xA8, OBJECT_FLAGS = 0x08000007 };       /* 1 light, 2 throws objects, 4 particles, and one more kind */
#define EMITTERS MEM32(0x4AD1460u)
#define EMITTER_COUNT ((int32_t)MEM32(0x4AD1468u))
#define FLOATS(va) ((float *)GPTR(va))
#define F(va) (*FLOATS(va))
#define SLOT(name) (0x87E1998u + 4 * MEM32(name))       /* a script variable, or the first of several */
#define VARIABLE(name) F(SLOT(name))
#define PASS_TIME F(0x877C52Cu)                         /* seconds of this frame, and milliseconds at 0x877C520 */

typedef struct { float v[3]; } vec3;
static inline vec3 vec(uint32_t va) { vec3 a; memcpy(&a, GPTR(va), 12); return a; }
static inline void put(uint32_t va, vec3 a) { memcpy(GPTR(va), &a, 12); }
static inline vec3 plus(vec3 a, vec3 b) { for (int i = 0; i < 3; ++i) a.v[i] += b.v[i]; return a; }
static inline vec3 minus(vec3 a, vec3 b) { for (int i = 0; i < 3; ++i) a.v[i] -= b.v[i]; return a; }

/* 0x417BC0: the sums of the columns */
static vec3 turned(uint32_t matrix, vec3 v)
{
    const float *m = FLOATS(matrix);
    vec3 to;
    for (int i = 0; i < 3; ++i) to.v[i] = (float)(((double)m[i] * v.v[0] + (double)m[i + 3] * v.v[1]) + (double)m[i + 6] * v.v[2]);
    return to;
}

/* 0x4BC3F0 */
static inline int within(uint32_t va, float limit)
{
    return fabsf(F(va)) <= limit && fabsf(F(va + 4)) <= limit && fabsf(F(va + 8)) <= limit;
}

static inline void push_float(float f) { uint32_t bits; memcpy(&bits, &f, 4); PUSH32(g_esp, bits); }

static float watch_restarted(uint32_t watch, uint32_t B)
{
    g_esp = B;
    PUSH32(g_esp, 1);
    g_ecx = watch;
    RECOMP_CALL(sub_00405925);
    return (float)fp_pop();
}

/* 0x41EBD0: a random number up to the limit */
static double chance(float limit, uint32_t B)
{
    g_esp = B;
    push_float(limit);
    RECOMP_CALL(sub_0040706D);
    return fp_pop();
}

/* 0x5B1950 */
static void run_place_script(uint32_t place, uint32_t arg, uint32_t B)
{
    g_esp = B;
    PUSH32(g_esp, arg);
    PUSH32(g_esp, place);
    RECOMP_CALL(sub_00406AC3);
}

static inline int32_t to_int(float v) { return sse_cvt_i32((double)v, 1); }      /* _ftol2_sse; the caller has checked the CRT's flag */
static inline int kinds_on(uint32_t flags) { return (flags & OBJECT_FLAGS) != 0; }

/* the divisions stay the lifted ones: a zero or an overflow ends in the same report */
static inline uint32_t divided(uint32_t a, uint32_t by, uint32_t va, uint32_t *rest)
{
    uint32_t high = (uint32_t)((int32_t)a >> 31);
    lift32_divide(&a, &high, by, 4, 1, va);
    if (rest) *rest = high;
    return a;
}

typedef struct { uint32_t S, B, E, index, place, watch, clock; int what; float shown; vec3 speed, way; } step;

/* 0x5252BD: an emitter on something that moves; the speed goes to the objects it throws */
static void carried(step *s)
{
    uint32_t E = s->E;
    vec3 was = vec(E + 0x58);
    g_esp = s->B;
    g_ecx = E;
    RECOMP_CALL(sub_0040AC5E);
    s->speed = minus(vec(E + 0x58), was);
    float time = PASS_TIME;
    for (int i = 0; i < 3; ++i) s->speed.v[i] /= time;
    uint32_t frame = MEM32(E + 0x410);
    if (frame) {
        frame = frame * FRAME + MEM32(s->place + 0x238);
        s->way = minus(vec(frame + 0x150), vec(frame + 0x144));
    }
    uint32_t object = MEM32(E + 0x400);
    if (object) put(object * OBJECT + MEM32(0x6BA3BCu) + 0xE0, plus(s->way, vec(s->place + 0xEC)));
}

/* 0x5255C8: emitters that switch themselves on and off. Returns whether the emitter is on; *fresh: it was switched on now */
static int blinks(step *s, int *fresh)
{
    uint32_t E = s->E;
    if (F(E + 0x324) == 0.0f) return 1;
    if (F(E + 0x330) == 0.0f) {
        uint32_t period = (uint32_t)to_int((float)(((double)F(E + 0x32C) + F(E + 0x324)) * 1000.0));
        uint32_t before = divided(period - MEM32(0x877C520u) + s->clock, period, 0x00525620u, NULL);
        if (divided(period + s->clock, period, 0x00525628u, NULL) != before) {
            double more = chance((float)(F(E + 0x320) * 1000.0), s->B);
            F(E + 0x330) = (float)(more / 1000.0 + F(E + 0x31C));
            more = chance((float)(F(E + 0x328) * 1000.0), s->B);
            *fresh = 1;
            F(E + 0x32C) = (float)(more / 1000.0);
        }
    }
    return F(E + 0x330) > 0.0f;
}

/* 0x5258D9: the light, a script. Returns to the common path */
static void light(step *s, float fade)
{
    uint32_t E = s->E, flags = MEM32(E + FLAGS), first;
    if (flags & 0x800) MEM32(E + FLAGS) = flags | 0x10;
    if (!MEM32(E + 0x404)) return;
    VARIABLE(0x877D25Cu) = 0.0f;
    first = SLOT(0x877D1A8u);
    if (s->shown > 0.0f) {
        F(first) = (float)((1.0 - (double)s->shown * (1.0 - (double)fade)) * F(first));
        MEM8(SCRIPT + 0x269) = 1;
    }
    if ((int32_t)MEM32(E + 0x464) < 0 || (int32_t)MEM32(E + 0x464) > 1) {
        F(first) = (float)((1.0 - (double)s->shown) * F(first));
        MEM8(SCRIPT + 0x269) = 1;
    }
    if (F(first) > 0.0f || F(E + 0x408) > 0.0f) {
        if (!(VARIABLE(0x877DE98u) == 0.0f)) ++MEM32(0x877C6D8u);
        F(E + 0x408) = F(first);
        run_place_script(MEM32(E + 0x418), 0, s->B);
        g_esp = s->B - 8;                               /* the original clears the stack after both */
        PUSH32(g_esp, 1);
        PUSH32(g_esp, MEM32(E + 0x404));
        RECOMP_CALL(sub_00401591);
    }
    MEM8(SCRIPT + 0x269) = 0;
}

/* one thrown object: 0x525CC0 */
static void throw_one(step *s, vec3 at, uint32_t seen_from)
{
    uint32_t E = s->E, S = s->S, B = s->B, to = S - 0x148, object;
    if (MEM32(E + FLAGS) & 0x2000 && (object = MEM32(E + 0x400)) != 0) {     /* from the surface of the object it sits on */
        uint32_t point = S - 0x8C;
        object = object * OBJECT + MEM32(0x6BA3BCu);
        float much = (float)chance(F(object + 0x17F4), B);
        g_esp = B;
        g_ecx = point;
        RECOMP_CALL(sub_0040B55A);
        int own = (MEM32(E + FLAGS) & 0x800000) != 0;
        vec3 from = vec(object + 0xF4);
        if (own) for (int i = 0; i < 3; ++i) from.v[i] = -from.v[i];
        else from = minus(at, from);
        g_esp = B;
        PUSH32(g_esp, 0);
        push_float(1.0f);
        PUSH32(g_esp, point);
        push_float(much);
        g_esp -= 12;
        put(g_esp, from);
        g_ecx = object;
        RECOMP_CALL(sub_004021A3);
        at = vec(point);
        if (own) at = plus(vec(E + 0x64), turned(E + 4, at));
    }
    put(to, vec(0x6D9068u));
    g_esp = B;
    if (F(E + 0x340) == 0.0f) {
        PUSH32(g_esp, S - 0xC4);
        PUSH32(g_esp, to);
        RECOMP_CALL(sub_00404386);
        put(to, turned(E + 0x28, vec(to)));
    } else {
        push_float(F(E + 0x340));
        PUSH32(g_esp, to);
        RECOMP_CALL(sub_00401780);
    }
    vec3 target = plus(vec(to), at);
    put(SLOT(0x877D228u), at);
    VARIABLE(0x877D21Cu) = (float)(int32_t)MEM32(EMITTERS + EMITTER * s->index + 0xA0);
    g_esp = B - 12;
    put(g_esp, target);
    PUSH32(g_esp, MEM32(E + 0x3F8));
    RECOMP_CALL(sub_00406870);
    if ((int32_t)g_eax < 0) return;
    uint32_t made = g_eax * THROWN + MEM32(0x1BC0E7Cu);
    MEM32(made + 0xD4) = seen_from;
    MEM32(made + 0xE0) = MEM32(E + 0x418);
    MEM32(made + 0xE4) = MEM32(E + 0x40C);
    MEM32(made + 0xDC) = MEM32(E + 0x400);
    MEM32(made + 0xA8) = MEM32(MEM32(WORLD + 0x2B50450u) + 4 * s->index);
    memcpy(GPTR(made + 0xAC), GPTR(E + 0x28), 36);
    if (MEM32(E + FLAGS) & 0x10000) MEM32(made + 4) |= 0x30000;
    if (MEM32(E + FLAGS) & 0x2000) MEM32(made + 0xDC) = 0;
}

/* 0x525A6E: the objects of this frame. Returns 0 when the emitter's object does not exist: the rest of the frame is skipped too */
static int throws(step *s, int by_script)
{
    uint32_t E = s->E, S = s->S, B = s->B, flags = MEM32(E + FLAGS);
    if (flags & 2 && flags & (by_script ? 0x100000u : 0x4000000u)) return 1;
    if (F(E + 0x338) > 0.001f) {
        uint32_t period = (uint32_t)to_int((float)(1000.0 / F(E + 0x338))), before, now;
        divided(s->clock - MEM32(0x877C520u), period, 0x00525AD2u, &before);
        divided(s->clock, period, 0x00525AD9u, &now);
        if ((int32_t)(now - before) > 0) return 1;
    }
    float scale = F(E + 0x354);
    vec3 a = vec(E + 0x34);
    for (int i = 0; i < 3; ++i) a.v[i] *= scale;
    put(SLOT(0x877D094u), a);
    put(SLOT(0x877D090u), MEM32(E + FLAGS) & 0x8000 ? s->speed : vec(0x6D9068u));
    if (!MEM32(E + 0x3F8)) {
        g_esp = B;
        PUSH32(g_esp, E + 0xD0);
        RECOMP_CALL(sub_004068DE);
        MEM32(E + 0x3F8) = g_eax;
        if ((int32_t)g_eax < 0) {
            g_esp = B;
            PUSH32(g_esp, E + 0xD0);
            PUSH32(g_esp, 0x6840D0u);                   /* "Emitter: Object '%s' not found." */
            RECOMP_CALL(sub_0040876A);
            return 0;
        }
    }
    uint32_t seen_from = MEM32(E + 0x418), origin = s->place + 0xEC;
    memmove(GPTR(SLOT(0x877D1A8u)), GPTR(E + 0x364), 0x90);
    if (!MEM32(E + 0x400) && MEM8(E + 0x190) != MEM8(0x67C231u)) {
        g_esp = B;
        PUSH32(g_esp, E + 0x400);
        PUSH32(g_esp, E + 0x190);
        g_ecx = 0x6BA3A8u;
        RECOMP_CALL(sub_00401E5B);
        put(MEM32(E + 0x400) * OBJECT + MEM32(0x6BA3BCu) + 0xE0, plus(s->way, vec(origin)));
    }
    vec3 at = plus(vec(origin), vec(E + 0x58)), half = vec(E + 0x358);
    for (int i = 0; i < 3; ++i) half.v[i] = (float)(half.v[i] * 0.5);
    put(S - 0xC4, half);
    for (int32_t n = 0; (double)F(E + 0x33C) > (double)n; ++n) throw_one(s, at, seen_from);
    return 1;
}

static void one(step *s, uint32_t forced, float fade, int by_script)
{
    uint32_t E = s->E, B = s->B, flags;
    int late = MEM32(E + 0xAC) != MEM32(0x877C524u), active, fresh = 0, lit, sprays, thrown;
    if (late) MEM32(E + 0x344) += MEM32(0x877C520u);
    MEM32(E + 0xAC) = MEM32(0x877C524u);
    s->clock = MEM32(E + 0x344);
    memset(&s->speed, 0, sizeof s->speed);
    memset(&s->way, 0, sizeof s->way);
    if (MEM32(E + 0x410) || MEM32(E + 0x414)) carried(s);

    vec3 at = plus(vec(s->place + 0xEC), vec(E + 0x58));
    put(E + 0x64, at);
    if (!(VARIABLE(0x877DE58u) == 0.0f) || !kinds_on(flags = MEM32(E + FLAGS))) return;
    if (late) {
        int32_t seen = (int32_t)MEM32(E + 0x464);
        if (seen) {
            if (flags & 2 && (seen < 0 || seen > 1) && !(flags & 0x4000)) return;
            F(E + 0x348) += PASS_TIME;
        } else F(E + 0x348) -= PASS_TIME;
    }
    float shown = F(E + 0x348);
    shown = shown < 0.0f ? 0.0f : shown < 1.0f ? shown : 1.0f;
    F(E + 0x348) = shown;
    if (forced) shown = MEM32(EMITTERS + EMITTER * s->index + 0x464) != 0;
    s->shown = shown;
    if (shown >= 1.0f && MEM32(E + FLAGS) & 4) return;

    VARIABLE(0x877D18Cu) = (float)(int32_t)MEM32(E + 0xA0);
    active = blinks(s, &fresh);
    flags = MEM32(E + FLAGS);
    lit = s->what & 1 && flags & 1 && !(flags & 0x10);
    sprays = s->what & 4 && flags & 4 && !(flags & 0x40) && (!(flags & 0x400) || active);
    thrown = s->what & 2 && flags & 2 && !(flags & 0x20) && (!(flags & 0x200) || active);

    F(0x877C608u) += watch_restarted(s->watch, B);
    if (active && MEM32(E + 0x420) && late) {
        if (MEM32(E + FLAGS) & 4) run_place_script(MEM32(E + 0x418), 0, B);
        g_esp = B;
        push_float(1.0f);
        g_ecx = E;
        RECOMP_CALL(sub_00401EEC);
        if (MEM32(E + FLAGS) & 4) MEM8(SCRIPT + 0x269) = 0;
        ++MEM32(0x877C6E0u);
    }
    if (!(VARIABLE(0x877DE98u) == 0.0f)) {
        if (sprays) ++MEM32(0x877C6D4u);
        if (thrown) ++MEM32(0x877C6DCu);
    }
    flags = MEM32(E + FLAGS);
    if (flags & 1 && flags & 0x100 && fresh && flags & 0x800) {
        MEM32(E + FLAGS) = flags & ~0x10u;
        lit = 1;
    }
    if (sprays || thrown || lit) {
        memmove(GPTR(SLOT(0x877D1A8u)), GPTR(E + 0x364), 0x90);
        put(SLOT(0x877D228u), at);
        put(SLOT(0x877D078u), vec(E + 0x34));
        memmove(GPTR(SLOT(0x877D210u)), GPTR(E + 0x28), 36);
    }
    VARIABLE(0x877D21Cu) = (float)(int32_t)MEM32(EMITTERS + EMITTER * s->index + 0xA0);
    if (lit && late) light(s, fade);

    F(0x877C614u) += watch_restarted(s->watch, B);
    if (sprays) {
        float much = 1.0f - s->shown;
        if (much > 0.0f) {
            g_esp = B;
            push_float(much);
            g_ecx = E;
            RECOMP_CALL(sub_00408030);
        }
    }
    F(0x877C60Cu) += watch_restarted(s->watch, B);
    if (thrown && !throws(s, by_script)) return;

    F(0x877C610u) += watch_restarted(s->watch, B);
    if (F(E + 0x330) > 0.0f) {
        float left = F(E + 0x330) - PASS_TIME;
        F(E + 0x330) = left;
        if (left < 0.0f) {
            uint32_t script = MEM32(E + 0x424);
            F(E + 0x330) = 0.0f;
            if (script) {
                g_esp = B;
                PUSH32(g_esp, 1);
                PUSH32(g_esp, script);
                RECOMP_CALL(sub_00401591);
            }
        }
    }
    flags = MEM32(E + FLAGS);
    if (flags & 0x1000) {
        MEM32(E + FLAGS) = flags | 0x70;
        MEM32(E + 0x344) = 0;
    }
    if (!within(E + 0x428, 32.0f) || !within(E + 0x434, 0.2f)) {            /* 0x517A20: the last place counts as this one, no motion */
        memcpy(GPTR(E + 0x94), GPTR(E + 0x64), 12);
        memcpy(GPTR(E + 0x70), GPTR(E + 0x28), 36);
        memset(GPTR(E + 0x428), 0, 0x3C);
        F(E + 0x440) = F(E + 0x450) = F(E + 0x460) = 1.0f;
    }
    g_esp = B;
    g_ecx = E;
    RECOMP_CALL(sub_00407194);
    F(0x877C618u) += watch_restarted(s->watch, B);
}

void sub_00525100(void)
{
    if (!cryo_native_on(0x00525100u) || !MEM32(0x088633F4u)) { sub_00525100__lifted(); return; }
    uint32_t S = g_esp, B = S - 0x184, forced = MEM8(S + 8), ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    step s = { .S = S, .B = B, .watch = S - 0xB4, .what = MEM8(S + 4) };
    g_esp = B;
    RECOMP_CALL(sub_0040BAAA);
    g_esp = B;
    RECOMP_CALL(sub_0040A006);
    float fade = VARIABLE(0x877DD44u);
    fade = fade < 0.0f ? 0.0f : fade < 1.0f ? fade : 1.0f;
    int by_script = MEM32(0x6D9730u) == 4 && !(VARIABLE(0x877DCECu) == 0.0f);

    for (int32_t i = 0; i < EMITTER_COUNT; ++i) {
        uint32_t E = EMITTERS + EMITTER * (uint32_t)i, flags, place;
        __builtin_prefetch(GPTR(E + 3 * EMITTER + FLAGS));
        __builtin_prefetch(GPTR(E + 3 * EMITTER + 0x410), 1);
        flags = MEM32(E + FLAGS);
        if (!kinds_on(flags) && !MEM32(E + 0x410)) continue;
        if (flags & 0x10000070) continue;
        place = MEM32(E + 0x418) * PLACE + MEM32(0x76218C0u);
        if (MEM8(place + 0x10D)) continue;
        s.E = E;
        s.index = (uint32_t)i;
        s.place = place;
        MEM32(s.watch + 0x20) = 0;
        (void)watch_restarted(s.watch, B);
        one(&s, forced, fade, by_script);
    }
    for (int32_t i = EMITTER_COUNT - 1; i >= 0; --i) {
        uint32_t E = EMITTERS + EMITTER * (uint32_t)i;
        if (!(MEM32(E + FLAGS) & 0x80000)) continue;
        g_esp = B;
        PUSH32(g_esp, MEM32(E + 0xA0));
        g_ecx = WORLD;
        RECOMP_CALL(sub_0040B1C7);
    }
    run_place_script(~0u, 1, B);
    VARIABLE(0x877D18Cu) = 0.0f;
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 4;
}

static float length_of(vec3 v, uint32_t sp)
{
    float square = (float)(((double)v.v[0] * v.v[0] + (double)v.v[1] * v.v[1]) + (double)v.v[2] * v.v[2]);
    if (__builtin_expect(square == square, 1)) return sqrtf(square);
    g_esp = sp;                                         /* the guest's square root reports the error */
    fp_push(square);
    RECOMP_CALL(sub_0060E030);
    return (float)fp_pop();
}

/* The turn since the last frame is added to the matrix at +0x440, the way to the vector at +0x428; +0x434: how far each axis is from where it was. */
void sub_005335D0(void)
{
    if (!cryo_native_on(0x005335D0u)) { sub_005335D0__lifted(); return; }
    uint32_t S = g_esp, B = S - 0x44, E = g_ecx, turn = S - 0x24, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    g_esp = B;
    PUSH32(g_esp, turn);
    PUSH32(g_esp, E + 0x28);
    PUSH32(g_esp, E + 0x70);
    RECOMP_CALL(sub_00405B69);
    g_esp = B - 12;                                     /* the original clears the stack after both */
    PUSH32(g_esp, E + 0x440);
    PUSH32(g_esp, turn);
    PUSH32(g_esp, E + 0x440);
    RECOMP_CALL(sub_00404A2A);
    vec3 at = vec(E + 0x64);
    put(E + 0x428, plus(vec(E + 0x428), minus(at, vec(E + 0x94))));
    put(E + 0x94, at);
    memcpy(GPTR(E + 0x70), GPTR(E + 0x28), 36);
    for (uint32_t axis = 0; axis < 3; ++axis) {
        vec3 away = vec(E + 0x440 + 12 * axis);
        away.v[axis] -= 1.0f;
        F(E + 0x434 + 4 * axis) = length_of(away, B);
    }
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 4;
}
