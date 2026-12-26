#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
/* ------------------------------------------------------------------ BC decoding */
static void bc_colors(const uint8_t *b, uint8_t c[4][4], int bc1)
{
    uint16_t c0 = (uint16_t)(b[0] | b[1] << 8), c1 = (uint16_t)(b[2] | b[3] << 8);
    for (int i = 0; i < 2; ++i) {
        uint16_t v = i ? c1 : c0;
        uint32_t r = (v >> 11) & 31, g = (v >> 5) & 63, bl = v & 31;
        c[i][0] = (uint8_t)((r << 3) | (r >> 2));
        c[i][1] = (uint8_t)((g << 2) | (g >> 4));
        c[i][2] = (uint8_t)((bl << 3) | (bl >> 2));
        c[i][3] = 255;
    }
    if (!bc1 || c0 > c1) {
        for (int k = 0; k < 3; ++k) {
            c[2][k] = (uint8_t)((2 * c[0][k] + c[1][k] + 1) / 3);
            c[3][k] = (uint8_t)((c[0][k] + 2 * c[1][k] + 1) / 3);
        }
        c[2][3] = c[3][3] = 255;
    } else {
        for (int k = 0; k < 3; ++k) { c[2][k] = (uint8_t)((c[0][k] + c[1][k]) / 2); c[3][k] = 0; }
        c[2][3] = 255; c[3][3] = 0;
    }
}

static void bc_alpha_block(const uint8_t *b, uint8_t out[16], int snorm)
{
    int a0 = snorm ? (int8_t)b[0] : b[0], a1 = snorm ? (int8_t)b[1] : b[1];
    int lo = snorm ? -127 : 0, hi = snorm ? 127 : 255;
    if (snorm) { if (a0 == -128) a0 = -127; if (a1 == -128) a1 = -127; }
    int a[8];
    a[0] = a0; a[1] = a1;
    if (a0 > a1) for (int i = 1; i < 7; ++i) a[i + 1] = ((7 - i) * a0 + i * a1 + 3) / 7;
    else { for (int i = 1; i < 5; ++i) a[i + 1] = ((5 - i) * a0 + i * a1 + 2) / 5; a[6] = lo; a[7] = hi; }
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) bits |= (uint64_t)b[2 + i] << (8 * i);
    for (int i = 0; i < 16; ++i) {
        int v = a[(bits >> (3 * i)) & 7];
        out[i] = (uint8_t)(snorm ? (v + 127) * 255 / 254 : v);   /* SNORM decodes to the unsigned image of -1..1 */
    }
}

void reference_decode(int bc, int snorm, const uint8_t *src, uint32_t width, uint32_t height, uint32_t pitch,
                   uint8_t *rgba, uint32_t out_pitch)
{
    uint32_t bw = (width + 3) / 4, bh = (height + 3) / 4;
    uint32_t block_bytes = (bc == 1 || bc == 4) ? 8 : 16;
    for (uint32_t by = 0; by < bh; ++by) {
        for (uint32_t bx = 0; bx < bw; ++bx) {
            const uint8_t *b = src + by * pitch + bx * block_bytes;
            uint8_t texel[16][4];
            if (bc <= 3) {
                const uint8_t *color = bc == 1 ? b : b + 8;
                uint8_t c[4][4];
                bc_colors(color, c, bc == 1);
                uint32_t idx = (uint32_t)color[4] | (uint32_t)color[5] << 8 | (uint32_t)color[6] << 16 | (uint32_t)color[7] << 24;
                for (int i = 0; i < 16; ++i) memcpy(texel[i], c[(idx >> (2 * i)) & 3], 4);
                if (bc == 2) {
                    for (int i = 0; i < 16; ++i) { uint8_t a = (uint8_t)((b[i / 2] >> (4 * (i & 1))) & 15); texel[i][3] = (uint8_t)(a * 17); }
                } else if (bc == 3) {
                    uint8_t a[16];
                    bc_alpha_block(b, a, 0);
                    for (int i = 0; i < 16; ++i) texel[i][3] = a[i];
                }
            } else {
                uint8_t r[16], g[16];
                bc_alpha_block(b, r, snorm);
                if (bc == 5) bc_alpha_block(b + 8, g, snorm);
                else memset(g, 0, sizeof g);
                for (int i = 0; i < 16; ++i) { texel[i][0] = r[i]; texel[i][1] = g[i]; texel[i][2] = 0; texel[i][3] = 255; }
            }
            for (uint32_t y = 0; y < 4; ++y) {
                uint32_t py = by * 4 + y;
                if (py >= height) break;
                for (uint32_t x = 0; x < 4; ++x) {
                    uint32_t px = bx * 4 + x;
                    if (px >= width) break;
                    memcpy(rgba + py * out_pitch + px * 4, texel[y * 4 + x], 4);
                }
            }
        }
    }
}


