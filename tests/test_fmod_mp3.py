"""Compare android/host/cryo_fmod_mp3.c with the lifted FMOD layer 3 decoder on random streams.

The kernels are NEON, so the program is built with the NDK clang and run by qemu-aarch64 in WSL.
usage: test_fmod_mp3.py <dump of guest 0x0A090000, 512 KB, from the running game> [rounds]
"""
import os
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_host_runtime_test import linux_path
from run_native_diff_game_test import ROOT, extract

HARNESS = r"""
#include "host.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

void sub_0A0506B0(void);
void sub_0A0520F6(void);
void sub_0A052B79(void);
void sub_0A04E656(void);
int void_cryo_fmod_mp3_dequantize(void);
int void_cryo_fmod_mp3_antialias(void);
int void_cryo_fmod_mp3_hybrid(void);
int void_cryo_fmod_mp3_synth(const float *a, uint32_t phase, const float *w, float scale, uint16_t cw, int16_t out[32]);

uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw = 0x027F, g_fpu_sw, g_fpu_tw = 0x0FFF;
uint8_t g_fpu_c1, g_fpu_irregular;
unsigned g_fpu_top_bias, g_fpu_fast_limit;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[RECOMP_X87_SLOTS];
int64_t g_st_i64_win[RECOMP_X87_SLOTS];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);
void void_log(const char *fmt, ...) { (void)fmt; }
/* the seams of the lifted bodies are off: they are the reference */
int void_cryo_fmod_decodeloop(uint32_t *r) { (void)r; return 0; }
int void_cryo_fmod_synth(void) { return 0; }

static uint64_t seed = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)(seed >> 16); }
static float noise(void) { return (float)(int32_t)rnd() / 2147483648.0f; }

#define CODEC 0x100000u
#define STATE 0x110000u
#define INFO 0x120000u
#define SCF 0x121000u
#define STREAM 0x130000u
#define XR 0x140000u
#define TS 0x150000u
#define SP 0x50000u
static void call(int args, const uint32_t *arg)
{
    g_ecx = CODEC; g_ebx = 0xB1; g_esi = 0x51; g_edi = 0xD1; g_ebp = 0xEB; g_esp = SP;
    g_fp_sp = 128; g_fp_top = 0;
    MEM32(SP) = 0xDEAD0000u;
    for (int i = 0; i < args; ++i) MEM32(SP + 4 + 4 * i) = arg[i];
}
static void returned(const char *who, int args, uint32_t want)
{
    if (g_eax != want || g_esp != SP + 4u + 4u * args || g_ebx != 0xB1 || g_esi != 0x51 || g_edi != 0xD1 || g_ebp != 0xEB || g_fp_sp != 128) {
        printf("%s: registers eax %x (want %x) esp %x fp %d\n", who, g_eax, want, g_esp - SP, g_fp_sp);
        exit(1);
    }
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }
static uint32_t gain_table;      /* guest address of gainpow2[0] */

static void find_gain(void)
{
    for (uint32_t at = 0x0A0F0000u; at < 0x0A10F000u; at += 4) {
        const float *p = (const float *)GPTR(at);
        int i;
        for (i = 0; i < 370; ++i) if (fabs(p[i] / pow(2.0, -0.25 * (i - 256 + 210)) - 1.0) > 1e-6) break;
        if (i == 370) { gain_table = at; return; }
    }
    printf("gainpow2 not found\n"); exit(2);
}

static void random_info(int big_max)
{
    static const int long_ends[22] = { 4, 8, 12, 16, 20, 24, 30, 36, 44, 52, 62, 74, 90, 110, 134, 162, 196, 238, 288, 342, 418, 576 };
    uint32_t *gr = (uint32_t *)GPTR(INFO);
    for (int i = 0; i < 29; ++i) gr[i] = rnd();
    gr[2] = rnd() % 4 ? rnd() % (big_max + 1) : rnd() % 30;
    gr[4] = rnd() % 4;
    gr[5] = gr[4] == 2 && rnd() % 2;
    for (int i = 0; i < 3; ++i) gr[6 + i] = rnd() % 32;
    int a = rnd() % 16, b = a + 1 + rnd() % 8;
    gr[17] = long_ends[a] >> 1; gr[18] = long_ends[b > 21 ? 21 : b] >> 1;
    if (gr[4] == 2) { gr[17] = 18; gr[18] = 288; }
    gr[19] = rnd() & 1; gr[20] = rnd() & 1; gr[21] = rnd() & 1;
    uint32_t pow2gain = gain_table + (256 - rnd() % 256 + (rnd() & 1) * 2) * 4u;
    gr[25] = pow2gain;
    for (int i = 0; i < 3; ++i) gr[22 + i] = pow2gain + ((rnd() % 8) << 3) * 4u;
    for (int i = 0; i < 40; ++i) MEM32(SCF + 4 * i) = rnd() % 16;
}

static void dequantize_test(long rounds)
{
    static uint32_t before[29], info[2][29], out[2][640], where[2][2];
    static unsigned long fallback, errors, kind[4], pairs, longest;
    for (long r = 0; r < rounds; ++r) {
        static const unsigned density[] = { 128, 128, 60, 20, 200, 110 };
        unsigned one = density[rnd() % 6];
        for (int i = 0; i < 1024; ++i) {
            uint8_t byte = 0;
            for (int k = 0; k < 8; ++k) byte = (uint8_t)(byte << 1 | ((rnd() & 255) < one));
            MEM8(STREAM + i) = byte;
        }
        random_info(r % 8 == 0 ? 288 : 120);
        uint32_t rate = rnd() % 9, start = rnd() % 8, used = rnd() % 60, word = STREAM + rnd() % 16, eax;
        MEM32(INFO + 4) = r % 3 ? 2000 + rnd() % 2096 : rnd() % 4096;
        memcpy(before, GPTR(INFO), sizeof before);
        uint32_t arg[5] = { XR, SCF, INFO, rate, used };
        int native = 0;
        for (int pass = 0; pass < 2; ++pass) {
            memcpy(GPTR(INFO), before, sizeof before);
            for (int i = 0; i < 640; ++i) MEM32(XR + 4 * i) = 0x7FC12345u;
            MEM32(STATE + 18612) = start; MEM32(STATE + 18616) = word;
            call(5, arg);
            if (pass) {
                native = void_cryo_fmod_mp3_dequantize();
                if (!native) {
                    if (memcmp(GPTR(INFO), before, sizeof before) || MEM32(STATE + 18612) != start || MEM32(STATE + 18616) != word) { printf("round %ld: a refused frame changed the state\n", r); exit(1); }
                    break;
                }
            } else { sub_0A0506B0(); eax = g_eax; }
            if (pass) returned("dequantize", 5, eax);
            memcpy(info[pass], GPTR(INFO), sizeof before);
            memcpy(out[pass], GPTR(XR), sizeof out[0]);
            where[pass][0] = MEM32(STATE + 18612); where[pass][1] = MEM32(STATE + 18616);
        }
        if (!native) { ++fallback; errors += eax != 0; continue; }
        ++kind[before[4]]; pairs += before[2]; if (before[2] > longest) longest = before[2];
        if (memcmp(info[0], info[1], sizeof before) || memcmp(out[0], out[1], sizeof out[0]) || memcmp(where[0], where[1], sizeof where[0])) {
            printf("dequantize round %ld: type %u mixed %u big %u r1 %u r2 %u rate %u total %u tables %u %u %u: differs\n", r, before[4], before[5], before[2], before[17], before[18], rate,
                   before[1] - used, before[6], before[7], before[8]);
            printf("  position %x+%u  %x+%u\n", where[0][1] - STREAM, where[0][0], where[1][1] - STREAM, where[1][0]);
            for (int i = 0; i < 29; ++i) if (info[0][i] != info[1][i]) printf("  info %d: %x %x (before %x)\n", i, info[0][i], info[1][i], before[i]);
            for (int i = 0, n = 0; i < 640 && n < 12; ++i) if (out[0][i] != out[1][i]) { ++n; printf("  x[%d]: %08x %08x\n", i, out[0][i], out[1][i]); }
            exit(1);
        }
    }
    printf("dequantize: %ld frames; %lu native and bit-equal (types %lu %lu %lu %lu, %lu pairs, longest %lu), %lu left to the lifted body (%lu of them errors)\n",
           rounds, rounds - fallback, kind[0], kind[1], kind[2], kind[3], pairs, longest, fallback, errors);
}

static double worst(const float *a, const float *b, int n) { double w = 0; for (int i = 0; i < n; ++i) { double d = fabs((double)a[i] - b[i]); if (!(d <= w)) w = d; } return w; }

static void filter_test(long rounds)
{
    static float in[576], x[2][576], ts[2][576], overlap[4 * 576], over[2][4 * 576];
    double alias = 0, bank = 0;
    unsigned long refused = 0;
    for (long r = 0; r < rounds; ++r) {
        uint32_t type = rnd() % 4, mixed = rnd() % 4 == 0, limit = rnd() % 33, channel = rnd() & 1, buffer = rnd() & 1;
        MEM32(INFO + 16) = type; MEM32(INFO + 20) = mixed; MEM32(INFO + 64) = limit;
        for (int i = 0; i < 576; ++i) in[i] = i < (int)limit * 18 || r % 5 == 0 ? noise() * 32768.0f : 0.0f;
        for (int i = 0; i < 4 * 576; ++i) overlap[i] = noise() * 32768.0f;
        uint32_t args[2] = { XR, INFO };
        for (int pass = 0; pass < 2; ++pass) {
            memcpy(GPTR(XR), in, sizeof in);
            call(2, args);
            if (!pass) sub_0A0520F6();
            else { uint32_t eax = 0; if (!void_cryo_fmod_mp3_antialias()) { ++refused; sub_0A0520F6(); eax = g_eax; } returned("antialias", 2, eax); }
            memcpy(x[pass], GPTR(XR), sizeof in);
        }
        double d = worst(x[0], x[1], 576);
        if (!(d <= alias)) alias = d;
        uint32_t arg[4] = { XR, TS, channel, INFO }, slot[2][2];
        for (int pass = 0; pass < 2; ++pass) {
            memcpy(GPTR(XR), x[0], sizeof in);
            memcpy(GPTR(STATE + 9284), overlap, sizeof overlap);
            MEM32(STATE + 18620 + 4 * channel) = buffer; MEM32(STATE + 18620 + 4 * (1 - channel)) = 1;
            for (int i = 0; i < 576; ++i) MEM32(TS + 4 * i) = 0x7FC12345u;
            call(4, arg);
            if (!pass) sub_0A052B79();
            else { if (!void_cryo_fmod_mp3_hybrid()) { printf("hybrid refused\n"); exit(1); } returned("hybrid", 4, 0); }
            memcpy(ts[pass], GPTR(TS), sizeof in);
            memcpy(over[pass], GPTR(STATE + 9284), sizeof overlap);
            slot[pass][0] = MEM32(STATE + 18620); slot[pass][1] = MEM32(STATE + 18624);
        }
        if (memcmp(slot[0], slot[1], 8)) { printf("hybrid: buffer index\n"); exit(1); }
        d = worst(ts[0], ts[1], 576);
        double e = worst(over[0], over[1], 4 * 576);
        double peak = 1.0;
        for (int i = 0; i < 576; ++i) if (fabs(ts[0][i]) > peak) peak = fabs(ts[0][i]);
        for (int i = 0; i < 4 * 576; ++i) if (fabs(over[0][i]) > peak) peak = fabs(over[0][i]);
        d /= peak; e /= peak;
        if (!(d < 5e-6) || !(e < 5e-6)) {
            printf("hybrid round %ld: type %u mixed %u limit %u: ts %g overlap %g of the peak\n", r, type, mixed, limit, d, e);
            for (int i = 0, n = 0; i < 576 && n < 12; ++i) if (!(fabs(ts[0][i] - ts[1][i]) < 0.1)) { ++n; printf("  ts[%d][%d] %g %g\n", i / 32, i % 32, ts[0][i], ts[1][i]); }
            for (int i = 0, n = 0; i < 2304 && n < 12; ++i) if (!(fabs(over[0][i] - over[1][i]) < 0.1)) { ++n; printf("  overlap[%d][%d][%d] %g %g\n", i / 576, i % 576 / 18, i % 18, over[0][i], over[1][i]); }
            exit(1);
        }
        if (d > bank) bank = d;
        if (e > bank) bank = e;
    }
    printf("filters: %ld granules at full scale 32768: antialias off by at most %.4f, hybrid by %.2g of the peak (antialias left to the lifted body: %lu)\n", rounds, alias, bank, refused);
    if (!(alias < 0.1)) exit(1);
}

static void synth_test(long rounds)
{
    unsigned long samples = 0, differ = 0, clipped = 0;
    float scale;
    memcpy(&scale, GPTR(0x0A0931F8u), 4);
    for (long r = 0; r < rounds; ++r) {
        uint32_t phase = rnd() % 16, stride = 1 + rnd() % 2;
        float size = r % 3 == 0 ? 1.0f : r % 3 == 1 ? 0.3f : 0.02f;
        for (int i = 0; i < 17 * 16; ++i) { float v = noise() * size * (32768.0f / 32768.0f); if (scale < 100.0f) v *= 32768.0f; memcpy(GPTR(XR + 4 * i), &v, 4); }
        uint32_t arg[4] = { XR, phase, stride, TS };
        int16_t out[32];
        g_fpu_cw = 0x027F;
        call(4, arg);
        sub_0A04E656();
        if (!void_cryo_fmod_mp3_synth((const float *)GPTR(XR), phase, (const float *)GPTR(MEM32(0x0A0F5D30u) + (16u - phase) * 4u), scale, g_fpu_cw, out)) { printf("synth refused\n"); exit(1); }
        for (int i = 0; i < 32; ++i, ++samples) {
            int want = (int16_t)MEM16(TS + i * stride * 2), d = abs(want - out[i]);
            clipped += want == 32767 || want == -32768;
            differ += d != 0;
            if (d > 1) { printf("synth round %ld phase %u sample %d: %d %d\n", r, phase, i, want, out[i]); exit(1); }
        }
    }
    printf("synth: %lu samples, %lu off by one, %lu clipped (scale %g)\n", samples, differ, clipped, scale);
}

static void speed(void)
{
    double t[4][2];
    int n = 3000;
    random_info(120);
    MEM32(INFO + 4) = 3500; MEM32(INFO + 8) = 110; MEM32(INFO + 16) = 0; MEM32(INFO + 20) = 0;
    MEM32(INFO + 24) = 13; MEM32(INFO + 28) = 8; MEM32(INFO + 32) = 5; MEM32(INFO + 68) = 26; MEM32(INFO + 72) = 67;
    for (int i = 0; i < 1024; ++i) MEM8(STREAM + i) = (uint8_t)rnd();
    for (int pass = 0; pass < 2; ++pass) {
        uint32_t deq[5] = { XR, SCF, INFO, 0, 40 }, al[2] = { XR, INFO }, hy[4] = { XR, TS, 0, INFO }, sy[4] = { XR, 5, 2, TS };
        int16_t out[32];
        double a = now();
        for (int i = 0; i < n; ++i) { MEM32(STATE + 18612) = 3; MEM32(STATE + 18616) = STREAM; call(5, deq); if (!pass) sub_0A0506B0(); else if (!void_cryo_fmod_mp3_dequantize()) { printf("speed: refused\n"); exit(1); } }
        t[0][pass] = (now() - a) / n; a = now();
        for (int i = 0; i < n; ++i) { call(2, al); if (!pass) sub_0A0520F6(); else void_cryo_fmod_mp3_antialias(); }
        t[1][pass] = (now() - a) / n;
        for (int i = 0; i < 576; ++i) { float v = noise(); memcpy(GPTR(XR + 4 * i), &v, 4); }
        MEM32(INFO + 64) = 22; MEM32(STATE + 18620) = 0; a = now();
        for (int i = 0; i < n; ++i) { call(4, hy); if (!pass) sub_0A052B79(); else void_cryo_fmod_mp3_hybrid(); }
        t[2][pass] = (now() - a) / n; a = now();
        for (int i = 0; i < n; ++i) { call(4, sy); if (!pass) sub_0A04E656(); else void_cryo_fmod_mp3_synth((const float *)GPTR(XR), 5, (const float *)GPTR(MEM32(0x0A0F5D30u) + 44u), 1.0f, 0x027F, out); }
        t[3][pass] = (now() - a) / n;
    }
    static const char *name[4] = { "dequantize", "antialias", "hybrid", "synth" };
    for (int i = 0; i < 4; ++i) printf("speed %s: lifted %.0f ns, native %.0f ns per call\n", name[i], t[i][0], t[i][1]);
}

int main(int argc, char **argv)
{
    long rounds = strtol(argv[2], 0, 10);
    void *m = mmap((void *)ADDR(0), 0x100000000ull, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED | MAP_NORESERVE, -1, 0);
    if (m != (void *)ADDR(0)) { perror("mmap"); return 2; }
    FILE *image = fopen(argv[1], "rb");
    if (!image || fread(GPTR(0x0A090000u), 1, 0x80000, image) != 0x80000) { perror(argv[1]); return 2; }
    fclose(image);
    setvbuf(stdout, 0, _IONBF, 0);
    find_gain();
    MEM32(CODEC + 0xF4) = STATE;
    dequantize_test(rounds);
    filter_test(rounds / 4 + 1);
    synth_test(rounds / 4 + 1);
    speed();
    return 0;
}
"""


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    scratch = ROOT / "build" / "fmod_mp3"
    scratch.mkdir(parents=True, exist_ok=True)
    sources = [(ROOT / "generated/fmodex" / f).read_bytes() for f in ("functions_0015.c", "functions_0016.c")]
    names = ["sub_0A0506B0", "sub_0A0520F6", "sub_0A052B79", "sub_0A04E656", "sub_0A04D483", "sub_0A05216F", "sub_0A0526B9"]
    bodies = [extract(next(t for t in sources if b"\nvoid %s(void) {" % n.encode() in t), n) for n in names]
    # an applied entry seam would compare the kernels with themselves
    bodies = [re.sub(rb"    extern int void_cryo_fmod_mp3_\w+\(void\);\n    if \(void_cryo_fmod_mp3_\w+\(\)\) return;\n", b"", b) for b in bodies]
    declarations = b"".join(b"void %s(void);\n" % n.encode() for n in names)
    (scratch / "lifted.c").write_bytes(b'#include "recomp_types.h"\n' + declarations + b"\n".join(bodies) + b"\n")
    (scratch / "harness.c").write_text(HARNESS, encoding="utf-8")
    sdk = Path(os.environ.get("ANDROID_HOME") or os.environ.get("LOCALAPPDATA", "") + "/Android/Sdk")
    clang = sdk / "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    common = [str(clang), "--target=aarch64-linux-android29", "-O2", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off", "-fno-math-errno",
              "-DRECOMP_X87_WINDOW", "-w", "-I" + str(ROOT / "android/runtime"), "-I" + str(ROOT / "android/host")]
    objects = []
    for source, flags in ((scratch / "lifted.c", ["-DRECOMP_GENERATED_CODE"]), (scratch / "harness.c", []), (ROOT / "android/host/cryo_fmod_mp3.c", ["-mcpu=cortex-a76"])):
        objects.append(str(scratch / (source.stem + ".o")))
        subprocess.run(common + flags + ["-c", str(source), "-o", objects[-1]], check=True)
    output = scratch / "test"
    subprocess.run([str(clang), "--target=aarch64-linux-android29", "-static", *objects, "-lm", "-o", str(output)], check=True)
    prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
    subprocess.run(prefix + ["qemu-aarch64", linux_path(output), linux_path(Path(sys.argv[1]).resolve()), sys.argv[2] if len(sys.argv) > 2 else "20000"], check=True)


if __name__ == "__main__":
    main()
