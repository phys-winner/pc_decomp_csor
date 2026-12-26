#include "recomp_types.h"
#include <sys/mman.h>
#include <time.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
uint32_t g_eax,g_ecx,g_edx,g_ebx,g_esp,g_ebp,g_esi,g_edi,g_mxcsr;
uint32_t g_flag_k,g_flag_a,g_flag_b,g_flag_cf,g_backedges;
uint64_t g_mm[8],g_fp_round_mask,g_fp_store_mask;
double g_st_win[RECOMP_X87_SLOTS];int64_t g_st_i64_win[RECOMP_X87_SLOTS];
int g_fp_sp,g_fp_top,void_fpu_cmp;uint16_t g_fpu_cw;
void (*recomp_yield_hook)(void);
void void_fatal(const char *s,...) { fprintf(stderr,"%s\n",s);abort(); }
void void_log(const char *s,...) { (void)s; }
void recomp_x87_violation(uint32_t va,int found,int expected) {fprintf(stderr,"x87 protocol %x: %d != %d\n",va,found,expected);abort();}
#include "baseline.inc"
#include "kernel.inc"
#define SIZE 0x100000
#define BP 0xf0000
static unsigned char initial[SIZE],expected[SIZE];
static uint32_t rng;
static uint32_t rnd(void) { rng^=rng<<13;rng^=rng>>17;return rng^=rng<<5; }
static void putf(uint32_t p,float f) { memcpy(GPTR(p),&f,4); }
static float audio(unsigned kind) {uint32_t b;if(kind==1)b=rnd()&0x807fffff;else if(kind==2)b=(rnd()&0x807fffff)|((rnd()%253+1)<<23);else return (int32_t)rnd()*(0.1/2147483648.0);float f;memcpy(&f,&b,4);return f;}
struct state {uint32_t r[12],mxcsr;uint64_t mm[8];int top,cmp,sp;uint16_t cw;uint64_t masks[2];double st[8];int64_t sh[8];};
static struct state save(void) {struct state s={.r={g_eax,g_ecx,g_edx,g_ebx,g_esp,g_esi,g_edi,g_ebp,g_flag_k,g_flag_a,g_flag_b,g_flag_cf},.mxcsr=g_mxcsr,.top=g_fp_top,.cmp=void_fpu_cmp,.sp=g_fp_sp,.cw=g_fpu_cw,.masks={g_fp_round_mask,g_fp_store_mask}};memcpy(s.st,g_st,sizeof s.st);memcpy(s.sh,g_st_i64,sizeof s.sh);memcpy(s.mm,g_mm,sizeof s.mm);return s;}
static void restore(struct state s) {g_eax=s.r[0];g_ecx=s.r[1];g_edx=s.r[2];g_ebx=s.r[3];g_esp=s.r[4];g_esi=s.r[5];g_edi=s.r[6];g_ebp=s.r[7];g_flag_k=s.r[8];g_flag_a=s.r[9];g_flag_b=s.r[10];g_flag_cf=s.r[11];g_mxcsr=s.mxcsr;g_fp_sp=s.sp;g_fp_top=s.top;void_fpu_cmp=s.cmp;g_fpu_cw=s.cw;g_fp_round_mask=s.masks[0];g_fp_store_mask=s.masks[1];memcpy(g_st,s.st,sizeof s.st);memcpy(g_st_i64,s.sh,sizeof s.sh);memcpy(g_mm,s.mm,sizeof s.mm);}
static void setup(unsigned count,unsigned seed,unsigned kind) {
 rng=seed+1;for(unsigned i=0;i<SIZE;i+=4)putf(i,audio(kind));
 g_eax=count;g_ecx=rnd();g_edx=rnd();g_ebx=0x50000;g_esp=BP-0x450;g_ebp=BP;g_esi=0x10000;g_edi=rnd();
 if(seed%5==1)g_esi=g_ebx; if(seed%5==2)g_esi=g_ebx+4; if(seed%5==3)g_ebx=BP-0x480; if(seed%5==4)g_esi=BP-0x460;
 g_flag_k=FK_CMP;g_flag_a=rnd();g_flag_b=rnd();g_flag_cf=rnd()&1;g_mxcsr=0x1f80;
 for(unsigned i=0;i<8;i++){g_mm[i]=rnd();}
 memset(g_st_win,0,sizeof g_st_win);memset(g_st_i64_win,0,sizeof g_st_i64_win);g_fp_sp=128;g_fp_top=0;void_fpu_cmp=(int)(rnd()%4)-1;
 for(unsigned i=0;i<8;i++){g_st[i]=audio(0);g_st_i64[i]=(int64_t)(((uint64_t)rnd()<<32)|rnd());}
}
static void (*const base[])(void)={baseline_0,baseline_1,baseline_2,baseline_3,baseline_4,baseline_5,baseline_6,baseline_7};
static void (*const kernels[])(uint32_t*)={gainloop_0,gainloop_1,gainloop_2,gainloop_3,gainloop_4,gainloop_5,gainloop_6,gainloop_7};
static __attribute__((noinline)) void native(unsigned path) {uint32_t r[]={g_eax,g_ecx,g_edx,g_ebx,g_esp,g_esi,g_edi,g_ebp,g_flag_k,g_flag_a,g_flag_b,g_flag_cf};if(path==0||path==1){if(!void_cryo_fmod_gainloop(r,path)){base[path]();return;}}else kernels[path](r);g_eax=r[0];g_ecx=r[1];g_edx=r[2];g_ebx=r[3];g_esp=r[4];g_esi=r[5];g_edi=r[6];g_ebp=r[7];g_flag_k=r[8];g_flag_a=r[9];g_flag_b=r[10];g_flag_cf=r[11];}
static double now(void) {struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(void) {
 assert(mmap((void*)VOID_GUEST_BASE,SIZE,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 uint32_t rejected[12]={0};unsetenv("CRYO_FMOD_GAINLOOP_NATIVE");assert(!void_cryo_fmod_gainloop(rejected,0));assert(gainloop_mode==1);
 setenv("CRYO_FMOD_GAINLOOP_NATIVE","0",1);gainloop_mode=-1;assert(!void_cryo_fmod_gainloop(rejected,0));assert(gainloop_mode==0);
 unsetenv("CRYO_FMOD_GAINLOOP_NATIVE");gainloop_mode=-1;rejected[0]=1025;assert(!void_cryo_fmod_gainloop(rejected,0));assert(gainloop_mode==1);
 rejected[0]=32;assert(!void_cryo_fmod_gainloop(rejected,8));g_fp_top=1;assert(!void_cryo_fmod_gainloop(rejected,0));g_fp_top=0;
 unsigned cases=0;unsigned counts[]={1,2,3,7,31,128,256};
 for(unsigned path=0;path<8;path++)for(unsigned seed=0;seed<70;seed++)for(unsigned pc=0;pc<3;pc++)for(unsigned rc=0;rc<4;rc++)for(unsigned kind=0;kind<3;kind++) {
  setup(counts[seed%7],seed,kind);g_fpu_cw=0x7f|((pc==0?0:pc==1?2:3)<<8)|(rc<<10);g_fp_round_mask=g_fp_store_mask=~0ull;
  struct state entry=save();memcpy(initial,GPTR(0),SIZE);base[path]();struct state want=save();memcpy(expected,GPTR(0),SIZE);
  restore(entry);memcpy(GPTR(0),initial,SIZE);native(path);struct state got=save();
  if(memcmp(&want,&got,sizeof want)||memcmp(expected,GPTR(0),SIZE)){fprintf(stderr,"FAIL path=%u seed=%u pc=%u rc=%u kind=%u\n",path,seed,pc,rc,kind);for(unsigned i=0;i<12;i++)if(want.r[i]!=got.r[i])fprintf(stderr,"reg %u %x %x\n",i,want.r[i],got.r[i]);for(unsigned i=0;i<SIZE;i++)if(expected[i]!=MEM8(i)){fprintf(stderr,"memory %x %x %x\n",i,expected[i],MEM8(i));break;}return 1;}cases++;
 }
 printf("PASS gain closed loops cases=%u\n",cases);fflush(stdout);
 unsigned blocks[]={8,32,128,256,512};
 for(unsigned path=0;path<8;path++)for(unsigned bi=0;bi<5;bi++)for(unsigned trial=0;trial<3;trial++) {unsigned count=blocks[bi];double elapsed[2];for(unsigned m=0;m<2;m++){setup(count,0,0);double start=now();for(unsigned i=0;i<20000;i++){g_eax=count;g_esi=0x10000;g_ebx=0x50000;if(m)native(path);else base[path]();}elapsed[m]=now()-start;}printf("BENCH path=%u iterations=%u trial=%u locals=%.6f native=%.6f speedup=%.3f\n",path,count,trial,elapsed[0],elapsed[1],elapsed[0]/elapsed[1]);fflush(stdout);}
}
