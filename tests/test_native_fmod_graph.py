"""Compare the DSP input traversal with the lifted FMOD body (including shared inputs and null tails)."""
import module_case

HARNESS = r"""
void sub_0A0384CF(void);
void sub_0A0384CF__lifted(void);
enum { BASE = 0x9000000, EDGES = BASE + 0x11000, STACK = BASE + 0x40000, SPAN = 0x20000, N = 128 };
static unsigned char original[SPAN], expected[SPAN];
static uint32_t node(unsigned i) { return BASE + i * 0x200; }
static void connect(unsigned i, unsigned from, unsigned edge, int empty) {
    uint32_t head = node(i) + 0x28, link = EDGES + edge * 16;
    MEM32(link) = MEM32(head);
    MEM32(link + 8) = empty ? 0 : node(from);
    MEM32(head) = link;
}
int main(int argc, char **argv) {
    unsigned cases = atoi(argv[2]), seed = atoi(argv[3]);
    nc_map();
    nc_seed ^= seed * 0x1234567ull;
    for (unsigned n = 0; n < cases; ++n) {
        unsigned count = seed == 99 ? 80 : n % 8 == 1 ? N : below(N) + 1;
        for (unsigned i = 0; i < count; ++i) {
            uint32_t at = node(i);
            MEM32(at + 0x28) = at + 0x28;
            MEM32(at + 0xE0) = at;
            MEM32(at + 0xFC) = rnd();
            MEM32(at + 0x100) = at + 0x108;
            MEM8(at + 0x108) = below(2) ? rnd() | 1 : 0;
            if (i) connect(seed == 99 ? (i-1)/2 : n%8 == 1 ? i-1 : below(i), i, i, 0);
        }
        if (seed != 99 && n % 4 == 2) connect(0, 0, N, 1);
        if (seed != 99 && n % 4 == 3 && count > 2) connect(0, count-1, N, 0);
        memcpy(original, GPTR(BASE), SPAN);
        nc_regs start = {.eax=rnd(), .ecx=BASE, .ebx=rnd(), .edx=rnd(), .esp=STACK, .esi=rnd(), .edi=rnd(), .ebp=rnd(), .fp_sp=128};
        nc_regs got[2];
        for (int set = 0; set < 2; ++set) {
            memcpy(GPTR(BASE), original, SPAN);
            nc_load(&start);
            g_backedges = 0;
            if (set) { BEGIN(1); sub_0A0384CF(); END(1); }
            else { BEGIN(0); sub_0A0384CF__lifted(); END(0); }
            nc_save(&got[set]);
            if (!set) memcpy(expected, GPTR(BASE), SPAN);
        }
        if (nc_differs(got,got+1) || got[0].ecx != got[1].ecx || got[0].edx != got[1].edx ||
            memcmp(expected, GPTR(BASE), SPAN)) { printf("mismatch at %u\n", n); return 1; }
    }
    printf("%u DSP graphs equal\n", cases);
    return 0;
}
"""

if __name__ == "__main__":
    module_case.run("fmod_graph", "fmodex", HARNESS, ["80 DSP nodes"], cases=2000, seeds=3,
                    cost_cases=100, lifted=["sub_0A0384CF"],
                    sources=[module_case.ROOT / "android/native/fmod_dsp_graph.c"])
