"""android/native/view_matrices.c (0x472C70, 0x495250) against the lifted bodies with the lifted product 0x46B310, aarch64 under qemu.
Compared: every byte of 0xB85D00-0xB86200, the axes and places at 0x6D9000-0x6D90FF and 0x6DC9A4, esp, the callee-saved registers and
the x87 stack. eax is not compared: no caller reads it."""
from native_case import run

NAMES = ["sub_0040A330", "sub_00406168"]
HARNESS = r"""
#include <math.h>
#define WORLD 0x20000000u
#define PARTS WORLD
#define OBJECTS (WORLD + 0x1000u)
#define BONES (WORLD + 0x3000u)
#define END_OF_WORLD (WORLD + 0x5000u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
static const uint32_t areas[3][2] = {{0xB85D00, 0x500}, {0x6D9000, 0x100}, {0x6DC9A0, 0x20}};
static void keep(uint8_t *to) { for (int i = 0; i < 3; ++i) { memcpy(to, GPTR(areas[i][0]), areas[i][1]); to += areas[i][1]; } }
static void back(const uint8_t *from) { for (int i = 0; i < 3; ++i) { memcpy(GPTR(areas[i][0]), from, areas[i][1]); from += areas[i][1]; } }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, none = 0;
    enum { SIZE = END_OF_WORLD - WORLD, KEPT = 0x620 };
    static uint8_t before[KEPT], want[KEPT], got[KEPT];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(0x76218B0) = PARTS; MEM32(0x76218C0) = OBJECTS;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[2] = {0xDEAD0000u}, part = cost ? 1 + below(9) : below(4) ? below(10) : 0;
        unsigned odd = cost ? 0 : below(3) ? 0 : 60;
        for (uint32_t i = 0; i < SIZE; i += 4) if (c % 32 == 0 || below(16) == 0) put(WORLD + i, below(9) ? coordinate(odd) : below(2) ? 0.0f : -0.0f);
        for (int i = 0; i < 10; ++i) { MEM32(PARTS + 200 * i + 64) = below(4); MEM32(PARTS + 200 * i + 68) = below(12); }
        for (int i = 0; i < 4; ++i) MEM32(OBJECTS + 1380 * i + 568) = BONES;
        for (int i = 0; i < 3; ++i) for (uint32_t k = 0; k < areas[i][1]; k += 4) put(areas[i][0] + k, below(9) ? coordinate(odd) : below(2) ? 0.0f : -0.0f);
        MEM32(0x1F81010) = below(2) ? OBJECTS + 1380 * below(4) : 0;
        arguments[1] = f ? (below(9) ? OBJECTS + 4 * below(300) : below(2) ? 0x6D9068u : 0x6DC9A4u) : part;
        none += f == 0 && !part;
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 8);
        nc_save(&in);
        keep(before);
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_0040A330__lifted, 0); RUN(1, sub_00406168__lifted, 0); }
        nc_save(&a);
        keep(want); back(before);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 8);
        switch (f) { RUN(0, sub_0040A330, 1); RUN(1, sub_00406168, 1); }
        nc_save(&b);
        keep(got);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < KEPT && !why; i += 4) { uint32_t w, g; memcpy(&w, want + i, 4); memcpy(&g, got + i, 4); if (!same_float(w, g)) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, g, w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 2, %u without a part, %u mismatches\n", cases, none, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("view_matrices", HARNESS, NAMES, ["view_matrices.c"], ["part of the scene", "a place"], cases=40000, cost_cases=1000,
        plain=["sub_00401528", "sub_004076B2", "sub_0040B83E", "sub_0040B843"])
