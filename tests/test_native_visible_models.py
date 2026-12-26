"""android/native/visible_models.c (0x494670, 0x494320, 0x549820) against the lifted bodies, aarch64 under an emulator. Drawing a model (0x494100) and
the stopwatch are stand-ins: the first logs the number and the two variables it reads and changes the models now and then."""
from native_case import run

NAMES = ["sub_00403238", "sub_004094B7", "sub_0040AF0B"]
HARNESS = r"""
#define PLACES 0x20000000u
#define VOLUMES 0x20010000u
#define PORTALS 0x20014000u
#define KINDS 0x20020000u
#define MODELS 0x20100000u
#define MODEL 0x1F8Cu
#define KIND 0x2E78u
#define PLACE 0x564u
#define SP 0x90000u
#define EYE 0x6D69E0u
#define BODIES 0x20300000u
#define MESHES 0x20310000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t said[3000], logged, mix, count;
static int cost;
static void note(uint32_t v) { if (logged < 3000) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
void sub_0060E030(void) { if (g_st[0] != g_st[0]) note(0x5517); g_st[0] = sqrt(g_st[0]); g_esp += 4; }             /* _CIsqrt */
void sub_00405925(void) { note(0x7157); note(g_ecx - g_esp); note(MEM32(g_esp + 4)); note(MEM32(g_ecx + 0x20)); fp_push((double)(float)(mix & 1023)); g_eax = g_ecx = g_edx = mix; g_esp += 8; }
void sub_0040B230(void) {
    uint32_t slot1 = MEM32(0x877D1D4), slot2 = MEM32(0x877D21C);
    note(MEM32(g_esp + 4)); note(g_esp); note(MEM32(0x87E1998 + 4 * slot1)); note(MEM32(0x87E1998 + 4 * slot2)); note(MEM32(0x877C54C));
    if (!cost && mix % 11 == 0) MEM32(MODELS + MODEL * (mix >> 8) % count + 0xC6C) = mix >> 20 & 3;
    if (!cost && mix % 13 == 0) MEM32(0x8782C2C) = (mix >> 9) % (count + 1);
    g_eax = g_ecx = g_edx = mix; g_esp += 4;
}
/* the callees of 0x494320 */
void sub_00404C96(void) { note(0x404C96); note(g_ecx); note(g_esp); g_eax = g_ecx = g_edx = mix; g_esp += 4; }
void sub_004069FB(void) { note(0x4069FB); note(g_esp); note(MEM32(g_esp + 4)); note(MEM32(g_esp + 8)); if (!cost && mix % 9 == 0) MEM32(BODIES + 0x104 * (mix >> 8) % 30 + 0x10) = mix >> 20 & 7; g_eax = g_ecx = g_edx = mix; g_esp += 4; }
void sub_00402685(void) {
    uint32_t box = MEM32(g_esp + 4), to = MEM32(g_esp + 8);
    note(0x402685); note(g_esp); note(box); note(to);
    for (int i = 0; i < 6; ++i) { float f = float_of(MEM32(box + 4 * i)); note(f == f ? bits_of(f) : 0x7FC00000); }
    for (int i = 0; i < 24; ++i) MEM32(to + 4 * i) = mix * (uint32_t)(2 * i + 1);
    g_eax = g_ecx = g_edx = mix; g_esp += 4;
}
void sub_00401276(void) { note(0x401276); note(g_esp); note(MEM32(g_esp + 4)); g_eax = mix & (cost ? ~0u : mix >> 9) ; g_ecx = g_edx = mix; g_esp += 4; }
void sub_0040ABD2(void) { note(0x40ABD2); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); note(MEM32(g_esp + 8)); note(MEM32(MEM32(g_esp + 4) + 92)); g_eax = mix & 0xFFFFFF01; g_ecx = g_edx = mix; g_esp += 12; }
void sub_00406C6C(void) {
    note(0x406C6C); note(g_esp); note(MEM32(g_esp + 4)); note(MEM32(g_esp + 8)); note(MEM32(0x87E1998 + 4 * MEM32(0x877D1D4)));
    if (!cost && mix % 11 == 0) MEM32(MODELS + MODEL * (mix >> 8) % count + 0xC6C) = mix >> 20 & 3;
    if (!cost && mix % 13 == 0) MEM32(0x8782C2C) = (mix >> 9) % (count + 1);
    if (!cost && mix % 17 == 0) MEM32(0x87E1998 + 16) = mix;                                  /* the variables count only before the loop */
    g_eax = g_ecx = g_edx = mix; g_esp += 4;
}
static void world(void) {
    unsigned odd = cost || below(5) ? 0 : 9;
    float angle = (float)below(6283) * 0.001f, s = sinf(angle), k = cosf(angle);
    count = cost ? 60 : 1 + below(40);
    MEM32(0x8782C24) = MODELS; MEM32(0x8782C2C) = count; MEM32(0x8782C14) = KINDS; MEM32(0x76218C0) = PLACES;
    MEM32(0x877DDE4) = 3; MEM32(0x877E0A0) = 4; MEM32(0x877DECC) = 5; MEM32(0x877D2A0) = 6; MEM32(0x877D1D4) = 7 + below(2); MEM32(0x877D21C) = 9;
    put(0x87E1998 + 12, cost || below(20) ? 1.0f : below(2) ? 0.0f : coordinate(2)); put(0x87E1998 + 16, cost || below(20) ? 0.0f : coordinate(2));
    put(0x87E1998 + 20, below(3) ? 1.0f : 0.0f); put(0x87E1998 + 24, below(9) ? 200.0f : coordinate(3));
    put(0x6DC894, below(12) ? (float)(1 + below(4)) * 0.25f : coordinate(3));
    MEM32(0x8781104) = below(3) ? ~0u : below(3); put(0x8781074, below(8) ? (float)below(3) : coordinate(3));
    MEM32(0x1F80DD0) = below(8); MEM32(0x1F80EF4) = cost || below(3) ? ~0u : below(12); MEM32(0x6DC988) = below(2) ? 0x40 : rnd(); MEM32(0x877C54C) = rnd();
    for (int i = 0; i < 3; ++i) put(EYE + 4 * i, coordinate(odd));
    for (int v = -1; v < 24; ++v) {                                         /* six planes: a view, and the volumes places were seen through */
        uint32_t at = v < 0 ? 0x6D69EC : VOLUMES + 100 * (uint32_t)v;
        for (int p = 0; p < 6; ++p) {
            float n[3] = {p == 0 ? k : p == 1 ? -k : 0, p == 2 ? 1 : p == 3 ? -1 : 0, p == 0 ? s : p == 1 ? -s : p == 4 ? 1 : p == 5 ? -1 : 0}, d = 0;
            for (int i = 0; i < 3; ++i) { put(at + 16 * p + 4 * i, n[i]); d += n[i] * float_of(MEM32(EYE + 4 * i)); }
            put(at + 16 * p + 12, d - (float)(v < 0 ? 100 + below(200) : below(150)));
        }
    }
    for (uint32_t p = 0; p < 8; ++p) {
        uint32_t at = PLACES + PLACE * p;
        for (uint32_t i = 0; i < PLACE; i += 4) MEM32(at + i) = rnd();
        MEM8(at + 0x10D) = below(6) == 0;
        if (below(3) == 0) MEM32(at + 0x54) &= ~0x10000u;
        MEM32(at + 0x250) = below(4) ? below(4) : below(2) ? ~0u : 0; MEM32(at + 0x248) = VOLUMES + 300 * p;
        MEM32(at + 0x230) = below(5) - 1u; MEM32(at + 0x190) = PORTALS + 0x200 * p;
        for (uint32_t i = 0; i < 5; ++i) MEM32(PORTALS + 0x200 * p + 0x34 * i + 0x24) = rnd() | (below(6) ? 1 : 0);
        for (int i = 0; i < 3; ++i) { put(at + 0xEC + 4 * i, coordinate(odd) * 0.1f); put(at + 0x74 + 4 * i, -(float)below(300)); put(at + 0x80 + 4 * i, (float)below(300)); }
    }
    for (uint32_t i = 0; i < 12; ++i) MEM32(KINDS + KIND * i + 0x2E68) = (below(8) == 0) << 13 | (below(4) == 0) << 4 | (below(4) == 0) << 11 | (below(2) == 0) << 3 | rnd() & 0xFFFF07E7u & ~0x2010u;
    MEM32(0x6BA474) = MESHES; MEM32(0x76218C8) = 8; MEM32(0xB90068) = BODIES; MEM32(0xB90070) = below(31);
    for (uint32_t i = 0; i < 12; ++i) { MEM32(KINDS + KIND * i + 0xE48) = below(6); MEM32(MESHES + 0x8E5C * (i / 2) + 0xEC) = rnd(); }
    for (uint32_t i = 0; i < 30; ++i) { MEM32(BODIES + 0x104 * i + 0x0C) = rnd(); MEM32(BODIES + 0x104 * i + 0x10) = below(5) ? below(9) : ~0u - below(2); }
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t at = MODELS + MODEL * i;
        MEM32(at + 0xD8) = (below(9) == 0) << 18 | (below(3) == 0) << 14 | below(2) << 9 | rnd() & ~0x44200u;
        MEM32(at + 0xDC) = below(12); MEM32(at + 0x164) = below(12); MEM32(at + 0x17C) = rnd() & (below(4) ? ~0x800u : ~0u);
        MEM32(at + 0xC6C) = cost ? 1 : below(4); MEM32(at + 0xC78) = below(4) ? 0 : 0x4D2; MEM32(at + 0xC7C) = below(5) ? below(8) : ~0u - below(2);
        for (int j = 0; j < 3; ++j) {
            float m = float_of(MEM32(EYE + 4 * j)) + (float)below(400) - 200.0f;
            put(at + 0xF10 + 4 * j, m); put(at + 0xED4 + 4 * j, m - (float)below(40)); put(at + 0xEE0 + 4 * j, m + (float)below(40));
        }
        if (odd && below(6) == 0) put(at + (below(2) ? 0xF10 : 0xED4) + 4 * below(3), coordinate(1));
    }
}
int main(int argc, char **argv) {
    static const uint32_t globals[] = {0x877C54C, 0x877C56C, 0x8782C2C, 0x87E1998 + 28, 0x87E1998 + 32, 0x87E1998 + 36, 0x87E1998 + 16};
    static uint32_t first_said[3000], fields[2][64];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, drawn = 0, shadows = 0, models = 0, found = 0;
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why = NULL;
        uint32_t saved[8], want[8], sp = SP - 4 * below(4), all, start = rnd();
        if (cost ? c % 50 == 0 : 1) world();
        for (int f = 0; f < 2; ++f) {
        static uint32_t after[2][64], bodies[30], bodies_after[30];
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = sp; g_fp_top = 0;
        nc_save(&in);
        for (int i = 0; i < 7; ++i) saved[i] = MEM32(globals[i]);
        for (uint32_t i = 0; i < 30; ++i) bodies[i] = MEM32(BODIES + 0x104 * i + 0x10);
        for (uint32_t i = 0; i < count; ++i) { fields[0][i] = MEM32(MODELS + MODEL * i + 0xC7C); fields[1][i] = MEM32(MODELS + MODEL * i + 0xC6C); }
        MEM32(sp) = 0xDEAD0000u; logged = 0; mix = start;
        if (f) { BEGIN(4); sub_0040AF0B__lifted(); END(4); } else { BEGIN(0); sub_00403238__lifted(); END(0); }
        nc_save(&a);
        all = logged; memcpy(first_said, said, sizeof said);
        if (!f) { drawn += MEM32(0x877C54C) - saved[0]; models += count; }
        else for (uint32_t i = 0; i < all && i < 3000; ++i) shadows += said[i] == 0x406C6C;
        for (int i = 0; i < 7; ++i) { want[i] = MEM32(globals[i]); MEM32(globals[i]) = saved[i]; }
        for (uint32_t i = 0; i < 30; ++i) { bodies_after[i] = MEM32(BODIES + 0x104 * i + 0x10); MEM32(BODIES + 0x104 * i + 0x10) = bodies[i]; }
        for (uint32_t i = 0; i < count; ++i) for (int k = 0; k < 2; ++k) { uint32_t at = MODELS + MODEL * i + (k ? 0xC6C : 0xC7C); after[k][i] = MEM32(at); MEM32(at) = fields[k][i]; }
        nc_load(&in);
        MEM32(sp) = 0xDEAD0000u; logged = 0; mix = start;
        if (f) { BEGIN(5); sub_0040AF0B(); END(5); } else { BEGIN(1); sub_00403238(); END(1); }
        nc_save(&b);
        a.eax = b.eax = 0;
        if (!why) why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first_said, said, 4 * (all < 3000 ? all : 3000)))) why = "log";
        for (int i = 0; i < 7 && !why; ++i) if (!same_float(want[i], MEM32(globals[i])) && want[i] != MEM32(globals[i])) why = "variables";
        for (uint32_t i = 0; i < 30 && !why; ++i) if (bodies_after[i] != MEM32(BODIES + 0x104 * i + 0x10)) why = "bodies";
        for (uint32_t i = 0; i < count && !why; ++i) for (int k = 0; k < 2; ++k) if (after[k][i] != MEM32(MODELS + MODEL * i + (k ? 0xC6C : 0xC7C))) why = "models";
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
        why = NULL;
        }
        nc_load(&in);
        MEM32(sp) = 0xDEAD0000u; MEM32(sp + 4) = below(3) ? below(12) : below(40); MEM32(0x8782C2C) = !cost && below(9) == 0 ? 0 : count;
        if (cost) MEM32(sp + 4) = 50;
        BEGIN(2); sub_004094B7__lifted(); END(2);
        nc_save(&a);
        nc_load(&in);
        BEGIN(3); sub_004094B7(); END(3);
        nc_save(&b);
        found += a.eax != ~0u;
        why = nc_differs(&a, &b);
        if (why && ++bad < 9) printf("search %u: %s\n", c, why);
    }
    printf("%u cases, %u of %u models drawn, %u throw a shadow, %u found, %u mismatches\n", cases, drawn, models, shadows, found, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("visible_models", HARNESS, NAMES, ["visible_models.c"], ["60 models (volume tests lifted in both)", "a number that is not there, 60 models", "models with a shadow, 60 models"], cases=6000, cost_cases=400,
        plain=["sub_0040A6B9", "sub_00406EC9", "sub_00408ED1", "sub_00402D8D", "sub_004037AB", "sub_00409C55", "sub_00408FA3", "sub_00408E2C", "sub_00403689",
               "sub_004049E9", "sub_00404755", "sub_004066FE", "sub_00403882", "sub_00404E94"])
