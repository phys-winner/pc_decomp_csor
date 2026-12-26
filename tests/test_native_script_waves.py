"""android/native/script_waves.c (five commands of 0x5BC8F0; 0x5B07E0 with its nine) against the lifted body with 0x41C980, 0x41C8B0 and 0x41C810, aarch64 under
qemu. eax is not compared: the command function returns nothing. The other commands go to the lifted function unread."""
from native_case import run

NAMES = ["sub_005BC8F0", "sub_005B07E0"]
HARNESS = r"""
#define REQUEST 0x20000000u
#define VARIABLES 0x87E1998u
#define SP 0x90000u
void sub_005BC8F0(void);
void sub_005BC8F0__lifted(void);
void sub_005B07E0(void);
void sub_005B07E0__lifted(void);
static uint32_t slots[] = {0x877D0A4, 0x877D0A8, 0x877D25C, 0x877D258};
void sub_0060EA60(void) { g_esp += 4; }                    /* __security_check_cookie */
void sub_00615594(void) { g_eax = 0x28000000u; g_esp += 4; }    /* __getptd_noexit, for errno */
void sub_006144F7(void) { g_eax = 0x77; g_esp += 4; }        /* the report of a domain error, only from the lifted path */
static float value(unsigned odd) { return odd && below(odd) == 0 ? coordinate(3) : below(4) == 0 ? (float)((int)below(9) - 4) * 0.25f : below(2) ? coordinate(0) : (float)((int)below(20001) - 10000) * 0.001f; }
static void call(uint32_t slot, void (*body)(void)) {
#define COUNTED(k) case k: BEGIN(k); body(); END(k); break;
    switch (slot) { COUNTED(0) COUNTED(1) COUNTED(2) COUNTED(3) COUNTED(4) COUNTED(5) COUNTED(6) COUNTED(7) COUNTED(8) COUNTED(9) COUNTED(10) COUNTED(11) COUNTED(12) COUNTED(13) default: body(); }
}
void sub_00409A9D(void) { g_eax = 1 + MEM32(g_esp + 4) % 63; g_esp += 4; }              /* the number of a name */
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, seen[5] = {0};
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(0x88633E4) = 1;                                  /* the CRT found SSE2 */
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t command = cost ? 0 : below(5), before[64], want[64];
        unsigned odd = c % 3 ? 0 : 12;
        if (cost) command = c % 5;
        MEM32(REQUEST + 4) = 139 + command;
        for (int i = 0; i < 4; ++i) MEM32(slots[i]) = below(60);
        for (int i = 0; i < 64; ++i) before[i] = MEM32(VARIABLES + 4 * i) = bits_of(cost ? 1.0f + (float)below(100) * 0.01f : value(odd));
        MEM32(VARIABLES + 4 * MEM32(slots[0])) = before[MEM32(slots[0])] = bits_of(below(4) ? (float)below(10000000) * 0.1f : value(odd));
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = REQUEST;
        nc_save(&in);
        call(cost ? 2 * command : 99, sub_005BC8F0__lifted);
        nc_save(&a);
        seen[command]++;
        memcpy(want, GPTR(VARIABLES), 256); memcpy(GPTR(VARIABLES), before, 256);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = REQUEST;
        call(cost ? 2 * command + 1 : 99, sub_005BC8F0);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (int i = 0; i < 64 && !why; ++i) if (!same_float(want[i], MEM32(VARIABLES + 4 * i))) { why = "value"; printf("%x, lifted %x\n", MEM32(VARIABLES + 4 * i), want[i]); }
        if (why && ++bad < 9) printf("case %u: %s (command %u)\n", c, why, 139 + command);
    }
    /* the value of a particle */
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t command = cost ? 135 + (c & 1) : 134 + below(11), before[64], want[64], request[8], after[8];
        unsigned odd = c % 3 ? 0 : 12;
        if (command >= 139 && command <= 141) command = 143;  /* these draw random numbers; 139 to 142 are never native */
        for (int i = 0; i < 4; ++i) MEM32(slots[i]) = below(60);
        for (int i = 0; i < 64; ++i) before[i] = bits_of(cost ? 1.0f + (float)below(100) * 0.01f : value(odd));
        before[MEM32(slots[0])] = bits_of(below(4) ? (float)below(10000000) * 0.1f : value(odd));
        for (int i = 0; i < 8; ++i) request[i] = bits_of(cost ? 1.0f + (float)below(100) * 0.01f : value(odd));
        request[0] = command; request[1] = below(8) ? 1 + below(63) : 0;     /* 0: the name at +0x1C was not looked up yet */
        if (command == 143) { if (below(4) == 0) request[3] = before[1]; if (below(4) == 0) request[4] = before[1]; }
        memcpy(GPTR(VARIABLES), before, 256); memcpy(GPTR(REQUEST), request, 32);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = REQUEST;
        nc_save(&in);
        call(cost ? 10 + 2 * (c & 1) : 99, sub_005B07E0__lifted);
        nc_save(&a);
        memcpy(want, GPTR(VARIABLES), 256); memcpy(GPTR(VARIABLES), before, 256);
        memcpy(after, GPTR(REQUEST), 32); memcpy(GPTR(REQUEST), request, 32);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = REQUEST;
        call(cost ? 11 + 2 * (c & 1) : 99, sub_005B07E0);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && memcmp(after, GPTR(REQUEST), 32)) why = "request";
        for (int i = 0; i < 64 && !why; ++i) if (!same_float(want[i], MEM32(VARIABLES + 4 * i))) { why = "value"; printf("%x, lifted %x\n", MEM32(VARIABLES + 4 * i), want[i]); }
        if (why && ++bad < 9) printf("case %u: %s (value %u)\n", c, why, command);
    }
    printf("%u commands (139 to 143: %u %u %u %u %u), %u mismatches\n", cases, seen[0], seen[1], seen[2], seen[3], seen[4], bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("script_waves", HARNESS, NAMES, ["script_waves.c"], ["sine", "triangle", "triangle of a ratio", "saw", "saw of a ratio", "value: variable", "value: sine"], cases=300000, cost_cases=2000,
        plain=["sub_0061560B", "sub_0060E558", "sub_00407928", "sub_0060E4A0", "sub_00408AA3", "sub_0040A8FD", "sub_00406C80", "sub_0060E3B0", "sub_006145C8", "sub_0060E408", "sub_0061512E", "sub_0061456C", "sub_00614585"])
