#include "native_rt.h"
#include <sys/mman.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void sub_0060E610(void);
void strstr_oracle(void);
uint32_t g_eax,g_ecx,g_edx,g_esp,g_ebx,g_esi,g_edi,g_ebp;
uint32_t g_flag_k,g_flag_a,g_flag_b,g_flag_cf,g_mxcsr,g_backedges,g_cur_func;
uint64_t g_mm[8],g_fp_round_mask,g_fp_store_mask;
uint16_t g_fpu_cw,g_fpu_sw,g_fpu_tw;
unsigned g_fpu_top_bias;
int g_fp_sp,g_fp_top,void_fpu_cmp;
double g_st_win[256];
int64_t g_st_i64_win[256];
void (*recomp_yield_hook)(void);
void (*recomp_spin_hook)(void);
enum { SP=0x50000,H=0x100000,N=0x110000,LIMIT=0x200000 };
static unsigned seed=0x12387654, cases, fallbacks, denied, intercept;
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
    return p>=0x10000 && (uint64_t)p+n<=LIMIT;
}
void sub_0060E610__lifted(void) {
    ++fallbacks;
    if(intercept) {
        CryoNativeState now;cryo_native_state_save(&now);
        const char *diff=cryo_native_state_diff(&now,&before_invalid);
        if(diff)fail("fallback changed state before calling lift");
        return;
    }
    strstr_oracle();
}

static void one(uint32_t h,uint32_t n,int semantic) {
    CryoNativeState in,a,b;
    unsigned char stack[96],after[96];
    g_esp=SP;g_eax=rnd();g_ecx=rnd();g_edx=rnd();g_ebx=rnd();g_esi=rnd();g_edi=rnd();g_ebp=rnd();
    g_flag_k=FK_CMP;g_flag_a=rnd();g_flag_b=rnd();g_flag_cf=rnd()&1;
    g_fp_sp=128;g_fp_top=3;g_fpu_cw=0x27f;g_fpu_sw=0;g_fpu_c1=0;g_fpu_top_bias=0;g_fpu_irregular=0;void_fpu_cmp=0;
    for(unsigned i=0;i<8;i++){g_st[i]=i+0.125;g_st_i64[i]=(int64_t)rnd()*12345;g_mm[i]=rnd();}
    memset((void*)ADDR(SP-64),0xAC,96);
    MEM32(SP)=0xDEADBEEF;MEM32(SP+4)=h;MEM32(SP+8)=n;
    char *expected=semantic?strstr((char*)ADDR(h),(char*)ADDR(n)):NULL;
    memcpy(stack,(void*)ADDR(SP-64),96);cryo_native_state_save(&in);
    sub_0060E610();cryo_native_state_save(&a);memcpy(after,(void*)ADDR(SP-64),96);
    cryo_native_state_restore(&in);memcpy((void*)ADDR(SP-64),stack,96);
    strstr_oracle();cryo_native_state_save(&b);
    const char *diff=cryo_native_state_diff(&a,&b);
    if(diff) {
        fprintf(stderr,"h=%x n=%x len=%zu/%zu eax=%x/%x ecx=%x/%x edx=%x/%x flags=%x,%x,%x / %x,%x,%x\n",h,n,strlen((char*)ADDR(h)),strlen((char*)ADDR(n)),a.eax,b.eax,a.ecx,b.ecx,a.edx,b.edx,a.flag_k,a.flag_a,a.flag_b,b.flag_k,b.flag_a,b.flag_b);
        fail(diff);
    }
    if(memcmp(after,(void*)ADDR(SP-64),96))fail("complete stack write set");
    if(semantic && a.eax!=(expected?(uint32_t)(expected-(char*)ADDR(0)):0))fail("libc result");
    ++cases;
}

static void bench(const char *label,const char *needle,unsigned fill,unsigned at) {
    enum { SIZE=16384,COUNT=1000 };
    memset((void*)ADDR(H),fill,SIZE);MEM8(H+SIZE)=0;
    strcpy((char*)ADDR(N),needle);
    if(at<SIZE)memcpy((void*)ADDR(H+at),needle,strlen(needle));
    double elapsed[2];
    for(unsigned mode=0;mode<2;mode++) {
        struct timespec start,stop;clock_gettime(CLOCK_MONOTONIC,&start);
        for(unsigned i=0;i<COUNT;i++) {
            g_esp=SP;MEM32(SP+4)=H;MEM32(SP+8)=N;
            if(mode)sub_0060E610();else strstr_oracle();
        }
        clock_gettime(CLOCK_MONOTONIC,&stop);
        elapsed[mode]=(double)(stop.tv_sec-start.tv_sec)+(stop.tv_nsec-start.tv_nsec)*1e-9;
    }
    printf("PC microbench %s: lifted=%.6f native=%.6f speedup=%.3f\n",label,elapsed[0],elapsed[1],elapsed[0]/elapsed[1]);
}

