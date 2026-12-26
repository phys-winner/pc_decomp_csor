"""Compile and run the Android-independent weapon caption fitting tests."""
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / "android/app/src/org/cryostasis/port"


def main():
    javac, java = shutil.which("javac"), shutil.which("java")
    if not javac or not java:
        raise SystemExit("javac and java are required for this test")
    with tempfile.TemporaryDirectory(prefix="cryo-weapon-label-") as temp:
        subprocess.run([javac, "--release", "8", "-d", temp,
                        str(PORT / "WeaponLabelLayout.java"), str(PORT / "WeaponNames.java"),
                        str(ROOT / "tests/WeaponLabelLayoutTest.java")], check=True)
        subprocess.run([java, "-cp", temp, "org.cryostasis.port.WeaponLabelLayoutTest"], check=True)
    print("PASS radial caption geometry, fallback slots, selected centres, and coverage")


if __name__ == "__main__":
    main()
