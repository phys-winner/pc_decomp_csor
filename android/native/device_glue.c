/* 0x44C2A0 (thunk 0x40AB8C) thiscall (), before a draw call: layout, vertices and indices that changed.
 * The methods of the device stay calls, in the old order. 0x4499A0, 0x4499F0 and 0x449460 (passes, rows of a structure) were tried too:
 * nearly all of their cost is in the calls, 309 -> 302, 284 -> 247 and 5704 -> 4808 instructions, so they stay as they are. */
#include "native_rt.h"

void sub_0040AB8C__lifted(void);

/* RECOMP_ICALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

static inline void method(uint32_t object, uint32_t which) { g_ecx = object; RECOMP_ICALL(MEM32(MEM32(object) + which)); }

void sub_0040AB8C(void)
{
    uint32_t device = g_ecx;
    if (!cryo_native_on(0x0040AB8Cu)) { sub_0040AB8C__lifted(); return; }
    uint32_t start = g_esp;
    if (MEM8(device + 0x17C)) {
        PUSH32(g_esp, MEM32(MEM32(device + 0x178) + 4));
        PUSH32(g_esp, 0);
        method(device, 0x1A4);
        uint32_t key = (MEM32(MEM32(device + 0x178)) & 0x1FF7F) | (MEM32(device + 0x188) ? 0x1F000 : 0) | 0x40, found = 0;
        for (int32_t i = 0, count = (int32_t)MEM32(device + 0x160); i < count; ++i)       /* 0x44C1E0 */
            if ((MEM32(device + 0x64 + 8 * (uint32_t)i) | 0x40) == key) { found = device + 0x60 + 8 * (uint32_t)i; break; }
        MEM32(device + 0x5C) = found;
        PUSH32(g_esp, MEM32(found));
        method(device, 0x154);
        MEM8(device + 0x17C) = 0;
        MEM8(device + 0x184) = 1;
    }
    if (MEM8(device + 0x184)) {
        uint32_t indices = MEM32(device + 0x180);
        PUSH32(g_esp, indices ? indices : MEM32(MEM32(device + 0x178) + 0x30));
        method(device, 0x1AC);
        MEM8(device + 0x184) = 0;
    }
    if (MEM8(device + 0x190)) {
        uint32_t second = MEM32(device + 0x188);
        PUSH32(g_esp, second ? MEM32(second + 0x2C) : 0);
        PUSH32(g_esp, second ? MEM32(device + 0x18C) : 0);
        method(device, 0x1A8);
        MEM8(device + 0x190) = 0;
    }
    g_esp = start + 4;
}
