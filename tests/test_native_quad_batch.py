"""android/native/quad_batch.c (0x4A33F0, 0x474EC0) against the lifted bodies, aarch64 under an emulator. Drawing the batch and starting a new
one are stand-ins that log their registers; lists that are full grow through a stand-in that moves them."""
from native_case import run

NAMES = ["sub_004076CB", "sub_004039D6"]
HARNESS = r"""
#define WORLD 0x20000000u
#define WORLD_END 0x20200000u
#define SELF 0x20000000u
#define SP 0x90000u
#define LISTS 0x6D9740u
#define LISTS_END 0x6D97C0u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t said[64], logged, moved;
static void note(uint32_t v) { if (logged < 64) said[logged] = v; ++logged; }
void sub_00404E03(void) { note(1); note(g_ecx); note(g_esp); note(MEM32(0x6D9768)); g_eax = g_ecx = g_edx = 77; g_esp += 4; }
void sub_004046E2(void) {
    note(2); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4));
    for (uint32_t l = LISTS; l < LISTS_END; l += 16) MEM32(l + 8) = 0;
    g_eax = g_ecx = g_edx = 78; g_esp += 8;
}
static void resize(uint32_t size) {
    uint32_t list = g_ecx, count = MEM32(g_esp + 4), to = WORLD + 0x180000u + 0x4000u * (moved++ & 15), old = MEM32(list + 4);
    note(3); note(list); note(count);
    for (uint32_t i = 0; i < size * (old < count ? old : count) && i < 0x4000u; i += 4) MEM32(to + i) = MEM32(MEM32(list) + i);
    MEM32(list) = to; MEM32(list + 4) = MEM32(list + 8) = count;
    g_eax = to; g_ecx = g_edx = 79; g_esp += 12;
}
void sub_0040B442(void) { resize(12); }
void sub_004068F2(void) { resize(8); }
void sub_00402D47(void) { resize(4); }
int main(int argc, char **argv) {
    static const uint32_t lists[4] = {0x6D9740, 0x6D9750, 0x6D9760, 0x6D97B0}, sizes[4] = {4, 4, 12, 8};
    static uint8_t before[0x4000 * 5], want[0x4000 * 5];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, drawn = 0, grew = 0, first_said[64];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t i = WORLD; i < WORLD_END; i += 4) MEM32(i) = rnd() & 0x7F7FFFFF;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[9] = {0xDEAD0000u}, state[32], after[32], all, full = !cost && below(12) == 0;
        moved = 0;
        for (int l = 0; l < 4; ++l) {
            uint32_t count = below(100), capacity = cost || below(5) ? 200 : count + below(9) + !count;
            MEM32(lists[l]) = WORLD + 0x10000u + 0x4000u * (uint32_t)l; MEM32(lists[l] + 4) = capacity; MEM32(lists[l] + 8) = count;
        }
        if (full) { MEM32(0x6D9768) = 0xFA00 - 8 + below(12); MEM32(0x6D9764) = 0x10000; MEM32(0x6D9760) = WORLD + 0x20000u; }      /* 750 kB, stays inside the world */
        MEM32(0x6D972C) = cost ? 2 : 7 + below(5);
        MEM32(SELF + 4) = rnd();
        for (int i = 1; i < 9; ++i) arguments[i] = bits_of(coordinate(9));
        if (f) for (int i = 1; i < 5; ++i) arguments[i] = rnd();
        g_eax = rnd(); g_ecx = f ? lists[0] : SELF; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        uint32_t at = full ? WORLD + 0x20000u + 12 * MEM32(0x6D9768) - 64 : 0;
        uint8_t near_end[256], near_want[256];
        memcpy(before, GPTR(WORLD + 0x10000u), sizeof before); memcpy(state, GPTR(LISTS), sizeof state);
        if (full) memcpy(near_end, GPTR(at), 256);
        logged = 0;
        if (f) { BEGIN(2); sub_004039D6__lifted(); END(2); } else { BEGIN(0); sub_004076CB__lifted(); END(0); }
        nc_save(&a);
        all = logged; memcpy(first_said, said, sizeof said);
        for (uint32_t i = 0; i < all && i < 64; ++i) if (!f && said[i] == 1 && i == 0) ++drawn;
        grew += moved != 0; 
        static uint8_t grown[0x4000 * 16];
        memcpy(want, GPTR(WORLD + 0x10000u), sizeof want); memcpy(after, GPTR(LISTS), sizeof after); memcpy(grown, GPTR(WORLD + 0x180000u), moved ? sizeof grown : 0);
        if (full) memcpy(near_want, GPTR(at), 256);
        uint32_t times = moved;
        memcpy(GPTR(WORLD + 0x10000u), before, sizeof before); memcpy(GPTR(LISTS), state, sizeof state);
        if (full) memcpy(GPTR(at), near_end, 256);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        logged = 0; moved = 0;
        if (f) { BEGIN(3); sub_004039D6(); END(3); } else { BEGIN(1); sub_004076CB(); END(1); }
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first_said, said, 4 * (all < 64 ? all : 64)))) why = "log";
        if (!why && memcmp(after, GPTR(LISTS), sizeof after)) why = "lists";
        if (!why && memcmp(want, GPTR(WORLD + 0x10000u), sizeof want))
            for (uint32_t i = 0; i < sizeof want && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (w != MEM32(WORLD + 0x10000u + i) && !same_float(w, MEM32(WORLD + 0x10000u + i))) { why = "data"; printf("+%x: %x, lifted %x\n", i, MEM32(WORLD + 0x10000u + i), w); } }
        if (!why && full) for (int i = 0; i < 64 && !why; ++i) { uint32_t w; memcpy(&w, near_want + 4 * i, 4); if (!same_float(w, MEM32(at + 4 * i)) && w != MEM32(at + 4 * i)) why = "end of the full list"; }
        if (!why && times) for (uint32_t i = 0; i < sizeof grown && !why; i += 4) { uint32_t w; memcpy(&w, grown + i, 4); if (w != MEM32(WORLD + 0x180000u + i) && !same_float(w, MEM32(WORLD + 0x180000u + i))) why = "grown list"; }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 2, %u drew the batch, %u with a list that grew, %u mismatches\n", cases, drawn, grew, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("quad_batch", HARNESS, NAMES, ["quad_batch.c"], ["a rectangle (its indices native in both)", "two triangles"], cases=8000, cost_cases=1000,
        plain=["sub_004044C6", "sub_00408FE9", "sub_00405560", "sub_0040B145"])
