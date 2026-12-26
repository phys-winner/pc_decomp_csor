"""android/native/hot_game.c, sub_004081AC (0x46F500: number of the record with this name, 716 bytes each) against the lifted body, aarch64: names that
are there, missing, doubled, in other case, that begin alike, empty, with characters above 7F; hints that are right, wrong and out of range."""
from native_case import run

NAMES = ["sub_004081AC"]
HARNESS = r"""
#include "native_rt.h"
#define OBJECT 0x20000000u
#define NAMEAT 0x20000100u
#define TABLE 0x20001000u
#define SP 0x90000u
void sub_004081AC(void);
void sub_004081AC__lifted(void);
void sub_0060F53A(void);
void sub_0060F53A__lifted(void) { sub_0060F53A(); }
void sub_00402031(void);
void sub_00402031__lifted(void) { abort(); }
int void_vm_readable(uint32_t p, uint32_t n) { (void)p; (void)n; return 1; }
int void_vm_writable(uint32_t p, uint32_t n) { (void)p; (void)n; return 1; }
static const char letters[] = "aAbBzZ@[`{.09_\xC1\xE1";
static void word(char *to, uint32_t most) { uint32_t n = below(most); for (uint32_t i = 0; i < n; ++i) to[i] = letters[below(sizeof letters - 1)]; to[n] = 0; }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, found = 0, flags = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x8861754u) = 0;
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t count = cost ? 3000 : below(3) ? below(150) : below(3), most = below(3) ? 4 : 14, prefix = below(3) ? 0 : below(10);
        char name[64], ask[64];
        for (uint32_t i = 0; i < count; ++i) {
            char *to = (char *)GPTR(TABLE + 716 * i);
            for (uint32_t k = 0; k < 40; k += 4) MEM32(TABLE + 716 * i + k) = rnd();
            if (cost) sprintf(to, "%c%cthing_%u.run", 'a' + i % 26, 'a' + i / 26 % 26, i); else { memset(to, 'q', prefix); word(to + prefix, most); }
        }
        if (cost) strcpy(ask, "crate_big.clrun"); else if (count && below(3)) strcpy(ask, (char *)GPTR(TABLE + 716 * below(count))); else { memset(ask, 'q', prefix); word(ask + prefix, most); }
        for (char *p = ask; *p; ++p) if (*p >= 'a' && *p <= 'z' && below(4) == 0) *p -= 32; else if (*p >= 'A' && *p <= 'Z' && below(4) == 0) *p += 32;
        strcpy((char *)GPTR(NAMEAT), ask); strcpy(name, ask);
        MEM32(OBJECT) = TABLE; MEM32(OBJECT + 4) = rnd(); MEM32(OBJECT + 8) = count;
        g_eax = rnd(); g_ecx = OBJECT; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        const uint32_t ask_at = below(200) ? NAMEAT : 0, hint = cost ? ~0u : below(2) ? ~0u : below(count + 3), first = cost ? 1 : below(3);
        CryoNativeState x, y;
        for (int f = 0; f < 2; ++f) {
            if (f) nc_load(&in); else nc_save(&in);
            for (uint32_t k = 0; k < 64; k += 4) MEM32(SP - 64 + k) = 0;
            MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = ask_at; MEM32(SP + 8) = hint; MEM32(SP + 12) = first;
            if (!f) { BEGIN(0); sub_004081AC__lifted(); END(0); nc_save(&a); cryo_native_state_save(&x); }
            else { BEGIN(1); sub_004081AC(); END(1); nc_save(&b); cryo_native_state_save(&y); }
        }
        found += (int32_t)a.eax >= 0;
        why = nc_differs(&a, &b);
        if (!why && cryo_native_state_diff(&x, &y)) { ++flags; why = cryo_native_state_diff(&x, &y); }      /* scratch registers, flags, dead stack */
        for (char *p = name; *p; ++p) if (*p & 0x80) *p = '?';
        if (why && ++bad < 9) printf("case %u: %s, eax %x %x, %u records, name '%s'\n", c, why, a.eax, b.eax, count, name);
    }
    printf("%u cases, %u found, %u mismatches (%u of them only scratch state)\n", cases, found, bad, flags);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("name_lookup", HARNESS, NAMES, ["hot_game.c"], ["3000 records, a name that is not there"], cases=60000, cost_cases=60, plain=["sub_0060F53A"])
