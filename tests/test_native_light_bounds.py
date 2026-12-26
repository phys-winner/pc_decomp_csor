"""android/native/light_bounds.c (0x4FAB50) against the lifted body with its callees, aarch64 under an emulator: lights in front of the eye,
around it, behind it, beside the screen, and values without a number. Of eax only al is compared, no caller reads more.
The comparison is with CRYO_LIGHT_RECT=0. A second harness takes the rectangle of the port: it holds the original one and every point of the ball that is in view."""
from native_case import run

NAMES = ["sub_0040484A"]
HARNESS = r"""
#define SCENE 0x20000000u
#define LIGHTS 0x20001000u
#define OUT 0x20002000u
#define SP 0x90000u
#define VIEW 0x6D69E0u
void sub_0040484A(void); void sub_0040484A__lifted(void);
static uint32_t reports;
void sub_0060E030(void) { if (g_st[0] != g_st[0]) ++reports; g_st[0] = sqrt(g_st[0]); g_esp += 4; }       /* _CIsqrt */
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
int main(int argc, char **argv) {
    setenv("CRYO_LIGHT_RECT", "0", 1);
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, inside = 0, hidden = 0, reported = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        unsigned odd = cost || below(5) ? 0 : 9;
        uint32_t number = below(12), light = LIGHTS + 0x108 * number, arguments[5] = {0xDEAD0000u, OUT, OUT + 8, OUT + 16, OUT + 20}, before[6], want[6], first;
        float angle = (float)below(6283) * 0.001f, s = sinf(angle), k = cosf(angle), row[9] = {k, s, 0, 0, 0, 1, s, -k, 0};
        MEM32(SCENE + 0xCC) = number; MEM32(SCENE + 0x0C) = LIGHTS;
        for (int i = 0; i < 3; ++i) { put(VIEW + 4 * i, coordinate(odd)); put(light + 4 * i, coordinate(odd)); }
        if (cost || below(2)) for (int i = 0; i < 3; ++i) put(light + 4 * i, float_of(MEM32(VIEW + 4 * i)) + row[6 + i] * (float)(20 + below(300)) + (float)below(100) - 50.0f);
        put(light + 0x54, below(9) ? (float)below(cost ? 10 : 200) * 0.5f : coordinate(odd));
        for (int i = 0; i < 9; ++i) put(VIEW + 0x94 + 4 * i, below(30) || !odd ? row[i] : coordinate(odd));
        put(VIEW + 0x88, 1.0f + (float)below(100) * 0.01f); put(VIEW + 0xB8, (float)(639 + below(2) * 640)); put(VIEW + 0xBC, (float)(479 + below(2) * 240));
        for (int i = 0; i < 16; ++i) put(0xB85D68u + 4 * i, 0.0f);
        put(0xB85D68u, 0.1f + (float)below(20) * 0.01f); put(0xB85D68u + 20, 0.1f + (float)below(20) * 0.01f); put(0xB85D68u + 40, 1.001f); put(0xB85D68u + 44, -1.0f); put(0xB85D68u + 56, 1.0f);
        if (!cost && below(2)) for (int i = 0; i < 16; ++i) put(0xB85D68u + 4 * i, coordinate(odd) * 0.01f);
        MEM32(0x877DEC0u) = below(50); put(0x87E1998u + 4 * MEM32(0x877DEC0u), below(9) ? 0.25f * (float)below(30) : coordinate(odd)); put(0x6DC894u, below(9) ? (float)below(20) : coordinate(odd));
        for (int i = 0; i < 6; ++i) before[i] = MEM32(OUT + 4 * i) = rnd();
        g_eax = rnd(); g_ecx = SCENE; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        reports = 0;
        BEGIN(0); sub_0040484A__lifted(); END(0);
        nc_save(&a);
        first = reports; reported += first;
        memcpy(want, GPTR(OUT), sizeof want); memcpy(GPTR(OUT), before, sizeof before);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        reports = 0;
        BEGIN(1); sub_0040484A(); END(1);
        nc_save(&b);
        a.eax &= 255; b.eax &= 255;
        inside += want[0] == 0 && want[1] == 0; hidden += !a.eax;
        why = nc_differs(&a, &b);
        if (!why && first != reports) why = "reports";
        for (int i = 0; i < 6 && !why; ++i) if (!same_float(want[i], MEM32(OUT + 4 * i))) { why = "result"; printf("%d: %x, lifted %x\n", i, MEM32(OUT + 4 * i), want[i]); }
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u from the corner, %u hidden, %u reported, %u mismatches\n", cases, inside, hidden, reported, bad);
    return bad != 0;
}
"""

