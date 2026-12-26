"""android/native/models_ahead.c (0x55AF40): the lifted body has to be reached once, with every register and all of the guest's memory as they were."""
from native_case import run

HARNESS = r"""
void sub_0055AF40(void);
static nc_regs at_body;
static uint32_t calls;
void sub_0055AF40__lifted(void) { nc_save(&at_body); ++calls; }
int main(int argc, char **argv) {
    static uint8_t before[0x2000];
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, some = 0;
    nc_map();
    nc_image(argv[1]);
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in;
        const char *why;
        uint32_t kind = below(4);
        MEM32(0x8782C24) = kind == 0 ? rnd() : kind == 1 ? 0 : 0x20000000u + 4 * below(100000);       /* the array may be anywhere, also where nothing is */
        MEM32(0x8782C2C) = below(3) ? below(70) : rnd();
        some += (int)MEM32(0x8782C2C) > 0;
        for (int i = 0; i < 0x2000; i += 4) MEM32(0x20000000u + i) = rnd();
        memcpy(before, GPTR(0x20000000u), sizeof before);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = 0x90000u; g_fp_top = 0;
        uint32_t array = MEM32(0x8782C24), count = MEM32(0x8782C2C);
        nc_save(&in);
        calls = 0;
        BEGIN(1); sub_0055AF40(); END(1);
        why = nc_differs(&in, &at_body);
        if (!why && calls != 1) why = "calls";
        if (!why && (memcmp(before, GPTR(0x20000000u), sizeof before) || MEM32(0x8782C24) != array || MEM32(0x8782C2C) != count)) why = "memory";
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u with models, %u mismatches\n", cases, some, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("models_ahead", HARNESS, [], ["models_ahead.c"], ["the look ahead alone"], cases=100000, cost_cases=200)
