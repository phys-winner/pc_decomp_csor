/* The two D3DX9_39.dll functions cryostasis.exe imports. The recompiled DLL is not in the build (config/modules.json).
 * D3DXCreateEffectFromFileA: only Effect_DX9 (sub_00442DE0) calls it, the shader model 2/3 renderer. The port always runs shader model 4
 * (cryo_config.c), and Direct3DCreate9 is no renderer (cryo_d3d9.c). On an error without an error buffer the exe reports "File not found".
 * D3DXFloat32To16Array: the .hdr texture loader (sub_00459090) calls it. This is the SSE2 path (0x30365A1E) the original picks here:
 * groups of eight by its vector kernel (0x30365968), the rest by the scalar loop (0x301819CC). The two differ, as they do in the original:
 * the kernel ends in infinity, for NaN too, and rounds ties down; the scalar loop ends in 0x7FFF and rounds ties to even.
 * tests/test_native_d3dx9_half.py compares it with the lifted code. */
#include "host.h"
#include <stdlib.h>
#include <string.h>

#define D3DX9 "d3dx9_39.dll"
#define D3DERR_NOTAVAILABLE_ 0x8876086Au

WINAPI_EXPORT(D3DX9, D3DXCreateEffectFromFileA, 8)
{
    char *name = ARG(1) ? void_astr_utf8(ARG(1)) : NULL;
    void_log("[d3dx9] D3DXCreateEffectFromFileA(%s): not in this build, the renderer is Direct3D 10 only", name ? name : "?");
    free(name);
    if (ARG(6)) MEM32(ARG(6)) = 0;
    if (ARG(7)) MEM32(ARG(7)) = 0;
    return D3DERR_NOTAVAILABLE_;
}

static uint16_t half_scalar(uint32_t bits)
{
    uint32_t sign = bits >> 16 & 0x8000u, a = bits & 0x7FFFFFFFu;
    if (a > 0x47FFEFFFu) return (uint16_t)(sign | 0x7FFFu);
    if (a >= 0x38800000u) {
        a = (a >> 13 & 1u) + a - 0x37FFF001u;
    } else {
        uint32_t shift = 0x71u - (a >> 23), m = (a & 0x7FFFFFu) | 0x800000u;
        m = shift > 0x1Fu ? 0 : m >> shift;
        a = (m >> 13 & 1u) + m + 0xFFFu;
    }
    return (uint16_t)(a >> 13 | sign);
}

static uint16_t half_vector(uint32_t bits)
{
    uint32_t sign = bits >> 16 & 0x8000u, a = bits & 0x7FFFFFFFu;
    float value, least;
    memcpy(&value, &a, 4);
    a = 0x38800000u;                    /* 2^-14, the smallest normal half */
    memcpy(&least, &a, 4);
    if (value < least) {                /* the sum has the denormal half in its low bits */
        value += least;
        memcpy(&a, &value, 4);
        a -= 0x00800000u;
    } else memcpy(&a, &value, 4);
    a = (a + 0xC8000FFFu) >> 13;
    return (uint16_t)((a > 0x7C00u ? 0x7C00u : a) | sign);
}

WINAPI_EXPORT(D3DX9, D3DXFloat32To16Array, 3)
{
    static int logged;
    uint32_t out = ARG(0), in = ARG(1), n = ARG(2);
    if (!logged) {
        logged = 1;
        void_log("[d3dx9] D3DXFloat32To16Array: native, first call with %u values", n);
    }
    for (uint32_t blocks = n >> 3; blocks; --blocks, in += 32, out += 16) {
        uint32_t f[8];                  /* the kernel reads a whole group before it writes: the arrays may overlap */
        uint16_t h[8];
        memcpy(f, GPTR(in), sizeof f);
        for (int i = 0; i < 8; ++i) h[i] = half_vector(f[i]);
        memcpy(GPTR(out), h, sizeof h);
    }
    for (uint32_t i = 0; i < (n & 7u); ++i) MEM16(out + 2 * i) = half_scalar(MEM32(in + 4 * i));
    return ARG(0);
}
