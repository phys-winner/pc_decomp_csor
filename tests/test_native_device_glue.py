"""android/native/device_glue.c (0x44C2A0) against the lifted body, aarch64 under an emulator. The methods of the
objects are stand-ins that log the object and the arguments, return other objects and change flags of the device now and then."""
from native_case import run

NAMES = ["sub_0040AB8C"]
HARNESS = r"""
#define WORLD 0x20000000u
#define DEVICE WORLD
#define PARTS (WORLD + 0x1000u)
#define OBJECTS (WORLD + 0x2000u)
#define TABLE (WORLD + 0x3000u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t logged, kept[4000], mix;
static int calm;
static void note(uint32_t a) { if (logged < 4000) kept[logged] = a; ++logged; mix = (mix ^ a) * 16777619u; mix ^= mix >> 13; }
static void done(int n) { g_esp += 4 + 4 * (uint32_t)n; g_eax = OBJECTS + 16 * (mix & 63); g_ecx = g_edx = mix; }
static void unrest(void) { if (!calm && mix % 5 == 0) MEM8(DEVICE + (mix & 256 ? 0x184 : 0x190)) ^= 1; if (!calm && mix % 7 == 0) MEM32(DEVICE + 0x188) = mix & 512 ? 0 : PARTS + 0x40 * (mix >> 12 & 7); }
#define METHOD(name, code, in_ecx, n) static void name(void) { note(code); note(in_ecx ? g_ecx : 0); for (int i = 1; i <= n; ++i) note(MEM32(g_esp + 4 * i)); if (in_ecx) unrest(); done(n); }
METHOD(set_layout, 1, 1, 1)
METHOD(set_vertices, 2, 1, 2)
METHOD(set_second, 3, 1, 2)
METHOD(set_indices, 4, 1, 1)
static recomp_func_t of_object(uint32_t va) {
    static recomp_func_t all[] = {set_layout, set_vertices, set_second, set_indices};
    return va >= 0x1000u && va < 0x1004u ? all[va - 0x1000u] : NULL;
}
static void call(int which, int cost) {
    switch (which) {
""" + "".join(f"    case {2 * i + k}: if (cost) BEGIN({2 * i + k}); {n + ('' if k else '__lifted')}(); if (cost) END({2 * i + k}); break;\n" for i, n in enumerate(NAMES) for k in (0, 1)) + r"""
    }
}
int main(int argc, char **argv) {
    static const uint32_t methods[] = {0x154, 0x1A4, 0x1A8, 0x1AC};
    static uint8_t before[0x800], want[0x800];
    static uint32_t said[4000];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, calls = 0;
    int cost = calm = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = of_object;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (int i = 0; i < 4; ++i) MEM32(TABLE + methods[i]) = 0x1000u + (uint32_t)i;
    for (uint32_t i = 0; i < 64; ++i) MEM32(OBJECTS + 16 * i) = TABLE;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 1; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[4] = {0xDEAD0000u, below(2) ? 0 : rnd(), 0, 0}, first;
        for (uint32_t i = 0; i < 0x200; i += 4) MEM32(PARTS + i) = rnd();
        for (uint32_t i = 0; i < 0x800; i += 4) MEM32(DEVICE + i) = rnd();
        MEM32(DEVICE) = TABLE;
        if (f == 0) {
            uint32_t part = PARTS + 0x40 * below(8), count = below(12);
            MEM32(DEVICE + 0x178) = part; MEM32(DEVICE + 0x180) = below(2) ? rnd() : 0; MEM32(DEVICE + 0x188) = below(2) ? PARTS + 0x40 * below(8) : 0;
            MEM8(DEVICE + 0x17C) = cost ? 1 : below(2) * (1 + below(255)); MEM8(DEVICE + 0x184) = cost ? 1 : below(2); MEM8(DEVICE + 0x190) = cost ? 0 : below(2);
            MEM32(DEVICE + 0x160) = cost ? 5 : count;
            for (uint32_t i = 0; i < 12; ++i) MEM32(DEVICE + 0x64 + 8 * i) = below(3) ? rnd() & 0x1FFFF : (MEM32(part) & 0x1FF7F) | (below(2) ? 0x1F000 : 0) | (below(2) ? 0x40 : 0);
        }
        g_eax = rnd(); g_ecx = DEVICE; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        memcpy(before, GPTR(DEVICE), sizeof before);
        first = mix = rnd(); logged = 0;
        call(2 * f, cost);
        nc_save(&a);
        uint32_t all = logged;
        calls += all;
        memcpy(said, kept, sizeof said);
        memcpy(want, GPTR(DEVICE), sizeof want); memcpy(GPTR(DEVICE), before, sizeof before);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        logged = 0; mix = first;
        call(2 * f + 1, cost);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(said, kept, 4 * (all < 4000 ? all : 4000)))) why = "log";
        if (!why && memcmp(want, GPTR(DEVICE), sizeof want)) why = "device";
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases, %u notes, %u mismatches\n", cases, calls, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("device_glue", HARNESS, NAMES, ["device_glue.c"], ["new layout and indices"], cases=50000, cost_cases=1000,
        plain=["sub_00404660", "sub_00406E1A"])
