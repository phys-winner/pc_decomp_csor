/* Test real extracted lift versus staged native engine, not a C model oracle. */
#include <zlib.h>
#include "native_rt.h"
#include <sys/mman.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TARGET(x) void sub_##x(void); void sub_##x##__oracle(void)
TARGET(302F438A); TARGET(302F42A6); TARGET(302F43A8); TARGET(302F4260); TARGET(302F4217);
extern unsigned cryo_inflate_native_count;
unsigned cryo_inflate_active(void);
int cryo114_inflateInit_(z_streamp, const char *, int);
int cryo114_inflate(z_streamp, int);
int cryo114_inflateEnd(z_streamp);
void sub_302F60F4(void); void sub_302F6119(void); void sub_302F5FD9(void);
uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
uint32_t g_flag_k, g_flag_a, g_flag_b, g_flag_cf, g_mxcsr, g_backedges, g_cur_func;
uint64_t g_mm[8], g_fp_round_mask, g_fp_store_mask;
uint16_t g_fpu_cw, g_fpu_sw, g_fpu_tw;
unsigned g_fpu_top_bias;
int g_fp_sp, g_fp_top, void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);
void void_lift_trap(uint32_t pc, const char *instruction) { fprintf(stderr,"lift trap %08x %s\n",pc,instruction);abort(); }

enum { SP=0x50000, A=0x100000, B=0x101000, INPUT=0x200000,
       OUTA=0x300000, OUTB=0x400000, HEAP=0x1000000, CAP=262144 };
static uint32_t bump, seed=0x6A713D29, case_id, api_calls, engine_calls;
static int mode_off, mode_partial, mode_verify, allocation_count, fail_after=-1;
static uint32_t rnd(void) { seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed; }
static void fail(const char *what) {
    fprintf(stderr,"case=%u calls=%u %s\n",case_id,api_calls,what); exit(1);
}
int cryo_native_plain;                 /* 0: every query takes the slow path below */
uint64_t cryo_native_one_off=~UINT64_C(0);
int cryo_native_on_slow(uint32_t va) { return !mode_off && !(mode_partial && va==0x302F4217); }
int cryo_native_verify_slow(uint32_t va) { (void)va; return mode_verify; }
void cryo_native_report(uint32_t va,unsigned calls,unsigned bad,const char *detail) {
    (void)va;(void)calls;if(bad){fprintf(stderr,"runtime verify: %s\n",detail);fail("runtime verification mismatch");}
}
int void_vm_readable(uint32_t p,uint32_t n) {
    return p>=0x10000 && (uint64_t)p+n<=0x30400000;
}
int void_vm_writable(uint32_t p,uint32_t n) { return void_vm_readable(p,n); }
/* Guest CRT/allocator import adapters. All inflate algorithms remain extracted. */
void sub_302F60F4(void) {
    uint32_t n=MEM32(g_esp+8)*MEM32(g_esp+12);
    if (fail_after>=0 && allocation_count++==fail_after) g_eax=0;
    else {
        g_eax=bump; bump+=(n+15)&~15u;
        if(bump>=HEAP+0x1000000) fail("guest heap exhausted");
        memset((void*)ADDR(g_eax),0,n);
    }
    g_esp+=16;
}
void sub_302F6119(void) { g_esp+=12; }
void sub_30368180(void) {
    uint32_t p=MEM32(g_esp+4);
    memcpy((void*)ADDR(p),(void*)ADDR(MEM32(g_esp+8)),MEM32(g_esp+12));
    g_eax=p;g_esp+=4;
}
recomp_func_t void_resolve_site(recomp_icache_t *site,uint32_t va) {
    (void)site;
    switch(va) {
    case 0x302F60F4: case 0xF001: return sub_302F60F4;
    case 0x302F6119: case 0xF002: return sub_302F6119;
    case 0x302F5FD9: return sub_302F5FD9;
    default: fprintf(stderr,"unexpected guest dispatch %08x\n",va);exit(1);
    }
}

