"""The modules that config/modules.json keeps out of the link (tools/linked_modules.py): nothing of the build may still need them.

python tests/test_linked_modules.py [libcryostasis.so [cryostasis.apk]]: PC only, no build. Checks
- the filtered dispatch table: sorted, its count right, exactly the rows of the linked modules;
- every import of a linked image from a DLL that is not linked has a host export (WINAPI_EXPORT and its kin);
- no source of the build calls or replaces a body of such a module;
- with a library: no symbol of such a module in it; with an APK: every image of config/modules.json except those of such modules and those
  that the app takes from the game folder ("from_game"), as the manifest lists them.
"""
import hashlib
import json
import re
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path

import pefile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import build_android  # noqa: E402
import linked_modules  # noqa: E402

out = [spec for spec in linked_modules.catalog() if not spec.get("linked", True)]
kept = linked_modules.linked()
bodies = {}                                             # module: addresses of its bodies
for spec in linked_modules.catalog():
    report = json.loads((ROOT / "generated" / spec["name"] / "report.json").read_text(encoding="utf-8"))
    bodies[spec["name"]] = {int(va, 16) for va in report["dispatch_entries"]}
gone = set().union(*(bodies[spec["name"]] for spec in out))
print("not linked:", ", ".join(spec["name"] for spec in out))

with tempfile.TemporaryDirectory() as folder:
    text = linked_modules.write_tables(Path(folder)).read_text(encoding="utf-8")
    listed = re.findall(r'^\{"([^"]+)"', (Path(folder) / "cryo_modules.inc").read_text(encoding="utf-8"), re.M)
rows = [int(va, 16) for va in re.findall(r"^    \{0x([0-9A-F]{8})u, sub_\1\},$", text, re.M)]
assert rows == sorted(set(rows)) and f"recomp_dispatch_count = {len(rows)};" in text
assert set(rows) == set().union(*(bodies[spec["name"]] for spec in kept)), "dispatch rows are not the bodies of the linked modules"
assert listed == [spec["file"] for spec in kept]
print(f"dispatch table: {len(rows)} rows of {len(kept)} modules")

files = [path for folder in ("host", "render10", "native") for path in sorted((ROOT / "android" / folder).glob("*.[ch]"))]
overrides = json.loads((ROOT / "config/native_overrides.json").read_text(encoding="utf-8"))["overrides"]
skipped = {entry["source"] for entry in overrides if entry["module"] in {spec["name"] for spec in out}}
assert not skipped & {entry["source"] for entry in overrides if entry["module"] in {spec["name"] for spec in kept}}
host = ""
for path in files:
    if path.relative_to(ROOT).as_posix() in skipped or path.name in build_android.SKIP_HOST:
        continue
    source = path.read_text(encoding="utf-8", errors="replace")
    host += source
    code = re.sub(r"/\*.*?\*/|//[^\n]*", "", source, flags=re.S)
    named = {int(va, 16) for va in re.findall(r"\b(?:sub_|0x)([0-9A-Fa-f]{7,8})u?\b", code)} & gone
    assert not named, f"{path.name} names bodies that are not linked: " + ", ".join(f"{va:08X}" for va in sorted(named))
macros = dict(re.findall(r'^#define\s+(\w+)\s+"([^"]+\.dll)"', host, re.M | re.I))
exports = {((library.strip('"') if library.startswith('"') else macros.get(library, "")).lower(), name)
           for library, name in re.findall(r'\bWINAPI_EXPORT\w*\(\s*("[^"]+"|\w+)\s*,\s*(\w+)', host)}
for spec in kept:
    pe = pefile.PE(str(ROOT / "generated/input" / spec["file"]), fast_load=True)
    pe.parse_data_directories([pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"], pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT"]])
    for entry in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []) + getattr(pe, "DIRECTORY_ENTRY_DELAY_IMPORT", []):
        library = entry.dll.decode().lower()
        if library in {other["file"].lower() for other in out}:
            for symbol in entry.imports:
                name = (symbol.name or b"#%d" % (symbol.ordinal or 0)).decode()
                assert (library, name) in exports, f"{spec['file']} imports {library}!{name}: no host export"
                print(f"{spec['file']} imports {library}!{name}: host export")

if len(sys.argv) > 1:
    readelf = build_android.SDK / "ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/llvm-nm.exe"
    names = re.findall(r"\bsub_([0-9A-F]{8})(?:__lifted)?\b", subprocess.run([str(readelf), sys.argv[1]], capture_output=True, text=True, check=True).stdout)
    present = {int(va, 16) for va in names}
    assert len(present) > 10000, "the library has no symbols: give the unstripped one"
    assert not present & gone, f"{len(present & gone)} bodies of modules that are not linked are in the library"
    print(f"{Path(sys.argv[1]).name}: {len(present)} lifted bodies, none of the modules that are not linked")
if len(sys.argv) > 2:
    with zipfile.ZipFile(sys.argv[2]) as apk:
        images = {name.rpartition("/")[2] for name in apk.namelist() if name.startswith("assets/images/")} - {"manifest.txt"}
        manifest = dict(reversed(line.split(None, 1)) for line in apk.read("assets/images/manifest.txt").decode().splitlines())
        wanted = {spec["file"] for spec in kept if not spec.get("from_game")}
        assert not [name for name in apk.namelist() if name.lower().endswith((".exe", ".dll")) and name.rpartition("/")[2] not in wanted]
        listed = [line.split() for line in apk.read("assets/game-images.txt").decode().splitlines()]
        assert listed == [[spec["sha256"], f"{int(spec['base'], 16):X}", spec["file"]] for spec in kept if spec.get("from_game")]
        assert images == set(manifest) == wanted, images ^ wanted
        for name, digest in manifest.items():
            assert hashlib.sha256(apk.read("assets/images/" + name)).hexdigest() == digest, name
    print(f"{Path(sys.argv[2]).name}: images " + ", ".join(sorted(images)))
print("ok")
