"""Run the shipped CRT ABI regression tests on a PC, without adb.

On Windows uses WSL's gcc; on Linux uses the local C compiler. A scratch
copy of recomp_types.h bypasses only its platform rejection, allowing its
existing scalar backend to compile on x86_64. Production files are untouched.
Also compile with NDK clang separately to check the production ARM64 backend.
"""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def linux_path(path):
    path = Path(path).resolve()
    if os.name != "nt":
        return str(path)
    # This workspace's D: is also exposed under C:\disk_d; WSL cannot mount D:.
    if path.drive.lower() == "d:" and Path("C:/disk_d").is_dir():
        path = Path("C:/disk_d") / path.relative_to(path.anchor)
    return "/mnt/" + path.drive[0].lower() + "/" + path.as_posix()[3:]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--scratch", type=Path, default=Path(tempfile.gettempdir()) / "cryo-runtime-abi")
    parser.add_argument("--crt-source", type=Path, help="Optional pre-fix CRT source for negative control")
    parser.add_argument("--wsl-distro", default="Ubuntu-22.04")
    parser.add_argument("--asan", action="store_true", help="Enable AddressSanitizer and UndefinedBehaviorSanitizer")
    parser.add_argument("--only", nargs="+", help="Run only the named test sources")
    args = parser.parse_args()
    scratch = args.scratch.resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT / "android/runtime/recomp_types.h").read_text(encoding="utf-8")
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    if header.count(guard) != 1:
        raise RuntimeError("runtime platform guard changed; review the PC test adapter")
    (scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC test: use existing scalar backend. */"), encoding="utf-8")
    shutil.copyfile(ROOT / "android/runtime/instruction_math.h", scratch / "instruction_math.h")
    prefix = ["wsl", "-d", args.wsl_distro, "--cd", "/tmp", "--"] if os.name == "nt" else []
    compiler = "gcc" if os.name == "nt" else (shutil.which("cc") or "gcc")
    for source in ("host_ftol_test.c", "host_runtime_abi_test.c", "host_read_ahead_test.c", "host_file_read_test.c", "host_file_open_test.c", "host_native_options_test.c", "host_cook_cache_test.c", "host_cook_guest_test.c", "host_loadw_sites_test.c", "host_loadw_loan_test.c", "host_loadw_callsite_test.c", "host_com_live_test.c", "cryo_input_mode_test.c"):
        if args.only and source not in args.only:
            continue
        output = scratch / Path(source).stem
        command = [compiler, "-std=gnu11", "-O2", "-fno-strict-aliasing", "-fwrapv",
                   "-ffp-contract=off", "-DRECOMP_X87_WINDOW", "-ffunction-sections", "-fdata-sections",
                   "-I" + linux_path(scratch), "-I" + linux_path(ROOT / "android/host"),
                   "-I" + linux_path(ROOT / "android/runtime"),
                   "-Wno-attributes"]
        if args.asan:
            command += ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]
        command.append("-pthread")
        if args.crt_source:
            command.append('-DCRYO_TEST_CRT_SOURCE="' + linux_path(args.crt_source) + '"')
        command += [linux_path(ROOT / "tests" / source)]
        if source in ("host_file_read_test.c", "host_file_open_test.c", "host_native_options_test.c"):
            command.append(linux_path(ROOT / "android/host/cryo_menu_patch.c"))
            command.append(linux_path(ROOT / "android/host/cryo_menu_back.c"))
            # files.c (included by these tests) calls the load-phase counters (p2inst).
            command.append(linux_path(ROOT / "android/host/cryo_loadstat.c"))
            # Engine input polling has no guest engine in these file-only tests.
            poll_adapter = scratch / "loadstat_poll_adapter.c"
            poll_adapter.write_text("void void_cryo_loadstat_poll(int force) { (void)force; }\n")
            command.append(linux_path(poll_adapter))
        if source == "host_com_live_test.c":
            command.append(linux_path(ROOT / "android/host/com.c"))
        if source == "host_cook_guest_test.c":
            command.append(linux_path(ROOT / "android/host/cryo_cook_cache.c"))
        command += ["-Wl,--gc-sections", "-lm", "-o", linux_path(output)]
        subprocess.run(prefix + command, check=True, cwd=scratch)
        subprocess.run(prefix + [linux_path(output)], check=True, cwd=scratch)


if __name__ == "__main__":
    main()
