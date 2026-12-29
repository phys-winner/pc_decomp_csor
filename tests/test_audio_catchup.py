"""Replay delayed guest ownership through the FMOD turn and AAudio FIFO on the PC."""
import os
from pathlib import Path
import re
import subprocess
import tempfile

HOST = Path(__file__).resolve().parents[1] / "android/host"


def main():
    audio = (HOST / "audio_native.c").read_text(encoding="utf-8")
    fmod = (HOST / "cryo_fmod_output.c").read_text(encoding="utf-8")

    def function(source, name):
        return re.search(rf"^(?:static )?\w+ {name}\([^;\n]*\)\n\{{.*?^\}}", source, re.M | re.S)[0] + "\n"

    constants = "".join(re.search(rf"^#define {key} .*", audio, re.M)[0] + "\n"
                        for key in ("FIFO_FRAMES", "FIFO_MASK", "MIX_BATCH_FRAMES", "BLOCK"))
    functions = "".join(function(audio, f) for f in (
        "stream_can_grow", "fifo_level", "fifo_consume", "mix_batch_enabled", "void_audio_want",
        "void_audio_catch_up", "void_audio_region"))
    # Zero-based guest addresses; each stereo frame carries a sequence number.
    code = constants + r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#define GPTR(a) ((uint8_t*)ring + (a))
#define ARG(i) 0u
#define SCRATCH_FRAMES 4096u
static uint32_t ring[FIFO_FRAMES], fifo_va, scratch, channels = 2, out_rate = 48000;
static _Atomic uint64_t fifo_in, fifo_out, demand_posted_ns;
static _Atomic uint32_t low_water = 12192, high_water = 13216, underruns, underrun_frames;
static _Atomic int active = 1, primed = 1, demand_armed, mix_batch = 1;
static int64_t now, machine_ns, fill_ns, callback;
static uint64_t renders, rendered_frames;
static uint32_t g_esp, g_eax, sequence, next, paused, pause_after, mix_us;
static struct { uint32_t lo, hi; } pack_meter;
static uint64_t void_monotonic_ns(void) { return now; }
static uint64_t void_audio_pause_state(void) { return paused; }
#define sem_post(x) abort()
""" + functions + r"""
static int void_audio_wait(uint32_t ms) { machine_ns = now; return 1; }
static uint32_t mix_function(uint32_t state) { return 1; }
#define downmix(...) abort()
#define prepack_finish(n) ((void)0)
static void advance(void);
static void void_call_guest(uint32_t mix, uint32_t n, uint32_t *args, int flags) {
    uint32_t at = args[1] / 4u, frames = args[2];
    assert(frames && frames <= 1024 && !(frames % BLOCK) && at + frames <= FIFO_FRAMES);
    for (uint32_t i = 0; i < frames; ++i) ring[at + i] = ++sequence;
    now += mix_us * 1000;
    advance();
}
static void void_audio_commit(uint32_t n) {
    fifo_in += n;
    assert(fifo_level() <= high_water);
    paused = pause_after;
}
""" + function(fmod, "producer_turn") + r"""
static void reset(unsigned frames) {
    fifo_in = sequence = frames; fifo_out = next = rendered_frames = now = paused = pause_after = 0;
    underruns = underrun_frames = 0; mix_us = 1500; callback = INT64_MAX;
    for (unsigned i = 0; i < frames; ++i) ring[i] = i + 1;
}
static void advance(void) {
    uint32_t data[192];
    while (callback <= now) {
        uint32_t n = fifo_consume((int16_t *)data, 192, 0);
        for (unsigned i = 0; i < n; ++i) assert(data[i] == ++next);
        for (unsigned i = n; i < 192; ++i) assert(!data[i]);
        callback += 4000000;
    }
}
static unsigned simulate(unsigned wait_ms) {
    reset(high_water);
    callback = 4000000;
    while (now < INT64_C(10000000000)) {
        while (fifo_level() >= low_water) { now = callback; advance(); }
        now += wait_ms * 1000000; advance();
        unsigned start = rendered_frames;
        producer_turn();
        unsigned made = rendered_frames - start;
        assert(made == 1024 || made == 2048 || made == 3072);
        if (!wait_ms) assert(made == 1024);
    }
    return underrun_frames;
}
int main(void) {
    assert(!stream_can_grow(1920, 1924, 960));
    assert(!stream_can_grow(1920, 2879, 960));
    assert(stream_can_grow(1920, 2880, 960));
    assert(stream_can_grow(644, 1024, 322));
    assert(!stream_can_grow(966, 1024, 322));
    assert(!stream_can_grow(1920, 2880, 0));
    assert(!stream_can_grow(INT32_MAX - 1, INT32_MAX, 960));
    puts("PASS AAudio grows only by full bursts");
    assert(!simulate(0));
    for (unsigned ms = 40; ms <= 50; ms += 5) {
        unsigned missing = simulate(ms);
        printf("VM wait %u ms, missed frames in simulated 10 s: %u\n", ms, missing);
        assert(!missing);
    }
    reset(0); producer_turn(); assert(rendered_frames == 3072);
    reset(0); fifo_out = fifo_in = FIFO_FRAMES - 128; producer_turn();
    assert(rendered_frames == 3072); /* two regions for first DSP block */
    reset(0); mix_us = 8000; producer_turn(); assert(rendered_frames == 1024);
    reset(0); mix_us = 4000; producer_turn(); assert(rendered_frames == 2048);
    reset(0); pause_after = 1; producer_turn(); assert(rendered_frames == 1024);
    reset(0); paused = 1; producer_turn(); assert(!rendered_frames);
    reset(0); active = 0; producer_turn(); assert(!rendered_frames);
    reset(0); active = 1; out_rate = 44100; assert(!void_audio_catch_up(1));
    reset(0); out_rate = 48000; mix_batch = 0; assert(!void_audio_catch_up(1));
    puts("PASS healthy pacing, FIFO wrap, delayed turns, time cap, pause, closed output and unbatched output");
}
"""
    with tempfile.TemporaryDirectory(prefix="cryo-audio-turn-") as temp:
        source, exe = Path(temp) / "producer.c", Path(temp) / "producer.exe"
        source.write_text(code, encoding="utf-8")
        subprocess.run([os.environ.get("ZIG") or "zig", "cc", "-std=c11", "-O1", str(source), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
