"""Checked closed-CFG x87 translation, independent of the frozen revfull generator.

No input files are changed. --output writes experimental kernels to scratch.
Region imports/exports preserve live x87 slots; dead physical slots are excluded.
"""
import argparse
import json
import re
from pathlib import Path
import capstone
import x87_locals as x
import fmod_seams as fs
from fmod_loopnat_regions import SHIPPED_GAIN,DECODE_START,DECODE_END,ROUTE_START,ROUTE_END

ROOT = Path(__file__).resolve().parents[1]
REGS = 'eax ecx edx ebx esp esi edi ebp'.split()
GAIN = [(0x0A0236B2,0x0A02372F),(0x0A023802,0x0A023880),
        (0x0A023BCF,0x0A023D3C),(0x0A023F34,0x0A023FB2),
        (0x0A0242C1,0x0A024433),(0x0A024767,0x0A02485A),
        (0x0A024B0E,0x0A024B93),(0x0A024ED7,0x0A024FD1)]

def function(name, filename):
    raw=(ROOT/'generated/fmodex'/filename).read_text()
    for s in fs.SEAMS:
        if s.filename==filename and s.replacement in raw:
            assert raw.count(s.replacement)==1
            raw=raw.replace(s.replacement,s.original)
    start=raw.index('void '+name+'(void)')
    end=raw.find('\nvoid sub_',start+5)
    return raw[start:end if end>=0 else len(raw)]

def prove(name, filename, start, end):
    full=function(name,filename)
    assert 'switch' not in full and 'goto _ljump' not in full, 'indirect-entry proof required'
    im=x.Image(ROOT/'generated/input/fmodex.dll')
    md=capstone.Cs(capstone.CS_ARCH_X86,capstone.CS_MODE_32);md.detail=True
    allins=list(md.disasm(im.data[start-im.base:end-im.base],start))
    assert allins and allins[-1].address+allins[-1].size==end
    dec={i.address:x.classify(i) for i in allins}
    depth={start:0};work=[start];delta={};need=0;exitdepth=None
    while work:
        a=work.pop();d=dec[a];effect=x.x87_effect(d)
        assert effect is not None, ('opaque',hex(a))
        assert d.kind not in ('call','icall','ijmp','ret','stop'), ('boundary',hex(a),d.kind)
        change,high=effect;delta[a]=change
        need=max(need,high+1-depth[a],-depth[a]-change)
        after=depth[a]+change
        nxt=([d.target] if d.kind=='jmp' else [a+d.size]+([d.target] if d.kind=='jcc' else []))
        for b in nxt:
            if b==end:
                assert exitdepth is None or exitdepth==after
                exitdepth=after;continue
            assert b in dec, ('open exit',hex(a),hex(b))
            if b in depth:assert depth[b]==after, ('join',hex(b),depth[b],after)
            else:depth[b]=after;work.append(b)
    assert len(depth)==len(allins), ('unreachable',len(depth),len(allins))
    assert exitdepth is not None
    # Check every lifted direct edge from outside this interval. Fallthrough
    # can enter only at start because the interval is contiguous.
    for target,source in re.findall(r'goto L_([0-9A-F]{8});[^\n]*?/\* 0x([0-9A-F]{8}):',full):
        t,s=int(target,16),int(source,16)
        assert not (start<t<end and not start<=s<end), ('side entry',source,target)
    info=dict(c=need,p=need+exitdepth,
              depth={f'{a:08X}':d for a,d in depth.items()},
              delta={f'{a:08X}':d for a,d in delta.items()},calls={})
    assert 0<=info['p']<=8 and max(depth.values())+need<=8
    region=full[full.index(f'L_{start:08X}:'):full.index(f'L_{end:08X}:')]
    return full,region,info,len(allins)

def kernel(name, filename, start, end, symbol):
    full,region,info,count=prove(name,filename,start,end)
    info['depth'][f'{end:08X}']=info['p']-info['c']
    info['delta'][f'{end:08X}']=0
    # Synthetic ret is used only to ask the proven x87 rewriter to export
    # its live results through the normal checked boundary protocol.
    # A closed region may branch directly to its sole continuation as well
    # as falling through to it. Keep current production output unchanged.
    exit_label=f'L_{end:08X}:\n' if f'goto L_{end:08X};' in region else ''
    body='\n RECOMP_REGS_LOCALS\n RECOMP_ENTER(0);\n'+region+'\n'+exit_label+f' RECOMP_FLAGS_OUT(); return; /* 0x{end:08X}: ret */\n}}\n'
    translated=x.transform_function(name,body.encode(),info).decode()
    assert translated
    translated=translated.replace('RECOMP_REGS_LOCALS','').replace('RECOMP_ENTER(0);','').replace('RECOMP_BACKEDGE();','').replace('RECOMP_FLAGS_OUT();','')
    for r in REGS:translated=re.sub(r'\b'+r+r'\b','n_'+r,translated)
    translated=translated.replace('_fpu_cmp','n_cmp')
    translated=translated.replace('return;', ''.join(f'r[{i}]=n_{r}; ' for i,r in enumerate(REGS))+'r[8]=_flag_k; r[9]=_flag_a; r[10]=_flag_b; r[11]=_cf; void_fpu_cmp=n_cmp; return;')
    prefix=f'static __attribute__((noinline)) void {symbol}(uint32_t r[12]) {{\n'+''.join(f'uint32_t n_{r}=r[{i}];\n' for i,r in enumerate(REGS))+'uint32_t _flag_k=r[8],_flag_a=r[9],_flag_b=r[10],_cf=r[11]; int n_cmp=void_fpu_cmp;\n'
    return prefix+translated,dict(start=start,end=end,instructions=count,c=info['c'],p=info['p'])

