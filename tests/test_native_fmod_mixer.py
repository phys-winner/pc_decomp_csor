"""Native mixer leaves of FMOD (android/native/fmod_mixer.c) against the lifted sub_0A02352E, sub_0A080CA0, sub_0A080D5C, sub_0A081230 and sub_0A081430.
usage: [cases] [seeds] [raw]"""
import module_case

HARNESS = r"""
void void_cpuid(uint32_t leaf, uint32_t subleaf) { g_eax = 0x6F0; g_ebx = 0; g_ecx = 0; g_edx = 0x07808111; }
void void_machine_unlocked_begin(void) {} void void_machine_unlocked_end(void) {}
void sub_0A090E52(void) { union { uint32_t u[2]; double d; } v = { { MEM32(g_esp + 4), MEM32(g_esp + 8) } }; fp_push(fabs(v.d)); g_esp += 4; }   /* fabs */
#define OBJ 0x9000000u
#define SPAN 0x20000u
#define SRC (OBJ + 0x4000)
#define DST (OBJ + 0xC000)
#define STACK (OBJ + 0x1F000)
void sub_0A02352E(void); void sub_0A080D5C(void); void sub_0A081230(void); void sub_0A02352E__lifted(void); void sub_0A080D5C__lifted(void); void sub_0A081230__lifted(void);
void sub_0A081430(void); void sub_0A081430__lifted(void);
void sub_0A080CA0(void); void sub_0A080CA0__lifted(void);
static recomp_func_t const bodies[5][2] = { { sub_0A02352E__lifted, sub_0A02352E }, { sub_0A080D5C__lifted, sub_0A080D5C }, { sub_0A081230__lifted, sub_0A081230 }, { sub_0A081430__lifted, sub_0A081430 }, { sub_0A080CA0__lifted, sub_0A080CA0 } };
static float sample(unsigned kind) { return kind == 0 ? coordinate(12) : kind == 1 ? ((float)((int)below(65536) - 32768)) / 32768 : below(3) ? 0.0f : 1e-41f * (float)below(100); }
static float level(void) { static const float some[] = { 0, 0, 1, 0.00009999f, 0.0001f, -0.0001f, -0.5f, 1e-5f }; return below(80) == 0 ? float_of(0x7FC00000u) : below(3) ? (float)below(1000) / 1000 : some[below(8)]; }
static uint8_t copy_of[2][SPAN];
int main(int argc, char **argv)
{
    unsigned cases = atoi(argv[2]), seed = atoi(argv[3]), kinds[5] = { 0 }, payloads = 0, moved = 0; int cost = seed == 99;
    nc_map(); nc_image(argv[1]); nc_seed ^= seed * 0x1234567ull * 2654435761ull;
    for (unsigned n = 0; n < cases; ++n) {
        static const uint32_t counts[] = { 0, 1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 31, 64, 100, 255, 256, 1024 };
        uint32_t frames = cost ? 1024 : counts[below(17)], what = n % 6, S = STACK, source = SRC + 4 * below(8), to = DST + 4 * below(9), kind = below(3), matrix = what == 5;
        if (matrix) what = 0;
        if (cost) { source = SRC; to = DST; kind = 1; } else if (below(25) == 0) to = source + 8 * below(6) - 16;
        for (uint32_t k = 0; k < 2 * frames + 8; ++k) { *(float *)ADDR(source + 4 * k) = sample(kind); *(float *)ADDR(to + 4 * k) = sample(kind); }
        MEM32(S) = 0xDEAD0000u;
        if (what == 0) {
            uint32_t in = cost || below(12) ? 2 : 1;
            MEM16(OBJ + 28) = cost || below(9) ? 2 : 2 + below(3); MEM16(OBJ + 30) = cost || below(9) ? 2 : 2 + below(3);
            MEM16(OBJ + 232) = cost || below(5) ? 0 : below(3) ? 1 + below(70) : frames; *(float *)ADDR(OBJ + 236) = cost || below(12) ? 1.0f : level();
            for (uint32_t r = 0; r < 16; ++r) {
                MEM32(OBJ + 96 + 4 * r) = cost || below(12) ? OBJ + 0x1000 + 64 * r : 0; MEM32(OBJ + 32 + 4 * r) = OBJ + 0x1400 + 64 * r; MEM32(OBJ + 160 + 4 * r) = OBJ + 0x1800 + 64 * r;
                for (uint32_t c = 0; c < 16; ++c) { *(float *)ADDR(OBJ + 0x1000 + 64 * r + 4 * c) = (r == c || matrix) ? level() : 0; *(float *)ADDR(OBJ + 0x1400 + 64 * r + 4 * c) = level(); *(float *)ADDR(OBJ + 0x1800 + 64 * r + 4 * c) = level() / 256; }
            }
            if (cost && matrix) *(float *)ADDR(OBJ + 0x1004) = 0.25f;
            if (MEM16(OBJ + 232)) for (uint32_t r = 0; r < 2; ++r) MEM32(OBJ + 96 + 4 * r) = OBJ + 0x1000 + 64 * r;
            MEM32(S + 4) = to; MEM32(S + 8) = below(40) || cost ? source : 0; MEM32(S + 12) = 2; MEM32(S + 16) = in; MEM32(S + 20) = frames;
        } else if (what == 1 || what == 4) {
            MEM32(S + 4) = source; MEM32(S + 8) = to; MEM32(S + 12) = frames; *(float *)ADDR(S + 16) = level(); *(float *)ADDR(S + 20) = level();
        } else if (what == 3) {
            /* Mono PCM16, pairs may start two bytes off a word boundary. */
            static const uint32_t phases[] = { 0, 1, 0x7fffffffu, 0x80000000u, 0xfffffffeu, UINT32_MAX };
            uint32_t pos = OBJ + 0x1000 + 4 * below(2), rate = pos + 8;
            for (uint32_t j = 0; j < 3 * frames + 12; ++j) MEM32(source + 4 * j) = rnd();
            MEM32(source) = 0x80007fffu;
            MEM32(pos) = below(2) ? phases[below(6)] : rnd();
            MEM32(pos + 4) = cost ? 0 : below(4) - 1;
            MEM32(rate) = cost ? 0xeb333333u : below(3) ? rnd() : phases[below(6)];
            MEM32(rate + 4) = cost ? 0 : below(5);
            if (!cost && !below(20)) { MEM32(pos + 4) = frames; MEM32(rate + 4) = UINT32_MAX; }
            MEM32(S + 4) = to; MEM32(S + 8) = frames; MEM32(S + 12) = source + below(4);
            MEM32(S + 16) = pos; MEM32(S + 20) = rate;
        } else {
            uint32_t i = cost || below(2) ? 2 : 1 + below(2), o = cost || below(2) ? 2 : 1 + below(4);
            if (below(4) == 0 && !cost) for (uint32_t k = 0; k < 8; ++k) *(float *)ADDR(source + 4 * k) = k < 4 ? float_of((k & 1 ? 0xC6FFFE00u : 0x46FFFE00u) + below(4000) * 256) : (float)k * 1e9f;
            MEM32(S + 4) = to; MEM32(S + 8) = source; MEM32(S + 12) = frames; MEM32(S + 16) = o; MEM32(S + 20) = i; *(float *)ADDR(S + 24) = below(9) ? 32767.0f : 1e9f;
        }
        nc_regs r = { .eax = rnd(), .ecx = OBJ, .edx = rnd(), .ebx = rnd(), .esp = S, .esi = rnd(), .edi = rnd(), .ebp = rnd(), .fp_sp = 128 }, got[2];
        memcpy(copy_of[0], (void *)ADDR(OBJ), SPAN);
        for (int set = 0; set < 2; ++set) {
            if (set) memcpy((void *)ADDR(OBJ), copy_of[0], SPAN);
            nc_load(&r); recomp_func_t f = bodies[what][set];
#define CASE(k) case k: if (set) { BEGIN(2 * k + 1); f(); END(2 * k + 1); } else { BEGIN(2 * k); f(); END(2 * k); } break;
            switch (matrix ? 5 : what) { CASE(0) CASE(1) CASE(2) CASE(3) CASE(4) CASE(5) }
            nc_save(&got[set]); memset((void *)ADDR(S - 0x800), 0, 0x840);
            if (!set) memcpy(copy_of[1], (void *)ADDR(OBJ), SPAN);
        }
        const char *bad = nc_differs(&got[0], &got[1]); char why[100];
        if (!bad && what && (got[0].ecx != got[1].ecx || got[0].edx != got[1].edx)) bad = "ecx or edx";
        for (unsigned k = 0; k < SPAN && !bad; k += 4) {
            uint32_t was = *(uint32_t *)(copy_of[1] + k), is = MEM32(OBJ + k);
            if (what >= 2 ? was != is : !same_float(was, is)) { sprintf(why, "+%x: %08x %08x", k, was, is); bad = why; }
            payloads += was != is; moved += was != *(uint32_t *)(copy_of[0] + k);
        }
        if (bad) { printf("case %u, body %u, %u frames, ramp %d: %s\n", n, what, frames, (int16_t)*(uint16_t *)(copy_of[0] + 232), bad); return 1; }
        ++kinds[what];
    }
    printf("%u + %u + %u + %u + %u calls equal, %u words written, %u NaN payloads differ\n", kinds[0], kinds[1], kinds[2], kinds[3], kinds[4], moved, payloads);
    return 0;
}
"""

if __name__ == "__main__":
    module_case.run("fmod_mixer", "fmodex", HARNESS,
                    ["0A02352E, 1024 stereo frames, two gains", "0A080D5C, 1024 frames", "0A081230, 1024 samples to PCM16", "0A081430, 1024 PCM16 samples", "0A080CA0, 1024 mono to stereo frames", "0A02352E, 1024 stereo frames, full matrix"],
                    cases=20000, seeds=6, cost_cases=400, lifted=["sub_0A02352E", "sub_0A080D5C", "sub_0A081230", "sub_0A081430", "sub_0A080CA0"], plain=["sub_0A0250B8", "sub_0A080C60"],
                    sources=[module_case.ROOT / "android/native/fmod_mixer.c"])
