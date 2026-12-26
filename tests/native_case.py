"""Build one aarch64 program with lifted bodies, their android/native replacements and a harness, and run it under qemu-aarch64
(or, with CRYO_TEST_UNICORN=1, without WSL on Unicorn: tests/arm64_user.py).

raw   lifted bodies from generated/ (the ground truth) with every register in its own global, for the comparison.
prod  lifted bodies of a release build (x87 locals, CRYO_X87SRC, by default the last build of this tree) compiled with the
      release flags and, when it is there, the release profile: the instruction counts per call are taken from this one.
The counts come from tests/qemu_icount.c. They are executed aarch64 instructions, not time on the phone."""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(1, str(Path(__file__).resolve().parents[1] / "tools"))
import call_facts
import guest_address
from run_host_runtime_test import linux_path
from run_native_diff_game_test import extract

ROOT = Path(__file__).resolve().parents[1]
X87SRC = Path(os.environ.get("CRYO_X87SRC", next((str(p) for p in (ROOT / "build/android/x87src_plain/cryostasis", ROOT / "build/android/x87src/cryostasis")
                                                   if p.is_dir()), "")))         # the copies before guest_address.fold
SOURCES = Path(os.environ.get("CRYO_NATIVE_SOURCES", str(ROOT / "android/native")))     # another copy, for mutation checks
PROFILE = Path(os.environ.get("CRYO_PGO", str(ROOT / "config/pgo/cryo66.profdata")))
GUEST_CPU = [] if os.environ.get("CRYO_GUEST_CPU") == "0" else ["-DRECOMP_GUEST_CPU", "-DRECOMP_NO_C1"]     # as build_android.py --guest-cpu
WSL = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []
UNICORN = os.environ.get("CRYO_TEST_UNICORN", "0") == "1"       # tests/arm64_user.py instead of qemu-aarch64 in WSL
SELF = os.environ.get("CRYO_TEST_SELF", "0") == "1"             # the lifted bodies against themselves: what a harness reports then is its own noise


def release_form(code, module):
    """The lifted bodies as build_android.py writes them, and the flags for them. CRYO_CALL_FACTS=1: also without the flags that nobody
    reads, with values in their place that show, and with a hand-over at every fifth pass of a loop; a test that compares the flags or the
    count of passes after a lifted body fails then."""
    if not GUEST_CPU:
        return code, []
    if os.environ.get("CRYO_CALL_FACTS") != "1":
        return guest_address.fold(code), GUEST_CPU
    facts = {**call_facts.load()[module], "jumps": {}, "bodies": ()}         # the harness plays the bodies behind the jumps
    return guest_address.fold(code, facts), [*GUEST_CPU, "-DRECOMP_FLAG_CHECK", "-DRECOMP_YIELD_EVERY=5u"]


def emulator(program, arguments, count=False):
    """The command that runs an aarch64 test program; count adds the lines of qemu_icount.c."""
    if UNICORN:
        return [sys.executable, str(ROOT / "tests/arm64_user.py"), *(["-count"] if count else []), str(program), *map(str, arguments)]
    arguments = [linux_path(a) if isinstance(a, Path) else str(a) for a in arguments]
    return WSL + ["qemu-aarch64", *(["-plugin", linux_path(plugin()), "-d", "plugin"] if count else []), linux_path(program), *arguments]