static int call(void(*fn)(void),uint32_t p,int b,uint32_t c,uint32_t d,int argc) {
    g_esp=SP;MEM32(SP)=0xDEADBEEF;MEM32(SP+4)=p;MEM32(SP+8)=b;
    MEM32(SP+12)=c;MEM32(SP+16)=d;
    g_ebx=0x778899AA;g_ebp=0x11223344;g_esi=0x22334455;g_edi=0x33445566;
    g_fp_sp=128;g_fp_top=3;g_fpu_cw=0x027f;
    for(unsigned i=0;i<8;i++){g_st[i]=i+0.125;g_st_i64[i]=i*123456789;g_mm[i]=i*987654321;}
    fn();++api_calls;
    if(g_esp!=SP+4+argc*4) fail("stdcall cleanup");
    if(g_ebx!=0x778899AA||g_ebp!=0x11223344||g_esi!=0x22334455||g_edi!=0x33445566)fail("callee-saved GPR");
    if(g_fp_sp!=128||g_fp_top!=3||g_fpu_cw!=0x027f)fail("FPU metadata");
    for(unsigned i=0;i<8;i++)if(g_st[i]!=i+0.125||g_st_i64[i]!=i*123456789||g_mm[i]!=i*987654321)fail("FPU/MMX data");
    return (int32_t)g_eax;
}
static void same(int a,int b,const char *op) {
    if(a!=b){fprintf(stderr,"%s returns %d != %d\n",op,a,b);fail("return code");}
    static const unsigned offsets[]={4,8,16,20,24,32,36,40,44,48,52};
    for(unsigned i=0;i<sizeof offsets/sizeof *offsets;i++) {
        unsigned off=offsets[i];
        if(MEM32(A+off)!=MEM32(B+off)) {
            fprintf(stderr,"%s offset=%u %08x != %08x\n",op,off,MEM32(A+off),MEM32(B+off));fail("guest stream field");
        }
    }
    if(MEM32(A)!=MEM32(B))fail("next_in");
    if(MEM32(A+12)-OUTA!=MEM32(B+12)-OUTB)fail("next_out");
    if(!!MEM32(A+28)!=!!MEM32(B+28))fail("state lifetime");
}
static void end_pair(void) {
    int a=call(sub_302F4260,A,0,0,0,1),b=call(sub_302F4260__oracle,B,0,0,0,1);
    same(a,b,"End");
    a=call(sub_302F4260,A,0,0,0,1);b=call(sub_302F4260__oracle,B,0,0,0,1);same(a,b,"repeated End");
    if(cryo_inflate_active())fail("native state leak");
}
static void init_pair(int w,int custom,int use_init) {
    memset((void*)ADDR(A),0,56);memset((void*)ADDR(B),0,56);
    MEM32(A)=MEM32(B)=INPUT;MEM32(A+12)=OUTA;MEM32(B+12)=OUTB;
    MEM32(A+44)=MEM32(B+44)=0x1234;MEM32(A+48)=MEM32(B+48)=0xA1234567;
    MEM32(A+52)=MEM32(B+52)=0x13572468;
    if(custom){MEM32(A+32)=MEM32(B+32)=0xF001;MEM32(A+36)=MEM32(B+36)=0xF002;}
    int a,b;
    if(use_init) {
        a=call(sub_302F438A,A,0x60000,56,0,3);
        b=call(sub_302F438A__oracle,B,0x60000,56,0,3);
    }else{
        a=call(sub_302F42A6,A,w,0x60000,56,4);
        b=call(sub_302F42A6__oracle,B,w,0x60000,56,4);
    }
    same(a,b,"Init");if(a)fail("valid Init failed");
    if(cryo_inflate_active()!=(unsigned)(!custom&&!mode_off&&!mode_partial))fail("stream backend selection");
}
static unsigned char raw[CAP], zipped[CAP*2];
static void edge_fixtures(void) {
    const int windows[]={0,7,8,16,-7,-8,-16,31,-2147483647};
    for(unsigned i=0;i<sizeof windows/sizeof *windows;i++) {
        memset((void*)ADDR(A),0,56);memset((void*)ADDR(B),0,56);bump=HEAP;
        MEM32(A+12)=OUTA;MEM32(B+12)=OUTB;
        int a=call(sub_302F42A6,A,windows[i],0x60000,56,4),b=call(sub_302F42A6__oracle,B,windows[i],0x60000,56,4);
        same(a,b,"window validation");end_pair();
    }
    for(unsigned i=0;i<4;i++) {
        bump=HEAP;memset((void*)ADDR(A),0,56);memset((void*)ADDR(B),0,56);
        MEM32(A+12)=OUTA;MEM32(B+12)=OUTB;
        uint32_t version=i==0?0:0x60000,size=i==2?112:i==3?0:56;
        MEM8(0x60000)=i==1?'2':'1';
        int a=call(sub_302F42A6,A,15,version,size,4),b=call(sub_302F42A6__oracle,B,15,version,size,4);same(a,b,"version/size validation");
        MEM8(0x60000)='1';
    }
    for(int i=0;i<4;i++) {
        memset((void*)ADDR(A),0,56);memset((void*)ADDR(B),0,56);bump=HEAP;
        MEM32(A+12)=OUTA;MEM32(B+12)=OUTB;
        fail_after=i;allocation_count=0;int a=call(sub_302F42A6,A,15,0x60000,56,4);
        allocation_count=0;int b=call(sub_302F42A6__oracle,B,15,0x60000,56,4);fail_after=-1;
        same(a,b,"guest allocation failure");end_pair();
    }
    bump=HEAP;init_pair(15,0,0);
    const int flushes[]={-1,0,1,2,3,4,5,6,999};
    for(unsigned i=0;i<sizeof flushes/sizeof *flushes;i++) {
        MEM32(A+4)=MEM32(B+4)=0;MEM32(A+16)=MEM32(B+16)=0;
        int a=call(sub_302F43A8,A,flushes[i],0,0,2),b=call(sub_302F43A8__oracle,B,flushes[i],0,0,2);same(a,b,"empty/no-progress flush");
    }
    end_pair();
    /* Dictionary negotiation is present, but this stripped image has no
     * inflateSetDictionary API. Subsequent inflate reports 'need dictionary'. */
    z_stream z={0};const Bytef dict[]="dictionary words";
    if(deflateInit(&z,6)||deflateSetDictionary(&z,dict,sizeof dict))fail("dictionary fixture init");
    z.next_in=(Bytef*)dict;z.avail_in=sizeof dict;z.next_out=zipped;z.avail_out=sizeof zipped;
    if(deflate(&z,Z_FINISH)!=Z_STREAM_END)fail("dictionary fixture compress");
    unsigned n=z.total_out;deflateEnd(&z);memcpy((void*)ADDR(INPUT),zipped,n);
    bump=HEAP;init_pair(15,0,0);MEM32(A+4)=MEM32(B+4)=n;MEM32(A+16)=MEM32(B+16)=CAP;
    for(unsigned i=0;i<3;i++) {
        int a=call(sub_302F43A8,A,Z_SYNC_FLUSH,0,0,2),b=call(sub_302F43A8__oracle,B,Z_SYNC_FLUSH,0,0,2);same(a,b,"dictionary negotiation");
    }
    end_pair();
}
static void system_probe(void) {
    unsigned char input[512],compressed[1024],out1[1],out2[1];
    memset(input,'A',sizeof input);uLongf n=sizeof compressed;
    if(compress2(compressed,&n,input,sizeof input,6)!=Z_OK)fail("system probe compress");
    z_stream old={0},current={0};
    if(cryo114_inflateInit_(&old,"1.1.4",sizeof old)||inflateInit(&current))fail("system probe init");
    old.next_in=current.next_in=compressed;old.avail_in=current.avail_in=n;
    old.next_out=out1;current.next_out=out2;old.avail_out=current.avail_out=1;
    int a=cryo114_inflate(&old,Z_SYNC_FLUSH),b=inflate(&current,Z_SYNC_FLUSH);
    printf("system zlib %s probe: old ret/in/out=%d/%lu/%lu, system=%d/%lu/%lu\n",zlibVersion(),a,old.total_in,old.total_out,b,current.total_in,current.total_out);
    if(a==b&&old.total_in==current.total_in&&old.total_out==current.total_out)fail("review backend compatibility probe");
    cryo114_inflateEnd(&old);inflateEnd(&current);
}
static void run_stream(unsigned len,int w,int level,int chunk,int corrupt,int custom,int reuse) {
    z_stream z={0};
    int compressor_w=w==8?9:w==-8?-9:w;
    if(deflateInit2(&z,level,Z_DEFLATED,compressor_w,8,case_id%4==0?Z_FIXED:Z_DEFAULT_STRATEGY)!=Z_OK)fail("compress init");
    z.next_in=raw;z.avail_in=len;z.next_out=zipped;z.avail_out=sizeof zipped;
    if(deflate(&z,Z_FINISH)!=Z_STREAM_END)fail("compress");
    unsigned n=z.total_out;deflateEnd(&z);
    /* Modern deflate promotes window 8 to 9. These fixtures use distance <=3,
     * so rewriting CINFO/FCHECK makes a valid actual 256-byte-window stream. */
    if(w==8){zipped[0]=8;zipped[1]&=0xE0;zipped[1]+=31-(((unsigned)zipped[0]*256+zipped[1])%31);}
    /* Deterministic corruption with defined old-zlib diagnostics. */
    if(corrupt==1 && w>0)zipped[0]^=1;
    if(corrupt==2 && w>0)zipped[n-1]^=1;
    if(corrupt==3)zipped[w>0?2:0]|=6;
    if(corrupt==4 && n>3)n-=3;
    memcpy((void*)ADDR(INPUT),zipped,n);
    bump=HEAP;init_pair(w,custom,w==15 && case_id%2==0);
    for(int pass=0;pass<=reuse;pass++) {
        if(pass){
            int a=call(sub_302F4217,A,0,0,0,1),b=call(sub_302F4217__oracle,B,0,0,0,1);same(a,b,"Reset");
            MEM32(A)=MEM32(B)=INPUT;MEM32(A+12)=OUTA;MEM32(B+12)=OUTB;
        }
        unsigned supplied=0;int last=Z_OK;
        for(unsigned step=0;step<2*CAP+100;step++) {
            if(!MEM32(A+4) && supplied<n){unsigned k=chunk==1?1:chunk==2?1+rnd()%17:n-supplied;if(k>n-supplied)k=n-supplied;MEM32(A+4)=MEM32(B+4)=k;supplied+=k;}
            unsigned out=chunk==1?1:chunk==2?1+rnd()%31:CAP;
            if(out>CAP-MEM32(A+20))out=CAP-MEM32(A+20);
            MEM32(A+16)=MEM32(B+16)=out;
            unsigned before_in=MEM32(A+8),before_out=MEM32(A+20);
            int flush=(case_id%3==0)?Z_FINISH:(case_id%3==1)?Z_SYNC_FLUSH:Z_NO_FLUSH;
            int a=call(sub_302F43A8,A,flush,0,0,2),b=call(sub_302F43A8__oracle,B,flush,0,0,2);
            same(a,b,"inflate");++engine_calls;
            if(memcmp((void*)ADDR(OUTA),(void*)ADDR(OUTB),MEM32(A+20)))fail("output");
            last=a;
            if(a==Z_STREAM_END || (a<0&&a!=Z_BUF_ERROR) || a==Z_NEED_DICT)break;
            if(before_in==MEM32(A+8)&&before_out==MEM32(A+20)&&supplied==n)break;
            if(step==2*CAP+99)fail("iteration limit");
        }
        /* 1.1.4 may need a lookahead byte to recognize the final raw code.
         * Preserve the oracle's BUF_ERROR on an otherwise complete raw stream. */
        if(!corrupt && ((last!=Z_STREAM_END && !(w<0&&last==Z_BUF_ERROR))||MEM32(A+20)!=len||memcmp((void*)ADDR(OUTA),raw,len))) {
            fprintf(stderr,"w=%d len=%u out=%u last=%d\n",w,len,MEM32(A+20),last);fail("valid roundtrip");
        }
    }
    end_pair();
}

