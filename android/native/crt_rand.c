/* rand 0x60E558 of the CRT and the engine's functions around it (all cdecl):
 *   0x41EB50 (thunk 0x4078DD) (float a)  from -a to a       0x41EC10 (thunk 0x405538) (float a)  from 0 to a
 *   0x41EBD0 (thunk 0x40706D) (float a)  from 0 to a + 1    0x41EB10 (thunk 0x407928) (int n)    from -n to n
 *   0x41EB90 (thunk 0x406EBF) (int n)    0 to n             0x41EC80 (thunk 0x405966) (int n)    0 to n - 1
 *   0x5E9CE0 (own symbol) (to, spread)  adds a number from -spread to spread to each of three values
 *   0x5EAFB0 (own symbol) (to, a)       adds a random direction of a random length from -a to a
 * The sequence of the numbers is the original one. The state is in the CRT's block of the thread (+0x14), which rand asked __getptd for
 * every time; both slots on the way to it are in the TEB as well. Without a block yet, the lifted functions run. */
#include "native_rt.h"
#include <math.h>

#define EPSILON 1.1920928955078125e-07

void sub_0060E558__lifted(void);
void sub_004078DD__lifted(void);
void sub_00405538__lifted(void);
void sub_0040706D__lifted(void);
void sub_00407928__lifted(void);
void sub_00406EBF__lifted(void);
void sub_00405966__lifted(void);
void sub_005E9CE0__lifted(void);
void sub_005EAFB0__lifted(void);

enum { FLS_INDEX = 0x6C3450, TLS_INDEX = 0x6C3454, IAT_TLS_GET_VALUE = 0x88649AC, TEB_SLOTS = 0xE10 };

/* 0 when the CRT has no block for this thread or uses a real FlsGetValue. */
static inline uint32_t thread_block(void)
{
    uint32_t get = MEM32(TLS_INDEX), slot = MEM32(FLS_INDEX), teb = g_fs_base;
    if (!teb || get >= 64u || slot >= 64u) return 0;
    uint32_t getter = MEM32(teb + TEB_SLOTS + 4 * get);
    if (!getter || getter != MEM32(IAT_TLS_GET_VALUE)) return 0;
    return MEM32(teb + TEB_SLOTS + 4 * slot);
}

static inline uint32_t next(uint32_t block)
{
    uint32_t state = MEM32(block + 0x14) * 0x343FDu + 0x269EC3u;
    MEM32(block + 0x14) = state;
    return state >> 16 & 0x7FFF;
}

#define BLOCK_OR_LIFTED(symbol) \
    uint32_t block = cryo_native_on(0x##symbol##u) ? thread_block() : 0; \
    if (!block) { sub_##symbol##__lifted(); return; }

static inline float argument(void) { return *(const float *)GPTR(g_esp + 4); }
static inline void give(double value) { fp_push((double)(float)value); g_esp += 4; }

void sub_0060E558(void)
{
    BLOCK_OR_LIFTED(0060E558)
    g_eax = next(block);
    g_esp += 4;
}

void sub_004078DD(void)
{
    BLOCK_OR_LIFTED(004078DD)
    double a = argument();
    give((double)next(block) / 32767.0 * (a + a) - a);
}

void sub_00405538(void)
{
    BLOCK_OR_LIFTED(00405538)
    give((double)next(block) * argument() * 0x1p-15);
}

void sub_0040706D(void)
{
    BLOCK_OR_LIFTED(0040706D)
    give((double)next(block) * ((double)argument() + 1.0) * 0x1p-15);
}

void sub_00407928(void)
{
    int32_t n = (int32_t)MEM32(g_esp + 4);
    if (n > 0x3FFFFFFF || n < -0x3FFFFFFF) { sub_00407928__lifted(); return; }
    BLOCK_OR_LIFTED(00407928)
    g_eax = (uint32_t)(int32_t)((double)next(block) / 32767.0 * (double)(2 * n) - (double)n);
    g_esp += 4;
}

void sub_00406EBF(void)
{
    BLOCK_OR_LIFTED(00406EBF)
    int32_t n = (int32_t)MEM32(g_esp + 4), result = (int32_t)((double)next(block) * (double)(int32_t)((uint32_t)n + 1) * 0x1p-15);
    g_eax = (uint32_t)(result > n ? n : result);
    g_esp += 4;
}

void sub_00405966(void)
{
    BLOCK_OR_LIFTED(00405966)
    g_eax = (uint32_t)(int32_t)((double)(int32_t)(next(block) * MEM32(g_esp + 4)) * 0x1p-15);
    g_esp += 4;
}

static inline float around_zero(uint32_t block, double a) { return (float)((double)next(block) / 32767.0 * (a + a) - a); }

void sub_005E9CE0(void)
{
    BLOCK_OR_LIFTED(005E9CE0)
    float *to = GPTR(MEM32(g_esp + 4));
    const float *spread = GPTR(MEM32(g_esp + 8));
    for (int i = 0; i < 3; ++i) to[i] = around_zero(block, spread[i]) + to[i];
    g_esp += 4;
}

void sub_005EAFB0(void)
{
    float a = *(const float *)GPTR(g_esp + 8), v[3];
    if (!(a < 1.0e15f && a > -1.0e15f)) { sub_005EAFB0__lifted(); return; }        /* the square stays finite */
    BLOCK_OR_LIFTED(005EAFB0)
    float *to = GPTR(MEM32(g_esp + 4));
    for (int i = 0; i < 3; ++i) v[i] = around_zero(block, a);
    float length = around_zero(block, a);
    float square = (float)((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]);
    square = (float)((double)square + EPSILON);
    double scale = (float)((double)length / (double)sqrtf(square));
    for (int i = 0; i < 3; ++i) to[i] = (float)(v[i] * scale) + to[i];
    g_esp += 4;
}
