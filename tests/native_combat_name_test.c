#include "native_rt.h"
#include <sys/mman.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void sub_0040761C(void);
void combat_name_oracle(void);
uint32_t g_eax,g_ecx,g_edx,g_esp,g_ebx,g_esi,g_edi,g_ebp;
uint32_t g_flag_k,g_flag_a,g_flag_b,g_flag_cf,g_mxcsr,g_backedges,g_cur_func;
uint64_t g_mm[8],g_fp_round_mask,g_fp_store_mask;
xmm_t g_xmm[8];
uint16_t g_fpu_cw,g_fpu_sw,g_fpu_tw;
unsigned g_fpu_top_bias;
int g_fp_sp,g_fp_top,void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);

enum { SP=0x50000, NAME=0x200000, OBJ=0x300000, IDX=0x310000,
       TABLE=0x400000, LIMIT=0x800000 };
static unsigned seed=0xCC813654, cases, fallbacks, denied, denied_write;
static unsigned intercept, expected_fallback, hits, misses, search_calls, virtual_calls;
static int search_negative;
static CryoNativeState before_invalid;
static unsigned rnd(void) { seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed; }
static void fail(const char *s) { fprintf(stderr,"case %u: %s\n",cases,s);exit(1); }
void void_log(const char *fmt,...) {
    char buf[1024];va_list ap;va_start(ap,fmt);vsnprintf(buf,sizeof buf,fmt,ap);va_end(ap);
    if(strstr(buf,"mismatch=") && !strstr(buf,"mismatch=0 "))fail(buf);
}
int void_vm_readable(uint32_t p,uint32_t n) {
    return !denied && p>=0x10000 && (uint64_t)p+n<=LIMIT;
}
int void_vm_writable(uint32_t p,uint32_t n) {
    return !denied_write && p>=0x10000 && (uint64_t)p+n<=LIMIT;
}
void sub_0040761C__lifted(void) {
    ++fallbacks;
    if(intercept) {
        CryoNativeState now;cryo_native_state_save(&now);
        if(cryo_native_state_diff(&now,&before_invalid))fail("guard rejection changed state");
        return;
    }
    combat_name_oracle();
}
/* Cold callees are deterministic side-effect sentinels. Accepted hits must
 * never invoke them; fallback invokes the unchanged whole lifted caller once. */
void sub_0040293C(void) {
    ++search_calls;g_eax=search_negative?UINT32_MAX:7;g_edx=0x31415926;g_ecx=0x27182818;
    g_flag_k=FK_TEST;g_flag_a=g_flag_b=g_eax;g_flag_cf=0;g_esp+=16;
}
static void virtual_stub(void) {
    ++virtual_calls;g_eax=11;g_edx=0x71727374;g_ecx=0x62636465;g_esp+=8;
}
recomp_func_t void_resolve(uint32_t va) {
    if(va!=0x12345678)fail("unexpected indirect callee");
    return virtual_stub;
}
recomp_func_t void_resolve_site(recomp_icache_t *site, uint32_t va) {
    (void)site;return void_resolve(va);
}

