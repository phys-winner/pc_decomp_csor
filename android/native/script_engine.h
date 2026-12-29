/* What the native script interpreters share: guest calls, engine procedures, object data.
 * Included by script_stage.c (0x5C9370) and script_run.c (0x5C6860, 0x5B7410). */
#ifndef CRYO_SCRIPT_ENGINE_H
#define CRYO_SCRIPT_ENGINE_H
#include "script_core.h"

#define SHADERS 0x0877E148u
#define PROCEDURES 0x0877E168u
#define OP_COUNT 0x294u
#define PROC_FLAGS 0x29Cu
#define PROC_OPS 0x2C4u
#define OP_SIZE 48u
#define SHADER 0x006DC994u
#define RESULT_1 0x087E199Cu        /* register 1 */
#define LOG_FILE 0x01BC9978u

void void_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

extern void sub_005AF100__lifted(void);
extern void sub_0040141A(void);     /* set_objectdata (op) */
extern void sub_00401591(void);     /* run a procedure (id, defaults) */
extern void sub_004045D4(void);     /* log (file, format, text) */
extern void sub_00404692(void);     /* wave ops (op) */
extern void sub_00404DEF(void);     /* get_objectdata (op) */
extern void sub_00406C2B(void);     /* engine procedure (op) */
extern void sub_004081AC(void);     /* procedure by name: ecx, (name, id, 0/1) */

static inline float loadf(uint32_t va) { return *(const float *)GPTR(va); }
static inline void storef(uint32_t va, float v) { *(float *)GPTR(va) = v; }
/* register whose number the engine keeps at `va` */
static inline uint32_t named(uint32_t va) { return REGISTERS + MEM32(va) * 4u; }

static inline void push(uint32_t v) { g_esp -= 4; MEM32(g_esp) = v; }
static inline void pushf(float v) { g_esp -= 4; storef(g_esp, v); }
static inline void call(void (*f)(void)) { push(RECOMP_RETADDR); f(); }
static inline void call_op(void (*f)(void), uint32_t op) { push(op); call(f); g_esp += 4; }

/* The parser may move the op index, which lives at `slot`. */
static __attribute__((noinline)) void evaluate_value(uint32_t op, uint32_t slot, uint32_t to)
{
    if (__builtin_expect(MEM32(op + COUNT) == 0, 0)) {
        push(to);
        push(slot);
        push(op);
        call(sub_005B6C20__lifted);
        g_esp += 12;
    } else g_backedges += script_evaluate(op, slot, to);
}

/* One arithmetic op writing to the output. Use the already decoded head and
 * address for register and literal pairs. Other operands take the usual path. */
static __attribute__((noinline)) void arithmetic(uint32_t head, const volatile guest_u32 *at, uint32_t to,
                                                uint32_t slot, uint32_t op)
{
    uint32_t pair = at[1], ka = (pair >> 12) & 7, kb = (pair >> 28) & 7;
    if ((ka == 1 || ka == 4) && (kb == 1 || kb == 4)) {
        float a = ka == 1 ? *(const volatile guest_f32 *)(at + 2) : loadf(REGISTERS + (pair & 0xFFF) * 4u);
        float b = kb == 1 ? *(const volatile guest_f32 *)(at + 3) : loadf(REGISTERS + ((pair >> 16) & 0xFFF) * 4u);
        if (pair & 0x8000u) a = -a;
        if (pair >> 31) b = -b;
        storef(to, script_arithmetic(head & 0xFFFFu, a, b));
        ++g_backedges;
    } else evaluate_value(op, slot, to);
}

/* A single MOV to the output is common in material and particle scripts.
 * The right operand is unused, but an indexed one has the guest SSE2
 * fallback in script_op. Keep that case on the general path. */
