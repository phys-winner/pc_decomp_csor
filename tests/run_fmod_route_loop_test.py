"""Experimental whole channel copy/clear loop in sub_0A0287C8; no production seam."""
import json,os,re,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import gen_fmod_loopnat as g,x87_locals as x
from run_host_runtime_test import linux_path
out=ROOT/'build/test-tmp/cryo28/loopnat/route' if os.name=='nt' else ROOT/'build/loopnat-route'
out.mkdir(parents=True,exist_ok=True)
name='sub_0A0287C8';start,end=0xa028aef,0xa028b31
full,region,proof,count=g.prove(name,'functions_0010.c',start,end)
kernel,meta=g.kernel(name,'functions_0010.c',start,end,'route_kernel')
assert proof['c']==proof['p']==0
info=json.loads((ROOT/'build/x87/x87.json').read_text())[name]
local=x.transform_function(name,full[full.index('{')+1:].encode(),info).decode()
declarations=re.search(r'    double _x87s[^\n]+',local)[0]
r=local[local.index(f'L_{start:08X}:'):local.index(f'L_{end:08X}:')]
(out/'baseline.inc').write_text('static __attribute__((noinline)) void baseline(void) {uint32_t _flag_k=g_flag_k,_flag_a=g_flag_a,_flag_b=g_flag_b,_cf=g_flag_cf;\n'+declarations+'\n'+r+'\nRECOMP_FLAGS_OUT();return;\n}\n')
assert (ROOT/'android/host/cryo_fmod_routeloop.inc').read_text()==g.production_route()
(out/'kernel.inc').write_text(g.production_route())
header=(ROOT/'android/runtime/recomp_types.h').read_text()
guard='#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert header.count(guard)==1
(out/'recomp_types.h').write_text(header.replace(guard,'/* PC adapter */'))
source=(ROOT/'tests/fmod_loopnat_test.c').read_text()
(out/'state.inc').write_text(source[:source.index('#include "baseline.inc"')]+source[source.index('#define SIZE'):source.index('static void setup(')])
(out/'test.c').write_text((ROOT/'tests/fmod_route_loop_test.c').read_text())
print('route closed CFG',meta,flush=True)
prefix=['wsl','-d','Ubuntu-22.04','--cd','/tmp','--'] if os.name=='nt' else []
flags=['-std=gnu11','-O2','-fno-strict-aliasing','-fwrapv','-ffp-contract=off','-fno-math-errno','-DRECOMP_X87_WINDOW','-DRECOMP_GENERATED_CODE','-Wno-attributes']
if '--protocol' in sys.argv:flags+=['-DRECOMP_PROTOCOL_CHECK']
subprocess.run(prefix+['gcc']+flags+['-I'+linux_path(out),linux_path(out/'test.c'),'-lm','-o',linux_path(out/'test')],check=True)
subprocess.run(prefix+[linux_path(out/'test')],check=True)
