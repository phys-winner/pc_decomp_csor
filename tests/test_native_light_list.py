"""android/native/light_list.c (body 0x4FB5E0) against the lifted body with its callees, aarch64 under qemu.

Compared: all batches, the two counters, eax, esp, the callee-saved registers and the x87 stack."""
from native_case import run

HARNESS = r"""
#define LIST 0x100000u
#define BATCHES 0x101000u
#define NODES 0x110000u
#define INSTANCES 0x120000u
#define PARTS 0x140000u
#define LIGHTS 0x160000u
#define SP 0x90000u
#define MOST 60
void sub_00407900(void);
void sub_00407900__lifted(void);
static uint32_t own;
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }          /* _CIsqrt */
void sub_00409110(void) { g_eax = own; g_ecx = g_edx = 0x1111; g_esp += 4; }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static void vectors(uint32_t at, int n, unsigned odd) { for (int i = 0; i < n; ++i) put(at + 4 * i, coordinate(odd)); }
static void box(uint32_t at, unsigned odd) {
    vectors(at, 6, odd);
    if (below(8)) for (int i = 0; i < 3; ++i) put(at + 12 + 4 * i, float_of(MEM32(at + 4 * i)) + fabsf(coordinate(0)));
}
static uint32_t count;
static void scene(unsigned odd) {
    uint32_t light = below(4);
    count = below(10) ? 1 + below(MOST) : 0;
    MEM32(LIST) = BATCHES; MEM32(LIST + 4) = rnd(); MEM32(LIST + 8) = below(30) ? count : 0u - below(3);
    MEM32(0x6BAF14u) = LIGHTS; MEM32(0x6BAFD4u) = light; MEM32(0x76218B0u) = NODES; MEM32(0x76218C0u) = INSTANCES;
    for (int i = 0; i < 3; ++i) put(0x6D9068u + 4 * i, 0.0f);
    vectors(0x6D69E0u, 3, odd);
    light = LIGHTS + light * 264;
    vectors(light, 3, odd);
    put(light + 0x54, below(3) ? (float)below(200) : coordinate(odd));
    MEM32(light + 0x8C) = (rnd() & ~4u) | (below(10) == 0 ? 4 : 0);
    MEM32(0x877C6F8u) = rnd(); MEM32(0x877C6FCu) = rnd();
    for (uint32_t i = 0; i < 8; ++i) {
        uint32_t n = NODES + i * 200, in = INSTANCES + i * 1380;
        MEM32(n + 0x40) = below(8); MEM32(n + 0x44) = below(8); MEM32(n + 0x4C) = rnd();
        vectors(in + 0xEC, 3, odd); MEM32(in + 0x238) = PARTS + i * 8 * 616;
    }
    for (uint32_t i = 0; i < 64; ++i) {
        uint32_t p = PARTS + i * 616;
        vectors(p + 0x150, 3, odd);
        for (int k = 0; k < 9; ++k) put(p + 0x18C + 4 * k, below(3) ? (k % 4 ? 0.0f : 1.0f) : coordinate(odd) * 0.01f);
        box(p + 0x220, odd);
    }
    own = below(2) ? 0 : PARTS + below(64) * 616;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t b = BATCHES + i * 0x6C;
        for (int k = 0; k < 0x6C; k += 4) MEM32(b + k) = rnd();
        box(b + 0x10, odd);
        MEM32(b + 0x4C) = below(8); MEM32(b + 0x50) = below(5) == 0;
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, seen = 0, batches = 0;
    static uint32_t before[MOST * 27], want[MOST * 27];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t counters[4], groups = below(2) | rnd() << 8;
        scene(cost || c % 3 ? 0 : 60);
        if (cost) MEM32(LIST + 8) = count = 20;
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = LIST; MEM32(SP + 8) = groups;
        nc_save(&in);
        memcpy(before, GPTR(BATCHES), count * 0x6C);
        counters[0] = MEM32(0x877C6F8u); counters[1] = MEM32(0x877C6FCu);
        if (cost) BEGIN(0);
        sub_00407900__lifted();
        if (cost) END(0);
        nc_save(&a);
        memcpy(want, GPTR(BATCHES), count * 0x6C);
        memcpy(GPTR(BATCHES), before, count * 0x6C);
        counters[2] = MEM32(0x877C6F8u); counters[3] = MEM32(0x877C6FCu);
        MEM32(0x877C6F8u) = counters[0]; MEM32(0x877C6FCu) = counters[1];
        nc_load(&in);
        MEM32(SP + 4) = LIST; MEM32(SP + 8) = groups;
        if (cost) BEGIN(1);
        sub_00407900();
        if (cost) END(1);
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (counters[2] != MEM32(0x877C6F8u) || counters[3] != MEM32(0x877C6FCu)) why = "counters";
        for (uint32_t i = 0; i < count * 27 && !why; ++i) if (!same_float(want[i], MEM32(BATCHES + i * 4))) {
            why = "batches";
            printf("batch %u +%x: %08x, lifted %08x\n", i / 27, i % 27 * 4, MEM32(BATCHES + i * 4), want[i]);
        }
        seen += a.eax; batches += count;
        if (why && ++bad < 6) printf("case %u: %s, %u batches\n", c, why, count);
    }
    printf("%u cases, %u batches, %u reached, %u mismatches\n", cases, batches, seen, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("light_list", HARNESS, ["sub_00407900"], ["light_list.c"], ["20 batches"], cases=40000,
        plain=["sub_004037AB", "sub_004077DE", "sub_00407270", "sub_00407EF0", "sub_0040AF47", "sub_00408FA3"])
