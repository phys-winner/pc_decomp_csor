"""Replay saved audio-margin windows through the real C functions (WSL, no adb)."""
import json
import os
import pathlib
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(pathlib.Path(__file__).parent))
from run_host_runtime_test import linux_path

ROOT = pathlib.Path(__file__).resolve().parents[1]
DATA = json.loads((pathlib.Path(__file__).parent / "data/audio_margin_windows.json").read_text())


def source_versions():
    current = (ROOT / "android/host/audio_native.c").read_text()
    committed = subprocess.run(
        ["git", "show", "HEAD:android/host/audio_native.c"], cwd=ROOT,
        check=True, capture_output=True, text=True,
    ).stdout
    return (("HEAD", committed), ("work", current))


def make_harness(source, run, threshold_override=None):
    threshold_match = re.search(r"#define MARGIN_AUDIBLE_PEAK\s+(\d+)", source)
    threshold = int(threshold_match.group(1)) if threshold_match else 33
    if threshold_override is not None:
        threshold = threshold_override
    floor_start = source.index("static uint32_t margin_floor_us(")
    floor_end = source.index("static void set_watermarks(", floor_start)
    grow_start = source.index("static void margin_grow(")
    grow_end = source.index("/* With no stream", grow_start)
    floor_function = source[floor_start:floor_end]
    margin_functions = source[grow_start:grow_end]
    relax = re.search(r"static void margin_relax\(([^)]*)\)", margin_functions)
    if not relax:
        raise RuntimeError("margin_relax function not found")
    uses_peak = "window_peak" in relax.group(1)
    rows = run["windows"]
    window_data = ",\n".join("    {%d, %d, %d, %d}" % tuple(row) for row in rows)
    event_data = ", ".join("{%d, %d, %d}" % tuple(event) for event in run["events"]) or "{UINT32_MAX, 0, 0}"
    relax_arg = "rows[i][1], rows[i][3], rows[i][0]" if uses_peak else "rows[i][1], rows[i][3]"
    c = '''#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <stdatomic.h>
#include <assert.h>
#define MARGIN_FIRST_MS 6u
#define MARGIN_MAX_MS 250u
#define MIX_BATCH_MARGIN_MS 32u
#define MARGIN_AUDIBLE_PEAK @THRESHOLD@u
#define DUMP_MARGIN 1u
static uint64_t pcm_dump_frames;
static uint32_t margin_us, last_response_us, seen_underruns, seen_underrun_frames;
static unsigned clean_windows;
static int boot_relax_strict;
static _Atomic uint32_t underruns, underrun_frames;
static uint32_t out_rate=48000, burst_frames=192, low_water, high_water;
static int mix_batch_enabled(void) { return 1; }
static int audio_may_log(int64_t now) { (void)now; return 0; }
#define audio_log_message(...) ((void)0)
static uint32_t fifo_level(void) { return 0; }
static uint64_t void_monotonic_ns(void) { return 0; }
static void pcm_dump_event_add(int a, uint32_t b, uint32_t c, int d, uint64_t e, int64_t f)
{ (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
@FLOOR@
static void set_watermarks(void) {
    uint32_t floor = margin_floor_us();
    if (margin_us < floor) margin_us = floor;
    low_water = high_water = margin_us;
}
@MARGIN_FUNCTIONS@
static const uint32_t rows[][4] = {
@ROWS@
};
static const uint32_t event_rows[][3] = {@EVENTS@};
int main(void) {
    margin_us = 96000u;
    clean_windows = 0;
    boot_relax_strict = 1;
    set_watermarks();
    uint32_t previous_underruns = 0, previous_frames = 0;
    for (unsigned i=0; i<sizeof rows/sizeof rows[0]; ++i) {
        uint32_t before = margin_us;
        last_response_us = rows[i][3];
        for (unsigned e=0; e<sizeof event_rows/sizeof event_rows[0]; ++e)
            if (event_rows[e][0] == i && event_rows[e][2] > last_response_us)
                last_response_us = event_rows[e][2];
        if (rows[i][1]) {
            atomic_store(&underruns, previous_underruns + rows[i][1]);
            atomic_store(&underrun_frames, previous_frames + rows[i][2]);
            margin_grow(i);
            previous_underruns += rows[i][1];
            previous_frames += rows[i][2];
        }
        margin_relax(RELAX_ARGS);
        printf("%u,%u,%u,%u,%u,%u\\n", i, rows[i][0], rows[i][3], before,
               margin_us, rows[i][3] > before);
    }
    return 0;
}
'''
    c = (c.replace("@THRESHOLD@", str(threshold))
          .replace("@FLOOR@", floor_function)
          .replace("@MARGIN_FUNCTIONS@", margin_functions)
          .replace("@ROWS@", window_data)
          .replace("@EVENTS@", event_data)
          .replace("RELAX_ARGS", relax_arg))
    return c


