"""android/native/face_normals.c (0x5ED520), the short path of cisqrt.c (_CIsqrt 0x60E030) and the one of copy_mmx.c (0x452360)
against the lifted bodies, aarch64 under qemu. Not compared: what no caller reads, eax after _CIsqrt (and ecx, edx, flags anywhere)."""
from native_case import run

NAMES = ["sub_005ED520", "sub_0060E030", "sub_00403751"]
HARNESS = r"""
#include <math.h>
#define WORLD 0x20000000u
#define MESH WORLD
#define FACES (WORLD + 0x400u)
#define CORNERS (WORLD + 0x1400u)
#define NORMALS (WORLD + 0x2400u)
#define END_OF_WORLD (WORLD + 0x3000u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
void sub_004049E9(void) {} void sub_00403ED6(void) {} void sub_004065FA(void) {} void sub_004078B5(void) {}    /* for the other function of hot_x87.c */
void sub_004013C5__lifted(void) {} void cryo_light_faces(void) {}
void (*recomp_yield_hook)(void);
void sub_006144F7(void) { g_eax = 0x77; g_esp += 4; }        /* the report of a domain error, only from the lifted path */
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, faces = 0, odd = 0;
    enum { SIZE = END_OF_WORLD - WORLD };
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[4] = {0xDEAD0000u};
        if (f == 0) {
            unsigned special = cost ? 0 : below(3) ? 0 : 60;
            for (uint32_t i = 0; i < SIZE; i += 4) MEM32(WORLD + i) = i < 0x1400 ? rnd() : bits_of(coordinate(special));
            for (int i = 0; i < 128; ++i) for (int k = 0; k < 3; ++k) MEM16(FACES + 32 * i + 2 * k) = (uint16_t)below(cost ? 256 : 1 + below(256));
            MEM32(MESH + 0xE4) = cost ? 100 : below(70); MEM32(MESH + 0x274) = FACES; MEM32(MESH + 0x2A4) = CORNERS;
            faces += MEM32(MESH + 0xE4);
            arguments[1] = MESH; arguments[2] = NORMALS;
        } else if (f == 2) {
            uint32_t bytes = cost ? 256 : 64 + below(1000);
            arguments[1] = CORNERS + 4 * below(64); arguments[2] = NORMALS + 4 * below(64); arguments[3] = bytes;
            if (!cost && below(3) == 0) arguments[2] = arguments[1] + 8 * below(200) - 800;
        }
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = f == 1 ? 1 + below(3) : 0;
        g_fpu_cw = !cost && below(20) == 0 ? 0x137F : 0x027F;
        for (int i = 0; i < g_fp_top; ++i) g_st[i] = i + 0.5;
        if (f == 1) {
            double value = coordinate(cost ? 0 : 3);
            if (cost || below(3)) value = fabs(value);
            if (!cost && below(20) == 0) { uint64_t u = (uint64_t)rnd() << 32 | rnd(); memcpy(&value, &u, 8); }
            if (!cost && below(20) == 0) { uint64_t u = below(4) ? 0x7FF0000000000000ull : 0x7FEFFFFFFFFFFFFFull; memcpy(&value, &u, 8); }
            g_st[0] = value;
            odd += !(value >= 0.0 && value < INFINITY);
        }
        memcpy(GPTR(SP), arguments, 16);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), SIZE);
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_005ED520__lifted, 0); RUN(1, sub_0060E030__lifted, 0); RUN(2, sub_00403751__lifted, 0); }
        nc_save(&a);
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 16);
        switch (f) { RUN(0, sub_005ED520, 1); RUN(1, sub_0060E030, 1); RUN(2, sub_00403751, 1); }
        nc_save(&b);
        if (f == 1) a.eax = b.eax = 0;
        for (int i = 0; i < 8; ++i) if (a.st[i] != a.st[i] && b.st[i] != b.st[i]) a.st[i] = b.st[i] = 0;
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (f == 2 ? w != MEM32(WORLD + i) : !same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s (%x, lifted %x; %g, lifted %g)\n", c, f, why, b.eax, a.eax, b.st[0], a.st[0]);
    }
    printf("%u cases of 3, %u faces, %u odd roots, %u mismatches\n", cases, faces, odd, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("face_normals", HARNESS, NAMES, ["face_normals.c", "hot_x87.c", "cisqrt.c", "copy_mmx.c"], ["normals of 100 faces", "_CIsqrt", "copy of 256 bytes"], cases=30000, cost_cases=500,
        plain=["sub_0060E04D", "sub_00614555", "sub_0061456C", "sub_006145C8"])
