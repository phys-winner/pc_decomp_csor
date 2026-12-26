"""native_case.py for the lifted DLLs: bodies of one generated/<module>, aarch64 program under qemu-aarch64.

lifted   symbols that get a native twin in `sources`: the lifted body becomes sub_X__lifted
plain    other lifted bodies (bodies behind their jump thunks are added)
sources  C files of the replacement, compiled with the flags of the host code
Every other called function has to be in the harness, or it aborts by name. Calls of a splice (tools/fmod_seams.py) from a
lifted body go to seam_<name>, which the harness defines; without a definition it returns 0, that is the lifted code runs."""
from pathlib import Path
import re
import subprocess
import sys

import native_case
from native_case import PROFILE, ROOT, emulator, extract

X87SRC = native_case.X87SRC.parent
IMAGES = {"fmodex": "fmodex.dll", "physxcore": "physxcore.dll"}


def image(module):
    return next(p for p in sorted((ROOT / "generated/input").glob("*")) if p.name.lower() == IMAGES[module])


def build(name, module, harness, kind, lifted=(), plain=(), sources=(), defines=()):
    scratch = ROOT / "build" / ("native_" + name) / kind
    scratch.mkdir(parents=True, exist_ok=True)
    texts = {}
    for path in sorted((ROOT / "generated" / module).glob("functions_*.c")):
        better = X87SRC / module / path.name
        texts[path.name] = (better if kind == "prod" and better.is_file() else path).read_bytes()
    played = set(re.findall(r"^void (sub_[0-9A-F]{8})\(void\)\s*\{", harness, re.M))
    bodies, plain, queue = [], list(plain), [*lifted, *plain]
    while queue:
        symbol = queue.pop(0)
        text = next((t for t in texts.values() if f"void {symbol}(void) {{".encode() in t), None)
        if text is None:
            continue
        bodies.append(extract(text, symbol))
        for target in re.findall(rb"RECOMP_ITAIL\(0x([0-9A-F]{8})u\)", bodies[-1]):
            target = "sub_" + target.decode()
            if target not in played and target not in plain and target not in lifted:
                plain.append(target)
                queue.append(target)
    code = re.sub(rb"\bvoid_cryo_(\w+)\(", rb"seam_\1(", b"\n".join(bodies))
    if kind == "prod":
        code, form = native_case.release_form(code, module)
        defines = [*defines, *form]
    known = played | set(plain) | set(lifted)
    called = {n.decode() for n in re.findall(rb"\b(sub_[0-9A-F]{8})\b", code)}
    for source in sources:
        called |= set(re.findall(r"\b(sub_[0-9A-F]{8})\b(?!__lifted)", Path(source).read_text(encoding="utf-8")))
    seams = {n.decode() for n in re.findall(rb"\b(seam_\w+)\(", code)}
    declared = [f"void {n}(void);" for n in sorted(called | known)]
    out = ["#include <stdio.h>", "#include <stdlib.h>", "#include <math.h>", '#include "recomp_types.h"', *declared]
    (scratch / "lifted.c").write_bytes("\n".join(out).encode() + b"\n" + code + b"\n")
    stubs = ["#include <stdio.h>", "#include <stdlib.h>", *declared]
    stubs += [f'__attribute__((weak)) void {n}(void) {{ fprintf(stderr, "{n} called\\n"); abort(); }}' for n in sorted(called - known)]
    stubs += [f"__attribute__((weak)) int {n}(void) {{ return 0; }}" for n in sorted(seams)]
    stubs += [f"void {n}__lifted(void);" for n in lifted] + ["void (*nc_body(unsigned va))(void)", "{", "    switch (va) {"]
    stubs += [f"    case 0x{n[4:]}u: return {n + '__lifted' if n in lifted else n};" for n in sorted(known) if n in lifted or n in played or n.encode() in code]
    stubs += ["    default: return 0;", "    }", "}"]
    (scratch / "stubs.c").write_text("\n".join(stubs) + "\n", encoding="utf-8")
    (scratch / "harness.c").write_text('#include "native_case.h"\n' + harness, encoding="utf-8")
    tools = Path(native_case.os.environ.get("ANDROID_HOME") or native_case.os.environ.get("LOCALAPPDATA", "") + "/Android/Sdk") \
        / "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin"
    clang, objcopy = str(tools / "clang.exe"), str(tools / "llvm-objcopy.exe")
    common = ["--target=aarch64-linux-android29", "-O2", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off", "-fno-math-errno",
              "-DRECOMP_X87_WINDOW", *defines, *(f"-I{ROOT / d}" for d in ("android/runtime", "android/host", "android/native", "tests", "android/render10"))]
    separate = ["-DRECOMP_CALL_DIAG", "-DRECOMP_GUEST_STATE_SEPARATE", "-mllvm", "-basic-aa-separate-storage",
                "-include", (ROOT / "android/runtime/guest_state_prefix.h").as_posix()]
    generated = ["-w", "-mcpu=cortex-a76", *separate]
    if kind == "prod" and PROFILE.is_file():
        generated += ["-fprofile-use=" + PROFILE.as_posix(), "-Wno-profile-instr-unprofiled", "-Wno-profile-instr-out-of-date"]
    objects = []
    for source, flags in [(scratch / "lifted.c", generated), (scratch / "stubs.c", ["-w"]), (scratch / "harness.c", ["-w", "-std=gnu11"]),
                          (ROOT / "android/native/native_rt.c", ["-std=gnu11"]),
                          *((Path(s), ["-std=gnu11", "-w", "-DRECOMP_CALL_DIAG", "-DUT3_ANDROID_APP", *(separate[1:] if "native" in Path(s).parts else [])]) for s in sources)]:
        objects.append(str(scratch / (source.stem + ".o")))
        subprocess.run([clang, *common, *flags, "-c", str(source), "-o", objects[-1]], check=True)
    if lifted:
        subprocess.run([objcopy, *(f"--redefine-sym={s}={s}__lifted" for s in lifted), objects[0]], check=True)
    subprocess.run([clang, "--target=aarch64-linux-android29", "-static", *objects, "-lm", "-o", str(scratch / "test")], check=True)
    return scratch / "test"


