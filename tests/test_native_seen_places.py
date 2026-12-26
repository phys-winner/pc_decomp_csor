"""android/native/seen_places.c (0x508D40) against the lifted body, aarch64 under an emulator. The walk through the portals (0x508310, native
of its own) is a stand-in: it logs its arguments and appends places to the queue, some of them outside, marks them and moves the arrays."""
from native_case import run

NAMES = ["sub_00508D40"]
HARNESS = r"""
#define WALKER 0x20000000u
#define SPHERE 0x20000200u
#define VOLUME 0x20000300u
#define PLACE_AT 0x20001000u
#define QUEUE 0x20040000u
#define SEEN_LIST 0x20060000u
#define MORE 0x20080000u
#define WORLD_END 0x20090000u
#define SP 0x90000u
#define PLACE 0x564u
#define ITEM 0x74u
void sub_00508D40(void); void sub_00508D40__lifted(void);
static uint32_t calls[400][8], called, salt, places, grown;
static int cost, wild;
void sub_0040896D(void) {
    uint32_t *c = calls[called++ % 400], self = g_ecx, place = MEM32(g_esp + 4), volume = MEM32(g_esp + 8), depth = MEM32(g_esp + 12), h = (place * 2654435761u ^ salt ^ called * 77u) >> 7;
    if (!cost) { c[0] = self; c[1] = g_esp; c[2] = place; c[3] = volume; c[4] = depth; c[5] = MEM32(self + 0x54); c[6] = MEM32(self + 0x30); c[7] = MEM32(self + 0x44); }
    for (uint32_t i = 0, n = cost ? 8 : h % 9; i < n && MEM32(self + 0x54) < 300; ++i) {
        uint32_t p = (place + (i ? h / 9 + 5 * i : 0)) % places, at = MEM32(self + 0x4C) + ITEM * MEM32(self + 0x54)++;
        for (uint32_t k = 0; k < ITEM; k += 4) MEM32(at + k) = bits_of((float)(int)(h * (k + 3) >> 9) * 0.25f);
        MEM32(at + 4) = p; MEM32(at + 8) = depth + (wild && h % 5 == 0 ? -3 : (int)i);
        MEM32(PLACE_AT + PLACE * p + 0x54) |= 0x100000u;
    }
    g_eax = h; g_ecx = g_edx = salt;
    g_esp += 16;
}
/* resize of an array {pointer, capacity, count} to new memory */
void sub_00403BF7(void) {
    uint32_t list = g_ecx, count = MEM32(g_esp + 4), to = MORE + (grown++ & 1) * 0x8000u, old = MEM32(list + 4);
    for (uint32_t i = 0; i < ITEM * (old < count ? old : count); i += 4) MEM32(to + i) = MEM32(MEM32(list) + i);
    MEM32(list) = to; MEM32(list + 4) = MEM32(list + 8) = count;
    g_eax = to; g_ecx = g_edx = salt;
    g_esp += 12;
}
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
int main(int argc, char **argv) {
    static uint8_t before[WORLD_END - WALKER], want[WORLD_END - WALKER];
    static uint32_t said[400][8];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, walks = 0, listed = 0, grew = 0;
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t i = WALKER; i < WORLD_END; i += 4) MEM32(i) = bits_of(coordinate(0));
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why = NULL;
        unsigned odd = below(6) ? 0 : 9;
        uint32_t arguments[4] = {0xDEAD0000u, 0, SPHERE, SPHERE + 16}, all;
        places = cost ? 40 : 1 + below(40); wild = below(8) == 0; salt = rnd();
        for (uint32_t i = 0; i < 0x100; i += 4) MEM32(WALKER + i) = rnd();
        MEM32(0x76218C0u) = PLACE_AT; MEM32(0x76218C8u) = places;
        MEM8(WALKER + 0x14) = below(2);
        MEM32(WALKER + 0x4C) = QUEUE; MEM32(WALKER + 0x50) = 400;
        MEM32(WALKER + 4) = SEEN_LIST; MEM32(WALKER + 8) = cost ? 64 : 1 + below(below(2) ? 8 : 60);
        MEM32(WALKER + 0x48) = below(2) ? VOLUME : 0;
        for (int i = 0; i < 24; ++i) put(VOLUME + 4 * i, i % 4 == 3 ? fabsf(coordinate(0)) * (below(3) ? -1 : 1) : coordinate(odd) * 0.01f);
        put(SPHERE, below(8) ? (float)below(400) : coordinate(odd));
        for (int i = 1; i < 8; ++i) put(SPHERE + 4 * i, coordinate(odd));
        for (uint32_t p = 0; p < places; ++p) {
            uint32_t at = PLACE_AT + PLACE * p;
            MEM32(at + 0x54) = rnd() & ~4u; if (below(cost ? 40 : 5) == 0) MEM32(at + 0x54) |= 4;
            for (int i = 0; i < 3; ++i) { float low = coordinate(odd); put(at + 0x74 + 4 * i, low); put(at + 0x80 + 4 * i, low + (float)below(200)); put(at + 0xEC + 4 * i, coordinate(odd) * 0.5f); }
            MEM32(at + 0x20C) = rnd(); MEM32(at + 0x248) = rnd(); MEM32(at + 0x250) = below(3) - 1u;
        }
        arguments[1] = !cost && below(30) == 0 ? (uint32_t)-1 - below(3) : below(places);
        g_eax = rnd(); g_ecx = WALKER; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        memcpy(before, GPTR(WALKER), sizeof before);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        called = grown = 0;
        BEGIN(0); sub_00508D40__lifted(); END(0);
        nc_save(&a);
        all = called; walks += all; listed += a.eax; grew += grown != 0;
        memcpy(said, calls, sizeof said);
        memcpy(want, GPTR(WALKER), sizeof want); memcpy(GPTR(WALKER), before, sizeof before);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        called = grown = 0;
        BEGIN(1); sub_00508D40(); END(1);
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (!why && (all != called || memcmp(said, calls, 32 * (all < 400 ? all : 400)))) why = "walks";
        if (!why && memcmp(want, GPTR(WALKER), sizeof want))
            for (uint32_t i = 0; i < sizeof want && !why; i += 4) {
                uint32_t w;
                memcpy(&w, want + i, 4);
                if (w != MEM32(WALKER + i) && !(i >= SEEN_LIST - WALKER && same_float(w, MEM32(WALKER + i)))) { why = "memory"; printf("%x: %x, lifted %x\n", WALKER + i, MEM32(WALKER + i), w); }
            }
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u walks, %u places listed, list grew in %u, %u mismatches\n", cases, walks, listed, grew, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("seen_places", HARNESS, NAMES, ["seen_places.c"], ["40 places, 8 seen"], cases=12000, cost_cases=1000,
        plain=["sub_00402B12", "sub_004085D0", "sub_004049E9", "sub_00407EF0", "sub_00409C55", "sub_00408FA3", "sub_00408E2C"])
