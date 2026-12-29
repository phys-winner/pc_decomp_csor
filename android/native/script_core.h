/* Shared by the natives of the script machine: expressions (0x5B6C20) and conditions (0x5AF100).
 * What the data looks like: material_expr.c and script_cond.c. */
#ifndef CRYO_SCRIPT_CORE_H
#define CRYO_SCRIPT_CORE_H
#pragma STDC FP_CONTRACT OFF

#include "native_rt.h"
#include <math.h>
#include <string.h>

#define GPTR(va) ((void *)ADDR(va))
#define REGISTERS 0x087E1998u
#define PARAMETERS 0x0877D2E0u      /* pointer; the values start at +0x50 */
#define STRINGS 0x0880D9A4u         /* 100 bytes each */
#define SSE2_PRESENT 0x088633F4u    /* selects cvttsd2si in the CRT's _ftol2_sse */
#define COOKIE 0x006C32A0u
#define COUNT 0x04u
#define OPS 0x1Cu

extern void sub_005B6C20__lifted(void);

static const float zero = 0.0f;
static const float sign[2] = { 1.0f, -1.0f };
static const uint32_t index_mask[8] = { 0, 0, 0, 0xF, 0xFFF, 0xF, 0xFFF, 0 };

static void lifted_op(uint32_t op, uint32_t parsed, uint32_t value)
{
    uint32_t sp = g_esp, expression = sp - 0x40;
    MEM32(expression + COUNT) = 1;
    MEM32(expression + OPS) = op;
    g_esp = expression - 0x10;
    MEM32(g_esp) = 0xDEAD0000u;
    MEM32(g_esp + 4) = expression;
    MEM32(g_esp + 8) = parsed;
    MEM32(g_esp + 12) = value;
    sub_005B6C20__lifted();
    g_esp = sp;
}

static inline int32_t to_int(float v) { return sse_cvt_i32((double)v, 1); }

/* Kind 5 (the number is a parameter) wraps at the register file, kind 6 (a register) does not. */
static float indexed(uint32_t kind, float number)
{
    uint32_t index = (uint32_t)to_int(number);
    return *(const float *)GPTR(REGISTERS + (kind == 5 ? index & 0xFFF : index) * 4u);
}

/* One op, all kinds of operands. 0: the lifted body has to do it. */
static __attribute__((noinline)) int script_op(uint32_t at, uint32_t value)
{
    float *const registers = (float *)GPTR(REGISTERS);
    const uint32_t *op = (const uint32_t *)GPTR(at);
    const float *base[8];
    uint32_t head = op[0], pair = op[1], to = head >> 16;
    uint32_t kind_a = (pair >> 12) & 7, kind_b = (pair >> 28) & 7;
    float a, b, r = 0.0f;

    base[0] = (const float *)GPTR(value);
    base[2] = base[7] = &zero;
    base[3] = base[5] = (const float *)GPTR(MEM32(PARAMETERS) + 0x50);
    base[4] = base[6] = registers;
    base[1] = (const float *)(op + 2);
    a = base[kind_a][pair & index_mask[kind_a]];
    base[1] = (const float *)(op + 3);
    b = base[kind_b][(pair >> 16) & index_mask[kind_b]];
    if (((0x60u >> kind_a) | (0x60u >> kind_b)) & 1u) {     /* the value is a register number */
        if (MEM32(SSE2_PRESENT) == 0) return 0;
        if ((0x60u >> kind_a) & 1u) a = indexed(kind_a, a);
        if ((0x60u >> kind_b) & 1u) b = indexed(kind_b, b);
    }
    a *= sign[(pair >> 15) & 1u];
    b *= sign[pair >> 31];
    switch (head & 0xFFFFu) {
    case 1: r = a; break;
    case 4: r = b + a; break;
    case 5: r = a - b; break;
    case 6: r = b * a; break;
    case 7: r = a / b; break;
    case 2: case 3: case 8: case 9: case 10: {
        int32_t x, y;
        if (MEM32(SSE2_PRESENT) == 0) return 0;
        y = to_int(b);
        x = to_int(a);
        switch (head & 0xFFFFu) {
        case 2: x = (int32_t)((uint32_t)x << (y & 31)); break;
        case 3: x >>= y & 31; break;
        case 8: x |= y; break;
        case 9: x &= y; break;
        default: x ^= y; break;
        }
        r = (float)x;
        break;
    }
    case 21: r = fabsf(a); break;
    case 27: r = a * a; break;
    case 28:
        if (!(a > 0.0f && a < INFINITY)) return 0;
        r = sqrtf(a);
        break;
    case 31: r = fabsf(a) < 0.5f ? 1.0f : 0.0f; break;
    case 22: case 23: case 24: case 25: case 30: case 32: case 33: case 34: case 35:
        return 0;
    default: break;
    }
    *(to == 1 ? (float *)GPTR(value) : registers + (to & 0xFFF)) = r;
    return 1;
}

