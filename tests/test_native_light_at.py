"""android/native/light_at.c (0x4F8FA0) and water_copy.c (0x5D3E10) against the lifted bodies, with the lifted 0x4961C0, on aarch64.
Compared: every byte of the lights, the entries, the volumes and both ends of the copy, eax, esp, the callee-saved registers and the x87 stack.
ecx and edx are not compared: no caller reads them."""
from native_case import run

NAMES = ["sub_00402F7C", "sub_005D3E10"]
HARNESS = r"""
#include <math.h>
#define WORLD 0x20000000u
#define LIGHTS (WORLD + 0x100u)
#define ENTRIES (WORLD + 0x1200u)
#define AT (WORLD + 0x1F00u)
#define OUT (WORLD + 0x1F20u)
#define SIZE 0x8000u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, lit = 0, volumes = 0;
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why;
        const int odd = cost ? 0 : below(3) ? 0 : 60;
        uint32_t arguments[4] = {0xDEAD0000u};
        if (f == 0) {
            const uint32_t n = cost ? 12 : below(14);
            for (uint32_t i = 0; i < 0x2000; i += 4) put(WORLD + i, coordinate(odd));
            MEM32(WORLD + 0xC) = LIGHTS; MEM32(WORLD + 0x1C) = ENTRIES; MEM32(WORLD + 0x24) = below(30) ? n : 0x80000001u;
            for (uint32_t i = 0; i < n; ++i) MEM32(ENTRIES + 28 * i) = below(16);
            for (uint32_t i = 0; i < 16; ++i) {
                const uint32_t light = LIGHTS + 0x108 * i;
                float d = 0;
                for (int k = 0; k < 3; ++k) { const float e = MEMF(AT + 4 * k) - MEMF(light + 4 * k); d += e * e; }
                if (cost ? i % 4 == 0 : below(4)) put(light + 0x54, sqrtf(d) * (float)(4 + below(30)) * 0.125f);        /* near, at the edge, out */
                for (int k = 0; k < 3; ++k) put(light + 0x24 + 4 * k, below(9) ? (float)below(300) : coordinate(odd));
                put(light + 0x5C, (float)below(40) * 0.05f);
                MEM32(light + 0x8C) = (rnd() & ~0x41u) | (below(6) ? 0 : 0x40) | (below(3) ? 0 : 1);
                if (below(2)) for (int k = 0; k < 6; ++k) put(light + 0xA4 + 16 * k + 12, below(2) ? 4000.0f : -4000.0f);         /* wide or closed volumes */
                volumes += MEM32(light + 0x8C) & 1;
            }
            MEM32(0x877DF2C) = below(5); MEM32(0x877DF30) = 5 + below(5);
            for (int i = 0; i < 10; ++i) put(0x87E1998 + 4 * i, below(3) ? 1.0f : (float)below(100) * 0.03f);
            arguments[1] = OUT; arguments[2] = AT; arguments[3] = bits_of(below(2) ? 0.0f : coordinate(odd));
        } else {
            for (uint32_t i = 0; i < 0x7000; i += 4) MEM32(WORLD + i) = below(2) ? rnd() : below(3) ? bits_of(coordinate(60)) : 0x7F800000u + below(0x800000);
            arguments[1] = cost || below(4) ? WORLD + 0x3000 : WORLD + 4 * below(0xA00);        /* some over the other end */
        }
        g_eax = rnd(); g_ecx = WORLD; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 16);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), SIZE);
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_00402F7C__lifted, 0); RUN(1, sub_005D3E10__lifted, 0); }
        nc_save(&a);
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 16);
        switch (f) { RUN(0, sub_00402F7C, 1); RUN(1, sub_005D3E10, 1); }
        nc_save(&b);
        a.ecx = b.ecx = a.edx = b.edx = 0;
        lit += f == 0 && (MEM32(OUT) || MEM32(OUT + 4));
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (f ? w != MEM32(WORLD + i) : !same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 2, %u with light, %u volumes, %u mismatches\n", cases, lit, volumes, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("light_at", HARNESS, NAMES, ["light_at.c", "water_copy.c"], ["12 lights", "a water state"], cases=12000, cost_cases=60, plain=["sub_0040619A"])
