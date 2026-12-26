"""android/native/id_search.c (0x50A380, 0x50AA60, 0x52C390) against the lifted bodies, aarch64 under an emulator: lists of 0 to 300 ids, some
of them twice, always in order, and ids that are there, missing, zero and negative."""
from native_case import run

NAMES = ["sub_0040BEDD", "sub_0050AA60", "sub_0052C390"]
HARNESS = r"""
#define DATA 0x20000000u
#define EMITTERS 0x20010000u
#define OWNER 0x1F81020u
#define LIST (OWNER + 0x2B50450u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, found = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 3; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t count = cost ? 300 : below(4) ? below(301) : below(5), id = below(4), arguments[3] = {0xDEAD0000u, 0, below(5) ? 0 : rnd()};
        for (uint32_t i = 0; i < count; ++i) { MEM32(DATA + 4 * i) = id; id += cost ? 2 : below(4); }
        for (uint32_t i = 0; i < 300; ++i) MEM32(EMITTERS + 0x484 * i + 0xA8) = below(2) ? rnd() & ~0x70u : rnd();
        MEM32(LIST) = DATA; MEM32(LIST + 4) = rnd(); MEM32(LIST + 8) = count; MEM32(0x4AD1460) = EMITTERS;
        arguments[1] = count && (cost || below(4)) ? MEM32(DATA + 4 * below(count)) : below(3) ? below(id + 5) : below(2) ? 0 : rnd();
        g_eax = rnd(); g_ecx = f ? OWNER : LIST; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        switch (f) {
            case 0: BEGIN(0); sub_0040BEDD__lifted(); END(0); break;
            case 1: BEGIN(2); sub_0050AA60__lifted(); END(2); break;
            default: BEGIN(4); sub_0052C390__lifted(); END(4);
        }
        nc_save(&a);
        found += f < 2 ? a.eax != ~0u : a.eax == 1;
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        switch (f) {
            case 0: BEGIN(1); sub_0040BEDD(); END(1); break;
            case 1: BEGIN(3); sub_0050AA60(); END(3); break;
            default: BEGIN(5); sub_0052C390(); END(5);
        }
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (why && ++bad < 9) printf("case %u of %d: %s, eax %x, lifted %x\n", c, f, why, b.eax, a.eax);
    }
    printf("%u cases of 3, %u found, %u mismatches\n", cases, found, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("id_search", HARNESS, NAMES, ["id_search.c"], ["300 ids", "300 emitters", "an emitter without flags"], cases=60000, cost_cases=2000, plain=["sub_00407CE8"])
