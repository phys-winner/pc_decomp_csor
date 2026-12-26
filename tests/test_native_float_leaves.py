"""android/native/float_leaves.c (seven straight float bodies) against the lifted bodies, aarch64 under qemu.

Compared: the output, eax (al for the boolean 0x40AE16), esp, the callee-saved registers and the x87 stack."""
from native_case import run

NAMES = ["sub_004076B2", "sub_00408FA3", "sub_0040AF47", "sub_00407270", "sub_00403224", "sub_0040AE16", "sub_00401B2C"]
LABELS = ["4x4 product", "box corners", "normalise", "nearest corner", "segment against quad", "segment against box", "matrix to quaternion"]

HARNESS = r"""
#define A 0x100000u
#define B 0x100100u
#define C 0x100200u
#define D 0x100300u
#define E 0x100400u
#define N 0x100500u
#define END_OF_DATA 0x100600u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static void (*const native[])(void) = {""" + ", ".join(NAMES) + r"""};
static void (*const lifted[])(void) = {""" + ", ".join(n + "__lifted" for n in NAMES) + r"""};
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; } /* _CIsqrt */
void sub_00407653(void) { g_esp += 20; }                         /* constructor of an array of empty objects */
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static float get(uint32_t at) { return float_of(MEM32(at)); }
static void vectors(uint32_t at, int n, unsigned odd) { for (int i = 0; i < n; ++i) put(at + 4 * i, coordinate(odd)); }
static void box(uint32_t at, unsigned odd) {
    vectors(at, 6, odd);
    if (below(8)) for (int i = 0; i < 3; ++i) if (get(at + 4 * i) > get(at + 12 + 4 * i)) { uint32_t t = MEM32(at + 4 * i); MEM32(at + 4 * i) = MEM32(at + 12 + 4 * i); MEM32(at + 12 + 4 * i) = t; }
}
static void rotation(uint32_t at) {
    double q[4], s = 0, m[9];
    for (int i = 0; i < 4; ++i) { q[i] = coordinate(0); s += q[i] * q[i]; }
    s = s > 0 ? 1 / sqrt(s) : 0;
    for (int i = 0; i < 4; ++i) q[i] *= s;
    double x = q[0], y = q[1], z = q[2], w = q[3];
    double r[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
                   2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)};
    memcpy(m, r, sizeof m);
    for (int i = 0; i < 9; ++i) put(at + 4 * i, (float)m[i]);
}
static uint32_t arguments[6];
static void prepare(int f, unsigned odd) {
    for (uint32_t a = A; a < END_OF_DATA; a += 4) MEM32(a) = rnd();
    g_ecx = A;
    memset(arguments, 0, sizeof arguments);
    switch (f) {
    case 0:                          /* the result may be one of the factors */
        vectors(B, 16, odd); vectors(C, 16, odd);
        arguments[1] = B; arguments[2] = C;
        if (below(4) == 0) g_ecx = below(2) ? B : C;
        break;
    case 1: vectors(A, 6, odd); arguments[1] = B; break;
    case 2: vectors(A, 3, odd); if (below(20) == 0) MEM32(A) = MEM32(A + 4) = MEM32(A + 8) = 0; arguments[1] = below(2) ? A : B; break;
    case 3: box(A, odd); vectors(B, 3, odd); arguments[1] = B; break;
    case 4: {
        vectors(A, 6, odd);
        int axis = (int)below(3), u = axis == 0 ? 1 : 0, v = axis == 2 ? 1 : 2;
        float depth = coordinate(0), size = 5.0f + (float)below(120), at_u = coordinate(0), at_v = coordinate(0);
        for (int i = 0; i < 4; ++i) {
            uint32_t p = i == 0 ? B : i == 1 ? C : i == 2 ? D : E;
            put(p + 4 * axis, depth + (below(4) ? 0 : coordinate(0) * 0.01f));
            put(p + 4 * u, at_u + (i == 1 || i == 2 ? size : -size));
            put(p + 4 * v, at_v + (i >= 2 ? size : -size));
        }
        for (int i = 0; i < 3; ++i) put(N + 4 * i, i == axis ? (below(2) ? 1.0f : -1.0f) : below(3) ? 0.0f : coordinate(odd) * 0.01f);
        if (below(3) == 0) vectors(N, 3, odd);
        if (below(6) == 0) vectors(B, 16 * 4, odd);
        arguments[1] = B; arguments[2] = C; arguments[3] = D; arguments[4] = E; arguments[5] = N;
        break; }
    case 5:
        vectors(A, 7, odd); box(B, odd); rotation(B + 24); vectors(B + 60, 3, odd);
        if (below(2)) for (int i = 0; i < 6; ++i) put(A + 4 + 4 * i, get(B + 60 + 4 * (i % 3)) + coordinate(0));
        arguments[1] = B;
        break;
    default:
        rotation(A);
        if (below(3) == 0) vectors(A, 9, odd);
        if (below(9) == 0) for (int i = 0; i < 9; ++i) put(A + 4 * i, i % 4 ? 0.0f : below(2) ? 1.0f : -1.0f);
        arguments[1] = A; arguments[2] = B;
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, positive[7] = {0}, bad_of[7] = {0};
    static uint32_t before[(END_OF_DATA - A) / 4], want[(END_OF_DATA - A) / 4];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 7; ++f) {
        nc_regs in, a, b;
        const char *why;
        g_eax = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_edx = rnd();
        prepare(f, cost || c % 3 ? 0 : 12);
        g_esp = SP; g_fp_top = 0;
        if (below(2)) fp_push(1.25);
        MEM32(SP) = 0xDEAD0000u;
        for (int i = 1; i < 6; ++i) MEM32(SP + 4 * i) = arguments[i];
        nc_save(&in);
        memcpy(before, GPTR(A), sizeof before);
#define RUN(k, which) case k: if (cost) BEGIN(2 * k + which); (which ? native : lifted)[k](); if (cost) END(2 * k + which); break
        switch (f) { RUN(0, 0); RUN(1, 0); RUN(2, 0); RUN(3, 0); RUN(4, 0); RUN(5, 0); RUN(6, 0); }
        nc_save(&a);
        memcpy(want, GPTR(A), sizeof want);
        memcpy(GPTR(A), before, sizeof before);
        nc_load(&in);
        for (int i = 1; i < 6; ++i) MEM32(SP + 4 * i) = arguments[i];
        switch (f) { RUN(0, 1); RUN(1, 1); RUN(2, 1); RUN(3, 1); RUN(4, 1); RUN(5, 1); RUN(6, 1); }
        nc_save(&b);
        if (f == 5) { a.eax &= 0xFF; b.eax &= 0xFF; }
        if (f == 4 || f == 5) positive[f] += a.eax != 0;
        if (f == 3 && a.st[0] != a.st[0] && b.st[0] != b.st[0]) b.st[0] = a.st[0];
        if (f == 3) a.eax = b.eax = 0;       /* a float function: eax is what is left of fnstsw */
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < sizeof want / 4 && !why; ++i) if (!same_float(want[i], MEM32(A + i * 4))) {
            why = "output";
            if (bad_of[f] < 3) printf("%x: %08x, lifted %08x\n", A + i * 4, MEM32(A + i * 4), want[i]);
        }
        if (why && (++bad, ++bad_of[f] < 4)) printf("case %u of %d: %s (eax %x, lifted %x, st %g, lifted %g)\n", c, f, why, b.eax, a.eax, b.st[0], a.st[0]);
    }
    printf("%u cases of each, quads hit %u, boxes hit %u, mismatches %u (%u %u %u %u %u %u %u)\n", cases, positive[4], positive[5], bad,
           bad_of[0], bad_of[1], bad_of[2], bad_of[3], bad_of[4], bad_of[5], bad_of[6]);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("float_leaves", HARNESS, NAMES, ["float_leaves.c"], LABELS, cases=200000, cost_cases=2000, plain=["sub_0040AC18"])
