"""Compile baseline/current/BioShock TouchLayout classes and render their phone geometry."""
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CURRENT = ROOT / "android/app/src/org/cryostasis/port/TouchLayout.java"
BIOSHOCK = ROOT / ("reference/bioshock/android/app/src/org/bioshock/port/TouchLayout.java")


def main():
    javac, java = shutil.which("javac"), shutil.which("java")
    if not javac or not java:
        raise SystemExit("javac and java are required")
    out = Path(__import__("sys").argv[1]) if len(__import__("sys").argv) > 1 else ROOT / "build/layout.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    baseline = subprocess.run(["git", "show", "HEAD:android/app/src/org/cryostasis/port/TouchLayout.java"],
                              cwd=ROOT, check=True, capture_output=True, text=True).stdout
    bio = BIOSHOCK.read_text(encoding="utf-8")
    with tempfile.TemporaryDirectory(prefix="cryo-layout-preview-") as temp:
        tmp = Path(temp)
        old = tmp / "OldTouchLayout.java"
        ref = tmp / "BioTouchLayout.java"
        old.write_text(baseline.replace("package org.cryostasis.port;", "package org.cryostasis.oldport;"), encoding="utf-8")
        ref.write_text(bio.replace("package org.bioshock.port;", "package org.bioshock.refport;"), encoding="utf-8")
        classes = tmp / "classes"
        classes.mkdir()
        subprocess.run([javac, "--release", "8", "-encoding", "UTF-8", "-d", str(classes),
                        str(old), str(CURRENT), str(ref), str(ROOT / "tests/TouchLayoutPreview.java")], check=True)
        try:
            result = subprocess.run([java, "-Djava.awt.headless=true", "-cp", str(classes),
                                     "TouchLayoutPreview", str(out)], check=True, text=True, capture_output=True)
        except subprocess.CalledProcessError as error:
            print(error.stdout or "", end="");print(error.stderr or "", end="", file=__import__("sys").stderr)
            raise
        print(result.stdout, end="")
        if result.stderr:
            print(result.stderr, end="", file=__import__("sys").stderr)
    print(f"Wrote {out} (3 x 800 px panels, rendered via compiled TouchLayout classes)")


if __name__ == "__main__":
    main()
