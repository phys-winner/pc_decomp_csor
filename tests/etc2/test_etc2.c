#define _POSIX_C_SOURCE 200809L
#include "r10_etc2.h"
#include "reference_decode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <limits.h>
void r10_bc_decode(int,int,const uint8_t*,uint32_t,uint32_t,uint32_t,uint8_t*,uint32_t);
static int failures;
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); failures++; } } while(0)
static unsigned rng=713;
static unsigned random32(void) { rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; return rng; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec+t.tv_nsec*1e-9; }
static FILE *cross;
static void u32(unsigned n) { uint8_t p[4]={(uint8_t)n,(uint8_t)(n>>8),(uint8_t)(n>>16),(uint8_t)(n>>24)}; CHECK(fwrite(p,1,4,cross)==4); }
static void test(const char *name,const uint8_t *p,int w,int h,int stride,int fmt,int natural)
{
    size_t sz=r10_etc2_size(w,h,fmt), count=(size_t)w*h;
    uint8_t *out=malloc(sz+32),*decoded=malloc(count*4),*repeat=malloc(sz);
    CHECK(out&&decoded&&repeat); if(!out||!decoded||!repeat) exit(2);
    memset(out,0xa5,sz+32);
    double start=now();
    r10_etc2_encode(p,w,h,stride,fmt,out);
    double mpps=count/(now()-start)/1e6;
    CHECK(etc2_reference_decode(out,w,h,fmt,decoded));
    r10_etc2_encode(p,w,h,stride,fmt,repeat); CHECK(!memcmp(out,repeat,sz));
    for(int i=0;i<32;i++) CHECK(out[sz+i]==0xa5);
    double error=0,ae=0; int maxerr=0,amax=0,alpha_bad=0,hasalpha=0; size_t samples=0;
    for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
        const uint8_t *a=p+(size_t)y*stride+x*4,*b=decoded+((size_t)y*w+x)*4;
        hasalpha|=a[3]<255;
        if(fmt!=1||a[3]>=128) for(int c=0;c<3;c++) {
            int d=abs(a[c]-b[c]); error+=d*d; samples++; if(d>maxerr) maxerr=d;
        }
        int d=abs(a[3]-b[3]); ae+=d*d; if(d>amax) amax=d;
        if(fmt==1&&b[3]!=(a[3]<128?0:255)) alpha_bad++;
        if(fmt==0) CHECK(b[3]==255);
    }
    CHECK(r10_etc2_level_has_alpha(p,w,h,stride)==hasalpha);
    CHECK(alpha_bad==0);
    double psnr=error?10*log10(65025.0*samples/error):99;
    double apsnr=ae?10*log10(65025.0*count/ae):99;
    printf("%-34s %4dx%-4d fmt=%d RGB=%6.2f dB max=%3d A=%6.2f max=%3d A1bad=%d %.2f Mpix/s\n",name,w,h,fmt,psnr,maxerr,apsnr,amax,alpha_bad,mpps);
    if(natural) CHECK(psnr>=33.0);
    if(!strcmp(name,"solid")) CHECK(maxerr<=8);
    if(cross) { u32((unsigned)w); u32((unsigned)h); u32((unsigned)fmt); u32((unsigned)sz); CHECK(fwrite(out,1,sz,cross)==sz); CHECK(fwrite(decoded,4,count,cross)==count); }
    /* Replication invariance: an explicitly padded level must encode identically. */
    int pw=(w+3)&~3,ph=(h+3)&~3;
    uint8_t *pad=malloc((size_t)pw*ph*4);
    CHECK(pad!=NULL); if(!pad) exit(2);
    for(int y=0;y<ph;y++) for(int x=0;x<pw;x++) memcpy(pad+((size_t)y*pw+x)*4,p+(size_t)(y<h?y:h-1)*stride+(x<w?x:w-1)*4,4);
    r10_etc2_encode(pad,pw,ph,pw*4,fmt,repeat); CHECK(!memcmp(out,repeat,sz));
    free(pad); free(out); free(decoded); free(repeat);
}
static void pattern(uint8_t *p,int w,int h,int stride,int kind)
{
    for(int y=0;y<h;y++) for(int x=0;x<w;x++) {
        uint8_t *a=p+(size_t)y*stride+x*4;
        for(int c=0;c<3;c++) {
            int v=kind==0?((int[]){37,129,213})[c]:kind==1?(x*127/(w?w:1)+y*127/(h?h:1)):
                  kind==2?(int)(random32()&255):kind==3?(x<w/2?20:230):
                  (40+c*45+x*90/w+y*30/h);
            a[c]=(uint8_t)v;
        }
        a[3]=kind==4?(uint8_t)(x*255/(w>1?w-1:1)):kind==5?((x+y)%3?255:0):255;
    }
}
static uint32_t le32(const uint8_t *p) { return p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static void dds(const char *path)
{
    FILE *f=fopen(path,"rb"); CHECK(f!=NULL); if(!f) return;
    uint8_t header[128]; CHECK(fread(header,1,128,f)==128);
    CHECK(!memcmp(header,"DDS ",4));
    int h=(int)le32(header+12),w=(int)le32(header+16),bc=0;
    if(!memcmp(header+84,"DXT1",4)) bc=1;
    if(!memcmp(header+84,"DXT3",4)) bc=2;
    if(!memcmp(header+84,"DXT5",4)) bc=3;
    if(!bc||w<=0||h<=0||w>8192||h>8192) { fprintf(stderr,"Unsupported DDS %s\n",path); failures++; fclose(f); return; }
    size_t pitch=((size_t)w+3)/4*(bc==1?8:16),sz=pitch*((h+3)/4);
    uint8_t *blocks=malloc(sz),*rgba=malloc((size_t)w*h*4);
    CHECK(blocks&&rgba); if(!blocks||!rgba) exit(2);
    CHECK(fread(blocks,1,sz,f)==sz); fclose(f);
    r10_bc_decode(bc,0,blocks,(uint32_t)w,(uint32_t)h,(uint32_t)pitch,rgba,(uint32_t)w*4);
    const char *name=strrchr(path,'/'); name=name?name+1:path;
    test(name,rgba,w,h,w*4,bc==1?(r10_etc2_level_has_alpha(rgba,w,h,w*4)?1:0):2,1);
    free(blocks); free(rgba);
}
static void bench(void)
{
    const int w=1024,h=1024; uint8_t *p=malloc((size_t)w*h*4),*out=malloc((size_t)w*h);
    CHECK(p&&out); if(!p||!out) exit(2);
    for(int kind=1;kind<=2;kind++) {
        pattern(p,w,h,w*4,kind);
        /* Nonconstant alpha as well: don't benchmark only the solid shortcut. */
        for(int y=0;y<h;y++) for(int x=0;x<w;x++) p[((size_t)y*w+x)*4+3]=(uint8_t)((x+y)&255);
        for(int fmt=0;fmt<3;fmt++) {
            r10_etc2_encode(p,w,h,w*4,fmt,out);
            double start=now(); int reps=8;
            for(int i=0;i<reps;i++) r10_etc2_encode(p,w,h,w*4,fmt,out);
            double seconds=now()-start,rate=(double)w*h*reps/seconds/1e6;
            printf("BENCH %-8s fmt=%d %.2f Mpix/s (%.3f s; target %.0f)\n",kind==1?"gradient":"noise",fmt,rate,seconds,fmt==2?30.0:60.0);
        }
    }
    free(p);free(out);
}
static void known_vectors(void)
{
    uint8_t zero[16]={0},p[64];
    CHECK(etc2_reference_decode(zero,4,4,0,p));
    for(int i=0;i<16;i++) CHECK(p[i*4]==2&&p[i*4+3]==255);
    CHECK(etc2_reference_decode(zero,4,4,1,p));
    for(int i=0;i<16;i++) CHECK(p[i*4]==0&&p[i*4+3]==255);
    zero[4]=zero[5]=255;
    CHECK(etc2_reference_decode(zero,4,4,1,p));
    for(int i=0;i<16;i++) CHECK(p[i*4]==0&&p[i*4+3]==0);
    memset(zero,0,16); zero[0]=123;
    CHECK(etc2_reference_decode(zero,4,4,2,p));
    for(int i=0;i<16;i++) CHECK(p[i*4+3]==123);
}
static void random_reference_vectors(void)
{
    /* Exercise the independent decoder's modes/tables, including H which the
     * encoder does not emit. The Python runner checks these against the offline
     * decoder too; reserved transparent-planar patterns are omitted. */
    for(int fmt=0;fmt<3;fmt++) for(int j=0;j<1000;j++) {
        uint8_t bits[16],rgba[64];int size=fmt==2?16:8;
        for(int i=0;i<size;i++) bits[i]=(uint8_t)random32();
        if(!etc2_reference_decode(bits,4,4,fmt,rgba)) continue;
        if(cross) {u32(4);u32(4);u32((unsigned)fmt);u32((unsigned)size);CHECK(fwrite(bits,1,(size_t)size,cross)==(size_t)size);CHECK(fwrite(rgba,1,64,cross)==64);}
    }
}
int main(int argc,char **argv)
{
    if(argc>1) { cross=fopen(argv[1],"wb"); CHECK(cross!=NULL); }
    known_vectors();
    random_reference_vectors();
    CHECK(r10_etc2_size(1,1,0)==8); CHECK(r10_etc2_size(3,5,2)==32);
    CHECK(r10_etc2_size(-1,4,0)==0);CHECK(r10_etc2_size(4,4,3)==0);
    CHECK(r10_etc2_size(0,4,0)==0);CHECK(!r10_etc2_level_has_alpha(NULL,1,1,4));
    uint8_t untouched=89; r10_etc2_encode(NULL,1,1,4,0,&untouched);CHECK(untouched==89);
    const char *names[]={"solid","gradient","noise","hard-edge","alpha-ramp","one-bit-alpha"};
    for(int kind=0;kind<6;kind++) {
        int w=128,h=64,stride=w*4+13; uint8_t *p=malloc((size_t)h*stride);
        CHECK(p!=NULL);if(!p) return 2; pattern(p,w,h,stride,kind);
        for(int fmt=0;fmt<3;fmt++) test(names[kind],p,w,h,stride,fmt,0);
        free(p);
    }
    int sizes[][2]={{1,1},{2,2},{3,5},{13,7}};
    for(int j=0;j<4;j++) for(int fmt=0;fmt<3;fmt++) {
        int w=sizes[j][0],h=sizes[j][1],stride=w*4+7;uint8_t p[13*7*5];
        pattern(p,w,h,stride,5);test("odd-mip",p,w,h,stride,fmt,0);
    }
    /* Every possible constant alpha is exactly representable with multiplier=0. */
    for(int a=0;a<256;a++) {
        uint8_t p[64],out[16],dec[64];memset(p,a,64);
        r10_etc2_encode(p,4,4,16,2,out);CHECK(etc2_reference_decode(out,4,4,2,dec));
        for(int i=0;i<16;i++) CHECK(dec[i*4+3]==a);
    }
    for(int i=2;i<argc;i++) dds(argv[i]);
    bench(); if(cross) fclose(cross);
    printf("RESULT: %d failures\n",failures); return failures?1:0;
}
