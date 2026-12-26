"""PC full-function differential and timing of FMOD channel gain batches."""
import os
import re
import struct
import subprocess
import sys
from pathlib import Path
from run_host_runtime_test import linux_path

ROOT = Path(__file__).resolve().parents[1]
scratch = ROOT / 'build/gainmix-test'
scratch.mkdir(parents=True, exist_ok=True)
header = (ROOT / 'android/runtime/recomp_types.h').read_text()
guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert header.count(guard) == 1
(scratch / 'recomp_types.h').write_text(header.replace(guard, '/* PC scalar runtime adapter */'))
functions = {}
localized = '--x87-locals' in sys.argv
source_dirs = [ROOT / 'generated/fmodex']
if localized:
    source_dirs.append(ROOT / 'build/android/x87src/fmodex')
for path in [p for d in source_dirs for p in d.glob('functions_*.c')]:
    raw = path.read_text()
    starts = list(re.finditer(r'^void (sub_[0-9A-F]+)\(void\) \{', raw, re.M))
    for i, match in enumerate(starts):
        functions[match[1]] = raw[match.start():starts[i+1].start() if i+1 < len(starts) else len(raw)]
pending = ['sub_0A02352E']
needed = set()
while pending:
    name = pending.pop()
    if name in needed:
        continue
    needed.add(name)
    pending.extend(set(re.findall(r'RECOMP_CALL\((\w+)\)', functions[name])) - needed)
sys.path.insert(0, str(ROOT / 'tools'))
import fmod_seams
body = functions['sub_0A02352E']
if localized:
    assert 'X87_SET(' in body, 'Build current production x87 copies before this check'
original = body
seams = [s for s in fmod_seams.SEAMS if s.name.startswith('steady gain batch')]
assert len(seams) == 8
for seam in seams:
    assert original.count(seam.replacement) == 1
    original = original.replace(seam.replacement, seam.original)
helpers = ''.join(functions[n] for n in sorted(needed) if n != 'sub_0A02352E')
declarations = ''.join(f'void {n}(void);\n' for n in sorted(needed))
(scratch / 'bodies.inc').write_text(declarations + helpers + original.replace('sub_0A02352E', 'lifted') + body.replace('sub_0A02352E', 'native'))
# Map the actual rebased PE image, including constants used by SIMD helpers.
pe = (ROOT / 'generated/input/fmodex.dll').read_bytes()
o = struct.unpack_from('<I', pe, 0x3c)[0]
count = struct.unpack_from('<H', pe, o+6)[0]
opt = struct.unpack_from('<H', pe, o+20)[0]
size = struct.unpack_from('<I', pe, o+24+56)[0]
image = bytearray(size)
for i in range(count):
    section = o+24+opt+40*i
    _, va, length, offset = struct.unpack_from('<IIII', pe, section+8)
    image[va:va+length] = pe[offset:offset+length]
(scratch / 'image.bin').write_bytes(image)
prefix = ['wsl', '-d', 'Ubuntu-22.04', '--cd', '/tmp', '--'] if os.name == 'nt' else []
command = ['gcc', '-std=gnu11', '-g', '-O2', '-fno-strict-aliasing', '-fwrapv', '-ffp-contract=off', '-DRECOMP_GENERATED_CODE', '-Wno-attributes', '-I'+linux_path(scratch), linux_path(ROOT / 'tests/fmod_gainmix_test.c'), '-lm', '-o', linux_path(scratch / 'test')]
print('Baseline: ' + ('production x87 locals' if localized else 'original lifted'), flush=True)
subprocess.run(prefix + command, check=True)
subprocess.run(prefix + [linux_path(scratch / 'test'), linux_path(scratch / 'image.bin')], check=True)
