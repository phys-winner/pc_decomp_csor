"""Package the Cryostasis launcher APK.

The player supplies the game folder. The APK carries the rebased PE images, the
pretranslated shader library, and libcryostasis.so. It does not carry a replacement
cryostasis.exe, ReShade, or a Direct3D compiler.
"""
import argparse
import hashlib
import json
import os
import shutil
import ssl
import struct
import subprocess
import sys
import tempfile
import zipfile
import xml.etree.ElementTree as ET
from pathlib import Path

import linked_modules
from android_abi import ABIS, API, ARM32, ARM64, subdir

ROOT = Path(__file__).resolve().parents[1]
LAUNCHER = next((path for path in (
    Path(os.environ["PORT_LAUNCHER"]) if os.environ.get("PORT_LAUNCHER") else None,
    ROOT / "android/launcher") if path is not None and (path / "tools/launcher.py").is_file()), None)
SHADERLIB = ROOT / "build/render10/cryo_shaderlib10.bin"
SHADER_ASSET = "assets/shaders/bs_shaderlib10.bin"
PATCH_RAR = ROOT / "third_party/pcgw-4103/Cryostasis-2008-Fixes.rar"
SEVEN_ZIP = Path(os.environ.get("SEVEN_ZIP", r"C:\Program Files\7-Zip\7z.exe"))
# Local signing settings, never in Git: {"signer": {"dir", "apksigner", "cert", "key", "expected_cert_sha256"}}.
MACHINE = Path(os.environ.get("CRYO_SIGNING_CONFIG") or Path.home() / ".agents/skills/adapt-arm32-game/machine_config.json")
PATCH_ASSET = "community-patch-4103"
BIOSHOCK = ROOT / "reference/bioshock"
# Shown by the launcher's licence screen (android/port.json, app.licenses).
NOTICES = {
    "THIRD_PARTY_NOTICES.md": ROOT / "THIRD_PARTY_NOTICES.md",
    "GPL-3.0.txt": ROOT / "LICENSE",
    "pcrecomp-license.txt": BIOSHOCK / "reference/pcrecomp/LICENSE",
    "fsr1-license.txt": BIOSHOCK / "reference/fsr1/license.txt",
    "astcenc-license.txt": BIOSHOCK / "reference/astcenc/LICENSE.txt",
    "etcpak-license.txt": BIOSHOCK / "reference/etcpak/LICENSE.txt",
}
# Prebuilt drivers for developer Vulkan builds (CRYO_VULKAN=1) only; the released APK has none of them.
HOOK_RUNTIME = Path(os.environ.get("CRYO_VULKAN_RUNTIME") or ROOT / "third_party/vulkan-runtime")
TURNIP_DRIVER = ROOT / "third_party/turnip/libut3_turnip.so"
PANVK_REFERENCE = ROOT / "android/launcher/drivers/panvk"
TURNIP_SHA256 = "fdd378520022f88b0363dd1f77f6989332730271712621523075fe4eb4de2a09"
PANVK_SHA256 = "04bde80d79916b6934fda15cc2aeb0a59e2a395a4eb564f3a7dece35d5e54492"
VULKAN_HELPERS = {
    "libadrenotools.so": "48b5306c651eb9be7c2ff264fc0b5abd8fda5c10dbe415946f2a1d11230e8181",
    "libc++_shared.so": "f9992c4ba6b7c5a716e3a202fceb1ce029d6a2b0605838ac6b3219f489dd7970",
    "libfile_redirect_hook.so": "bf2f3ae26e991bb22f75956b53e96a603d6e1bfbdafe4868c9e16526ceccadbf",
    "libgsl_alloc_hook.so": "451a5ffbb90b21738deb7216d677639f5e6c53e481c94aaa076ac8e5064f0d3d",
    "libhook_impl.so": "68d1ba47a9ee1477a916d7856b95116b3c55645afe590f33c61b7dfe608c8b46",
    "libmain_hook.so": "c30c77db8bbe74ee110bb4b83ed2aba676ac11247e36d8e16a58d84f2d9dd97b",
}
VULKAN_NOTICE_HASHES = {
    "adrenotools.txt": "25adc710d81a37eb90a453aec3217eda016407ff4cf9616356ec1d9a10b36098",
    "libcxx-ndk.txt": "f96f763beb66a7ba7a667647fc64c0226ace875e590c831fdd9579ec1c1d91e1",
    "linkernsbypass.txt": "25adc710d81a37eb90a453aec3217eda016407ff4cf9616356ec1d9a10b36098",
    "turnip-mesa.txt": "99b28b946c1d4fd3470f6f10f072c91eb9f547abdc178f21c375eb94b8ce556f",
}

