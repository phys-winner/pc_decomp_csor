"""Compile lifted pilot bodies and their native replacements; compare guest state."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from run_host_runtime_test import linux_path

ROOT = Path(__file__).resolve().parents[1]
NAMES = [
    "sub_00403751",
    "sub_0060E030",
    "sub_0060E04D",
    "sub_00614555",
    "sub_0061456C",
    "sub_006144F7",
    "sub_006145C8",
]


def extract(text, name, rename=False):
    token = f"void {name}(void) {{".encode()
    start = text.find(token)
    if start < 0:
        raise SystemExit(f"missing {name}")
    depth = 0
    for index in range(start, len(text)):
        byte = text[index]
        if byte == ord("{"):
            depth += 1
        elif byte == ord("}"):
            depth -= 1
            if depth == 0:
                body = text[start:index + 1]
                if rename:
                    body = body.replace(f"void {name}(void)".encode(), f"void {name}__lifted(void)".encode(), 1)
                return body
    raise SystemExit(f"unclosed {name}")


def main():
    scratch = ROOT / "build" / "native_diff"
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT / "android/runtime/recomp_types.h").read_text(encoding="utf-8")
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    if header.count(guard) != 1:
        raise SystemExit("runtime platform guard changed")
    (scratch / "recomp_types.h").write_text(header.replace(guard, "/* PC scalar backend test. */"), encoding="utf-8")
    blobs = {
        "sub_00403751": (ROOT / "generated/cryostasis/functions_0009.c").read_bytes(),
        "sub_0060E030": (ROOT / "generated/cryostasis/functions_0068.c").read_bytes(),
    }
    # The sqrt helpers live next to each other in functions_0070.c.
    helpers = (ROOT / "generated/cryostasis/functions_0070.c").read_bytes()
    parts = [b'#include <stdio.h>\n#include <stdlib.h>\n#include "recomp_types.h"\n',
             b"void sub_006267DF(void) { fprintf(stderr, \"matherr\\n\"); abort(); }\n"]
    for name in NAMES:
        if name in ("sub_00403751", "sub_0060E030", "sub_0060E04D"):
            continue
        parts.append(extract(helpers, name))
    parts.append(extract(blobs["sub_0060E030"], "sub_0060E04D"))
    parts.append(extract(blobs["sub_00403751"], "sub_00403751", rename=True))
    parts.append(extract(blobs["sub_0060E030"], "sub_0060E030", rename=True))
    parts.append(extract(blobs["sub_0060E030"], "sub_0060EA70", rename=True))
    parts.append(extract(blobs["sub_0060E030"], "sub_0060F53A", rename=True))
    (scratch / "lifted_pilots.c").write_bytes(b"\n".join(parts) + b"\n")
    prefix = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
    output = scratch / "native_diff"
    command = [
        "gcc", "-std=gnu11", "-O2", "-fno-strict-aliasing", "-fwrapv",
        "-ffp-contract=off", "-fno-math-errno", "-DRECOMP_X87_WINDOW", "-DRECOMP_GENERATED_CODE",
        "-Wno-attributes", "-Wno-unused-function",
        "-I" + linux_path(scratch),
        "-I" + linux_path(ROOT / "android/native"),
        "-I" + linux_path(ROOT / "android/runtime"),
        '-DCRYO_TEST_EXE="%s"' % linux_path(ROOT / "generated/input/cryostasis.exe"),
        linux_path(scratch / "lifted_pilots.c"),
        linux_path(ROOT / "android/native/native_rt.c"),
        linux_path(ROOT / "android/native/copy_mmx.c"),
        linux_path(ROOT / "android/native/cisqrt.c"),
        linux_path(ROOT / "android/native/crt.c"),
        linux_path(ROOT / "tests/native_diff_test.c"),
        "-lm", "-o", linux_path(output),
    ]
    subprocess.run(prefix + command, check=True)
    subprocess.run(prefix + [linux_path(output)], check=True)


if __name__ == "__main__":
    main()
