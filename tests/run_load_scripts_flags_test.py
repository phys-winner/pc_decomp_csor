"""PC regression test for the LoadScripts material flag preservation port."""
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True

ROOT = Path(__file__).resolve().parents[1]
GUARD = ('#if defined(_MSC_VER) || !defined(__aarch64__)\n'
         '#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n'
         '#endif')


def linux_path(path):
    path = Path(path).resolve()
    if os.name != 'nt':
        return str(path)
    if path.drive.lower() == 'd:' and Path('C:/disk_d').is_dir():
        path = Path('C:/disk_d') / path.relative_to(path.anchor)
    return '/mnt/' + path.drive[0].lower() + '/' + path.as_posix()[3:]


def main():
    scratch = ROOT / 'build/load_scripts_flags_test'
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT / 'android/runtime/recomp_types.h').read_text(encoding='utf-8')
    if header.count(GUARD) != 1:
        raise RuntimeError('runtime platform guard changed; review the PC test adapter')
    (scratch / 'recomp_types.h').write_text(header.replace(GUARD, '/* PC test: scalar backend. */'), encoding='utf-8')

    prefix = ['wsl', '-d', 'Ubuntu-22.04', '--cd', '/tmp', '--'] if os.name == 'nt' else []
    output = scratch / 'load_scripts_flags_test'
    command = [
        'gcc', '-std=gnu11', '-O2', '-fno-strict-aliasing', '-fwrapv',
        '-DRECOMP_X87_WINDOW', '-Wno-attributes',
        '-I' + linux_path(scratch),
        '-I' + linux_path(ROOT / 'android/native'),
        '-I' + linux_path(ROOT / 'android/runtime'),
        linux_path(ROOT / 'android/native/load_scripts.c'),
        linux_path(ROOT / 'tests/load_scripts_flags_test.c'),
        '-o', linux_path(output),
    ]
    subprocess.run(prefix + command, check=True, cwd=scratch)
    subprocess.run(prefix + [linux_path(output)], check=True, cwd=scratch)


if __name__ == '__main__':
    main()
