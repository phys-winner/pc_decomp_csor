#!/usr/bin/env python3
"""Scan 16-bit stereo PCM WAVs for silence gaps, clicks, repeats and clipping."""
import argparse
import array
import math
import struct
import wave
from pathlib import Path


def load(path):
    with wave.open(str(path), "rb") as wav:
        if wav.getnchannels() != 2 or wav.getsampwidth() != 2 or wav.getcomptype() != "NONE":
            raise ValueError("expected uncompressed 16-bit stereo PCM WAV")
        rate = wav.getframerate()
        raw = wav.readframes(wav.getnframes())
    samples = array.array("h")
    samples.frombytes(raw)
    if struct.pack("=H", 1) != struct.pack("<H", 1):
        samples.byteswap()
    return rate, samples


def analyze(rate, samples, silence_rms, window_ms, click_threshold, repeat_sizes):
    frames = len(samples) // 2
    events = []
    window = max(1, rate * window_ms // 1000)
    levels = []
    for start in range(0, frames, window):
        end = min(frames, start + window)
        chunk = samples[2 * start:2 * end]
        rms = math.sqrt(sum(x * x for x in chunk) / max(1, len(chunk)))
        levels.append((start, end, rms))

    # Only report a quiet run with non-quiet sound on both sides.
    i = 0
    while i < len(levels):
        if levels[i][2] > silence_rms:
            i += 1
            continue
        first = i
        while i < len(levels) and levels[i][2] <= silence_rms:
            i += 1
        if first and i < len(levels):
            begin, end = levels[first][0], levels[i - 1][1]
            if levels[first - 1][2] > silence_rms and levels[i][2] > silence_rms:
                events.append((begin, "silence-gap", end - begin))

    for frame in range(1, frames):
        jump = max(abs(samples[2 * frame] - samples[2 * frame - 2]),
                   abs(samples[2 * frame + 1] - samples[2 * frame - 1]))
        local_rms = levels[min(frame // window, len(levels) - 1)][2]
        if jump >= max(click_threshold, local_rms * 2.0):
            events.append((frame, "discontinuity", jump))

    clipped = []
    start = None
    for frame in range(frames):
        hit = any(abs(samples[2 * frame + ch]) == 32768 or samples[2 * frame + ch] == 32767
                  for ch in (0, 1))
        if hit and start is None:
            start = frame
        elif not hit and start is not None:
            clipped.append((start, frame - start))
            start = None
    if start is not None:
        clipped.append((start, frames - start))
    events.extend((begin, "clipping", size) for begin, size in clipped)

    base, mask = 1099511628211, (1 << 64) - 1
    keys = array.array("I", (((samples[2 * frame] & 0xffff) << 16) | (samples[2 * frame + 1] & 0xffff)
                              for frame in range(frames)))
    for size in repeat_sizes:
        if size <= 0 or 2 * size > frames:
            continue
        power = pow(base, size - 1, 1 << 64)
        first = second = 0
        for i in range(size):
            first = (first * base + keys[i]) & mask
            second = (second * base + keys[size + i]) & mask
        begin, reported_until = 0, -1
        last_begin = frames - 2 * size
        while begin <= last_begin:
            if begin >= reported_until and first == second and any(samples[2 * begin:2 * (begin + size)]):
                if samples[2 * begin:2 * (begin + size)] == samples[2 * (begin + size):2 * (begin + 2 * size)]:
                    events.append((begin, "repeated-block", size))
                    reported_until = begin + 2 * size
            if begin == last_begin:
                break
            first = (((first - keys[begin] * power) & mask) * base + keys[begin + size]) & mask
            second = (((second - keys[begin + size] * power) & mask) * base + keys[begin + 2 * size]) & mask
            begin += 1

    return sorted(events)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav", type=Path)
    parser.add_argument("--silence-rms", type=float, default=96.0, help="quiet-window RMS threshold (default: 96 PCM units)")
    parser.add_argument("--window-ms", type=int, default=5, help="silence classification window (default: 5 ms)")
    parser.add_argument("--click-threshold", type=int, default=3000, help="minimum adjacent sample jump (scaled by local RMS)")
    parser.add_argument("--repeat-blocks", default="128,256,512,1024,2048,4096",
                        help="comma-separated candidate repeated block sizes in frames")
    parser.add_argument("--max-events", type=int, default=2000)
    args = parser.parse_args()
    rate, samples = load(args.wav)
    sizes = [int(item) for item in args.repeat_blocks.split(",") if item]
    events = analyze(rate, samples, args.silence_rms, args.window_ms, args.click_threshold, sizes)
    print(f"rate={rate}Hz frames={len(samples) // 2} events={len(events)}")
    for frame, kind, size in events[:args.max_events]:
        print(f"{frame / rate:10.4f}s {kind:16s} size={size}")
    if len(events) > args.max_events:
        print(f"... {len(events) - args.max_events} more events")


if __name__ == "__main__":
    main()
