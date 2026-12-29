"""Build and run real input.c binding tests natively on Windows (no WSL)."""
import os
from pathlib import Path
import subprocess
import tempfile
import shutil
import time

ROOT = Path(__file__).resolve().parents[1]
ZIG = os.environ.get('ZIG') or shutil.which('zig') or 'zig'

def pc_command(scratch):
    header = (ROOT / 'android/runtime/recomp_types.h').read_text(encoding='utf-8')
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    if header.count(guard) != 1:
        raise RuntimeError('Runtime guard changed; review scalar PC adapter')
    (scratch / 'recomp_types.h').write_text(header.replace(guard, '/* PC scalar test adapter. */'), encoding='utf-8')
    shutil.copyfile(ROOT / 'android/runtime/instruction_math.h', scratch / 'instruction_math.h')
    return [str(ZIG), 'cc', '-target', 'x86_64-windows-gnu', '-std=gnu11', '-O1',
           '-fno-strict-aliasing', '-fwrapv', '-ffp-contract=off', '-DRECOMP_X87_WINDOW',
           '-ffunction-sections', '-fdata-sections', '-Wno-attributes', '-pthread',
           '-I' + str(scratch), '-I' + str(ROOT / 'android/host'),
           '-I' + str(ROOT / 'android/runtime'), '-Wl,--gc-sections']

def main():
    start = time.monotonic()
    with tempfile.TemporaryDirectory(prefix='cryo-bindings-') as tmp:
        scratch = Path(tmp)
        exe = scratch / 'bindings.exe'
        cmd = pc_command(scratch) + [str(ROOT / 'tests/host_bindings_touch_test.c'), '-o', str(exe)]
        subprocess.run(cmd, check=True, timeout= max(1, 55 - (time.monotonic()-start)))
        result = subprocess.run([str(exe)], timeout=max(1, 58-(time.monotonic()-start)))
        print(f'Elapsed: {time.monotonic()-start:.2f}s')
        return result.returncode

if __name__ == '__main__':
    raise SystemExit(main())


