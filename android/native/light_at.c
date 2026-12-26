/* 0x4F8FA0 (thunk 0x402F7C) thiscall float *(float out[4], const float at[3], float radius), ret 12: the light that reaches a place.
 * this: +0xC lights (records of 0x108 bytes), +0x1C entries of 28 bytes with the number of a light first, +0x24 their number.
 * light: +0 place, +0x24 colour, +0x54 reach, +0x5C brightness, +0x8C flags (0x40 = off, 1 = with a volume, asked at 0x40619A), +0xA4 volume.
 * Each colour is limited to 0..255 and divided by 255; out[3] = 1. 1 % of the game thread in bios51.
 * Rounded to float where the original stores floats, in double between that, products and sums in its order. */
#include "engine_math.h"

void sub_00402F7C__lifted(void);
void sub_0040619A(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

#define SCALE(at) ((double)MEMF(0x87E1998u + 4u * MEM32(at)))

/* fcom as the original asks: below 0 -> 0, below 255 -> itself, else 255 (a NaN too) */
MATH float limited(float v) { return 0.0 > (double)v ? 0.0f : (double)v < 255.0 ? v : 255.0f; }

void sub_00402F7C(void)
{
    if (!cryo_native_on(0x00402F7Cu)) { sub_00402F7C__lifted(); return; }
    const uint32_t S = g_esp, self = g_ecx, out = MEM32(S + 4), at = MEM32(S + 8);
    const uint32_t ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    const float radius = MEMF(S + 12);
    MEMF(out) = 0; MEMF(out + 4) = 0; MEMF(out + 8) = 0; MEMF(out + 12) = 1;
    for (int32_t i = 0; i < (int32_t)MEM32(self + 0x24); ++i) {
        const uint32_t light = MEM32(self + 0xC) + 0x108u * MEM32(MEM32(self + 0x1C) + 28u * (uint32_t)i), flags = MEM32(light + 0x8C);
        if (flags & 0x40) continue;
        const double x = MEMF(at) - MEMF(light), y = MEMF(at + 4) - MEMF(light + 4), z = MEMF(at + 8) - MEMF(light + 8);
        const float reach = MEMF(light + 0x54), square = (float)(y * y + x * x + z * z);
        const double r = (double)reach + (double)radius;
        if ((double)square > r * r) continue;
        float part = square / (float)((double)reach * (double)reach);
        if (1.0 < (double)part) continue;
        if (flags & 1) {
            g_esp = S - 0x3C;                   /* the original's frame: the sphere lies at its top */
            const uint32_t sphere = S - 0x10;
            MEMF(sphere + 4) = MEMF(at); MEMF(sphere + 8) = MEMF(at + 4); MEMF(sphere + 12) = MEMF(at + 8); MEMF(sphere) = radius;
            PUSH32(g_esp, sphere);
            g_ecx = light + 0xA4;
            RECOMP_CALL(sub_0040619A);
            if (!(g_eax & 0xFF)) continue;
        }
        part = (float)(1.0 - (double)part);
        const double p = part, bright = MEMF(light + 0x5C);
        MEMF(out) = (float)((double)MEMF(light + 0x24) * p * bright * SCALE(0x877DF2Cu) * SCALE(0x877DF30u) + (double)MEMF(out));
        MEMF(out + 4) = (float)((double)MEMF(light + 0x28) * p * bright * SCALE(0x877DF2Cu) * SCALE(0x877DF30u) + (double)MEMF(out + 4));
        MEMF(out + 8) = (float)(p * (double)MEMF(light + 0x2C) * bright * SCALE(0x877DF2Cu) * SCALE(0x877DF30u) + (double)MEMF(out + 8));
    }
    for (int c = 0; c < 3; ++c) MEMF(out + 4 * c) = (float)((double)limited(MEMF(out + 4 * c)) / 255.0);
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_eax = out;
    g_esp = S + 16;
}
