"""tests/host_save_gather_test.c on a device: python tests/run_save_gather_test.py <serial> [seeds] [files per seed]
On the PC (tests/linux_unicorn.py):    python tests/test_save_gather.py random"""
import os, re, subprocess, sys, tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NDK = Path(os.environ["LOCALAPPDATA"]) / "Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
STUBS = """void void_cryo_loadstat_poll(int force) { (void)force; }
int cryo_menu_script_file(const char *name) { (void)name; return -1; }
int cryo_potato_file(const char *name, int truncate, int write) { (void)name; (void)truncate; (void)write; return -1; }
"""


def build(out, extra="", flags=()):
    stubs = out.with_suffix(".stubs.c")
    stubs.write_text(STUBS + extra)
    subprocess.run([NDK, "--target=aarch64-linux-android26", "-std=gnu11", "-O2", "-DRECOMP_X87_WINDOW", "-fno-strict-aliasing",
                    "-fwrapv", "-ffp-contract=off", "-ffunction-sections", "-fdata-sections", "-Wno-attributes",
                    "-I", ROOT / "android/host", "-I", ROOT / "android/runtime", "-pthread",
                    ROOT / "tests/host_save_gather_test.c", ROOT / "android/host/cryo_menu_patch.c",
                    ROOT / "android/host/cryo_loadstat.c", stubs, "-Wl,--gc-sections", "-lm", "-static", *flags, "-o", out], check=True)


def main():
    serial = sys.argv[1]
    seeds = int(sys.argv[2]) if len(sys.argv) > 2 else 4
    files = int(sys.argv[3]) if len(sys.argv) > 3 else 60
    if seeds < 1 or files < 1:
        sys.exit("positive seeds and files required")
    with tempfile.TemporaryDirectory() as folder:
        out = Path(folder) / "cryo_save_gather"
        build(out)
        if serial == "build":
            return
        adb = ["adb", "-s", serial]
        work = subprocess.check_output(adb + ["shell", "mktemp -d /data/local/tmp/cryo_save.XXXXXXXX"], text=True).strip()
        if not re.fullmatch(r"/data/local/tmp/cryo_save\.[a-zA-Z0-9]{8}", work):
            sys.exit("unexpected test directory")
        try:
            subprocess.run(adb + ["push", str(out), work + "/test"], check=True, stdout=subprocess.DEVNULL)
            shell = (f"cd {work} && chmod 755 test && for s in $(seq 1 {seeds}); "
                     f"do ./test {work}/game $s {files} || exit 1; done")
            return subprocess.run(adb + ["shell", shell]).returncode
        finally:
            subprocess.run(adb + ["shell", "rm -rf " + work], check=True)


if __name__ == "__main__":
    sys.exit(main())