int main(int argc,char **argv) {
    (void)argc;
    void *base=mmap((void*)VOID_GUEST_BASE,VOID_GUEST_SPAN,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0);
    if(base!=(void*)VOID_GUEST_BASE){perror("mmap");fail("reserve");}
    if(mprotect((void*)ADDR(0x10000),LIMIT-0x10000,PROT_READ|PROT_WRITE))fail("commit");
    for(unsigned i=0;i<120000;i++) {
        unsigned hl=rnd()%2048,nl=rnd()%96,alphabet=(i%3==0)?3:255;
        uint32_t h=H+(rnd()&31),n=N+(rnd()&31);
        for(unsigned j=0;j<hl;j++)MEM8(h+j)=1+rnd()%alphabet;
        for(unsigned j=0;j<nl;j++)MEM8(n+j)=1+rnd()%alphabet;
        MEM8(h+hl)=MEM8(n+nl)=0;
        if(i%4==0 && nl<=hl)memcpy((void*)ADDR(h+rnd()%(hl-nl+1)),(void*)ADDR(n),nl);
        if(i%7==0)n=h+rnd()%(hl+1);
        one(h,n,1);
    }
    /* Every one-byte search, every alignment, including high-bit bytes. */
    for(unsigned c=1;c<256;c++)for(unsigned align=0;align<8;align++)for(unsigned at=0;at<17;at++) {
        memset((void*)ADDR(H),c==1?2:1,40);MEM8(H+align+at)=c;MEM8(H+align+32)=0;
        MEM8(N)=c;MEM8(N+1)=0;one(H+align,N,1);
        MEM8(H+align+at)=c==1?2:1;one(H+align,N,1);
    }
    const char *needles[]={"","a","ab","aba","abab","aaaaaaaab","abcdefg","abcdef"};
    for(unsigned k=0;k<8;k++)for(unsigned offset=1;offset<80;offset++) {
        strcpy((char*)ADDR(N),needles[k]);
        uint32_t h=LIMIT-offset;
        memset((void*)ADDR(h),'a',offset-1);MEM8(LIMIT-1)=0;
        one(h,N,1);
    }
    for(unsigned k=0;k<8;k++) {
        uint32_t n=LIMIT-1-(uint32_t)strlen(needles[k]);
        strcpy((char*)ADDR(n),needles[k]);
        strcpy((char*)ADDR(H),"ababababaaaaaaaababcdefg");one(H,n,1);
    }
    const unsigned long_lengths[]={1,2,3,4,255,256,257,4095,4096,4097,8191};
    for(unsigned k=0;k<sizeof long_lengths/sizeof *long_lengths;k++)for(unsigned align=0;align<3;align++) {
        uint32_t h=H+align,n=N+align,len=long_lengths[k];
        memset((void*)ADDR(h),'a',16384);MEM8(h+16384)=0;
        memset((void*)ADDR(n),'b',len);MEM8(n)='z';MEM8(n+len)=0;
        one(h,n,1);
        memcpy((void*)ADDR(h+16384-len),(void*)ADDR(n),len);one(h,n,1);
    }
    /* Matches near and across page boundaries, after partial matches, and with the needle in the haystack. */
    for(unsigned k=0;k<sizeof long_lengths/sizeof *long_lengths;k++)for(int shift=-9;shift<=2;shift++) {
        uint32_t len=long_lengths[k],h=H+5,at=H+12288+(uint32_t)shift;
        /* Period 251: one start in 251 matches up to the last byte, the others fail at once. */
        for(unsigned j=0;j<24576;j++)MEM8(h+j)=1+j%251;
        MEM8(h+24576)=0;
        memcpy((void*)ADDR(N),(void*)ADDR(at+1-len),len);MEM8(N+len-1)=255;MEM8(N+len)=0;
        uint32_t old=MEM8(at);
        one(h,N,1);
        MEM8(at)=255;one(h,N,1);MEM8(h+24575)=255;one(h,N,1);
        MEM8(at)=old;one(h,N,1);one(h,h+24576-len,1);
    }
    /* A match before unreadable memory: the string has no terminator, the original never gets there. */
    {
        unsigned before=fallbacks;
        uint32_t h=LIMIT-5000;
        memset((void*)ADDR(h),'a',5000);memcpy((void*)ADDR(h+100),"needle",6);strcpy((char*)ADDR(N),"needle");
        one(h,N,0);MEM8(N)='n';MEM8(N+1)=0;one(h,N,0);
        if(!strcmp(argv[1],"on") && fallbacks!=before)fail("early match used the lift");
    }
    /* Empty needle returns even an unreadable haystack verbatim. */
    MEM8(N)=0;one(0xFFFFFFFFu,N,0);one(0,N,0);
    /* Page guard failure and stack aliases delegate to actual lift. */
    strcpy((char*)ADDR(H),"abcabc");strcpy((char*)ADDR(N),"bc");
    denied=1;one(H,N,1);denied=0;
    one(SP-8,N,0);MEM8(N)=0;one(H,SP-1,0);
    /* Intercept unsafe originals to prove unchanged-state delegation. */
    const uint32_t invalid[][2]={{0,N},{H,0},{H,0xFFFFFFFEu},{0xFFFFFFFEu,N},{H,LIMIT}};
    strcpy((char*)ADDR(N),"bc");
    for(unsigned i=0;i<5;i++) {
        g_esp=SP;MEM32(SP+4)=invalid[i][0];MEM32(SP+8)=invalid[i][1];
        cryo_native_state_save(&before_invalid);intercept=1;sub_0060E610();intercept=0;
    }
    printf("strstr %s: %u differential cases, fallback/verify calls=%u; PASS\n",argv[1],cases,fallbacks);
    if(!strcmp(argv[1],"on")) {
        bench("rare miss","xyz",'a',16384);
        bench("late match","xyz",'a',16000);
        bench("dense prefix miss","aaaaz",'a',16384);
    }
    return 0;
}
