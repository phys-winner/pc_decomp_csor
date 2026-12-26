"""android/native/node_path.c (0x425BD0) against the lifted body with everything it calls, aarch64 under qemu: paths of 0 to 8 nodes, times on
a node, past the end, negative; eased and plain nodes; angles more than half a turn apart. No caller reads eax."""
from native_case import run

NAMES = ["sub_004021A3"]
HARNESS = r"""
#include <math.h>
#define PATH 0x20000000u
#define TO (PATH + 0x3000u)
#define NODES (PATH + 0xF4u)
#define SP 0x90000u
void sub_004021A3(void);
void sub_004021A3__lifted(void);
static uint32_t reports;
void sub_0060E030(void) { reports += g_st[0] != g_st[0]; g_st[0] = sqrt(g_st[0]); g_esp += 4; }     /* _CIsqrt */
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
int main(int argc, char **argv) {
    enum { SIZE = 0x3100 };
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, eased = 0, late = 0, missing = 0;
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x88633F4) = 1;                                   /* the CRT found SSE2 */
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t count = cost ? 5 : below(10) ? 1 + below(8) : 0, arguments[8];
        unsigned odd = cost ? 0 : c % 3 ? 0 : c % 2 ? 200 : 20;
        float stretch = cost || below(3) == 0 ? 1.0f : below(20) ? 0.25f + (float)below(100) * 0.05f : coordinate(odd), whole = 0.0f, time;
        int plain = !cost && below(3) == 0;
        for (uint32_t i = 0; i < 0x300; i += 4) put(PATH + i, coordinate(odd));
        for (uint32_t i = 0; i < 128; i += 4) MEM32(TO + i) = rnd();
        for (uint32_t i = 0; i < 10; ++i) {
            uint32_t n = NODES + 92 * i;
            if (n + 92 > PATH + 0x300) for (uint32_t k = 0; k < 92; k += 4) put(n + k, coordinate(odd));
            float takes = plain ? (float)(1 + below(4)) : 0.1f + (float)below(5000) * 0.001f;
            put(n + 12, (float)((int)below(6284) - 3142) * 0.001f); put(n + 16, (float)((int)below(6284) - 3142) * 0.001f);
            if (below(8) == 0) MEM32(n + 12) = bits_of(below(2) ? 3.1415927410125732f : -3.1415927410125732f);
            if (below(8) == 0) MEM32(n + 16) = bits_of(below(2) ? 3.1415927410125732f : 0.0f);
            put(n + 20, takes);
            put(n + 28, (float)below(101) * 0.01f);
            put(n + 32, cost ? (float)(c & 1) : below(2) ? 0.0f : below(3) ? 1.0f : coordinate(odd));
            put(n + 84, plain ? (float)(1 + below(4)) : 0.01f + (float)below(3000) * 0.01f);
            if (below(3)) for (uint32_t k = 0; k < 9; ++k) put(n + 48 + 4 * k, (float)((int)below(2001) - 1000) * 0.001f);
            if (i < count) whole += takes;
        }
        int still = !cost && below(6) == 0;                /* a path that takes no time */
        if (still) { whole = 0.0f; for (uint32_t i = 0; i < 10; ++i) if (below(8)) put(NODES + 92 * i + 20, 0.0f); if (below(2)) put(NODES + 84, 0.0f); }
        MEM32(PATH + 0xEC) = count;
        put(PATH + 0x17F4, below(9) ? whole * stretch : 1.0f + (float)below(10));
        time = plain ? (float)below(12) * stretch : below(12) == 0 ? -(float)below(100) * 0.01f : whole * stretch * (float)below(1000) * (below(4) ? 0.001f : 0.004f);
        late += time > whole * stretch;
        for (int i = 0; i < 3; ++i) arguments[1 + i] = bits_of(below(3) ? coordinate(odd) : 0.0f);
        arguments[0] = 0xDEAD0000u; arguments[4] = bits_of(below(300) ? time : coordinate(3) * 1e12f); arguments[5] = cost || below(20) ? TO : PATH + 4 * below(0x700); arguments[6] = bits_of(stretch); arguments[7] = rnd();
        g_eax = rnd(); g_ecx = PATH; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        reports = 0;
        memcpy(before, GPTR(PATH), SIZE);
        if (cost && (c & 1)) { BEGIN(2); sub_004021A3__lifted(); END(2); } else { BEGIN(0); sub_004021A3__lifted(); END(0); }
        nc_save(&a);
        uint32_t reported = reports;
        missing += reported != 0;
        reports = 0;
        memcpy(want, GPTR(PATH), SIZE); memcpy(GPTR(PATH), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        if (cost && (c & 1)) { BEGIN(3); sub_004021A3(); END(3); } else { BEGIN(1); sub_004021A3(); END(1); }
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && reported != reports) why = "errors of the square root";
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(PATH + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(PATH + i), w); } }
        if (why && ++bad < 9) printf("case %u: %s, %u nodes\n", c, why, count);
    }
    printf("%u cases, %u past the end, %u without a number, %u mismatches\n", cases, late, missing, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("node_path", HARNESS, NAMES, ["node_path.c"], ["a time on 5 nodes", "with eased nodes"], cases=100000, cost_cases=2000,
        plain=["sub_00409728", "sub_0040A3D5", "sub_0060E4A0", "sub_00402F36", "sub_004035D0", "sub_004087F6", "sub_00406E8D", "sub_0040457A", "sub_0040199C"])
