"""android/native/small_leaves.c (0x418770, 0x421200, 0x43DCC0, 0x5ADAD0, 0x551840, 0x538750, 0x452820) against the lifted bodies,
aarch64 under qemu. The clock of the harness goes the same way for both (the counter clock has its own test, test_native_counter_clock.py). eax is compared where callers read it: 0x421200, 0x43DCC0,
0x5ADAD0. 0x5ADAD0 also gets names with the high bit set and names that only differ in the last character."""
from native_case import run

NAMES = ["sub_0040730B", "sub_00403F94", "sub_00404E08", "sub_00409A9D", "sub_00551840", "sub_00538750", "sub_00405925"]
HARNESS = r"""
#include <math.h>
#define WORLD 0x20000000u
#define BODIES (WORLD + 0x1000u)
#define END_OF_WORLD (BODIES + 8076u * 3)
#define SP 0x90000u
#define NAME_TABLE 0x87C1998u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static void run_one(int which, int cost) {
    switch (which) {
""" + "".join(f"    case {2 * i + k}: if (cost) BEGIN({2 * i + k}); {n + ('' if k else '__lifted')}(); if (cost) END({2 * i + k}); break;\n" for i, n in enumerate(NAMES) for k in (0, 1)) + r"""
    }
}
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; } /* _CIsqrt */
static uint64_t clock_now, clock_step;
static uint32_t grown;
uint64_t void_performance_counter(void) { return clock_now += clock_step; }
static void counter(void) { uint64_t t = void_performance_counter(); memcpy(GPTR(MEM32(g_esp + 4)), &t, 8); g_eax = 1; g_ecx = g_edx = 77; g_esp += 8; }
static void frequency(void) { MEM32(MEM32(g_esp + 4)) = 10000000; MEM32(MEM32(g_esp + 4) + 4) = 0; g_eax = 1; g_ecx = g_edx = 78; g_esp += 8; }
void sub_004029F0(void) { ++grown; MEM32(g_ecx + 4) = MEM32(g_esp + 4); g_esp += 12; }
static void allocate(void) { ++grown; g_eax = WORLD + 0x800; g_esp += 16; }
static void size_of(void) { ++grown; g_eax = 0x400; g_esp += 16; }
static recomp_func_t resolve(uint32_t va) {
    return va == 0x100u ? counter : va == 0x104u ? frequency : va == 0x108u ? allocate : va == 0x10Cu ? size_of : NULL; }
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
static float number(unsigned odd) { return below(3) ? coordinate(odd) : (float)below(3) - 1.0f; }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, found = 0, asleep = 0;
    enum { SIZE = END_OF_WORLD - WORLD, KINDS = 7 };
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    MEM32(IMPORT_COUNTER) = 0x100; MEM32(IMPORT_FREQUENCY) = 0x104; MEM32(IMPORT_ALLOCATE) = 0x108; MEM32(IMPORT_SIZE) = 0x10C;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(0x87E5998) = 300;
    for (uint32_t i = 0; i < 300; ++i) {
        char name[32]; int n = 3 + (int)below(28);
        for (int k = 0; k < n; ++k) name[k] = "abcde_xyz\xC4"[below(k < 2 ? 3 : 10)];
        name[n] = 0;
        if (i && below(4) == 0) { memcpy(name, GPTR(NAME_TABLE + 32 * below(i)), 32); name[strlen(name) - 1] ^= 1; }
        memcpy(GPTR(NAME_TABLE + 32 * i), name, 32);
    }
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < KINDS; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[3] = {0xDEAD0000u, rnd(), rnd()}, globals[4], grown_a;
        uint64_t start = (uint64_t)rnd() << 8;
        unsigned odd = cost ? 0 : below(3) ? 0 : 60;
        if (c % 16 == 0 || f != 4) for (uint32_t i = 0; i < 0x1000; i += 4) MEM32(WORLD + i) = below(3) ? bits_of(number(odd)) : rnd();
        if (c % 16 == 0 && f == 0) for (uint32_t i = 0x1000; i < SIZE; i += 4) MEM32(WORLD + i) = below(3) ? bits_of(number(odd)) : rnd();
        g_eax = rnd(); g_ecx = WORLD; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(0x87E5998) = 300;
        switch (f) {
        case 1: arguments[1] = cost || below(4) ? WORLD + 64 : WORLD + 4 * below(20); break;
        case 2: MEM32(WORLD) = WORLD + 0x100; MEM32(WORLD + 4) = cost ? 50 : below(6) ? below(40) : 0; MEM32(WORLD + 8) = cost ? 3 : below(40); arguments[1] = WORLD + 0x400; break;
        case 3: arguments[1] = WORLD + 0x20; memcpy(GPTR(WORLD + 0x20), GPTR(NAME_TABLE + 32 * (cost ? 200 : below(320))), 32);
            if (!cost && below(4) == 0) MEM8(WORLD + 0x20 + below(12)) = (uint8_t)"a\0bz\xC4"[below(5)];
            if (!cost && below(9) == 0) MEM32(0x87E5998) = below(3) - 1u; break;
        case 4: MEM32(0x8782C24) = BODIES; MEM32(0x8782C2C) = cost ? 3 : below(5) - 1u; if (MEM32(0x8782C2C) == 3 && !cost && below(2)) MEM32(0x8782C2C) = 2; break;
        case 5: {
            uint32_t body = BODIES + 8076 * below(3), state = WORLD + 0x40;
            MEM32(body + 0x1F88) = state; arguments[1] = body; arguments[2] = bits_of(below(9) ? (float)below(100) * 0.01f : number(60));
            MEM32(body + 0x17C) = rnd(); MEM8(body + 0xD0) = (uint8_t)rnd(); MEM32(state + 0x50) = below(4) ? below(32) : rnd(); MEM32(state) = rnd();
            put(body + 12, number(odd)); put(body + 16, below(5) ? number(odd) : float_of(MEM32(body + 12))); put(state + 0x54, below(5) || cost ? fabsf(number(odd)) : number(odd)); put(0x8781074, below(3) ? 0.0f : number(odd));
            for (int i = 0; i < 3; ++i) { float at = number(odd) * 5.0f; put(0x8781080 + 4 * i, at); put(state + 0x44 + 4 * i, below(8) ? at + (float)below(1000) - 500.0f : number(odd)); }
            if (!cost && below(9) == 0) for (int i = 0; i < 3; ++i) { put(0x8781080 + 4 * i, i ? 0.0f : 768.0f); put(state + 0x44 + 4 * i, 0.0f); }
            put(state + 0x14, number(odd)); put(state + 0x18, below(3) ? (float)below(100) * 0.01f : number(odd));
            break; }
        case 6: MEM32(WORLD + 0x20) = below(3) ? 1 + below(9) : below(2) ? 0 : ~0u; MEM32(WORLD) = below(9) || cost ? 10000000 : rnd(); MEM32(WORLD + 4) = 0; memcpy(GPTR(WORLD + 16), &start, 8); if (cost) MEM32(WORLD + 0x20) = c & 1; break;
        default: break;
        }
        clock_step = below(3) ? below(100000) : ((uint64_t)rnd() << 10) + rnd();
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        memcpy(before, GPTR(WORLD), SIZE);
        clock_now = start; grown = 0;
        run_one(2 * f, cost);
        nc_save(&a);
        grown_a = grown; grown = 0;
        memcpy(want, GPTR(WORLD), SIZE); memcpy(GPTR(WORLD), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        clock_now = start;
        run_one(2 * f + 1, cost);
        nc_save(&b);
        if (f == 3) found += a.eax != 0;
        if (f == 5) asleep += !memcmp(before, want, SIZE);
        if (f == 0 || f >= 4) a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && grown_a != grown) why = "calls";
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(WORLD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(WORLD + i), w); } }
        if (why && ++bad < 9) printf("case %u of %d: %s\n", c, f, why);
    }
    printf("%u cases of 7, %u names found, %u bodies without a change, %u mismatches\n", cases, found, asleep, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    import re
    from native_case import ROOT
    # the import slots, from the lifted bodies
    text = "".join(p.read_text(encoding="utf-8", errors="replace") for p in (ROOT / "generated/cryostasis").glob("functions_00[01]*.c"))
    def slots(symbol):
        body = text[text.index(f"void {symbol}(void) {{"):]
        return re.findall(r"RECOMP_ICALL\(MEM32\((0x[0-9A-F]+)u?\)\)", body[:body.index("\n}\n")])
    watch, append = slots("sub_00405925"), slots("sub_00404E08")
    defines = [f"-DIMPORT_COUNTER={watch[0]}u", f"-DIMPORT_FREQUENCY={watch[1]}u", f"-DIMPORT_ALLOCATE={append[0]}u", f"-DIMPORT_SIZE={append[1]}u", "-DFAST_WATCH=0"]
    run("small_leaves", HARNESS, NAMES, ["small_leaves.c"], ["length", "3x3 copy", "append", "variable number 200", "3 bodies kept", "state of a body", "stopwatch"], cases=60000, cost_cases=1000, defines=defines, plain=["sub_00408E18", "sub_0040369D"])
