"""android/native/counter_clock.h with the stopwatch of small_leaves.c (0x452820): a simulated hardware counter (13, 19.2, 26 MHz, 1 GHz, or too
slow) runs beside the host's clock, which drifts against it by up to 100 millionths, stops for a while (a pause of the game) and misses the
time the device sleeps. Against the exact time: a stopwatch may be wrong by three ticks of 100 ns (and by a millisecond in or around a pause), and
never negative. The lifted stopwatch reads the exact clock at the same moment; the counts compare the two on the way without a new offset."""
import re
from native_case import ROOT, run

NAMES = ["sub_00405925", "sub_0040730B", "sub_00403F94", "sub_00404E08", "sub_00409A9D", "sub_00551840", "sub_00538750"]    # small_leaves.c
HARNESS = r"""
#define WATCH 0x20000000u
#define SP 0x90000u
void sub_00405925(void); void sub_00405925__lifted(void);
static double nanoseconds, host;                    /* since the start of the counter; what the host's clock says */
static uint64_t rate = 13000000;
static double drift;
static int stopped, reads;
uint64_t nc_counter(void) { return (uint64_t)(nanoseconds * (double)rate * 1e-9); }
uint64_t nc_rate(void) { return rate; }
uint64_t void_performance_counter(void) { ++reads; return (uint64_t)(host / 100.0) + 36000000000u; }
static void counter(void) { uint64_t t = void_performance_counter(); memcpy(GPTR(MEM32(g_esp + 4)), &t, 8); g_eax = 1; g_esp += 8; }
static void frequency(void) { MEM32(MEM32(g_esp + 4)) = 10000000; MEM32(MEM32(g_esp + 4) + 4) = 0; g_eax = 1; g_esp += 8; }
static recomp_func_t resolve(uint32_t va) { return va == 0x100u ? counter : va == 0x104u ? frequency : NULL; }
static void pass(double ns) { nanoseconds += ns; if (!stopped) host += ns * (1.0 + drift); }
static double watch(int lifted, int cost, uint32_t reset) {
    double seconds;
    MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = reset; g_esp = SP; g_ecx = WATCH + 0x40 * (uint32_t)lifted; g_fp_top = 0;
    if (lifted) { if (cost) BEGIN(0); sub_00405925__lifted(); if (cost) END(0); } else { if (cost) BEGIN(1); sub_00405925(); if (cost) END(1); }
    seconds = fp_pop();
    if (g_esp != SP + 8) { printf("esp\n"); exit(1); }
    return seconds;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, cheap = 0, all = 0, near_pause = 0;
    int cost = atoi(argv[3]) == 99;
    double changed = -1e18, started = 0;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    MEM32(IMPORT_COUNTER) = 0x100u; MEM32(IMPORT_FREQUENCY) = 0x104u;
    rate = (uint64_t[]){13000000, 19200000, 26000000, 1000000000, 1000000}[cost ? 0 : atoi(argv[3]) % 5];
    nanoseconds = 1e9 * (1 + rnd() % 2000000); host = 5e9;
    for (uint32_t c = 0; c < cases; ++c) {
        double exact, got;
        uint32_t steps = 1 + below(6), reset = below(2);
        if (!cost) {
            if (below(200) == 0) drift = ((int32_t)below(200) - 100) * 1e-6;
            if (below(300) == 0) { stopped = !stopped; changed = nanoseconds; }
            if (below(300) == 0) { nanoseconds += 1e9 * (double)below(100000); changed = nanoseconds; }      /* asleep: only the counter goes on */
        }
        if (cost ? c % 20 == 0 : below(6) == 0) {
            MEM32(WATCH + 0x20) = MEM32(WATCH + 0x60) = 0;
            watch(1, 0, 0); watch(0, 0, 0);
            started = nanoseconds;
            if (MEM64(WATCH) != 10000000 || MEM64(WATCH + 8) != MEM64(WATCH + 16)) ++bad;
        }
        for (uint32_t i = 0; i < steps; ++i) pass(cost ? 300.0 : below(4) ? (double)below(3000) : below(3) ? (double)below(3000000) : 1e6 * (double)below(100));
        reads = 0;
        got = watch(0, cost, reset);
        if (!cost) { cheap += reads == 0; ++all; }
        exact = watch(1, cost, reset);
        /* a tick for each end, one for the drift since the offset, and the rounding to float; around a pause also the life of an offset */
        int around = stopped || changed > started - 1.1e6;
        near_pause += around;
        if (got < 0 || fabs(got - exact) > 3.01e-7 + exact * 1.3e-7 + (around ? 1.01e-3 : 0.0)) { ++bad; if (bad < 9) printf("case %u: %.9g, exact %.9g\n", c, got, exact); }
        if (reset) started = nanoseconds;
    }
    printf("rate %u: %u watches, %u of %u read only the counter, %u in or around a pause, %u mismatches\n", (unsigned)rate, cases, cheap, all, near_pause, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    text = "".join(p.read_text(encoding="utf-8", errors="replace") for p in (ROOT / "generated/cryostasis").glob("functions_00[01]*.c"))
    body = text[text.index("void sub_00405925(void) {"):]
    slots = re.findall(r"RECOMP_ICALL\(MEM32\((0x[0-9A-F]+)u?\)\)", body[:body.index("\n}\n")])
    defines = [f"-DIMPORT_COUNTER={slots[0]}u", f"-DIMPORT_FREQUENCY={slots[1]}u", "-DCOUNTER_READ=nc_counter", "-DCOUNTER_RATE=nc_rate",
               "-DFAST_WATCH=1"]
    run("counter_clock", HARNESS, NAMES, ["small_leaves.c"], ["stopwatch, clocks of the harness in both"], cases=60000, seeds=5, cost_cases=1000, defines=defines,
        plain=["sub_00408E18", "sub_0040369D"])
