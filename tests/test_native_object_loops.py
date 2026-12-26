"""android/native/object_loops.c (0x4975E0, 0x522750, 0x5608F0) against the lifted bodies, aarch64 under an emulator: tables of up to 60 records. The
functions they call are stand-ins: they log registers and arguments, answer from the log, and now and then change the tables under the loop."""
from native_case import run

NAMES = ["sub_004029DC", "sub_00522750", "sub_005608F0"]
HARNESS = r"""
#define ITEMS 0x20000000u
#define ITEM 0x484u
#define MODELS 0x20100000u
#define MODEL 0x1F8Cu
#define PLACES 0x20200000u
#define PARTS 0x20300000u
#define BODIES 0x20400000u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t said[8000], first_said[8000], logged, mix, cost, notes;
static void note(uint32_t v) { if (logged < 8000) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void meddle(void) {
    uint32_t item = ITEMS + ITEM * ((mix >> 8) % 60), model = MODELS + MODEL * ((mix >> 8) % 60);
    if (cost || mix % 6) return;
    switch (mix >> 20 & 7) {
        case 0: MEM32(0x4AD1468) = (mix >> 22) % 61; break; case 1: MEM32(0x8782C2C) = (mix >> 22) % 61; break; case 2: MEM32(item + 0x418) = (mix >> 24) % 20 - 2; break;
        case 3: MEM32(item + 0xA8) ^= 0x2000000; MEM32(item + 0x47C) ^= 1; break; case 4: MEM32(0x76218C8) = (mix >> 24) % 20; break; case 5: MEM32(PARTS + 0x100 * ((mix >> 8) % 60) + 0x1C) = mix >> 24 & 7; break;
        case 6: MEM32(model + 0xC7C) = mix; break; default: MEM32(0x8782C24) = mix >> 24 & 1 ? MODELS : MODELS + MODEL;
    }
}
static void call(uint32_t number, int arguments, int clean, int with_ecx) {
    note(number); if (with_ecx) note(g_ecx); note(g_esp);
    for (int i = 1; i <= arguments; ++i) note(MEM32(g_esp + 4 * i));
    meddle();
    g_ecx = g_edx = mix; g_esp += 4 + 4 * clean;
}
void sub_00407C8E(void) { call(1, 4, 0, 0); g_eax = mix; }
void sub_0040B258(void) { call(2, 1, 1, 1); g_eax = cost || mix & 3 ? BODIES + 0xAC * ((mix >> 8) % 60) : 0; }
void sub_00405A42(void) { call(3, 1, 1, 1); g_eax = cost || mix & 3 ? BODIES + 0xAC * ((mix >> 8) % 60) : 0; }
void sub_0040573B(void) { uint32_t old = MEM32(MEM32(g_esp + 4) - 0x64 + 0x418); call(4, 1, 0, 0); g_eax = cost || mix & 1 ? old : (mix >> 8) % 20 - 2; }
void sub_004089DB(void) { call(5, 1, 1, 1); g_eax = (mix >> 8) % 9 - 3; }
void sub_00402C2A(void) { call(6, 2, 2, 1); g_eax = mix; }
void sub_004094D0(void) { call(7, 1, 1, 1); g_eax = mix; }
enum { WORDS = 60 * 9 + 8 };
static uint32_t before[WORDS], after[WORDS];
static void keep(uint32_t *to, int back) {
    uint32_t n = 0;
#define WORD(at) do { if (back) MEM32(at) = to[n]; else to[n] = MEM32(at); ++n; } while (0)
    for (uint32_t i = 0; i < 60; ++i) {
        WORD(ITEMS + ITEM * i + 0x418); WORD(ITEMS + ITEM * i + 0xA8); WORD(ITEMS + ITEM * i + 0x47C); WORD(PARTS + 0x100 * i + 0x1C); WORD(MODELS + MODEL * i + 0xC7C);
        WORD(BODIES + 0xAC * i + 8); WORD(BODIES + 0xAC * i + 0x5C); WORD(BODIES + 0xAC * i + 0x60); WORD(MODELS + MODEL * i + 0x1F54);
    }
    WORD(0x4AD1468); WORD(0x8782C2C); WORD(0x76218C8); WORD(0x8782C24);
    while (n < WORDS) to[n++] = 0;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x4AD1460) = ITEMS; MEM32(0x76218C0) = PLACES;
    for (uint32_t c = 0; c < cases; ++c) {
        MEM32(0x8782C24) = MODELS;
        MEM32(0x4AD1468) = cost ? 60 : below(9) ? below(61) : ~0u; MEM32(0x8782C2C) = cost ? 60 : below(9) ? below(61) : ~0u; MEM32(0x76218C8) = cost ? 20 : below(20);
        for (uint32_t i = 0; i < 61; ++i) {
            uint32_t item = ITEMS + ITEM * i, model = MODELS + MODEL * i, part = PARTS + 0x100 * i;
            MEM8(item) = cost ? below(4) == 0 : below(3); MEM32(item + 0xA8) = cost ? 0 : rnd(); MEM32(item + 0x47C) = below(3) ? rnd() : 0; MEM32(item + 0x414) = rnd(); MEM32(item + 0x418) = cost ? below(20) : below(20) - 2; MEM32(item + 0xA0) = rnd();
            MEM32(model + 0x20C) = below(3) ? 0 : below(4) ? below(99) : rnd(); MEM32(model + 0x17C) = rnd() & (below(3) ? ~0x40000u : ~0u); MEM32(model + 0xE20) = part; MEM32(model + 0xC7C) = rnd(); MEM32(model + 0x1F54) = rnd();
            MEM32(part + 0x14) = part + 0x20; MEM32(part + 0x1C) = below(8); for (int k = 0; k < 8; ++k) MEM32(part + 0x20 + 4 * k) = rnd();
        }
        for (int f = 0; f < 3; ++f) {
            nc_regs in, a, b;
            const char *why;
            uint32_t all, start = rnd();
            keep(before, 0);
            g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
            nc_save(&in);
            MEM32(SP) = 0xDEAD0000u; logged = 0; mix = start;
            if (f == 0) { BEGIN(0); sub_004029DC__lifted(); END(0); } else if (f == 1) { BEGIN(2); sub_00522750__lifted(); END(2); } else { BEGIN(4); sub_005608F0__lifted(); END(4); }
            nc_save(&a);
            all = logged; notes += all; memcpy(first_said, said, sizeof said);
            keep(after, 0); keep(before, 1);
            nc_load(&in);
            MEM32(SP) = 0xDEAD0000u; logged = 0; mix = start;
            if (f == 0) { BEGIN(1); sub_004029DC(); END(1); } else if (f == 1) { BEGIN(3); sub_00522750(); END(3); } else { BEGIN(5); sub_005608F0(); END(5); }
            nc_save(&b);
            a.eax = b.eax = 0;
            why = nc_differs(&a, &b);
            if (!why && (all != logged || memcmp(first_said, said, 4 * (all < 8000 ? all : 8000)))) why = "log";
            keep(before, 0);
            if (!why && memcmp(before, after, sizeof before)) why = "memory";
            if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
        }
    }
    printf("%u cases of 3, %u notes, %u mismatches\n", cases, notes, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("object_loops", HARNESS, NAMES, ["object_loops.c"], ["60 objects without a text", "60 objects, 15 with a body, none moved", "60 models"], cases=30000, cost_cases=500)
