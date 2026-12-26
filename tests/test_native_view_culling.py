"""android/native/view_culling.c (0x4FBA70, 0x4F81B0) against the lifted bodies with all their callees, aarch64 under qemu.
Half of the worlds are on whole numbers, so that boxes touch planes and spheres exactly. eax is not compared: no caller reads it."""
from native_case import run

NAMES = ["sub_00403D14", "sub_004061B3"]
HARNESS = r"""
#include <math.h>
#define WORLD 0x20000000u
#define LIST WORLD
#define ENTRIES (WORLD + 0x100u)
#define MATERIALS (WORLD + 0x1000u)
#define PARTS (WORLD + 0x2000u)
#define OBJECTS (WORLD + 0x3000u)
#define BONES (WORLD + 0x5000u)
#define LIGHTS (WORLD + 0x8000u)
#define END_OF_WORLD (WORLD + 0x9000u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; } /* _CIsqrt */
static int plain;
static float number(unsigned odd) { return plain ? (float)(int)below(9) - 4.0f : coordinate(odd); }
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
static void box(uint32_t va, unsigned odd) { for (int i = 0; i < 3; ++i) { float v = number(odd); put(va + 4 * i, v); put(va + 12 + 4 * i, below(40) ? v + (plain ? (float)below(4) : (float)below(300) * 0.1f) : number(odd)); } }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, culled = 0, dark = 0, all = 0;
    enum { SIZE = END_OF_WORLD - WORLD, COUNT = 20 };
    static uint8_t before[SIZE], want[SIZE];
    static const float axis[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(0x877E148) = MATERIALS; MEM32(0x76218B0) = PARTS; MEM32(0x76218C0) = OBJECTS; MEM32(0x6BAF14) = LIGHTS;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[2] = {0xDEAD0000u, f ? OBJECTS : LIST}, counts[2], counts_a[2];
        if (f == 0) {
            unsigned odd = cost ? 0 : below(3) ? 0 : 60;
            plain = !cost && below(2);
            for (uint32_t i = 0; i < SIZE; i += 4) MEM32(WORLD + i) = rnd();
            for (uint32_t i = 0x5000; i < 0x8000; i += 4) put(WORLD + i, number(odd));
            MEM32(LIST) = ENTRIES; MEM32(LIST + 8) = cost ? COUNT : below(30) ? below(COUNT + 1) : (uint32_t)-1;
            for (int i = 0; i < COUNT; ++i) {
                uint32_t e = ENTRIES + 108 * i;
                box(e + 16, odd); MEM32(e + 68) = below(3); MEM32(e + 76) = cost ? i == 0 : below(4) ? 0 : below(8); MEM32(e + 80) = below(6) || cost ? 0 : below(8);
                MEM32(BONES + 616 * i + 112) = below(12); box(BONES + 616 * i + 156, odd); box(BONES + 616 * i + 544, odd);
                if (below(2)) for (int k = 0; k < 9; ++k) put(BONES + 616 * i + 396 + 4 * k, k % 4 == 0 ? 1.0f : 0.0f);
            }
            for (int i = 0; i < 3; ++i) MEM32(MATERIALS + 716 * i + 664) &= below(3) ? ~16u : ~0u;
            for (int i = 0; i < 12; ++i) { MEM32(PARTS + 200 * i + 64) = below(4); MEM32(PARTS + 200 * i + 68) = below(COUNT); if (cost) MEM32(PARTS + 200 * i + 76) = i ? 0x80000 : 0; }
            for (int i = 0; i < 4; ++i) { for (int k = 0; k < 3; ++k) put(OBJECTS + 1380 * i + 236 + 4 * k, number(odd)); MEM32(OBJECTS + 1380 * i + 568) = BONES; MEM32(OBJECTS + 1380 * i + 576) = cost ? COUNT : below(COUNT + 1); }
            MEM32(0x6BAFD4) = below(3);
            for (int i = 0; i < 3; ++i) { for (int k = 0; k < 3; ++k) put(LIGHTS + 264 * i + 4 * k, number(odd)); put(LIGHTS + 264 * i + 84, plain ? (float)below(9) : (float)below(300)); if (cost || below(5)) MEM32(LIGHTS + 264 * i + 140) &= ~4u; }
            for (int i = 0; i < 6; ++i) { for (int k = 0; k < 3; ++k) put(0x6D69EC + 16 * i + 4 * k, below(3) || cost ? axis[i][k] : number(60)); put(0x6D69EC + 16 * i + 12, plain ? -(float)below(8) : -fabsf(coordinate(0)) - 60.0f * (float)below(3)); }
            for (int k = 0; k < 3; ++k) put(0x6D69E0 + 4 * k, number(odd));
        }
        MEM32(0x877C6F0) = rnd(); MEM32(0x877C6EC) = rnd();
        counts[0] = MEM32(0x877C6F0); counts[1] = MEM32(0x877C6EC);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 8);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), SIZE);
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_00403D14__lifted, 0); RUN(1, sub_004061B3__lifted, 0); }
        nc_save(&a);
        counts_a[0] = MEM32(0x877C6F0); counts_a[1] = MEM32(0x877C6EC);
        MEM32(0x877C6F0) = counts[0]; MEM32(0x877C6EC) = counts[1];
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 8);
        switch (f) { RUN(0, sub_00403D14, 1); RUN(1, sub_004061B3, 1); }
        nc_save(&b);
        a.eax = b.eax = 0;
        if (f == 0) { culled += counts_a[1] - counts[1]; all += counts_a[0] - counts[0]; }
        else for (int i = 1; i < COUNT; ++i) { uint32_t u, v; memcpy(&u, before + (BONES - WORLD) + 616 * i + 64, 4); memcpy(&v, want + (BONES - WORLD) + 616 * i + 64, 4); dark += (v & ~u & 0x20000) != 0; }
        why = nc_differs(&a, &b);
        if (!why && (counts_a[0] != MEM32(0x877C6F0) || counts_a[1] != MEM32(0x877C6EC))) why = "counters";
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u worlds, %u entries, %u culled, %u bones newly dark, %u mismatches\n", cases, all, culled, dark, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("view_culling", HARNESS, NAMES, ["view_culling.c"], ["20 draw entries", "19 bones against a light"], cases=40000, cost_cases=500,
        plain=["sub_0040AF47", "sub_00409C55", "sub_00409750", "sub_004023E2", "sub_00407270", "sub_004037AB", "sub_004058DF", "sub_00408FA3", "sub_00408E2C", "sub_00404142", "sub_004077DE", "sub_00407EF0"])