def build(name, harness, lifted, natives, kind, plain=(), thunks=None, defines=(), modules=(), linked=()):
    """lifted: symbols that get a native twin (the lifted body becomes sub_X__lifted); plain: other lifted bodies;
    thunks: {symbol: symbol}. Bodies behind their jumps are added. Every other called function has to be in the harness, or it
    aborts by name. Indirect calls ask the harness's nc_resolver, then this table of the bodies. linked: those of the lifted that
    the other lifted bodies reach through their native twin, as in the game."""
    scratch = ROOT / "build" / ((f"mutant_{SOURCES.name}_" if "CRYO_NATIVE_SOURCES" in os.environ else "native_") + name) / kind
    scratch.mkdir(parents=True, exist_ok=True)
    texts = {}
    for path in sorted((ROOT / "generated/cryostasis").glob("functions_*.c")):
        better = X87SRC / path.name
        texts[path.name] = (better if kind == "prod" and better.is_file() else path).read_bytes()
    for module in modules:                                          # bodies of other images, as they were lifted (also in the release form)
        for path in sorted((ROOT / "generated" / module).glob("functions_*.c")):
            texts[module + "/" + path.name] = path.read_bytes()
    played = set(re.findall(r"^void (sub_[0-9A-F]{8})\(void\)\s*\{", harness, re.M)) | set(thunks or {})
    bodies, plain, queue = [], list(plain), [*lifted, *plain]
    while queue:
        symbol = queue.pop(0)
        text = next((t for t in texts.values() if f"void {symbol}(void) {{".encode() in t), None)
        if text is None:
            continue
        bodies.append(extract(text, symbol))
        for target in re.findall(rb"RECOMP_ITAIL\(0x([0-9A-F]{8})u\)", bodies[-1]):    # a body behind a jump thunk
            target = "sub_" + target.decode()
            if target not in played and target not in plain and target not in lifted:
                plain.append(target)
                queue.append(target)
    code = b"\n".join(bodies)
    if kind == "prod":
        code, form = release_form(code, "cryostasis")
        defines = [*defines, *form]
    for symbol in linked:
        code = code.replace(f"void {symbol}(void) {{".encode(), f"void {symbol}__lifted(void) {{".encode())
    known = played | set(plain) | set(lifted)
    called = {n.decode() for n in re.findall(rb"\b(sub_[0-9A-F]{8})\b", code)}
    for source in natives:
        called |= set(re.findall(r"\b(sub_[0-9A-F]{8})\b(?!__lifted)", source.read_text(encoding="utf-8")))
    out = ["#include <stdio.h>", "#include <stdlib.h>", "#include <math.h>", '#include "recomp_types.h"']
    out += [f"void {n}(void);" for n in sorted(called | known)]
    (scratch / "lifted.c").write_bytes("\n".join(out).encode() + b"\n" + code + b"\n")
    stubs = ["#include <stdio.h>", "#include <stdlib.h>"] + [f"void {n}(void);" for n in sorted(called | known)]
    stubs += [f"void {n}(void) {{ {t}(); }}" for n, t in (thunks or {}).items()]
    stubs += [f'__attribute__((weak)) void {n}(void) {{ fprintf(stderr, "{n} called\\n"); abort(); }}' for n in sorted(called - known)]
    stubs += [f"void {n}__lifted(void);" for n in lifted] + ["void (*nc_body(unsigned va))(void)", "{", "    switch (va) {"]
    stubs += [f"    case 0x{n[4:]}u: return {n + '__lifted' if n in lifted else n};" for n in sorted(known) if n in lifted or n in played or n.encode() in code]
    stubs += ["    default: return 0;", "    }", "}"]
    (scratch / "stubs.c").write_text("\n".join(stubs) + "\n", encoding="utf-8")
    twice = "".join(f"#define {n} {n}__lifted\n" for n in lifted if n not in played) if SELF else ""
    (scratch / "harness.c").write_text('#include "native_case.h"\n' + twice + harness, encoding="utf-8")
    sdk = Path(os.environ.get("ANDROID_HOME") or os.environ.get("LOCALAPPDATA", "") + "/Android/Sdk")
    tools = sdk / "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin"
    clang, objcopy = str(tools / "clang.exe"), str(tools / "llvm-objcopy.exe")
    common = ["--target=aarch64-linux-android29", "-O2", "-fno-strict-aliasing", "-fwrapv", "-ffp-contract=off", "-fno-math-errno",
              "-DRECOMP_X87_WINDOW", *defines, "-I" + str(ROOT / "android/runtime"), "-I" + str(ROOT / "android/host"),
              "-I" + str(SOURCES), "-I" + str(ROOT / "tests")]
    replacement = ["-DRECOMP_CALL_DIAG", "-DRECOMP_GUEST_STATE_SEPARATE", "-mllvm", "-basic-aa-separate-storage",
                   "-include", (ROOT / "android/runtime/guest_state_prefix.h").as_posix()]
    generated = ["-w", "-mcpu=cortex-a76", *replacement]
    if kind == "prod" and PROFILE.is_file():
        generated += ["-fprofile-use=" + PROFILE.as_posix(), "-Wno-profile-instr-unprofiled", "-Wno-profile-instr-out-of-date"]
    objects, commands = [], []
    for source, flags in [(scratch / "lifted.c", generated), (scratch / "stubs.c", ["-w"]), (scratch / "harness.c", ["-w", "-std=gnu11"]),
                          (ROOT / "android/native/native_rt.c", ["-std=gnu11"]), *((n, ["-Wall", *replacement]) for n in natives)]:
        objects.append(str(scratch / (source.stem + ".o")))
        commands.append([clang, *common, *flags, "-c", str(source), "-o", objects[-1]])
    # The lifted bodies are the slow part and rarely change: their object is kept, by the contents of everything it is made of.
    key = hashlib.sha256(repr(commands[0][:-3]).encode() + (scratch / "lifted.c").read_bytes())
    for header in sorted((ROOT / "android/runtime").glob("*.h")):
        key.update(header.read_bytes())
    if kind == "prod" and PROFILE.is_file():
        key.update(PROFILE.read_bytes())
    kept = ROOT / "build/lifted_objects" / (key.hexdigest()[:32] + ".o")
    if kept.is_file():
        shutil.copyfile(kept, objects[0])
    with ThreadPoolExecutor(4) as pool:
        for done in [pool.submit(subprocess.run, c, check=True) for c in commands[kept.is_file():]]:
            done.result()
    if not kept.is_file():
        kept.parent.mkdir(parents=True, exist_ok=True)
        part = kept.with_suffix(f".{os.getpid()}")
        shutil.copyfile(objects[0], part)
        os.replace(part, kept)
    # Renamed after the compilation: the profile knows the bodies by their release names.
    subprocess.run([objcopy, *(f"--redefine-sym={s}={s}__lifted" for s in lifted if s not in linked), objects[0]], check=True)
    output = scratch / "test"
    subprocess.run([clang, "--target=aarch64-linux-android29", "-static", *objects, "-lm", "-o", str(output)], check=True)
    return output


