"""android/native/model_box.c (0x4FD3D0) against the lifted bodies of 0x4FD3D0, 0x4FCED0 and 0x4CF0E0, on aarch64.
Compared: the whole model record with its vertices, esp, the callee-saved registers and the x87 stack. eax, ecx and edx are not compared: the
only caller (0x5167F4) writes them before it reads them."""
from native_case import run

NAMES = ["sub_00407D6A"]
HARNESS = r"""
#include <math.h>
#define MODEL 0x20000000u
#define POINTS (MODEL + 0x1000u)
#define SIZE 0x4000u
#define SP 0x90000u
void sub_00407D6A(void);
void sub_00407D6A__lifted(void);
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, done = 0, none = 0;
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        const uint32_t n = cost ? 600 : below(8) ? below(40) : below(900);
        const uint32_t points = cost || below(12) ? POINTS + 4 * below(8) : MODEL + 0x60 + 4 * below(0x120);       /* some over the record */
        for (uint32_t i = 0; i < 0x480; i += 4) MEM32(MODEL + i) = below(4) ? bits_of(coordinate(0)) : rnd();
        const int odd = cost ? 0 : below(3) ? 0 : 60, same = below(4) == 0;
        for (uint32_t i = 0; i < 3 * n; ++i) MEM32(points + 4 * i) = bits_of(same ? (below(2) ? 0.0f : -0.0f) : below(30) ? coordinate(odd) : below(2) ? 3e6f : -3e6f);
        MEM32(MODEL + 0x44) = below(20) || cost ? n : below(2) ? 0u : 0x80000005u;
        MEM32(MODEL + 0x188) = points;
        MEM8(MODEL + 0x41C) = cost || below(8) ? 0 : 1 + below(255);
        MEM8(MODEL + 0x41A) = cost || below(8) ? 1 + below(255) : 0;
        done += !MEM8(MODEL + 0x41C) && MEM8(MODEL + 0x41A); none += (int32_t)MEM32(MODEL + 0x44) <= 0;
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        const uint32_t arguments[3] = {0xDEAD0000u, MODEL, rnd()};
        memcpy(GPTR(SP), arguments, 12);
        nc_save(&in);
        memcpy(before, GPTR(MODEL), SIZE);
        if (cost) BEGIN(0);
        sub_00407D6A__lifted();
        if (cost) END(0);
        nc_save(&a);
        memcpy(want, GPTR(MODEL), SIZE); memcpy(GPTR(MODEL), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 12);
        if (cost) BEGIN(1);
        sub_00407D6A();
        if (cost) END(1);
        nc_save(&b);
        a.eax = b.eax = a.ecx = b.ecx = a.edx = b.edx = 0;
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (w != MEM32(MODEL + i)) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(MODEL + i), w); } }
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u with a new box, %u without vertices, %u mismatches\n", cases, done, none, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("model_box", HARNESS, NAMES, ["model_box.c"], ["600 vertices"], cases=8000, cost_cases=40,
        plain=["sub_004012F8", "sub_00407D6F"])
