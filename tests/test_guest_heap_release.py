"""Exercise the real guest VM/dlmalloc on PC, with 4/16 KiB VM host pages."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from run_host_runtime_test import ROOT, linux_path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--memory", type=Path, default=ROOT / "android/host/memory.c")
    parser.add_argument("--wsl-distro", default="Ubuntu-22.04")
    args = parser.parse_args()
    scratch = Path(tempfile.mkdtemp(prefix="cryo-heap-release-"))
    header = (ROOT / "android/runtime/recomp_types.h").read_text(encoding="utf-8")
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    assert header.count(guard) == 1
    (scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC scalar backend. */"), encoding="utf-8")
    # Keep memory.c's relative dlmalloc include valid for an external negative control.
    source = args.memory.read_text(encoding="utf-8").replace('"../../reference/dlmalloc/doc/dlalloc-2.8.6/malloc.c"', '"' + linux_path(ROOT / "reference/dlmalloc/doc/dlalloc-2.8.6/malloc.c") + '"')
    (scratch / "memory.c").write_text(source, encoding="utf-8")
    prefix = ["wsl", "-d", args.wsl_distro, "--cd", "/tmp", "--"] if os.name == "nt" else []
    output = scratch / "heap-release"
    command = ["gcc" if os.name == "nt" else (shutil.which("cc") or "gcc"), "-std=gnu11", "-O2", "-fno-strict-aliasing", "-fwrapv", "-DRECOMP_X87_WINDOW", "-ffunction-sections", "-fdata-sections", "-Wno-attributes", "-pthread", "-I" + linux_path(scratch), "-I" + linux_path(ROOT / "android/host"), "-I" + linux_path(ROOT / "android/runtime"), linux_path(ROOT / "tests/guest_heap_release_test.c"), "-Wl,--gc-sections", "-lm", "-o", linux_path(output)]
    subprocess.run(prefix + command, check=True)
    failed = False
    for pages in (1, 4):
        result = subprocess.run(prefix + [linux_path(output), str(pages)])
        failed |= result.returncode != 0
    raise SystemExit(1 if failed else 0)


if __name__ == "__main__":
    main()
