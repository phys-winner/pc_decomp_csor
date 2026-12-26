#!/usr/bin/env python3
"""Build the Android texture CLI and exercise source-pack scan states on a host or via adb."""
import argparse
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/texconv"
OBJ = OUT / "obj"
SDK = Path(os.environ.get("ANDROID_SDK_ROOT", Path.home() / "AppData/Local/Android/Sdk"))
NDK = SDK / "ndk/27.2.12479018"
if not (NDK / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe").is_file():
    NDK = Path(os.environ.get("ANDROID_NDK_HOME", NDK))
PREBUILT = "windows-x86_64" if os.name == "nt" else "linux-x86_64"
CXX = NDK / f"toolchains/llvm/prebuilt/{PREBUILT}/bin/" / ("clang++.exe" if os.name == "nt" else "clang++")
REF = Path(os.environ.get("BIOSHOCK_REFERENCE") or ROOT / "reference/bioshock")
ASTC = REF / "reference/astcenc/Source"
ETCPAK = REF / "reference/etcpak"
FLAGS = ["--target=aarch64-linux-android29", "-O2", "-fPIC", "-fvisibility=hidden", "-ffunction-sections", "-fdata-sections",
         "-std=c++17", "-DASTCENC_NEON=1", "-DASTCENC_SVE=0", "-DASTCENC_SSE=0", "-DASTCENC_AVX=0",
         "-DASTCENC_POPCNT=0", "-DASTCENC_F16C=0", "-I" + str(ASTC), "-I" + str(ETCPAK),
         "-I" + str(ROOT / "android/texconv")]


def build_cli():
    if not CXX.is_file() or not (OBJ / "texconv_codec.o").is_file():
        raise SystemExit("Run python tools/build_texconv.py first; pinned NDK toolchain/objects are required")
    cli_obj = OBJ / "cryo_textures_cli.o"
    subprocess.run([str(CXX), *FLAGS, "-DTEXCONV_CLI", "-c", str(ROOT / "android/texconv/cryo_textures.cpp"),
                    "-o", str(cli_obj)], check=True)
    objects = [p for p in sorted(OBJ.glob("*.o")) if p.name not in ("texconv_cryo_textures.o", cli_obj.name)] + [cli_obj]
    binary = OUT / "cryo_texconv_cli"
    subprocess.run([str(CXX), "--target=aarch64-linux-android29", "-fuse-ld=lld", "-static-libstdc++",
                    "-Wl,--gc-sections", "-Wl,-z,max-page-size=16384", *map(str, objects), "-o", str(binary)], check=True)
    print(f"Built Android arm64 CLI: {binary}")
    return binary


def dds(fourcc, seed):
    code = {"DXT1": b"DXT1", "DXT3": b"DXT3", "DXT5": b"DXT5"}[fourcc]
    size = 8 if fourcc == "DXT1" else 16
    header = bytearray(128)
    header[:4] = b"DDS "
    struct.pack_into("<7I", header, 4, 124, 0x81007, 4, 4, size, 0, 1)
    struct.pack_into("<I", header, 76, 32)
    struct.pack_into("<I", header, 80, 4)
    header[84:88] = code
    struct.pack_into("<5I", header, 108, 0x1000, 0, 0, 0, 0)
    return bytes(header) + bytes((seed + i * 29) & 255 for i in range(size))


def assert_scan(output, family, mask=None):
    values = dict((key, int(value)) for key, value in re.findall(r"(textures|bytes|family|entries|pack_bytes|mask)=([0-9]+)", output))
    assert values.get("family") == family, output
    if mask is not None:
        assert values.get("mask") == mask, output
    return values


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--adb", metavar="SERIAL", help="run the built arm64 CLI on the named device; no device is selected by default")
    parser.add_argument("--cli", type=Path, help="use an already-built host-compatible CLI (for PC runs)")
    args = parser.parse_args()
    if not args.cli and os.name == "nt":
        zig = shutil.which("zig")
        if zig:
            probe = subprocess.run([zig, "c++", "-target", "x86_64-windows-gnu", "-std=c++17", "-DTEXCONV_CLI",
                                    "-fsyntax-only", "-I" + str(ROOT / "android/texconv"),
                                    str(ROOT / "android/texconv/cryo_textures.cpp")], text=True, capture_output=True)
            if probe.returncode:
                reason = next((line.strip() for line in probe.stderr.splitlines() if "fatal error:" in line), "POSIX API check failed")
                print("Windows host CLI unavailable (" + reason + "); falling back to arm64 Android CLI.")
    binary = args.cli or build_cli()
    if not args.cli and not args.adb:
        print("Runtime cases are ready for the orchestrator's phone via --adb SERIAL; this worker does not use a device.")
        return 0
    adb = shutil.which("adb") if args.adb else None
    if args.adb and not adb:
        raise SystemExit("adb is not on PATH")
    remote = f"/data/local/tmp/cryo-texconv-scan-{os.getpid()}"
    with tempfile.TemporaryDirectory(prefix="cryo-texconv-scan-") as temporary:
        base = Path(temporary)
        game, cache = base / "game", base / "cache"
        data, cache_data = game / "Data", cache / "Data"
        data.mkdir(parents=True); cache_data.mkdir(parents=True)
        (data / "a_dxt1.dds").write_bytes(dds("DXT1", 1))
        (data / "b_dxt3.dds").write_bytes(dds("DXT3", 2))
        (data / "c_dxt5.dds").write_bytes(dds("DXT5", 3))
        cli_remote = remote + "/cryo_texconv_cli"
        pushed = []
        def run(*arguments):
            if not args.adb:
                return subprocess.run([str(binary), *map(str, arguments)], text=True, capture_output=True, check=True).stdout
            # adb push leaves out empty folders, so both Data folders are made here.
            if not pushed:
                subprocess.run([adb, "-s", args.adb, "shell", "mkdir", "-p", remote], check=True)
                subprocess.run([adb, "-s", args.adb, "push", str(binary), cli_remote], check=True, stdout=subprocess.DEVNULL)
                pushed.append(cli_remote)
            subprocess.run([adb, "-s", args.adb, "shell", f"chmod 700 {cli_remote} && rm -rf {remote}/game {remote}/cache && "
                            f"mkdir -p {remote}/game/Data {remote}/cache/Data"], check=True)
            for folder, name in ((data, "game"), (cache_data, "cache")):
                if any(folder.iterdir()):
                    subprocess.run([adb, "-s", args.adb, "push", "-a", str(folder) + "/.", f"{remote}/{name}/Data/"], check=True, stdout=subprocess.DEVNULL)
            command = [adb, "-s", args.adb, "shell", cli_remote, *[str(x).replace(str(game), remote + "/game").replace(str(cache), remote + "/cache") for x in arguments]]
            result = subprocess.run(command, text=True, capture_output=True, check=True)
            for item in cache_data.iterdir():
                if item.is_dir(): shutil.rmtree(item)
                else: item.unlink()
            subprocess.run([adb, "-s", args.adb, "pull", "-a", remote + "/cache/Data/.", str(cache_data)], check=True, stdout=subprocess.DEVNULL)
            return result.stdout + result.stderr
        def scan(expected, mask=None):
            return assert_scan(run("scan", game, cache), expected, mask)
        def convert(mask=7):
            run("convert", game, cache, 1, mask)
        scan(0)
        convert(6)
        scan(1, 6)
        pack = cache_data / "port-textures.tvt"
        record = cache_data / "port-textures.src"
        saved = pack.read_bytes()
        pack.write_bytes(saved[:24])
        scan(0)  # truncated header/index => incomplete, converted remains zero
        pack.unlink()
        record.unlink(missing_ok=True)
        convert(7)
        scan(1, 7)
        (data / "d_new.dds").write_bytes(dds("DXT3", 44))
        scan(0)  # source list hash changed
        (data / "d_new.dds").unlink()
        convert(7)
        scan(1, 7)
        changed = data / "b_dxt3.dds"
        raw = bytearray(changed.read_bytes()); raw[-1] ^= 0x40; changed.write_bytes(raw)
        os.utime(changed, (time.time() + 5, time.time() + 5))
        scan(0)  # unchanged path/size/fourcc, but key lookup detects newer changed data
        convert(7)
        scan(1, 7)
        os.utime(changed, (time.time() + 8, time.time() + 8))
        scan(1, 7)  # touched only: sampled key still exists, record mtime advances
        record.unlink()
        scan(1, 7)  # legacy pack without a record is sampled and upgraded
        # Recreate a selective pack from scratch, then extend DXT1 without losing DXT3/5 coverage.
        pack.unlink(); record.unlink()
        convert(6)
        scan(1, 6)
        convert(1)
        scan(1, 7)
        run("undo", game, cache)
        assert not pack.exists() and not record.exists(), "undo left the pack source record"
        scan(0)
        if args.adb: subprocess.run([adb, "-s", args.adb, "shell", "rm", "-rf", remote], check=True)
    print("PASS: no pack, complete, truncated, added, changed, touched, legacy, selective extension, undo")


if __name__ == "__main__":
    main()
