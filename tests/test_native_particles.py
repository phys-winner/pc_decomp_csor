"""android/native/particles.c (0x51DD20, 0x51C9F0, 0x519240) against the lifted bodies, aarch64 under qemu.
The harness plays the resize of the list and the creation script, which changes the particle, the list and its own answer."""
from native_case import run

NAMES = ["sub_0051DD20", "sub_0051C9F0", "sub_00519240"]
HARNESS = r"""
#define WORLD 0x20000000u
#define KINDS WORLD
#define SOURCE (WORLD + 0x1000u)
#define ARRAY (WORLD + 0x2000u)
#define END_OF_WORLD (WORLD + 0x10000u)
#define LIST 0x1BC0E7Cu
#define VARIABLES 0x87E1998u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t record[64], recorded, salt;
void sub_0060E580(void) { memset(GPTR(MEM32(g_esp + 4)), (int)MEM32(g_esp + 8), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }    /* memset */
void sub_00403B84(void) { uint32_t list = g_ecx; record[recorded++] = MEM32(g_esp + 4); MEM32(list + 4) = MEM32(g_esp + 4); g_eax = g_ecx = g_edx = salt; g_esp += 12; }  /* resize */
void sub_0040A880(void) {
    uint32_t particle = MEM32(g_esp + 8);
    record[recorded++] = MEM32(g_esp + 4); record[recorded++] = particle; record[recorded++] = g_esp;
    MEM32(particle + 4 * (salt % 60)) ^= salt;
    if (salt % 7 == 0) MEM32(LIST + 8) += 1;
    g_eax = (salt & 0xFFFFFF00u) | (salt % 5 ? 1 + salt % 200 : 0); g_ecx = g_edx = salt; g_esp += 4;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, made = 0, resized = 0;
    enum { SIZE = END_OF_WORLD - WORLD };
    static uint8_t before[SIZE], want[SIZE];
    static uint32_t log_a[64];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[5] = {0xDEAD0000u}, list[3] = {ARRAY, 60 + below(20), below(60)}, list_a[3], values[8], values_a[8], n;
        if (c % 50 == 0 && f == 0) for (uint32_t i = 0; i < SIZE; i += 4) MEM32(WORLD + i) = below(3) ? rnd() : bits_of(coordinate(5));
        if (!cost && below(5) == 0) list[1] = list[2] = 1 + below(60);
        if (!cost && below(30) == 0) list[1] = list[2] = 0x2000;
        salt = rnd(); if (salt % 5 == 0 && cost) ++salt;
        memcpy(GPTR(LIST), list, 12);
        for (int i = 0; i < 8; ++i) MEM32(VARIABLES + 4 * i) = rnd();
        MEM32(0x1BC0E5C) = KINDS; MEM32(0x885E998) = rnd(); MEM32(0x877DE58) = 3; MEM32(0x877D21C) = 4;
        MEM32(VARIABLES + 12) = cost || below(12) ? below(2) << 31 : bits_of(coordinate(2));
        memcpy(values, GPTR(VARIABLES), 32);
        g_eax = rnd(); g_ecx = f == 1 ? LIST : ARRAY + 0x114 * below(60); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        if (f == 1 && list[2] == 0x2000) { list[1] = list[2] = 60; memcpy(GPTR(LIST), list, 12); }
        if (f) arguments[1] = SOURCE + 4 * below(200);
        else { arguments[1] = cost || below(12) ? 1 + below(30) : (uint32_t)-(int)below(3); for (int i = 2; i < 5; ++i) arguments[i] = bits_of(coordinate(20)); }
        memcpy(GPTR(SP), arguments, 20);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), SIZE);
        recorded = 0;
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_0051DD20__lifted, 0); RUN(1, sub_0051C9F0__lifted, 0); RUN(2, sub_00519240__lifted, 0); }
        nc_save(&a);
        n = recorded; memcpy(log_a, record, sizeof record); memcpy(list_a, GPTR(LIST), 12); memcpy(values_a, GPTR(VARIABLES), 32);
        made += f == 0 && a.eax != ~0u; resized += list_a[1] != list[1];
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE); memcpy(GPTR(LIST), list, 12); memcpy(GPTR(VARIABLES), values, 32);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 20);
        recorded = 0;
        switch (f) { RUN(0, sub_0051DD20, 1); RUN(1, sub_0051C9F0, 1); RUN(2, sub_00519240, 1); }
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (!why && (n != recorded || memcmp(log_a, record, 4 * n))) why = "calls";
        if (!why && memcmp(list_a, GPTR(LIST), 12)) why = "list";
        if (!why && memcmp(values_a, GPTR(VARIABLES), 32)) why = "variable";
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 3, %u new particles, %u resized lists, %u mismatches\n", cases, made, resized, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("particles", HARNESS, NAMES, ["particles.c"], ["new particle", "append", "copy"], cases=30000, cost_cases=1000,
        plain=["sub_004074F0", "sub_0040B2F3"])
