"""Native model renderer 49AD10 (android/native/model_draw.c) against the lifted body.   usage: [cases] [seeds] [raw]
The routines and virtual functions that it calls are played by the harness: every call is compared with its arguments and the
globals at that moment, and they change the globals that the real ones change."""
import native_case

HARNESS = r"""
static uint32_t round_no, calls_made, last_call; static uint64_t trace; static int cost;
static uint32_t mix(uint32_t k) { k = (k + round_no * 77777u + calls_made * 1299721u) * 2654435761u; k ^= k >> 15; k *= 0x85EBCA6Bu; return k ^ k >> 13; }
static float small(uint32_t k) { return (float)(int32_t)(mix(k) % 4001 - 2000) / 64.0f; }
#define MATS 24
#define NODES_ 12
#define EFFECTS 6
static const uint32_t MAT = 0x9100000, NODE = 0x9200000, OVER = 0x9210000, SETS = 0x9220000, EFF = 0x9230000, LISTS = 0x9240000, STAGES = 0x9250000, MODEL = 0x9260000,
    BATCH = 0x9261000, COLOUR = 0x9270000, LIGHT = 0x9280000, DEV = 0x9290000, VAR = 0x92A0000, VT = 0x92B0000, CODE = 0x7F000000;
static const uint32_t ranges[][2] = { { 0x6B5480, 0x20 }, { 0x6BAF00, 0x100 }, { 0x6DC800, 0x400 }, { 0x877C6A0, 0x20 }, { 0x877DE00, 0x380 }, { 0x87E1998, 0x100 }, { 0x8826980, 0x400 },
    { 0x1BB2060, 0x40 }, { 0xB8E6C0, 0x20 }, { 0x9270000, 0x10 }, { 0x9290000, 0x200 }, { 0x2F0000, 0x20 } };
#define TOTAL (0x20 + 0x100 + 0x400 + 0x20 + 0x380 + 0x100 + 0x400 + 0x40 + 0x20 + 0x10 + 0x200 + 0x20)
static uint8_t before[TOTAL], after[TOTAL];
static void copy(uint8_t *to, int back)
{
    for (unsigned i = 0; i < sizeof ranges / sizeof *ranges; ++i) { void *g = (void *)ADDR(ranges[i][0]); if (back) memcpy(g, to, ranges[i][1]); else memcpy(to, g, ranges[i][1]); to += ranges[i][1]; }
}
static uint32_t log_who[2][4096]; static uint64_t log_hash[2][4096]; static unsigned run_no;
static void note(uint32_t who, unsigned args, uint32_t with)
{
    ++calls_made; last_call = who;
    if (!cost) {
        trace = (trace ^ who ^ ((uint64_t)with << 32)) * 1099511628211ull;
        for (unsigned i = 0; i < args; ++i) trace = (trace ^ MEM32(g_esp + 4 + 4 * i)) * 1099511628211ull;
        trace = (trace ^ g_esp) * 1099511628211ull;
        for (unsigned i = 0; i < sizeof ranges / sizeof *ranges; ++i) for (uint32_t k = 0; k < ranges[i][1]; k += 4) trace = (trace ^ MEM32(ranges[i][0] + k)) * 1099511628211ull;
        if (calls_made < 4096) { log_who[run_no][calls_made] = who; log_hash[run_no][calls_made] = trace; }
    }
    g_ecx = mix(1); g_edx = mix(2); g_eax = mix(3);
}
static void shaken(void) { static const uint32_t at[] = { 0x8826AF4, 0x8826AEC, 0x8826AF0, 0x8826ACC, 0x8826A8C }; for (unsigned i = 0; i < 5; ++i) if (mix(20 + i) % 3 == 0) *(float *)ADDR(at[i]) = small(30 + i); }
static uint32_t rarely(uint32_t k, uint32_t odds, uint32_t v) { return mix(k) % odds ? 0 : v; }
#define CDECL(va, n, more) void sub_##va(void) { note(0x##va, n, 0); more; g_esp += 4; }
#define THISCALL(va, n, more) void sub_##va(void) { note(0x##va, n, g_ecx); more; g_esp += 4 + 4 * n; }
CDECL(00409DEF, 3, { shaken(); MEM32(0x6DCAEC) = rarely(40, 9, 1 + mix(41) % (MATS - 1)); if (!(mix(42) % 9)) MEM32(0x6DCAE8) = rarely(43, 2, 1 + mix(44) % (MATS - 1));
    MEM32(0x6DCAF8) = rarely(45, 5, mix(46)); MEM32(0x6DC88C) = rarely(47, 9, mix(48)); MEM32(0x6DCB4C) = rarely(49, 15, EFF + 64 * (mix(50) % EFFECTS)); if (!(mix(51) % 9)) MEM32(0x6DC9B0) = mix(52) % 5; })
CDECL(00406FA0, 7, { if (!(mix(4) % 3)) MEM32(g_esp + 8) = 0; })
CDECL(004093B8, 5, shaken())
CDECL(00407E46, 1, ;)
CDECL(0040A330, 1, { if (!(mix(4) % 20)) MEM32(0x6DC9B0) = mix(5) % 5; })
CDECL(00409971, 1, { shaken(); g_eax = mix(6) % 2 | (mix(7) & 0xFFFFFF00u); })
CDECL(004012CB, 2, { g_eax = (mix(8) % 9 != 0) | (mix(9) & 0xFFFFFF00u); MEM8(0x6DCB50) = !(mix(10) % 5); MEM8(0x6DCB51) = !(mix(11) % 5); if (!(mix(12) % 9)) { MEM8(0x6DCB53) = 1; } })
THISCALL(00409D40, 3, { g_eax = SETS + 0x80 * (mix(16) % 8); })
THISCALL(004040B1, 1, { g_eax = mix(13) % 3 ? VAR + 16 * (mix(14) % 4) : 0; })
THISCALL(004094EE, 0, { g_eax = mix(15) % 5 - 2; })
THISCALL(00407BE4, 1, ;)
THISCALL(004011F9, 1, ;)
THISCALL(0040A4CA, 1, ;)
void sub_0060EA70(void) { uint32_t d = MEM32(g_esp + 4); memcpy((void *)ADDR(d), (void *)ADDR(MEM32(g_esp + 8)), MEM32(g_esp + 12)); g_eax = d; g_esp += 4; }
void sub_0060E4A0(void) { int64_t v = (int64_t)fp_pop(); g_eax = (uint32_t)v; g_edx = (uint32_t)(v >> 32); g_esp += 4; }
void sub_0060E580(void) { uint32_t d = MEM32(g_esp + 4); memset((void *)ADDR(d), MEM8(g_esp + 8), MEM32(g_esp + 12)); g_eax = d; g_esp += 4; }
#define SLOT(name, who, n) static void name(void) { note(who, n, g_ecx); g_esp += 4 + 4 * n; }
SLOT(e24, 0x24, 2) SLOT(e28, 0x28, 1) SLOT(e2C, 0x2C, 0) SLOT(e30, 0x30, 0) SLOT(e34, 0x34, 1) SLOT(v14, 0x14, 1) SLOT(dF4, 0xF4, 0) SLOT(d100, 0x100, 0) SLOT(d15C, 0x15C, 5)
static const struct { uint32_t table, slot; recomp_func_t f; } methods[] = { { 0, 0x24, e24 }, { 0, 0x28, e28 }, { 0, 0x2C, e2C }, { 0, 0x30, e30 }, { 0, 0x34, e34 }, { 1, 0x14, v14 }, { 2, 0xF4, dF4 }, { 2, 0x100, d100 }, { 2, 0x15C, d15C } };
static recomp_func_t resolver(uint32_t va) { return va >= CODE && va < CODE + 16 * 9 ? methods[(va - CODE) / 16].f : NULL; }

static float value(void) { static const float some[] = { 0, 0, 1, 1, 0.5f, 0.25f, -1, -2, 768, 0.0f }; return below(60) ? some[below(10)] : float_of(0x7FC00000u); }
static void record(uint32_t at)      /* two ends, mix, 8 values + count, 5 values + count */
{
    MEM16(at) = (uint16_t)(below(9) - 1); MEM16(at + 2) = (uint16_t)(below(3) ? below(9) - 1 : MEM16(at)); *(float *)ADDR(at + 4) = below(3) ? value() : -1.0f;
    for (int k = 0; k < 15; ++k) *(float *)ADDR(at + 8 + 4 * k) = coordinate(0);
    MEM32(at + 0x28) = below(4) ? 8 : below(9); MEM32(at + 0x44) = below(4) ? 5 : below(6);
}
static void scenery(void)
{
    for (uint32_t m = 0; m < MATS; ++m) {
        uint32_t a = MAT + 716 * m;
        MEM32(a + 0x294) = below(4); MEM32(a + 0x298) = rnd() & rnd() & 0x400FF; if (below(2)) MEM32(a + 0x298) |= 0x41;
        if (below(3)) MEM32(a + 0x298) &= ~0x10u;
        MEM32(a + 0x29C) = rnd() & (below(2) ? 0x70 : 0x10); if (below(9) == 0) MEM32(a + 0x29C) |= 1;
        MEM32(a + 0x2A4) = below(2) ? ~0u : below(5); MEM32(a + 0x2B0) = LISTS + 64 * m + 16;
        for (int k = 0; k < 16; ++k) MEM32(LISTS + 64 * m + 4 * k) = below(MATS);
        MEM32(a + 0x2C0) = SETS + 0x80 * below(8); MEM32(a + 0x2C4) = STAGES + 48 * below(8);
    }
    for (uint32_t k = 0; k < 12; ++k) { MEM32(STAGES + 48 * k) = below(3) ? below(200) : 132; MEM32(STAGES + 48 * k + 28) = below(3); }
    for (uint32_t s = 0; s < 8; ++s) for (uint32_t k = 0; k < 12; ++k) MEM32(SETS + 0x80 * s + 0x44 + 4 * k) = below(4) ? EFF + 64 * below(EFFECTS) : 0;
    for (uint32_t k = 0; k < 12; ++k) MEM32(0x44 + 4 * k) = EFF + 64 * below(EFFECTS);
    for (uint32_t n = 0; n < NODES_; ++n) {
        MEM32(NODE + 200 * n + 0x4C) = below(8) ? 0xFFFFFFDFu & rnd() : rnd(); *(float *)ADDR(NODE + 200 * n + 0x50) = value(); MEM32(NODE + 200 * n + 0x54) = below(3) ? ~0u : below(8);
        for (uint32_t k = 0x60; k < 0xC8; k += 4) MEM32(NODE + 200 * n + k) = rnd() & (k == 0x60 && below(2) ? 0 : ~0u);
    }
    for (uint32_t k = 0; k < 8; ++k) record(OVER + 184 * k + 0x70);
    for (uint32_t k = 0; k < 4; ++k) MEM32(LIGHT + 264 * k + 0x8C) = below(2) ? 0x4000 : 0;
}
static void scene(void)
{
    static const uint32_t names[] = { 0x877DEFC, 0x877DF10, 0x877DE24, 0x877E0D8, 0x877E084, 0x877DE88, 0x877E074 };
    for (unsigned i = 0; i < 7; ++i) { MEM32(names[i]) = 3 + 5 * i; *(float *)ADDR(0x87E1998 + 4 * (3 + 5 * i)) = value(); }
    if (below(2)) *(float *)ADDR(0x87E1998 + 4 * 3) = -1.0f;
    MEM32(0x6BAFD0) = rnd() & rnd() & (below(2) ? ~0x10000000u : ~0u) & (below(2) ? ~0x300000u : ~0u); if (below(3) == 0) MEM32(0x6BAFD0) |= 0x300000;
    MEM16(0x6BAFC8) = below(8); MEM16(0x6BAFCC) = below(8); MEM32(0x6BAF08 + 0xC) = LIGHT; MEM32(0x6BAF08 + 0xCC) = below(4);
    MEM32(0x1F81010) = below(2) * 77; MEM32(0x6B5488) = below(2) * 77; MEM32(0x6B548C) = below(3) ? below(MATS) : ~0u;
    for (uint32_t a = 0x6DC9B0; a < 0x6DCBC0; a += 4) if (below(4) == 0) MEM32(a) = 0;
    MEM32(0x6DC9B0) = below(5); MEM32(0x6DC9B4) = below(5); MEM32(0x6DC9B8) = below(5); MEM32(0x6DC99C) = below(2) ? 0 : 1u << below(4) | (below(9) ? 0 : 0x80000000u);
    record(0x6DCA04); record(0x6DCA4C); record(0x6DCA94); *(float *)ADDR(0x6DC980) = below(3) ? 0 : value();
    MEM32(0x6DCAF0) = below(3) ? 0 : below(5) ? below(MATS) : ~0u; MEM32(0x6DCAE4) = below(6) ? 0 : below(MATS); MEM32(0x6DCAE8) = below(6) ? 0 : below(MATS); MEM32(0x6DCAEC) = 0;
    /* the material of the pass may have no effects yet: they are loaded, or it is drawn with the set at address 0 */
    if ((int32_t)MEM32(0x6DCAF0) >= 0 && below(3) == 0) MEM32(MAT + 716 * MEM32(0x6DCAF0) + 0x2C0) = 0;
    MEM32(0x6DCAF8) = below(3) ? 0 : rnd(); MEM32(0x6DCAFC) = rnd(); MEM32(0x6DCB04) = bits_of(coordinate(0)); MEM32(0x6DCB4C) = 0;
    MEM32(0x6DCBAC) = below(4) ? 0 : 1 + below(9); MEM32(0x6DCBB0) = 1 + below(9); MEM32(0x6DCB50) = below(5) ? 0 : 1u << 8 * below(4);
    MEM32(0x6DC890) = DEV; MEM32(DEV) = VT + 0x400; MEM32(DEV + 404) = DEV + 0x100; MEM32(DEV + 412) = 5 + below(9);
    MEM32(0x1BB2070) = rnd(); MEM32(0x1BB2084) = below(3) ? 0 : 1; MEM32(0xB8E6CC) = below(1000); MEM32(0xB8E6D0) = below(1000);
    static const uint32_t at[] = { 0x8826AF4, 0x8826AEC, 0x8826AF0, 0x8826ACC, 0x8826A8C, 0x8826AF8 };
    for (unsigned i = 0; i < 6; ++i) *(float *)ADDR(at[i]) = below(3) ? coordinate(30) : 1.0f;
    for (unsigned k = 0; k < 4; ++k) *(float *)ADDR(COLOUR + 4 * k) = value();
    int32_t n = below(20) ? below(25) : below(2) ? 0 : -1; MEM32(MODEL) = BATCH; MEM32(MODEL + 8) = n;
    unsigned kinds = 1 + below(MATS), nodes = 1 + below(NODES_);
    for (int32_t i = 0; i < 24; ++i) {
        uint32_t b = BATCH + 108 * i, *w = (uint32_t *)ADDR(b);
        for (int k = 0; k < 27; ++k) w[k] = rnd();
        *(float *)ADDR(b + 0x28) = below(2) ? 900 : below(2) ? 768 : 100; MEM32(b + 0x2C) = below(4); MEM32(b + 0x34) = below(5000); MEM32(b + 0x38) = below(5000); MEM32(b + 0x3C) = below(5000); MEM32(b + 0x40) = MEM32(b + 0x3C) + below(5000);
        MEM32(b + 0x44) = below(kinds) | (below(5) ? 0 : 0x30000); MEM32(b + 0x48) = below(9) - 1; MEM32(b + 0x4C) = below(2) && i ? MEM32(b - 108 + 0x4C) : below(nodes);
        MEM32(b + 0x58) = below(2) ? 0 : 1u << below(4) | (below(5) ? 0 : 0x80000000u); MEM32(b + 0x60) &= 0xFFFFF000u; MEM32(b + 0x60) |= (below(4) ? 0 : 0x100) | (below(6) ? 0 : 0x400) | (below(6) ? 0 : 0x800); MEM32(b + 0x64) &= below(2) ? ~0x2000u : ~0u;
    }
}
void sub_00405628(void); void sub_00405628__lifted(void);
int main(int argc, char **argv)
{
    unsigned cases = atoi(argv[2]), seed = atoi(argv[3]), drawn = 0, judged = 0, tails = 0; cost = seed >= 98;
    nc_map(); nc_image(argv[1]); nc_seed ^= seed * 0x1234567ull * 2654435761ull; nc_resolver = resolver;
    MEM32(0x877E148) = MAT; MEM32(0x76218B0) = NODE; MEM32(0x4AD1450) = OVER;
    for (uint32_t i = 0; i < 9; ++i) MEM32(VT + 0x200 * methods[i].table + methods[i].slot) = CODE + 16 * i;
    for (uint32_t i = 0; i < EFFECTS; ++i) MEM32(EFF + 64 * i) = VT;
    for (uint32_t i = 0; i < 4; ++i) MEM32(VAR + 16 * i) = VT + 0x200;
    for (unsigned n = 0; n < cases; ++n) {
        round_no = n + seed * 1000003u;
        if (n % 16 == 0) scenery();
        scene();
        uint32_t S = 0x2F0000, need = below(4) ? 1u << below(3) : below(2) ? 0 : 0x41, avoid = below(2) ? 0 : 1u << below(8);
        int variants = cost && (n & 1);
        if (cost) {     /* a plain world pass and a pass resolving the materials through their variant lists */
            MEM32(0x6BAFD0) = 1; MEM32(MODEL + 8) = 12; MEM32(0x6DCAE4) = MEM32(0x6DCAE8) = MEM32(0x6DCAF0) = 0; *(float *)ADDR(0x87E1998 + 12) = -1; MEM32(0x6DC99C) = 0; MEM32(0x1BB2084) = 0; need = 2; avoid = 0; MEM32(0x1F81010) = 0;
            for (uint32_t m = 0; m < MATS; ++m) { MEM32(MAT + 716 * m + 0x298) = m % 3 ? 1 : 2; MEM32(MAT + 716 * m + 0x2A4) = variants ? ~0u : 0; }
            for (uint32_t i = 0; i < 12; ++i) MEM32(BATCH + 108 * i + 0x60) = 0;
        }
        MEM32(S) = 0xDEAD0000u; MEM32(S + 4) = MODEL; MEM32(S + 8) = COLOUR; MEM32(S + 12) = need; MEM32(S + 16) = avoid;
        nc_regs in, out[2]; nc_regs r = { .eax = rnd(), .ecx = rnd(), .edx = rnd(), .ebx = rnd(), .esp = S, .esi = rnd(), .edi = rnd(), .ebp = rnd(), .fp_sp = 128, .fp_top = 0 }; in = r;
        copy(before, 0);
        uint32_t *loaded = (uint32_t *)ADDR(MAT + 716 * (MEM32(0x6DCAF0) & 0xFFFF) + 0x2C0), was_loaded = *loaded, set_loaded[2];      /* the only cell of a material that is written */
        uint64_t traces[2]; unsigned made[2]; uint32_t last[2];
        for (int set = 0; set < 2; ++set) {
            copy(before, 1); *loaded = was_loaded; nc_load(&in); trace = 0; calls_made = 0; last_call = 0; run_no = set;
            if (variants) {
                if (set) { BEGIN(3); sub_00405628(); END(3); } else { BEGIN(2); sub_00405628__lifted(); END(2); }
            } else {
                if (set) { BEGIN(1); sub_00405628(); END(1); } else { BEGIN(0); sub_00405628__lifted(); END(0); }
            }
            nc_save(&out[set]); set_loaded[set] = *loaded; traces[set] = trace; made[set] = calls_made; last[set] = last_call;
            if (!set) copy(after, 0);
        }
        if (last[0] != 0x30 && MEM32(MODEL + 8)) out[1].eax = out[0].eax;      /* nothing was drawn: eax is a left-over */
        const char *bad = nc_differs(&out[0], &out[1]); char why[120];
        if (set_loaded[0] != set_loaded[1]) bad = "effects of the material";
        if (!bad && (made[0] != made[1] || traces[0] != traces[1])) {
            unsigned k = 1; while (k < 4096 && k <= made[0] && k <= made[1] && log_hash[0][k] == log_hash[1][k]) ++k;
            sprintf(why, "guest call %u of %u / %u (%x, %x)", k, made[0], made[1], log_who[0][k], log_who[1][k]); bad = why;
        }
        if (!bad) { copy(before, 0); for (unsigned k = 0; k < TOTAL && !bad; ++k) if (before[k] != after[k]) { unsigned i = 0, at = k; while (at >= ranges[i][1]) at -= ranges[i++][1]; sprintf(why, "guest memory %x", ranges[i][0] + at); bad = why; } }
        if (bad) { printf("case %u, %d batches, flags %x: %s differs\n", n, (int)MEM32(MODEL + 8), MEM32(0x6BAFD0), bad); return 1; }
        drawn += made[0]; tails += last[0] == 0x30; judged += (int32_t)MEM32(MODEL + 8) > 0 ? MEM32(MODEL + 8) : 0;
    }
    printf("%u models with %u batches equal, %u drew something, %u guest calls\n", cases, judged, tails, drawn);
    return 0;
}
"""

if __name__ == "__main__":
    native_case.run("model_draw", HARNESS, ["sub_00405628"], ["model_draw.c"], ["model of 12 batches, 4 in the pass", "12 batches with material variants"], cases=30000, seeds=6,
                    plain=["sub_" + x for x in ("0040BBC2 0040B5CD 00403689 0040B2D5 0040B177 00402EF5 0040A853 0040A6EB 00406564 004063ED 00405E70 00405DD0 "
                                                "0040501A 00403715 00403413 00402ADB 004013AC").split()])
