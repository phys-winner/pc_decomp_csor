"""android/native/line_leaves.c (0x5E2500, 0x41AB30, 0x420A30) against the lifted bodies, aarch64 under an emulator."""
from native_case import run

NAMES = ["sub_00407EB9", "sub_0040BDA2", "sub_004068E8"]
HARNESS = r"""
#define AT 0x20000000u
#define ENDS 0x20001000u
#define LINE 0x6D6F50u
#define SP 0x90000u
enum { WORDS = 64, GLOBAL = 24 };
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }                    /* _CIsqrt */
void sub_0060E580(void) { memset(GPTR(MEM32(g_esp + 4)), (int)MEM32(g_esp + 8), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }     /* memset */
static float turn(void) { return (float)(int)(below(2001) - 1000u) * 0.001f; }
static float number(int odd) {
    static const float some[] = {0.0f, -0.0f, 1.0f, -1.0f, 256.0f, -512.0f, 262144.0f, 262143.98f, -262144.0f, 1e-30f};
    if (odd && below(6) == 0) return coordinate(9);
    return below(12) == 0 ? some[below(10)] : turn() * (below(4) ? 4000.0f : below(3) ? 300000.0f : 1e12f);
}
int main(int argc, char **argv) {
    static uint32_t before[WORDS + GLOBAL], after[WORDS + GLOBAL];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, beside = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x88633F4) = 1;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why;
        int odd = !cost && below(4) == 0;
        uint32_t from = ENDS, to = ENDS + 12, length, value = rnd();
        float way = 0;
        for (uint32_t i = 0; i < WORDS; ++i) before[i] = rnd();
        for (uint32_t i = 0; i < GLOBAL; ++i) before[WORDS + i] = rnd();
        for (int k = 0; k < 9; ++k) MEM32(ENDS + 4 * k) = bits_of(cost ? turn() * 4000.0f : number(odd));
        if (!cost) for (int k = 0; k < 3; ++k) if (below(12) == 0) MEM32(ENDS + 12 + 4 * k) = MEM32(ENDS + 4 * k);
        for (int k = 0; k < 3; ++k) { float d = float_of(MEM32(ENDS + 12 + 4 * k)) - float_of(MEM32(ENDS + 4 * k)); way += d * d; }
        way = sqrtf(way);
        length = bits_of(cost || below(6) ? way : number(odd));
        if (f == 2 && (cost || below(4))) {                                 /* a point beside the line */
            float along = cost ? 0.4f : turn() * 1.2f, off = below(5) ? turn() * 300.0f : 0;
            for (int k = 0; k < 3; ++k) {
                float p = float_of(MEM32(ENDS + 4 * k)), q = float_of(MEM32(ENDS + 12 + 4 * k));
                MEM32(ENDS + 24 + 4 * k) = bits_of(p + (q - p) * along + off * (float)k);
            }
        }
        if (!cost && f < 2 && below(15) == 0) {                             /* the line itself holds what it is made of */
            from = AT + 4 * below(24); to = below(2) ? from + 12 : AT + 4 * below(24);
            for (int k = 0; k < 3; ++k) { before[(from - AT) / 4 + k] = bits_of(number(odd)); before[(to - AT) / 4 + k] = bits_of(number(odd)); }
        }
        g_eax = rnd(); g_ecx = AT; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        for (int side = 0; side < 2; ++side) {
            for (uint32_t i = 0; i < WORDS; ++i) MEM32(AT + 4 * i) = before[i];
            for (uint32_t i = 0; i < GLOBAL; ++i) MEM32(LINE + 4 * i) = before[WORDS + i];
            nc_load(&in);
            MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = from;
            if (f == 0) { MEM32(SP + 8) = to; MEM32(SP + 12) = value; }
            if (f == 2) { MEM32(SP + 4) = ENDS + 24; MEM32(SP + 8) = ENDS; MEM32(SP + 12) = ENDS + 12; MEM32(SP + 16) = length; }
            if (side) {
                if (f == 0) { BEGIN(1); sub_00407EB9(); END(1); } else if (f == 1) { BEGIN(3); sub_0040BDA2(); END(3); } else { BEGIN(5); sub_004068E8(); END(5); }
                nc_save(&b);
                break;
            }
            if (f == 0) { BEGIN(0); sub_00407EB9__lifted(); END(0); } else if (f == 1) { BEGIN(2); sub_0040BDA2__lifted(); END(2); }
            else { BEGIN(4); sub_004068E8__lifted(); END(4); }
            nc_save(&a);
            for (uint32_t i = 0; i < WORDS; ++i) after[i] = MEM32(AT + 4 * i);
            for (uint32_t i = 0; i < GLOBAL; ++i) after[WORDS + i] = MEM32(LINE + 4 * i);
        }
        beside += f == 2 && a.st[0] >= 0;
        if (f) a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < WORDS + GLOBAL && !why; ++i) {
            uint32_t now = MEM32(i < WORDS ? AT + 4 * i : LINE + 4 * (i - WORDS));
            if (now != after[i] && !same_float(now, after[i])) { why = "memory"; if (bad < 3) printf("word %u: %x, now %x\n", i, after[i], now), printf("%g %g %g  %g %g %g\n", float_of(MEM32(from)), float_of(MEM32(from + 4)), float_of(MEM32(from + 8)), float_of(MEM32(to)), float_of(MEM32(to + 4)), float_of(MEM32(to + 8))); }
        }
        if (why && ++bad < 9) printf("case %u of %d: %s %g %g\n", c, f, why, a.st[0], b.st[0]);
    }
    printf("%u cases of 3, %u points beside the line, %u mismatches\n", cases, beside, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("line_leaves", HARNESS, NAMES, ["line_leaves.c"], ["a line through the map", "a line and its box", "a point beside a line"], cases=60000, cost_cases=1000,
        plain=["sub_0060E4A0", "sub_0040AF47", "sub_00404A11", "sub_00409728", "sub_0060EA70"])
