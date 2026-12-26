"""android/native/script_defines.c (0x5ABAE0) against the lifted body, aarch64: lines with none, one or several defines, inside other words, at both
ends, one after the other, defines whose text has other defines in it, of one character, that share their beginning, #define lines, long lines."""
from native_case import run

NAMES = ["sub_005ABAE0"]
HARNESS = r"""
#define LINE 0x20000000u
#define SP 0x90000u
#define COUNT 0x087E59A0u
#define NAME(i) (0x087E59A4u + 32u * (i))
#define TEXT(i) (0x087F59A4u + 32u * (i))
void sub_005ABAE0(void);
void sub_005ABAE0__lifted(void);
int void_vm_readable(uint32_t p, uint32_t n) { (void)p; (void)n; return 1; }
int void_vm_writable(uint32_t p, uint32_t n) { (void)p; (void)n; return 1; }
static uint32_t smashed;
void sub_0060EA60(void) { smashed += g_ecx != MEM32(0x006C32A0u); g_esp += 4; }      /* the check of the stack cookie */
static const char letters[] = "abAB_9z\xE0`";
static uint32_t word(char *to, uint32_t most) { uint32_t n = 1 + below(most); for (uint32_t i = 0; i < n; ++i) to[i] = letters[below(sizeof letters - 1)]; to[n] = 0; return n; }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, changed = 0, defines = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        char line[700], after[512];
        uint32_t count = cost ? 400 : below(20) ? below(30) : 0, n = 0, kind = below(40), room = kind == 7 ? 250 : 60;
        for (uint32_t i = 0; i < count; ++i) {
            char *name = (char *)GPTR(NAME(i)), *text = (char *)GPTR(TEXT(i));
            memset(name, rnd(), 32); memset(text, rnd(), 32);
            if (cost) sprintf(name, "def_%u_name", i); else word(name, below(4) ? 4 : 12);
            if (below(9) == 0) text[0] = 0; else if (below(5) == 0 && i) strcpy(text, (char *)GPTR(NAME(below(i)))); else word(text, 9);
            if (!cost && below(6) == 0) strcat(name, " +");
        }
        while (n < room) {
            char piece[64];
            if (count && !cost && below(2)) strcpy(piece, (char *)GPTR(NAME(below(count)))); else word(piece, 8);
            n += (uint32_t)sprintf(line + n, "%s%s", piece, below(3) ? (const char *[]){" ", "+", "(", "\t", "\x80"}[below(5)] : "");
        }
        if (kind == 3) strcpy(line + below(n), "#define ab 12");
        if (kind == 4) line[0] = 0;
        MEM32(COUNT) = count;
        for (uint32_t i = 0; i < 512; i += 4) MEM32(LINE + i) = 0x5A5A5A5Au;
        strcpy((char *)GPTR(LINE), line);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = LINE;
        nc_save(&in);
        BEGIN(0); sub_005ABAE0__lifted(); END(0);
        nc_save(&a);
        memcpy(after, GPTR(LINE), sizeof after);
        changed += strcmp(after, line) != 0; defines += strstr(line, "#define") != NULL;
        for (uint32_t i = 0; i < 512; i += 4) MEM32(LINE + i) = 0x5A5A5A5Au;
        strcpy((char *)GPTR(LINE), line);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = LINE;
        BEGIN(1); sub_005ABAE0(); END(1);
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (!why && memcmp(after, GPTR(LINE), sizeof after)) why = "line";
        for (char *p = line; *p; ++p) if (*p & 0x80) *p = '?';
        if (why && ++bad < 9) printf("case %u: %s, eax %x %x, %u defines, line '%s'\n", c, why, a.eax, b.eax, count, line);
    }
    printf("%u cases, %u lines changed, %u with #define, %u over the end of the buffer, %u mismatches\n", cases, changed, defines, smashed, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("script_defines", HARNESS, NAMES, ["script_defines.c"], ["a line without a define, 400 defines"], cases=60000, cost_cases=200, plain=["sub_0060E610"])