int main(int argc,char **argv) {
    if(argc!=4)return 2;
    mode_off=!strcmp(argv[2],"off");mode_partial=!strcmp(argv[2],"partial");
    mode_verify=!strcmp(argv[2],"verify");
    system_probe();
    void *base=mmap((void*)VOID_GUEST_BASE,VOID_GUEST_SPAN,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE,-1,0);
    if(base!=(void*)VOID_GUEST_BASE){perror("reserve");return 1;}
    if(mprotect((void*)ADDR(0x10000),0x2000000,PROT_READ|PROT_WRITE)){perror("map");return 1;}
    FILE *f=fopen(argv[1],"rb");if(!f)return 2;fseek(f,0,SEEK_END);long size=ftell(f);rewind(f);
    if(mprotect((void*)ADDR(0x30000000),(size+4095)&~4095,PROT_READ|PROT_WRITE))return 2;
    if(fread((void*)ADDR(0x30000000),1,size,f)!=(size_t)size)return 2;fclose(f);
    strcpy((char*)ADDR(0x60000),"1.1.4");
    edge_fixtures();
    for(unsigned i=0;i<1000;i++)raw[i]=i%3;
    for(case_id=0;case_id<40;case_id++)run_stream(1000,case_id%2?8:-8,case_id%10,case_id%3,0,0,1);
    for(case_id=0;case_id<20000;case_id++) {
        unsigned len=case_id<128?case_id:rnd()%2049;
        if(case_id%200==199)len=32768+rnd()%65536;
        for(unsigned i=0;i<len;i++)raw[i]=case_id%3==0?rnd():case_id%3==1?i%17:(i/37)%251;
        int w=9+case_id%7;if(case_id%5==0)w=-w;
        run_stream(len,w,case_id%10,case_id%7==0?1:case_id%3==0?2:0,case_id%11==0?1+case_id%4:0,case_id%97==0,case_id%19==0);
    }
    f=fopen(argv[3],"rb");if(!f)return 2;unsigned corpus_n=fread(raw,1,CAP,f);fclose(f);
    for(unsigned i=0;i<140;i++,case_id++)run_stream(corpus_n,i%2?15:-15,i%10,i%3,0,0,i%9==0);
    if((mode_off||mode_partial)?cryo_inflate_native_count!=0:cryo_inflate_native_count==0)fail("native/fallback coverage");
    printf("%s: 20180 streams, %u differential inflate calls, %u total API calls, %u native engine calls PASS\n",argv[2],engine_calls,api_calls,cryo_inflate_native_count);
    return 0;
}
