"""android/native/crt_small.c (0x60EA60, 0x60E4A0, 0x615994) against the lifted bodies, aarch64 under an emulator: the right cookie (a wrong one ends
the program), numbers of every size with the edges of 32 and 64 bits, NaN and infinity, with and without SSE2, and blocks of 256 to 3255 bytes at every alignment."""
from native_case import run

NAMES = ["sub_0060EA60", "sub_0060E4A0", "sub_00615994"]
HARNESS = r"""
#define BLOCK 0x20000000u
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
uint16_t g_seg_cs, g_seg_ds, g_seg_es, g_seg_fs, g_seg_gs, g_seg_ss;     /* the report of a broken cookie stores them */
static double number(void) {
    static const double edges[12] = {0.0, 2147483647.0, 2147483648.0, -2147483648.0, -2147483649.0, 2147483647.5, -2147483648.5, 4294967296.0, 9.3e18, INFINITY, -INFINITY, NAN};
    uint64_t bits = (uint64_t)rnd() << 32 | rnd();
    double d;
    switch (below(5)) {
    case 0: return edges[below(12)];
    case 1: memcpy(&d, &bits, 8); return d;
    case 2: return (double)(int32_t)rnd() + (double)below(1000) * 0.001;
    default: return ((double)below(200000) - 100000.0) * 0.01;
    }
}
int main(int argc, char **argv) {
    static uint8_t before[4096], after[4096];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x6C32A0) = 0xBB40E64E;
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[4] = {0xDEAD0000u, BLOCK + 64 + (cost ? 0 : below(64)), 0, cost ? 1024 : 256 + below(below(3) ? 40 : 3000)};
        double x = cost ? 1234.5 : number();
        if (f == 2) for (uint32_t i = 0; i < 4096; i += 4) MEM32(BLOCK + i) = rnd();
        MEM32(0x88633F4) = cost || f == 2 || below(5) != 0;
        g_eax = rnd(); g_ecx = 0xBB40E64E; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments); memcpy(before, GPTR(BLOCK), 4096); 
        if (f == 1) fp_push(x);
        switch (f) {
        case 0: BEGIN(0); sub_0060EA60__lifted(); END(0); break;
        case 1: BEGIN(2); sub_0060E4A0__lifted(); END(2); break;
        default: BEGIN(4); sub_00615994__lifted(); END(4);
        }
        nc_save(&a); memcpy(after, GPTR(BLOCK), 4096); memcpy(GPTR(BLOCK), before, 4096);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments); 
        if (f == 1) fp_push(x);
        switch (f) {
        case 0: BEGIN(1); sub_0060EA60(); END(1); break;
        case 1: BEGIN(3); sub_0060E4A0(); END(3); break;
        default: BEGIN(5); sub_00615994(); END(5);
        }
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (!why && memcmp(after, GPTR(BLOCK), 4096)) why = "block";
        if (why && ++bad < 9) printf("case %u of %d: %s, eax %x, lifted %x, number %.17g, size %u\n", c, f, why, b.eax, a.eax, x, arguments[3]);
    }
    printf("%u cases of 3, %u mismatches\n", cases, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("crt_small", HARNESS, NAMES, ["crt_small.c"], ["cookie", "float to integer", "1024 zeros"], cases=100000, cost_cases=2000, plain=["sub_0061593D"])