def run_c(source, run, scratch, name, threshold_override=None):
    stem = f"{name}_{'scratch' if threshold_override is not None else 'replay'}"
    c_path = scratch / f"{stem}.c"
    exe_path = scratch / stem
    c_path.write_text(make_harness(source, run, threshold_override))
    prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
    subprocess.run(prefix + ["gcc", "-std=c11", "-O2", "-Wall", linux_path(c_path), "-o", linux_path(exe_path)],
                   check=True, cwd=scratch)
    result = subprocess.run(prefix + [linux_path(exe_path)], check=True, capture_output=True, text=True, cwd=scratch)
    parsed = []
    for line in result.stdout.splitlines():
        i, peak, response, before, after, late = map(int, line.split(","))
        parsed.append({"index": i, "peak": peak, "response": response,
                       "before": before, "after": after, "late": bool(late)})
    return parsed


def check_menu(run_name, run, result):
    # Only the saved menu underrun windows are asserted. Later gameplay results
    # remain observational because their max response can include a prior underrun.
    for index, _, answer in run["events"]:
        if index >= run["ready"]:
            continue
        row = result[index]
        assert row["before"] >= answer, (
            f"{run_name} menu answer {answer / 1000:.1f} ms at window {index} "
            f"exceeds margin {row['before'] / 1000:.1f} ms"
        )


def main():
    versions = source_versions()
    results = {}
    with tempfile.TemporaryDirectory(prefix="audio-margin-replay-") as temp:
        scratch = pathlib.Path(temp)
        for version, source in versions:
            results[version] = {}
            print(f"{version}: peak / max-response / margin-before -> after (ms); L=late")
            for run_name, run in DATA.items():
                rows = run_c(source, run, scratch, f"{version}_{run_name}")
                results[version][run_name] = rows
                for row in rows:
                    part = "menu" if row["index"] < run["ready"] else "game"
                    print(f"  {run_name} {row['index']:02d} {part:4s} peak={row['peak']:5d} "
                          f"resp={row['response']/1000:5.1f} before={row['before']/1000:5.1f} "
                          f"after={row['after']/1000:5.1f} {'L' if row['late'] else '-'}")
            if version == "work":
                for run_name, run in DATA.items():
                    check_menu(run_name, run, results[version][run_name])
                print("PASS working-copy menu assertions: both 87.5 ms and 60.6 ms answers covered")

        # Negative control: change only the scratch source's threshold to zero.
        current = versions[1][1]
        zero_results = {name: run_c(current, run, scratch, f"zero_{name}", 0)
                        for name, run in DATA.items()}
        try:
            for name, run in DATA.items():
                check_menu(name, run, zero_results[name])
        except AssertionError as error:
            print(f"PASS threshold-zero scratch fails menu assertion: {error}")
        else:
            raise AssertionError("threshold-zero scratch unexpectedly passed the menu assertion")

        for name, run in DATA.items():
            for index, _, answer in run["events"]:
                if index < run["ready"]:
                    head_late = results["HEAD"][name][index]["before"] < answer
                    work_late = results["work"][name][index]["before"] < answer
                    print(f"menu-answer {name} {answer/1000:.1f} ms: HEAD late={head_late}, work late={work_late}")
            for version in ("HEAD", "work"):
                game = results[version][name][run["ready"]:]
                lowest = min(row["after"] for row in game) / 1000
                last = game[-1]["after"] / 1000
                print(f"game-margin {name} {version}: low={lowest:.1f} ms, end={last:.1f} ms")
        print("Caveat: s1 window 3 (87.5 ms) and s2on window 4 (60.6 ms) maxima include the underrun answer measured before that event raised the margin; replay classifies those answers against the pre-event margin, but cannot predict the answer under a raised margin.")


if __name__ == "__main__":
    main()
