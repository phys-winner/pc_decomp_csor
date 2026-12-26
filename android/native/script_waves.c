/* 0x5BC8F0 (thunk 0x406C2B) cdecl (request): the 298 commands of the scripts. Handled here are the waves, which the scripts of the
 * particles call again and again: 139 sine, 140 triangle, 142 saw (0x41C980, 0x41C8B0, 0x41C810: from a time in ms, a period, and
 * base, height, frequency, phase in four script variables), 141 and 143 triangle and saw of time / period without the rest.
 * Everything else runs in the lifted function. request: command +4, 0 until its name was looked up.
 * 0x5B07E0 cdecl (request) is the same for one value of a particle, its result goes to variable 1: 135 a variable, 136 sine, 137 triangle,
 * 138 saw, 143 the last result between two bounds. request: command +0, variable +4, base +0Ch, height +10h, frequency +14h, phase +18h.
 * No caller of the two reads eax except what 0x5BC8F0 leaves. */
#include "engine_math.h"
#include "crt_trig.h"

void sub_005BC8F0__lifted(void);
void sub_005B07E0__lifted(void);

#define FLOATS(va) ((float *)GPTR(va))
#define VARIABLE(slot) FLOATS(0x87E1998 + 4 * MEM32(slot))

/* x without its whole part, the way the engine does it: rounded to nearest after 0.5 less, in the mantissa of a float. */
MATH float fraction(float x)
{
    float shifted = (x - 0.5f) + 12582912.0f;
    uint32_t bits;
    memcpy(&bits, &shifted, 4);
    return (float)((double)x - (double)(int32_t)(bits + 0xB4C00000u));
}

MATH float triangle(float x)
{
    float part = fraction(x);
    if (part > 0.5f) part = 1.0f - part;
    return part + part;
}

/* 0 when the command is not handled here. */
static int wave(uint32_t command)
{
    const float *shape = VARIABLE(0x877D25C);
    float time = *VARIABLE(0x877D0A4), period = *VARIABLE(0x877D0A8), result;
    if (command == 141) result = triangle(time / period) * shape[0];
    else if (command == 143) result = (float)((double)fraction(time / period) * shape[1] + shape[0]);
    else {
        float often = shape[2], height;
        if (often < 0.0f) often = (float)((double)often * -1000.0 / period);
        double phase = (double)often * (float)(time / 1000.0) + shape[3];
        if (command == 140) height = triangle((float)phase);
        else if (command == 142) height = fraction((float)phase);
        else {
            float angle = (float)((phase + phase) * *(const double *)GPTR(0x67A278));
            if (command != 139 || !crt_trig_sse2() || !crt_trig_ready(angle)) return 0;
            height = (float)crt_sine(angle);
        }
        result = (float)((double)height * shape[1] + shape[0]);
    }
    *VARIABLE(0x877D258) = result;
    return 1;
}

void sub_005BC8F0(void)
{
    uint32_t command = MEM32(MEM32(g_esp + 4) + 4);
    if (command - 139 > 4 || !cryo_native_on(0x005BC8F0u) || !wave(command)) { sub_005BC8F0__lifted(); return; }
    g_eax = MEM32(0x877D258);
    g_esp += 4;
}

static int value(uint32_t request)
{
    uint32_t command = MEM32(request);
    const float *shape = FLOATS(request + 12);              /* base, height, frequency, phase */
    float *to = FLOATS(0x87E199C), height;
    if (command == 135) {
        uint32_t variable = MEM32(request + 4);
        if (!variable) return 0;                            /* its name has to be looked up */
        *to = *FLOATS(0x87E1998 + 4 * variable);
        return 1;
    }
    if (command == 143) {
        float last = *to;
        if (shape[0] > last) last = shape[0];
        if (shape[1] < last) last = shape[1];
        *to = last;
        return 1;
    }
    if (command - 136 > 2) return 0;
    float often = shape[2];
    if (often < 0.0f) often = (float)((double)often * -1000.0 / *VARIABLE(0x877D0A8));
    double phase = (double)often * (float)(*VARIABLE(0x877D0A4) / 1000.0) + shape[3];
    if (command == 137) height = triangle((float)phase);
    else if (command == 138) height = fraction((float)phase);
    else {
        float angle = (float)((phase + phase) * *(const double *)GPTR(0x67A278));
        if (!crt_trig_sse2() || !crt_trig_ready(angle)) return 0;
        height = (float)crt_sine(angle);
    }
    *to = (float)((double)height * shape[1] + shape[0]);
    return 1;
}

void sub_005B07E0(void)
{
    if (!cryo_native_on(0x005B07E0u) || !value(MEM32(g_esp + 4))) { sub_005B07E0__lifted(); return; }
    g_esp += 4;
}
