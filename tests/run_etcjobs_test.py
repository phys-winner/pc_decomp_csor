"""PC test (zig): textures converted in stripes by several threads (android/render10/r10_etcjobs.h) are the same bytes as converted as a whole; both ways of CRYO_GLES_ETC_ASYNC."""
import os, re, subprocess, sys, tempfile
from pathlib import Path
R = Path(__file__).resolve().parents[1]; G = R / 'android/render10'
t = (G / 'r10_format.c').read_text(encoding='utf-8')
i = min(m.start() for m in re.finditer(r'(?m)^static[^\n;]*\b(bc_rgba|bc_colors|bc_alpha_palette)\(', t)); k = t.index('\n}\n', t.index('void r10_bc_decode(')) + 3
with tempfile.TemporaryDirectory(prefix='etcjobs') as d:
    c = Path(d) / 'bcdec.c'; exe = Path(d) / 'etcjobs_test.exe'
    c.write_text('#include <stdint.h>\n#include <string.h>\n#define CRYO_LS_SCOPE(a,b)\n' + t[i:k], encoding='utf-8')
    (Path(d) / 'sys').mkdir(); (Path(d) / 'sys/resource.h').write_text('')   # not on Windows, the test needs nothing of it
    subprocess.run(['zig', 'cc', '-std=gnu11', '-O2', '-Wall', '-Wno-unused-function', '-I%s' % G, '-I%s' % d, '-o', str(exe), str(R / 'tests/etcjobs_test.c'), str(G / 'r10_etc2.c'), str(c)], check=True)
    bad = 0
    for mode in ('1', '0', '1'):
        p = subprocess.run([str(exe)], env={**os.environ, 'CRYO_GLES_ETC_ASYNC': mode}, capture_output=True, text=True, timeout=120); print('async', mode, p.stdout.strip()); bad |= p.returncode
print('PASS' if not bad else 'FAIL'); sys.exit(bad)
