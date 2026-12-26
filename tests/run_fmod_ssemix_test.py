"""PC-only full lifted stereo-resampler differential and -O2 timing."""
import os, struct, subprocess
from pathlib import Path
from run_host_runtime_test import linux_path
ROOT=Path(__file__).resolve().parents[1]
scratch=ROOT/'build/ssemix-test'
scratch.mkdir(parents=True,exist_ok=True)
h=(ROOT/'android/runtime/recomp_types.h').read_text()
guard='#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert h.count(guard)==1
(scratch/'recomp_types.h').write_text(h.replace(guard,'/* PC scalar runtime adapter */'))
raw=(ROOT/'generated/fmodex/functions_0027.c').read_text()
body=raw[raw.index('void sub_0A081614(void) {'):raw.index('void sub_0A081C2A(void) {')]
import sys
sys.path.insert(0,str(ROOT/'tools'))
import fmod_seams
seam=next(s for s in fmod_seams.SEAMS if 'interpolation batch' in s.name)
assert body.count(seam.replacement)==1
original=body.replace(seam.replacement,seam.original).replace('sub_0A081614','lifted')
(scratch/'bodies.inc').write_text(original+body.replace('sub_0A081614','native'))
# Read the actual rebased PE constants by section RVA, never modify the image.
pe=(ROOT/'generated/input/fmodex.dll').read_bytes()
o=struct.unpack_from('<I',pe,0x3c)[0]
count=struct.unpack_from('<H',pe,o+6)[0]; opt=struct.unpack_from('<H',pe,o+20)[0]
base=struct.unpack_from('<I',pe,o+24+28)[0]
rva=0x0A081400-base
for i in range(count):
 sec=o+24+opt+40*i
 vs,va,size,off=struct.unpack_from('<IIII',pe,sec+8)
 if va<=rva<va+max(vs,size):
  table=pe[off+rva-va:off+rva-va+48];break
else: raise RuntimeError('constant table not found')
(scratch/'tables.inc').write_text('static const unsigned char tables[]={'+','.join(str(x) for x in table)+'};')
prefix=['wsl','-d','Ubuntu-22.04','--cd','/tmp','--'] if os.name=='nt' else []
cmd=['gcc','-std=gnu11','-O2','-fno-strict-aliasing','-fwrapv','-ffp-contract=off','-DRECOMP_GENERATED_CODE','-Wno-attributes','-I'+linux_path(scratch),'-I'+linux_path(ROOT/'android/host'),linux_path(ROOT/'tests/fmod_ssemix_test.c'),'-lm','-o',linux_path(scratch/'test')]
subprocess.run(prefix+cmd,check=True)
subprocess.run(prefix+[linux_path(scratch/'test')],check=True)
