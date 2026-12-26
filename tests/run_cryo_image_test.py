"""The images made on the device from the player's files (android/host/cryo_image.c) against generated/input, damaged files, and the
warning logic (GameImages.java); the layer of the community fixes (FixLayer.java).
python tests/run_cryo_image_test.py [game folder]   (or CRYO_GAME_DIR); needs zig and a JDK."""
import json
import os
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
game = Path(sys.argv[1] if len(sys.argv) > 1 else os.environ.get("CRYO_GAME_DIR") or r"C:\Games\Cryostasis")
java = Path(os.environ["JAVA_HOME"]) / "bin" if os.environ.get("JAVA_HOME") else None
specs = [s for s in json.loads((ROOT / "config/modules.json").read_text(encoding="utf-8"))["modules"] if s.get("from_game")]
# fmodex.dll: the packer's version resource is not rebuilt, and 4 unused header bytes differ. Nothing reads them.
ALLOWED = {"fmodex.dll": [(0x1D1, 0x1D6), (0xB1000, 0xB2000)]}

with tempfile.TemporaryDirectory(prefix="cryo-image-") as temporary:
    temporary = Path(temporary)
    tool = lambda name: str(java / name) if java else shutil.which(name) or name
    for name in ("GameImages", "FixLayer"):
        subprocess.run([tool("javac"), "-encoding", "UTF-8", "-d", str(temporary), str(ROOT / f"tests/{name}Test.java"),
                        str(ROOT / f"android/app/src/org/cryostasis/port/{name}.java")], check=True)
        subprocess.run([tool("java"), "-cp", str(temporary), f"org.cryostasis.port.{name}Test"], check=True)
    if not (game / "cryostasis.exe").is_file():
        print(f"image comparison skipped: no game files in {game}")
        sys.exit()
    exe = temporary / "cryo_image_test.exe"
    subprocess.run([shutil.which("zig"), "cc", "-target", "x86_64-windows-gnu", "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=undefined", "-fno-sanitize-recover=undefined", str(ROOT / "tests/cryo_image_test.c"),
                    str(ROOT / "android/host/cryo_image.c"), "-o", str(exe)], check=True)

    def one(spec):
        made = temporary / spec["file"]
        count = 1500 if spec["file"] == "fmodex.dll" else 300
        run = subprocess.run([str(exe), str(game / spec["file"]), f"{int(spec['base'], 16):X}", str(count), str(made)], capture_output=True, text=True)
        assert run.returncode == 0, f"{spec['file']}: exit {run.returncode} {run.stdout}{run.stderr}"
        a, b = made.read_bytes(), (ROOT / "generated/input" / spec["file"]).read_bytes()
        assert len(a) == len(b), spec["file"]
        bad = [i for i in range(len(a)) if a[i] != b[i]] if a != b else []
        outside = [i for i in bad if not any(lo <= i < hi for lo, hi in ALLOWED.get(spec["file"], []))]
        assert not outside, f"{spec['file']}: {len(outside)} bytes differ, first at {outside[0]:#x}"
        return f"{spec['file']}: {len(a)} bytes, {len(bad)} allowed differences; {run.stdout.strip()}"

    with ThreadPoolExecutor(4) as pool:
        for line in pool.map(one, specs):
            print(line)
print("ok")
