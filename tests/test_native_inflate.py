"""Run staged production inflate against the actual extracted D3DX9 lift.

Run from the project root. Only relay-local work products are written.
No device, production tree changes, downloads, or full build are required.
"""
import os
from pathlib import Path
import re
import struct
import subprocess
import sys

sys.dont_write_bytecode = True  # Never write caches under the production tests/.

HERE = Path(__file__).resolve().parent
STAGE = HERE.parent
ROOT = next(p for p in (STAGE, *STAGE.parents) if (p / 'WORKER_BRIEF.md').is_file())
sys.path.insert(0, str(ROOT / 'tests'))
from run_native_diff_test import extract
from run_host_runtime_test import linux_path

TARGETS = ['302F438A', '302F42A6', '302F43A8', '302F4260', '302F4217']


def main():
    work = ROOT / 'build/test-tmp/inflate'
    work.mkdir(parents=True, exist_ok=True)
    header = (ROOT / 'android/runtime/recomp_types.h').read_text()
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    assert header.count(guard) == 1
    (work / 'recomp_types.h').write_text(header.replace(guard, '/* PC scalar test backend. */'))
    text = (ROOT / 'generated/d3dx9/functions_0031.c').read_bytes()
    stubs = {'sub_302F60F4', 'sub_302F6119', 'sub_30368180'}
    bodies = {}
    pending = ['sub_' + x for x in TARGETS] + ['sub_302F5FD9']
    while pending:
        name = pending.pop()
        if name in bodies or name in stubs:
            continue
        body = extract(text, name)
        bodies[name] = body
        pending += [x.decode() for x in re.findall(rb'RECOMP_CALL\((sub_[0-9A-F]{8})\)', body)]
    print('Extracted lifted dependency closure:', ', '.join(sorted(bodies)), flush=True)
    declarations = ''.join('void ' + x + '(void);\n' for x in sorted(set(bodies) | stubs))
    parts = [b'#include "recomp_types.h"\n', declarations.encode()]
    for name, body in sorted(bodies.items()):
        if name[4:] in TARGETS:
            # Match prepare_native_overrides: rename the definition only.
            parts.append(body.replace(('void ' + name + '(void)').encode(),
                                      ('void ' + name + '__lifted(void)').encode(), 1))
            # An independent oracle keeps nested family calls lifted as well.
            for target in TARGETS:
                body = body.replace(('sub_' + target).encode(), ('sub_' + target + '__oracle').encode())
        parts.append(body)
    parts.insert(1, ''.join('void sub_' + x + suffix + '(void);\n' for x in TARGETS for suffix in ('__lifted', '__oracle')).encode())
    (work / 'lifted.c').write_bytes(b'\n'.join(parts))
    # Map the real rebased image, including jump tables, checksums and messages.
    image = (ROOT / 'generated/input/D3DX9_39.dll').read_bytes()
    pe = struct.unpack_from('<I', image, 60)[0]
    opt = pe + 24
    size = struct.unpack_from('<I', image, opt + 56)[0]
    imagebase = struct.unpack_from('<I', image, opt + 28)[0]
    assert imagebase == 0x30000000
    mapped = bytearray(size)
    mapped[:struct.unpack_from('<I', image, opt + 60)[0]] = image[:struct.unpack_from('<I', image, opt + 60)[0]]
    sec = opt + struct.unpack_from('<H', image, pe + 20)[0]
    for i in range(struct.unpack_from('<H', image, pe + 6)[0]):
        _, _, rva, n, off = struct.unpack_from('<8sIIII', image, sec + i * 40)
        mapped[rva:rva+n] = image[off:off+n]
    (work / 'image.bin').write_bytes(mapped)
    corpus = Path(os.environ.get('CRYO_TEST_GAME_DATA', 'C:/Games/Cryostasis')) / 'config.cfg'
    raw_corpus = corpus.read_bytes() if corpus.is_file() else image[:8192]
    print('Real-input corpus:', str(corpus) if corpus.is_file() else 'D3DX9_39.dll bytes', len(raw_corpus), 'bytes', flush=True)
    (work / 'corpus.bin').write_bytes(raw_corpus)
    prefix = ['wsl', '-d', os.environ.get('CRYO_TEST_WSL_DISTRO', 'Ubuntu-22.04'), '--cd', '/tmp', '--'] if os.name == 'nt' else []
    native = STAGE / 'android/native'
    sources = [work / 'lifted.c', native / 'zlib_inflate.c', HERE / 'native_inflate_test.c']
    sources += sorted(native.glob('zlib114_*.c'))
    command = ['gcc', '-std=gnu11', '-O2', '-fno-strict-aliasing', '-fwrapv',
               '-ffp-contract=off', '-fno-math-errno', '-DRECOMP_X87_WINDOW',
               '-DRECOMP_GENERATED_CODE', '-DCRYO_NATIVE_INFLATE_TEST', '-Wno-attributes', '-Wno-unused-function',
               '-I' + linux_path(work), '-I' + linux_path(native),
               '-I' + linux_path(ROOT / 'android/native'), '-I' + linux_path(ROOT / 'android/runtime')]
    output = work / 'native_inflate_test'
    command += [linux_path(x) for x in sources] + ['-lm', '-lz', '-o', linux_path(output)]
    subprocess.run(prefix + command, check=True, cwd=ROOT)
    for mode in ('on', 'verify', 'off', 'partial'):
        subprocess.run(prefix + [linux_path(output), linux_path(work / 'image.bin'), mode, linux_path(work / 'corpus.bin')], check=True, cwd=ROOT)


if __name__ == '__main__':
    main()
