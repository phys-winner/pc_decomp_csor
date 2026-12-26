"""Full gain-function integration: current x87 locals versus seamed x87 locals."""
import json,os,re,struct,subprocess,sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import x87_locals as x
import gen_fmod_loopnat as g
from run_host_runtime_test import linux_path
out=ROOT/'build/test-tmp/cryo28/loopnat/full' if os.name=='nt' else ROOT/'build/loopnat-full'
out.mkdir(parents=True,exist_ok=True)
header=(ROOT/'android/runtime/recomp_types.h').read_text()
guard='#if defined(_MSC_VER) || !defined(__aarch64__)\n#error "This header is the ARM64 runtime model; x86 builds use native/recomp_types.h"\n#endif'
assert header.count(guard)==1
(out/'recomp_types.h').write_text(header.replace(guard,'/* PC adapter */'))
info=json.loads((ROOT/'build/x87/x87.json').read_text())
functions={}
for path in (ROOT/'generated/fmodex').glob('functions_*.c'):
    raw=path.read_text();starts=list(re.finditer(r'^void (sub_[0-9A-F]+)\(void\) \{',raw,re.M))
    for i,m in enumerate(starts):functions[m[1]]=raw[m.start():starts[i+1].start() if i+1<len(starts) else len(raw)]
pending=['sub_0A02352E'];needed=set()
while pending:
    n=pending.pop()
    if n in needed:continue
    needed.add(n);pending.extend(set(re.findall(r'RECOMP_CALL\((\w+)\)',functions[n]))-needed)
def local(n,text):
    body=text[text.index('{')+1:]
    try:out=x.transform_function(n,body.encode(),info[n])
    except (x.Unsupported,KeyError):out=None
    return text[:text.index('{')+1]+(out.decode() if out else body)
name='sub_0A02352E';plain=g.function(name,'functions_0010.c');candidate=functions[name]
original=local(name,plain);translated=local(name,candidate)
assert 'X87_SET(' in translated and 'void_cryo_fmod_gainloop' in translated
assert translated.count('void_cryo_fmod_gainloop(r,')==len(g.SHIPPED_GAIN)
helpers=''.join(local(n,functions[n]) for n in sorted(needed) if n!=name)
decl=''.join(f'void {n}(void);\n' for n in sorted(needed))
(out/'bodies.inc').write_text(decl+helpers+original.replace(name,'lifted')+translated.replace(name,'native'))
im=x.Image(ROOT/'generated/input/fmodex.dll');(out/'image.bin').write_bytes(im.data)
assert (ROOT/'android/host/cryo_fmod_gainloop.inc').read_text()==g.production()
(out/'kernel.inc').write_text(g.production())
# Reuse the established full-function setup, import adapters, and architectural
# snapshot; update the storage adapter to the current production x87 window.
test=(ROOT/'tests/fmod_gainmix_test.c').read_text()
test=test[:test.index('static void guards(void)')]
test=test.replace('double g_st[8]; int64_t g_st_i64[8]; int g_fp_top,void_fpu_cmp;',
    'double g_st_win[RECOMP_X87_SLOTS];int64_t g_st_i64_win[RECOMP_X87_SLOTS];int g_fp_sp=128,g_fp_top,void_fpu_cmp;uint64_t g_fp_round_mask=~0ull,g_fp_store_mask=~0ull;')
a=test.index('#define void_cryo_fmod_gainmix');b=test.index('#include "bodies.inc"')
test=test[:a]+'''#define void_cryo_fmod_gainloop gainloop_impl
#include "kernel.inc"
#undef void_cryo_fmod_gainloop
int void_cryo_fmod_gainloop(uint32_t r[12],unsigned path) {
 int ok=gainloop_impl(r,path);if(ok)++accepted[path];return ok;
}
'''+test[b:]
test=test.replace('gainmix_mode','gainloop_mode').replace('g_fp_top=3;','g_fp_top=0;')
test+='''
int main(void) {
 assert(mmap((void*)VOID_GUEST_BASE,SIZE,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 FILE *f=fopen("IMAGE_PATH","rb");assert(f);assert(mmap((void*)(VOID_GUEST_BASE+0xa000000),IMAGE_SIZE,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);assert(fread(GPTR(0xa000000),1,IMAGE_SIZE,f)==IMAGE_SIZE);fclose(f);
 MEM32(0xa092178)=0xf0000000;
 unsigned counts[]={0,1,3,7,31,128,512,1024};unsigned channels[]={1,2,4,6,8,16};unsigned ramps[]={0,2,35};
 for(cpuid_sse=0;cpuid_sse<2;cpuid_sse++)for(unsigned si=0;si<6;si++)for(unsigned di=0;di<6;di++)for(unsigned ni=0;ni<8;ni++)for(unsigned mi=0;mi<4;mi++)for(unsigned ri=0;ri<3;ri++)compare(counts[ni],channels[di],channels[si],ramps[ri],mi,0,0);
 printf("PASS gainloop full-function cases=%u\\n",cases);
 assert(accepted[0]&&accepted[1]);printf("accepted paths 0/1: %u %u\\n",accepted[0],accepted[1]);fflush(stdout);
 unsigned scenarios[][2]={{2,1},{2,2},{6,2}};
 for(unsigned si=0;si<3;si++)for(unsigned trial=0;trial<3;trial++) {double elapsed[2];for(unsigned m=0;m<2;m++){cpuid_sse=0;setup(1024,scenarios[si][0],scenarios[si][1],0,0,0,0);gainloop_mode=m;double start=now();for(unsigned i=0;i<100000;i++){g_esp=0x170000;g_ecx=0x1000;MEM32(g_esp)=0;MEM32(g_esp+4)=0xc0000;MEM32(g_esp+8)=0x40000;MEM32(g_esp+12)=scenarios[si][0];MEM32(g_esp+16)=scenarios[si][1];MEM32(g_esp+20)=1024;if(m)native();else lifted();}elapsed[m]=now()-start;}printf("BENCH full out=%u in=%u trial=%u locals=%.6f native=%.6f speedup=%.3f\\n",scenarios[si][0],scenarios[si][1],trial,elapsed[0],elapsed[1],elapsed[0]/elapsed[1]);}
}
'''
test=test.replace('IMAGE_PATH',linux_path(out/'image.bin')).replace('IMAGE_SIZE',str(len(im.data)))
(out/'test.c').write_text(test)
prefix=['wsl','-d','Ubuntu-22.04','--cd','/tmp','--'] if os.name=='nt' else []
flags=['-std=gnu11','-O2','-fno-strict-aliasing','-fwrapv','-ffp-contract=off','-fno-math-errno','-DRECOMP_X87_WINDOW','-DRECOMP_GENERATED_CODE','-Wno-attributes']
subprocess.run(prefix+['gcc']+flags+['-I'+linux_path(out),linux_path(out/'test.c'),'-lm','-o',linux_path(out/'test')],check=True)
subprocess.run(prefix+[linux_path(out/'test')],check=True)

