#!/usr/bin/env python3
"""Compile and run the pure-PC canvas/FOV formula regression test."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def linux_path(path):
    path = Path(path).resolve()
    if path.drive.lower() == "d:" and Path("C:/disk_d").is_dir():
        path = Path("C:/disk_d") / path.relative_to(path.anchor)
    return "/mnt/" + path.drive[0].lower() + "/" + path.as_posix()[3:] if os.name == "nt" else str(path)


def main():
    with tempfile.TemporaryDirectory(prefix="cryo-canvas-") as temp:
        exe = Path(temp) / "cryo_canvas_test"
        prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
        compiler = "gcc" if os.name == "nt" else "cc"
        subprocess.run(prefix + [
            compiler, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
            "-I", linux_path(ROOT / "android/host"),
            linux_path(ROOT / "tests/cryo_canvas_test.c"),
            linux_path(ROOT / "android/host/cryo_canvas.c"), "-lm", "-o", linux_path(exe),
        ], check=True)
        subprocess.run(prefix + [linux_path(exe)], check=True)


if __name__ == "__main__":
    main()