WHOLE = r"""
#define SCENE 0x20000000u
#define LIGHTS 0x20001000u
#define OUT 0x20002000u
#define SP 0x90000u
#define VIEW 0x6D69E0u
void sub_0040484A(void); void sub_0040484A__lifted(void);
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }       /* _CIsqrt */
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static float part(void) { return (float)below(20001) * 0.0001f - 1.0f; }
static void one(int lifted, float *r, int *seen) {
    uint32_t arguments[5] = {0xDEAD0000u, OUT, OUT + 8, OUT + 16, OUT + 20};
    g_ecx = SCENE; g_esp = SP; g_fp_top = 0; g_eax = 0;
    memcpy(GPTR(SP), arguments, sizeof arguments);
    if (lifted) sub_0040484A__lifted(); else sub_0040484A();
    memcpy(r, GPTR(OUT), 16); *seen = (int)(g_eax & 255);
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, points = 0, cut = 0, more = 0;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        float wide = 1200, high = 540, sx = 0.8f, sy = sx * wide / high, eye[3] = {0, 0, 0}, at[3], radius = 20.0f + (float)below(900), r[4], o[4];
        int seen, before, out = 0, lost = 0;
        for (int i = 0; i < 9; ++i) put(VIEW + 0x94 + 4 * i, i % 4 ? 0.0f : 1.0f);
        at[0] = part() * 900; at[1] = part() * 900; at[2] = -5.0f - (float)below(1500);
        if (!c) { at[0] = 51.7f; at[1] = 736.3f; at[2] = -227.6f; radius = 768; }      /* the light of the snow trench */
        MEM32(SCENE + 0xCC) = 0; MEM32(SCENE + 0x0C) = LIGHTS;
        for (int i = 0; i < 3; ++i) { put(VIEW + 4 * i, eye[i]); put(LIGHTS + 4 * i, at[i]); }
        put(LIGHTS + 0x54, radius);
        put(VIEW + 0x88, sx); put(VIEW + 0x8C, sy); put(VIEW + 0xB8, wide - 1); put(VIEW + 0xBC, high - 1);
        for (int i = 0; i < 16; ++i) put(0xB85D68u + 4 * i, 0.0f);
        put(0xB85D68u, sx / 8); put(0xB85D68u + 20, sy / 8); put(0xB85D68u + 40, 1.0f); put(0xB85D68u + 56, -1.0f);
        MEM32(0x877DEC0u) = 1; put(0x87E1998u + 4, 4.0f); put(0x6DC894u, 40.0f);
        one(1, o, &before); one(0, r, &seen);
        if (!c) printf("trench: original %.1f %.1f %.1f %.1f seen %d, port %.1f %.1f %.1f %.1f seen %d\n", o[0], o[1], o[2], o[3], before, r[0], r[1], r[2], r[3], seen);
        if (before && !(seen && r[0] <= o[0] && r[1] <= o[1] && r[2] >= o[2] && r[3] >= o[3])) out = 1;
        more += seen && !before;
        for (int i = 0; i < 200; ++i) {
            float p[3] = {part(), part(), part()};
            if (p[0] * p[0] + p[1] * p[1] + p[2] * p[2] > 1) continue;
            for (int k = 0; k < 3; ++k) p[k] = at[k] + radius * p[k];
            if (p[2] > -1.0f) continue;
            float x = wide * (0.5f - 0.5f * sx * p[0] / p[2]), y = high * (0.5f + 0.5f * sy * p[1] / p[2]);
            if (x < 0 || y < 0 || x > wide || y > high) continue;
            ++points;
            if (!seen || x < r[0] || y < r[1] || x > r[2] || y > r[3]) out = 1;
            if (!before || x < o[0] || y < o[1] || x > o[2] || y > o[3]) lost = 1;
        }
        cut += (uint32_t)lost;
        if (out && ++bad < 9) printf("case %u: light %.1f %.1f %.1f radius %.1f rect %.1f %.1f %.1f %.1f seen %d, original %.1f %.1f %.1f %.1f seen %d\n", c, at[0], at[1], at[2], radius, r[0], r[1], r[2], r[3], seen, o[0], o[1], o[2], o[3], before);
    }
    printf("%u lights, %u points in view, original cuts %u lights, port draws %u lights more, %u mismatches\n", cases, points, cut, more, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("light_bounds", HARNESS, NAMES, ["light_bounds.c"], ["a light in view"], cases=60000, cost_cases=1000,
        plain=["sub_00405D44", "sub_0040309E", "sub_004083FF", "sub_0040875B", "sub_004093BD", "sub_00404C73", "sub_00408ED1", "sub_00403689"])
    run("light_bounds_whole", WHOLE, NAMES, ["light_bounds.c"], [], cases=20000, cost_cases=0,
        plain=["sub_00405D44", "sub_0040309E", "sub_004083FF", "sub_0040875B", "sub_004093BD", "sub_00404C73", "sub_00408ED1", "sub_00403689"])
