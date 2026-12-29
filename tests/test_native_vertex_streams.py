"""android/native/vertex_streams.c (0x4B1FE0, 0x4B2120, 0x4B23B0) against the lifted bodies on AArch64.
The harness plays the guest calls: it records their arguments and stack, moves the staging array and the buffer, and answers with
random registers. The copy really copies."""
from native_case import run

NAMES = ["sub_00403AB2", "sub_00408625", "sub_00407AA4"]
HARNESS = r"""
#define WORLD 0x20000000u
#define MESH WORLD
#define ARRAYS (WORLD + 0x100u)
#define STAGING (WORLD + 0x5000u)
#define BUFFER (WORLD + 0x9000u)
#define END_OF_WORLD (WORLD + 0xD000u)
#define GLOBALS 0xB8E6C0u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t record[64], recorded, salt, staging;
static void note(uint32_t what, uint32_t arguments, uint32_t pop) {
    record[recorded++] = what; record[recorded++] = g_ecx; record[recorded++] = g_esp;
    for (uint32_t i = 1; i <= arguments; ++i) record[recorded++] = MEM32(g_esp + 4 * i);
    g_esp += 4 + pop;
}
static void answer(void) { g_eax = salt ^ recorded; g_edx = salt * 3; }
void sub_0040B852(void) { uint32_t b = g_ecx; note(1, 2, 8); MEM32(b + 0x44) = salt ^ 1; MEM32(b + 0x48) = salt ^ 2; MEM32(MEM32(b + 4) + 0x14) = BUFFER + (salt & 0x7C); answer(); g_ecx = salt; }
static void reserve(uint32_t which) { uint32_t s = g_ecx; note(which, 1, 4); staging = STAGING + (salt >> 8 & 0xFC); MEM32(s) = staging; answer(); g_ecx = salt; }
void sub_00407694(void) { reserve(2); }
void sub_00409250(void) { reserve(6); }
void sub_004091EC(void) { reserve(7); }
void sub_004047D7(void) { g_ecx = 0; note(3, 3, 0); answer(); }
void sub_00402BD5(void) { note(4, 1, 4); answer(); }
static void copy(void) { uint32_t sp = g_esp; g_ecx = 0; note(5, 3, 0); memcpy(GPTR(MEM32(sp + 4)), GPTR(MEM32(sp + 8)), MEM32(sp + 12)); answer(); g_ecx = salt; }
static recomp_func_t resolve(uint32_t va) { return va == 0x4045FCu ? copy : NULL; }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, vertices = 0;
    enum { SIZE = END_OF_WORLD - WORLD, MORE = 0x740 };
    static uint8_t before[SIZE + MORE], want[SIZE + MORE];
    static uint32_t log_a[64];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    MEM32(0x6B5284) = 0x4045FC;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    if (atoi(argv[3]) == 2) setenv("CRYO_NATIVE", "004013C5,00407AA4", 1);
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[2] = {0xDEAD0000u, MESH}, count = cost ? 100 : below(20) ? below(200) : (uint32_t)-(int)below(3), n;
        if (f == 0 && c % 20 == 0) { for (uint32_t i = 0; i < SIZE; i += 4) MEM32(WORLD + i) = rnd(); for (uint32_t i = 0; i < MORE; i += 4) MEM32(GLOBALS + i) = rnd(); }
        MEM32(MESH) = rnd(); MEM32(MESH + 8) = cost || below(10) ? 1 + below(500) : 0; MEM32(MESH + 0x28) = count;
        MEM32(MESH + 0x20) = ARRAYS + 4 * below(64); MEM32(MESH + 0x40) = ARRAYS + 0xC00 + 4 * below(64); MEM32(MESH + 0x10) = ARRAYS + 0x1800 + 4 * below(64); MEM32(MESH + 0x70) = ARRAYS + 0x2000 + 4 * below(64);
        MEM32(MESH + 0x80) = ARRAYS + 0x2800 + 4 * below(64);
        MEM32(MESH + 0x50) = ARRAYS + 0x3000 + 4 * below(64);
        MEM32(MESH + 0x60) = ARRAYS + 0x3C00 + 4 * below(64);
        MEM32(0xB8EBCC) = MEM32(0xB8ECBC) = MEM32(0xB8EB54) = MESH + 0xC0;
        if (f == 2 && c % 32 == 0) {
            MEM32(MEM32(MESH + 0x10)) = 0x7F800011; /* raw colour */
            MEM32(MEM32(MESH + 0x20)) = 0x7F800011; /* signalling NaN */
            MEM32(MEM32(MESH + 0x50) + 8) = 0x80000000;
            MEM32(MEM32(MESH + 0x80) + 4) = 0xFF800000;
        }
        if ((int32_t)count > 0) vertices += count;
        salt = rnd();
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 8);
        nc_save(&in);
        if ((int32_t)count < 0) MEM32(0x6B5284) = 0x4045FC;
        memcpy(before, GPTR(WORLD), SIZE); memcpy(before + SIZE, GPTR(GLOBALS), MORE);
        recorded = 0;
        if ((int32_t)count < 0) { MEM32(MESH + 8) = 0; memcpy(before, GPTR(WORLD), SIZE); }        /* a negative size would copy everything */
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_00403AB2__lifted, 0); RUN(1, sub_00408625__lifted, 0); RUN(2, sub_00407AA4__lifted, 0); }
        nc_save(&a);
        n = recorded; memcpy(log_a, record, sizeof record);
        memcpy(want, GPTR(WORLD), SIZE); memcpy(want + SIZE, GPTR(GLOBALS), MORE);
        memcpy(GPTR(WORLD), before, SIZE); memcpy(GPTR(GLOBALS), before + SIZE, MORE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 8);
        recorded = 0;
        switch (f) { RUN(0, sub_00403AB2, 1); RUN(1, sub_00408625, 1); RUN(2, sub_00407AA4, 1); }
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (!why && (n != recorded || memcmp(log_a, record, 4 * n))) { why = "calls"; for (uint32_t i = 0; i < n; ++i) if (record[i] != log_a[i]) { printf("record %u: %x, lifted %x\n", i, record[i], log_a[i]); break; } }
        if (!why && memcmp(want, GPTR(WORLD), SIZE)) {
            for (uint32_t i = 0; i < SIZE && !why; i += 4) {
                uint32_t w; memcpy(&w, want + i, 4);
                if (f == 2 ? w != MEM32(WORLD + i) : !same_float(w, MEM32(WORLD + i))) {
                    why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w);
                }
            }
        }
        if (!why && memcmp(want + SIZE, GPTR(GLOBALS), MORE)) why = "globals";
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u meshes of 3, %u vertices, %u mismatches\n", cases, vertices, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("vertex_streams", HARNESS, NAMES, ["vertex_streams.c"], ["100 vertices of 24 bytes", "100 vertices of 36 bytes", "100 vertices of 68 bytes"], cases=20000, cost_cases=500)
