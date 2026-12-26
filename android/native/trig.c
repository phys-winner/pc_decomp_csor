/* _CIsin 0x60E3B0 and _CIcos 0x60E280 (argument and result in st0): the SSE2 path for ordinary arguments, and the Euler
 * rotation 0x41E7F0 (thunk 0x4016D1), cdecl (matrix, x, y, z), three sines and three cosines. The rest stays lifted. */
#include "crt_trig.h"

void sub_0060E3B0__lifted(void);
void sub_0060E280__lifted(void);
void sub_004016D1__lifted(void);

void sub_0060E3B0(void)
{
    if (!cryo_native_on(0x0060E3B0u) || !crt_trig_sse2() || !crt_trig_ready(g_st[0])) { sub_0060E3B0__lifted(); return; }
    fp_push(crt_sine(fp_pop()));
    g_esp += 4;
}

void sub_0060E280(void)
{
    if (!cryo_native_on(0x0060E280u) || !crt_trig_sse2() || !crt_trig_ready(g_st[0])) { sub_0060E280__lifted(); return; }
    fp_push(crt_cosine(fp_pop()));
    g_esp += 4;
}

void sub_004016D1(void)
{
    uint32_t sp = g_esp, to = MEM32(sp + 4);
    float x = *(float *)GPTR(sp + 8), y = *(float *)GPTR(sp + 12), z = *(float *)GPTR(sp + 16), *m = GPTR(to);
    if (!cryo_native_on(0x004016D1u) || !crt_trig_sse2() || !crt_trig_ready(x) || !crt_trig_ready(y) || !crt_trig_ready(z)) { sub_004016D1__lifted(); return; }
    double cx = (float)crt_cosine(x), sx = (float)crt_sine(x), cy = (float)crt_cosine(y), sy = (float)crt_sine(y), cz = (float)crt_cosine(z), sz = (float)crt_sine(z);
    double szsx = sz * sx;
    m[0] = (float)(szsx * sy + cz * cy);
    m[1] = (float)(sy * sx * cz - sz * cy);
    m[2] = (float)(sy * cx);
    m[3] = (float)(sz * cx);
    m[4] = (float)(cx * cz);
    m[5] = (float)-sx;
    m[6] = (float)(cy * szsx - cz * sy);
    m[7] = (float)(sz * sy + sx * cz * cy);
    m[8] = (float)(cy * cx);
    g_eax = to;
    g_esp = sp + 4;
}
