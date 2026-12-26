"""android/native/shadow_box.c (0x4BE670, 0x4BE0A0) against the lifted bodies, aarch64 under an emulator."""
from native_case import run

NAMES = ["sub_00402685", "sub_004060A5"]
HARNESS = r"""
#define LIGHTS 0x20000000u
#define BOX 0x20010000u
#define TO 0x20010100u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }                    /* _CIsqrt */
static float turn(void) { return (float)(int)(below(2001) - 1000u) * 0.001f; }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, inside = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x6BAF14) = LIGHTS; MEM32(0x877DFA8) = 5;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why;
        int odd = !cost && below(4) == 0;
        uint32_t light = LIGHTS + 0x108 * (MEM32(0x6BAFD4) = below(9)), before[24], after[24], own = !cost && !f && below(20) == 0;
        float size = below(3) ? 60.0f : 900.0f, middle[3];
        for (int i = 0; i < 0x108; i += 4) MEM32(light + i) = rnd();
        if (cost) MEM8(light + 0x8C) &= ~4;
        for (int k = 0; k < 3; ++k) {
            middle[k] = odd && !below(9) ? coordinate(9) : turn() * 3000.0f;
            float at = middle[k] + turn() * (cost ? 900.0f : below(3) ? 400.0f : 5.0f) + (cost && !k ? 1500.0f : 0), half = below(9) ? size * (0.05f + (float)below(100) * 0.01f) : 0;
            MEM32(light + 4 * k) = bits_of(odd && !below(9) ? coordinate(9) : below(40) ? at : middle[k]);
            MEM32(light + 0x30 + 4 * k) = bits_of(odd && !below(9) ? coordinate(9) : turn());
            MEM32(BOX + 4 * k) = bits_of(odd && !below(15) ? coordinate(9) : middle[k] - half); MEM32(BOX + 12 + 4 * k) = bits_of(odd && !below(15) ? coordinate(9) : middle[k] + half);
        }
        MEM32(light + 0x54) = bits_of(odd && !below(9) ? coordinate(9) : (float)below(3000));
        MEM32(0x87E1998 + 20) = bits_of(odd && !below(9) ? coordinate(9) : 1.0f + (float)below(5) * 0.5f);
        for (int i = 0; i < 24; ++i) before[i] = f ? bits_of((odd && !below(30) ? coordinate(9) : middle[i % 3] + turn() * size)) : rnd();
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        for (int side = 0; side < 2; ++side) {
            for (int i = 0; i < 24; ++i) MEM32(TO + 4 * i) = before[i];
            if (own) memcpy(GPTR(TO + 12), GPTR(BOX), 24);
            nc_load(&in);
            MEM32(SP) = 0xDEAD0000u;
            if (f) { for (int k = 0; k < 3; ++k) MEM32(SP + 4 + 4 * k) = bits_of(middle[k]); MEM32(SP + 16) = TO; }
            else { MEM32(SP + 4) = own ? TO + 12 : BOX; MEM32(SP + 8) = TO; }
            if (side) {
                if (f) { BEGIN(3); sub_004060A5(); END(3); } else { BEGIN(1); sub_00402685(); END(1); }
                nc_save(&b);
                break;
            }
            if (f) { BEGIN(2); sub_004060A5__lifted(); END(2); } else { BEGIN(0); sub_00402685__lifted(); END(0); }
            nc_save(&a);
            for (int i = 0; i < 24; ++i) after[i] = MEM32(TO + 4 * i);
        }
        if (!f) { int in_box = 1; for (int k = 0; k < 3; ++k) in_box &= float_of(MEM32(light + 4 * k)) >= float_of(MEM32(BOX + 4 * k)) && float_of(MEM32(light + 4 * k)) <= float_of(MEM32(BOX + 12 + 4 * k)); inside += in_box; }
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (int i = 0; i < 24 && !why; ++i) if (!same_float(MEM32(TO + 4 * i), after[i])) { why = "corners"; if (bad < 5) printf("%d: %x, now %x\n", i, after[i], MEM32(TO + 4 * i)); }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 2, %u with the light in the box, %u mismatches\n", cases, inside, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("shadow_box", HARNESS, NAMES, ["shadow_box.c"], ["a box and its shadow", "corners and their shadow"], cases=60000, cost_cases=1000,
        plain=["sub_00408FA3", "sub_0040A6EB", "sub_00405EF2", "sub_00401415", "sub_00402D60", "sub_0040121C", "sub_00409728"])
