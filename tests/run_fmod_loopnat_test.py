"""PC closed-loop differential and production-localized timing. No source edits."""
import argparse,json,os,re,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import gen_fmod_loopnat as g
import x87_locals as x
from run_host_runtime_test import linux_path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--scratch',type=Path,default=ROOT/'build/test-tmp/cryo28/loopnat/test')
p.add_argument('--generate-only',action='store_true')
p.add_argument('--protocol',action='store_true')
a=p.parse_args();out=a.scratch.resolve();out.mkdir(parents=True,exist_ok=True)
header=(ROOT/'android/runtime/recomp_types.h').read_text()
guard='#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert header.count(guard)==1
(out/'recomp_types.h').write_text(header.replace(guard,'/* PC adapter */'))
info=json.loads((ROOT/'build/x87/x87.json').read_text())
baseline=[];kernels=[]
for i,(start,end) in enumerate(g.GAIN):
    full,region,proof,count=g.prove('sub_0A02352E','functions_0010.c',start,end)
    local=x.transform_function('sub_0A02352E',full[full.index('{')+1:].encode(),info['sub_0A02352E']).decode()
    declarations=re.search(r'    double _x87s[^\n]+',local)[0]
    r=local[local.index(f'L_{start:08X}:'):local.index(f'L_{end:08X}:')]
    baseline.append(f'static __attribute__((noinline)) void baseline_{i}(void) {{ uint32_t _flag_k=g_flag_k,_flag_a=g_flag_a,_flag_b=g_flag_b,_cf=g_flag_cf;\n'+declarations+'\n'+r+'\nRECOMP_FLAGS_OUT();return;\n}\n')
    kernel,meta=g.kernel('sub_0A02352E','functions_0010.c',start,end,f'gainloop_{i}')
    if i not in {p for p,_,_ in g.SHIPPED_GAIN}:kernels.append(kernel)
(out/'baseline.inc').write_text('\n'.join(baseline))
assert (ROOT/'android/host/cryo_fmod_gainloop.inc').read_text()==g.production()
(out/'kernel.inc').write_text(g.production()+'\n'.join(kernels))
(out/'test.c').write_text((ROOT/'tests/fmod_loopnat_test.c').read_text())
if a.generate_only:sys.exit(0)
prefix=['wsl','-d','Ubuntu-22.04','--cd','/tmp','--'] if os.name=='nt' else []
flags=['-std=gnu11','-O2','-fno-strict-aliasing','-fwrapv','-ffp-contract=off','-fno-math-errno','-DRECOMP_X87_WINDOW','-DRECOMP_GENERATED_CODE','-Wno-attributes']
if a.protocol:flags+=['-DRECOMP_PROTOCOL_CHECK']
subprocess.run(prefix+['gcc']+flags+['-I'+linux_path(out),linux_path(out/'test.c'),'-lm','-o',linux_path(out/'test')],check=True)
subprocess.run(prefix+[linux_path(out/'test')],check=True)
