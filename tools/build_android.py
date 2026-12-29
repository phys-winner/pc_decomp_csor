"""Compile the Cryostasis Android host and the lifted game into libcryostasis.so.

The present-pass SPIR-V header is the one already generated for the identical
shader sources. Game effect libraries are a separate build (not this script).
"""
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from threading import Lock
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor, as_completed
from pathlib import Path

import linked_modules
from android_abi import ABIS, ARM32, ARM64, subdir, target

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get("ANDROID_SDK_ROOT", Path.home() / "AppData/Local/Android/Sdk"))
# The shared launcher base: its native/ folder holds replacements/crash_marker.h (android/host/core.c).
LAUNCHER = next((path for path in (
    Path(os.environ["PORT_LAUNCHER"]) if os.environ.get("PORT_LAUNCHER") else None,
    ROOT / "android/launcher") if path is not None and (path / "native/replacements/crash_marker.h").is_file()), None)
# UT3 guest hooks copied with the BioShock activity. Cryostasis input is input.c plus Java.
SKIP_HOST = {
    "touch_game.c", "touch_menu.c", "ui_hud.c", "ui_camera.c", "ui_list_scale.c", "loading.c",
}
# Tablet A/B profiles apply only to lifted functions and dispatch, never the host.
# A510 (cores 0-3) and A715 (4-7) advertise identical ISA features; MTE is
# absent from /proc/cpuinfo, so disable it explicitly for migration safety.
# Change the default only for repeated, temperature-matched wins >=3%.
# Tablet Vulkan/1080 pooled medians: V0 51.56 ms, V1 46.65 ms, V2 48.95 ms.
# 2026-12-04: target is now Redmi Note 8 Pro (MT6785, Cortex-A76/A55, ARMv8.2): the
# a715 profiles (ARMv9) SIGILL there. V3 = A76 tuning, safe on A55 (same ISA).
DEFAULT_GEN_OPT = "V0"
GEN_OPT_FLAGS = {
    "V0": ["-O2"],
    "V1": ["-O2", "-mcpu=cortex-a715+nomemtag"],
    "V2": ["-O3", "-mcpu=cortex-a715+nomemtag"],
    "V3": ["-O2", "-mcpu=cortex-a76"],
}
# Full O3 builds exceed the tablet A/B time budget. Limit V2's O3 pass to
# Cryostasis chunks containing the top ten functions in run-g8-perf2.
GEN_O3_HOT_CHUNKS = {
    "functions_0062.c", "functions_0063.c", "functions_0007.c", "functions_0065.c",
    "functions_0047.c", "functions_0035.c", "functions_0004.c", "functions_0012.c",
}