# The Windows exe, the 2-core exe, ReShade (shipped as d3d11.dll plus its shaders),
# OpenAL, and the legacy PhysX MSI are not the Android renderer. config.cfg is the
# player's bind file; cryo_prepare_game_tree owns resolution, AA, blur, and PhysX.
PATCH_SKIP_NAMES = {
    "cryostasis.exe",
    "cryostasis_2cores.exe",
    "d3d11.dll",
    "d3d11.ini",
    "openal32.dll",
    "reshade filter - cryostasis.ini",
    "physx-9.13.0604-systemsoftware-legacy.msi",
    "config.cfg",
    "cryostasis.ico",
    "autoexec.cfg",
}
SANITIZED_AUTOEXEC = """// Community patch 4103. PhysX hardware, fluids and cloth stay in the game menu.
// They are off until the player turns them on. These caps apply only then.
@d.consoleh = 0
@r.view = 40
@render_vfx = 0
@hitfx_lifetime = 18
@d.physics=1
@d.physics_buoyancy = 1
@g.broken_icicles_count = 96
@r.motionblur = 0
@r.cameramotionblur = 0
@p.maxfluidwater = 50
@p.maxfluidsparks = 150
@p.maxfluidsparksblue = 150
@p.maxfluidicicles = 200
@p.maxfluidbulletshells = 50
"""


def sha(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for chunk in iter(lambda: stream.read(1 << 20), b""):
            digest.update(chunk)
    return digest.hexdigest()


def run(*args):
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True)


def checked_source(path, expected):
    path = Path(path)
    if not path.is_file() or sha(path) != expected:
        raise SystemExit(f"{path}: missing or SHA-256 differs from the expected pin ({expected})")
    return path


def vulkan_runtime(assets):
    """Stage the shared, hash-pinned Vulkan libraries and their notices."""
    runtime = {"libut3_turnip.so": checked_source(TURNIP_DRIVER, TURNIP_SHA256)}
    for name, digest in VULKAN_HELPERS.items():
        runtime[name] = checked_source(HOOK_RUNTIME / name, digest)

    panvk_manifest = json.loads((PANVK_REFERENCE / "MANIFEST.json").read_text(encoding="utf-8"))
    panvk = panvk_manifest["library"]
    if panvk.get("file") != "libvulkan_panfrost.so" or panvk.get("sha256") != PANVK_SHA256:
        raise SystemExit("The shared PanVK reference is not the selected 27.0.0-devel build")
    runtime["libvulkan_panfrost.so"] = checked_source(PANVK_REFERENCE / panvk["file"], PANVK_SHA256)

    licenses = assets / "licenses"
    licenses.mkdir(parents=True, exist_ok=True)
    notices = {name: checked_source(HOOK_RUNTIME / "licenses" / name, digest)
               for name, digest in VULKAN_NOTICE_HASHES.items()}
    panvk_notice = panvk_manifest["licence"]
    notices["PanVK-JimVulkan-NOTICE.txt"] = checked_source(
        PANVK_REFERENCE / panvk_notice["file"], panvk_notice["sha256"])
    for name, source in notices.items():
        shutil.copy2(source, licenses / name)
    return runtime, {name: {"sha256": sha(path), "bytes": path.stat().st_size} for name, path in runtime.items()}


def sdk_root():
    return Path(os.environ.get("ANDROID_SDK_ROOT", Path.home() / "AppData/Local/Android/Sdk"))


def build_tools(sdk):
    root = sdk / "build-tools"
    for folder in sorted(root.iterdir(), reverse=True):
        if (folder / "aapt2.exe").is_file() and (folder / "zipalign.exe").is_file() and (folder / "lib/d8.jar").is_file():
            return folder
    raise SystemExit("Android build-tools with aapt2, zipalign and d8 were not found")


