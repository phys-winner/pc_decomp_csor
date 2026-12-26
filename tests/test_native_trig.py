"""android/native/trig.c (_CIsin 0x60E3B0, _CIcos 0x60E280, Euler rotation 0x41E7F0) against the lifted bodies, aarch64 under qemu.

Compared bit by bit: st0 or the matrix, esp, the callee-saved registers and the x87 stack."""
from native_case import run

NAMES = ["sub_0060E3B0", "sub_0060E280", "sub_004016D1"]
HARNESS = r"""
#define TO 0x100000u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
void sub_006144F7(void) { g_eax = 0x77; g_esp += 4; }        /* the report of a domain error, only from the lifted path */
static double argument(int cost) {
    uint64_t b = (uint64_t)rnd() << 32 | rnd();
    double d;
    uint32_t kind = cost ? 9 : below(12);
    if (kind == 0) { memcpy(&d, &b, 8); return d; }                                                   /* any bits */
    if (kind == 1) { b = (b & 0x800FFFFFFFFFFFFFull) | (uint64_t)(0x3FF - 40 + below(60)) << 52; memcpy(&d, &b, 8); return d; }
    if (kind == 2) { static const double k[] = {0, -0.0, 1e-310, 65535.9, 86000.0, 90112.0, 1e300, 0x1p-252, 0x1p-253, INFINITY, NAN, 1}; return k[below(12)] * (below(2) ? 1 : -1); }
    if (kind == 3) return (double)(int)(below(4096) - 2048) * 0.09817477042468103 * (below(2) ? 1.0 : 0.5);   /* near a table step */
    if (kind == 4) return (double)(int)rnd() * 1e-5;
    return (double)(float)((double)(int)rnd() * (kind & 1 ? 2.9e-9 : 1.2e-8));                           /* angles as floats */
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x88633E4u) = 1;                                    /* the CRT found SSE2 */
    g_mxcsr = 0x1F80; g_fpu_cw = 0x027F;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t want[9], arguments[5] = {0xDEAD0000u, TO};
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        if (!cost) { MEM32(0x88633E4u) = below(50) != 0; g_mxcsr = below(50) ? 0x1F80 : below(2) ? 0x3F80 : 0x1F00; g_fpu_cw = below(50) ? 0x027F : 0x037F; }
        if (f < 2) fp_push(3.5);                               /* the rotation needs all 8 registers */
        if (f < 2) fp_push(argument(cost));
        else for (int i = 2; i < 5; ++i) { float v = (float)argument(cost); memcpy(&arguments[i], &v, 4); if (!cost && !(v == v && fabsf(v) < 1e6f)) arguments[i] = 0; }
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_0060E3B0__lifted, 0); RUN(1, sub_0060E280__lifted, 0); RUN(2, sub_004016D1__lifted, 0); }
        nc_save(&a);
        memcpy(want, GPTR(TO), 36);
        for (int i = 0; i < 9; ++i) MEM32(TO + 4 * i) = 0;
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        switch (f) { RUN(0, sub_0060E3B0, 1); RUN(1, sub_0060E280, 1); RUN(2, sub_004016D1, 1); }
        nc_save(&b);
        if (f < 2) a.eax = b.eax = 0;
        if (a.st[0] != a.st[0] && b.st[0] != b.st[0]) b.st[0] = a.st[0];
        why = nc_differs(&a, &b);
        if (f == 2 && memcmp(want, GPTR(TO), 36)) why = "matrix";
        if (why && ++bad < 9) printf("case %u of %d: %s, argument %.17g: %.17g, lifted %.17g\n", c, f, why, f < 2 ? in.st[0] : 0, b.st[0], a.st[0]);
    }
    printf("%u cases of 3, %u mismatches\n", cases, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("trig", HARNESS, NAMES, ["trig.c"], ["sine", "cosine", "Euler rotation"], cases=300000, cost_cases=2000,
        plain=["sub_006145C8", "sub_0060E408", "sub_0060E2D8", "sub_0061512E", "sub_00614F7E", "sub_0061456C", "sub_00614585"])
