"""Compile the actual lifted strstr as an independent PC differential oracle."""
import os
from pathlib import Path
import subprocess
import sys
sys.dont_write_bytecode = True
from run_native_diff_test import extract
from run_host_runtime_test import linux_path
ROOT = Path(__file__).resolve().parents[1]

def main():
    scratch = ROOT/'build/native_strstr_test'
    scratch.mkdir(parents=True, exist_ok=True)
    header = (ROOT/'android/runtime/recomp_types.h').read_text()
    guard = '#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
    assert header.count(guard) == 1
    (scratch/'recomp_types.h').write_text(header.replace(guard, '/* PC scalar backend. */'))
    body = extract((ROOT/'generated/cryostasis/functions_0068.c').read_bytes(), 'sub_0060E610')
    body = body.replace(b'void sub_0060E610(void)', b'void strstr_oracle(void)', 1)
    (scratch/'lifted.c').write_bytes(b'#include "recomp_types.h"\n'+body)
    prefix = ['wsl','-d','Ubuntu-22.04','--cd','/tmp','--'] if os.name == 'nt' else []
    output = scratch/'strstr_test'
    command = ['gcc','-std=gnu11','-O2','-fno-strict-aliasing','-fwrapv','-ffp-contract=off',
               '-DRECOMP_X87_WINDOW','-DRECOMP_GENERATED_CODE','-Wno-attributes',
               '-I'+linux_path(scratch),'-I'+linux_path(ROOT/'android/native'),
               '-I'+linux_path(ROOT/'android/runtime')]
    command += [linux_path(x) for x in (scratch/'lifted.c',ROOT/'android/native/strstr.c',ROOT/'android/native/native_rt.c',ROOT/'tests/native_strstr_test.c')]
    subprocess.run(prefix+command+['-lm','-o',linux_path(output)],check=True)
    # The modes are independent processes: run them side by side, report every one.
    runs = []
    for mode in ('on','verify','off','partial'):
        env = os.environ.copy()
        native = '0' if mode=='off' else ('0060E610' if mode=='partial' else '')
        verify = '0060E610' if mode=='verify' else ''
        # env is set inside WSL so the runtime sees these exact switches.
        runs.append((mode, subprocess.Popen(prefix+['env','CRYO_NATIVE='+native,'CRYO_NATIVE_VERIFY='+verify,linux_path(output),mode],env=env,
            stdout=subprocess.PIPE,stderr=subprocess.STDOUT)))
    failed = []
    for mode, run in runs:
        print(run.communicate()[0].decode(errors='replace').strip(), flush=True)
        if run.returncode:
            failed.append(mode)
    if failed:
        sys.exit('FAILED modes: '+' '.join(failed))

if __name__ == '__main__':
    main()
