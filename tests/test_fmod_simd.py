"""NEON loops of the FMOD kernels (android/host/cryo_fmod_simd.inc) against the scalar ones of cryo_fmod_mix.c, which the
run_fmod_*_test.py scripts compare with the lifted code.   usage: [cases] [seeds] [raw]"""
import module_case

HARNESS = r"""
void void_regs_save(void *r) {} void void_regs_load(const void *r) {}
void void_machine_unlocked_begin(void) {} void void_machine_unlocked_end(void) {}
void void_fatal(const char *f, ...) { printf("fatal %s\n", f); abort(); }
int void_cryo_fmod_biquad(uint32_t state, uint32_t input, uint32_t output, uint32_t frames);
int void_cryo_fmod_lowpass(uint32_t state, uint32_t input, uint32_t output, uint32_t frames);
int void_cryo_fmod_ssemix(uint32_t *phase, uint32_t *source, uint32_t *output, uint32_t *pairs, uint32_t step, uint32_t stride, uint32_t stack);
extern int cryo_fmod_simd_mode;
#define OBJ 0x9000000u
#define SPAN 0x30000u
#define SRC (OBJ + 0x4000)
#define DST (OBJ + 0x20000)
static float sample(unsigned kind) { return kind == 0 ? coordinate(12) : kind == 1 ? ((float)((int)below(65536) - 32768)) / 32768 : below(3) ? 0.0f : 1e-41f * (float)below(100); }
static uint8_t copy_of[2][SPAN];
int main(int argc, char **argv)
{
    unsigned cases = atoi(argv[2]), seed = atoi(argv[3]), payloads = 0, moved = 0, taken = 0; int cost = seed == 99;
    nc_map(); nc_image(argv[1]); nc_seed ^= seed * 0x1234567ull * 2654435761ull;
    const uint32_t biases[2] = { MEM32(0x0A0A1708u), MEM32(0x0A0A1DCCu) };
    for (unsigned n = 0; n < cases; ++n) {
        static const uint32_t counts[] = { 1, 2, 3, 4, 5, 7, 8, 31, 64, 100, 255, 256, 1024, 2048 };
        uint32_t frames = cost ? 1024 : counts[below(14)], what = n % 3, source = SRC + 4 * below(8), to = DST + 4 * below(9), kind = cost ? 1 : below(3), odd = below(6) == 0;
        if (below(9) == 0 && what < 2) to = source;
        for (uint32_t k = 0; k < 0x600; k += 4) *(float *)ADDR(OBJ + k) = (float)((int)below(2001) - 1000) / (odd ? 900 : 4000);
        *(float *)ADDR(OBJ + 0x228) = 1.0f + (float)below(1000) / 1000;
        if (what < 2) for (uint32_t k = 0; k < 2 * frames + 8; ++k) *(float *)ADDR(source + 4 * k) = sample(kind);
        else for (uint32_t k = 0; k < 0x4000; ++k) MEM32(SRC + 4 * k) = rnd();
        MEM32(0x0A0A1708u) = biases[0] ^ (below(2) << 31); MEM32(0x0A0A1DCCu) = biases[1] ^ (below(2) << 31);
        uint32_t start[] = { rnd(), source / 4, to, frames / 2 }, step = rnd(), stride = below(5), after[2][4], bias[2][2]; int done[2];
        if (what == 2 && !stride) stride = below(2);
        memcpy(copy_of[0], (void *)ADDR(OBJ), SPAN);
        const uint32_t bias_in[2] = { MEM32(0x0A0A1708u), MEM32(0x0A0A1DCCu) };
        for (int set = 0; set < 2; ++set) {
            if (set) memcpy((void *)ADDR(OBJ), copy_of[0], SPAN);
            MEM32(0x0A0A1708u) = bias_in[0]; MEM32(0x0A0A1DCCu) = bias_in[1];
            cryo_fmod_simd_mode = set; memcpy(after[set], start, sizeof start);
            uint32_t *v = after[set];
#define CASE(k, call) case k: if (set) { BEGIN(2 * k + 1); done[1] = call; END(2 * k + 1); } else { BEGIN(2 * k); done[0] = call; END(2 * k); } break;
            switch (what) {
            CASE(0, void_cryo_fmod_biquad(OBJ, source, to, frames)) CASE(1, void_cryo_fmod_lowpass(OBJ, source, to, frames))
            CASE(2, void_cryo_fmod_ssemix(v, v + 1, v + 2, v + 3, step, stride, OBJ + SPAN + 0x1000))
            }
            bias[set][0] = MEM32(0x0A0A1708u); bias[set][1] = MEM32(0x0A0A1DCCu);
            if (!set) memcpy(copy_of[1], (void *)ADDR(OBJ), SPAN);
        }
        const char *bad = done[0] != done[1] ? "result" : memcmp(after[0], after[1], sizeof start) ? "positions" : memcmp(bias[0], bias[1], 8) ? "bias" : NULL; char why[100];
        for (unsigned k = 0; k < SPAN && !bad; k += 4) {
            uint32_t was = *(uint32_t *)(copy_of[1] + k), is = MEM32(OBJ + k);
            if (!same_float(was, is)) { sprintf(why, "+%x: %08x %08x", k, was, is); bad = why; }
            payloads += was != is; moved += was != *(uint32_t *)(copy_of[0] + k);
        }
        if (bad) { printf("case %u, kernel %u, %u frames: %s\n", n, what, frames, bad); return 1; }
        taken += done[1];
    }
    printf("%u calls equal, %u done natively, %u words written, %u NaN payloads differ\n", cases, taken, moved, payloads);
    return 0;
}
"""

if __name__ == "__main__":
    host = module_case.ROOT / "android/host"
    module_case.run("fmod_simd", "fmodex", HARNESS, ["biquad, 1024 frames, scalar / NEON", "low-pass, 1024 frames", "interpolation, 1024 output frames"],
                    cases=6000, seeds=6, cost_cases=300, plain=["sub_0A04E656", "sub_0A04DC08"], sources=[host / "cryo_fmod_mix.c", host / "cryo_fmod_mp3.c"])