static inline __attribute__((always_inline)) void value(uint32_t op, uint32_t slot, uint32_t to)
{
    /* Each op and expression is contiguous in the guest window. Translate
     * the two bases once, including on ARMv7 where words can be unaligned. */
    const volatile guest_u32 *entry = GPTR(op);
    if (entry[COUNT / 4] == 1) {
        const volatile guest_u32 *at = GPTR(entry[OPS / 4]);
        uint32_t head = at[0];
        if (head == 0x00010001u) {
            uint32_t pair = at[1], kind = (pair >> 12) & 7;
            if ((kind == 1 || kind == 4) && !((0x60u >> ((pair >> 28) & 7)) & 1u)) {
                uint32_t bits = kind == 1 ? at[2] : MEM32(REGISTERS + (pair & 0xFFF) * 4u);
                MEM32(to) = bits ^ ((pair & 0x8000u) << 16);
                ++g_backedges;
                return;
            }
        } else if (head - 0x10004u < 4u) {
            arithmetic(head, at, to, slot, op);
            return;
        }
    }
    evaluate_value(op, slot, to);
}

/* math.triangle / sawtooth, bodies 0x41C8B0 and 0x41C810: every step is rounded to float there. */
static float wave(int triangle, float time, float life, float low, float high, float speed, float phase)
{
    float x, y, z;
    uint32_t bits;
    if (speed < 0.0f) speed = (float)((double)speed * -1000.0 / (double)life);
    x = (float)((double)speed * (double)time + (double)phase);
    y = (float)((double)x - 0.5);
    z = (float)((double)y + 12582912.0);
    memcpy(&bits, &z, 4);
    y = (float)((double)x - (double)(int32_t)(bits - 0x4B400000u));
    if (triangle) {
        if (y > 0.5f) y = (float)(1.0 - (double)y);
        y = y + y;
    }
    return (float)((double)y * (double)high + (double)low);
}

static void engine_call(uint32_t op)
{
    uint32_t what = MEM32(op + 4);
    if (what == 140 || what == 142) {
        uint32_t args = named(0x0877D25Cu);
        float time = (float)((double)loadf(named(0x0877D0A4u)) / 1000.0);
        storef(named(0x0877D258u), wave(what == 140, time, loadf(named(0x0877D0A8u)), loadf(args), loadf(args + 4),
                                        loadf(args + 8), loadf(args + 12)));
    } else call_op(sub_00406C2B, op);
}

/* No op of `lifted_only` in the procedure? 2 in the table = already logged. */
static int supported(uint32_t procedure, uint8_t *lifted_only, uint32_t codes, const char *who)
{
    const volatile guest_u32 *op = GPTR(MEM32(procedure + PROC_OPS));
#pragma clang loop unroll_count(2)
    for (int32_t n = (int32_t)MEM32(procedure + OP_COUNT); n > 0; --n, op += OP_SIZE / 4) {
        uint32_t code = *op;
        if (code < codes && lifted_only[code]) {
            if (lifted_only[code] == 1) {
                lifted_only[code] = 2;
                void_log("[native] %s: op %u is left to the lifted body, first in %.63s", who, code, (const char *)GPTR(procedure));
            }
            return 0;
        }
    }
    return 1;
}

static void log_missing(uint32_t format, uint32_t name)
{
    push(name);
    push(format);
    push(LOG_FILE);
    call(sub_004045D4);
    g_esp += 12;
}

static uint32_t find(uint32_t table, uint32_t name, uint32_t id, uint32_t flag)
{
    push(flag);
    push(id);
    push(name);
    g_ecx = table;
    call(sub_004081AC);
    return g_eax;
}

/* call_procedure ops: the id is looked up once. */
static void run_procedure(uint32_t op, uint32_t defaults)
{
    if (MEM32(op + 4) == 0) {
        uint32_t name = MEM32(op + 0x1C), id = find(PROCEDURES, name, 0xFFFFFFFFu, 1);
        if ((int32_t)id < 0) {
            log_missing(0x00684A3Cu, name);
            id = 0;
        }
        MEM32(op + 4) = id;
    }
    push(defaults);
    push(MEM32(op + 4));
    call(sub_00401591);
    g_esp += 8;
}

static void current_shader(uint32_t op)
{
    if ((int32_t)MEM32(op + 4) >= 0) {
        uint32_t id = find(SHADERS, MEM32(op + 0x1C), MEM32(op + 4), 0);
        MEM32(op + 4) = id;
        if ((int32_t)id < 0) log_missing(0x0068A200u, MEM32(op + 0x1C));
    }
    MEM32(SHADER) = MEM32(op + 4);
}

