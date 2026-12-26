"""PC differential/benchmark: frozen original versus current production decoder."""
from pathlib import Path
import os
import subprocess
import argparse
import tempfile
ROOT = Path(__file__).resolve().parents[1]
def linux_path(path):
    s = str(path.resolve()).replace("\\", "/")
    if len(s) > 1 and s[1] == ":":
        return ("/mnt/c/disk_d" if s[0].lower() == "d" else "/mnt/" + s[0].lower()) + s[2:]
    return s
def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--wsl-distro", default="Ubuntu-22.04")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    scratch = Path(tempfile.mkdtemp(prefix="bc_decode_"))
    source = (ROOT / "android/render10/r10_format.c").read_text()
    marker = "/* ------------------------------------------------------------------ BC decoding */"
    # Compile the actual current production decoder verbatim, omitting unrelated GPU tables/headers.
    (scratch / "production.c").write_text("#include <stdint.h>\n#include <string.h>\n" + source[source.index(marker):])
    prefix = ["wsl", "-d", args.wsl_distro, "--cd", "/tmp", "--"] if os.name == "nt" else []
    output = scratch / "bc_decode_test"
    flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if args.sanitize else []
    subprocess.run(prefix + ["gcc", "-std=gnu11", "-O2", "-Wall", "-Wextra", *flags,
        linux_path(scratch / "production.c"), linux_path(ROOT / "tests/bc_decode_test.c"),
        "-o", linux_path(output)], check=True)
    subprocess.run(prefix + [linux_path(output)], check=True)
if __name__ == "__main__":
    main()
