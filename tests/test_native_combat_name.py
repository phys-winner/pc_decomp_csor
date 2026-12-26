"""Differential oracle: actual cached-name lift, complete state and write set."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
from run_native_diff_test import extract
from run_host_runtime_test import linux_path

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=ROOT)
    parser.add_argument('--runtime-root', type=Path, default=ROOT)
    args = parser.parse_args()
    runtime = args.runtime_root.resolve()
    source = args.source_root.resolve() / 'generated/cryostasis/functions_0025.c'
    identity = hashlib.sha256((str(source) + '|' + str(runtime)).encode()).hexdigest()[:12]
    scratch = ROOT / 'build/native_combat_name_test' / identity
    scratch.mkdir(parents=True, exist_ok=True)
    header = (runtime / 'android/runtime/recomp_types.h').read_text()
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    assert header.count(guard) == 1
    (scratch / 'recomp_types.h').write_text(header.replace(guard, '/* PC scalar backend. */'))
    body = extract(source.read_bytes(), 'sub_0040761C')
    print('oracle', source, 'sha256', hashlib.sha256(body).hexdigest(), flush=True)
    print('runtime', runtime, 'header sha256', hashlib.sha256(header.encode()).hexdigest(), flush=True)
    body = body.replace(b'void sub_0040761C(void)', b'void combat_name_oracle(void)', 1)
    (scratch / 'lifted.c').write_bytes(b'#include "recomp_types.h"\nvoid sub_0040293C(void);\n' + body)
    prefix = ['wsl', '-d', 'Ubuntu-22.04', '--cd', '/tmp', '--'] if os.name == 'nt' else []
    for local in (False, True):
        output = scratch / ('name_local_test' if local else 'name_test')
        command = ['gcc', '-std=gnu11', '-O2', '-fno-strict-aliasing', '-fwrapv', '-ffp-contract=off',
                   '-DRECOMP_X87_WINDOW', '-DRECOMP_GENERATED_CODE', '-Wno-attributes',
                   '-I' + linux_path(scratch), '-I' + linux_path(ROOT / 'android/native'),
                   '-I' + linux_path(runtime / 'android/runtime')]
        if local:
            command.append('-DRECOMP_LOCAL_REGS')
        command += [linux_path(x) for x in (scratch / 'lifted.c', ROOT / 'android/native/combat_name.c',
                    runtime / 'android/native/native_rt.c', ROOT / 'tests/native_combat_name_test.c')]
        subprocess.run(prefix + command + ['-lm', '-o', linux_path(output)], check=True)
        for mode in ('on', 'verify', 'off', 'partial'):
            native = '0' if mode == 'off' else ('0040761C' if mode == 'partial' else '')
            verify = '0040761C' if mode == 'verify' else ''
            subprocess.run(prefix + ['env', 'CRYO_NATIVE=' + native, 'CRYO_NATIVE_VERIFY=' + verify,
                                    linux_path(output), mode], check=True)


if __name__ == '__main__':
    main()
