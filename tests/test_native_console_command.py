"""android/native/console_command.c (0x5A7B80, 0x4CD4B0) against the lifted body, aarch64 under qemu: lines that set one of 400 variables, with spaces, "@",
capitals, no value, doubled and nearly equal names, macros, names of commands, and lines typed or read from a file. What a line starts is a
stand-in that writes its arguments, the line and the value into a log. The comparison of two strings is also tested alone."""
from native_case import run

NAMES = ["sub_005A7B80", "sub_0040BD34"]
STAND_INS = ["00403535", "00408AE9", "0040876A", "00406064", "0040422D", "0040B1B3", "004064D3", "004045D4", "0040401B", "00406CE9", "00409FCF", "0040536C", "00407CF7", "00406DE3", "00408003", "00406F64", "00407CED", "00409CAA",
             "00403328", "0040B915", "00406E5B", "0040AED4", "00408FF3", "0040A17D", "00409B9C", "0040B98D", "00405169", "00409DF4", "0040398B", "004026C1", "00404CE1",
             "0040114A", "0040139D", "004014BF", "0040169A", "0040176C", "0040195B", "00401A91", "00401B27", "00401C8A", "00401D5C", "00401D7F", "004020B8", "004023EC", "004026BC",
             "004028A1", "00402932", "00402D92", "0040308F", "00403404", "00403440", "00403454", "00403666", "004037EC", "00403A03", "00403A80", "00403D91", "00403F76", "00404147",
             "0040440D", "004044C1", "0040496C", "0040498F", "00404A16", "00404BD3", "00404E35", "00405128", "004052C2", "0040530D", "00405439", "0040559C", "004057D6", "004058F3",
             "00405FD8", "00406037", "004061E0", "00406514", "00406C9E", "00406D57", "004070EA", "00407121", "00407185", "00407333", "004074DC", "004078E2", "00407C9D", "00407CA2",
             "00407D47", "00408166", "004081AC", "0040826F", "00408454", "00408571", "00408620", "0040892C", "00408C01", "00408C24", "00408F12", "004091C9", "004095FC", "00409755",
             "00409BA1", "00409E17", "0040A42F", "0040AA15", "0040AAE2", "0040AFF1", "0040B235", "0040B465", "0040B4E7", "0040B70D", "0040B730", "0040BB6D", "0040BBBD", "0040BC9E",
             "0040BD2F"]
