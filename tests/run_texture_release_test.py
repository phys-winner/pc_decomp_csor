"""Builds texture_cache_release_test.c with the NDK and runs it on the phone in /data/local/tmp/cryo_g186t (own files only), with the release and with CRYO_TEXPACK_RELEASE=0.
python tests/run_texture_release_test.py <adb serial>   (ANDROID_ADB_SERVER_PORT picks the adb server)"""
import subprocess, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent; OUT = ROOT / "build/tests"; OUT.mkdir(parents=True, exist_ok=True); D = "/data/local/tmp/cryo_g186t"
NDK = Path.home() / "AppData/Local/Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe"
exe = OUT / "texture_cache_release_test"
subprocess.run([str(NDK), "--target=aarch64-linux-android29", "-O2", "-Wall", "-Wextra", str(ROOT / "tests/texture_cache_release_test.c"), "-o", str(exe)], check=True)
adb = ["adb", "-s", sys.argv[1]]; sh = lambda c: subprocess.run(adb + ["shell", c], capture_output=True, text=True, timeout=60)
sh("mkdir -p %s/keep/Data %s/free/Data" % (D, D)); subprocess.run(adb + ["push", str(exe), D + "/t"], check=True, stdout=subprocess.DEVNULL, timeout=60)
code = 0
for mode, env in (("free", ""), ("keep", "CRYO_TEXPACK_RELEASE=0")):
    r = sh("cd %s && chmod 755 t && PORT_TEXTURE_CACHE_ROOT=%s/%s %s ./t %s" % (D, D, mode, env, mode)); print(r.stdout.strip(), r.stderr.strip()); code |= r.returncode
sh("rm -r %s" % D); sys.exit(code)
