#include "recomp_types.h"
#include <sys/mman.h>
#include <time.h>
#include <assert.h>
uint32_t g_eax,g_ecx,g_edx,g_ebx,g_esp,g_ebp,g_esi,g_edi,g_mxcsr;
uint32_t g_flag_k,g_flag_a,g_flag_b,g_flag_cf,g_backedges;
xmm_t g_xmm[8];
void (*recomp_yield_hook)(void);
#include "../android/host/cryo_fmod_ssemix.inc"
#include "bodies.inc"
#include "tables.inc"
#define SIZE 0x180000
static unsigned char initial[SIZE],expected[SIZE];
static uint32_t rng=12345;
static uint32_t rnd(void) { rng^=rng<<13; rng^=rng>>17; return rng^=rng<<5; }
static void setup(unsigned frames,uint32_t step,unsigned stride,unsigned kind)
{
    for(unsigned i=0;i<SIZE;i+=4) MEM32(i)=rnd();
    memcpy(GPTR(0x0A081400),tables,48);
    g_eax=rnd();g_ecx=rnd();g_edx=rnd();g_ebx=rnd();
    g_esi=rnd();g_edi=rnd();g_ebp=rnd();g_esp=0x170000;
    for(unsigned i=0;i<8;i++) for(unsigned j=0;j<4;j++) g_xmm[i].u32[j]=rnd();
    g_flag_k=FK_NONE;g_flag_a=g_flag_b=g_flag_cf=0;
    MEM32(g_esp)=0;
    MEM32(g_esp+4)=kind==1?0x40004:kind==2?0x40000:0xc0000;
    MEM32(g_esp+8)=frames;MEM32(g_esp+12)=0x10000;
    MEM32(g_esp+16)=0x11000; MEM32(g_esp+20)=0x12000;
    MEM32(0x11000)=rnd();MEM32(0x11004)=0x40000/4;
    MEM32(0x12000)=step;MEM32(0x12004)=stride;
}
struct regs { uint32_t r[12];xmm_t x[8]; };
static struct regs save(void) {
 struct regs s={{g_eax,g_ecx,g_edx,g_ebx,g_esp,g_ebp,g_esi,g_edi,g_flag_k,g_flag_a,g_flag_b,g_flag_cf}};
 memcpy(s.x,g_xmm,sizeof g_xmm);return s;
}
static void restore(struct regs s) {
 g_eax=s.r[0];g_ecx=s.r[1];g_edx=s.r[2];g_ebx=s.r[3];g_esp=s.r[4];g_ebp=s.r[5];g_esi=s.r[6];g_edi=s.r[7];
 g_flag_k=s.r[8];g_flag_a=s.r[9];g_flag_b=s.r[10];g_flag_cf=s.r[11];memcpy(g_xmm,s.x,sizeof g_xmm);
}
static double now(void) { struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9; }
int main(void) {
 assert(mmap((void*)VOID_GUEST_BASE,SIZE,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE|MAP_FIXED,-1,0)!=(void*)-1);
 assert(mmap((void*)(VOID_GUEST_BASE+0x0A081000),0x1000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 setup(1024,0x80000000u,1,0);
 uint32_t p=0,s=0x10000,d=0xc0000,n=512;
 setenv("CRYO_FMOD_SSEMIX_NATIVE","0",1);ssemix_mode=-1;
 assert(!void_cryo_fmod_ssemix(&p,&s,&d,&n,0x80000000u,1,0x160000));
 assert(p==0 && s==0x10000 && d==0xc0000 && n==512);
 setenv("CRYO_FMOD_SSEMIX_NATIVE","1",1);ssemix_mode=-1;
 assert(void_cryo_fmod_ssemix(&p,&s,&d,&n,0x80000000u,1,0x160000));
 assert(n==1 && d==0xc0000+511*16 && s==0x10000+1533 && p==0);
 n=512;s=0x160000/4;
 assert(!void_cryo_fmod_ssemix(&p,&s,&d,&n,1,1,0x160000));
 unsigned sizes[]={0,1,2,3,4,7,31,255,1024,2048,4096,4098};
 unsigned steps[]={0,1,0x40000000,0x80000000,0xffffffff};
 unsigned cases=0;
 for(unsigned seed=0;seed<8;seed++) for(unsigned n=0;n<12;n++) for(unsigned st=0;st<5;st++) for(unsigned stride=0;stride<5;stride++) for(unsigned kind=0;kind<3;kind++) {
  setup(sizes[n],steps[st],stride==4?17:stride,kind);struct regs before=save();
  memcpy(initial,GPTR(0),SIZE);ssemix_mode=0;lifted();struct regs want=save();memcpy(expected,GPTR(0),SIZE);
  memcpy(GPTR(0),initial,SIZE);restore(before);ssemix_mode=1;native();struct regs got=save();
  if(memcmp(&want,&got,sizeof want)||memcmp(expected,GPTR(0),SIZE)) {fprintf(stderr,"FAIL seed=%u frames=%u step=%x stride=%u kind=%u\n",seed,sizes[n],steps[st],stride,kind);return 1;} ++cases;
 }
 printf("PASS %u full-function cases: whole arena, integer registers, lazy flags, all XMM bits\n",cases);
 setup(1024,0x8ccccccd,1,0);struct regs before=save();
 for(unsigned trial=0;trial<3;trial++) {
  double elapsed[2];
  for(unsigned mode=0;mode<2;mode++) {
   ssemix_mode=mode;double start=now();
   for(unsigned i=0;i<20000;i++) {restore(before);MEM32(0x11000)=0x12345678;MEM32(0x11004)=0x10000; if(mode) native(); else lifted();}
   elapsed[mode]=now()-start;
  }
  printf("-O2 trial=%u lifted=%.6f native=%.6f speedup=%.3fx\n",trial,elapsed[0],elapsed[1],elapsed[0]/elapsed[1]);
 }
 return 0;
}
