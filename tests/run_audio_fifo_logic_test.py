"""Compile and run the audio FIFO/prefill/fade helper test on the PC."""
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
    if path.drive.lower() == "d:" and Path("C:/disk_d").is_dir():
        path = Path("C:/disk_d") / path.relative_to(path.anchor)
    return "/mnt/" + path.drive[0].lower() + "/" + path.as_posix()[3:]


def main():
    scratch = Path(tempfile.mkdtemp(prefix="cryo-audio-fifo-"))
    prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
    compiler = "gcc" if os.name == "nt" else (shutil.which("cc") or "gcc")
    exe = scratch / "audio_fifo_logic_test"
    subprocess.run(prefix + [compiler, "-std=c11", "-Wall", "-Wextra", "-Werror",
                             "-I" + linux_path(ROOT / "android/host"),
                             linux_path(ROOT / "tests/audio_fifo_logic_test.c"), "-o", linux_path(exe)],
                   check=True, cwd=scratch)
    subprocess.run(prefix + [linux_path(exe)], check=True, cwd=scratch)


if __name__ == "__main__":
    main()
