/* FMOD Ex 4.18 output without DirectSound.
 *
 * Cryostasis mixes in FMOD and the stock output opens dsound.dll. The seam in
 * sub_0A00B7A2 replaces that description (0xA0 bytes at 0x0A0D9020) before
 * FMOD copies it. Polling stays off. Init on either the short slot (+0x18,
 * 9 args, the WinMM layout) or the extended slot (+0x60, 12 args, the
 * DirectSound layout) opens the AAudio FIFO. The mixer thread is FMOD's own
 * Thread (ctor 0x0A01C27A, init 0x0A01C2B5) and reads the mix through
 * 0x0A00A485, which FMOD also stores at output-state + 4. No IDirectSound
 * and no dsound.dll ordinal 11.
 *
 * CRYO_FMOD_OUTPUT=dsound keeps the original description.
 * CRYO_FMOD_RATE=<Hz> pins the mix rate.
 * CRYO_FMOD_PRODUCER=0 restores the legacy (silent) event wait for A/B.
 * Mix gain is read from the in-game port_fmod_headroom script variable.
 * userdata/perf-flags.env CRYO_FMOD_HEADROOM overrides the in-game setting.
 */
#include "host.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define FMOD_DSOUND_DESCRIPTION 0x0A0D9020u
#define FMOD_DESCRIPTION_BYTES  0xA0u
#define FMOD_READ_FROM_MIXER    0x0A00A485u
#define FMOD_TEXT_LO            0x0A001000u
#define FMOD_TEXT_HI            0x0A091BF4u
#define FMOD_THREAD_CTOR        0x0A01C27Au
#define FMOD_THREAD_INIT        0x0A01C2B5u
#define FMOD_THREAD_CLOSE       0x0A01C38Fu
#define FMOD_THREAD_BYTES       0x140u
#define FMOD_OUTPUTTYPE_DSOUND  6u
#define FMOD_FORMAT_PCM16       2u
#define FMOD_SPEAKERMODE_STEREO 2u
#define FMOD_OK                 0u
#define FMOD_ERR_INVALID_PARAM  37u
#define FMOD_ERR_OUTPUT_INIT    59u
#define MAX_CHANNELS            8u
#define SCRATCH_FRAMES          4096u
#define FIFO_CAPACITY_FRAMES    16384u

static int enabled = -1;
static int opened;
static uint32_t channels = 2, scratch, thread_object, out_rate;
static uint64_t renders, rendered_frames;

/* Mix gain at the final float -> PCM16 conversion. The launcher always supplies
 * a value; perf-flags.env can override it. The QA meter stays opt-in.
 * These TLS bounds are armed only around this producer's stereo FIFO fill. */
static float headroom_gain = 0.5f;
static float applied_gain = 0.5f; /* Mixer-thread only; ramps toward the atomic game-menu target. */
static volatile uint32_t menu_gain_bits = 0x3F000000u;
static int headroom_env_override;
static int headroom_probe;
static const char *headroom_source = "default";
static __thread struct {
    uint32_t lo, hi;
    uint64_t expected, covered, raw_over_fs, scaled_over_fs, nonfinite;
    double raw_peak;
} pack_meter;

static int parse_headroom(const char *text, float *out)
{
    char *end = NULL;
    float value;
    if (!text || !*text) return 0;
    value = strtof(text, &end);
    if (end == text || !isfinite(value)) return 0;
    while (*end == ' ' || *end == '\t') ++end;
    if (*end) return 0;
    if (value < 0.25f) value = 0.25f;
    if (value > 1.0f) value = 1.0f;
    *out = value;
    return 1;
}

/* A non-empty CRYO_FMOD_HEADROOM (perf-flags.env) remains authoritative.
 * Otherwise the guest menu's atomic target controls the gain. */
void void_cryo_fmod_set_gain(float value)
{
    if (!isfinite(value)) return;
    if (value < 0.25f) value = 0.25f;
    if (value > 1.0f) value = 1.0f;
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    __atomic_store_n(&menu_gain_bits, bits, __ATOMIC_RELEASE);
}