def keep_patch_file(rel):
    parts = rel.split("/")
    if not parts or any(part in ("", ".", "..") for part in parts):
        return False
    if any(part.lower() == "reshade-shaders" or "reshade" in part.lower() for part in parts):
        return False
    name = parts[-1].lower()
    if name in PATCH_SKIP_NAMES:
        return False
    if name.endswith((".exe", ".dll", ".msi")):
        return False
    return True


def stage_community_patch(assets):
    """Extract file 4103's game-data fixes into assets/community-patch-4103."""
    if not PATCH_RAR.is_file():
        raise SystemExit("community patch 4103 RAR is missing: " + str(PATCH_RAR))
    if not SEVEN_ZIP.is_file():
        raise SystemExit("7-Zip is required to unpack community patch 4103")
    destination = assets / PATCH_ASSET
    if destination.exists():
        shutil.rmtree(destination)
    source = assets.parent / "patch-4103-src"
    if source.exists():
        shutil.rmtree(source)
    source.mkdir(parents=True)
    subprocess.run([str(SEVEN_ZIP), "x", "-y", f"-o{source}", str(PATCH_RAR)], cwd=ROOT, check=True)
    kept = []
    for path in sorted(source.rglob("*")):
        if not path.is_file():
            continue
        rel = path.relative_to(source).as_posix()
        if not keep_patch_file(rel):
            continue
        target = destination / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, target)
        kept.append(rel)
    autoexec = destination / "autoexec.cfg"
    autoexec.write_text(SANITIZED_AUTOEXEC, encoding="utf-8", newline="\n")
    kept.append("autoexec.cfg")
    kept.sort()
    shells = destination / "Data/Scripts/gfx/shells.gfx"
    if not shells.is_file():
        raise SystemExit("community patch 4103 did not contain shells.gfx")
    shell_text = shells.read_text(encoding="utf-8", errors="replace")
    if "gfx_wcircle_small" not in shell_text or "gfx_wcirclesmall" in shell_text:
        raise SystemExit("community patch shells.gfx does not have the corrected water token")
    for rel in kept:
        lower = rel.lower()
        if lower.endswith((".exe", ".dll", ".msi")) or "reshade" in lower or lower.endswith("config.cfg"):
            raise SystemExit("patch filter leaked " + rel)
    manifest = "\n".join(kept) + "\n"
    (destination / "MANIFEST.txt").write_text(manifest, encoding="utf-8", newline="\n")
    note = (
        "source: Cryostasis (2008) - Fixes.rar\n"
        f"sha256: {sha(PATCH_RAR)}\n"
        "excluded: cryostasis.exe, cryostasis_2Cores.exe, d3d11.dll (ReShade), "
        "reshade-shaders, OpenAL32.dll, PhysX legacy MSI, config.cfg\n"
        "spanish conversion parts were not applied; they replace the English game.\n"
        "autoexec.cfg in this tree omits p.hardware, p.fluids and p.cloth so the "
        "game menu stays in control. First launch turns those extras off.\n"
    )
    (destination / "SOURCE.txt").write_text(note, encoding="utf-8", newline="\n")
    return {
        "rar_sha256": sha(PATCH_RAR),
        "rar_bytes": PATCH_RAR.stat().st_size,
        "files": len(kept),
        "shells": "gfx_wcircle_small",
        "excluded": [
            "cryostasis.exe",
            "cryostasis_2Cores.exe",
            "d3d11.dll",
            "reshade-shaders/",
            "OpenAL32.dll",
            "PhysX-9.13.0604-SystemSoftware-Legacy.msi",
            "config.cfg",
        ],
        "spanish_conversion": "not applied; optional language pack, English install kept",
    }


