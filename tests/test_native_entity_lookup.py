"""android/native/entity_lookup.c (0x571D20, 0x582D30, 0x5E01E0) against the lifted bodies, aarch64 under qemu: tables of 0 to 200 records, with
numbers that are there, missing, zero, negative, and doubled keys."""
from native_case import run

NAMES = ["sub_0040B258", "sub_00409D68", "sub_005E01E0"]
HARNESS = r"""
#define WORLD 0x20000000u
#define TABLE (WORLD + 0x100u)
#define RECORDS (WORLD + 0x1000u)
#define SP 0x90000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, found = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 2; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t count = cost ? 100 : below(4) ? below(201) : below(4), key = 0, number;
        int signs = !cost && below(6) == 0;
        if (signs) key = (uint32_t)-(int)below(200);
        for (uint32_t i = 0; i < count; ++i) { MEM32(RECORDS + 172 * i) = key += cost ? 2 : 1 + below(3); }
        number = count && (cost || below(4)) ? MEM32(RECORDS + 172 * below(count)) : below(3) ? below(key + 5) : below(2) ? 0 : rnd();
        MEM32(WORLD + 4) = TABLE;
        MEM32(TABLE + 20) = RECORDS; MEM32(TABLE + 24) = rnd(); MEM32(TABLE + 28) = count;
        g_eax = rnd(); g_ecx = f ? TABLE : WORLD; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = number;
        nc_save(&in);
        if (!f) { BEGIN(0); sub_0040B258__lifted(); END(0); } else { BEGIN(2); sub_00409D68__lifted(); END(2); }
        nc_save(&a);
        found += a.eax != 0;
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = number;
        if (!f) { BEGIN(1); sub_0040B258(); END(1); } else { BEGIN(3); sub_00409D68(); END(3); }
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (why && ++bad < 9) printf("case %u of %d: %s, eax %x %x\n", c, f, why, a.eax, b.eax);
    }
    static uint32_t before[2][69 * 80], want[2][69 * 80];
    const uint32_t from[2] = {WORLD + 0x20000u, 0x1BC0F70u - 0xD0u};
    for (uint32_t c = 0; c < cases / 8; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t count = cost ? 100 : below(60), key = 0;
        for (uint32_t i = 0; i < count; ++i) { MEM32(RECORDS + 172 * i) = key += cost ? 2 : 1 + below(3); MEM32(RECORDS + 172 * i + 0x5C) = rnd(); MEM32(RECORDS + 172 * i + 0x60) = below(20); }
        for (uint32_t i = 0; i < 20; ++i) MEM32(WORLD + 0x10000u + 200 * i + 0x44) = rnd();
        MEM32(0x87B8D7Cu) = TABLE; MEM32(0x76218B0u) = WORLD + 0x10000u; MEM32(0x1BC0E7Cu) = from[0];
        MEM32(TABLE + 20) = RECORDS; MEM32(TABLE + 28) = count;
        MEM32(0x1BC0E84u) = cost ? 40 : below(82) - 1u; MEM32(0x1BB214Cu) = cost ? 40 : below(82) - 1u;
        for (int t = 0; t < 2; ++t) {
            uint32_t number = 0;
            for (uint32_t i = 0; i < 80; ++i) {
                if (below(3)) number = below(4) == 0 ? 0 : count && below(5) ? MEM32(RECORDS + 172 * below(count)) : rnd() >> below(30);
                for (uint32_t k = 0; k < 0x114; k += 4) MEM32(from[t] + 0x114 * i + k) = rnd();
                MEM32(from[t] + 0x114 * i + 0xD0) = number;
            }
            memcpy(before[t], GPTR(from[t]), sizeof before[t]);
        }
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u;
        nc_save(&in);
        BEGIN(4); sub_005E01E0__lifted(); END(4);
        nc_save(&a);
        for (int t = 0; t < 2; ++t) { memcpy(want[t], GPTR(from[t]), sizeof want[t]); memcpy(GPTR(from[t]), before[t], sizeof want[t]); }
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u;
        BEGIN(5); sub_005E01E0(); END(5);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (int t = 0; t < 2 && !why; ++t) if (memcmp(want[t], GPTR(from[t]), sizeof want[t])) why = "entries";
        if (why && ++bad < 9) printf("table %u: %s\n", c, why);
    }
    printf("%u cases of 2, %u found, %u mismatches\n", cases, found, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("entity_lookup", HARNESS, NAMES, ["entity_lookup.c"], ["through an owner, 100 records", "100 records", "owners of 80 emitters"], cases=200000, cost_cases=2000,
        plain=["sub_00582D30", "sub_00582080", "sub_00408EBD"])