static float menu_gain(void)
{
    uint32_t bits = __atomic_load_n(&menu_gain_bits, __ATOMIC_ACQUIRE);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

static void configure_headroom(void)
{
    float parsed, value = menu_gain();
    const char *env = getenv("CRYO_FMOD_HEADROOM");
    int hundredths;
    headroom_source = "game-menu";
    headroom_probe = 0;
    headroom_env_override = env && *env;
    if (headroom_env_override) {
        headroom_source = "env";
        if (parse_headroom(env, &parsed)) {
            value = parsed;
            headroom_probe = 1;
        } else {
            value = 0.5f;
            void_log("[fmod-headroom] ignoring unparseable CRYO_FMOD_HEADROOM");
        }
    }
    headroom_gain = applied_gain = value;
    hundredths = (int)lroundf(headroom_gain * 100.0f);
    void_log("[fmod-headroom] gain=%d.%02d source=%s", hundredths / 100, hundredths % 100, headroom_source);
}

void void_cryo_fmod_prepack(void)
{
    uint32_t dest = ARG(0), src = ARG(1), n = ARG(4);
    uint64_t bytes = (uint64_t)n * 2u;
    if (!pack_meter.lo || ARG(2) != FMOD_FORMAT_PCM16 || ARG(3) != 5u ||
        ARG(5) != 1u || ARG(6) != 1u || dest < pack_meter.lo ||
        (uint64_t)dest + bytes > pack_meter.hi || !n ||
        !void_vm_readable(src, n * 4u)) return;
    float scale;
    memcpy(&scale, GPTR(g_esp + 32u), sizeof scale); /* ARG(7) */
    if (headroom_probe) {
        const float *input = (const float *)GPTR(src);
        for (uint32_t i = 0; i < n; ++i) {
            double v = (double)input[i] * scale;
            if (!isfinite(v)) { ++pack_meter.nonfinite; continue; }
            double magnitude = fabs(v);
            if (magnitude > pack_meter.raw_peak) pack_meter.raw_peak = magnitude;
            pack_meter.raw_over_fs += magnitude > 1.0;
            pack_meter.scaled_over_fs += magnitude * headroom_gain > 1.0;
        }
        pack_meter.covered += n;
    }
    float target = headroom_env_override ? headroom_gain : menu_gain();
    float ramp = out_rate ? (float)n / ((float)out_rate * 0.04f) : 1.0f;
    if (ramp > 1.0f) ramp = 1.0f;
    applied_gain += (target - applied_gain) * ramp;
    headroom_gain = applied_gain;
    scale *= applied_gain;
    memcpy(GPTR(g_esp + 32u), &scale, sizeof scale);
}

static void prepack_finish(uint32_t frames)
{
    pack_meter.lo = pack_meter.hi = 0;
    if (!headroom_probe) return;
    pack_meter.expected += (uint64_t)frames * 2u;
    if (pack_meter.expected < (uint64_t)out_rate * 2u) return;
    void_log("[fmod-prepack] gain=%.6f covered=%llu expected=%llu raw_peak=%.6f raw_over_fs=%llu scaled_over_fs=%llu nonfinite=%llu",
             headroom_gain, (unsigned long long)pack_meter.covered,
             (unsigned long long)pack_meter.expected, pack_meter.raw_peak,
             (unsigned long long)pack_meter.raw_over_fs,
             (unsigned long long)pack_meter.scaled_over_fs,
             (unsigned long long)pack_meter.nonfinite);
    memset(&pack_meter, 0, sizeof pack_meter);
}

static int native_enabled(void)
{
    if (enabled < 0) {
        const char *mode = getenv("CRYO_FMOD_OUTPUT");
        enabled = !(mode && !strcmp(mode, "dsound"));
        void_log("[fmod-output] %s", enabled ? "native AAudio output (DirectSound output replaced)"
                                             : "CRYO_FMOD_OUTPUT=dsound: the original DirectSound output");
    }
    return enabled;
}

static void downmix(int16_t *out, const int16_t *in, uint32_t frames, uint32_t count)
{
    for (uint32_t i = 0; i < frames; ++i, in += count) {
        float l, r;
        if (count == 1) l = r = (float)in[0];
        else {
            l = (float)in[0];
            r = (float)in[1];
            if (count > 2) { l += 0.7071f * (float)in[2]; r += 0.7071f * (float)in[2]; }
            for (uint32_t c = 4; c + 1 < count; c += 2) {
                l += 0.7071f * (float)in[c];
                r += 0.7071f * (float)in[c + 1];
            }
        }
        out[2 * i] = (int16_t)(l > 32767.0f ? 32767 : l < -32768.0f ? -32768 : (int)l);
        out[2 * i + 1] = (int16_t)(r > 32767.0f ? 32767 : r < -32768.0f ? -32768 : (int)r);
    }
}

static uint32_t mix_function(uint32_t state)
{
    uint32_t live = 0;
    if (state && void_vm_readable(state + 4u, 4u)) live = MEM32(state + 4u);
    if (live >= FMOD_TEXT_LO && live < FMOD_TEXT_HI) return live;
    static int logged;
    if (!logged++) void_log("[fmod-output] mix pointer %08X is outside fmodex .text; using %08X", live, FMOD_READ_FROM_MIXER);
    return FMOD_READ_FROM_MIXER;
}

extern uint32_t void_audio_catch_up(unsigned completed); /* audio_native.c */

/* cdecl: FMOD's thread pushes the state and pops it after the call. */
static void producer_turn(void)
{
    uint32_t state = ARG(0);
    if (void_audio_wait(20)) {
        uint32_t mix = mix_function(state);
        unsigned completed = 0;
        for (uint32_t want = void_audio_want(); want;) {
            uint32_t at, frames = void_audio_region(&at, want);
            if (!frames) break;
            if (channels == 2) {
                uint32_t args[3] = { state, at, frames };
                pack_meter.lo = at;
                pack_meter.hi = at + frames * 4u;
                void_call_guest(mix, 3, args, 1);
                prepack_finish(frames);
            } else {
                uint32_t done = 0;
                while (done < frames) {
                    uint32_t n = frames - done < SCRATCH_FRAMES ? frames - done : SCRATCH_FRAMES;
                    uint32_t args[3] = { state, scratch, n };
                    void_call_guest(mix, 3, args, 1);
                    downmix((int16_t *)GPTR(at + done * 4u), (const int16_t *)GPTR(scratch), n, channels);
                    done += n;
                }
            }
            void_audio_commit(frames);
            ++renders;
            rendered_frames += frames;
            want -= frames;
            /* A block crossing the FIFO's end takes two regions. */
            if (!want) want = void_audio_catch_up(++completed);
        }
    }
    g_eax = 0;
    g_esp += 4;
}

static void out_getnumdrivers(void)
{
    uint32_t count = ARG(1);
    if (count && void_vm_writable(count, 4)) MEM32(count) = 1;
    g_eax = count ? FMOD_OK : FMOD_ERR_INVALID_PARAM;
    g_esp += 12;
}

static void out_getdrivername(void)
{
    static const char name[] = "Android AAudio";
    uint32_t id = ARG(1), text = ARG(2);
    int32_t size = (int32_t)ARG(3);
    if (id || !text || size < 1 || !void_vm_writable(text, (uint32_t)size)) {
        g_eax = FMOD_ERR_INVALID_PARAM;
        g_esp += 20;
        return;
    }
    uint32_t n = (uint32_t)size - 1u < sizeof name - 1u ? (uint32_t)size - 1u : (uint32_t)sizeof name - 1u;
    memcpy(GPTR(text), name, n);
    MEM8(text + n) = 0;
    g_eax = FMOD_OK;
    g_esp += 20;
}

/* Short caps: (state, id, caps*). Extended caps at +0x5C is a separate stub. */
static void out_getdrivercaps(void)
{
    uint32_t id = ARG(1), caps = ARG(2);
    if (id) { g_eax = FMOD_ERR_INVALID_PARAM; g_esp += 16; return; }
    if (caps && void_vm_writable(caps, 4)) MEM32(caps) = 0x12u; /* emulated + PCM16 */
    g_eax = FMOD_OK;
    g_esp += 16;
}

static uint32_t plausible_rate_ptr(uint32_t p)
{
    if (!p || !void_vm_readable(p, 4)) return 0;
    uint32_t v = MEM32(p);
    if (v == 0 || (v >= 8000u && v <= 192000u)) return p;
    return 0;
}

static uint32_t find_rate_ptr(int last)
{
    uint32_t direct = plausible_rate_ptr(ARG(3));
    if (direct) return direct;
    for (int i = 1; i <= last; ++i) {
        uint32_t p = ARG(i);
        if (!p || !void_vm_readable(p, 4)) continue;
        uint32_t v = MEM32(p);
        if (v >= 8000u && v <= 192000u) return p;
    }
    return 0;
}

static uint32_t find_format_ptr(int last, uint32_t rate_ptr)
{
    uint32_t direct = ARG(5);
    if (direct && direct != rate_ptr && void_vm_writable(direct, 4)) return direct;
    for (int i = 1; i <= last; ++i) {
        uint32_t p = ARG(i);
        if (!p || p == rate_ptr || !void_vm_writable(p, 4)) continue;
        if (MEM32(p) <= 6u) return p;
    }
    return 0;
}

static uint32_t open_mix(uint32_t rate_ptr, uint32_t format_ptr, uint32_t count, uint32_t dsplen, uint32_t dspnum, const char *slot)
{
    if (count < 1u || count > MAX_CHANNELS) count = 2;
    uint32_t asked = rate_ptr && void_vm_readable(rate_ptr, 4) ? MEM32(rate_ptr) : 0;
    if (!opened) {
        configure_headroom();
        if (headroom_probe) {
            if (count != 2u)
                void_log("[fmod-headroom] QA meter needs stereo; channels=%u", count);
            memset(&pack_meter, 0, sizeof pack_meter);
        }
        uint32_t low = 8000, high = 96000;
        const char *forced = getenv("CRYO_FMOD_RATE");
        if (forced && atoi(forced) >= 8000 && atoi(forced) <= 96000) low = high = (uint32_t)atoi(forced);
        if (count != 2 && !scratch) scratch = void_galloc(SCRATCH_FRAMES * MAX_CHANNELS * 2u);
        static int log_started;
        if (!log_started) { log_started = 1; void_audio_log_start(); }
        out_rate = void_audio_open(low, high);
        opened = 1;
        channels = count;
        renders = rendered_frames = 0;
        uint32_t capacity = FIFO_CAPACITY_FRAMES;
        void_log("[fmod-output] init %s: FMOD mixes %u channels at %u Hz (it asked %u Hz), PCM16, DSP %u x %u, "
                 "rate ptr %08X format ptr %08X, no DirectSound",
                 slot, count, out_rate, asked, dsplen, dspnum, rate_ptr, format_ptr);
        void_log("[audio] output capacity=%u buffer=%u burst=%u requested=%u configured=%d prime=%u rate=%u mode=%d",
                 capacity, capacity, out_rate / 100u, out_rate / 100u, 0, out_rate / 50u, out_rate, 0);
    }
    if (rate_ptr && void_vm_writable(rate_ptr, 4)) MEM32(rate_ptr) = out_rate ? out_rate : 48000u;
    if (format_ptr && void_vm_writable(format_ptr, 4)) MEM32(format_ptr) = FMOD_FORMAT_PCM16;
    channels = count;
    return FMOD_OK;
}

static void out_init9(void)
{
    uint32_t rate = find_rate_ptr(8);
    uint32_t format = find_format_ptr(8, rate);
    uint32_t count = ARG(4);
    g_eax = open_mix(rate, format, count, ARG(6), ARG(7), "+18");
    g_esp += 40;
}

static void out_init12(void)
{
    static int logged;
    if (!logged++)
        void_log("[fmod-output] init+60 args %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X",
                 ARG(0), ARG(1), ARG(2), ARG(3), ARG(4), ARG(5), ARG(6), ARG(7), ARG(8), ARG(9), ARG(10), ARG(11));
    uint32_t rate = find_rate_ptr(11);
    uint32_t format = find_format_ptr(11, rate);
    uint32_t count = ARG(4);
    /* Extended init inserts the speaker map at ARG(6), before DSP sizing. */
    g_eax = open_mix(rate, format, count, ARG(7), ARG(8), "+60");
    g_esp += 52;
}

/* 9-arg caps probe. The original calls DirectSoundCreate8; this one does not. */
static void out_capsex(void)
{
    uint32_t id = ARG(1);
    if (id) { g_eax = FMOD_ERR_INVALID_PARAM; g_esp += 40; return; }
    if (ARG(2) && void_vm_writable(ARG(2), 4)) MEM32(ARG(2)) = 0x12u;
    if (ARG(3) && void_vm_writable(ARG(3), 4)) MEM32(ARG(3)) = 100;
    if (ARG(4) && void_vm_writable(ARG(4), 4)) MEM32(ARG(4)) = 200000;
    if (ARG(5) && void_vm_writable(ARG(5), 4)) MEM32(ARG(5)) = FMOD_SPEAKERMODE_STEREO;
    g_eax = FMOD_OK;
    g_esp += 40;
}

static void out_stub5(void) { g_eax = FMOD_OK; g_esp += 24; }
static void out_stub6(void) { g_eax = FMOD_OK; g_esp += 28; }

static void out_start(void)
{
    uint32_t state = ARG(0);
    static uint32_t turn, name;
    if (!opened) open_mix(0, 0, 2, 0, 0, "start");
    if (!turn) turn = void_thunk(producer_turn, "cryo_fmod_producer_turn");
    if (!name) name = void_gstrdup("FMOD AAudio output");
    uint32_t result = FMOD_OK;
    if (!thread_object) {
        uint32_t object = void_galloc(FMOD_THREAD_BYTES);
        if (!object) { g_eax = FMOD_ERR_OUTPUT_INIT; g_esp += 8; return; }
        memset(GPTR(object), 0, FMOD_THREAD_BYTES);
        void_call_guest_this(FMOD_THREAD_CTOR, object, 0, NULL);
        /* The native FIFO semaphore paces producer_turn. FMOD flag 1 creates
         * an event at +0x114 and waits BEFORE invoking the callback; only the
         * stock DirectSound output signals that event. Use its free-running
         * thread mode here, with void_audio_wait providing the blocking wait.
         * The legacy mode is retained only for an explicit A/B switch. */
        const char *producer = getenv("CRYO_FMOD_PRODUCER");
        uint32_t event_wait = producer && !strcmp(producer, "0");
        uint32_t args[8] = { name, turn, state, 3, 0, 0x8000, event_wait, 0 };
        void_log("[fmod-output] producer %s (CRYO_FMOD_PRODUCER=%s)",
                 event_wait ? "legacy event wait" : "FIFO paced", producer ? producer : "unset");
        result = void_call_guest_this(FMOD_THREAD_INIT, object, 8, args);
        if (result) {
            void_gfree(object);
            void_log("[fmod-output] thread start failed: %u", result);
        } else {
            thread_object = object;
            void_log("[fmod-output] mixer thread started, state %08X", state);
        }
    }
    g_eax = result;
    g_esp += 8;
}

static uint32_t stop_thread(void)
{
    uint32_t result = FMOD_OK;
    if (!thread_object) return result;
    result = void_call_guest_this(FMOD_THREAD_CLOSE, thread_object, 0, NULL);
    void_gfree(thread_object);
    thread_object = 0;
    void_audio_producer_stopped();
    void_log("[fmod-output] stop: %llu reads, %llu frames",
             (unsigned long long)renders, (unsigned long long)rendered_frames);
    return result;
}

static void out_stop(void)
{
    g_eax = stop_thread();
    g_esp += 8;
}

static void out_close(void)
{
    stop_thread();
    void_audio_close();
    opened = 0;
    g_eax = FMOD_OK;
    g_esp += 8;
}

/* Called from sub_0A00B7A2 (cdecl, returns the description pointer). 1 replaces the body. */
int void_cryo_fmod_output_description(void)
{
    if (!native_enabled()) return 0;
    static uint32_t name, thunks[12];
    if (!name) {
        name = void_gstrdup("FMOD Android AAudio Output");
        thunks[0] = void_thunk(out_getnumdrivers, "cryo_fmod_getnumdrivers");
        thunks[1] = void_thunk(out_getdrivername, "cryo_fmod_getdrivername");
        thunks[2] = void_thunk(out_getdrivercaps, "cryo_fmod_getdrivercaps");
        thunks[3] = void_thunk(out_init9, "cryo_fmod_init9");
        thunks[4] = void_thunk(out_close, "cryo_fmod_close");
        thunks[5] = void_thunk(out_stub5, "cryo_fmod_stub5");
        thunks[6] = void_thunk(out_stub6, "cryo_fmod_stub6");
        thunks[7] = void_thunk(out_capsex, "cryo_fmod_capsex");
        thunks[8] = void_thunk(out_init12, "cryo_fmod_init12");
        thunks[9] = void_thunk(out_start, "cryo_fmod_start");
        thunks[10] = void_thunk(out_stop, "cryo_fmod_stop");
    }
    uint32_t d = FMOD_DSOUND_DESCRIPTION;
    memset(GPTR(d), 0, FMOD_DESCRIPTION_BYTES);
    MEM32(d + 0x00) = name;
    MEM32(d + 0x04) = 0x00010100u;
    MEM32(d + 0x08) = 0;
    MEM32(d + 0x0C) = thunks[0];
    MEM32(d + 0x10) = thunks[1];
    MEM32(d + 0x14) = thunks[2];
    MEM32(d + 0x18) = thunks[3];
    MEM32(d + 0x1C) = thunks[4];
    MEM32(d + 0x40) = FMOD_OUTPUTTYPE_DSOUND;
    MEM32(d + 0x44) = 0;
    MEM32(d + 0x54) = thunks[5];
    MEM32(d + 0x58) = thunks[6];
    MEM32(d + 0x5C) = thunks[7];
    MEM32(d + 0x60) = thunks[8];
    MEM32(d + 0x64) = thunks[9];
    MEM32(d + 0x68) = thunks[10];
    g_eax = d;
    g_esp += 4;
    return 1;
}