CLEARED = {"0040114A": 4, "00401A91": 4, "00401C8A": 4, "004020B8": 12, "00403404": 4, "00403440": 4, "004037EC": 4, "00403D91": 4, "00404147": 4, "00405FD8": 4, "00406D57": 4, "00408166": 8, "004081AC": 12, "0040A42F": 8, "0040B70D": 12, "0040401B": 4, "00407CED": 4}                  # what they take off the stack
HARNESS = r"""
#include <strings.h>
#define LINE 0x20000000u
#define LOG (LINE + 0x1000u)
#define COMPARED 0x2000u
#define NAMES 0x87C1998u
#define SP 0x90000u
void sub_005A7B80(void);
void sub_005A7B80__lifted(void);
void sub_0040BD34(void);
void sub_0040BD34__lifted(void);
static uint32_t logged, others;
void sub_0060EA60(void) { g_esp += 4; }                    /* __security_check_cookie */
static void note(uint32_t a) { if (logged < 900) MEM32(LOG + 4 * logged) = a; ++logged; }
static void text(uint32_t va) { note(va); if (va) for (const char *c = GPTR(va); ; ++c) { note((uint8_t)*c); if (!*c) break; } }
void sub_00408BFC(void) { note(g_esp); note(MEM32(g_esp + 4)); text(MEM32(g_esp + 8)); text(MEM32(g_esp + 12)); note(MEM32(0x87BAAE4)); g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_esp += 4; }
static void came(uint32_t what) {                      /* a command: with the registers of the lifted body */
    note(what); note(g_esp); note(g_ebx); note(g_esi); note(g_edi); note(g_ebp); note(MEM32(g_esp + 4)); note(MEM32(g_esp + 8));
    ++others; g_eax = 0;
}
void sub_0060E580(void) { memset(GPTR(MEM32(g_esp + 4)), (int)MEM32(g_esp + 8), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }
void sub_0060F53A(void) { g_eax = (uint32_t)strcasecmp(GPTR(MEM32(g_esp + 4)), GPTR(MEM32(g_esp + 8))); g_esp += 4; }
void sub_00611D70(void) { strncpy(GPTR(MEM32(g_esp + 4)), GPTR(MEM32(g_esp + 8)), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }
""" + "".join(f"void sub_{n}(void) {{ came(0x{n}); g_esp += {4 + CLEARED.get(n, 0)}; }}\n" for n in STAND_INS) + r"""
static void create_file(void) { note(7); g_eax = ~0u; g_esp += 32; }                  /* CreateFileA: no such file */
static void print(void) { note(8); g_eax = 0; g_esp += 4; }                             /* wsprintfA */
static recomp_func_t import(uint32_t va) { return va == 0x84660A8u ? create_file : va == 0x846651Cu ? print : NULL; }
static const char *commands[] = {"sound", "call", "_call", "pl_pos_x", "exit", "map", "a.settime", "quit", "g.call", "g.start", "a.start", "r.skycolor", "r.minlight", "em.lock", "gr.unlock", "t.lock",
    "p", "portal.lock", "c.lookat", "v.mode", "mov.play", "s.lock", "em.vector", "exec", "bind", "map_end", "d.updatescripts", "rec.stop"};
static uint32_t random_name(char *to) {                 /* few letters, so that names begin alike */
    uint32_t n = 1 + below(below(3) ? 12 : 31);
    for (uint32_t i = 0; i < n; ++i) to[i] = "abc_x1"[below(i < 9 && below(2) ? 2 : 6)];
    to[n] = 0;
    return n;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, set = 0;
    static uint8_t before[COMPARED], want[COMPARED];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = import;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(0x877DE80) = 5;
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        char line[600], name[64];
        uint32_t count = cost ? 400 : c % 50 ? MEM32(0x87E5998) : below(400), at = 0, macros = cost ? 20 : below(4) ? 0 : below(20), said, last[80], seen, seed;
        if (c % 50 == 0) { for (uint32_t i = 0; i < 400; ++i) { char n[64]; for (int k = 0; k < 8; ++k) MEM32(NAMES + 32 * i + 4 * k) = rnd(); if (i && below(30) == 0) strcpy(n, GPTR(NAMES + 32 * below(i))); else random_name(n); strcpy(GPTR(NAMES + 32 * i), n); } }
        MEM32(0x87E5998) = count;
        for (uint32_t i = 0; i < macros; ++i) { char n[64]; random_name(n); if (below(3) || cost) { n[0] = 'Q'; } strcpy(GPTR(0x87E59A4 + 32 * i), n); }
        MEM32(0x87E59A0) = macros;
        MEM32(0x87E599C) = below(4) ? 0 : 2;
        for (uint32_t i = 0; i < 2; ++i) { char n[64]; random_name(n); strcpy(GPTR(0x88059A4 + 32 * i), n); }
        if (!cost && below(9) == 0) for (uint32_t i = below(4); i; --i) line[at++] = ' ';
        if (!cost && below(9) == 0) line[at++] = '@';
        if (!cost && below(30) == 0) line[at++] = ' ';
        if (cost && c & 1) strcpy(name, "g.call"); else if (count && (cost || below(8))) strcpy(name, GPTR(NAMES + 32 * below(count))); else if (below(3)) random_name(name); else strcpy(name, commands[below(sizeof commands / sizeof *commands)]);
        if (!cost && below(5) == 0) for (char *p = name; *p; ++p) if (below(2) && *p >= 'a' && *p <= 'z') *p -= 32;
        if (!cost && below(20) == 0) strcat(name, "b");
        strcpy(line + at, name); at += (uint32_t)strlen(name);
        if (cost || below(8)) {
            const char *between[] = {" = ", " ", "=", "==", "  =", " =   "};
            strcpy(line + at, between[cost ? 0 : below(6)]); at = (uint32_t)strlen(line);
            uint32_t n = cost ? 5 : below(9) == 0 ? 0 : below(60) == 0 ? 200 + below(80) : 1 + below(20);
            for (uint32_t i = 0; i < n; ++i) line[at++] = "0123.=+-* ABc_"[below(14)];
        }
        if (!cost && below(9) == 0) for (uint32_t i = below(4); i; --i) line[at++] = ' ';
        line[at] = 0;
        if (!cost && below(200) == 0) line[0] = 0;
        if (!cost && below(100) == 0) strcpy(line, "#define abc 1");
        for (uint32_t i = 0; i < COMPARED; i += 4) MEM32(LINE + i) = 0;
        strcpy(GPTR(LINE), line);
        MEM32(0x87BAAE8) = !cost && below(60) == 0; MEM32(0x87BAAF8) = below(12); MEM32(0x87BAAEC) = !cost && below(60) == 0 ? ~0u : below(3);
        MEM32(0x87E1998 + 20) = !cost && below(60) == 0 ? 0x3F800000u : below(2) << 31;
        said = MEM32(0x87BAAE4) = rnd();
        for (int i = 0; i < 80; ++i) last[i] = MEM32(0x87BD488 + 4 * i) = rnd();
        uint32_t history = MEM32(0x877ABD8) = rnd();
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        uint32_t arguments[3] = {0xDEAD0000u, LINE, !cost && below(40) == 0};
        memcpy(GPTR(SP), arguments, sizeof arguments);
        nc_save(&in);
        memcpy(before, GPTR(LINE), COMPARED);
        logged = others = 0; seed = (uint32_t)nc_seed; uint64_t whole = nc_seed; (void)seed;
        if (cost && c & 1) { BEGIN(2); sub_005A7B80__lifted(); END(2); } else { BEGIN(0); sub_005A7B80__lifted(); END(0); }
        nc_save(&a);
        set += logged != 0 && others == 0;
        uint32_t after[84]; after[0] = MEM32(0x87BAAE4); after[1] = MEM32(0x877ABD8); after[2] = logged; memcpy(after + 3, GPTR(0x87BD488), 320); seen = logged;
        memcpy(want, GPTR(LINE), COMPARED); memcpy(GPTR(LINE), before, COMPARED);
        MEM32(0x87BAAE4) = said; MEM32(0x877ABD8) = history; memcpy(GPTR(0x87BD488), last, 320);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, sizeof arguments);
        logged = others = 0; nc_seed = whole;
        if (cost && c & 1) { BEGIN(3); sub_005A7B80(); END(3); } else { BEGIN(1); sub_005A7B80(); END(1); }
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && (after[0] != MEM32(0x87BAAE4) || after[1] != MEM32(0x877ABD8) || seen != logged || memcmp(after + 3, GPTR(0x87BD488), 320))) why = "state";
        if (!why && memcmp(want, GPTR(LINE), COMPARED)) why = "log";
        if (why && ++bad < 9) printf("case %u: %s, line '%s', %u names\n", c, why, line, count);
    }
    uint32_t equal = 0;
    for (uint32_t c = 0; !cost && c < cases; ++c) {
        nc_regs in, a, b;
        char one[64], other[64];
        random_name(one); if (below(3)) strcpy(other, one); else random_name(other);
        if (below(3) == 0) other[below((uint32_t)strlen(other) + 1)] = (char)rnd();
        other[63] = 0; if (below(20) == 0) one[0] = 0; if (below(20) == 0) other[0] = 0;
        strcpy(GPTR(LINE), one); strcpy(GPTR(LINE + 100), other);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = below(2) ? 0 : rnd(); g_edi = below(2) ? NAMES : rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = LINE; MEM32(SP + 8) = LINE + 100;
        nc_save(&in);
        sub_0040BD34__lifted(); nc_save(&a);
        nc_load(&in);
        sub_0040BD34(); nc_save(&b);
        equal += a.eax & 1;
        const char *why = nc_differs(&a, &b);
        if (!why && (a.ecx != b.ecx || a.edx != b.edx || a.eax != b.eax)) why = "ecx or edx";
        if (why && ++bad < 9) printf("strings '%s' '%s': %s\n", one, other, why);
    }
    printf("%u lines, %u set a variable, %u equal strings, %u mismatches\n", cases, set, equal, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("console_command", HARNESS, NAMES, ["console_command.c"], ["a variable of 400, 20 macros", "a command after 400 variables, 20 macros"], cases=20000, cost_cases=1000, linked=["sub_0040BD34"],
        plain=["sub_0060EA70", "sub_0060E610", "sub_0060FCC0", "sub_00407059", "sub_004048E0", "sub_006121DF"])
