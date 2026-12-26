"""android/native/contact_pairs.c (0x57A940) against the lifted body, aarch64 under an emulator. The methods of the actors, the place of the
contact and the sound function are stand-ins; they log their registers and arguments, and answer through eax with the vector or another one."""
from native_case import run

NAMES = ["sub_00405ADD"]
HARNESS = r"""
#define PAIR 0x20000000u
#define TWO 0x20000100u
#define ACTORS 0x20000200u
#define TABLE 0x20000400u
#define RECORDS 0x20001000u
#define OTHER 0x20004000u
#define VTABLE 0x20005000u
#define SP 0x90000u
void sub_00405ADD(void); void sub_00405ADD__lifted(void);
static uint32_t said[400], logged, mix, dynamic, result[2][3], elsewhere;
static void note(uint32_t v) { if (logged < 400) said[logged] = v; ++logged; mix = (mix ^ v) * 16777619u; mix ^= mix >> 13; }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
void sub_0060E030(void) { if (g_st[0] != g_st[0]) note(0x5517); g_st[0] = sqrt(g_st[0]); g_esp += 4; }             /* _CIsqrt */
static void is_dynamic(void) { note(1); note(g_ecx); note(g_esp); g_eax = mix << 8 | (dynamic >> (g_ecx != ACTORS) * 8 & 255); g_ecx = g_edx = mix; g_esp += 4; }
static void speed(void) {
    uint32_t to = elsewhere ? OTHER : MEM32(g_esp + 4), n = g_ecx != ACTORS;
    note(2); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4));
    for (int i = 0; i < 3; ++i) MEM32(to + 4 * i) = result[n][i];
    g_eax = to; g_ecx = g_edx = mix; g_esp += 8;
}
void sub_004071B7(void) { note(3); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); for (int i = 0; i < 3; ++i) put(OTHER + 16 + 4 * i, (float)(mix >> 8 * i & 255)); g_eax = OTHER + 16; g_ecx = g_edx = mix; g_esp += 8; }
void sub_0040782E(void) { note(4); note(g_ecx); note(g_esp); note(MEM32(g_esp + 4)); for (uint32_t i = 0; i < 28; i += 4) note(MEM32(g_ecx + i)); g_eax = g_ecx = g_edx = mix; g_esp += 8; }
static recomp_func_t of_actor(uint32_t va) { return va == 0x1000u ? is_dynamic : va == 0x1001u ? speed : NULL; }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, sounds = 0, reported = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = of_actor;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[3] = {0xDEAD0000u, PAIR, cost || below(40) ? TABLE : 0}, count = 1 + below(20), key = 0, all, start = rnd(), before[14], want[14], first_said[400];
        unsigned odd = cost || below(4) ? 0 : 9;
        MEM32(PAIR) = TWO; MEM32(TWO) = ACTORS; MEM32(TWO + 4) = ACTORS + 0x80; MEM32(ACTORS) = MEM32(ACTORS + 0x80) = VTABLE;
        MEM32(VTABLE + 0x74) = 0x1000u; MEM32(VTABLE + 0xE8) = 0x1001u;
        MEM32(TABLE + 20) = RECORDS; MEM32(TABLE + 28) = count;
        for (uint32_t i = 0; i < count; ++i) {
            uint32_t at = RECORDS + 172 * i;
            MEM32(at) = key += 1 + below(3);
            MEM32(at + 0x10) = rnd() & ~0x8080u | (below(4) == 0) << 7 | (below(5) == 0) << 15;
            put(at + 0x78, below(8) ? (float)below(5) * 0.75f : coordinate(2));
        }
        for (int i = 0; i < 2; ++i) MEM32(ACTORS + 0x80 * i + 4) = below(4) ? MEM32(RECORDS + 172 * below(count)) : 0;
        dynamic = (below(3) ? 1 + below(255) : 0) | (below(3) ? 1 + below(255) : 0) << 8; elsewhere = below(2);
        for (int i = 0; i < 6; ++i) result[i / 3][i % 3] = bits_of(coordinate(odd));
        MEM32(0x877DD5C) = 5; put(0x87E1998 + 20, below(8) ? (float)below(20) : coordinate(2));
        for (int i = 0; i < 7; ++i) MEM32(0x87BA640 + 4 * i) = rnd();
        MEM32(0x87BA628) = rnd(); MEM32(0x87BA62C) = rnd();
        for (int i = 0; i < 14; ++i) before[i] = MEM32(0x87BA628 + 4 * i);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        nc_save(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments); logged = 0; mix = start;
        BEGIN(0); sub_00405ADD__lifted(); END(0);
        nc_save(&a);
        all = logged; memcpy(first_said, said, sizeof said);
        for (uint32_t i = 0; i < all; ++i) { sounds += said[i] == 0x87BA640; reported += said[i] == 0x5517; }
        for (int i = 0; i < 14; ++i) { want[i] = MEM32(0x87BA628 + 4 * i); MEM32(0x87BA628 + 4 * i) = before[i]; }
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments); logged = 0; mix = start;
        BEGIN(1); sub_00405ADD(); END(1);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && (all != logged || memcmp(first_said, said, 4 * all))) why = "log";
        for (int i = 0; i < 14 && !why; ++i) if (!same_float(want[i], MEM32(0x87BA628 + 4 * i)) && want[i] != MEM32(0x87BA628 + 4 * i)) why = "block";
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u sounds, %u reported, %u mismatches\n", cases, sounds, reported, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("contact_pairs", HARNESS, NAMES, ["contact_pairs.c"], ["a contact (stand-ins and lookups in both)"], cases=60000, cost_cases=2000,
        plain=["sub_00409D68", "sub_00582D30", "sub_00582080", "sub_00408EBD", "sub_0040216C"])
