"""Run the real native migrator on WSL ext4 with Android FUSE fault hooks; no adb."""
import os
from pathlib import Path
import subprocess
import sys

from run_host_runtime_test import linux_path

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build/p5fix-tests"
PREFIX = ["wsl", "-d", "Ubuntu-22.04", "--cd", "/tmp", "--"] if os.name == "nt" else []


def fixtures(binary):
    import errno
    import hashlib
    import tempfile

    def inventory(root):
        return {p.relative_to(root).as_posix(): (p.stat().st_size, hashlib.sha256(p.read_bytes()).hexdigest(), p.stat().st_mtime_ns)
                for p in root.rglob("*") if p.is_file()}

    def invoke(mode, code, old, new):
        p = subprocess.run([binary, mode, str(code), str(old), str(new)], capture_output=True, text=True)
        if p.stderr:
            print(p.stderr, end="", flush=True)
        return p

    with tempfile.TemporaryDirectory(prefix="p5fix-") as temp:
        base = Path(temp)
        modes = ("lock-open", "flock", "fcntl", "publication", "dir-fsync", "futimens", "utimensat", "all")
        for code in (errno.ENOSYS, errno.EINVAL, errno.EPERM, errno.EOPNOTSUPP, errno.EIO, errno.EINTR):
            for mode in modes:
                root = base / f"{mode}-{code}"
                old, new = root / "game/Data/Save", root / "userdata/Save"
                old.mkdir(parents=True)
                new.parent.mkdir(parents=True)
                for i in range(74):
                    p = old / f"slot{i % 5}" / f"save{i:02d}.sav"
                    p.parent.mkdir(exist_ok=True)
                    p.write_bytes(bytes([i]) * (80001 + i) if i else b"")
                    os.utime(p, ns=(1234567890000000000, 1234567890000000000))
                before = inventory(old)
                # All mode also runs without an openable filesystem lock file.
                p = invoke(mode, code, old, new)
                assert p.returncode == 0 and p.stdout.splitlines()[0] == str(new), (mode, code, p.stdout, p.stderr)
                assert p.stdout.splitlines()[1] == "74 0", p.stdout
                assert inventory(old) == before
                after = inventory(new)
                for name, value in before.items():
                    assert after[name][:2] == value[:2], name
                marker = new / ".migrated"
                assert marker.is_file() and len(marker.read_text().splitlines()) == 74
                marker_before = marker.read_bytes(), marker.stat().st_mtime_ns
                p = invoke(mode, code, old, new)
                assert p.returncode == 0 and p.stdout.splitlines()[0] == str(new) and p.stdout.splitlines()[1] == "0 0", p.stdout
                assert "renameat2=0 link=0" in p.stdout, p.stdout
                assert (marker.read_bytes(), marker.stat().st_mtime_ns) == marker_before
                assert inventory(old) == before
                print(f"PASS {mode} errno={code}: 74 hashes, retained legacy, marker-last, second run no copy", flush=True)

        for mode in ("crash", "conflict", "write", "file-fsync", "manifest-create", "threads"):
            root = base / mode
            old, new = root / "old", root / "new"
            old.mkdir(parents=True)
            new.mkdir()
            for i in range(74):
                (old / f"save{i:02d}.sav").write_bytes(bytes([i]) * 80000)
            before = inventory(old)
            if mode == "conflict":
                (new / "save00.sav").write_bytes(b"newer save must survive")
            if mode == "manifest-create":
                (new / ".manifest-XXXXXX").write_bytes(b"pre-existing destination must survive")
            p = invoke("all" if mode == "conflict" else mode, errno.ENOSYS, old, new)
            assert inventory(old) == before
            if mode == "crash":
                assert p.returncode == 77 and not (new / ".migrated").exists(), p.stdout
                assert any(new.glob("*.ud-*")), "crash did not leave a partial staging file"
                p = invoke("all", errno.ENOSYS, old, new)
                assert p.stdout.splitlines()[0] == str(new) and (new / ".migrated").is_file(), (p.stdout, p.stderr)
                for name, value in before.items():
                    assert inventory(new)[name][:2] == value[:2]
            elif mode == "threads":
                assert p.returncode == 0 and p.stdout.splitlines()[0] == str(new) and p.stdout.splitlines()[1] == "0 0", p.stdout
                for name, value in before.items():
                    assert inventory(new)[name][:2] == value[:2]
            elif mode == "conflict":
                assert p.stdout.splitlines()[0] == str(new) and p.stdout.splitlines()[1] == "73 1", p.stdout
                assert (new / "save00.sav").read_bytes() == b"newer save must survive"
                assert (new / ".migrated").is_file()
            else:
                assert p.stdout.splitlines()[0] == str(old) and not (new / ".migrated").exists(), p.stdout
                call = {"write": "write", "file-fsync": "fsync(file)", "manifest-create": "mkstemp(manifest)"}[mode]
                assert f"call={call}" in p.stderr and f"errno={errno.ENOSYS}" in p.stderr, p.stderr
                if mode == "manifest-create":
                    assert (new / ".manifest-XXXXXX").read_bytes() == b"pre-existing destination must survive"
            assert inventory(old) == before
            print(f"PASS {mode}: retained legacy, conflict/crash/required-error checks", flush=True)


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    binary = OUT / "migration"
    subprocess.run(PREFIX + ["gcc", "-std=gnu11", "-O2", "-g", "-I" + linux_path(ROOT / "android/host"),
                              linux_path(ROOT / "tests/p5fix_migration_test.c"), "-pthread", "-o", linux_path(binary)], check=True)
    subprocess.run(PREFIX + ["python3", linux_path(Path(__file__)), "--fixtures", linux_path(binary)], check=True)
    if os.name == "nt":
        import tempfile
        java = Path(os.environ.get("JAVA_HOME", "C:/Portable/jdk-24.0.1")) / "bin"
        subprocess.run([str(java / "javac.exe"), "--release", "8", "-d", str(OUT),
                        str(ROOT / "android/app/src/org/cryostasis/port/UserdataMigration.java"),
                        str(ROOT / "tests/P5fixJavaTest.java")], check=True)
        with tempfile.TemporaryDirectory(prefix="p5fix-java-") as temp:
            subprocess.run([str(java / "java.exe"), "-cp", str(OUT), "org.cryostasis.port.P5fixJavaTest", temp], check=True)
    print("PASS all p5fix regressions")


if __name__ == "__main__":
    if len(sys.argv) > 1 and sys.argv[1] == "--fixtures":
        fixtures(sys.argv[2])
    else:
        main()
