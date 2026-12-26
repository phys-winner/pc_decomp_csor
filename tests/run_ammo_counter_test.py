"""Run pure Java HUD-layout and C script-ammo decoding tests on the host."""
import shutil
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
JAVA = ROOT / "android/app/src/org/cryostasis/port"


def main():
    javac, java, zig = shutil.which("javac"), shutil.which("java"), shutil.which("zig")
    if not javac or not java:
        raise SystemExit("javac and java are required for the Java logic test")
    if not zig:
        raise SystemExit("zig is required for the host C decoder test")
    with tempfile.TemporaryDirectory(prefix="cryo-ammo-counter-") as temp:
        subprocess.run([javac, "--release", "8", "-d", temp,
                        str(JAVA / "AmmoCounter.java"), str(ROOT / "tests/AmmoCounterTest.java")], check=True)
        subprocess.run([java, "-cp", temp, "org.cryostasis.port.AmmoCounterTest"], check=True)
        exe = Path(temp) / "cryo_ammo_counter_test.exe"
        subprocess.run([zig, "cc", "-std=c11", "-O2", "-UNDEBUG", "-Wall", "-Wextra",
                        str(ROOT / "tests/cryo_ammo_counter_test.c"), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)


if __name__ == "__main__":
    main()
