"""Compile the real GL queue against tiny EGL/GLES stubs and exercise its pthread paths."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from run_host_runtime_test import ROOT, linux_path


def main():
    prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
    compiler = "gcc" if os.name == "nt" else (shutil.which("gcc") or "cc")
    with tempfile.TemporaryDirectory(prefix="cryo-glq-test-") as temp:
        scratch = Path(temp)
        source = ROOT / "tests/glq_queue_test.c"
        stubs = ROOT / "tests/glq_stub"
        for sanitizer, mode in ((None, "0"), (None, "1"), ("thread", "1")):
            exe = scratch / ("glq_" + (sanitizer or "normal") + "_" + mode)
            command = [compiler, "-std=gnu11", "-O1", "-g", "-pthread", "-ffunction-sections", "-fdata-sections",
                       "-Wno-implicit-function-declaration", "-Wno-int-conversion", "-Wno-pointer-to-int-cast",
                       "-I" + linux_path(stubs), "-I" + linux_path(ROOT / "android/host"),
                       linux_path(source), "-Wl,--gc-sections", "-o", linux_path(exe)]
            if sanitizer:
                command[1:1] = ["-fsanitize=" + sanitizer, "-fno-omit-frame-pointer", "-no-pie"]
            subprocess.run(prefix + command, check=True)
            env = os.environ.copy()
            env["CRYO_GLQ_BATCH"] = mode
            env["CRYO_GLES_THREAD_SYNCALL"] = "0"
            subprocess.run(prefix + [linux_path(exe)], check=True, env=env, timeout=55)


if __name__ == "__main__":
    main()