/* Where an operand without a detour is; the caller has excluded the kinds 5 and 6. */
static inline __attribute__((always_inline)) const float *plain(uint32_t kind, uint32_t index, uint32_t constant, uint32_t value)
{
    if (kind == 4) return (const float *)GPTR(REGISTERS + (index & 0xFFF) * 4u);
    if (kind == 1) return (const float *)GPTR(constant);
    if (kind == 3) return (const float *)GPTR(MEM32(PARAMETERS) + 0x50 + (index & 0xF) * 4u);
    return kind == 0 ? (const float *)GPTR(value) : &zero;
}

/* The order of the operands matches the guest, including for addition and multiplication. */
static inline float script_arithmetic(uint32_t code, float a, float b)
{
    return code == 6 ? b * a : code == 4 ? b + a : code == 5 ? a - b : a / b;
}

/* All ops of a parsed expression. Returns the number of ops done here; needs g_esp below everything in use.
 * Copies, sums, products and quotients of plain operands are done in place, without a stack frame. */
static inline uint32_t script_evaluate(uint32_t expression, uint32_t parsed, uint32_t value)
{
    uint32_t backedges = 0;
    int32_t i = 0;

    for (; i < (int32_t)MEM32(expression + COUNT); ++i) {
        uint32_t at = MEM32(expression + OPS) + (uint32_t)i * 16u;
        uint32_t head = MEM32(at), pair = MEM32(at + 4), to = head >> 16, code = head & 0xFFFFu;
        uint32_t kind_a = (pair >> 12) & 7, kind_b = (pair >> 28) & 7;

        if (__builtin_expect(((0xF2u >> (code & 31)) & (code < 8) & ~(0x60u >> kind_a) & ~(0x60u >> kind_b)) & 1u, 1)) {
            float a = *plain(kind_a, pair, at + 8, value), r;
            if (__builtin_expect(pair & 0x8000u, 0)) a = -a;
            if (code == 1) r = a;
            else {
                float b = *plain(kind_b, pair >> 16, at + 12, value);
                if (__builtin_expect(pair >> 31, 0)) b = -b;
                r = script_arithmetic(code, a, b);
            }
            *(float *)GPTR(to == 1 ? value : REGISTERS + (to & 0xFFF) * 4u) = r;
            ++backedges;
        } else if (script_op(at, value)) ++backedges;
        else lifted_op(at, parsed, value);
    }
    return backedges;
}

static inline float number(uint32_t va) { return *(const float *)GPTR(va); }

static inline int operand(uint32_t op, uint32_t what, float *v)
{
    switch ((int32_t)what >> 16) {
    case 1: *v = number(op + 0x10); return 1;
    case 3: *v = number(MEM32(PARAMETERS) + 0x50 + (what & 0xF) * 4); return 1;
    case 4: *v = number(REGISTERS + (what & 0xFFF) * 4); return 1;
    case 5: *v = number(REGISTERS + (uint32_t)to_int(number(MEM32(PARAMETERS) + 0x50 + (what & 0xF) * 4)) * 4u); return 1;
    case 6: *v = number(REGISTERS + (uint32_t)to_int(number(REGISTERS + (what & 0xFFF) * 4)) * 4u); return 1;
    default: return 0;
    }
}

/* 0 / 1, or -1: the lifted body has to do it. */
static inline int script_condition(uint32_t op)
{
    uint32_t code = MEM32(op + 4), a_is, b_is;
    float a = 0.0f, b = 0.0f;
    int known;

    if (MEM32(op + 0x2C) & 0x80u) return 0;
    if (code == 0 || MEM32(SSE2_PRESENT) == 0) return -1;
    a_is = MEM32(op + 0x14);
    b_is = MEM32(op + 0x18);
    if (code == 11 || code == 12) {
        int differ = strcmp((const char *)GPTR(STRINGS + (a_is & 0x3FF) * 100), (const char *)GPTR(STRINGS + (b_is & 0x3FF) * 100)) != 0;
        return code == 11 ? !differ : differ;
    }
    if (code > 8) return 0;
    if ((int32_t)a_is >> 16 == 8) {
        a = (float)(int8_t)MEM8(STRINGS + (a_is & 0x3FF) * 100);
        known = 1;
    } else known = operand(op, a_is, &a);
    if (!known || !operand(op, b_is, &b)) return -1;
    switch (code) {
    case 1: return (double)fabsf(a - b) < 0.01;
    case 2: return (double)fabsf(a - b) > 0.01;
    case 3: return a < b;
    case 4: return a <= b;
    case 5: return a > b;
    case 6: return a >= b;
    case 7: return (to_int(a) & to_int(b)) > 0;
    default: return b == 0.0f;
    }
}

#endif
