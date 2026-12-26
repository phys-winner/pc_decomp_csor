"""Run the Android-independent TouchInput regression cases with tiny Handler stubs."""
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / "android/app/src/org/cryostasis/port"
JAVA = PORT / "TouchInput.java"
PURE = ["GaugeZone.java", "GaugeGesture.java", "StickSprint.java", "TouchIdleFade.java", "TouchLayout.java", "PauseGesture.java", "WeaponNames.java", "AimLatch.java"]


def main():
    javac = shutil.which("javac")
    java = shutil.which("java")
    if not javac or not java:
        raise SystemExit("javac and java are required for this test")
    with tempfile.TemporaryDirectory(prefix="cryo-touch-input-") as temp:
        out = Path(temp)
        stubs = ROOT / "tests/touch_input_android_stubs/android/os"
        subprocess.run([javac, "--release", "8", "-d", str(out),
                        str(stubs / "Looper.java"), str(stubs / "Handler.java"),
                        str(JAVA), *(str(PORT / name) for name in PURE),
                        str(ROOT / "tests/TouchInputTest.java")], check=True)
        subprocess.run([java, "-cp", str(out), "org.cryostasis.port.TouchInputTest"], check=True)
    print("PASS touch movement, pause press/hold/cancel, gauge gestures, crouch toggle, idle fade, sprint thresholds, and layout")


if __name__ == "__main__":
    main()
