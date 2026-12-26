#include "recomp_types.h"
#include <sys/mman.h>
#include <time.h>
#include <assert.h>
uint32_t g_eax,g_ecx,g_edx,g_ebx,g_esp,g_ebp,g_esi,g_edi,g_mxcsr;
uint32_t g_flag_k,g_flag_a,g_flag_b,g_flag_cf,g_backedges,g_cur_func;
xmm_t g_xmm[8]; uint64_t g_mm[8];
double g_st[8]; int64_t g_st_i64[8]; int g_fp_top,void_fpu_cmp;
uint16_t g_fpu_cw;
void (*recomp_yield_hook)(void);
static unsigned cpuid_sse=1, accepted[8];
void void_cpuid(uint32_t leaf,uint32_t subleaf) {
 (void)subleaf; assert(leaf==1);
 g_eax=0x00a20f12;g_ebx=0x08100800;g_ecx=0x7ef8320b;
 g_edx=cpuid_sse?0x178bfbff:0x158bfbff;
}
/* The sole external dependency is the CRT fabs import (cdecl double). */
static void guest_fabs(void) { double v;memcpy(&v,GPTR(g_esp+4),8);fp_push(fabs(v));g_esp+=4; }
recomp_func_t void_resolve_site(recomp_icache_t *site,uint32_t va) {
 assert(va==0xf0000000);site->key=~va;site->fn=guest_fabs;return guest_fabs;
}
#define void_cryo_fmod_gainmix gainmix_impl
#include "../android/host/cryo_fmod_gainmix.inc"
#undef void_cryo_fmod_gainmix
int void_cryo_fmod_gainmix(uint32_t *s,uint32_t *d,uint32_t *n,uint32_t f,unsigned p) {
 int ok=gainmix_impl(s,d,n,f,p);if(ok)++accepted[p];return ok;
}
#include "bodies.inc"
#define SIZE 0x180000
static unsigned char initial[SIZE],expected[SIZE];
static uint32_t rng=12345;
static uint32_t rnd(void) { rng^=rng<<13;rng^=rng>>17;return rng^=rng<<5; }
static void putf(uint32_t p,float f) {memcpy(GPTR(p),&f,4);}
static void setup(unsigned frames,unsigned out,unsigned in,unsigned ramp,unsigned matrix,unsigned alias,unsigned special) {
 for(unsigned i=0;i<frames*in+1;i++)putf(0x40000+i*4,((int)(rnd()%200001)-100000)/65536.f);
 for(unsigned i=0;i<frames*out+1;i++)putf((alias?0x40004:0xc0000)+i*4,((int)(rnd()%200001)-100000)/65536.f);
 for(unsigned i=0x16f800;i<0x170040;i+=4)MEM32(i)=rnd();
 g_eax=rnd();g_ecx=0x1000;g_edx=rnd();g_ebx=rnd();g_esi=rnd();g_edi=rnd();g_ebp=rnd();g_esp=0x170000;
 for(unsigned i=0;i<8;i++) {for(unsigned j=0;j<4;j++)g_xmm[i].u32[j]=rnd();g_st[i]=(int)rnd()/65536.;g_st_i64[i]=(int64_t)rnd()<<16;g_mm[i]=rnd();}
 g_fp_top=3;g_fpu_cw=0x37f;void_fpu_cmp=-1;g_mxcsr=0x1f80;
 g_flag_k=FK_NONE;g_flag_a=g_flag_b=g_flag_cf=0;
 MEM32(g_esp)=0;MEM32(g_esp+4)=alias?0x40004:0xc0000;MEM32(g_esp+8)=0x40000;
 MEM32(g_esp+12)=out;MEM32(g_esp+16)=in;MEM32(g_esp+20)=frames;
 MEM16(0x101c)=out;MEM16(0x101e)=in;MEM16(0x10e8)=ramp;
 putf(0x10ec,special==1?0.f:matrix==3?1.f:.75f);
 for(unsigned r=0;r<16;r++) {
  MEM32(0x1020+4*r)=0x12000+64*r;
  MEM32(0x1060+4*r)=matrix==2?0:0x10000+64*r;
  MEM32(0x10a0+4*r)=0x11000+64*r;
  for(unsigned c=0;c<16;c++) {
   float v=(matrix==0||matrix==3)?(r==c?(matrix==3?1.f:.8f):0.f):((int)(rnd()%2001)-1000)/1024.f;
   putf(0x10000+64*r+4*c,v);putf(0x11000+64*r+4*c,.00001f);putf(0x12000+64*r+4*c,v/(matrix==3?1.f:.75f));
  }
 }
 if(special>=2) {
  static const uint32_t bits[]={0,0x80000000,1,0x80000001,0x007fffff,0x7f7fffff,0x7f800000,0xff800000,0x7fc12345,0x7f812345};
  for(unsigned i=0;i<frames*in;i++)MEM32(0x40000+i*4)=bits[i%10];
 }
}
struct regs {uint32_t r[14];xmm_t x[8];double st[8];int64_t shadow[8];uint64_t mm[8];};
static struct regs save(void) {
 struct regs s={0};uint32_t r[]={g_eax,g_ecx,g_edx,g_ebx,g_esp,g_ebp,g_esi,g_edi,g_flag_k,g_flag_a,g_flag_b,g_flag_cf,g_mxcsr,(uint32_t)void_fpu_cmp};
 memcpy(s.r,r,sizeof r);memcpy(s.x,g_xmm,sizeof g_xmm);memcpy(s.st,g_st,sizeof g_st);memcpy(s.shadow,g_st_i64,sizeof g_st_i64);memcpy(s.mm,g_mm,sizeof g_mm);return s;
}
static void restore(struct regs s) {
 g_eax=s.r[0];g_ecx=s.r[1];g_edx=s.r[2];g_ebx=s.r[3];g_esp=s.r[4];g_ebp=s.r[5];g_esi=s.r[6];g_edi=s.r[7];g_flag_k=s.r[8];g_flag_a=s.r[9];g_flag_b=s.r[10];g_flag_cf=s.r[11];g_mxcsr=s.r[12];void_fpu_cmp=s.r[13];
 memcpy(g_xmm,s.x,sizeof g_xmm);memcpy(g_st,s.st,sizeof g_st);memcpy(g_st_i64,s.shadow,sizeof g_st_i64);memcpy(g_mm,s.mm,sizeof g_mm);
}
static unsigned cases;
unsigned active_case[8];
static void compare(unsigned frames,unsigned out,unsigned in,unsigned ramp,unsigned matrix,unsigned alias,unsigned special) {
 unsigned args[]={frames,out,in,ramp,matrix,alias,special,cpuid_sse};memcpy(active_case,args,sizeof args);
 setup(frames,out,in,ramp,matrix,alias,special);struct regs before=save();
 memcpy(initial,GPTR(0),SIZE);int top=g_fp_top;gainmix_mode=0;lifted();struct regs want=save();int wanted_top=g_fp_top;memcpy(expected,GPTR(0),SIZE);
 memcpy(GPTR(0),initial,SIZE);restore(before);g_fp_top=top;gainmix_mode=1;native();struct regs got=save();
 if(memcmp(&want,&got,sizeof want)||memcmp(expected,GPTR(0),SIZE)||g_fp_top!=wanted_top||g_fpu_cw!=0x37f) {
  fprintf(stderr,"FAIL frames=%u out=%u in=%u ramp=%u matrix=%u alias=%u special=%u sse=%u regs=%d\n",frames,out,in,ramp,matrix,alias,special,cpuid_sse,memcmp(&want,&got,sizeof want));
  for(unsigned i=0;i<SIZE;i++)if(expected[i]!=MEM8(i)){fprintf(stderr,"first memory difference %x: %x / %x\n",i,expected[i],MEM8(i));break;}exit(1);
 }++cases;
}
static double now(void) {struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
static void guards(void) {
 setup(1024,2,2,0,0,0,0);
 uint32_t s=0x40000,d=0xc0000,n=256,frame=0x16fffc;
 putf(frame-1088,.25f);putf(frame-1020,.75f);
 unsetenv("CRYO_FMOD_GAINMIX_NATIVE");gainmix_mode=-1;
 assert(!gainmix_impl(&s,&d,&n,frame,1));assert(gainmix_mode==0);
 setenv("CRYO_FMOD_GAINMIX_NATIVE","0",1);gainmix_mode=-1;
 assert(!gainmix_impl(&s,&d,&n,frame,1));assert(s==0x40000&&d==0xc0000&&n==256);
 setenv("CRYO_FMOD_GAINMIX_NATIVE","1",1);gainmix_mode=-1;
 assert(gainmix_impl(&s,&d,&n,frame,1));assert(n==1&&s==0x40000+255*32&&d==0xc0000+255*32);
 s=0x40000;d=0x40004;n=256;assert(!gainmix_impl(&s,&d,&n,frame,1));
 d=frame-0x440;assert(!gainmix_impl(&s,&d,&n,frame,1));
 s=frame-0x440;d=0xc0000;assert(!gainmix_impl(&s,&d,&n,frame,1));
 s=0xfffffff0;assert(!gainmix_impl(&s,&d,&n,frame,1));
 s=0x40000;d=0xfffffff0;assert(!gainmix_impl(&s,&d,&n,frame,1));
 d=0xc0000;n=1025;assert(!gainmix_impl(&s,&d,&n,frame,1));
 n=256;MEM32(s)=0x7fc12345;assert(!gainmix_impl(&s,&d,&n,frame,1));
 putf(s,.25f);MEM32(d)=0x7f800000;assert(!gainmix_impl(&s,&d,&n,frame,1));
 putf(d,.25f);MEM32(frame-1088)=0x7f812345;assert(!gainmix_impl(&s,&d,&n,frame,1));
 assert(s==0x40000&&d==0xc0000&&n==256);
}
int main(int argc,char **argv) {
 setvbuf(stdout,NULL,_IOLBF,0);
 assert(argc==2);assert(mmap((void*)VOID_GUEST_BASE,SIZE,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 FILE *f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);size_t bytes=ftell(f);rewind(f);
 assert(mmap((void*)(VOID_GUEST_BASE+0x0a000000),bytes,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 assert(fread(GPTR(0x0a000000),1,bytes,f)==bytes);fclose(f);MEM32(0x0a092178)=0xf0000000;
 guards();
 unsigned sizes[]={0,1,3,7,31,1024};unsigned ramps[]={0,2,35};
 for(cpuid_sse=0;cpuid_sse<2;cpuid_sse++)for(unsigned out=1;out<=16;out++)for(unsigned in=1;in<=16;in++)for(unsigned n=0;n<6;n++)for(unsigned ramp=0;ramp<3;ramp++)for(unsigned matrix=0;matrix<2;matrix++)compare(sizes[n],out,in,ramps[ramp],matrix,0,0);
 unsigned layouts[]={1,2,4,6,8,16};
 for(cpuid_sse=0;cpuid_sse<2;cpuid_sse++)for(unsigned o=0;o<6;o++)for(unsigned i=0;i<6;i++)for(unsigned k=0;k<5;k++)compare(255,layouts[o],layouts[i],0,k==0?2:k==4?3:0,k==1,k==2?1:k==3?2:0);
 unsigned edges[]={2,4,8,32,256,1023,2048,4096,4097};
 for(cpuid_sse=0;cpuid_sse<2;cpuid_sse++)for(unsigned o=0;o<5;o++)for(unsigned i=0;i<5;i++)for(unsigned n=0;n<9;n++)compare(edges[n],layouts[o],layouts[i],0,3,0,0);
 printf("PASS %u full-function cases: whole arena, registers, lazy flags, XMM/MMX, x87/shadows/CW/top\n",cases);
 for(unsigned p=0;p<8;p++){printf("path %u accepted %u\n",p,accepted[p]);assert(accepted[p]);}
 for(cpuid_sse=0;cpuid_sse<2;cpuid_sse++)for(unsigned layout=0;layout<4;layout++)for(unsigned trial=0;trial<3;trial++) {
  unsigned channels=layout==0?2:layout<=2?6:8;unsigned inputs=layout>=2?2:channels;setup(1024,channels,inputs,0,layout<2?3:0,0,0);struct regs before=save();double elapsed[2];uint32_t args[6];memcpy(args,GPTR(g_esp),sizeof args);
  for(unsigned mode=0;mode<2;mode++) {gainmix_mode=mode;double start=now();for(unsigned i=0;i<3000;i++){restore(before);memcpy(GPTR(g_esp),args,sizeof args);if(mode)native();else lifted();}elapsed[mode]=now()-start;}
  printf("-O2 sse=%u out=%u in=%u trial=%u lifted=%.6f native=%.6f speedup=%.3fx\n",cpuid_sse,channels,inputs,trial,elapsed[0],elapsed[1],elapsed[0]/elapsed[1]);
 }
 return 0;
}
