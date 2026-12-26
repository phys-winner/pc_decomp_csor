"""Differentially execute the production native leaves and exact lifted bodies.

Windows uses the project's WSL distro and D: -> /mnt/c/disk_d mapping.
Only a scratch copy of the runtime's platform guard is adapted for scalar gcc.
"""
import os
from pathlib import Path
import subprocess

from run_host_runtime_test import linux_path
from run_native_diff_test import extract

ROOT = Path(__file__).resolve().parents[1]
TARGETS = [
    ("cryostasis/functions_0068.c", "0060E580"),
    ("cryostasis/functions_0071.c", "0061C500"),
    ("physxcore/functions_0033.c", "18155FE0"),
    ("d3dx9/functions_0031.c", "302F4125"),
    ("d3dx9/functions_0031.c", "302F5FD9"),
]


def main():
    scratch = ROOT / "build/native_ports"
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT / "android/runtime/recomp_types.h").read_text()
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    if header.count(guard) != 1:
        raise RuntimeError("runtime platform guard changed")
    (scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC scalar backend. */"))
    parts = [b'#include "recomp_types.h"\nvoid sub_0061593D(void);\nvoid sub_00615994(void);\n']
    for path, address in TARGETS:
        parts.append(extract((ROOT / "generated" / path).read_bytes(), "sub_" + address, rename=True))
    (scratch / "lifted.c").write_bytes(b"\n".join(parts))
    prefix = []
    if os.name == "nt":
        distros = subprocess.check_output(["wsl", "--list", "--quiet"]).decode("utf-16-le").split()
        distro = os.environ.get("CRYO_TEST_WSL_DISTRO", "splitsecond-panvk-build")
        if distro not in distros and "CRYO_TEST_WSL_DISTRO" not in os.environ:
            distro = "Ubuntu-22.04"
        print("Native ports WSL distro: " + distro, flush=True)
        prefix = ["wsl", "-d", distro, "--cd", "/tmp", "--"]
    output = scratch / "native_ports"
    command = ["gcc", "-std=gnu11", "-O2", "-fno-strict-aliasing", "-fwrapv",
               "-ffp-contract=off", "-fno-math-errno", "-DRECOMP_X87_WINDOW",
               "-DRECOMP_GENERATED_CODE", "-Wno-attributes", "-Wno-unused-function",
               "-I" + linux_path(scratch), "-I" + linux_path(ROOT / "android/native"),
               "-I" + linux_path(ROOT / "android/runtime")]
    command += [linux_path(path) for path in [scratch / "lifted.c",
                ROOT / "android/native/native_rt.c", ROOT / "android/native/crt_leaves.c",
                ROOT / "android/native/checksums.c", ROOT / "android/native/zlib_checksums.c",
                ROOT / "tests/native_ports_test.c"]]
    command += ["-lm", "-o", linux_path(output)]
    subprocess.run(prefix + command, check=True, cwd=ROOT)
    # Separate processes exercise once-read enable/verify environment switches.
    for mode in ("on", "verify", "off"):
        subprocess.run(prefix + [linux_path(output), mode], check=True, cwd=ROOT)


if __name__ == "__main__":
    main()