def run(name, module, harness, slots, cases=20000, seeds=4, cost_cases=400, **options):
    """Command line and harness as in native_case.run."""
    cases = int(sys.argv[1]) if len(sys.argv) > 1 else cases
    seeds = int(sys.argv[2]) if len(sys.argv) > 2 else seeds
    failed, program = 0, None
    for kind in ("raw", "prod") if "raw" not in sys.argv else ("raw",):
        program = build(name, module, harness, kind, **options)
        running = [subprocess.Popen(emulator(program, [image(module), cases if kind == "raw" else cases // 4, k + 1]),
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) for k in range(seeds if kind == "raw" else 1)]
        for k, process in enumerate(running):
            text = process.communicate()[0].strip()
            print(f"{kind} seed {k + 1}: exit {process.returncode}\n{text}", flush=True)
            failed += process.returncode != 0
    if "raw" not in sys.argv:
        counted = subprocess.run(emulator(program, [image(module), cost_cases, 99], count=True),
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True).stdout
        found = {int(m[1]): (int(m[2]), float(m[3])) for m in re.finditer(r"icount slot (\d+): runs (\d+), .*per run ([\d.]+)", counted)}
        for slot, label in enumerate(slots):
            if slot * 2 in found and slot * 2 + 1 in found:
                (n, before), (_, after) = found[slot * 2], found[slot * 2 + 1]
                print(f"aarch64 instructions per call, {label}: before {before:.0f}, after {after:.0f} ({100 * after / before:.0f} %), {n} calls")
    raise SystemExit(failed)
