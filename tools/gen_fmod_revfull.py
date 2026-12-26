"""Reproduce the production whole-loop reverb include from checked lifted/PE input."""
import sys,re,argparse
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
import x87_locals as x, fmod_seams as fs
def generate():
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
 prefix='static inline double revfull_widen(float f) { double d=f;\n#if defined(__aarch64__)\n __asm__("" : "+w"(d));\n#else\n __asm__("" : "+x"(d));\n#endif\nreturn d; }\nstatic void revfull_kernel(uint32_t r[12]) {\n'+''.join(f'uint32_t n_{r}=r[{i}];\n' for i,r in enumerate(regs))+'uint32_t _cf=0,_flag_k=0,_flag_a=0,_flag_b=0; int n_cmp=void_fpu_cmp;\n'
 return prefix+translated+"""
 /* Whole-loop takes precedence; rejection leaves all lifted seams available.
  * Inf/NaN state may propagate different NaN payloads (accepted contract).
  * Guest machine remains owned; bounded work elides scheduler backedges. */
 static int revfull_mode=-1;
 int void_cryo_fmod_revfull(uint32_t r[12]) {
  if(revfull_mode<0) { const char *s=getenv("CRYO_FMOD_REVERB_FULL_NATIVE");revfull_mode=!(s&&!strcmp(s,"0")); }
  if(!revfull_mode || g_fp_top!=0 || g_fp_sp<16 || g_fp_sp>RECOMP_X87_SLOTS-16 || !r[6] || r[6]>4096) return 0;
  revfull_kernel(r);return 1;
 }
 """

if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--check',action='store_true');a=p.parse_args()
 target=ROOT/'android/host/cryo_fmod_revfull.inc'
 data=generate()
 if a.check:
  assert target.read_text()==data, 'production reverb include drift'
  print('production reverb include PASS')
 else:
  if not target.exists() or target.read_text()!=data:target.write_text(data)
