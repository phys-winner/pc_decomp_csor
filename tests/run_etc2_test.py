"""Build/run independent ETC2 tests at -O2 without a device or renderer build.

Windows: WSL gcc (preferred Ubuntu-22.04, then installed Ubuntu).
Also checks NDK r27c and cross-checks against offline texture2ddecoder if present.
All generated binaries/artifacts live in a scratch directory, never build/glq.
"""
import argparse
import importlib.util
import os
from pathlib import Path
import shutil
import struct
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
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--wsl-distro")
    parser.add_argument("--asan", action="store_true")
    parser.add_argument("--dds-root", type=Path, default=Path("C:/Games/Cryostasis/Data/Textures"))
    parser.add_argument("--scratch", type=Path, default=Path(tempfile.gettempdir()) / "cryo-etc2-t5")
    args = parser.parse_args()
    scratch = args.scratch.resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    prefix = []
    if os.name == "nt":
        listing = subprocess.check_output(["wsl", "-l", "-q"]).decode("utf-16-le").replace("\x00", "")
        installed = [line.strip() for line in listing.splitlines() if line.strip()]
        distro = args.wsl_distro or next((d for d in ("Ubuntu-22.04", "Ubuntu-22.04", "Ubuntu") if d in installed), None)
        if not distro:
            raise RuntimeError("No suitable WSL gcc distro: " + repr(installed))
        print("WSL distro:", distro, flush=True)
        prefix = ["wsl", "-d", distro, "--cd", "/tmp", "--"]
    # Compile the actual existing BC decoder without its unrelated Vulkan/GLES
    # format mappings. Exact unmodified source fragment, plus standard headers.
    source = (ROOT / "android/render10/r10_format.c").read_text(encoding="utf-8")
    start = source.index("static void bc_colors(")
    end = source.index("#undef BC_PIXELS", start) + len("#undef BC_PIXELS")
    bc = scratch / "bc_decode.c"
    bc.write_text("#include <stdint.h>\n#include <string.h>\n" + source[start:end] + "\n", encoding="utf-8")
    exe = scratch / "test_etc2"
    inputs = [ROOT / "tests/etc2/test_etc2.c", ROOT / "tests/etc2/reference_decode.c", ROOT / "android/render10/r10_etc2.c", bc]
    command = ["gcc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-I" + linux_path(ROOT / "android/render10"), "-I" + linux_path(ROOT / "tests/etc2")]
    if args.asan:
        command += ["-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]
    command += [linux_path(p) for p in inputs] + ["-lm", "-o", linux_path(exe)]
    subprocess.run(prefix + command, check=True)
    textures = []
    if args.dds_root.is_dir():
        files = sorted(p for p in args.dds_root.rglob("*.dds") if 128 < p.stat().st_size <= 2_800_000)
        # Distributed deterministic sample across the game's texture tree.
        if files:
            for i in range(12):
                path = files[i * (len(files) - 1) // 11]
                if path not in textures:
                    with path.open("rb") as f:
                        header = f.read(128)
                    if header[:4] == b"DDS " and header[84:88] in (b"DXT1", b"DXT3", b"DXT5"):
                        textures.append(path)
    print("Real DDS inputs:", len(textures), flush=True)
    vectors = scratch / "crosscheck.bin"
    subprocess.run(prefix + [linux_path(exe), linux_path(vectors)] + [linux_path(p) for p in textures], check=True)
    if importlib.util.find_spec("texture2ddecoder"):
        import texture2ddecoder as decoder
        funcs = [decoder.decode_etc2, decoder.decode_etc2a1, decoder.decode_etc2a8]
        checked = 0
        with vectors.open("rb") as f:
            while header := f.read(16):
                w, h, fmt, size = struct.unpack("<4I", header)
                blocks = f.read(size)
                reference = f.read(w * h * 4)
                bgra = funcs[fmt](blocks, w, h)
                # This known decoder returns BGRA, independent test returns RGBA.
                converted = bytearray(bgra)
                converted[0::4] = bgra[2::4]
                converted[2::4] = bgra[0::4]
                if fmt == 1:
                    # The installed decoder retains base RGB under alpha=0.
                    # Spec 22.9 requires RGB=0 there; compare alpha exactly and
                    # normalize this known decoder discrepancy only, keeping
                    # every opaque RGB byte and every EAC alpha byte checked.
                    for pixel in range(w * h):
                        if converted[pixel * 4 + 3] == 0:
                            converted[pixel * 4:pixel * 4 + 3] = b"\x00\x00\x00"
                if converted != reference:
                    first = next(i for i, (a, b) in enumerate(zip(converted, reference)) if a != b)
                    raise AssertionError(f"Known decoder mismatch vector={checked} fmt={fmt} byte={first}: {converted[first]} != {reference[first]}")
                checked += 1
        print(f"Offline texture2ddecoder cross-check: {checked} levels match (transparent A1 RGB normalized per spec)", flush=True)
    else:
        print("SKIP offline known decoder: texture2ddecoder unavailable", flush=True)
    sdk = Path(os.environ.get("ANDROID_SDK_ROOT", Path.home() / "AppData/Local/Android/Sdk"))
    ndk = sdk / "ndk/27.2.12479018"
    clang = ndk / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
    if clang.is_file():
        subprocess.run([str(clang), "--target=aarch64-linux-android29", "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-c", str(ROOT / "android/render10/r10_etc2.c"), "-o", str(scratch / "r10_etc2.o")], check=True)
        print("NDK r27c aarch64-linux-android29 -O2 -Wall -Wextra -Werror: PASS", flush=True)
    elif os.name == "nt":
        raise RuntimeError("Required pinned NDK r27c not found: " + str(clang))
    else:
        print("SKIP Android compile: pinned Windows NDK unavailable", flush=True)
    print("PASS", flush=True)


if __name__ == "__main__":
    main()
