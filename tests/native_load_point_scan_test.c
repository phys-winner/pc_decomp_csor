#include "native_rt.h"
#include <sys/mman.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
void point_oracle(void);
void sub_00408134(void);
int cryo_load_point_scan(void);
enum { LO=0x10000, OBJ=0x20000, SP=0x100000, IDS=0x1b91f38, XY=0x1beddb0,
       HI=0x1bf0000, MAX=512, ID_N=(MAX+2)*4, XY_N=(MAX+2)*8 };
static unsigned seed=0x12387654,cases,denied;
static const char *mode;
static unsigned rnd(void) { seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed; }
static void fail(const char *s) { fprintf(stderr,"case %u mode %s: %s\n",cases,mode,s);exit(1); }
void void_log(const char *fmt,...) {
    char buf[1024];va_list ap;va_start(ap,fmt);vsnprintf(buf,sizeof buf,fmt,ap);va_end(ap);
    if(strstr(buf,"mismatch=") && !strstr(buf,"mismatch=0 "))fail(buf);
}
int void_vm_readable(uint32_t p,uint32_t n) {
    return !denied && p>=LO && (uint64_t)p+n<=HI;
}
int void_vm_writable(uint32_t p,uint32_t n) {
    return !denied && p>=LO && (uint64_t)p+n<=HI;
}
static void state_init(void) {
    g_eax=rnd();g_ecx=rnd();g_edx=rnd();g_esp=SP;g_ebx=rnd();g_esi=rnd();g_edi=rnd();g_ebp=rnd();
    g_flag_k=FK_CMP;g_flag_a=rnd();g_flag_b=rnd();g_flag_cf=rnd()&1;g_cur_func=0;
    g_backedges=rnd()&0xffff;
    g_fp_sp=128;g_fp_top=rnd()%6;g_fpu_cw=rnd();g_fpu_sw=rnd();g_fpu_c1=rnd()&1;
    g_fpu_top_bias=rnd()&7;g_fpu_irregular=rnd()&1;g_fpu_fast_limit=g_fpu_irregular?0:8;
    g_fpu_tw=rnd();void_fpu_cmp=(int)(rnd()%4)-1;
    for(unsigned i=0;i<256;i++){
        uint64_t bits=((uint64_t)rnd()<<32)|rnd();memcpy(&g_st_win[i],&bits,8);
        g_st_i64_win[i]=((uint64_t)rnd()<<32)|rnd();
    }
    for(unsigned i=0;i<8;i++)g_mm[i]=((uint64_t)rnd()<<32)|rnd();
    memset((void*)ADDR(SP-64),0xac,96);
}
static unsigned char old_obj[512],old_id[ID_N],old_xy[XY_N],old_stack[96];
static unsigned char out_obj[512],out_id[ID_N],out_xy[XY_N],out_stack[96];
static void save_memory(void) {
    memcpy(old_obj,(void*)ADDR(OBJ),512);memcpy(old_id,(void*)ADDR(IDS-4),ID_N);
    memcpy(old_xy,(void*)ADDR(XY-8),XY_N);memcpy(old_stack,(void*)ADDR(SP-64),96);
}
static void restore_memory(void) {
    memcpy((void*)ADDR(OBJ),old_obj,512);memcpy((void*)ADDR(IDS-4),old_id,ID_N);
    memcpy((void*)ADDR(XY-8),old_xy,XY_N);memcpy((void*)ADDR(SP-64),old_stack,96);
}
static void one(unsigned n,unsigned pattern) {
    CryoNativeState in,a,b;
    double fp[256],out_fp[256];int64_t shadow[256],out_shadow[256];
    state_init();
    memset((void*)ADDR(OBJ),0xa5,512);memset((void*)ADDR(IDS-4),0xd7,ID_N);
    memset((void*)ADDR(XY-8),0x6d,XY_N);
    uint32_t key=(cases&1)?rnd():rnd()%16;
    if((cases&63)==0)key=UINT32_MAX;
    if((cases&63)==1)key=0x80000000u;
    MEM32(OBJ+0xf0)=n;MEM32(SP)=0xdeadbeef;MEM32(SP+4)=OBJ;MEM32(SP+16)=key;
    float x=(int)(rnd()%10000)*0.125f,y=(int)(rnd()%10000)*0.25f;
    *(float*)ADDR(SP+8)=x;*(float*)ADDR(SP+12)=y;*(double*)ADDR(0x681c50)=0.001;
    for(unsigned i=0;i<n;i++){
        MEM32(IDS+i*4)=pattern==0?key+16:rnd()%16;
        *(float*)ADDR(XY+i*8)=x+1.0f;*(float*)ADDR(XY+i*8+4)=y+1.0f;
    }
    if(n && pattern>=2){
        unsigned at=pattern==2?0:pattern==3?n-1:rnd()%n;
        MEM32(IDS+at*4)=key;*(float*)ADDR(XY+at*8)=x;*(float*)ADDR(XY+at*8+4)=y;
        if(pattern==5)MEM32(XY+at*8)=0x7fc12345;
        if(pattern==6)MEM32(XY+at*8)=0x7f812345;
        if(pattern==7)*(double*)ADDR(0x681c50)=-1.0;
        if(pattern==8){MEM32(SP+8)=0x80000000;MEM32(XY+at*8)=0;}
    }
    cryo_native_state_save(&in);save_memory();
    memcpy(fp,g_st_win,sizeof fp);memcpy(shadow,g_st_i64_win,sizeof shadow);
    sub_00408134();cryo_native_state_save(&a);
    memcpy(out_obj,(void*)ADDR(OBJ),512);memcpy(out_id,(void*)ADDR(IDS-4),ID_N);
    memcpy(out_xy,(void*)ADDR(XY-8),XY_N);memcpy(out_stack,(void*)ADDR(SP-64),96);
    memcpy(out_fp,g_st_win,sizeof fp);memcpy(out_shadow,g_st_i64_win,sizeof shadow);
    uint32_t cur=g_cur_func;
    cryo_native_state_restore(&in);restore_memory();
    memcpy(g_st_win,fp,sizeof fp);memcpy(g_st_i64_win,shadow,sizeof shadow);g_cur_func=0;
    point_oracle();cryo_native_state_save(&b);
    const char *diff=cryo_native_state_diff(&a,&b);if(diff)fail(diff);
    if(a.raw_sw!=b.raw_sw || a.raw_tw!=b.raw_tw || a.irregular!=b.irregular || cur!=g_cur_func)fail("raw metadata");
    if(memcmp(out_obj,(void*)ADDR(OBJ),512))fail("object/canaries");
    if(memcmp(out_id,(void*)ADDR(IDS-4),ID_N))fail("ID array/canaries");
    if(memcmp(out_xy,(void*)ADDR(XY-8),XY_N))fail("XY array/canaries");
    if(memcmp(out_stack,(void*)ADDR(SP-64),96))fail("stack above and below ESP");
    if(memcmp(out_fp,g_st_win,sizeof fp)||memcmp(out_shadow,g_st_i64_win,sizeof shadow))fail("full FP window");
    ++cases;
}
static void kernel_case(unsigned start,unsigned count,unsigned key,int expect) {
    CryoNativeState in,out;
    state_init();g_edx=start;g_esi=count;g_edi=key;
    save_memory();cryo_native_state_save(&in);
    int taken=cryo_load_point_scan();
    int enabled=!strcmp(mode,"on")||!strcmp(mode,"verify")||!strcmp(mode,"verify-helper");
    if(taken!=(expect&&enabled))fail("kernel path selection");
    if(!taken){
        cryo_native_state_save(&out);if(cryo_native_state_diff(&in,&out))fail("fallback changed state");
    }else{
        unsigned cursor=start;while(cursor<count&&MEM32(IDS+cursor*4)!=key)cursor++;
        if(g_edx!=cursor||g_flag_k!=FK_CMP||g_flag_a!=cursor||g_flag_b!=count||g_flag_cf!=(cursor<count))fail("scan exit state");
    }
    if(memcmp(old_obj,(void*)ADDR(OBJ),512)||memcmp(old_id,(void*)ADDR(IDS-4),ID_N)||
       memcmp(old_xy,(void*)ADDR(XY-8),XY_N)||memcmp(old_stack,(void*)ADDR(SP-64),96))fail("kernel wrote memory");
    ++cases;
}
static void bench(void) {
    enum { COUNT=20000 };
    double elapsed[2];
    state_init();g_fp_top=0;g_fpu_irregular=0;g_fpu_fast_limit=8;g_fpu_sw=0;
    g_fpu_cw=0x27f;g_fpu_tw=0xffff;g_fpu_top_bias=0;void_fpu_cmp=0;
    for(unsigned i=0;i<512;i++)MEM32(IDS+i*4)=0;
    for(unsigned native=0;native<2;native++){
        struct timespec a,b;clock_gettime(CLOCK_MONOTONIC,&a);
        for(unsigned i=0;i<COUNT;i++){
            g_esp=SP;MEM32(SP+4)=OBJ;MEM32(SP+8)=0;MEM32(SP+12)=0;MEM32(SP+16)=999;
            MEM32(OBJ+0xf0)=512;
            if(native)sub_00408134();else point_oracle();
        }
        clock_gettime(CLOCK_MONOTONIC,&b);
        elapsed[native]=(double)(b.tv_sec-a.tv_sec)+(b.tv_nsec-a.tv_nsec)*1e-9;
    }
    printf("PC full lookup microbench: lifted=%.6f native=%.6f speedup=%.3f (512 unequal keys, %u calls)\n",
           elapsed[0],elapsed[1],elapsed[0]/elapsed[1],COUNT);
}
int main(int argc,char **argv) {
    mode=argc>1?argv[1]:"on";
    if(mmap((void*)ADDR(LO),HI-LO,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)==MAP_FAILED){perror("mmap");return 2;}
    for(unsigned n=0;n<=128;n++)for(unsigned pattern=0;pattern<9;pattern++)one(n,pattern);
    for(unsigned i=0;i<100000;i++)one(rnd()%129,rnd()%9);
    one(512,0);one(512,3);
    for(unsigned i=0;i<512;i++)MEM32(IDS+i*4)=i;
    kernel_case(0,512,999,1);kernel_case(17,512,499,1);kernel_case(18,512,18,0);
    kernel_case(512,512,999,0);kernel_case(0,0,999,0);kernel_case(0,1048577,999,0);
    kernel_case(UINT32_MAX,512,999,0);
    denied=1;kernel_case(0,512,999,0);denied=0;
    printf("PASS point_scan mode=%s differential=%u (100000 randomized, 1161 boundary, 2 large, 8 kernel guards)\n",mode,cases);
    if(!strcmp(mode,"on"))bench();
    return 0;
}