def sha(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def ensure_present_shaders():
    target = ROOT / "build/render10/r10_vk_shaders.h"
    if target.is_file() and b"r10_present_vert" in target.read_bytes() and b"r10_fsr_easu_es" in target.read_bytes():
        return target
    # The BioShock port's generator: the same shader sources plus AMD FSR1, compiled by the NDK's glslc.
    # It runs in its own process because both ports have modules named build_android and x87_locals.
    donor = ROOT / "reference/bioshock"
    if not (donor / "tools/build_android.py").is_file() or not (donor / "reference/fsr1/ffx-fsr").is_dir():
        raise SystemExit("reference/bioshock or its reference/fsr1 submodule is missing; see readme.md")
    for source in sorted((ROOT / "android/render10/shaders").iterdir()):
        upstream = donor / "android/render10/shaders" / source.name
        if source.read_bytes().replace(b"\r\n", b"\n") != upstream.read_bytes().replace(b"\r\n", b"\n"):
            raise SystemExit("present-pass shader differs from reference/bioshock: " + source.name)
    code = ("import sys; from pathlib import Path; sys.path.insert(0, sys.argv[1]); import build_android as b; "
            "b.VK_SHADERS = Path(sys.argv[2]); b.SHADER_TOOLS = Path(sys.argv[3]); b.vulkan_port_shaders()")
    subprocess.run([sys.executable, "-B", "-c", code, str(donor / "tools"), str(target),
                    str(SDK / "ndk/27.2.12479018/shader-tools/windows-x86_64")], check=True)
    return target


def generated_sources():
    generated = ROOT / "generated"
    specs = linked_modules.linked()
    if not any(spec.get("exe") for spec in specs):
        raise ValueError("Generated module list has no executable")
    sources = [generated / "dispatch.c"]
    for spec in specs:
        name = spec["file"]
        directory = generated / spec["name"]
        if spec["name"] == "fmodex" and os.environ.get("CRYO_FMOD_SEAMS") != "0":
            # Read-only: do not add tool bytes/mtimes to compile_one's cache key.
            result = subprocess.run([sys.executable, str(ROOT / "tools/fmod_seams.py"),
                                     "--check", str(directory)], check=False)
            if result.returncode:
                raise ValueError("FMOD native seams are missing or invalid. Restore them with "
                                 "python tools/fmod_seams.py --apply, or explicitly bypass "
                                 "this check with CRYO_FMOD_SEAMS=0.")
        if spec["name"] == "cryostasis":
            # Static lifts must retain the exact, reviewed projection/canvas call sites.
            result = subprocess.run([sys.executable, str(ROOT / "tools/aspect_seams.py"),
                                     "--check", str(directory)], check=False)
            if result.returncode:
                raise ValueError("Cryostasis aspect seams are missing or invalid. Restore them with "
                                 "python tools/aspect_seams.py --apply.")
        report = json.loads((directory / "report.json").read_text(encoding="utf-8"))
        if report.get("status") != "GENERATED":
            raise ValueError(f"Static generation is incomplete: {name}")
        image = generated / "input" / spec["file"]
        if sha(image) != report.get("image_sha256") or report.get("original_sha256") != spec["sha256"]:
            raise ValueError(f"Generated input hash differs from its report: {name}")
        for relative in report["sources"]:
            source = (directory / relative).resolve()
            if source.parent != directory or source.suffix != ".c" or not source.is_file():
                raise ValueError(f"Invalid generated source: {relative}")
            sources.append(source)
    return sources


def prepare_native_overrides(lifted, x87_map, folder):
    """Rename lifted definitions so direct calls and dispatch bind the native symbol.

    generated/ is not modified. The build copy is the x87 copy when that TU has one,
    otherwise the generated TU. A changed override list changes those copies' bytes,
    so the incremental stamp recompiles only the affected TUs.
    """
    config_path = ROOT / "config/native_overrides.json"
    config = json.loads(config_path.read_text(encoding="utf-8"))
    entries = config.get("overrides", config if isinstance(config, list) else None)
    if not isinstance(entries, list):
        raise ValueError("config/native_overrides.json needs an overrides list")
    unlinked = linked_modules.unlinked()
    entries = [entry for entry in entries if entry["module"] not in unlinked]
    by_module = {}
    for entry in entries:
        symbol, module, source = entry["symbol"], entry["module"], entry["source"]
        if not re.fullmatch(r"sub_[0-9A-Fa-f]{8}", symbol):
            raise ValueError(f"native override symbol must be sub_XXXXXXXX: {symbol}")
        native = ROOT / source
        if not native.is_file():
            raise ValueError(f"native override source missing: {source}")
        by_module.setdefault(module, []).append(symbol)
    definition = re.compile(rb"(?m)^void (sub_[0-9A-Fa-f]{8})\(void\) \{")
    found = {}
    for module, symbols in by_module.items():
        need = set(symbols)
        directory = ROOT / "generated" / module
        if not directory.is_dir():
            raise ValueError(f"native override module missing: {module}")
        for source in sorted(directory.glob("functions_*.c")):
            if not need:
                break
            text = source.read_bytes()
            defined = {match.group(1).decode() for match in definition.finditer(text)}
            hit = need & defined
            for symbol in hit:
                if symbol in found:
                    raise ValueError(f"native override {symbol} defined twice")
                found[symbol] = source
            need -= hit
        if need:
            raise ValueError("native override symbols not found in " + module + ": " + ", ".join(sorted(need)))
    grouped = {}
    for symbol, source in found.items():
        grouped.setdefault(source, []).append(symbol)
    lifted_set = set(lifted)
    mapping = {}
    for source, symbols in grouped.items():
        if source not in lifted_set:
            raise ValueError(f"native override TU is not in this link: {source}")
        base = x87_map.get(source, source)
        text = base.read_bytes()
        kernels = [entry.get("kernel") for entry in entries if entry["symbol"] in symbols
                   and entry.get("kernel")]
        for kernel in kernels:
            if kernel != "load_point_scan" or "sub_00408134" not in symbols:
                raise ValueError("unknown native loop kernel: " + kernel)
            from load_point_scan_seam import insert
            text = insert(text, ROOT)
        for symbol in symbols:
            pattern = re.compile(rb"(?m)^void " + symbol.encode() + rb"\(void\) \{")
            text, count = pattern.subn(b"void " + symbol.encode() + b"__lifted(void) {", text, count=1)
            if count != 1:
                raise ValueError(f"failed to rename {symbol} in {base}")
        # functions.h already prototypes the original name. Repeat it so a TU that
        # calls the symbol before its (now renamed) definition still compiles.
        protos = "".join(f"void {symbol}(void);\n" for symbol in sorted(symbols)).encode()
        marker = b"/* native-override renames */\n"
        text = marker + protos + text
        dest = folder / source.relative_to(ROOT / "generated")
        dest.parent.mkdir(parents=True, exist_ok=True)
        if not dest.is_file() or dest.read_bytes() != text:
            dest.write_bytes(text)
        mapping[source] = (dest, symbols)
    return mapping, entries


def _protocol_unit(item):
    from protocol_transform import Protocol, apply_protocol
    module, full, base, dest = item
    text = apply_protocol(Path(base).read_bytes(), Protocol(module, full), module)
    dest = Path(dest)
    dest.parent.mkdir(parents=True, exist_ok=True)
    if not dest.is_file() or dest.read_bytes() != text:
        dest.write_bytes(text)


def prepare_call_protocol(modules, lifted, x87_map, native_map, entries, folder, jobs):
    """Masked call protocol on build copies, after the x87 and native-override passes."""
    summaries = ROOT / "build/call-protocol"
    # Bodies the host replaces, statically or through void_dispatch_add, keep the full protocol.
    hooks = set()
    for source in (ROOT / "android/host").glob("*.c"):
        if source.name not in SKIP_HOST:
            hooks |= {int(va, 16) for va in re.findall(r"void_dispatch_add\((0x[0-9A-Fa-f]+)", source.read_text(encoding="utf-8", errors="replace"))}
    items = []
    for module in modules:
        if not (summaries / (module + ".json")).is_file():
            raise ValueError(f"run tools/call_protocol.py --module {module} first")
        full = tuple(sorted({e["symbol"] for e in entries if e["module"] == module} | {f"sub_{va:08X}" for va in hooks}))
        for source in lifted:
            if source.parent.name == module and source.name.startswith("functions_"):
                base = native_map[source][0] if source in native_map else x87_map.get(source, source)
                items.append((source, (module, full, str(base), str(folder / module / source.name))))
    with ProcessPoolExecutor(max_workers=min(jobs, 4)) as pool:
        list(pool.map(_protocol_unit, [item for _, item in items]))
    return {source: Path(item[3]) for source, item in items}


GUEST_CPU = ["-DRECOMP_GUEST_CPU", "-DRECOMP_NO_C1"]
# These hardly run, and their largest unit takes hours to compile: they keep the separate globals, which core.c places inside of
# struct recomp_cpu, and with them their text and their objects in build/big_objects.
SEPARATE_STATE = ("d3dx9", "d3dx10")


def big_unit_key(clang, flags, source, depfile, compiler):
    """Object identity of a huge unit: preprocessed text + code generation flags. Writes the depfile too."""
    keep, skip = [], False
    for item in flags:
        if skip:
            skip = False
        elif item in ("-I", "-D", "-include", "-isystem"):
            skip = True
        elif not item.startswith(("-I", "-D", "-include", "-isystem")):
            keep.append(item)
    digest = hashlib.sha256((json.dumps(keep) + compiler).encode())
    for item in keep:
        if item.startswith("-fprofile-use="):  # a retrained profile may keep its path
            digest.update(sha(Path(item.partition("=")[2])).encode())
    process = subprocess.Popen([str(clang), *flags, "-MMD", "-MF", str(depfile), "-MT", "dependency_target",
                                "-E", "-P", str(source), "-o", "-"], cwd=ROOT, stdout=subprocess.PIPE)
    for block in iter(lambda: process.stdout.read(1 << 20), b""):
        digest.update(block)
    if process.wait():
        raise RuntimeError(f"preprocess failed: {source}")
    return digest.hexdigest()


def thumbnail_allocation(source):
    """Reserve enough RGB bytes for the 512x512 save image on small backbuffers."""
    # sub_00402B2B computes the allocation from *source* pixels. Its output
    # loop independently writes every destination pixel. ECX is overwritten
    # immediately after the push. Keep the larger size for full screenshots.
    site = b"ecx = eax + eax * 2; /* 0x0044656B:"
    if source.count(site) != 1:
        raise ValueError("unexpected save thumbnail allocator at 0x0044656B")
    start = source.index(site)
    if not re.search(rb"0x0044656E: push ecx.*?0x00446574: call 0x402626", source[start:start+512], re.S):
        raise ValueError("unexpected save thumbnail allocation call at 0x00446574")
    return source.replace(site, b"ecx = (eax < 512u * 512u ? 512u * 512u : eax) * 3u; /* 0x0044656B:")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 1))
    parser.add_argument("--abi", choices=ABIS, default=ARM64)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--host-only", action="store_true", help="Compile the host and renderer, skip lifted code and linking")
    parser.add_argument("--x87-locals", action=argparse.BooleanOptionalAction,
                        default=os.environ.get("CRYO_X87_LOCALS", "1") != "0",
                        help="Keep proven lifted x87 slots in C locals (default ON; CRYO_X87_LOCALS=0 disables)")
    parser.add_argument("--x87-check", action="store_true",
                        help="Validate the rewrite and enable runtime x87 net-depth diagnostics (requires locals)")
    parser.add_argument("--x87-only", action="store_true", help="Prepare/check all x87 build copies without compiling or linking")
    parser.add_argument("--compile-only", action="append", metavar="MODULE/FILE.c",
                        help="Compile only this generated or android/native source (repeatable), without linking")
    parser.add_argument("--native-overrides", action="store_true",
                        help="Compile android/native replacements and rename their lifted definitions (config/native_overrides.json)")
    parser.add_argument("--call-protocol", default="", metavar="MODULES",
                        help="Comma list of generated modules rewritten to the masked call protocol with registers in C "
                             "locals (tools/call_protocol.py summaries in build/call-protocol)")
    parser.add_argument("--protocol-check", action="store_true",
                        help="With --call-protocol: publish everything and report registers a summary wrongly calls preserved")
    parser.add_argument("--pgo-gen", action="store_true",
                        help="IR-PGO instrumentation (-fprofile-generate) of generated/cryostasis functions_*; "
                             "the host dumps /sdcard/Cryostasis/pgo/cryo-<pid>.profraw every 15 s")
    parser.add_argument("--guest-cpu", action=argparse.BooleanOptionalAction, default=True,
                        help="Guest registers as one object that no guest address can name, C1 of the x87 status word left out "
                             "(RECOMP_GUEST_CPU, RECOMP_NO_C1 in recomp_types.h), guest addresses as pointer and displacement; "
                             "--no-guest-cpu = separate globals as before")
    parser.add_argument("--state-locals", action="store_true",  # state-locals
                        help="Lifted bodies keep the guest state in C locals (tools/state_locals.py); off: the build of before, byte for byte")  # state-locals
    parser.add_argument("--pgo-use", type=Path, metavar="PROFDATA",
                        help="Optimise generated/cryostasis functions_* with this merged .profdata")
    parser.add_argument("--pgo-modules", default="cryostasis",
                        help="Comma list of generated modules that get the PGO flags (default cryostasis), also native, render10, host; "
                             "d3dx9/functions_0000.c is always excluded; modules that are not linked are dropped")
    parser.add_argument("--host-tune", action="store_true",
                        help="Compile host, render10 and native for the CPU the lifted code already needs (-mcpu=cortex-a76: "
                             "LSE atomics, its scheduling model) and, if listed in --lto-modules, as ThinLTO bitcode")
    parser.add_argument("--symbol-order", type=Path, metavar="FILE",
                        help="Link: lld symbol ordering file (hot functions first); only functions in their own "
                             "section move, which ThinLTO modules always have")
    parser.add_argument("--split-cold", action="store_true",
                        help="Link: move the cold blocks of the --lto-modules functions out of the hot code "
                             "(machine function splitter, needs --pgo-use)")
    parser.add_argument("--lto-modules", default="",
                        help="Comma list of generated modules compiled as ThinLTO bitcode (-flto=thin); "
                             "the link then runs the ThinLTO backend (gen36 experiment, default off)")
    args = parser.parse_args()
    arm32 = args.abi == ARM32
    if not args.output:
        args.output = subdir(ROOT / "build/android", args.abi) / "libcryostasis.so"
    if arm32 and (args.native_overrides or args.host_tune or args.state_locals):
        parser.error("native overrides, host tuning and state locals require arm64-v8a")
    lto_modules = {item.strip() for item in args.lto_modules.split(",") if item.strip()}
    if args.split_cold and not (args.pgo_use and lto_modules):
        parser.error("--split-cold needs --pgo-use and --lto-modules")
    if args.symbol_order and not args.symbol_order.is_file():
        parser.error(f"symbol order file not found: {args.symbol_order}")
    pgo_modules = {item.strip() for item in args.pgo_modules.split(",") if item.strip()}
    unlinked = linked_modules.unlinked()
    for name in sorted(unlinked & (pgo_modules | lto_modules)):
        pgo_modules.discard(name)
        lto_modules.discard(name)
        print(name + " is not linked; dropped from --pgo-modules/--lto-modules", flush=True)
    if args.pgo_gen and args.pgo_use:
        parser.error("--pgo-gen and --pgo-use are exclusive")
    pgo_flags = []
    if args.pgo_gen:
        pgo_flags = ["-fprofile-generate"]
    elif args.pgo_use:
        profdata = args.pgo_use.resolve()
        if not profdata.is_file():
            parser.error(f"profile not found: {profdata}")
        # The profile bytes are not part of compile_one's cache key: tag them via a define.
        pgo_flags = ["-fprofile-use=" + profdata.as_posix(), "-Wno-profile-instr-unprofiled",
                     "-Wno-profile-instr-out-of-date", "-Wno-backend-plugin",
                     "-DCRYO_PGO_PROFILE=" + sha(profdata)[:16]]
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    import state_build  # state-locals
    state_build.check(args, parser)  # state-locals
    if (args.x87_check or args.x87_only) and not args.x87_locals:
        parser.error("--x87-check/--x87-only requires --x87-locals")
    if args.host_only and (args.compile_only or args.x87_only):
        parser.error("--host-only cannot be combined with --compile-only/--x87-only")
    gen_opt = os.environ.get("CRYO_GEN_OPT", DEFAULT_GEN_OPT).upper()
    if arm32 and gen_opt != "V0":
        parser.error("only V0 is supported on armeabi-v7a")
    if gen_opt not in GEN_OPT_FLAGS:
        parser.error("CRYO_GEN_OPT must be V0, V1, V2 or V3")
    # ANDROID_NDK_HOME on this machine is NDK 16, whose clang has no modern sysroot.
    preferred = SDK / "ndk/27.2.12479018"
    ndk = preferred if (preferred / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe").is_file() else Path(
        os.environ.get("ANDROID_NDK_HOME", preferred))
    clang = ndk / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    if not clang.is_file():
        parser.error(f"NDK compiler not found: {clang}")
    if LAUNCHER is None:
        parser.error("the shared launcher (native/replacements/crash_marker.h) was not found; set PORT_LAUNCHER")
    with_vulkan = os.environ.get("CRYO_VULKAN", "0") == "1"
    print("renderer build: " + ("Vulkan enabled" if with_vulkan else "GLES only"), flush=True)
    shaders = ensure_present_shaders()
    lifted = [] if args.host_only else generated_sources()
    out = args.output.resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    build_name = os.environ.get("CRYO_BUILD_NAME", "dev").replace('\\', '\\\\').replace('"', '\\"')
    # CRYO_BUILD_COMMIT names another commit than HEAD, e.g. main for a release built on a private branch; files that commit
    # does not have are not counted as changes.
    named = os.environ.get("CRYO_BUILD_COMMIT")
    commit = subprocess.check_output(["git", "rev-parse", "--short", (named or "HEAD") + "^{commit}"], cwd=ROOT, text=True).strip()
    changes = ["diff", "--name-only", "--diff-filter=MDT", commit, "--", "android", "config", "tools", "third_party"] if named else \
        ["status", "--porcelain", "--untracked-files=no"]
    dirty = subprocess.run(["git", *changes], cwd=ROOT, text=True, capture_output=True, check=True).stdout.strip()
    build_commit = commit + ("-dirty" if dirty else "")
    build_header = out.parent / "cryo_playlog_build.h"
    build_text = ("#ifndef CRYO_PLAYLOG_BUILD_H\n#define CRYO_PLAYLOG_BUILD_H\n"
                  f'#define CRYO_BUILD_NAME "{build_name}"\n'
                  f'#define CRYO_BUILD_COMMIT "{build_commit}"\n#endif\n')
    if not build_header.is_file() or build_header.read_text(encoding="utf-8") != build_text:
        build_header.write_text(build_text, encoding="utf-8")
    dispatch = linked_modules.write_tables(out.parent)
    x87_map, x87_receipt = {}, None
    if lifted:
        import call_facts
        import x87_locals
        x87_map, x87_receipt = x87_locals.rewrite_sources(
            lifted, out.parent / "x87src", check=args.x87_check, localize=args.x87_locals,
            # the protocol pass reads the statements of the lifted text
            folded=lambda module: args.guest_cpu and module not in {*SEPARATE_STATE, *(m.strip() for m in args.call_protocol.split(","))})
        print(f"x87 locals: {len(x87_map)} sources; {x87_receipt['bodies']}", flush=True)
        pairs = out.parent / "cryo_jump_pairs.h"                # for void_dispatch_init, core.c
        pair_text = "".join(f"{{0x{a:08X}, 0x{b:08X}}},\n" for facts in call_facts.load().values() for a, b in sorted(facts["jumps"].items()))
        if args.guest_cpu and pair_text:
            if not pairs.is_file() or pairs.read_text(encoding="utf-8") != pair_text:
                pairs.write_text(pair_text, encoding="utf-8")
        else:
            pairs.unlink(missing_ok=True)
    state_sources = set()  # state-locals
    if args.state_locals and lifted:  # state-locals
        state_sources = state_build.rewrite(lifted, x87_map, out.parent / "state", args.jobs, SEPARATE_STATE)  # state-locals
    if args.x87_only:
        return
    native_map, native_entries = {}, []
    if args.native_overrides and lifted:
        native_map, native_entries = prepare_native_overrides(lifted, x87_map, out.parent / "native_tu")
        print(f"native overrides: {sum(len(item[1]) for item in native_map.values())} symbols "
              f"in {len(native_map)} TUs", flush=True)
    protocol_map = {}
    if args.call_protocol and lifted:
        protocol_map = prepare_call_protocol([m.strip() for m in args.call_protocol.split(",") if m.strip()],
                                             lifted, x87_map, native_map, native_entries, out.parent / "protocol_tu", args.jobs)
        print(f"call protocol: {len(protocol_map)} TUs", flush=True)
    compiler = subprocess.check_output([str(clang), "--version"], text=True)
    generated = ROOT / "generated"
    common = [target(args.abi), "-O2", "-fno-strict-aliasing", "-fwrapv",
              *(["-mfpu=neon", "-mthumb", "-D_FILE_OFFSET_BITS=64"] if arm32 else []),
              "-fvisibility=hidden", "-fPIC", "-ffp-contract=off", "-fno-math-errno", "-g0",
              "-DRECOMP_X87_WINDOW", "-DRECOMP_CALL_DIAG", "-DUT3_ANDROID_APP",
              *(GUEST_CPU if args.guest_cpu else []),
              "-Iandroid/runtime", "-Iandroid/host", "-I" + str(generated)]
    generated_flags = common + ["-w", "-DRECOMP_GENERATED_CODE", "-DRECOMP_GUEST_STATE_SEPARATE",
                                "-mllvm", "-basic-aa-separate-storage", "-include",
                                (ROOT / "android/runtime/guest_state_prefix.h").as_posix()]
    host_flags = common + ["-std=gnu11", "-Wall", "-Wno-unused-function", "-Wno-unused-variable",
                           "-I" + str(shaders.parent), "-I" + str(out.parent), "-I" + str(LAUNCHER / "native")]
    if not with_vulkan:
        host_flags.append("-DCRYO_GLES_ONLY=1")
    if args.pgo_gen:
        host_flags.append("-DCRYO_PGO_GEN")
    tune = lambda module: ([*GEN_OPT_FLAGS["V3"][1:], *(["-flto=thin"] if module in lto_modules else [])] if args.host_tune else [])
    tasks = []
    thumb_units = [s for s in lifted if s.parent.name == "cryostasis" and s.name.startswith("functions_")
                   and b"0x0044656B:" in s.read_bytes()]
    if lifted and not args.compile_only and len(thumb_units) != 1:
        parser.error("could not uniquely identify the save thumbnail allocator")
    for source in lifted:
        flags = common + ["-w", "-DRECOMP_GENERATED_CODE"] if source.name == "dispatch.c" else list(generated_flags)
        if source.name == "dispatch.c" or source.name.startswith("functions_"):
            flags = [item for item in flags if item != "-O2"]
            # Insert at the original position so V0 keeps its existing cache.
            profile_flags = GEN_OPT_FLAGS[gen_opt]
            if gen_opt == "V2" and not (
                source.parent.name == "cryostasis" and source.name in GEN_O3_HOT_CHUNKS
            ):
                profile_flags = GEN_OPT_FLAGS["V1"]
            flags[1:1] = profile_flags
        if source.parent.name in SEPARATE_STATE:
            flags = [item for item in flags if item not in GUEST_CPU]
        if source in state_sources:  # state-locals
            flags = state_build.flags(flags)  # state-locals
        # d3dx9/functions_0000.c is 53 MB and -O2 never emitted an object.
        # Keep this unit at -O1 in every generated-code compiler profile.
        if source.name == "functions_0000.c" and source.parent.name == "d3dx9":
            flags = ["-O1" if item in ("-O2", "-O3") else item for item in flags]
        if (pgo_flags and source.parent.name in pgo_modules and source.name.startswith("functions_")
                and not (source.parent.name == "d3dx9" and source.name == "functions_0000.c")):
            flags = flags + pgo_flags
        if (lto_modules and source.parent.name in lto_modules and source.name.startswith("functions_")
                and not (source.parent.name == "d3dx9" and source.name == "functions_0000.c")):
            flags = flags + ["-flto=thin"]
        tasks.append((source, flags))
    if args.compile_only:
        wanted = set(args.compile_only)
        # Native helpers need the same targeted ARM64 validation as lifted TUs.
        # Only direct .c children of the native source directory are accepted.
        tasks += [(source, list(generated_flags))
                  for source in sorted((ROOT / "android/native").glob("*.c"))
                  if source.relative_to(ROOT).as_posix() in wanted]
        def unit_name(source):
            base = generated if source.is_relative_to(generated) else ROOT
            return source.relative_to(base).as_posix()
        available = {unit_name(source) for source, _ in tasks}
        if wanted - available:
            parser.error("unknown compile-only sources: " + ", ".join(sorted(wanted - available)))
        tasks = [(source, flags) for source, flags in tasks if unit_name(source) in wanted]
    for source in ([] if args.compile_only else sorted((ROOT / "android/host").glob("*.c"))):
        if source.name in SKIP_HOST:
            continue
        flags = list(host_flags)
        if source.name == "android_main.c" and thumb_units:
            flags.append("-DCRYO_THUMBNAIL_ALLOC_FIXED")
        if source.name == "cryo_cook_guest.c":
            # Invalidate derived cooked data whenever its lifted image, math model,
            # stream implementation, host helpers or compiler options change.
            fingerprint = hashlib.sha256()
            identity_sources = sorted((ROOT / "generated/nxcooking").glob("*.c"))
            identity_sources += [ROOT / "generated/input/NxCooking.dll",
                                 ROOT / "generated/input/PhysXCore.dll",
                                 ROOT / "generated/input/cryostasis.exe",
                                 ROOT / "generated/cryostasis/functions_0000.c",
                                 ROOT / "generated/cryostasis/functions_0059.c",
                                 ROOT / "generated/physxcore/functions_0033.c",
                                 ROOT / "generated/physxcore/functions_0035.c", Path(__file__).resolve()]
            for directory in ("android/runtime", "android/host"):
                identity_sources += sorted(p for p in (ROOT / directory).iterdir()
                                           if p.suffix in (".h", ".c", ".inc"))
            identity_sources = [state_build.BuildScript(p, args.state_locals) if p == Path(__file__).resolve() else p for p in identity_sources]  # state-locals
            for identity_source in identity_sources:
                fingerprint.update(identity_source.relative_to(ROOT).as_posix().encode())
                fingerprint.update(identity_source.read_bytes())
            fingerprint.update((compiler + repr(common) + repr(pgo_flags) + repr(sorted(lto_modules))
                                + repr(args.x87_locals) + repr(sorted(pgo_modules)) + gen_opt).encode())
            fingerprint.update((ROOT / "tools/x87_locals.py").read_bytes())
            flags.append('-DCRYO_COOK_BUILD_ID="' + fingerprint.hexdigest() + '"')
        tasks.append((source, flags + (pgo_flags if "host" in pgo_modules else []) + tune("host")))
    render_flags = host_flags + ["-Iandroid/render10"] + (pgo_flags if "render10" in pgo_modules else []) + tune("render10")
    for source in ([] if args.compile_only else sorted((ROOT / "android/render10").glob("*.c"))):
        if not with_vulkan and source.name in {"r10_vulkan.c", "r10_vk_loader.c"}:
            continue
        tasks.append((source, list(render_flags)))
    if args.native_overrides and not args.host_only and not args.compile_only:
        allowed = {entry["symbol"] for entry in native_entries}
        definition = re.compile(r"(?m)^void (sub_[0-9A-Fa-f]{8})\(void\)(?!\s*;)")
        for source in sorted((ROOT / "android/native").glob("*.c")):
            defined = set(definition.findall(source.read_text(encoding="utf-8", errors="replace")))
            extra = defined - allowed
            if extra and defined & allowed:
                raise ValueError(f"{source.name} defines listed and unlisted symbols: {sorted(extra)}")
            if extra:
                # Another replacement may be mid-edit. Linking it without renaming its
                # lifted body duplicates the symbol.
                print("native skip " + source.name + ": not in native_overrides.json or its module is not linked: " + ", ".join(sorted(extra)), flush=True)
                continue
            tasks.append((source, list(generated_flags) + (pgo_flags if "native" in pgo_modules else []) + tune("native")))

    # Shared headers (especially recomp_types.h) are hashed once per invocation.
    # Hold the lock through reading so parallel workers cannot hash one header twice.
    dependency_hashes = {}
    dependency_lock = Lock()
    loadw_callsites = os.environ.get("CRYO_LOADW_CALLSITES") == "1"
    if loadw_callsites:
        import loadw_sites
        print("loadW callsite annotations ON (build copies; guest stack unchanged)", flush=True)

    def dependency_fingerprint(depfile):
        data = depfile.read_text(encoding="utf-8")
        data = re.sub(r"\\\r?\n", "", data)
        # -MT supplies a fixed target, avoiding Windows drive-letter ambiguity.
        prefix = "dependency_target:"
        if not data.startswith(prefix):
            raise ValueError(f"invalid dependency file: {depfile}")
        tokens = re.findall(r"(?:\\[^\r\n]|[^\s\\])+", data[len(prefix):])
        if not tokens:
            raise ValueError(f"empty dependency file: {depfile}")
        dependencies = {}
        for token in tokens:
            # Make escapes whitespace, #, colon and backslash; dollars are doubled.
            name = re.sub(r"\\([\s#:\\])", r"\1", token).replace("$$", "$")
            path = Path(name)
            if not path.is_absolute():
                path = ROOT / path
            key = str(path.resolve())
            with dependency_lock:
                if key not in dependency_hashes:
                    dependency_hashes[key] = sha(path)
                dependencies[key] = dependency_hashes[key]
        return dependencies

    def compile_one(task):
        source, flags = task
        relative = source.relative_to(ROOT)
        obj = out.parent / "obj" / relative.with_suffix(".o")
        obj.parent.mkdir(parents=True, exist_ok=True)
        stamp = obj.with_suffix(".json")
        depfile = obj.with_suffix(".d")
        compile_source = dispatch if source == generated / "dispatch.c" else x87_map.get(source, source)
        if source in x87_map:
            flags = flags + ["-I" + str(source.parent)]
            if args.x87_check:
                flags = flags + ["-DRECOMP_PROTOCOL_CHECK"]
        if source in native_map:
            compile_source = native_map[source][0]
        if source in protocol_map:
            compile_source = protocol_map[source]
            flags = flags + ["-DRECOMP_LOCAL_REGS", "-I" + str(source.parent)]
            if args.protocol_check:
                flags = flags + ["-DRECOMP_PROTOCOL_CHECK"]
        if loadw_callsites and source.is_relative_to(generated) and source.name.startswith("functions_"):
            compile_source = loadw_sites.build_copy(ROOT, source, compile_source,
                out.parent / "loadwsrc" / source.parent.name / source.name)
            flags = flags + ["-I" + str(source.parent)]
        if source in thumb_units:
            patched = thumbnail_allocation(compile_source.read_bytes())
            compile_source = out.parent / "thumbnail" / source.relative_to(generated)
            compile_source.parent.mkdir(parents=True, exist_ok=True)
            if not compile_source.is_file() or compile_source.read_bytes() != patched:
                compile_source.write_bytes(patched)
            flags = flags + ["-I" + str(source.parent)]
        if arm32 and source.is_relative_to(generated) and source.name.startswith("functions_"):
            # x87 loads/stores bypass MEMF and MEMD. Packed level records
            # include floats at byte offsets such as +2. Tell Clang so it
            # never emits a misaligned VFP access (SIGBUS in sub_00409CF5).
            original = compile_source.read_bytes()
            aligned = original.replace(b"(float*)ADDR", b"(guest_f32*)ADDR").replace(
                b"(double*)ADDR", b"(guest_f64*)ADDR")
            if aligned != original:
                compile_source = out.parent / "armv7src" / source.relative_to(generated)
                compile_source.parent.mkdir(parents=True, exist_ok=True)
                if not compile_source.is_file() or compile_source.read_bytes() != aligned:
                    compile_source.write_bytes(aligned)
                if source not in x87_map:
                    flags = flags + ["-I" + str(source.parent)]
        content = compile_source.read_bytes() + json.dumps(flags).encode()
        # A depfile cannot name a header that __has_include did not find: its appearance must recompile the unit.
        for name in re.findall(rb'__has_include\("([^"]+)"\)', content):
            content += name + str((out.parent / name.decode()).is_file()).encode()
        # Every runtime header, including instruction_math.h, invalidates objects
        # even when a stale depfile has not yet recorded the new include.
        runtime_headers = sorted((ROOT / "android/runtime").glob("*.h"))
        runtime_fingerprint = hashlib.sha256()
        for header in runtime_headers:
            runtime_fingerprint.update(header.name.encode())
            runtime_fingerprint.update(sha(header).encode())
        digest = hashlib.sha256(content + compiler.encode() + runtime_fingerprint.digest()).hexdigest()
        # Generated units take minutes to hours: a header edit that does not change their preprocessed text reuses the object.
        pooled = (source.is_relative_to(generated) and source.name.startswith("functions_")
                  and compile_source.stat().st_size > 200_000)

        def store(target, built):
            if not target.is_file():
                target.parent.mkdir(parents=True, exist_ok=True)
                partial = target.with_suffix(f".{os.getpid()}.tmp")
                shutil.copyfile(built, partial)
                os.replace(partial, target)

        if stamp.is_file() and obj.is_file() and depfile.is_file():
            try:
                cached = json.loads(stamp.read_text(encoding="utf-8"))
                dependencies = dependency_fingerprint(depfile)
                if (cached.get("input") == digest
                        and cached.get("dependencies") == dependencies
                        and cached.get("object") == sha(obj)):
                    if pooled and not cached.get("pooled"):
                        # Give an object that is already valid to the pool, once.
                        shared = ROOT / "build/big_objects" / (big_unit_key(clang, flags, compile_source, depfile, compiler) + ".o")
                        store(shared, obj)
                        stamp.write_text(json.dumps({**cached, "pooled": True}), encoding="utf-8")
                    return obj, True
            except (OSError, ValueError):
                # Missing dependencies or corrupt/old metadata require compilation.
                pass
        shared = None
        if pooled:
            shared = ROOT / "build/big_objects" / (big_unit_key(clang, flags, compile_source, depfile, compiler) + ".o")
            if shared.is_file():
                shutil.copyfile(shared, obj)
                stamp.write_text(json.dumps({"input": digest, "object": sha(obj),
                                            "dependencies": dependency_fingerprint(depfile)}), encoding="utf-8")
                return obj, True
        result = subprocess.run([str(clang), *flags, "-MMD", "-MF", str(depfile),
                                 "-MT", "dependency_target", "-c", str(compile_source), "-o", str(obj)],
                                cwd=ROOT, text=True, capture_output=True)
        if result.returncode:
            raise RuntimeError(f"compile failed: {relative}\n{(result.stdout + result.stderr)[-12000:]}")
        if result.stderr.strip():
            print(result.stderr.rstrip()[-12000:], flush=True)
        stamp.write_text(json.dumps({"input": digest, "object": sha(obj),
                                    "dependencies": dependency_fingerprint(depfile)}), encoding="utf-8")
        if shared:
            store(shared, obj)
        return obj, False

    # Start expensive translation units first so a cold validation build does
    # not leave the largest generated file as a long-running final straggler.
    # This changes only scheduling; every task is still compiled or validated
    # against its object cache, and the complete library is linked as before.
    if args.x87_check:
        tasks.sort(key=lambda task: x87_map.get(task[0], task[0]).stat().st_size, reverse=True)
    objects, cached = [], 0
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = [pool.submit(compile_one, task) for task in tasks]
        for index, future in enumerate(as_completed(futures), 1):
            try:
                obj, reused = future.result()
            except BaseException:
                for pending in futures:
                    pending.cancel()
                raise
            objects.append(obj)
            cached += reused
            if index % 25 == 0 or index == len(tasks):
                print(f"compiled {index}/{len(tasks)} ({cached} cached)", flush=True)
    if args.host_only or args.compile_only:
        print(f"selected objects ready ({cached}/{len(tasks)} cached); no link", flush=True)
        return
    layout = []
    if args.symbol_order:
        layout += ["-Wl,--symbol-ordering-file=" + args.symbol_order.resolve().as_posix(),
                   "-Wl,--no-warn-symbol-ordering"]
    if args.split_cold:
        layout += ["-Wl,-mllvm,-enable-split-machine-functions"]
    response = out.parent / "link.rsp"
    response.write_text("\n".join('"' + path.as_posix() + '"' for path in sorted(objects)), encoding="utf-8")
    subprocess.run([str(clang), target(args.abi), "-shared", "-Wl,-z,defs",
                    "-Wl,-z,max-page-size=16384", "-Wl,--build-id=sha1",
                    *(["-fprofile-generate"] if args.pgo_gen else []),
                    *(["-flto=thin", "-O2", *GEN_OPT_FLAGS[gen_opt][1:], "-Wl,--thinlto-jobs=" + str(max(args.jobs, 8)),
                       "-Wl,--thinlto-cache-dir=" + (out.parent / ("thinlto-cache-split" if args.split_cold else "thinlto-cache")).as_posix()]
                      if lto_modules else []),
                    *layout,
                    "@" + str(response), "-o", str(out),
                    "-lm", "-ldl", "-llog", "-landroid", "-lEGL", "-lGLESv3", "-laaudio", "-lz"],
                   cwd=ROOT, check=True)
    print(f"linked {out} ({out.stat().st_size} bytes, {cached}/{len(tasks)} cached)", flush=True)


if __name__ == "__main__":
    main()
