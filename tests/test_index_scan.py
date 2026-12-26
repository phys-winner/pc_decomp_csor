"""android/render10/r10_index_scan.h against the loop that r10_index_range had before, aarch64 on Unicorn (tests/arm64_user.py), no WSL.
The data ends at the end of its memory: a read behind it stops the test.    python tests/test_index_scan.py [rounds]"""
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "r10_index_scan.h"
#define HINT(n) __asm__ volatile("hint #%0" :: "i"(n) : "memory")
static uint64_t seed = 88172645463325252ull;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (uint32_t)(seed >> 16); }
/* the text of r10_index_range up to g180 */
static __attribute__((noinline)) void plain(const uint8_t *data, uint32_t begin, uint32_t count, int wide, int restart, uint32_t *lo, uint32_t *hi) {
    uint32_t mn = 0xFFFFFFFFu, mx = 0;
    if (wide) {
        const uint32_t *p = (const uint32_t *)(data + begin);
        for (uint32_t i = 0; i < count; ++i) { uint32_t v = p[i]; if (restart && v == 0xFFFFFFFFu) continue; if (v < mn) mn = v; if (v > mx) mx = v; }
    } else {
        const uint16_t *p = (const uint16_t *)(data + begin);
        for (uint32_t i = 0; i < count; ++i) { uint32_t v = p[i]; if (restart && v == 0xFFFFu) continue; if (v < mn) mn = v; if (v > mx) mx = v; }
    }
    *lo = mn; *hi = mx;
}
static __attribute__((noinline)) void scan(const uint8_t *data, uint32_t begin, uint32_t count, int wide, int restart, uint32_t *lo, uint32_t *hi) {
    r10_index_scan(data + begin, count, wide, restart, lo, hi);
}
int main(int argc, char **argv) {
    enum { SIZE = 0x100000 };
    uint8_t *m = mmap((void *)0x6000000000, SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
    unsigned long bad = 0, cases = 0, empty = 0;
    if (m != (void *)0x6000000000) return 2;
    if (argc > 2) {     /* counts: one shadow volume of 6000 indices */
        uint32_t a, b;
        for (uint32_t i = 0; i < 6000; ++i) { uint32_t v = rnd() % 1500; memcpy(m + 4 * i, &v, 4); }
        HINT(80); plain(m, 0, 6000, 1, 0, &a, &b); HINT(96);
        HINT(81); scan(m, 0, 6000, 1, 0, &a, &b); HINT(97);
        return 0;
    }
    for (int round = 0; round < atoi(argv[1]); ++round)
        for (uint32_t count = 0; count < 150; ++count)
            for (int form = 0; form < 4; ++form) {
                int wide = form & 1, restart = form >> 1;
                uint32_t unit = wide ? 4 : 2, begin = SIZE - (count + (rnd() % 3 ? 0 : rnd() % 9)) * unit, mode = rnd() % 5, a[2], b[2];
                uint32_t base = mode == 1 ? 0xFFFFFFF0u : rnd(), mask = mode < 2 ? 15 : mode == 2 ? 0xFFFF : ~0u;
                for (uint32_t at = begin; at < SIZE; at += unit) {
                    uint32_t v = mode == 4 ? ~0u : (base & ~mask) | (rnd() & mask);
                    if (rnd() % 6 == 0) v = rnd() % 3 ? ~0u : 0;
                    if (mode == 4 && rnd() % 40) v = ~0u;
                    memcpy(m + at, &v, unit);
                }
                plain(m, begin, count, wide, restart, a, a + 1);
                scan(m, begin, count, wide, restart, b, b + 1);
                ++cases; empty += a[0] > a[1];
                if (memcmp(a, b, 8) && ++bad < 9) printf("count %u wide %d restart %d: %x..%x, plain %x..%x\n", count, wide, restart, b[0], b[1], a[0], a[1]);
            }
    printf("%lu cases, %lu without a vertex, %lu mismatches\n", cases, empty, bad);
    return bad != 0;
}
"""


def main():
    scratch = ROOT / "build/index_scan"
    scratch.mkdir(parents=True, exist_ok=True)
    (scratch / "test.c").write_text(SOURCE, encoding="utf-8")
    sdk = Path(os.environ.get("ANDROID_HOME") or os.environ.get("LOCALAPPDATA", "") + "/Android/Sdk")
    clang = sdk / "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    subprocess.run([str(clang), "--target=aarch64-linux-android29", "-static", "-O2", "-Wall", "-fno-strict-aliasing",
                    "-I" + str(ROOT / "android/render10"), str(scratch / "test.c"), "-o", str(scratch / "test")], check=True)
    run = [sys.executable, str(ROOT / "tests/arm64_user.py")]
    code = subprocess.run([*run, str(scratch / "test"), sys.argv[1] if len(sys.argv) > 1 else "40"]).returncode
    subprocess.run([*run, "-count", str(scratch / "test"), "1", "count"])
    raise SystemExit(code)


if __name__ == "__main__":
    main()
