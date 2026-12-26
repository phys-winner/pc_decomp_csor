"""Native reverb block of FMOD (android/native/fmod_reverb.c) against the lifted sub_0A020CE9; the cost is compared with the
lifted body and its translated loop, as shipped before.   usage: [blocks] [seeds] [raw]"""
import module_case

HARNESS = r"""
void void_fatal(const char *f, ...) { printf("fatal %s\n", f); abort(); }
void void_regs_save(void *r) {} void void_regs_load(const void *r) {}
void void_machine_unlocked_begin(void) {} void void_machine_unlocked_end(void) {}
int void_cryo_fmod_revfull(uint32_t r[12]); extern int reverb_fast_blocks;
static int translated;
int seam_fmod_revfull(uint32_t r[12]) { return translated ? void_cryo_fmod_revfull(r) : 0; }
#define OBJ 0x9000000u
#define SPAN 0x200000u          /* everything of one reverb: object, lines, blocks, stack */
static void move(void) { memmove((void *)ADDR(MEM32(g_esp + 4)), (void *)ADDR(MEM32(g_esp + 8)), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }
static recomp_func_t import(uint32_t va) { return va == MEM32(0x0A09216Cu) ? move : NULL; }
static uint8_t *copy_of[2];
#define OF(o) (*(float *)ADDR(OBJ + (o)))
#define OU(o) MEM32(OBJ + (o))
static float sample(unsigned kind)
{
    if (kind == 1) { static const uint32_t odd[] = { 0, 0x80000000u, 1, 0x80000001u, 0x00800000u, 0x3F800000u }; return float_of(odd[below(6)]); }
    if (kind == 2 && below(3)) return 0;
    return (float)((int)below(65536) - 32768) * (kind == 3 ? 1e-20f : 1.0f / 32768);
}
static float range; static int cost;
static void parameters(void)        /* what FMOD's setters change between two blocks */
{
    switch (below(6)) {
    case 0: OF(12) = (float)below(1000) / range; break;
    case 1: OF(632) = (float)below(1000) / range; break;
    case 2: OF(692) = (float)below(1000) / range; break;
    case 3: { uint32_t which = below(3); if (which) OF(652) = (float)below(1000) / range; if (which < 2) OF(656) = (float)below(1000) / range; break; }
    case 4: { unsigned i = below(8); OF(504 + 4 * i) = (float)below(1000) / range; OF(72 + 4 * i) = (float)below(1000) / range; break; }
    default: { unsigned i = below(9), k = below(8); OU(1124 + 4 * i) = 1 + below(OU(1212)); OU(784 + 4 * k) = 1 + below(OU(920 + 4 * k)); }
    }
}
static void create(void)
{
    memset((void *)ADDR(OBJ), 0, 0x600);
    range = cost || below(6) ? 3300 : 1100;                        /* the large ones run up to Inf and NaN after some blocks */
    for (unsigned o = 12; o < 716; o += 4) OF(o) = (float)((int)below(2001) - 1000) / range;
    OU(8) = 0; OU(500) = OBJ + 240 + 4 * below(5); OU(496) = OBJ + 400 + 4 * below(5); OU(4) = OBJ + 0x1000;
    if (below(2)) OU(60) = 0;
    OF(712) = 0.63f; OU(716) = below(12) ? 8 : below(9);
    uint32_t at = OBJ + 0x10000;
#define BUFFER(p, m, bits) { uint32_t n = 1u << (bits); OU(p) = at; OU(m) = n - 1; for (uint32_t k = 0; k < n; ++k) *(float *)ADDR(at + 4 * k) = sample(0); at += 4 * n + 64; }
    BUFFER(1080, 1212, cost || below(8) ? 11 + below(3) : below(5));
    BUFFER(1292, 1356, cost || below(8) ? 11 + below(3) : below(5));
    for (unsigned i = 0; i < 2; ++i) BUFFER(1392 + 4 * i, 1424 + 4 * i, cost || below(8) ? 9 + below(3) : below(5));
    for (unsigned i = 0; i < 8; ++i) BUFFER(720 + 4 * i, 920 + 4 * i, cost || below(8) ? 11 + below(3) : below(5));
    for (unsigned o = 1216; o <= 1288; o += 4) OU(o) = rnd() & OU(1212);
    for (unsigned o = 1360; o <= 1388; o += 4) OU(o) = rnd() & OU(1356);
    for (unsigned i = 0; i < 2; ++i) { OU(1432 + 4 * i) = rnd() & OU(1424 + 4 * i); OU(1440 + 4 * i) = rnd() & OU(1424 + 4 * i); }
    for (unsigned i = 0; i < 8; ++i) { OU(952 + 4 * i) = rnd() & OU(920 + 4 * i); OU(984 + 4 * i) = rnd() & OU(920 + 4 * i); OU(1016 + 4 * i) = rnd() & OU(920 + 4 * i); OU(1048 + 4 * i) = rnd() & OU(920 + 4 * i); OU(784 + 4 * i) = 1 + below(200); OU(816 + 4 * i) = OU(784 + 4 * i); }
    for (unsigned i = 0; i < 9; ++i) { OU(1124 + 4 * i) = 1 + below(200); OU(1160 + 4 * i) = OU(1124 + 4 * i); }
}
void sub_0A020CE9(void); void sub_0A020CE9__lifted(void);
int main(int argc, char **argv)
{
    unsigned blocks = atoi(argv[2]), seed = atoi(argv[3]), frames_all = 0, payloads = 0; cost = seed == 99;
    nc_map(); nc_image(argv[1]); nc_resolver = import; nc_seed ^= seed * 0x1234567ull * 2654435761ull;
    copy_of[0] = malloc(SPAN); copy_of[1] = malloc(SPAN);
    for (unsigned n = 0; n < blocks; ++n) {
        if (n % (cost ? 1000 : 40) == 0) create();
        else if (!cost && below(5) == 0) for (unsigned k = 1 + below(3); k; --k) parameters();
        static const uint32_t counts[] = { 1, 2, 3, 31, 64, 128, 255, 256, 1024 };
        uint32_t frames = cost ? 1024 : counts[below(9)], channels = below(10) ? 2 : 1 + below(8), in = OBJ + 0x3000, out = below(9) ? OBJ + 0x3000 + 0x6000 : in, kind = below(4), stack = OBJ + 0xF800;
        if (frames * channels > 0x1700) frames = 0x1700 / channels;
        if (cost) { channels = 2; OU(716) = 8; OU(60) = 0; kind = 0; }
        for (uint32_t k = 0; k < frames * channels; ++k) *(float *)ADDR(in + 4 * k) = sample(kind);
        float dry = below(3) ? 1.0f : below(2) ? 0 : 0.3f;
        uint32_t args[] = { 0xDEAD0000u, in, out, channels, frames, 0, bits_of(dry), cost || below(9) ? 0x3F : below(256) };
        nc_regs r = { .eax = rnd(), .ecx = OBJ, .edx = rnd(), .ebx = rnd(), .esp = stack, .esi = rnd(), .edi = rnd(), .ebp = rnd(), .fp_sp = 128 }, got[2];
        memcpy(copy_of[0], (void *)ADDR(OBJ), SPAN);
        for (int set = 0; set < 2; ++set) {
            if (set) memcpy((void *)ADDR(OBJ), copy_of[0], SPAN);
            memcpy((void *)ADDR(stack), args, sizeof args); nc_load(&r);
            translated = cost;
            if (set) { BEGIN(1); sub_0A020CE9(); END(1); } else { BEGIN(0); sub_0A020CE9__lifted(); END(0); }
            nc_save(&got[set]); memset((void *)ADDR(stack - 0x400), 0, 0x420);
            if (!set) memcpy(copy_of[1], (void *)ADDR(OBJ), SPAN);
        }
        got[1].eax = got[0].eax;
        const char *bad = nc_differs(&got[0], &got[1]); char why[100];
        if (!bad && memcmp(copy_of[1], (void *)ADDR(OBJ), SPAN)) for (unsigned k = 0; k < SPAN; k += 4) {
            uint32_t was = *(uint32_t *)(copy_of[1] + k), is = MEM32(OBJ + k);
            if (!same_float(was, is)) { sprintf(why, "+%x: %08x %08x", k, was, is); bad = why; break; }
            payloads += was != is;
        }
        if (bad) { printf("block %u, %u frames, %u channels: %s\n", n, frames, channels, bad); return 1; }
        frames_all += frames;
    }
    printf("%u blocks with %u frames equal, %u of them in the fast loop, %u NaN payloads differ\n", blocks, frames_all, reverb_fast_blocks, payloads);
    return 0;
}
"""

if __name__ == "__main__":
    root = module_case.ROOT
    module_case.run("fmod_reverb", "fmodex", HARNESS, ["block of 1024 stereo frames, lifted body with translated loop / native"], cases=4000, seeds=6,
                    cost_cases=200, lifted=["sub_0A020CE9"], plain=["sub_0A021838"], defines=["-DREVERB_COUNT"],
                    sources=[root / p for p in ("android/native/fmod_reverb.c", "android/host/cryo_fmod_mix.c", "android/host/cryo_fmod_mp3.c")])
