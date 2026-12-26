"""Experimental whole nested Huffman decode loop, with actual FMOD codebooks."""
import json,os,re,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import gen_fmod_loopnat as g,x87_locals as x
from run_host_runtime_test import linux_path
out=ROOT/'build/test-tmp/cryo28/loopnat/decode' if os.name=='nt' else ROOT/'build/loopnat-decode'
out.mkdir(parents=True,exist_ok=True)
name='sub_0A0506B0';start,end=0xa0507cb,0xa050a83
full,region,proof,count=g.prove(name,'functions_0016.c',start,end)
assert proof['c']==proof['p']==1
kernel,meta=g.kernel(name,'functions_0016.c',start,end,'decode_kernel')
assert (ROOT/'android/host/cryo_fmod_decodeloop.inc').read_text()==g.production_decode()
(out/'kernel.inc').write_text(g.production_decode())
info=json.loads((ROOT/'build/x87/x87.json').read_text())[name]
local=x.transform_function(name,full[full.index('{')+1:].encode(),info).decode()
declarations=re.search(r'    double _x87s[^\n]+',local)[0]
r=local[local.index(f'L_{start:08X}:'):local.index(f'L_{end:08X}:')]
baseline='static __attribute__((noinline)) void baseline(void) {uint32_t _flag_k=g_flag_k,_flag_a=g_flag_a,_flag_b=g_flag_b,_cf=g_flag_cf;\n'+declarations+'\nX87_GPOP(_x87s0,_x87i0);\n'+r+'\nX87_GPUSH(_x87s0,_x87i0);RECOMP_FLAGS_OUT();return;\n}\n'
from fmod_loopnat_regions import decode_seam
seamed=full.replace(*decode_seam())
translated=x.transform_function(name,seamed[seamed.index('{')+1:].encode(),info).decode()
seamstart=translated.index('    { extern int void_cryo_fmod_decodeloop')
candidate_region=translated[seamstart:translated.index(f'L_{end:08X}:')]
assert 'X87_GPUSH(_x87s0,_x87i0)' in candidate_region and 'X87_SET(' in candidate_region
candidate='static __attribute__((noinline)) void candidate(void) {uint32_t _flag_k=g_flag_k,_flag_a=g_flag_a,_flag_b=g_flag_b,_cf=g_flag_cf;\n'+declarations+'\nX87_GPOP(_x87s0,_x87i0);\n'+candidate_region+f'\nL_{end:08X}:\nX87_GPUSH(_x87s0,_x87i0);RECOMP_FLAGS_OUT();return;\n}}\n'
(out/'baseline.inc').write_text(baseline+candidate)
header=(ROOT/'android/runtime/recomp_types.h').read_text()
guard='#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert header.count(guard)==1
(out/'recomp_types.h').write_text(header.replace(guard,'/* PC adapter */'))
im=x.Image(ROOT/'generated/input/fmodex.dll');(out/'image.bin').write_bytes(im.data)
# Shared PC state/snapshot code, with no test main or gain-specific setup.
source=(ROOT/'tests/fmod_loopnat_test.c').read_text()
common=source[:source.index('#include "baseline.inc"')]
common+=source[source.index('#define SIZE'):source.index('static void setup(')]
(out/'state.inc').write_text(common)
test=(ROOT/'tests/fmod_decode_loop_test.c').read_text().replace('IMAGE_PATH',linux_path(out/'image.bin')).replace('IMAGE_SIZE',str(len(im.data)))
(out/'test.c').write_text(test)
print('decode closed CFG',meta,flush=True)
prefix=['wsl','-d','Ubuntu-22.04','--cd','/tmp','--'] if os.name=='nt' else []
flags=['-std=gnu11','-O2','-fno-strict-aliasing','-fwrapv','-ffp-contract=off','-fno-math-errno','-DRECOMP_X87_WINDOW','-DRECOMP_GENERATED_CODE','-Wno-attributes']
if '--protocol' in sys.argv:flags+=['-DRECOMP_PROTOCOL_CHECK']
subprocess.run(prefix+['gcc']+flags+['-I'+linux_path(out),linux_path(out/'test.c'),'-lm','-o',linux_path(out/'test')],check=True)
subprocess.run(prefix+[linux_path(out/'test')],check=True)