def native_helper_image(source):
    from build_cryo_shaders import SHADER_ABI, containers

    library = json.loads(SHADERLIB.with_suffix(".json").read_text(encoding="utf-8"))
    metadata = library.get("d3dx10", {})
    if metadata.get("sha256") != sha(source) or library["sha256"] != sha(SHADERLIB):
        raise ValueError("Rebuild tools/build_cryo_shaders.py for this D3DX10 image and shader library")
    data = SHADERLIB.read_bytes()
    magic, version, count, table = struct.unpack_from("<8sIII", data)
    key, length = struct.unpack_from("<QI", data, 48)
    if (magic != b"BS10SHL2" or version != SHADER_ABI or length != len(data) or
            key != int(library["key"], 16) or table + count * 128 > length):
        raise ValueError("The packaged shader library does not match the Cryostasis renderer ABI")
    image = bytearray(source.read_bytes())
    programs = {(offset, size) for offset, size, kinds in containers(image) if b"SHDR" in kinds or b"SHEX" in kinds}
    references = metadata["references"]
    if not programs or len(references) != len(programs) or programs != {(r["offset"], r["size"]) for r in references}:
        raise ValueError("D3DX10 native shader coverage is incomplete")
    for ref in references:
        at, size = ref["offset"], ref["size"]
        if hashlib.sha256(image[at:at + size]).hexdigest() != ref["sha256"]:
            raise ValueError("Unexpected D3DX10 shader at offset " + str(at))
        index = ref["shader"]
        if not 0 <= index < count:
            raise ValueError("Invalid D3DX10 shader index")
        source_size, checksum, stage = struct.unpack_from("<I16sB", data, table + index * 128 + 8)
        if source_size != size or checksum != image[at + 4:at + 20] or stage != ref["stage"]:
            raise ValueError("D3DX10 token refers to a different native program")
        token = struct.pack("<4sIIIQII", b"BSNT", version, index, stage, key, size, 0)
        image[at:at + size] = token.ljust(size, b"\0")
    return image


def image_manifest(stage):
    images = ROOT / "generated/input"
    unlinked = {spec["file"].lower() for spec in linked_modules.catalog() if not spec.get("linked", True)}
    from_game = [spec for spec in linked_modules.linked() if spec.get("from_game")]      # the app takes them from the player's files
    names = sorted(p.name for p in images.iterdir() if p.is_file() and p.suffix.lower() in (".exe", ".dll")  # not IDA's .i64
                   and p.name.lower() not in unlinked)
    if "cryostasis.exe" not in names or "PhysXCore.dll" not in names:
        raise SystemExit("generated/input is missing the rebased game images")
    native_helper_image(images / "d3dx10_39.dll")       # not packed, only the check: is the shader library the one for this renderer and image?
    names = [name for name in names if name.lower() not in {spec["file"].lower() for spec in from_game}]
    if names != ["PhysXCore.dll"]:
        raise SystemExit("unexpected images for the APK: " + ", ".join(names))
    (stage / "game-images.txt").write_text("".join(f"{spec['sha256']} {int(spec['base'], 16):X} {spec['file']}\n" for spec in from_game),
                                           encoding="utf-8", newline="\n")
    lines = []
    destination = stage / "images"
    destination.mkdir(parents=True, exist_ok=True)
    for name in names:
        source = images / name
        if "/" in name or "\\" in name or name in (".", ".."):
            raise SystemExit("refusing image name " + name)
        target = destination / name
        shutil.copy2(source, target)
        lines.append(f"{sha(target)}  {name}")
    text = "\n".join(lines) + "\n"
    (destination / "manifest.txt").write_text(text, encoding="utf-8", newline="\n")
    return {"files": len(names), "bytes": sum((destination / name).stat().st_size for name in names)}


def gles_shader_library(source):
    """Remove compressed Vulkan SPIR-V payloads while preserving the shader ABI/key."""
    data = bytearray(source.read_bytes())
    fields = struct.unpack_from("<8s10I Q 2I", data)
    magic, version, shader_count, shaders, material_count, materials, record_count, records, request_count, requests, data_base, key, total_size, reserved = fields
    if magic != b"BS10SHL2" or version != 2 or total_size != len(data):
        raise ValueError("unexpected shader library header")
    payload = bytearray()

    def relocate(offset, size):
        if not size:
            return 0
        if offset < data_base or offset + size > len(data):
            raise ValueError("shader blob outside shader library")
        while (data_base + len(payload)) & 3:
            payload.append(0)
        result = data_base + len(payload)
        payload.extend(data[offset:offset + size])
        return result

    for index in range(shader_count):
        at = shaders + index * 128
        if at + 128 > data_base:
            raise ValueError("shader table outside shader library")
        combined_count = struct.unpack_from("<H", data, at + 30)[0]
        binding_count = struct.unpack_from("<I", data, at + 44)[0]
        ubo_count = struct.unpack_from("<I", data, at + 56)[0]
        icb_size = struct.unpack_from("<I", data, at + 64)[0]
        blobs = ((40, binding_count * 12), (48, combined_count * 4), (52, ubo_count * 2), (60, icb_size),
                 (92, struct.unpack_from("<I", data, at + 96)[0]),
                 (104, struct.unpack_from("<I", data, at + 108)[0]))
        for pointer, size in blobs:
            old = struct.unpack_from("<I", data, at + pointer)[0]
            struct.pack_into("<I", data, at + pointer, relocate(old, size))
        struct.pack_into("<6I", data, at + 68, 0, 0, 0, 0, 0, 0)
    result = bytearray(data[:data_base])
    result.extend(payload)
    struct.pack_into("<I", result, 56, len(result))
    if struct.unpack_from("<Q", result, 48)[0] != key:
        raise AssertionError("shader key changed")
    return bytes(result)


