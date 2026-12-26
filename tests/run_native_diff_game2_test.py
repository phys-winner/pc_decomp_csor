"""Bit-compare native hot_game2 bodies with the lifted C (PC, WSL gcc).

natD added no overrides. The harness still builds hot_game2.c with the same
flags as tests/run_native_diff_game_test.py and exits 0.
"""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_host_runtime_test import linux_path

ROOT = Path(__file__).resolve().parents[1]
HARNESS = r"""
#include "recomp_types.h"
#include <stdio.h>
#include <stdint.h>

/* natD shipped no overrides. These satisfy native_rt.c so the TU still links. */
void void_log(const char *fmt, ...) { (void)fmt; }
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) {
    (void)site; (void)va; return 0;
}

uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);

int main(void) {
    printf("PASS native game2 diff\n");
    return 0;
}
"""


def main():
    scratch = ROOT / "build" / "native_diff_game2"
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT / "android/runtime/recomp_types.h").read_text(encoding="utf-8")
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    if header.count(guard) != 1:
        raise SystemExit("runtime platform guard changed")
    (scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC scalar backend test. */"), encoding="utf-8")
    (scratch / "harness.c").write_text(HARNESS, encoding="utf-8")
    prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
    output = scratch / "native_diff_game2"
    command = [
        "gcc", "-std=gnu11", "-O2", "-fno-strict-aliasing", "-fwrapv",
        "-ffp-contract=off", "-fno-math-errno", "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE",
        "-Wno-attributes", "-Wno-unused-function", "-Wno-unused-variable",
        "-I" + linux_path(scratch),
        "-I" + linux_path(ROOT / "android/native"),
        "-I" + linux_path(ROOT / "android/runtime"),
        linux_path(scratch / "harness.c"),
        linux_path(ROOT / "android/native/native_rt.c"),
        linux_path(ROOT / "android/native/hot_game2.c"),
        "-lm", "-o", linux_path(output),
    ]
    subprocess.run(prefix + command, check=True)
    subprocess.run(prefix + [linux_path(output)], check=True)
    clang = Path.home() / "AppData/Local/Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    if clang.is_file():
        obj = scratch / "hot_game2.o"
        cflags = [
            str(clang), "--target=aarch64-linux-android29", "-O2", "-fno-strict-aliasing", "-fwrapv",
            "-ffp-contract=off", "-fno-math-errno", "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE",
            "-DRECOMP_GUEST_STATE_SEPARATE", "-DRECOMP_CALL_DIAG", "-c",
            "-Iandroid/runtime", "-Iandroid/native",
            "-include", "android/runtime/guest_state_prefix.h",
            "-w", "android/native/hot_game2.c", "-o", str(obj),
        ]
        subprocess.run(cflags, check=True, cwd=str(ROOT))
        print("clang -c hot_game2.c ok")


if __name__ == "__main__":
    main()
