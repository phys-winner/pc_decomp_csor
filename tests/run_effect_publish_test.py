"""Run the actual effect publisher on the PC with a counting mock backend."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from run_host_runtime_test import ROOT, linux_path

scratch = Path(tempfile.gettempdir()) / "cryo26/effpub/host-test"
scratch.mkdir(parents=True, exist_ok=True)
header = (ROOT / "android/runtime/recomp_types.h").read_text()
guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert header.count(guard) == 1
(scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC test: existing scalar backend. */"))
shutil.copyfile(ROOT / "android/runtime/instruction_math.h", scratch / "instruction_math.h")
prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
exe = linux_path(scratch / "effect_publish_test")
subprocess.run(prefix + ["gcc", "-std=gnu11", "-O2", "-fno-strict-aliasing", "-ffunction-sections", "-fdata-sections",
    "-I" + linux_path(scratch), "-I" + linux_path(ROOT / "android/host"), "-I" + linux_path(ROOT / "android/runtime"),
    "-Wno-attributes", "-DRECOMP_X87_WINDOW", "-DVOID_GUEST_BASE=0x20000000ull",
    linux_path(ROOT / "tests/effect_publish_test.c"), "-Wl,--gc-sections", "-lm", "-o", exe], check=True)
for value in ("0", "1"):
    subprocess.run(prefix + ["env", "CRYO_EFFECT_PUBLISH_ALL=" + value, exe], check=True)
