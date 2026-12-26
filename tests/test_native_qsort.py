"""android/native/qsort.c (CRT qsort 0x611970 with inlined comparators) against the lifted body and comparators, aarch64 under qemu.

Compared: the sorted array, esp, the callee-saved registers and the x87 stack. Keys repeat often, since the sort is not stable."""
from native_case import run

THUNKS = {0x4035A8: 0x4D1690, 0x4051EB: 0x4D16A0, 0x4012E4: 0x4D16B0, 0x40990D: 0x529150, 0x407A68: 0x5718D0, 0x401181: 0x4CF9C0,
          0x4047FA: 0x530C90, 0x40A286: 0x4A7970, 0x408639: 0x5E00E0}
HARNESS = r"""
#define DATA 0x100000u
#define SP 0x90000u
#define MOST 0x100000u
void sub_00611970(void);
void sub_00611970__lifted(void);
""" + "".join(f"void sub_{t:08X}(void);\n" for t in THUNKS) + r"""
static const struct { uint32_t comparator, width, key; void (*body)(void); } sorts[] = {
    {0x4035A8, 0x1F8C, 0, sub_004035A8}, {0x4051EB, 0x104, 0, sub_004051EB}, {0x4012E4, 4, 0, sub_004012E4}, {0x40990D, 0x648, 0, sub_0040990D},
    {0x407A68, 0xAC, 0, sub_00407A68}, {0x401181, 0x484, 0xA0, sub_00401181}, {0x4047FA, 0xD0, 0xC8, sub_004047FA}, {0x40A286, 2, 0, sub_0040A286},
    {0x408639, 8, 4, sub_00408639}};
void sub_00529150(void);
void sub_00530C90(void);
void sub_005718D0(void);
void sub_005E00E0(void);
static recomp_func_t resolve(uint32_t va) {
    if (va == 0x529150) return sub_00529150;
    if (va == 0x530C90) return sub_00530C90;
    if (va == 0x5718D0) return sub_005718D0;
    if (va == 0x5E00E0) return sub_005E00E0;
    for (unsigned i = 0; i < 9; ++i) if (sorts[i].comparator == va) return sorts[i].body;
    fprintf(stderr, "no body for %x\n", va); abort();
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    static uint8_t before[MOST], want[MOST];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int k = 0; k < 9; ++k) {
        nc_regs in, a, b;
        const char *why;
        uint32_t width = sorts[k].width, count = cost ? 40 : below(4) ? below(30) : below(300), range = 1u << below(17), bytes, order = below(5), arguments[5];
        if (cost) range = 1u << 16, order = 3, count = k == 7 ? 400 : 40;
        if (count > MOST / width) count = MOST / width;
        if (!cost && count > 0x10000u / width && below(8)) count = 0x10000u / width;
        bytes = count * width;
        for (uint32_t i = 0; i < bytes / 4; ++i) MEM32(DATA + i * 4) = rnd();
        if (width == 2 && count & 1) *(uint16_t *)GPTR(DATA + bytes - 2) = (uint16_t)rnd();
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t at = DATA + i * width + sorts[k].key, key = order == 0 ? i : order == 1 ? count - i : order == 4 ? (i * 0x9E37u + c) & 0xFFFFu : below(range);
            if (width == 2) *(uint16_t *)GPTR(at) = (uint16_t)key;
            else if (width == 8) *(float *)GPTR(at) = (float)key * (below(2) ? 1.0f : 0.37f);
            else MEM32(at) = below(200) ? key : rnd();
        }
        if (cost && k == 7) for (uint32_t i = 0; i < count; ++i) *(uint16_t *)GPTR(DATA + 2 * i) = (uint16_t)((i * 1237u + c) % 4001u);       /* faces of a mesh */
        if (width == 8 && below(50) == 0 && count) MEM32(DATA + 4) = below(2) ? 0x7F800000u : 0x5F000000u;
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        arguments[0] = 0xDEAD0000u; arguments[1] = DATA; arguments[2] = count; arguments[3] = width; arguments[4] = sorts[k].comparator;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        memcpy(before, GPTR(DATA), bytes);
#define RUN(n, which) case n: if (cost) BEGIN(2 * n + which); (which ? sub_00611970 : sub_00611970__lifted)(); if (cost) END(2 * n + which); break
#define ALL(which) switch (k == 8 ? 3 : k == 6 ? 2 : k == 3 ? 1 : k == 2 ? 0 : k == 7 ? 5 : 4) { RUN(0, which); RUN(1, which); RUN(2, which); RUN(3, which); RUN(4, which); RUN(5, which); }
        ALL(0)
        nc_save(&a);
        memcpy(want, GPTR(DATA), bytes);
        memcpy(GPTR(DATA), before, bytes);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        ALL(1)
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (memcmp(want, GPTR(DATA), bytes)) why = "array";
        if (why && ++bad < 6) printf("case %u, comparator %x, %u elements: %s\n", c, sorts[k].comparator, count, why);
    }
    printf("%u cases of 9 comparators, %u mismatches\n", cases, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("qsort", HARNESS, ["sub_00611970"], ["qsort.c"], ["40 ints", "40 records of 1608", "40 records of 208", "40 distances", "others", "400 numbers of faces"], cases=5000,
        cost_cases=50, plain=["sub_006118E0", "sub_006118B0", "sub_00529150", "sub_00530C90", "sub_005718D0", "sub_005E00E0"] + [f"sub_{t:08X}" for t in THUNKS])
