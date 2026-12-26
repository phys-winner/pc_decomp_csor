"""PC differential: complete original point lookup vs its real native build seam."""
import os
import argparse
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from load_point_scan_seam import insert, SEAM
from run_host_runtime_test import linux_path
from run_native_diff_test import extract


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--runtime-root', type=Path, default=ROOT)
    args = parser.parse_args()
    runtime = args.runtime_root.resolve()
    scratch = ROOT / ('build/native_load_point_scan_test' if runtime == ROOT else 'build/native_load_point_scan_external_test')
    scratch.mkdir(parents=True, exist_ok=True)
    header = (runtime / 'android/runtime/recomp_types.h').read_text()
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    assert header.count(guard) == 1
    (scratch / 'recomp_types.h').write_text(header.replace(guard, '/* PC scalar adapter. */'))
    body = extract((ROOT / 'generated/cryostasis/functions_0028.c').read_bytes(), 'sub_00408134').decode().replace('\r\n', '\n')
    candidate = insert(body.encode(), ROOT).decode()
    assert candidate.replace('int cryo_load_point_scan(void);\n', '', 1).replace(SEAM, '', 1) == body
    for token in ('_flag_a = (uint32_t)(MEM32(edx * 4 + 0x1B91F38))', 'edx = edx + 1;'):
        try:
            insert(body.replace(token, token+' + 1', 1).encode(), ROOT)
        except ValueError:
            pass
        else:
            raise AssertionError('seam accepted a changed preimage')
    oracle = body.replace('void sub_00408134(void)', 'void point_oracle(void)', 1)
    candidate = candidate.replace('void sub_00408134(void)', 'void sub_00408134__lifted(void)', 1)
    (scratch / 'lifted.c').write_text('#include "recomp_types.h"\n'+oracle+'\n'+candidate)
    wsl = ['wsl', '-d', 'Ubuntu-22.04', '--cd', '/tmp', '--'] if os.name == 'nt' else []
    for local in (False, True):
        exe = scratch / ('point_local' if local else 'point_global')
        cmd = ['gcc', '-std=gnu11', '-O2', '-fno-strict-aliasing', '-fwrapv', '-ffp-contract=off',
               '-DRECOMP_X87_WINDOW', '-DRECOMP_GENERATED_CODE', '-Wno-attributes',
               '-I'+linux_path(scratch), '-I'+linux_path(runtime/'android/native'), '-I'+linux_path(runtime/'android/runtime')]
        if local:
            cmd += ['-DRECOMP_LOCAL_REGS']
        cmd += [linux_path(p) for p in (scratch/'lifted.c', ROOT/'android/native/load_point_scan.c', runtime/'android/native/native_rt.c', ROOT/'tests/native_load_point_scan_test.c')]
        subprocess.run(wsl + cmd + ['-lm', '-o', linux_path(exe)], check=True)
        for mode, off, verify in [('on','',''), ('verify','','004DBD50'), ('verify-helper','','00408134'),
                                  ('off','0',''), ('body-off','004DBD50',''), ('thunk-off','00406E15','')]:
            subprocess.run(wsl + ['env','CRYO_NATIVE='+off,'CRYO_NATIVE_VERIFY='+verify,linux_path(exe),mode], check=True)


if __name__ == '__main__':
    main()
