"""android/native/light_faces.c (0x4C8E20, 0x490560) against the lifted bodies, aarch64 under qemu.
Worlds are a mesh of faces with vertices and spheres around a light, half of them on whole numbers so that planes, radius and
sides are hit exactly. The harness plays the growth of the list and _CIsqrt."""
from native_case import run

NAMES = ["sub_004013C5", "sub_00403ED6"]
HARNESS = r"""
#include <math.h>
#define WORLD 0x20000000u
#define LIGHT WORLD
#define MESH (WORLD + 0x400u)
#define MODEL (WORLD + 0x500u)
#define LIST (WORLD + 0x700u)
#define SEEN (WORLD + 0x800u)
#define VOLUMES (WORLD + 0x900u)
#define NUMBERS (WORLD + 0xA00u)
#define ROOM (WORLD + 0xC00u)
#define FACES (WORLD + 0x1000u)
#define SPHERES (WORLD + 0x5000u)
#define VERTICES (WORLD + 0x6000u)
#define END_OF_WORLD (WORLD + 0x7000u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
void cryo_light_faces(void);
void sub_004013C5(void) { cryo_light_faces(); }
static uint32_t grown, roots;
void sub_0060E030(void) { ++roots; g_st[0] = sqrt(g_st[0]); g_esp += 4; }
void sub_00409C46(void) { ++grown; MEM32(g_ecx + 4) = MEM32(g_esp + 4); g_eax = g_ecx = g_edx = 7; g_esp += 12; }        /* the list grows in place */
static int plain;
static float number(unsigned odd) { return plain ? (float)(int)below(9) - 4.0f : coordinate(odd); }
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
static void planes(uint32_t va, int cost) {
    static const float axis[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (int i = 0; i < 6; ++i) {
        for (int k = 0; k < 3; ++k) put(va + 16 * i + 4 * k, below(3) || cost ? axis[i][k] : number(60));
        put(va + 16 * i + 12, plain ? -(float)below(8) : -coordinate(0) * coordinate(0) - 60.0f * (float)below(3));
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, faces = 0, some = 0, outside = 0;
    enum { SIZE = END_OF_WORLD - WORLD };
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(0xB90020) = SEEN;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[3] = {0xDEAD0000u, MESH, LIST};
        if (f == 0) {
            unsigned odd = cost ? 0 : below(3) ? 0 : 40;
            plain = !cost && below(2);
            for (uint32_t i = 0; i < SIZE; i += 4) MEM32(WORLD + i) = rnd();
            for (uint32_t i = 0; i < 24; i += 4) put(MESH + 0x50 + i, number(odd));
            for (int i = 0; i < 3; ++i) { put(MODEL + 0xEC + 4 * i, number(odd)); put(LIGHT + 0x314 + 4 * i, number(odd)); }
            put(LIGHT + 0x310, plain ? (float)below(10) : (float)below(300));
            for (int i = 0; i < 256; ++i) {
                uint32_t face = FACES + 52 * i;
                for (int k = 0; k < 4; ++k) { *(volatile uint16_t *)GPTR(face + 2 * k) = (uint16_t)below(256); put(SPHERES + 16 * i + 4 * k, k < 3 ? number(odd) : (float)below(4)); }
                for (int k = 0; k < 3; ++k) { put(VERTICES + 12 * i + 4 * k, number(odd)); put(face + 0x18 + 4 * k, plain ? (float)(int)below(3) - 1.0f : coordinate(odd) * 0.01f); }
                MEM32(face + 0x24) = (below(3) ? 0 : 1u << below(32)) | (below(3) ? 0 : 0x100u << below(3)) | (below(6) ? 0 : 0x1000) | 0x40;
            }
            for (int i = 0; i < 64; ++i) MEM16(NUMBERS + 2 * i) = (uint16_t)below(256);
            for (int i = 0; i < 8; ++i) MEM32(SEEN + 4 * i) = below(3) ? 0 : rnd() & rnd();
            planes(VOLUMES, cost); planes(VOLUMES + 0x60, cost);
            MEM32(MESH) = NUMBERS; MEM32(MESH + 8) = cost ? 40 : below(12) ? below(64) : (uint32_t)-1;
            MEM32(MESH + 0x44) = MODEL; MEM32(MESH + 0x48) = rnd() | 2;
            *(volatile uint8_t *)GPTR(MESH + 0x69) = below(3) != 0; *(volatile uint8_t *)GPTR(MESH + 0x6A) = below(3) != 0;
            MEM32(MODEL + 0x188) = VERTICES; MEM32(MODEL + 0x190) = FACES; MEM32(MODEL + 0x1E4) = SPHERES;
            MEM32(LIGHT + 0x2E8) = below(3) ? 0 : 1u << below(32); MEM32(LIGHT + 0x2EC) = below(3) ? 0 : below(2) ? 0x40 : 1u << below(32);
            MEM32(LIGHT + 0x34C) = below(2) ? 0 : VOLUMES; MEM32(LIGHT + 0x354) = below(2) ? 0 : VOLUMES + 0x60;
            MEM32(LIST) = ROOM; MEM32(LIST + 8) = below(40); MEM32(LIST + 4) = MEM32(LIST + 8) + (cost ? 64 : below(20)); if (!MEM32(LIST + 4)) MEM32(LIST + 4) = 1;
        }
        g_eax = rnd(); g_ecx = f ? VOLUMES : LIGHT; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        if (f) arguments[1] = MESH + 0x50;
        memcpy(GPTR(SP), arguments, 12);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), SIZE);
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_004013C5__lifted, 0); RUN(1, sub_00403ED6__lifted, 0); }
        nc_save(&a);
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 12);
        switch (f) { RUN(0, sub_004013C5, 1); RUN(1, sub_00403ED6, 1); }
        nc_save(&b);
        if (f) { a.eax &= 255; b.eax &= 255; outside += a.eax; }
        else { faces += a.eax; some += a.eax != 0; }
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (w != MEM32(WORLD + i)) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s (%x, lifted %x)\n", c, f, why, b.eax, a.eax);
    }
    printf("%u worlds, %u with lit faces (%u), %u boxes outside, %u growths, %u odd roots, %u mismatches\n", cases, some, faces, outside, grown, roots, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("light_faces", HARNESS, NAMES, ["light_faces.c"], ["faces of a mesh for a light", "box outside of six planes"], cases=30000, cost_cases=1000,
        plain=["sub_004065FA", "sub_004094DA", "sub_004049E9", "sub_004078B5", "sub_00408FA3", "sub_00408E2C"])
