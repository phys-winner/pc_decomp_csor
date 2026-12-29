"""Run the JNI input and first-launch fixture in a temporary game folder on Windows."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from run_host_bindings_touch_test import ROOT, pc_command


def main():
    jdk = Path(os.getenv("JAVA_HOME") or Path(shutil.which("javac")).resolve().parents[1])
    with tempfile.TemporaryDirectory(prefix="cryo-input-") as tmp:
        scratch = Path(tmp)
        # Anonymous Android script views are not part of this test. Fail if
        # any of their Linux-only functions are reached by the config writer.
        (scratch / "sys").mkdir()
        (scratch / "sys/syscall.h").write_text("""
#include <direct.h>
#define mkdir(path, mode) _mkdir(path)
#define syscall(...) (abort(), -1)
#define memmem(...) (abort(), (void *)0)
""")
        exe = scratch / "host-input.exe"
        cmd = pc_command(scratch) + [
            "-DUT3_ANDROID_APP", "-I" + str(jdk / "include"), "-I" + str(jdk / "include/win32"),
            str(ROOT / "tests/host_input_config_test.c"), str(ROOT / "tests/host_test_stubs.c"),
            str(ROOT / "android/host/cryo_config.c"), str(ROOT / "android/host/cryo_canvas.c"),
            "-o", str(exe)]
        subprocess.run(cmd, check=True)
        env = os.environ.copy()
        for key in ("CRYO_USERDATA_REDIRECT", "CRYO_POTATO"):
            env.pop(key, None)
        subprocess.run([exe, "fixture"], cwd=scratch, env=env, check=True)


if __name__ == "__main__":
    main()