typedef struct Extra {
    double win[256];int64_t shadow[256];
    xmm_t xmm[8];
    uint16_t cw,sw,tw;uint8_t c1,irregular,fast_limit;
    unsigned bias;int cmp,sp,top;uint32_t mxcsr;uint64_t round_mask,store_mask;
} Extra;
static void save_extra(Extra *s) {
    memset(s,0,sizeof *s);memcpy(s->win,g_st_win,sizeof s->win);
    memcpy(s->shadow,g_st_i64_win,sizeof s->shadow);
    memcpy(s->xmm,g_xmm,sizeof s->xmm);
    s->cw=g_fpu_cw;s->sw=g_fpu_sw;s->tw=g_fpu_tw;s->c1=g_fpu_c1;
    s->irregular=g_fpu_irregular;s->fast_limit=g_fpu_fast_limit;s->bias=g_fpu_top_bias;
    s->cmp=void_fpu_cmp;s->sp=g_fp_sp;s->top=g_fp_top;s->mxcsr=g_mxcsr;
    s->round_mask=g_fp_round_mask;s->store_mask=g_fp_store_mask;
}
static void init_state(void) {
    g_esp=SP;g_eax=rnd();g_ecx=OBJ;g_edx=rnd();g_ebx=rnd();g_esi=rnd();g_edi=rnd();g_ebp=rnd();
    g_flag_k=FK_CMP;g_flag_a=rnd();g_flag_b=rnd();g_flag_cf=rnd()&1;
    g_fp_sp=rnd()%249;g_fp_top=rnd()%9;g_fpu_cw=rnd();g_fpu_sw=rnd();g_fpu_c1=rnd()&1;
    g_fpu_tw=rnd();g_fpu_irregular=rnd()&1;g_fpu_fast_limit=g_fpu_irregular?0:8;g_fpu_top_bias=rnd()&7;
    const int cmp[]={-1,0,1,2,0x10000,0x14500};void_fpu_cmp=cmp[rnd()%6];
    if(void_fpu_cmp>=0x10000)void_fpu_cmp=(void_fpu_cmp&~0x200)|((int)g_fpu_c1<<9);
    g_mxcsr=rnd();g_fp_round_mask=(uint64_t)rnd()<<32|rnd();g_fp_store_mask=(uint64_t)rnd()<<32|rnd();
    for(unsigned i=0;i<256;i++) {
        uint64_t bits=(uint64_t)rnd()<<32|rnd();memcpy(&g_st_win[i],&bits,8);
        g_st_i64_win[i]=(uint64_t)rnd()<<32|rnd();
    }
    for(unsigned i=0;i<8;i++)g_mm[i]=(uint64_t)rnd()<<32|rnd();
    for(unsigned i=0;i<8;i++)for(unsigned j=0;j<4;j++)g_xmm[i].u32[j]=rnd();
    memset((void*)ADDR(SP-64),0xAC,96);MEM32(SP)=0xDEADBEEF;
}

static void one(uint32_t c,uint32_t n,uint32_t indexp,unsigned span,int accepted) {
    CryoNativeState in,a,b;Extra initial,after;
    unsigned char stack[96],out_stack[96];
    unsigned char object[32],out_object[32],idx[4],out_idx[4];
    static unsigned char c_before[70000],n_before[70000];
    MEM32(SP+4)=n;MEM32(SP+8)=indexp;
    memcpy(stack,(void*)ADDR(SP-64),96);memcpy(object,(void*)ADDR(OBJ),32);memcpy(idx,(void*)ADDR(indexp),4);
    memcpy(c_before,(void*)ADDR(c),span);memcpy(n_before,(void*)ADDR(n),span);
    cryo_native_state_save(&in);save_extra(&initial);
    unsigned fb=fallbacks,sc=search_calls,vc=virtual_calls;
    sub_0040761C();cryo_native_state_save(&a);save_extra(&after);
    if(memcmp(&initial,&after,sizeof initial))fail("FPU/MMX window/control/raw metadata changed");
    if(memcmp(c_before,(void*)ADDR(c),span)||
       ((n+span<=SP-64||n>=SP+32)&&memcmp(n_before,(void*)ADDR(n),span)))fail("input string write");
    if(fallbacks-fb != (unsigned)(expected_fallback||!accepted))fail("fast/fallback selection");
    if(accepted && (search_calls!=sc||virtual_calls!=vc))fail("accepted hit called guest callee");
    memcpy(out_stack,(void*)ADDR(SP-64),96);memcpy(out_object,(void*)ADDR(OBJ),32);memcpy(out_idx,(void*)ADDR(indexp),4);
    cryo_native_state_restore(&in);memcpy((void*)ADDR(SP-64),stack,96);
    memcpy((void*)ADDR(OBJ),object,32);memcpy((void*)ADDR(indexp),idx,4);
    combat_name_oracle();cryo_native_state_save(&b);
    const char *diff=cryo_native_state_diff(&a,&b);
    if(diff) {
        fprintf(stderr,"index=%u accepted=%d edx=%x/%x ecx=%x/%x flags=%x,%x,%x/%x,%x,%x\n",MEM32(indexp),accepted,a.edx,b.edx,a.ecx,b.ecx,a.flag_k,a.flag_a,a.flag_b,b.flag_k,b.flag_a,b.flag_b);
        fail(diff);
    }
    save_extra(&after);if(memcmp(&initial,&after,sizeof initial))fail("oracle changed FPU state");
    if(memcmp(out_stack,(void*)ADDR(SP-64),96))fail("complete stack/args write set");
    if(memcmp(out_object,(void*)ADDR(OBJ),32)||memcmp(out_idx,(void*)ADDR(indexp),4))fail("object/index write set");
    if(memcmp(c_before,(void*)ADDR(c),span)||
       ((n+span<=SP-64||n>=SP+32)&&memcmp(n_before,(void*)ADDR(n),span)))fail("oracle input write");
    ++cases;if(accepted)++hits;else ++misses;
}