def plugin():
    output = ROOT / "build" / "libicount.so"
    if not output.is_file():
        output.parent.mkdir(exist_ok=True)
        subprocess.run(WSL + ["gcc", "-shared", "-fPIC", "-O2", "-Wl,--unresolved-symbols=ignore-all", linux_path(ROOT / "tests/qemu_icount.c"),
                              "-o", linux_path(output)], check=True)
    return output


def image():
    return next(p for p in sorted((ROOT / "generated/input").glob("*")) if p.name.lower() == "cryostasis.exe")


SIDE_BY_SIDE = max(1, int(os.environ.get("CRYO_TEST_JOBS", "2")))      # emulators at the same time
FIRST_SEED = int(os.environ.get("CRYO_TEST_FIRST_SEED", "1"))


def run(name, harness, lifted, natives, slots, cases=20000, seeds=4, cost_cases=400, **options):
    """The harness's main gets: image, cases, seed. It returns 0 when every case matches.
    Command line: [cases] [seeds] [raw]; raw leaves out the release bodies and the counts."""
    natives = [SOURCES / n for n in natives]
    cases = int(sys.argv[1]) if len(sys.argv) > 1 else cases
    seeds = int(sys.argv[2]) if len(sys.argv) > 2 else seeds
    failed = 0
    name += "_self" if SELF else ""
    for kind in ("raw", "prod") if "raw" not in sys.argv else ("raw",):
        program = build(name, harness, lifted, natives, kind, **options)
        numbers = range(FIRST_SEED, FIRST_SEED + (seeds if kind == "raw" else 1))
        for first in range(0, len(numbers), SIDE_BY_SIDE):
            running = [(k, subprocess.Popen(emulator(program, [image(), cases if kind == "raw" else cases // 4, k]),
                                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)) for k in numbers[first:first + SIDE_BY_SIDE]]
            for k, process in running:
                text = process.communicate()[0].strip()
                print(f"{kind} seed {k}: exit {process.returncode}\n{text}", flush=True)
                failed += process.returncode != 0
    if "raw" in sys.argv:
        raise SystemExit(failed)
    counted = subprocess.run(emulator(program, [image(), cost_cases, 99], count=True),
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True).stdout
    found = {int(m[1]): (int(m[2]), float(m[3])) for m in re.finditer(r"icount slot (\d+): runs (\d+), .*per run ([\d.]+)", counted)}
    for slot, label in enumerate(slots):
        if slot * 2 in found and slot * 2 + 1 in found:
            (n, before), (_, after) = found[slot * 2], found[slot * 2 + 1]
            print(f"aarch64 instructions per call, {label}: lifted {before:.0f}, native {after:.0f} ({100 * after / before:.0f} %), {n} calls")
    if failed:
        raise SystemExit(f"{failed} runs failed")