void r10_bc_decode(int,int,const uint8_t*,uint32_t,uint32_t,uint32_t,uint8_t*,uint32_t);
static uint32_t rng=0x5bcdec28;
static uint32_t random32(void) { rng^=rng<<13; rng^=rng>>17; rng^=rng<<5; return rng; }
static unsigned long long cases, blocks;
static void check(int bc,int sn,const uint8_t *src,unsigned w,unsigned h,unsigned pitch,unsigned op,unsigned offset)
{
    uint8_t a[2048], b[2048];
    memset(a,0xCD,sizeof a); memset(b,0xCD,sizeof b);
    reference_decode(bc,sn,src,w,h,pitch,a+offset,op);
    r10_bc_decode(bc,sn,src,w,h,pitch,b+offset,op);
    if(memcmp(a,b,sizeof a)) { fprintf(stderr,"FAIL bc=%d sn=%d size=%ux%u pitch=%u out=%u case=%llu\n",bc,sn,w,h,pitch,op,cases); exit(1); }
    ++cases; blocks+=(unsigned long long)((w+3)/4)*((h+3)/4);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t); return t.tv_sec+t.tv_nsec*1e-9; }
int main(void)
{
    uint8_t src[1024];
    for(int bc=1;bc<=5;++bc) for(int sn=0;sn<=(bc>=4);++sn) {
        unsigned bb=(bc==1||bc==4)?8:16;
        for(unsigned n=0;n<350000;++n) {
            for(unsigned i=0;i<bb;++i) src[i+1]=(uint8_t)random32();
            check(bc,sn,src+1,4,4,bb,16+(n%7),n%4);
        }
        /* Every endpoint pair, repeated indices 0..7, including signed -128. */
        for(unsigned x=0;x<256;++x) for(unsigned y=0;y<256;++y) {
            memset(src,0,sizeof src); src[0]=x;src[1]=y;src[8]=y;src[9]=x;
            uint64_t bits=0; for(unsigned i=0;i<16;++i) bits|=(uint64_t)(i%8)<<(3*i);
            for(unsigned i=0;i<6;++i) { src[2+i]=(uint8_t)(bits>>(8*i)); src[10+i]=(uint8_t)(bits>>(8*i)); }
            check(bc,sn,src,4,4,bb,19,1);
        }
        for(unsigned w=1;w<=17;++w) for(unsigned h=1;h<=17;++h) for(unsigned rep=0;rep<16;++rep) {
            for(unsigned i=0;i<sizeof src;++i) src[i]=(uint8_t)random32();
            check(bc,sn,src+(rep%4),w,h,((w+3)/4)*bb+rep,4*w+(rep%9),rep%4);
        }
        /* Constant blocks include equal RGB endpoints and BC1 transparent entry. */
        for(unsigned v=0;v<256;++v) { memset(src,v,sizeof src); check(bc,sn,src,17,17,5*bb,71,3); }
        check(bc,sn,src,0,0,0,0,0);
        const unsigned size=1024, bytes=size*size*4, pitch=(size/4)*bb;
        uint8_t *in=malloc((size/4)*pitch),*a=malloc(bytes),*b=malloc(bytes);
        if(!in||!a||!b) return 2;
        for(unsigned i=0;i<(size/4)*pitch;++i) in[i]=(uint8_t)random32();
        reference_decode(bc,sn,in,size,size,pitch,a,size*4);
        r10_bc_decode(bc,sn,in,size,size,pitch,b,size*4);
        if(memcmp(a,b,bytes)) return 3;
        /* Alternate order; report median of five batches after warmup. */
        double old[5],fast[5];
        for(int batch=0;batch<5;++batch) for(int order=0;order<2;++order) {
            int variant=order^(batch&1); double t=now();
            for(int j=0;j<12;++j) {
                if(variant) r10_bc_decode(bc,sn,in,size,size,pitch,b,size*4);
                else reference_decode(bc,sn,in,size,size,pitch,a,size*4);
            }
            (variant?fast:old)[batch]=(now()-t)/12;
        }
        for(int i=0;i<5;++i) for(int j=i+1;j<5;++j) {
            if(old[j]<old[i]) {double t=old[i];old[i]=old[j];old[j]=t;}
            if(fast[j]<fast[i]) {double t=fast[i];fast[i]=fast[j];fast[j]=t;}
        }
        printf("BC%d%s old=%.3fms new=%.3fms speedup=%.2fx\n",bc,sn?"_SNORM":"",old[2]*1000,fast[2]*1000,old[2]/fast[2]);
        free(in);free(a);free(b);
    }
    printf("PASS byte-exact cases=%llu blocks=%llu; guards/padding, unaligned buffers, pitches, sizes 1..17, all endpoint pairs\n",cases,blocks);
    return 0;
}
