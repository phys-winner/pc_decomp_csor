#include "state.inc"
#include "baseline.inc"
#include "kernel.inc"
static void setup(unsigned in,unsigned out,unsigned seed,unsigned kind) {
 rng=seed+1;for(unsigned i=0;i<SIZE;i+=4)putf(i,audio(kind));
 g_eax=in;g_ecx=0x1060;g_edx=rnd();g_ebx=rnd();g_esp=BP-0x80;g_ebp=BP;g_esi=rnd();g_edi=0x1000;
 g_flag_k=FK_CMP;g_flag_a=rnd();g_flag_b=rnd();g_flag_cf=rnd()&1;g_mxcsr=0x1f80;
 for(unsigned i=0;i<8;i++)g_mm[i]=rnd();
 memset(g_st_win,0,sizeof g_st_win);memset(g_st_i64_win,0,sizeof g_st_i64_win);g_fp_sp=128;g_fp_top=seed%6;void_fpu_cmp=(int)(rnd()%4)-1;
 for(unsigned i=0;i<8;i++){g_st[i]=audio(0);g_st_i64[i]=(int64_t)(((uint64_t)rnd()<<32)|rnd());}
 MEM16(0x101c)=out;MEM16(0x101e)=in;MEM32(BP+0x1c)=0;MEM32(BP+0x18)=g_ecx;
 for(unsigned j=0;j<16;j++) {MEM32(0x1020+4*j)=0x10000+0x100*j;MEM32(0x1060+4*j)=0x20000+0x100*j;MEM32(0x10a0+4*j)=0x30000+0x100*j;}
 if((seed/272)%4==1)for(unsigned j=0;j<16;j++)MEM32(0x1060+4*j)=MEM32(0x1020+4*j)+4;
 if((seed/272)%4==2)for(unsigned j=0;j<16;j++)MEM32(0x10a0+4*j)=MEM32(0x1060+4*j);
 if((seed/272)%4==3)for(unsigned j=0;j<16;j++)MEM32(0x1060+4*j)=0x20000;
}
static __attribute__((noinline)) void native(void) {uint32_t r[]={g_eax,g_ecx,g_edx,g_ebx,g_esp,g_esi,g_edi,g_ebp,g_flag_k,g_flag_a,g_flag_b,g_flag_cf};if(!void_cryo_fmod_routeloop(r)){baseline();return;}g_eax=r[0];g_ecx=r[1];g_edx=r[2];g_ebx=r[3];g_esp=r[4];g_esi=r[5];g_edi=r[6];g_ebp=r[7];g_flag_k=r[8];g_flag_a=r[9];g_flag_b=r[10];g_flag_cf=r[11];}
static double now(void) {struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(void) {
 assert(mmap((void*)VOID_GUEST_BASE,SIZE,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 uint32_t rejected[12]={0};setenv("CRYO_FMOD_ROUTELOOP_NATIVE","0",1);assert(!void_cryo_fmod_routeloop(rejected));assert(routeloop_mode==0);
 setup(8,8,0,0);rejected[0]=8;rejected[6]=0x1000;rejected[7]=BP;
 unsetenv("CRYO_FMOD_ROUTELOOP_NATIVE");routeloop_mode=-1;MEM16(0x101c)=2;assert(!void_cryo_fmod_routeloop(rejected));assert(routeloop_mode==1);
 MEM16(0x101c)=17;assert(!void_cryo_fmod_routeloop(rejected));MEM16(0x101c)=8;
 MEM16(0x101e)=17;assert(!void_cryo_fmod_routeloop(rejected));MEM16(0x101e)=1;assert(!void_cryo_fmod_routeloop(rejected));MEM16(0x101e)=8;
 rejected[0]=9;assert(!void_cryo_fmod_routeloop(rejected));rejected[0]=8;
 MEM32(BP+0x1c)=1;assert(!void_cryo_fmod_routeloop(rejected));MEM32(BP+0x1c)=0;
 unsigned cases=0;
 for(unsigned seed=0;seed<1088;seed++)for(unsigned pc=0;pc<3;pc++)for(unsigned rc=0;rc<4;rc++)for(unsigned kind=0;kind<3;kind++) {
  setup(seed%17,1+(seed/17)%16,seed,kind);g_fpu_cw=0x7f|((pc==0?0:pc==1?2:3)<<8)|(rc<<10);g_fp_round_mask=g_fp_store_mask=~0ull;
  struct state entry=save();memcpy(initial,GPTR(0),SIZE);baseline();struct state want=save();memcpy(expected,GPTR(0),SIZE);
  restore(entry);memcpy(GPTR(0),initial,SIZE);native();struct state got=save();
  if(memcmp(&want,&got,sizeof want)||memcmp(expected,GPTR(0),SIZE)){fprintf(stderr,"FAIL route seed=%u pc=%u rc=%u kind=%u\n",seed,pc,rc,kind);return 1;}cases++;
 }
 printf("PASS route copy/clear loop cases=%u\n",cases);fflush(stdout);
 unsigned blocks[][2]={{2,2},{2,6},{2,8},{6,6},{8,8},{16,16}};
 for(unsigned bi=0;bi<6;bi++)for(unsigned trial=0;trial<3;trial++) {unsigned in=blocks[bi][0],out=blocks[bi][1];double elapsed[2];for(unsigned m=0;m<2;m++){setup(in,out,0,0);double start=now();for(unsigned i=0;i<200000;i++){g_eax=in;g_ecx=0x1060;MEM32(BP+0x1c)=0;MEM32(BP+0x18)=g_ecx;if(m)native();else baseline();}elapsed[m]=now()-start;}printf("BENCH route in=%u out=%u trial=%u locals=%.6f native=%.6f speedup=%.3f\n",in,out,trial,elapsed[0],elapsed[1],elapsed[0]/elapsed[1]);fflush(stdout);}
}
