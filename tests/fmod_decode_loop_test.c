#include "state.inc"
#include "kernel.inc"
#include "baseline.inc"
static unsigned char image_initial[IMAGE_SIZE],image_expected[IMAGE_SIZE];
static void setup(unsigned count,unsigned seed,unsigned kind) {
 rng=seed+1;for(unsigned i=0;i<SIZE;i+=4)putf(i,audio(kind));
 g_eax=0x20000;g_ecx=rnd();g_edx=rnd();g_ebx=rnd();g_esp=BP-0x80;g_ebp=BP;g_esi=seed%32;g_edi=rnd();
 g_flag_k=FK_CMP;g_flag_a=rnd();g_flag_b=rnd();g_flag_cf=rnd()&1;g_mxcsr=0x1f80;
 for(unsigned i=0;i<8;i++)g_mm[i]=rnd();
 memset(g_st_win,0,sizeof g_st_win);memset(g_st_i64_win,0,sizeof g_st_i64_win);g_fp_sp=128;g_fp_top=1+seed%5;void_fpu_cmp=(int)(rnd()%4)-1;
 for(unsigned i=0;i<8;i++){g_st[i]=audio(kind);g_st_i64[i]=(int64_t)(((uint64_t)rnd()<<32)|rnd());}
 MEM32(BP-0x30)=0x9000;MEM32(BP-0xc)=0;MEM32(BP-0x48)=count;MEM32(BP-0x44)=seed%7==0?0:count;
 if(seed%11==0)MEM32(BP-0x48)=0;
 MEM32(BP-0x14)=0x1000;MEM32(0x10f4)=0x2000;MEM32(0x2000+0x48b8)=0x30000;
 MEM32(BP-8)=65536;MEM32(BP+0x18)=rnd();MEM32(BP-0x10)=seed%3==0?count:0;
 MEM32(BP+8)=0x70000;MEM32(BP+0xc)=0x60000;MEM32(BP+0x10)=0x8000;MEM32(BP-0x24)=seed%3;
 MEM32(BP-0x18)=3;MEM32(BP-0x1c)=rnd()%16;MEM32(BP-0x20)=1;MEM32(BP-4)=0x70000;
 MEM32(0x9000)=seed%32;MEM32(0x9004)=(seed/32)%32;
 for(unsigned j=0;j<4;j++)MEM32(0x8000+0x58+4*j)=0x10000+j*0x400;
 for(unsigned i=0;i<2048;i++) {MEM32(0x20000+16*i)=1+rnd()%7;MEM32(0x20004+16*i)=2*i;MEM32(0x20008+16*i)=rnd()%4;MEM32(0x2000c+16*i)=rnd()%32;MEM32(0x60000+4*i)=rnd()%32;}
 // Real immutable prefix trees; randomized finite dequantization/scales and
 // randomized reservoir/stream force refill, sign, linbit and scale reloads.
 for(unsigned i=0;i<8208;i++)putf(0xa0f92d0+4*i,audio(kind));
 if(seed%7==1)MEM32(BP+8)=0x10000;
}
static __attribute__((noinline)) void native(void) {candidate();}
static double now(void) {struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec*1e-9;}
int main(void) {
 assert(mmap((void*)VOID_GUEST_BASE,SIZE,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 assert(mmap((void*)(VOID_GUEST_BASE+0xa000000),IMAGE_SIZE,3,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED,-1,0)!=(void*)-1);
 FILE *f=fopen("IMAGE_PATH","rb");assert(f);assert(fread(GPTR(0xa000000),1,IMAGE_SIZE,f)==IMAGE_SIZE);fclose(f);
 uint32_t rejected[12]={0};unsetenv("CRYO_FMOD_DECODELOOP_NATIVE");assert(!void_cryo_fmod_decodeloop(rejected));assert(decodeloop_mode==1);
 setenv("CRYO_FMOD_DECODELOOP_NATIVE","0",1);decodeloop_mode=-1;assert(!void_cryo_fmod_decodeloop(rejected));assert(decodeloop_mode==0);
 unsetenv("CRYO_FMOD_DECODELOOP_NATIVE");decodeloop_mode=-1;assert(!void_cryo_fmod_decodeloop(rejected));assert(decodeloop_mode==1);
 setup(31,47,0);rejected[5]=g_esi;rejected[7]=BP;
 MEM32(BP-0x48)=289;assert(!void_cryo_fmod_decodeloop(rejected));MEM32(BP-0x48)=31;
 MEM32(BP-0x44)=289;assert(!void_cryo_fmod_decodeloop(rejected));MEM32(BP-0x44)=31;
 MEM32(BP-0xc)=1;assert(!void_cryo_fmod_decodeloop(rejected));MEM32(BP-0xc)=0;
 rejected[5]=33;assert(!void_cryo_fmod_decodeloop(rejected));rejected[5]=31;
 int sp=g_fp_sp;g_fp_sp=0;assert(!void_cryo_fmod_decodeloop(rejected));g_fp_sp=sp;
 unsigned cases=0;unsigned counts[]={1,2,3,7,31,128,288};
 for(unsigned seed=0;seed<1024;seed++)for(unsigned pc=0;pc<3;pc++)for(unsigned rc=0;rc<4;rc++)for(unsigned kind=0;kind<3;kind++) {
  setup(counts[seed%7],seed,kind);g_fpu_cw=0x7f|((pc==0?0:pc==1?2:3)<<8)|(rc<<10);g_fp_round_mask=g_fp_store_mask=~0ull;
  struct state entry=save();memcpy(initial,GPTR(0),SIZE);memcpy(image_initial,GPTR(0xa000000),IMAGE_SIZE);baseline();struct state want=save();memcpy(expected,GPTR(0),SIZE);memcpy(image_expected,GPTR(0xa000000),IMAGE_SIZE);
  restore(entry);memcpy(GPTR(0),initial,SIZE);memcpy(GPTR(0xa000000),image_initial,IMAGE_SIZE);native();struct state got=save();
  if(memcmp(&want,&got,sizeof want)||memcmp(expected,GPTR(0),SIZE)||memcmp(image_expected,GPTR(0xa000000),IMAGE_SIZE)){fprintf(stderr,"FAIL decode seed=%u pc=%u rc=%u kind=%u\n",seed,pc,rc,kind);for(unsigned i=0;i<12;i++)if(want.r[i]!=got.r[i])fprintf(stderr,"reg %u %x %x\n",i,want.r[i],got.r[i]);for(unsigned i=0;i<SIZE;i++)if(expected[i]!=MEM8(i)){fprintf(stderr,"memory %x %x %x\n",i,expected[i],MEM8(i));break;}return 1;}cases++;
 }
 printf("PASS decode nested loop cases=%u\n",cases);fflush(stdout);
 unsigned blocks[]={7,31,128,288};
 for(unsigned bi=0;bi<4;bi++)for(unsigned trial=0;trial<3;trial++) {unsigned count=blocks[bi];double elapsed[2];for(unsigned m=0;m<2;m++){setup(count,47,0);struct state entry=save();unsigned char stack[0x100];memcpy(stack,GPTR(BP-0x80),sizeof stack);double start=now();for(unsigned i=0;i<10000;i++){restore(entry);memcpy(GPTR(BP-0x80),stack,sizeof stack);MEM32(0x2000+0x48b8)=0x30000;if(m)native();else baseline();}elapsed[m]=now()-start;}printf("BENCH decode pairs=%u trial=%u locals=%.6f native=%.6f speedup=%.3f\n",count,trial,elapsed[0],elapsed[1],elapsed[0]/elapsed[1]);fflush(stdout);}
}
