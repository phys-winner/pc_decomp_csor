/* Two allpass stages, 0A021244..0A02127F. Included by the host and PC test.
 * Arithmetic deliberately matches the lifted double model: this region has
 * no fp_pc/fp_f32 calls, even when g_fpu_cw requests another precision/RC.
 * Do not substitute CW rounding here or fuse the multiply/add expressions.
 * The machine remains owned throughout, including verification replay. */
struct reverb_result { uint32_t cursor, write, read, ring; double sample; };
struct reverb_word { uint32_t at, before, expected; };
static __thread struct reverb_word reverb_words[8];
static __thread unsigned reverb_pending;
static __thread struct reverb_result reverb_expected;
static unsigned reverb_checked, reverb_mismatches;
int cryo_fmod_reverb_mode = -1;
static int reverb_verify;
#ifdef REVERB_NATIVE_TEST
static unsigned reverb_test_attempts, reverb_test_eligible;
#endif

static int reverb_overlap(uint32_t a, uint64_t an, uint32_t b, uint64_t bn)
{
    return (uint64_t)a < (uint64_t)b + bn && (uint64_t)b < (uint64_t)a + an;
}

static struct reverb_result reverb_allpass(uint32_t state, uint32_t cursor,
                                          uint32_t bp, double sample)
{
    struct reverb_result r = {0};
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t mask = MEM32(cursor);
        r.write = (MEM32(cursor + 8) - 1u) & mask;
        r.read = (MEM32(cursor + 16) - 1u) & mask;
        r.ring = MEM32(cursor - 32);
        MEM32(cursor + 8) = r.write;
        MEM32(cursor + 16) = r.read;
        double v = sample * (double)*(float*)ADDR(state + 0x2c8);
        cursor += 4;
        MEM32(bp - 16) -= 1;
        v = (double)*(float*)ADDR(r.ring + r.read * 4) - v;
        *(float*)ADDR(bp - 4) = (float)v;
        v *= (double)*(float*)ADDR(state + 0x2c8);
        v += sample;
        *(float*)ADDR(r.ring + r.write * 4) = (float)v;
        sample = (double)*(float*)ADDR(bp - 4);
    }
    r.cursor = cursor; r.sample = sample;
    return r;
}

int void_cryo_fmod_reverb(uint32_t state, uint32_t bp, uint32_t *cursor,
                         uint32_t *write, uint32_t *read, uint32_t *ring)
{
#ifdef REVERB_NATIVE_TEST
    ++reverb_test_attempts;
#endif
    if (cryo_fmod_reverb_mode < 0) {
        const char *s = getenv("CRYO_FMOD_REVERB_NATIVE");
        /* PC measurements do not justify enabling this small seam by default. */
        cryo_fmod_reverb_mode = s && !strcmp(s, "1");
        s = getenv("CRYO_FMOD_VERIFY");
        reverb_verify = s && !strcmp(s, "1");
    }
    if (!cryo_fmod_reverb_mode || reverb_pending || *cursor != state + 0x590u ||
        MEM32(bp - 16) != 2 || state > 0xfffff000u || bp < 16) return 0;
    uint32_t at = *cursor, rings[2], sizes[2];
    for (unsigned i = 0; i < 2; ++i) {
        uint32_t mask = MEM32(at + i * 4);
        /* Bound validation and avoid guest-address arithmetic overflow. */
        if (mask > 0xfffffu || (mask & (mask + 1u))) return 0;
        rings[i] = MEM32(at - 32 + i * 4); sizes[i] = (mask + 1u) * 4;
        if ((rings[i] & 3u) || (uint64_t)rings[i] + sizes[i] > 0x100000000ull ||
            reverb_overlap(rings[i], sizes[i], state, 0x600) ||
            reverb_overlap(rings[i], sizes[i], bp - 16, 16)) return 0;
    }
    if (reverb_overlap(state, 0x600, bp - 16, 16) ||
        reverb_overlap(rings[0], sizes[0], rings[1], sizes[1])) return 0;
#ifdef REVERB_NATIVE_TEST
    ++reverb_test_eligible;
#endif
    unsigned n = 0;
    if (reverb_verify && reverb_checked < 4096) {
        for (unsigned i = 0; i < 2; ++i) {
            uint32_t c = at + i * 4;
            uint32_t addresses[] = {c + 8, c + 16,
                rings[i] + (((MEM32(c + 8) - 1u) & MEM32(c)) * 4)};
            for (unsigned j = 0; j < 3; ++j) {
                reverb_words[n].at = addresses[j];
                reverb_words[n].before = MEM32(addresses[j]); ++n;
            }
        }
        reverb_words[n].at = bp - 16; reverb_words[n++].before = MEM32(bp - 16);
        reverb_words[n].at = bp - 4; reverb_words[n++].before = MEM32(bp - 4);
    }
    struct reverb_result r = reverb_allpass(state, at, bp, g_st[0]);
    if (n) {
        for (unsigned i = 0; i < n; ++i) {
            reverb_words[i].expected = MEM32(reverb_words[i].at);
            MEM32(reverb_words[i].at) = reverb_words[i].before;
        }
        reverb_expected = r; reverb_pending = n;
        return 0; /* Replay original and retain all of its results. */
    }
    *cursor = r.cursor; *write = r.write; *read = r.read; *ring = r.ring;
    fp_pop(); fp_push(r.sample);
    return 1;
}

void void_cryo_fmod_reverb_check(uint32_t cursor, uint32_t write, uint32_t read, uint32_t ring)
{
    if (!reverb_pending) return;
    int bad = memcmp(&reverb_expected.sample, &g_st[0], sizeof(double)) != 0 ||
        g_st_i64[0] != 0 || cursor != reverb_expected.cursor ||
        write != reverb_expected.write || read != reverb_expected.read || ring != reverb_expected.ring;
    for (unsigned i = 0; i < reverb_pending; ++i)
        bad |= MEM32(reverb_words[i].at) != reverb_words[i].expected;
    reverb_pending = 0; ++reverb_checked;
    reverb_mismatches += bad;
    if (bad || !(reverb_checked & (reverb_checked - 1)))
        void_log("[fmod-native] allpass checked=%u mismatches=%u", reverb_checked, reverb_mismatches);
}
