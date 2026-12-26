"""android/native/particle_update.c (0x51E210) against the lifted body with its lifted leaves, aarch64.

The harness plays the scripts and the other engine calls: each is logged with esp, arguments, the particles, the globals and the
variables at that moment, and changes what the original's could change (age, place, result, new particles at the end). Compared: the
log, the particles, globals, esp, the callee-saved registers, the x87 stack; eax, ecx and edx are dead (a void function)."""
from native_case import run

NAMES = ["sub_0051E210"]
HARNESS = r"""
#define SP 0x90000u
#define PARTICLES 0x100000u
#define KINDS_AT 0x120000u
#define ENTITIES_AT 0x130000u
#define ROOMS_AT 0x150000u
#define VARS 0x87E1998u
void sub_0051E210(void);
void sub_0051E210__lifted(void);
void sub_005AD780(void);
void sub_005AD750(void);
static uint32_t entries[4000][8], called, state, ways[8];
static int cost;                /* counting: no hashes */
static uint32_t dice(uint32_t n) { state = state * 1664525u + 1013904223u; return (state >> 10) % n; }
static uint32_t mixed(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u + (h >> 15); }
static const uint32_t AT[] = {0x1BC0E84, 0x877C70C, 0x877C518, 0x6DCB78, 0x6DCB7C};
static uint32_t everything(void) {
    uint32_t h = 7;
    if (cost) return h;
    for (unsigned i = 0; i < sizeof AT / 4; ++i) h = mixed(h, MEM32(AT[i]));
    for (int i = 0; i < 64; ++i) h = mixed(h, MEM32(VARS + 4 * i));
    for (int i = 0; i < 12 * 0x45; ++i) h = mixed(h, MEM32(PARTICLES + 4 * i));
    return h;
}
static void note(uint32_t id, int self, int arguments) {
    if (called >= 4000) abort();
    uint32_t *e = entries[called++];
    memset(e, 0, 32);
    e[0] = id; e[1] = g_esp; e[2] = self ? g_ecx : 0; e[3] = everything();
    for (int i = 0; i < arguments; ++i) e[4 + i % 4] = mixed(e[4 + i % 4], MEM32(g_esp + 4 + 4 * i));
    g_ecx = dice(1u << 20); g_edx = dice(1u << 20); g_eax = dice(1u << 20);
}
#define PLAYED(name, self, arguments, pops, action) void name(void) { note(__COUNTER__, self, arguments); action; g_esp += 4 + 4 * (pops); }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static float near_zero(void) { return ((int)dice(4001) - 2000) * 0.37f; }
static void scripted(void) {
    uint32_t p = MEM32(g_esp + 8), count = MEM32(0x1BC0E84);
    switch (dice(12)) {
    case 0: MEM32(p + 0x64) = -1; if (dice(2)) MEM32(p + 0x68) = -1; ++ways[0]; break;
    case 1: MEM32(p + 0x68) = 0; break;
    case 2: put(p + 0x1C, near_zero() - 131072.0f); break;
    case 3: if (count < 12) { memcpy(GPTR(PARTICLES + 0x114 * count), GPTR(p), 0x114); MEM32(0x1BC0E84) = count + 1; ++ways[1]; } break;
    case 4: put(p + 0x24, near_zero()); break;
    }
    MEM32(0x877C70C) = dice(3) ? 0 : dice(2) ? 0x114 : 1 + dice(5);
}
PLAYED(sub_0040A880, 0, 2, 0, scripted())
PLAYED(sub_0040B258, 1, 1, 1, g_eax = dice(2) ? 0x170000 + 16 * dice(9) : 0)
PLAYED(sub_004097E1, 1, 1, 1, )
PLAYED(sub_00407CE8, 1, 1, 1, g_eax = dice(4))
PLAYED(sub_00403E3B, 0, 3, 0, if (dice(3) == 0) MEM32(MEM32(g_esp + 4) + 0x64) = -1; ++ways[2])
PLAYED(sub_004098C2, 0, 1, 0, MEM32(MEM32(g_esp + 4)) = dice(99); ++ways[3])
PLAYED(sub_00403279, 1, 1, 1, ++ways[4])
PLAYED(sub_0060E580, 0, 3, 0, memset(GPTR(MEM32(g_esp + 4)), MEM32(g_esp + 8), MEM32(g_esp + 12)))
PLAYED(sub_004021A3, 1, 7, 7, uint32_t to = MEM32(g_esp + 20); for (int i = 0; i < 23; ++i) put(to + 4 * i, near_zero()); ++ways[5])
void sub_0040829C(void) { sub_005AD780(); }
void sub_0040AAEC(void) { sub_005AD750(); }
static recomp_func_t resolve(uint32_t va) { (void)va; return NULL; }
static void world(unsigned odd) {
    static const uint32_t index[] = {0x877DE58, 0x877D1B4, 0x877D21C, 0x877D18C, 0x877D0A4, 0x877D0A8, 0x877D228, 0x877D078, 0x877D210};
    static const uint32_t place[] = {0, 1, 2, 3, 4, 5, 8, 12, 16};
    for (int i = 0; i < 64; ++i) MEM32(VARS + 4 * i) = rnd();
    for (int i = 0; i < 9; ++i) MEM32(index[i]) = place[i];
    put(VARS, cost || below(30) ? 0 : below(2) ? 1.0f : NAN); MEM32(VARS + 4) = cost || below(30) ? 0 : 1;
    if (!below(8)) put(VARS, -0.0f);
    MEM32(0x1BC0E7C) = PARTICLES; MEM32(0x1BC0E5C) = KINDS_AT; MEM32(0x6BA3BC) = ENTITIES_AT; MEM32(0x4AD1460) = ROOMS_AT;
    MEM32(0x877C520) = cost ? 40 : below(80); put(0x877C52C, cost ? 0.04f : below(20) ? below(200) * 0.001f : 0.0f);
    MEM32(0x1BC0E84) = cost ? 10 : below(9);
    MEM32(0x877C70C) = rnd(); MEM32(0x877C518) = rnd(); MEM32(0x6DCB78) = rnd(); MEM32(0x6DCB7C) = rnd();
    for (uint32_t k = 0; k < 8; ++k) { MEM32(KINDS_AT + 0x70 * k + 0x4C) = 1 + below(200); MEM32(KINDS_AT + 0x70 * k + 0x60) = below(2) ? 1 + below(200) : 0; }
    for (uint32_t k = 0; k < 4; ++k) {
        for (int i = 0xF4; i < 0x148; i += 4) put(ENTITIES_AT + 6140 * k + i, coordinate(odd));
        put(ENTITIES_AT + 6140 * k + 0x17F4, below(5) ? below(100) * 0.04f : 0.0f);
        for (int i = 0; i < 0x28; i += 4) put(ROOMS_AT + 1156 * k + i, coordinate(odd));
    }
    for (uint32_t n = 0; n < 12; ++n) {
        uint32_t p = PARTICLES + 0x114 * n;
        for (int i = 0; i < 0x114; i += 4) put(p + i, coordinate(odd));
        MEM32(p) = below(8); MEM32(p + 4) = (rnd() & ~0x8000u) | (cost || below(12) ? 0 : 0x8000);
        for (int i = 0x18; i < 0x24; i += 4) if (cost || below(12)) put(p + i, 4000.0f + below(90000) * 0.7f);
        if (below(4) == 0) put(p + 0x1C, -(float)below(140000));
        for (int i = 0x24; i < 0x48; i += 4) if (cost || below(3)) put(p + i, below(4000) * 0.3f - 600.0f);
        for (int i = 0x84; i < 0xA4; i += 4) if (cost || below(12)) put(p + i, below(5) * 0.05f);
        MEM32(p + 0x64) = below(3000); MEM32(p + 0x68) = cost || below(5) ? 9000 : below(3000);
        MEM32(p + 0x6C) = cost || below(4) ? below(20) : below(90);
        MEM32(p + 0x74) = below(2) ? rnd() : 0; MEM32(p + 0xA8) = rnd();
        MEM32(p + 0xD0) = cost || below(6) ? 0 : below(3) ? below(500) : (uint32_t)-5;
        MEM32(p + 0xDC) = cost || below(3) ? 0 : 1 + below(3);
    }
}
static const struct { uint32_t at, size; } KEPT[] = {{PARTICLES, 12 * 0x114}, {VARS, 256}, {0x1BC0E84, 4}, {0x877C70C, 4}, {0x877C518, 4}, {0x6DCB78, 8}};
static void globals_kept(int back) {
    static uint8_t held[8192];
    uint32_t n = 0;
    for (unsigned i = 0; i < sizeof KEPT / sizeof *KEPT; n += KEPT[i++].size)
        if (back) memcpy(GPTR(KEPT[i].at), held + n, KEPT[i].size); else memcpy(held + n, GPTR(KEPT[i].at), KEPT[i].size);
    if (n > sizeof held) abort();
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, total = 0;
    static __typeof__(entries) want;
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t want_called, want_all, seed = rnd(), first = 0;
        world(c % 4 ? 0 : 60);
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u;
        nc_save(&in);
        globals_kept(0); state = seed; called = 0;
        if (cost) BEGIN(0);
        sub_0051E210__lifted();
        if (cost) END(0);
        nc_save(&a);
        want_called = called; memcpy(want, entries, called * sizeof *entries); want_all = everything();
        nc_load(&in);
        globals_kept(1); state = seed; called = 0;
        MEM32(SP) = 0xDEAD0000u;
        if (cost) BEGIN(1);
        sub_0051E210();
        if (cost) END(1);
        nc_save(&b);
        a.eax = b.eax = a.ecx = b.ecx = a.edx = b.edx = 0;
        why = nc_differs(&a, &b);
        if (called != want_called) why = "number of calls";
        else if (memcmp(want, entries, called * sizeof *entries)) why = "calls";
        else if (everything() != want_all) why = "memory";
        total += called;
        if (why && ++bad < 6) {
            while (first < called && first < want_called && !memcmp(want[first], entries[first], 32)) ++first;
            printf("case %u: %s (%u calls, lifted %u), first at %u\n", c, why, called, want_called, first);
            for (int i = 0; i < 8; ++i) printf("  %x/%x", want[first][i], entries[first][i]);
            printf("\n");
        }
    }
    printf("%u frames, %u calls (both: back %u, new %u, events %u, sounds %u, attached %u, paths %u), %u mismatches\n", cases, total, ways[0], ways[1], ways[2], ways[3], ways[4], ways[5], bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("particle_update", HARNESS, NAMES, ["particle_update.c"], ["frame of 10 particles"], cases=20000, cost_cases=100,
        plain=["sub_00409A98", "sub_0040A0DD", "sub_005AD780", "sub_005AD750"])
