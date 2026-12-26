"""Compile and run the pure weapon gesture and gyro mapping logic."""
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
JAVA = ROOT / "android/app/src/org/cryostasis/port"


def main():
    javac, java = shutil.which("javac"), shutil.which("java")
    if not javac or not java:
        raise SystemExit("javac and java are required for this test")
    with tempfile.TemporaryDirectory(prefix="cryo-weapon-gyro-") as temp:
        subprocess.run([javac, "--release", "8", "-d", temp,
                        str(JAVA / "WeaponGesture.java"), str(JAVA / "GyroAim.java"),
                        str(JAVA / "GyroMode.java"), str(JAVA / "WeaponNames.java"), str(ROOT / "tests/WeaponGyroTest.java")], check=True)
        subprocess.run([java, "-cp", temp, "org.cryostasis.port.WeaponGyroTest"], check=True)
    controls = (ROOT / "android/app/src/org/cryostasis/port/GameControls.java").read_text(encoding="utf-8")
    activity = (ROOT / "android/app/src/org/cryostasis/port/GameActivity.java").read_text(encoding="utf-8")
    native = (ROOT / "android/host/input.c").read_text(encoding="utf-8")
    host_gyro = (ROOT / "android/host/cryo_cheats.c").read_text(encoding="utf-8")
    assert '"sprintByStick",false' in controls and '"touchIdleFade",true' in controls
    assert 'Sprint by pushing the stick past its edge:' in activity
    assert 'Гаснущие кнопки через 15 с:' in activity
    # The decoder itself (guest names with capitals) is tested in cryo_input_mode_test.c.
    assert 'cryo_weapon_decode(&reader' in native
    assert 'nativeTouchWeaponTypes' in (ROOT / "android/host/android_main.c").read_text(encoding="utf-8")
    assert 'case SPRINT_STICK' not in controls and 'item==SPRINT_STICK' not in controls
    assert 'fists and Big Valve block' in controls and 'melee blocks' not in controls
    assert 'WeaponNames.supportsBlock(currentWeaponType())' in controls
    assert 'host_gyro_java_seeded' in host_gyro and 'host_gyro_script_seeded' in host_gyro
    assert 'if (!__atomic_load_n(&host_gyro_script_seeded, __ATOMIC_ACQUIRE))' in host_gyro
    print("PASS gesture state, ownership sectors, gyro axes/modes/live fire gate, legacy preference seeding, and overlay setting/cache wiring")


if __name__ == "__main__":
    main()
