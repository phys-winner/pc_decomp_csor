"""Production whole-loop reverb differential; never edits production sources.

Default: finite/denormal differential plus timings. --exceptional reproduces
the accepted exceptional-state NaN payload difference (expected exit 1).
--arm64 also builds an isolated Android benchmark, without using build scripts.
"""
import sys,re,json,os,subprocess,argparse
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import x87_locals as x, fmod_seams as fs
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--exceptional',action='store_true')
parser.add_argument('--arm64',action='store_true')
parser.add_argument('--generate-only',action='store_true')
parser.add_argument('--scratch',type=Path,default=ROOT/'build/test-tmp/cryo28/revfull' if os.name=='nt' else ROOT/'build/revfull-test')
args=parser.parse_args()
out=args.scratch.resolve();out.mkdir(parents=True,exist_ok=True)
raw=(ROOT/'generated/fmodex/functions_0009.c').read_text()
full=raw[raw.index('void sub_0A020CE9'):raw.index('void sub_0A021838')]
plain=full
for s in fs.SEAMS:
 if s.filename=='functions_0009.c':
  assert plain.count(s.replacement)==1
  plain=plain.replace(s.replacement,s.original)
region=plain[plain.index('L_0A02104F:'):plain.index('L_0A021831:')]
# Decode the exact original bytes; prove a closed CFG and consistent stack depth.
import capstone
im=x.Image(ROOT/'generated/input/fmodex.dll')
md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32);md.detail=True
ins=list(md.disasm(im.data[0x0A02104F-im.base:0x0A021831-im.base],0x0A02104F))
dec={i.address:x.classify(i) for i in ins}
depth={ins[0].address:0};work=[ins[0].address];delta={}
while work:
 a=work.pop();d=dec[a];e=x.x87_effect(d);assert e is not None
 delta[a]=e[0];after=depth[a]+e[0];assert after>=0
 assert d.kind not in ('call','icall','ijmp','ret')
 nxt=([d.target] if d.kind=='jmp' else [a+d.size]+([d.target] if d.kind=='jcc' else []))
 for b in nxt:
  if b==0x0A021831: assert after==0;continue
  assert b in dec,(hex(a),hex(b))
  if b in depth:assert depth[b]==after,(hex(b),depth[b],after)
  else:depth[b]=after;work.append(b)
assert len(depth)==len(ins)
info=dict(c=0,p=0,depth={f'{a:08X}':v for a,v in depth.items()},delta={f'{a:08X}':v for a,v in delta.items()},calls={})
body='\n RECOMP_REGS_LOCALS\n RECOMP_ENTER(0);\n'+region+'\n return;\n}\n'
translated=x.transform_function('sub_0A020CE9',body.encode(),info).decode()
translated=translated.replace('RECOMP_REGS_LOCALS','').replace('RECOMP_ENTER(0);','').replace('X87_CHECK_ENTER();','').replace('RECOMP_BACKEDGE();','')
regs='eax ecx edx ebx esp esi edi ebp'.split()
for r in regs:translated=re.sub(r'\b'+r+r'\b','n_'+r,translated)
translated=translated.replace('_fpu_cmp','n_cmp')
translated=re.sub(r'(X87_SET\([^,]+, [^,]+, )\((\*\(float\*\)&MEM32\(.*?\))\)(\);)',r'\1(revfull_widen(\2))\3',translated)
translated=translated.replace('return;', 'r[0]=n_eax; r[1]=n_ecx; r[2]=n_edx; r[3]=n_ebx; r[4]=n_esp; r[5]=n_esi; r[6]=n_edi; r[7]=n_ebp; r[8]=_flag_k; r[9]=_flag_a; r[10]=_flag_b; r[11]=_cf; void_fpu_cmp=n_cmp; return;')
from gen_fmod_revfull import generate
production=ROOT/'android/host/cryo_fmod_revfull.inc'
assert production.read_text()==generate(), 'production include drift'
(out/'kernel.inc').write_text(production.read_text())
(out/'region.inc').write_text(region)
(out/'plain.c').write_text(plain)
(out/'info.json').write_text(json.dumps(info))
print('region instructions',len(ins),'maximum depth',max(depth.values()))
localized=x.transform_reverb_regions('sub_0A020CE9',full[full.index('{')+1:].encode()).decode()
locregion=localized[localized.index('L_0A02104F:'):localized.index('L_0A021831:')]
def wrapper(name,code):
 return 'void '+name+'(void) { uint32_t _cf=0,_flag_k=0,_flag_a=0,_flag_b=0;\n'+code+'\nL_0A021831: RECOMP_FLAGS_OUT(); return; }\n'
(out/'baseline.inc').write_text(wrapper('baseline',locregion)+wrapper('original',region))
mix=(ROOT/'android/host/cryo_fmod_mix.c').read_text()
but=mix[mix.index('static __thread float butterfly_expected'):mix.index('/* Stereo biquad,')]
(out/'butterfly.inc').write_text('static int mode=1,verify=0; static void native_config(void) {}\n'+but)
h=(ROOT/'android/runtime/recomp_types.h').read_text()
guard='#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert guard in h
(out/'recomp_types.h').write_text(h.replace(guard,'/* PC adapter */'))
# Actual read-only constants used by the region.
(out/'constants.inc').write_text('static const unsigned char constants[]={'+','.join(str(v) for v in im.data[0x92300:0x93200])+'};\n')

from run_host_runtime_test import linux_path
test=(ROOT/'tests/fmod_revfull_test.c').read_text()
(out/'test.c').write_text(test)
flags=['-std=gnu11','-O2','-fno-strict-aliasing','-fwrapv','-ffp-contract=off','-fno-math-errno','-DRECOMP_X87_WINDOW','-DRECOMP_GENERATED_CODE','-Wno-attributes']
if args.arm64:
 compiler=Path.home()/('AppData/Local/Android/Sdk/ndk/27.2.12479018/toolchains/llvm/prebuilt/windows-x86_64/bin/clang.exe')
 obj=out/'obj';obj.mkdir(exist_ok=True)
 command=[str(compiler),'--target=aarch64-linux-android29','-fvisibility=hidden','-fPIC','-g0','-DRECOMP_CALL_DIAG','-DUT3_ANDROID_APP']+flags+['-I'+str(out),'-I'+str(ROOT/'android/host'),'-c',str(out/'test.c'),'-o',str(obj/'revfull_bench.o')]
 subprocess.run(command,check=True)
 subprocess.run([str(compiler),'--target=aarch64-linux-android29',str(obj/'revfull_bench.o'),'-lm','-o',str(out/'revfull_bench_aarch64')],check=True)
 print('NDK compile/link PASS:',out/'revfull_bench_aarch64',flush=True)
if args.generate_only: sys.exit(0)
prefix=['wsl','-d','Ubuntu-22.04','--cd','/tmp','--'] if os.name=='nt' else []
subprocess.run(prefix+['gcc']+flags+['-I'+linux_path(out),'-I'+linux_path(ROOT/'android/host'),linux_path(out/'test.c'),'-lm','-o',linux_path(out/'test')],check=True)
subprocess.run(prefix+[linux_path(out/'test')]+(['exceptional'] if args.exceptional else []),check=True)
