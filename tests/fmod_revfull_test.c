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
#include "butterfly.inc"
#include "cryo_fmod_reverb.inc"
#include "baseline.inc"
#include "kernel.inc"
#include "constants.inc"
#define SIZE 0x100000
#define STATE 0x10000
#define BP 0xf0000
static unsigned char initial[SIZE],expected[SIZE];
static uint32_t rng=12345;
static uint32_t rnd(void) { rng^=rng<<13;rng^=rng>>17;return rng^=rng<<5; }
static void putf(uint32_t p,float f) { memcpy(GPTR(p),&f,4); }
static float audio(unsigned kind) { if(kind==2) { uint32_t a[]={0,0x80000000,1,0x80000001,0x7f800000,0xff800000,0x7fc01234,0x7f801234};uint32_t b=a[rnd()%8];float f;memcpy(&f,&b,4);return f;} if(kind==1) { uint32_t b=(rnd()&0x807fffff);float f;memcpy(&f,&b,4);return f;} return (int32_t)rnd()*(0.1/2147483648.0); }
static void setup(unsigned frames,unsigned channels,unsigned seed,unsigned kind) {
 rng=seed+1;
 for(unsigned i=0;i<SIZE;i+=4)putf(i,audio(kind));
 memset(GPTR(STATE),0,0x600);
 for(unsigned i=0;i<0x2cc;i+=4)putf(STATE+i,((int)(rnd()%201)-100)*0.001f);
 unsigned mask=(1u<<(seed%8))-1;
 MEM32(STATE+4)=0x20000; MEM32(STATE+0x1f0)=BP-0xd8;MEM32(STATE+0x1f4)=0x25000;
 MEM32(STATE+0x438)=0x30000;MEM32(STATE+0x50c)=0x31000;
 MEM32(STATE+0x4bc)=mask;MEM32(STATE+0x54c)=mask;MEM32(STATE+0x2cc)=seed%9;
 MEM32(STATE+0x550)=rnd()&mask;
 for(unsigned i=0;i<9;i++) { MEM32(STATE+0x4c0+i*4)=rnd()&mask;MEM32(STATE+0x4e8+i*4)=rnd()&mask;MEM32(STATE+0x554+i*4)=rnd()&mask;MEM8(STATE+0x4ac+i)=rnd()&1; }
 for(unsigned i=0;i<8;i++) {MEM32(STATE+0x2d0+i*4)=0x40000+i*0x1000;MEM32(STATE+0x398+i*4)=mask; MEM32(STATE+0x418+i*4)=mask+1;MEM32(STATE+0x3b8+i*4)=rnd()&mask;MEM32(STATE+0x338+i*4)=rnd()&mask;MEM32(STATE+0x358+i*4)=rnd()&mask;}
 for(unsigned i=0;i<2;i++) {MEM32(STATE+0x570+i*4)=0x50000+i*0x1000;MEM32(STATE+0x590+i*4)=mask;MEM32(STATE+0x598+i*4)=rnd()&mask;MEM32(STATE+0x5a0+i*4)=rnd()&mask;}
 if(seed%5==1)MEM32(STATE+0x574)=MEM32(STATE+0x570);
 if(seed%5==2)for(unsigned i=1;i<8;i++)MEM32(STATE+0x2d0+i*4)=MEM32(STATE+0x2d0);
 if(seed%5==3)MEM32(STATE+0x1f4)=MEM32(STATE+0x1f0);
 const unsigned flags[]={0x10,0x27c,0x294,0x2a4,0x2b8,0x328,0x329,0x32a,0x32b,0x32c,0x32d,0x32e,0x32f};
 for(unsigned i=0;i<sizeof(flags)/sizeof(*flags);i++)MEM8(STATE+flags[i])=rnd()&1;
 g_eax=rnd();g_ecx=0;g_edx=0;g_ebx=rnd();g_esp=BP-0xe4;g_ebp=BP;g_esi=STATE;g_edi=frames;
 MEM32(BP+8)=0x60000;MEM32(BP+12)=0x80000;MEM32(BP+16)=channels;MEM32(BP+20)=frames;MEM32(BP+24)=0;putf(BP+28,seed%3==0?1.0f:0.3f);MEM32(BP+32)=rnd()&0xff;
 if(seed%5==4)MEM32(BP+8)=0x80004;
 putf(BP-0x20,1.0f/frames);
 memset(g_st_win,0,sizeof g_st_win);memset(g_st_i64_win,0,sizeof g_st_i64_win);g_fp_sp=128;g_fp_top=0;void_fpu_cmp=0;
}
static void native(void) {uint32_t r[]={g_eax,g_ecx,g_edx,g_ebx,g_esp,g_esi,g_edi,g_ebp,0,0,0,0};if(!void_cryo_fmod_revfull(r)){baseline();return;}g_eax=r[0];g_ecx=r[1];g_edx=r[2];g_ebx=r[3];g_esp=r[4];g_esi=r[5];g_edi=r[6];g_ebp=r[7];g_flag_k=r[8];g_flag_a=r[9];g_flag_b=r[10];g_flag_cf=r[11];}
struct regs {uint32_t r[12];int top,cmp,sp;uint16_t cw;uint64_t masks[2];double st[8];int64_t sh[8];};
static struct regs save(void) {struct regs s={.r={g_eax,g_ecx,g_edx,g_ebx,g_esp,g_esi,g_edi,g_ebp,g_flag_k,g_flag_a,g_flag_b,g_flag_cf},.top=g_fp_top,.cmp=void_fpu_cmp,.sp=g_fp_sp,.cw=g_fpu_cw,.masks={g_fp_round_mask,g_fp_store_mask}};memcpy(s.st,g_st,sizeof s.st);memcpy(s.sh,g_st_i64,sizeof s.sh);return s;}
static double now(void) {struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(int argc,char **argv) {
 assert(mmap((void*)VOID_GUEST_BASE,SIZE,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 assert(mmap((void*)(VOID_GUEST_BASE+0xa092000),0x2000,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 memcpy(GPTR(0xa092300),constants,sizeof constants);
 cryo_fmod_reverb_mode=0;mode=1;
 unsetenv("CRYO_FMOD_REVERB_FULL_NATIVE");uint32_t rejected[12]={0};assert(!void_cryo_fmod_revfull(rejected));assert(revfull_mode==1);
 setenv("CRYO_FMOD_REVERB_FULL_NATIVE","0",1);revfull_mode=-1;assert(!void_cryo_fmod_revfull(rejected));assert(revfull_mode==0);
 setenv("CRYO_FMOD_REVERB_FULL_NATIVE","1",1);revfull_mode=-1;assert(!void_cryo_fmod_revfull(rejected));assert(revfull_mode==1);
 unsigned cases=0; unsigned counts[]={1,2,3,7,31,128,1024};unsigned chans[]={1,2,4,6,8};
 for(unsigned seed=0;seed<512;seed++)for(unsigned pc=0;pc<3;pc++)for(unsigned rc=0;rc<4;rc++)for(unsigned k=0;k<(argc>1?3:2);k++) {
  unsigned n=counts[seed%7],ch=chans[(seed/7)%5];
  g_fpu_cw=0x7f | ((pc==0?0:pc==1?2:3)<<8) | (rc<<10);g_fp_round_mask=g_fp_store_mask=~0ull;
  setup(n,ch,seed,k);memcpy(initial,GPTR(0),SIZE);baseline();struct regs want=save();memcpy(expected,GPTR(0),SIZE);
  setup(n,ch,seed,k);memcpy(GPTR(0),initial,SIZE);native();struct regs got=save();
  if(memcmp(&want,&got,sizeof want)||memcmp(expected,GPTR(0),SIZE)) {fprintf(stderr,"FAIL seed=%u pc=%u rc=%u kind=%u frames=%u channels=%u\n",seed,pc,rc,k,n,ch);for(unsigned i=0;i<12;i++)if(want.r[i]!=got.r[i])fprintf(stderr,"reg %u %x %x\n",i,want.r[i],got.r[i]);for(unsigned i=0;i<SIZE;i++)if(expected[i]!=MEM8(i)){fprintf(stderr,"memory %x %x %x\n",i,expected[i],MEM8(i));break;}fprintf(stderr,"cmp %d %d top %d %d\n",want.cmp,got.cmp,want.top,got.top);return 1;}cases++;
 }
 printf("PASS cases=%u\n",cases);
 for(unsigned ch=2;ch<=8;ch+=6)for(unsigned trial=0;trial<3;trial++) {double elapsed[2];for(unsigned m=0;m<2;m++){setup(1024,ch,37,0);double start=now();for(unsigned i=0;i<2000;i++){g_ecx=0;g_edx=0;g_edi=1024;MEM32(BP+24)=0;putf(BP-0x20,1.0f/1024);if(m)native();else baseline();}elapsed[m]=now()-start;}printf("BENCH ch=%u trial=%u locals=%.6f native=%.6f speedup=%.3f\n",ch,trial,elapsed[0],elapsed[1],elapsed[0]/elapsed[1]);}
}

