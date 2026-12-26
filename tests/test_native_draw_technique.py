"""android/native/draw_technique.c (0x471710) against the lifted body with its small callees, aarch64 under an emulator: all kinds of passes, effects
with and without their techniques, read or not yet read. The virtual function, the reading (which may change the effect) and the view test log."""
from native_case import run

NAMES = ["sub_004012CB"]
HARNESS = r"""
#define DRAW 0x20000000u
#define EFFECT 0x20001000u
#define TABLE 0x20002000u
#define LIGHTS 0x20003000u
#define SP 0x90000u
void sub_004012CB(void); void sub_004012CB__lifted(void);
static uint32_t said[200], first[200], logged, mix;
static int cost;
static void note(uint32_t v) { if (logged < 200) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void taken(void) { if (cost) { g_eax = 1; g_esp += 8; return; } note(1); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); if (mix % 6 == 0) MEM32(0x6BAFD0) ^= mix >> 8 & 7; g_eax = mix; if (mix >> 4 & 1) g_eax &= ~0xFFu; g_ecx = g_edx = mix; g_esp += 8; }
void sub_0040BBC7(void) { note(2); note(g_ecx); note(g_esp); if (mix % 3 == 0) MEM32(g_ecx + 4 + 4 * (mix >> 8) % 40) = mix >> 5 & 1 ? 0 : mix; if (mix & 64) MEM8(g_ecx + 0xAC) = 1; g_eax = g_ecx = g_edx = mix; g_esp += 4; }
void sub_00405B50(void) { int asked = MEM32(0x6D9734) == 1; if (asked) { note(3); note(g_esp); } g_eax = asked && (mix & 1); g_ecx = g_edx = mix; g_esp += 4; }     /* no without the setting, and nobody notices */
static recomp_func_t played(uint32_t va) { return va == 0xF000000Cu ? taken : NULL; }
int main(int argc, char **argv) {
    static uint8_t want[0x40], effect[0xB0], effect_a[0xB0];
    static const uint32_t passes[] = {1, 1, 1, 2, 2, 2, 4, 0, 0x100, 0x200, 0x10000, 0x20000, 0x40000, 0x50001};
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, found = 0;
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = played;
    MEM32(TABLE + 0x0C) = 0xF000000Cu;
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t number = below(8), pass = cost ? 1 : passes[below(14)] | (below(4) ? 0 : rnd() & 0x80000817u), all, start = rnd(), pass_a;
        for (int i = 0; i < 0x40; i += 4) MEM32(0x6DE038 + i) = 0x7F7F7F7Fu;
        MEM32(DRAW + 0x2C0) = DRAW + 0x400; MEM32(DRAW + 0x444 + 4 * number) = EFFECT; MEM32(DRAW + 0x29C) = cost ? 0 : rnd();
        MEM32(EFFECT) = TABLE;
        for (int i = 4; i < 0xB0; i += 4) MEM32(EFFECT + i) = cost ? i != 0x14 : below(3) ? rnd() : 0;
        MEM8(EFFECT + 0xAC) = cost || below(4);
        MEM32(0x6BAFD0) = pass; MEM32(0x6D9734) = cost ? 0 : below(3); MEM32(0x6BAF08 + 0x0C) = LIGHTS; MEM32(0x6BAF08 + 0xCC) = below(4);
        for (int i = 0; i < 4; ++i) MEM32(LIGHTS + 0x108 * i + 0x8C) = rnd();
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        memcpy(effect, GPTR(EFFECT), sizeof effect);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = DRAW; MEM32(SP + 8) = number;
        logged = 0; mix = start;
        BEGIN(0); sub_004012CB__lifted(); END(0);
        nc_save(&a);
        all = logged; memcpy(first, said, sizeof said); memcpy(want, GPTR(0x6DE038), sizeof want); memcpy(effect_a, GPTR(EFFECT), sizeof effect); pass_a = MEM32(0x6BAFD0);
        for (int i = 0; i < 0x40; i += 4) MEM32(0x6DE038 + i) = 0x7F7F7F7Fu;
        memcpy(GPTR(EFFECT), effect, sizeof effect); MEM32(0x6BAFD0) = pass;
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = DRAW; MEM32(SP + 8) = number;
        logged = 0; mix = start;
        BEGIN(1); sub_004012CB(); END(1);
        nc_save(&b);
        a.eax = (a.eax & 0xFF) != 0; b.eax = (b.eax & 0xFF) != 0;
        found += a.eax;
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first, said, 4 * all))) why = "log";
        if (!why && memcmp(want, GPTR(0x6DE038), sizeof want)) why = "name";
        if (!why && (memcmp(effect_a, GPTR(EFFECT), sizeof effect) || pass_a != MEM32(0x6BAFD0))) why = "state";
        if (why && ++bad < 9) printf("case %u: %s, pass %x\n", c, why, pass);
    }
    printf("%u cases, %u techniques found, %u mismatches\n", cases, found, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("draw_technique", HARNESS, NAMES, ["draw_technique.c"], ["a pass with a technique, empty virtual function"], cases=200000, cost_cases=2000,
        plain=["sub_0040420F", "sub_00408148", "sub_00402D6F", "sub_0040BA0A", "sub_00407685", "sub_00405F6A", "sub_00405BDC", "sub_00407095", "sub_00407388", "sub_0040785B", "sub_0040A6EB"])
