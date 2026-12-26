"""Render and verify the production TouchIcons/button caches with the desktop AWT Android-graphics shim."""
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / "android/app/src/org/cryostasis/port"
STUBS = ROOT / "tests/touch_icon_android_stubs"


def main():
    javac, java = shutil.which("javac"), shutil.which("java")
    if not javac or not java:
        raise SystemExit("javac and java are required")
    target = Path(__import__("sys").argv[1]) if len(__import__("sys").argv) > 1 else ROOT / "build/touch-icons"
    target.mkdir(parents=True, exist_ok=True)
    sources = sorted(STUBS.rglob("*.java")) + [PORT / "TouchIcons.java", 
        PORT / "TouchSprintRenderer.java", PORT / "StickSprint.java", ROOT / "tests/TouchIconRender.java"]
    with tempfile.TemporaryDirectory(prefix="cryo-touch-icons-") as temp:
        subprocess.run([javac, "--release", "8", "-encoding", "UTF-8", "-d", temp, *map(str, sources)], check=True)
        subprocess.run([java, "-Djava.awt.headless=true", "-cp", temp, "org.cryostasis.port.TouchIconRender", str(target)], check=True)
    print(f"PASS: button/icon/sprint compositions fade uniformly; rendered {target / 'icons_alpha.png'}, button states, and crouch sizes")


if __name__ == "__main__":
    main()
