"""Build Cryostasis' player-started ETC2/ASTC texture converter for Android."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
from android_abi import ABIS, ARM32, ARM64, subdir, target

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get("ANDROID_SDK_ROOT", Path.home() / "AppData/Local/Android/Sdk"))
NDK = SDK / "ndk/27.2.12479018"
if not (NDK / "toolchains/llvm/prebuilt/windows-x86_64/bin/clang++.exe").is_file():
    NDK = Path(os.environ.get("ANDROID_NDK_HOME", NDK))
PREBUILT = "windows-x86_64" if os.name == "nt" else "linux-x86_64"
CXX = NDK / f"toolchains/llvm/prebuilt/{PREBUILT}/bin/" / ("clang++.exe" if os.name == "nt" else "clang++")
REF = Path(os.environ.get("BIOSHOCK_REFERENCE") or ROOT / "reference/bioshock")
ASTC = REF / "reference/astcenc/Source"
ETCPAK = REF / "reference/etcpak"
OUT = ROOT / "build/texconv"
FLAGS = ["-O2", "-fPIC", "-fvisibility=hidden", "-ffunction-sections", "-fdata-sections",
         "-std=c++17", "-DASTCENC_SVE=0", "-DASTCENC_SSE=0", "-DASTCENC_AVX=0",
         "-DASTCENC_POPCNT=0", "-DASTCENC_F16C=0", "-I" + str(ASTC), "-I" + str(ETCPAK),
         "-I" + str(ROOT / "android/texconv")]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--abi", choices=ABIS, default=ARM64)
    abi = parser.parse_args().abi
    out = subdir(OUT, abi)
    # astcenc's NEON path requires AArch64 vector intrinsics.
    flags = [target(abi), *FLAGS, "-DASTCENC_NEON=" + ("0" if abi == ARM32 else "1")]
    if abi == ARM32:
        flags.extend(["-mthumb", "-mfpu=neon", "-D_FILE_OFFSET_BITS=64"])
    if not CXX.is_file():
        raise SystemExit(f"NDK Clang++ not found: {CXX}")
    for path in (ASTC / "astcenc.h", ETCPAK / "Decode.hpp", ETCPAK / "ProcessRGB.hpp"):
        if not path.is_file():
            raise SystemExit(f"Texture codec dependency is missing: {path}")
    sources = sorted(ASTC.glob("astcenc_*.cpp"))
    sources += [ETCPAK / name for name in ("ProcessRGB.cpp", "Tables.cpp", "Dither.cpp", "Decode.cpp")]
    sources += [ROOT / "android/texconv/codec.cpp", ROOT / "android/texconv/cryo_textures.cpp"]
    upstream_manifest = REF / "dependencies-textures.json"
    pins = json.loads(upstream_manifest.read_text(encoding="utf-8"))["sources"]
    external_headers = sorted(p for p in sorted(ASTC.glob("*.h")) + sorted(ETCPAK.glob("*.h")) + sorted(ETCPAK.glob("*.hpp"))
                              if p.relative_to(REF).as_posix() in pins)
    dependencies = sources[:-2] + external_headers
    for path in dependencies:
        relative = path.relative_to(REF).as_posix()
        expected = pins.get(relative)
        actual = hashlib.sha256(path.read_bytes().replace(b"\r\n", b"\n")).hexdigest()
        if expected != actual:
            raise SystemExit(f"Pinned texture dependency differs: {relative}")
    objdir = out / "obj"
    objdir.mkdir(parents=True, exist_ok=True)
    objects = []
    for source in sources:
        obj = objdir / (source.parent.name + "_" + source.stem + ".o")
        header_digest = "".join(digest(p) for p in external_headers)
        key = hashlib.sha256((digest(source) + "\0" + "\0".join(flags) + header_digest + digest(upstream_manifest) +
                              digest(ROOT / "android/texconv/tvtx.h") + digest(ROOT / "android/texconv/ut3tx.h") +
                              digest(ROOT / "android/texconv/texconv.h")).encode()).hexdigest()
        stamp = obj.with_suffix(".sha256")
        if not obj.is_file() or not stamp.is_file() or stamp.read_text() != key:
            subprocess.run([str(CXX), *flags, "-c", str(source), "-o", str(obj)], check=True)
            stamp.write_text(key)
        objects.append(obj)
    lib = out / "libtexconv.so"
    subprocess.run([str(CXX), target(abi), "-shared", "-fuse-ld=lld", "-static-libstdc++",
                    "-Wl,--gc-sections", "-Wl,--no-undefined", "-Wl,-z,max-page-size=16384", *map(str, objects),
                    "-llog", "-o", str(lib)], check=True)
    print(f"Built {lib} ({lib.stat().st_size} bytes; SHA-256 {digest(lib)})")


if __name__ == "__main__":
    main()