static inline int holds(uint32_t op)
{
    int yes = script_condition(op);
    if (yes < 0) {
        call_op(sub_005AF100__lifted, op);
        yes = g_eax != 0;
    }
    return yes;
}

/* get / set_objectdata, bodies 0x5B2920 and 0x5B5520: the objects the particles use, the rest is called.
 * 1 camera, 19 gfxobject, 28 gfx_params, 30 gfx_speed; a particle has 276 bytes. */
#define PARTICLES 0x01BC0E7Cu       /* pointer */
#define PARTICLE_SIZE 276u
#define WRITTEN 0x087BDF0Cu

static const uint8_t particle_floats[15] = { 0x18, 0x1C, 0x20, 0x24, 0x28, 0x2C, 0x30, 0x34, 0x38, 0x48, 0x4C, 0x50, 0x54, 0x58, 0x5C };

static void get_objectdata(uint32_t op)
{
    uint32_t what = MEM32(op + 4), to = named(0x0877D2B8u), from;
    int32_t index;
    if (!(what == 1 || what == 19 || what == 28 || what == 30) || MEM32(SSE2_PRESENT) == 0) goto lifted;
    index = to_int(loadf(named(0x0877D21Cu)));
    from = MEM32(PARTICLES) + (uint32_t)index * PARTICLE_SIZE;
    if (what == 28) {
        memmove(GPTR(to), GPTR(from + 236), 40);
        MEM32(WRITTEN) = 10;
    } else if (what == 30) {
        for (uint32_t k = 0; k < 12; k += 4) MEM32(to + k) = MEM32(from + 0x24 + k);
        MEM32(WRITTEN) = 3;
    } else if (what == 1) {
        for (uint32_t k = 0; k < 12; k += 4) MEM32(to + k) = MEM32(0x006D69E0u + k);
        for (uint32_t k = 0; k < 16; k += 4) MEM32(to + 12 + k) = MEM32(0x006D6A50u + k);
        MEM32(to + 28) = 0;
        MEM32(WRITTEN) = 8;
    } else {
        if (index < 0 || index > 0x2000) goto lifted;
        storef(to, (float)(int32_t)MEM32(from + 4));
        for (uint32_t k = 0; k < 15; ++k) MEM32(to + 4 + k * 4) = MEM32(from + particle_floats[k]);
        storef(to + 64, (float)(int32_t)MEM32(from + 0x68));
        storef(to + 68, (float)(int16_t)MEM16(from + 0x70));
        storef(to + 72, (float)(int32_t)MEM32(from + 8));
        storef(to + 76, (float)(int32_t)MEM32(from + 0x64));
        storef(to + 80, (float)(int32_t)MEM32(from + 0xE8));
        MEM32(WRITTEN) = 21;
    }
    return;
lifted:
    call_op(sub_00404DEF, op);
}

static void set_objectdata(uint32_t op)
{
    uint32_t what = MEM32(op + 4), from = named(0x0877D2B8u), to;
    if (!(what == 19 || what == 28 || what == 30) || MEM32(SSE2_PRESENT) == 0) {
        call_op(sub_0040141A, op);
        return;
    }
    to = MEM32(PARTICLES) + (uint32_t)to_int(loadf(named(0x0877D21Cu))) * PARTICLE_SIZE;
    if (what == 28) memmove(GPTR(to + 236), GPTR(from), 40);
    else if (what == 30) for (uint32_t k = 0; k < 12; k += 4) MEM32(to + 0x24 + k) = MEM32(from + k);
    else {
        MEM32(to + 4) = (uint32_t)to_int(loadf(from));
        for (uint32_t k = 0; k < 15; ++k) MEM32(to + particle_floats[k]) = MEM32(from + 4 + k * 4);
        MEM32(to + 0x68) = (uint32_t)to_int(loadf(from + 64));
        MEM16(to + 0x70) = (uint16_t)to_int(loadf(from + 68));
        MEM32(to + 8) = (uint32_t)to_int(loadf(from + 72));
        MEM32(to + 0x64) = (uint32_t)to_int(loadf(from + 76));
    }
}

static inline void yield_point(void)
{
    if (__builtin_expect(g_backedges >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
}

#endif
