"""Builds heap_trim_test.c with the NDK and runs it on the phone in /data/local/tmp/cryo_g186h (own files only), with the release of free pages and with CRYO_HEAP_TRIM=0.
python tests/run_heap_trim_test.py <adb serial>   (ANDROID_ADB_SERVER_PORT picks the adb server)"""
import subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent; OUT = ROOT / "build/tests"; OUT.mkdir(parents=True, exist_ok=True); D = "/data/local/tmp/cryo_g186h"
NDK = Path.home() / "AppData/Local/Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
exe = OUT / "heap_trim_test"
subprocess.run([str(NDK), "--target=aarch64-linux-android29", "-O2", "-Wall", "-I" + str(ROOT / "android/runtime"), "-I" + str(ROOT / "android/host"), "-std=gnu11", "-fno-strict-aliasing", "-fwrapv", "-DRECOMP_X87_WINDOW", "-Wno-unused-but-set-variable", "-Wno-unused-function", "-Wno-unused-parameter", "-Wno-sign-compare", str(ROOT / "tests/heap_trim_test.c"), "-o", str(exe)], check=True)
adb = ["adb", "-s", sys.argv[1]]; sh = lambda c: subprocess.run(adb + ["shell", c], capture_output=True, text=True, timeout=60)
sh("mkdir -p %s" % D); subprocess.run(adb + ["push", str(exe), D + "/t"], check=True, stdout=subprocess.DEVNULL, timeout=60)
code = 0
for mode, env in (("trim", "CRYO_HEAP_STATS=1"), ("keep", "CRYO_HEAP_TRIM=0")):
    r = sh("cd %s && chmod 755 t && %s ./t %s" % (D, env, mode)); print(r.stdout.strip(), r.stderr.strip()); code |= r.returncode
sh("rm -r %s" % D); sys.exit(code)
