"""android/native/pose.c (0x5D41C0, 0x5D6580, 0x5D4720, 0x5D4E40) against the lifted bodies with their callees, aarch64 under qemu.

The harness plays the three large callees of 0x5D6580 (it logs their arguments; the first moves the bones, the second writes the matrix).
Compared: the log, model, bones, actor and all arrays, esp, the callee-saved registers and the x87 stack."""
from native_case import run

NAMES = ["sub_004075E0", "sub_0040A475", "sub_0040993A", "sub_004094E4"]
HARNESS = r"""
#define BONES 0x20000000u
#define MODEL 0x20010000u
#define ACTOR 0x20020000u
#define ARRAYS 0x20030000u
#define BOX 0x2002F000u
#define END_OF_ARRAYS 0x20040000u
#define SP 0x90000u
#define TURN 0x8860A9Cu
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t record[64], recorded, salt;
static int cost;
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static void step(uint32_t which, int arguments) {
    record[recorded++] = which; record[recorded++] = g_ecx; record[recorded++] = g_esp;
    for (int i = 1; i <= arguments; ++i) record[recorded++] = MEM32(g_esp + 4 * i);
    g_esp += 4 + 4 * arguments;
}
void sub_00402568(void) { step(1, 3); for (int i = 0; i < 40; ++i) put(BONES + 4 * ((salt + 77 * i) % (9 * 196)), (float)i * 0.03f); g_eax = g_ecx = g_edx = salt; }
void sub_00403D82(void) { uint32_t to = MEM32(g_esp + 4); step(2, 2); for (int i = 0; i < 9; ++i) put(to + 4 * i, (float)(int)(salt * (i + 3)) * 4e-10f); g_eax = g_ecx = g_edx = salt; }
void sub_0040A731(void) { uint32_t m = MEM32(g_esp + 12); for (int i = 0; i < 9; ++i) record[recorded++] = MEM32(m + 4 * i); step(3, 6); g_eax = salt; }
void sub_0060EA70(void) { memcpy(GPTR(MEM32(g_esp + 4)), GPTR(MEM32(g_esp + 8)), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }      /* memcpy */
void sub_0060EA60(void) { g_esp += 4; }                    /* __security_check_cookie */
static void model(unsigned odd) {
    uint32_t points = cost ? 400 : below(12) ? below(60) : below(700), bones = cost ? 60 : below(12) ? 1 + below(40) : below(196), at = ARRAYS, bone = 0;
    static const uint32_t arrays[] = {0x2A0, 0x2A4, 0x2A8, 0x2AC, 0x2D0, 0x2D4, 0x2D8};
    for (uint32_t i = 0; i < 0x6FD8; i += 4) MEM32(MODEL + i) = 0x3F000000u + i;
    for (uint32_t i = 0; i < 0x2600; i += 4) { MEM32(BONES + i) = 0x3F000000u + i; MEM32(ACTOR + i) = 0x3F000000u + i; }
    MEM32(MODEL + 0xE0) = points; MEM32(MODEL + 0xE8) = bones; MEM32(MODEL + 0xEC) = rnd() & (below(3) ? ~0x2000u : ~0u); MEM32(MODEL + 0x2E0) = below(3) ? 0 : points;
    for (int i = 0; i < 7; ++i) {
        MEM32(MODEL + arrays[i]) = at;
        for (uint32_t k = 0; k < points; ++k) {
            if (i < 4) for (int j = 0; j < 3; ++j) put(at + 12 * k + 4 * j, coordinate(odd));
            else if (i < 6) { if (below(4) == 0) bone = below(bones ? bones : 1); MEM8(at + k) = bone; }
            else put(at + 4 * k, below(cost ? 3 : 2) ? 1.0f : below(20) ? below(1001) * 0.001f : coordinate(2));
        }
        at += i < 4 ? 12 * points : i < 6 ? points + 3 & ~3u : 4 * points;
        at += 4 * below(4);
    }
    for (int i = 0; i < 9 * 196; ++i) put(BONES + 4 * i, coordinate(odd) * 0.01f);
    for (int i = 0; i < 3 * 196; ++i) put(BONES + 0x1B90 + 4 * i, coordinate(odd));
    for (int i = 0; i < 196; ++i) for (int j = 0; j < 3; ++j) { put(MODEL + 0x2658 + 0x30 * i + 4 * j, coordinate(odd)); put(MODEL + 0x4B18 + 0x30 * i + 4 * j, coordinate(odd)); }
    for (int i = 0; i < 9; ++i) put(TURN + 4 * i, coordinate(odd) * 0.01f);
    for (int i = 0; i < 3; ++i) put(ACTOR + 0x1DF0 + 4 * i, coordinate(odd));
    put(ACTOR + 0x1AC, below(3) ? 1.0f : coordinate(odd)); MEM32(ACTOR + 0x20C) = below(4) ? 0 : below(5) - 1;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0;
    enum { SIZE = END_OF_ARRAYS - BONES };
    static uint8_t before[SIZE], want[SIZE];
    static uint32_t log_a[64];
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int f = 0; f < 4; ++f) {
        nc_regs in, a, b;
        const char *why;
        uint32_t arguments[4] = {0xDEAD0000u, 0, 0, 0}, turn[9], turn_a[9], n;
        model(cost || c % 3 ? 0 : 50);
        salt = rnd();
        if (f == 0) arguments[1] = MODEL;
        else if (f < 3) { arguments[1] = ACTOR; arguments[2] = MODEL; }
        else { arguments[1] = BOX; arguments[2] = MODEL; arguments[3] = rnd() & (below(2) ? ~0u : ~0xFFu); }
        g_eax = rnd(); g_ecx = BONES; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        memcpy(GPTR(SP), arguments, 16);
        nc_save(&in);
        memcpy(before, GPTR(BONES), SIZE); memcpy(turn, GPTR(TURN), 36);
        recorded = 0;
#define RUN(n, name, which) case n: if (cost) BEGIN(2 * n + which); name(); if (cost) END(2 * n + which); break
        switch (f) { RUN(0, sub_004075E0__lifted, 0); RUN(1, sub_0040A475__lifted, 0); RUN(2, sub_0040993A__lifted, 0); RUN(3, sub_004094E4__lifted, 0); }
        nc_save(&a);
        n = recorded; memcpy(log_a, record, sizeof record);
        memcpy(want, GPTR(BONES), SIZE); memcpy(turn_a, GPTR(TURN), 36);
        memcpy(GPTR(BONES), before, SIZE); memcpy(GPTR(TURN), turn, 36);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 16);
        recorded = 0;
        switch (f) { RUN(0, sub_004075E0, 1); RUN(1, sub_0040A475, 1); RUN(2, sub_0040993A, 1); RUN(3, sub_004094E4, 1); }
        nc_save(&b);
        if (f == 0 || f == 2) a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (!why && n != recorded) why = "number of calls";
        for (uint32_t i = 0; i < n && !why; ++i) if (!same_float(log_a[i], record[i])) why = "calls";
        for (int i = 0; i < 9 && !why; ++i) if (!same_float(turn_a[i], MEM32(TURN + 4 * i))) why = "matrix";
        for (uint32_t i = 0; i < SIZE && !why; i += 4) {
            uint32_t w;
            memcpy(&w, want + i, 4);
            if (!same_float(w, MEM32(BONES + i))) { why = "memory"; printf("at %x: %x, lifted %x\n", BONES + i, MEM32(BONES + i), w); }
        }
        if (why && ++bad < 9) printf("case %u of %d: %s (%u points, %u bones)\n", c, f, why, MEM32(MODEL + 0xE0), MEM32(MODEL + 0xE8));
    }
    printf("%u cases of 4, %u mismatches\n", cases, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("pose", HARNESS, NAMES, ["pose.c"], ["points by their bones", "points of an actor", "origins of the bones", "box of the bones"], cases=20000, cost_cases=200,
        plain=["sub_00409A6B", "sub_00402711", "sub_00405515", "sub_00406FAA", "sub_0040128F", "sub_004022C5", "sub_00404A11", "sub_0060EDE0"])