static void setup(unsigned index,uint32_t n) {
    init_state();MEM32(OBJ)=OBJ+0x100;MEM32(OBJ+0x100)=0x12345678;
    MEM32(OBJ+0x14)=TABLE;MEM32(OBJ+0x1C)=32;MEM32(IDX)=index;MEM32(SP+4)=n;MEM32(SP+8)=IDX;
}
static void guards(void) {
    const uint32_t bad[][3]={{OBJ,0,NAME},{0,IDX,NAME},{0xFFFFFFF0u,IDX,NAME},
        {OBJ,0xFFFFFFFEu,NAME},{OBJ,IDX,0},{OBJ,IDX,0xFFFFFFFEu}};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++) {
        setup(0,NAME);MEM8(TABLE)=MEM8(NAME)=0;
        g_ecx=bad[i][0];MEM32(SP+8)=bad[i][1];MEM32(SP+4)=bad[i][2];
        cryo_native_state_save(&before_invalid);intercept=1;sub_0040761C();intercept=0;++cases;
    }
    setup(0,NAME);MEM8(TABLE)=MEM8(NAME)=0;denied_write=1;
    cryo_native_state_save(&before_invalid);intercept=1;sub_0040761C();intercept=0;denied_write=0;++cases;
    setup(0,NAME);MEM32(OBJ+0x14)=UINT32_MAX-1;MEM32(IDX)=1;
    cryo_native_state_save(&before_invalid);intercept=1;sub_0040761C();intercept=0;++cases;
}
static void bench(void) {
    const unsigned lens[]={16,64,256,1024,4096};
    for(unsigned k=0;k<sizeof lens/sizeof *lens;k++) {
        unsigned len=lens[k];setup(0,NAME);memset((void*)ADDR(TABLE),'a',len);MEM8(TABLE+len)=0;
        memcpy((void*)ADDR(NAME),(void*)ADDR(TABLE),len+1);double sec[2];
        for(unsigned native=0;native<2;native++) {
            struct timespec a,b;clock_gettime(CLOCK_MONOTONIC,&a);
            for(unsigned i=0;i<20000;i++){g_esp=SP;g_ecx=OBJ;if(native)sub_0040761C();else combat_name_oracle();}
            clock_gettime(CLOCK_MONOTONIC,&b);sec[native]=b.tv_sec-a.tv_sec+(b.tv_nsec-a.tv_nsec)*1e-9;
        }
        printf("PC cached hit len=%u: lifted=%.6f native=%.6f speedup=%.3f\n",len,sec[0],sec[1],sec[0]/sec[1]);
    }
}
int main(int argc,char **argv) {
    (void)argc;
    void *base=mmap((void*)VOID_GUEST_BASE,VOID_GUEST_SPAN,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0);
    if(base!=(void*)VOID_GUEST_BASE){perror("mmap");fail("reserve");}
    if(mprotect((void*)ADDR(0x10000),LIMIT-0x10000,PROT_READ|PROT_WRITE))fail("commit");
    expected_fallback=strcmp(argv[1],"on")!=0;
    for(unsigned i=0;i<100000;i++) {
        unsigned index=rnd()%32,len=rnd()%2048,align=rnd()&31;
        uint32_t c=TABLE+index*0x8E5C+align,n=NAME+(rnd()&31);
        setup(index,n);MEM32(OBJ+0x14)=TABLE+align;
        for(unsigned j=0;j<len;j++)MEM8(c+j)=1+rnd()%255;
        MEM8(c+len)=0;memcpy((void*)ADDR(n),(void*)ADDR(c),len+1);
        int accepted=1;
        switch(i%8) {
        case 0:case 1:case 2:break;
        case 3:if(len){unsigned at=rnd()%len;MEM8(n+at)^=0xFF;accepted=0;}break;
        case 4:MEM8(n+len)=1;MEM8(n+len+1)=0;accepted=0;break;
        case 5:MEM32(IDX)=UINT32_MAX;accepted=0;break;
        case 6:denied=1;accepted=0;break;
        case 7:n=c;break;
        }
        search_negative=(i&16)!=0;one(c,n,IDX,len+2,accepted);denied=0;
    }
    const unsigned lengths[]={0,1,2,3,7,8,15,16,31,32,63,64,255,256,4095,4096,4097,65535,65536};
    for(unsigned k=0;k<sizeof lengths/sizeof *lengths;k++)for(unsigned align=0;align<8;align++) {
        unsigned len=lengths[k];uint32_t c=TABLE+align,n=NAME+7-align;
        setup(0,n);MEM32(OBJ+0x14)=c;memset((void*)ADDR(c),0xFF,len);MEM8(c+len)=0;
        memcpy((void*)ADDR(n),(void*)ADDR(c),len+1);one(c,n,IDX,len+1,len<65536);
    }
    /* Terminator at the last byte of a readable range, arbitrary page alignment. */
    for(unsigned len=0;len<128;len++) {
        uint32_t c=LIMIT-1-len;setup(0,NAME);MEM32(OBJ+0x14)=c;
        memset((void*)ADDR(c),'x',len);MEM8(c+len)=0;memcpy((void*)ADDR(NAME),(void*)ADDR(c),len+1);
        one(c,NAME,IDX,len+1,1);
    }
    /* Prologue aliases must run the lift. The target pointer names pushed EBX;
     * the original stack writes therefore change the compared string. */
    setup(0,SP-16);g_ebx=0x00636261;memcpy((void*)ADDR(TABLE),"abc",4);
    one(TABLE,SP-16,IDX,4,0);
    setup(0,NAME);g_ebp=0;MEM8(TABLE)=MEM8(NAME)=0;
    one(TABLE,NAME,SP-4,4,0);
    const unsigned counts[]={0,1,31,32,0x7FFFFFFFu,0x80000000u,UINT32_MAX};
    for(unsigned k=0;k<sizeof counts/sizeof *counts;k++)for(unsigned index=0;index<2;index++) {
        setup(index,NAME);MEM32(OBJ+0x1C)=counts[k];
        uint32_t c=TABLE+index*0x8E5C;MEM8(c)=MEM8(NAME)=0;
        one(c,NAME,IDX,1,(int32_t)counts[k]>(int32_t)index);
    }
    guards();
    printf("combat name %s: %u cases, hits=%u misses=%u fallback/verify=%u; PASS\n",argv[1],cases,hits,misses,fallbacks);
    if(!strcmp(argv[1],"on"))bench();
    return 0;
}