def check_library(path, abi):
    if not path.is_file():
        raise SystemExit(f"{path} missing for {abi}. Build both native libraries for this ABI first")
    with path.open("rb") as binary:
        header = binary.read(4096)
    bits, machine = (1, 40) if abi == ARM32 else (2, 183)
    if (len(header) < 20 or header[:6] != b"\x7fELF" + bytes((bits, 1))
            or struct.unpack_from("<HH", header, 16) != (3, machine)):
        raise SystemExit(f"{path} is not a shared library for {abi}")
    # Both pinned NDK r27c targets emit .note.android.ident in the first
    # page. Its first descriptor word is the API level of the linked ELF.
    # A cached API 29 library would install on 26 and then fail to load.
    note = struct.pack("<III8sI", 8, 132, 1, b"Android", API)
    if note not in header:
        raise SystemExit(f"{path} lacks the NDK r27c target API {API} note. Rebuild for {abi}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--abi", choices=(*ABIS, "universal"), default=ARM64)
    variant = parser.parse_args().abi
    abis = ABIS if variant == "universal" else (variant,)
    # CRYO_APK_LIBRARY / CRYO_APK_OUT let parallel experiment builds package without sharing files.
    libraries, textures = {}, {}
    for abi in abis:
        override = "CRYO_APK_LIBRARY" if abi == abis[0] else "CRYO_APK_LIBRARY32"
        libraries[abi] = Path(os.environ.get(override) or subdir(ROOT / "build/android", abi) / "libcryostasis.so")
        textures[abi] = subdir(ROOT / "build/texconv", abi) / "libtexconv.so"
        check_library(libraries[abi], abi)
        check_library(textures[abi], abi)
    if not SHADERLIB.is_file():
        raise SystemExit("shader library is missing; build it with tools/build_cryo_shaders.py first")
    if LAUNCHER is None:
        raise SystemExit("the shared launcher was not found")
    sdk = sdk_root()
    tools = build_tools(sdk)
    android = sdk / "platforms/android-37.2/android.jar"
    java_home = Path(os.environ.get("JAVA_HOME", r"C:\Portable\jdk-24.0.1"))
    java = java_home / "bin"
    if not android.is_file() or not (java / "javac.exe").is_file():
        raise SystemExit("android-37 platform or javac is missing")
    machine = json.loads(MACHINE.read_text(encoding="utf-8"))
    signing = machine["signer"]
    signer_dir = Path(signing["dir"])
    signer = signer_dir / signing["apksigner"]
    certificate = signer_dir / signing["cert"]
    key = signer_dir / signing["key"]
    for required in (signer, certificate, key):
        if not required.is_file():
            raise SystemExit("signing input is missing: " + str(required))
    certificate_sha = hashlib.sha256(ssl.PEM_cert_to_DER_cert(certificate.read_text(encoding="utf-8"))).hexdigest()
    if certificate_sha != signing["expected_cert_sha256"]:
        raise SystemExit("signing certificate SHA256 mismatch")
    ndk = sdk / "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-strip.exe"
    out = Path(os.environ.get("CRYO_APK_OUT") or subdir(ROOT / "build/apk", variant) / "cryostasis.apk")
    with_vulkan = os.environ.get("CRYO_VULKAN", "0") == "1"
    if with_vulkan and ARM32 in abis:
        parser.error("the optional third-party Vulkan drivers require arm64-v8a")
    print("APK renderer features: " + ("Vulkan enabled" if with_vulkan else "GLES only"), flush=True)
    out.parent.mkdir(parents=True, exist_ok=True)
    symbols, shipped = {}, {}
    for abi in abis:
        folder = out.parent if len(abis) == 1 else out.parent / abi
        folder.mkdir(parents=True, exist_ok=True)
        symbols[abi] = folder / "libcryostasis.unstripped.so"
        shipped[abi] = folder / "libcryostasis.stripped.so"
        shutil.copy2(libraries[abi], symbols[abi])
        run(ndk, "--strip-unneeded", "-o", shipped[abi], symbols[abi])
    sys.path.insert(0, str(LAUNCHER / "tools"))
    import launcher as port_launcher
    with tempfile.TemporaryDirectory(prefix="cryostasis-apk-", dir=out.parent) as temporary:
        stage = Path(temporary)
        classes, dex, assets = stage / "classes", stage / "dex", stage / "assets"
        for directory in (classes, dex, assets):
            directory.mkdir()
        images = image_manifest(assets)
        warm_recipes = ROOT / "config/warm/gles.bin"
        if warm_recipes.is_file():
            (assets / "warm").mkdir(parents=True, exist_ok=True)
            shutil.copy2(warm_recipes, assets / "warm/gles.bin")
        patch = stage_community_patch(assets)
        notices = assets / "notices"
        notices.mkdir()
        for name, source in NOTICES.items():
            shutil.copy2(source, notices / name)
        vulkan_libraries, vulkan_receipt = vulkan_runtime(assets) if with_vulkan else ({}, {})
        spec_path = ROOT / "android/port.json"
        if not with_vulkan:
            spec = json.loads(spec_path.read_text(encoding="utf-8"))
            spec["app"]["licenses"] = [entry for entry in spec["app"].get("licenses", [])
                                        if entry["path"] != "licenses/"]
            spec["renderers"]["default"] = "gles"
            spec["renderers"]["modes"] = [mode for mode in spec["renderers"]["modes"] if mode["id"] == "gles"]
            for distribution in spec["distributions"]:
                distribution["renderers"] = []
            spec_path = stage / "port-gles.json"
            spec_path.write_text(json.dumps(spec, indent=2) + "\n", encoding="utf-8")
        prepared = port_launcher.prepare(spec_path, ROOT / "android/app/AndroidManifest.xml", stage / "launcher")
        application_id = ET.parse(prepared["manifest"]).getroot().attrib["package"]
        if application_id != "org.cryostasis.port":
            raise ValueError("Unexpected Cryostasis application ID: " + application_id)
        shutil.copytree(Path(prepared["assets"]) / "launcher", assets / "launcher")
        if os.environ.get("CRYO_BUILD_COMMIT"):   # as in build_android.py: the version line names this commit, not HEAD
            info = assets / "launcher/build.json"
            named = subprocess.check_output(["git", "rev-parse", "--short=8", os.environ["CRYO_BUILD_COMMIT"] + "^{commit}"], cwd=ROOT, text=True).strip()
            info.write_text(json.dumps({**json.loads(info.read_text(encoding="utf-8")), "commit": named}, indent=1) + "\n", encoding="utf-8", newline="\n")
        # ANDROID_NDK_HOME on this machine is NDK 16, whose clang cannot see dlfcn.h.
        # The game library is built with NDK 27; the Vulkan probe must use that too.
        os.environ["ANDROID_NDK_HOME"] = str(sdk / "ndk/27.2.12479018")
        probe = port_launcher.build_probe(stage / "probe", prepared["package"]) if prepared["probe"] else None
        app_sources = stage / "app-src"
        shutil.copytree(ROOT / "android/app/src", app_sources)
        policy = app_sources / "org/cryostasis/port/RendererMode.java"
        text = policy.read_text(encoding="utf-8")
        policy_values = ("VULKAN_ENABLED = true;", "VULKAN_ENABLED = false;")
        if sum(text.count(value) for value in policy_values) != 1:
            raise ValueError("RendererMode.java lacks its unique Vulkan build policy")
        enabled_value = "true" if with_vulkan else "false"
        for value in policy_values:
            text = text.replace(value, "VULKAN_ENABLED = " + enabled_value + ";")
        policy.write_text(text, encoding="utf-8", newline="\n")
        packaged_shader = stage / "cryo_shaderlib10.bin"
        packaged_shader.write_bytes(SHADERLIB.read_bytes() if with_vulkan else gles_shader_library(SHADERLIB))
        packaged_shader_bytes = packaged_shader.stat().st_size
        packaged_shader_sha256 = sha(packaged_shader)
        resources = stage / "resources.zip"
        run(tools / "aapt2.exe", "compile", "--dir", ROOT / "android/app/res", "-o", resources)
        run(tools / "aapt2.exe", "link", "-I", android, "--manifest", prepared["manifest"],
            "-A", assets, resources, "-o", stage / "base.apk")
        sources = sorted(app_sources.rglob("*.java")) + [Path(p) for p in prepared["sources"]]
        if not with_vulkan:
            # One renderer is no choice: this port's copy of the shared launcher leaves the renderer card out.
            shared = [p for p in sources if p.name == "LauncherActivity.java"]
            card = "        if (selected.renderers.isEmpty()) return;"
            text = shared[0].read_text(encoding="utf-8") if len(shared) == 1 else ""
            if text.count(card) != 1:
                raise ValueError("LauncherActivity.java lacks its unique renderer card condition")
            copy = stage / "launcher-src/LauncherActivity.java"
            copy.parent.mkdir()
            copy.write_text(text.replace(card, "        if (selected.renderers.size() < 2) return;"), encoding="utf-8")
            sources[sources.index(shared[0])] = copy
        run(java / "javac.exe", "--release", "8", "-encoding", "UTF-8", "-cp", android, "-d", classes, *sources)
        run(java / "java.exe", "-cp", tools / "lib/d8.jar", "com.android.tools.r8.D8",
            "--lib", android, "--min-api", str(API), "--output", dex, *sorted(classes.rglob("*.class")))
        unsigned = stage / "unsigned.apk"
        shutil.copy2(stage / "base.apk", unsigned)
        with zipfile.ZipFile(unsigned, "a", compression=zipfile.ZIP_DEFLATED) as apk:
            apk.write(dex / "classes.dex", "classes.dex")
            for abi in abis:
                apk.write(shipped[abi], f"lib/{abi}/libcryostasis.so")
                apk.write(textures[abi], f"lib/{abi}/libtexconv.so")
            for name, source in sorted(vulkan_libraries.items()):
                apk.write(source, "lib/arm64-v8a/" + name)
            if probe is not None:
                apk.write(probe, "lib/arm64-v8a/" + probe.name)
            apk.write(packaged_shader, SHADER_ASSET, compress_type=zipfile.ZIP_STORED)
        run(tools / "zipalign.exe", "-f", "-P", "16", "4", unsigned, stage / "aligned.apk")
        run(sys.executable, LAUNCHER / "tools/shader_apk.py", stage / "aligned.apk", "--asset", SHADER_ASSET, packaged_shader)
        run(java / "java.exe", "-jar", signer, "sign", "--key", key, "--cert", certificate, "--out", out, stage / "aligned.apk")
        run(java / "java.exe", "-jar", signer, "verify", "--verbose", out)
        run(tools / "zipalign.exe", "-c", "-P", "16", "4", out)
    receipt = {
        "apk": str(out),
        "sha256": sha(out),
        "bytes": out.stat().st_size,
        "library_sha256": sha(shipped[abis[0]]),
        "symbols_sha256": sha(symbols[abis[0]]),
        "abis": {abi: {"library_sha256": sha(shipped[abi]), "symbols_sha256": sha(symbols[abi]),
                       "texconv_sha256": sha(textures[abi])} for abi in abis},
        "shader_library_sha256": packaged_shader_sha256,
        "shader_library_source_sha256": sha(SHADERLIB),
        "images": images,
        "package": application_id,
        "launcher_package": prepared["package"],
        "renderers": ["vulkan", "vulkan-turnip", "vulkan-panvk", "gles"] if with_vulkan else ["gles"],
        "vulkan_libraries": vulkan_receipt,
        "vulkan_enabled": with_vulkan,
        "shader_library_bytes": packaged_shader_bytes,
        "audio": "AAudio",
        "community_patch_4103": patch,
    }
    out.with_suffix(".json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(receipt, indent=2))


if __name__ == "__main__":
    main()
