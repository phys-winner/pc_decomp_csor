/* sub_0040BBFE (body 0x495F90) thiscall (place x y z, point x y z): is the point in this box when the box stands at the place. Called four times for
 * every face of a level while it loads. The sums are made in double as in the lifted body; a NaN is outside. */
#include "native_rt.h"

void sub_0040BBFE__lifted(void);

void sub_0040BBFE(void)
{
    if (!cryo_native_on(0x0040BBFEu)) { sub_0040BBFE__lifted(); return; }
    const float *box = (const float *)GPTR(g_ecx), *arg = (const float *)GPTR(g_esp + 4);
    uint32_t in = 1;
    for (int i = 0; i < 3 && in; ++i) in = (double)arg[3 + i] >= (double)box[i] + (double)arg[i] && (double)arg[i] + (double)box[3 + i] >= (double)arg[3 + i];
    g_eax = in;
    g_esp += 28;
}