def production():
    kernels=[]
    for path,start,end in SHIPPED_GAIN:
        text,info=kernel('sub_0A02352E','functions_0010.c',start,end,f'gainloop_{path}')
        assert info['c']==info['p']==0
        kernels.append(text)
    return '/* Generated by tools/gen_fmod_loopnat.py; do not edit. */\n'+''.join(kernels)+'''
/* One call per bounded complete loop. No sample scans or per-frame crossings.
 * Exact lifted binary64 arithmetic and explicit binary32 stores; no fast math.
 * Guest allocation/machine ownership are inherited from the lifted caller.
 * Physical inactive x87 storage and scheduler counters are not architectural.
 */
static int gainloop_mode=-1;
int void_cryo_fmod_gainloop(uint32_t r[12],unsigned path) {
 if(gainloop_mode<0) { const char *s=getenv("CRYO_FMOD_GAINLOOP_NATIVE");gainloop_mode=!(s&&!strcmp(s,"0")); }
 if(!gainloop_mode || g_fp_top!=0 || r[0]<32 || r[0]>1024) return 0;
 switch(path) {
'''+''.join(f' case {path}: gainloop_{path}(r);return 1;\n' for path,_,_ in SHIPPED_GAIN)+''' default:return 0;
 }
}
'''

def production_decode():
    text,info=kernel('sub_0A0506B0','functions_0016.c',DECODE_START,DECODE_END,'decodeloop_kernel')
    assert info['c']==info['p']==1
    return '/* Generated by tools/gen_fmod_loopnat.py; do not edit. */\n'+text+'''
/* Two bounded Huffman segments, with one live scale in st(0).
 * Every explicit store/load and prefix-tree traversal stays in lifted order.
 * The localized caller bridges its live slot once around this complete loop.
 */
static int decodeloop_mode=-1;
int void_cryo_fmod_decodeloop(uint32_t r[12]) {
 if(decodeloop_mode<0) { const char *s=getenv("CRYO_FMOD_DECODELOOP_NATIVE");decodeloop_mode=!(s&&!strcmp(s,"0")); }
 if(!decodeloop_mode || g_fp_top<1 || g_fp_sp<16 || g_fp_sp>RECOMP_X87_SLOTS-16 || r[5]>32) return 0;
 uint32_t bp=r[7];
 if(MEM32(bp-0x0c)!=0 || MEM32(bp-0x48)>288 || MEM32(bp-0x44)>288 || (MEM32(bp-0x48)|MEM32(bp-0x44))<7) return 0;
 decodeloop_kernel(r);return 1;
}
'''

def production_route():
    text,info=kernel('sub_0A0287C8','functions_0010.c',ROUTE_START,ROUTE_END,'routeloop_kernel')
    assert info['c']==info['p']==0
    return '/* Generated by tools/gen_fmod_loopnat.py; do not edit. */\n'+text+'''
/* Bounded channel copy/clear matrix; exactly ordered, including aliasing. */
static int routeloop_mode=-1;
int void_cryo_fmod_routeloop(uint32_t r[12]) {
 if(routeloop_mode<0) { const char *s=getenv("CRYO_FMOD_ROUTELOOP_NATIVE");routeloop_mode=!(s&&!strcmp(s,"0")); }
 if(!routeloop_mode) return 0;
 uint32_t object=r[6],bp=r[7];
 unsigned outputs=MEM16(object+0x1c),inputs=MEM16(object+0x1e);
 if(outputs<6 || outputs>16 || inputs<2 || inputs>16 || r[0]!=inputs || MEM32(bp+0x1c)!=0) return 0;
 routeloop_kernel(r);return 1;
}
'''

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',type=Path);p.add_argument('--check',action='store_true');p.add_argument('--write-production',action='store_true');a=p.parse_args()
    if a.check or a.write_production:
        for filename,data in [('cryo_fmod_gainloop.inc',production()),('cryo_fmod_decodeloop.inc',production_decode()),('cryo_fmod_routeloop.inc',production_route())]:
            target=ROOT/'android/host'/filename
            if a.check:
                assert target.read_text()==data,'production loop include drift: '+filename
                print(filename+' PASS')
            elif not target.exists() or target.read_text()!=data:target.write_text(data)
    if not a.output:raise SystemExit(0)
    a.output.mkdir(parents=True,exist_ok=True)
    results=[]
    for i,(start,end) in enumerate(GAIN):
        text,info=kernel('sub_0A02352E','functions_0010.c',start,end,f'gainloop_{i}')
        (a.output/f'gain_{i}.inc').write_text(text);results.append(info)
    print(json.dumps(results,indent=2))
