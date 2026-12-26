"""android/native/node_graph.c (0x52C800, 0x52D8A0, 0x572230) against the lifted bodies with their callees, aarch64 under qemu.

The harness plays the virtual functions: it logs this, the stack pointer and the arguments, writes the results, and changes some of the
state that the loops read. The bodies of 0x572230 also hang on actors of PhysXCore, with its lifted methods. Compared: the log, all objects, esp, the callee-saved registers and the x87 stack."""
from native_case import run

NAMES = ["sub_0052C800", "sub_0052D8A0", "sub_00572230"]
HARNESS = r"""
#define GRAPH 0x100000u
#define OBJECTS 0x101000u
#define END_OF_OBJECTS 0x140000u
#define SP 0x90000u
#define ACTORS 0x182B1FD4u
#define CORES 0x182A5E1Cu
#define OTHER 0x18300000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static uint32_t calls[20000][5], called, salt, free_at, nodes[4096], node_count;
static int cost;
static void called_with(uint32_t which, int arguments) {
    if (cost) { g_esp += 4 + 4 * arguments; return; }
    uint32_t *c = calls[called++];
    if (called > 20000) abort();
    c[0] = which; c[1] = g_ecx; c[2] = g_esp; c[3] = MEM32(g_esp + 4); c[4] = arguments > 1 ? MEM32(g_esp + 8) : 0;
    if ((c[1] * 2654435761u ^ salt) % 23 == 0 && node_count) {       /* a virtual function that touches another node */
        uint32_t other = nodes[(c[1] ^ salt) % node_count];
        MEM32(other + 0x4C) ^= 1; MEM8(other + 0x60) ^= 1;
    }
    g_eax = c[1] * 3; g_ecx = g_edx = salt;
    g_esp += 4 + 4 * arguments;
}
static void ask(void) { called_with(1, 0); }
static void copy(void) { called_with(2, 2); }
static void position(void) { uint32_t out = MEM32(g_esp + 4), h = g_ecx ^ salt; called_with(3, 1); if (!cost) for (int i = 0; i < 3; ++i) MEM32(out + 4 * i) = bits_of((float)(int)(h * (i + 3)) * 1e-6f); }
static void rotation(void) { uint32_t out = MEM32(g_esp + 4), h = g_ecx ^ salt; called_with(4, 1); if (!cost) for (int i = 0; i < 9; ++i) MEM32(out + 4 * i) = bits_of((float)(int)(h * (i + 7)) * 1e-9f); }
void sub_0052D8A0__lifted(void);
static void quaternion(void) { uint32_t out = MEM32(g_esp + 4), h = g_ecx ^ salt; called_with(5, 1); for (int i = 0; i < 4; ++i) MEM32(out + 4 * i) = bits_of((float)(int)(h * (i + 7)) * 5e-10f); g_eax = out; }
static recomp_func_t resolve(uint32_t va) { return va == 0x11110030u ? quaternion : va == 0x11110004u ? ask : va == 0x11110008u ? copy : va == 0x11110028u ? position : va == 0x1111002Cu ? rotation : NULL; }
static uint32_t make(uint32_t bytes) {
    uint32_t at = free_at;
    free_at += bytes + 4 * below(8);
    if (free_at >= END_OF_OBJECTS) { fprintf(stderr, "objects full\n"); exit(3); }
    for (uint32_t i = 0; i < bytes; i += 4) MEM32(at + i) = rnd();
    return at;
}
#define TABLE 0x101000u
static void graph(int cost) {
    static uint32_t group_of[64], first[64], count_of[64];
    uint32_t groups = cost ? 12 : below(12), links = cost ? 40 : below(40), at, id = 0;
    free_at = OBJECTS + 0x100;
    for (int i = 0; i < 16; ++i) MEM32(TABLE + 4 * i) = 0x11110000u + 4 * i;
    for (int i = 0; i < 0x40; ++i) MEM32(GRAPH + 4 * i) = rnd();
    node_count = 0;
    at = make(4 * groups + 4) + 4;                       /* a pointer lies in front of the array: the original may read it */
    MEM32(GRAPH + 0x1C) = at; MEM32(GRAPH + 0x24) = groups;
    for (uint32_t g = 0; g <= groups; ++g) {
        uint32_t group = make(0x2C), n = cost ? 12 : below(14), array = make(4 * n + 4) + 4;
        MEM32(at + 4 * (g - 1)) = group;
        MEM32(group) = array; MEM32(group + 8) = n; MEM32(group + 0x28) = 100 + below(200);
        MEM8(group + 0x19) = below(2); MEM8(group + 0x18) = below(2);
        group_of[g] = MEM32(group + 0x28); first[g] = node_count; count_of[g] = n + 1;
        for (uint32_t k = 0; k <= n; ++k) {
            uint32_t node = make(0x6C);
            MEM32(array + 4 * (k - 1)) = node;
            MEM32(node) = TABLE; MEM32(node + 0x4C) = below(cost ? 12 : 3) == 0; MEM8(node + 0x60) = below(4) != 0; MEM32(node + 0x68) = below(40);
            nodes[node_count++] = node;
        }
    }
    at = make(LINK_BYTES * links + LINK_BYTES) + LINK_BYTES;
    MEM32(GRAPH + 0x0C) = at; MEM32(GRAPH + 0x14) = links;
    for (uint32_t i = 0; i <= links; ++i) {
        uint32_t link = at + LINK_BYTES * (i - 1), a = below(groups + 1), b = below(groups + 1);
        MEM32(link + 4) = id += 1 + below(3);
        if (cost) { a = a ? a : 1; b = b ? b : 1; }
        MEM32(link + 0x0C) = below(15) ? group_of[a] : 7; MEM32(link + 0x10) = MEM32(nodes[first[a] + below(count_of[a])] + 0x68);
        MEM32(link + 0x18) = below(15) ? group_of[b] : 7; MEM32(link + 0x1C) = MEM32(nodes[first[b] + below(count_of[b])] + 0x68);
    }
    MEM32(GRAPH + 0x34) = links; MEM32(GRAPH + 0x2C) = make(4 * links + 4);
    for (uint32_t i = 0; i < links; ++i) MEM32(MEM32(GRAPH + 0x2C) + 4 * i) = below(20) ? MEM32(at + LINK_BYTES * below(links) + 4) : below(3) - 1;
}
static void bodies(int cost) {
    uint32_t n = cost ? 30 : below(20), list, array;
    free_at = OBJECTS + 0x100;
    for (int i = 0; i < 16; ++i) MEM32(TABLE + 4 * i) = 0x11110000u + 4 * i;
    node_count = 0;
    MEM32(ACTORS + 0x28) = 0x18113E90u; MEM32(ACTORS + 0x2C) = 0x18116270u; MEM32(CORES + 4) = 0x180264C0u; MEM32(CORES + 8) = 0x180264F0u; MEM32(0x182A5538u) = 0x40000000u;
    list = make(0x20); array = make(0xAC * n + 4);
    MEM32(GRAPH + 4) = list; MEM32(list + 0x14) = array; MEM32(list + 0x1C) = n;
    for (uint32_t i = 0; i < n; ++i) MEM32(array + 0xAC * i + 8) = below(8) || cost ? make(0x20) : 0;
    for (uint32_t i = 0; i < n; ++i) if (MEM32(array + 0xAC * i + 8)) MEM32(MEM32(array + 0xAC * i + 8)) = TABLE;
    if (cost < 2 && (cost || below(4) == 0)) return;
    for (uint32_t i = 0; i < n; ++i) if (MEM32(array + 0xAC * i + 8) && (cost || below(6))) {
        uint32_t actor = make(0x70), core = cost || below(3) ? make(0x1A8) : 0;
        unsigned odd = below(3) ? 0 : 9;
        for (uint32_t k = 0x40; k < 0x70; k += 4) MEM32(actor + k) = bits_of(coordinate(odd));
        if (core) for (uint32_t k = 0x18C; k < 0x1A8; k += 4) MEM32(core + k) = bits_of(k < 0x19C && below(20) ? (float)((int32_t)below(2000001) - 1000000) * 1e-6f : coordinate(odd));
        if (core) MEM32(core) = cost || below(8) ? CORES : OTHER;
        MEM32(actor) = ACTORS; MEM32(actor + 0x20) = core;
        MEM32(array + 0xAC * i + 8) = actor;
    }
    MEM32(OTHER + 4) = 0x11110028u; MEM32(OTHER + 8) = 0x11110030u;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, total[4] = {0};
    static uint8_t before[END_OF_OBJECTS - GRAPH], want[END_OF_OBJECTS - GRAPH];
    static uint32_t want_calls[20000][5];
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) for (int k = 0; k < 4; ++k) {
        nc_regs in, a, b;
        const char *why;
        uint32_t want_called;
        if (k == 0) graph(cost);
        if (k >= 2) bodies(cost ? k - 1 : 0);
        salt = rnd();
        g_eax = rnd(); g_ecx = GRAPH; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u;
        nc_save(&in);
        uint32_t used = c % 32 ? (free_at + 0x1000 - GRAPH) & ~3u : sizeof before;      /* the emulator copies slowly */
        if (used > sizeof before) used = sizeof before;
        memcpy(before, GPTR(GRAPH), used);
        called = 0;
#define RUN(n, f) case n: if (cost) BEGIN(2 * n); f##__lifted(); if (cost) END(2 * n); break
        switch (k) { RUN(0, sub_0052C800); RUN(1, sub_0052D8A0); RUN(2, sub_00572230); RUN(3, sub_00572230); }
#undef RUN
        nc_save(&a);
        want_called = called; memcpy(want_calls, calls, called * sizeof *calls);
        memcpy(want, GPTR(GRAPH), used);
        memcpy(GPTR(GRAPH), before, used);
        nc_load(&in);
        MEM32(SP) = 0xDEAD0000u;
        called = 0;
#define RUN(n, f) case n: if (cost) BEGIN(2 * n + 1); f(); if (cost) END(2 * n + 1); break
        switch (k) { RUN(0, sub_0052C800); RUN(1, sub_0052D8A0); RUN(2, sub_00572230); RUN(3, sub_00572230); }
#undef RUN
        nc_save(&b);
        if (k == 1) a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        for (uint32_t i = 0; i < used && !why; i += 4) if (MEM32(GRAPH + i) != *(uint32_t *)(want + i) && (k < 2 || !same_float(MEM32(GRAPH + i), *(uint32_t *)(want + i)))) { why = "objects"; if (bad < 8) printf("+%x: %x, lifted %x\n", i, MEM32(GRAPH + i), *(uint32_t *)(want + i)); }
        if (called != want_called) why = "number of calls";
        else if (memcmp(calls, want_calls, called * sizeof *calls)) why = "calls";
        total[k] += called;
        if (why && ++bad < 9) printf("case %u, function %d: %s (%u calls, lifted %u)\n", c, k, why, called, want_called);
    }
    printf("%u cases of 4, virtual calls %u %u %u %u, %u mismatches\n", cases, total[0], total[1], total[2], total[3], bad);
    return bad != 0;
}
""".replace("LINK_BYTES", "0x30u")

if __name__ == "__main__":
    run("node_graph", HARNESS, NAMES, ["node_graph.c"], ["12 groups of 12 nodes", "40 links", "30 bodies (without what PhysXCore does)", "30 bodies with the methods of PhysXCore"], cases=5000, cost_cases=200,
        plain=["sub_0040467E", "sub_004013D9", "sub_00401FFF", "sub_004046C9", "sub_00403EEA", "sub_004053F8", "sub_00403F94", "sub_00408E18", "sub_0040369D", "sub_18113E90", "sub_18116270", "sub_180264C0", "sub_180264F0"],
        modules=["physxcore"])
