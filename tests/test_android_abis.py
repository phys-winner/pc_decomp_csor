"""Verify a universal APK's actual manifest, ABI pairs and NDK API levels.

python tests/test_android_abis.py build/apk/universal/cryostasis.apk
"""
import argparse
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_apk
from android_abi import ABIS, ARM64


def verify(path, build_name=None):
    aapt = build_apk.build_tools(build_apk.sdk_root()) / "aapt2.exe"
    badging = subprocess.check_output([aapt, "dump", "badging", path], encoding="utf-8")
    assert "minSdkVersion:'26'" in badging or "sdkVersion:'26'" in badging
    assert "uses-gl-es: '0x30000'" in badging
    assert "application-label:'Cryostasis'" in badging
    assert "application-label-ru:'Анабиоз: Сон разума'" in badging
    print("Android 8.0 (API 26), OpenGL ES 3.0")
    with zipfile.ZipFile(path) as apk, tempfile.TemporaryDirectory() as temp:
        assert apk.testzip() is None
        expected = {f"lib/{abi}/lib{name}.so" for abi in ABIS for name in ("cryostasis", "texconv")}
        actual = [name for name in apk.namelist() if name.startswith("lib/")]
        assert sorted(actual) == sorted(expected), actual
        for item in sorted(actual):
            abi = item.split("/")[1]
            binary = apk.read(item)
            if build_name and item.endswith("/libcryostasis.so"):
                assert build_name.encode("utf-8") + b"\0" in binary, f"{abi} does not contain build name {build_name!r}"
            if item.endswith("/libcryostasis.so"):
                # Both builds import the same profile. A stale host object can
                # still have the right ABI, API level and build name.
                for marker in (b"cryostasis.audio.log", b"cryostasis.audio.1.log",
                               b"port_aim_assist", b"port_gamepad_speed", b"nativeGyroTouch",
                               b"on (economy)", b"Data/Scripts/gfx/shots/ppsh.gfx", b"@port_light_half"):
                    assert marker in binary, (abi, marker)
                assert b"bioshock.audio.log" not in binary and b"CRYO_GLES_BURN" not in binary, abi
            lib = Path(temp) / Path(item).name
            lib.write_bytes(binary)
            build_apk.check_library(lib, abi)
            wide = abi == ARM64
            base, = struct.unpack_from("<Q" if wide else "<I", binary, 32 if wide else 28)
            size, count = struct.unpack_from("<HH", binary, 54 if wide else 42)
            entries = struct.iter_unpack("<II6Q" if wide else "<8I", binary[base:base + size * count])
            alignment = min(entry[-1] for entry in entries if entry[0] == 1)
            assert alignment >= (16384 if wide else 4096)
            print(f"{item}: target API 26, PT_LOAD alignment {alignment}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("apk", type=Path, nargs="?", default=ROOT / "build/apk/universal/cryostasis.apk")
    parser.add_argument("--name", help="Check CRYO_BUILD_NAME in both packaged game libraries")
    args = parser.parse_args()
    verify(args.apk, args.name)
