/* Fast ETC1-compatible ETC2 colour + ETC2 punchthrough + EAC alpha.
 * Authored for Cryostasis. Format: Khronos Data Format 1.4, chapter 22.
 * Uses variance to choose flip, quantized mean endpoints, all eight intensity
 * tables with projected RGB residuals, then clamped RGB selector refinement.
 * Intentional ETC2 escapes select planar/T; differential pairs never overflow.
 * C11 scalar baseline with optional SSE2/NEON, no allocation or dependencies.
 * Define R10_ETC2_SCALAR to disable compiler intrinsics for verification. */
#include "r10_etc2.h"
#include <limits.h>
#include <string.h>
#if defined(__SSE2__) && !defined(R10_ETC2_SCALAR)
#include <emmintrin.h>
#define R10_ETC2_SSE2 1
#elif defined(__ARM_NEON) && !defined(R10_ETC2_SCALAR)
#include <arm_neon.h>
#define R10_ETC2_NEON 1
#endif
#if R10_ETC2_NEON && (defined(__GNUC__) || defined(__clang__))
/* Compiler vectors lower to NEON on aarch64. No
 * alignment assumptions or optional ISA flags. Other C11 compilers use scalar. */
typedef int iv4 __attribute__((vector_size(16)));
typedef uint8_t bv4 __attribute__((vector_size(4)));
static iv4 load4(const uint8_t *p) { bv4 b; memcpy(&b,p,4); return __builtin_convertvector(b,iv4); }
#define R10_ETC2_VECTORS 1
#endif

static const int small[8] = {2,5,9,13,18,24,33,47};
static const int large[8] = {8,17,29,42,60,80,106,183};
static int table_for(const int16_t residual[8],int n,int punch)
{
    int best=INT_MAX,table=0;
#if R10_ETC2_SSE2
    __m128i r=_mm_loadu_si128((const __m128i *)(const void *)residual),zero=_mm_setzero_si128();
    __m128i sign=_mm_cmpgt_epi16(zero,r);
    __m128i v=_mm_sub_epi16(_mm_xor_si128(r,sign),sign);
    __m128i valid=_mm_cmpgt_epi16(_mm_set1_epi16((short)n),_mm_setr_epi16(0,1,2,3,4,5,6,7));
#elif R10_ETC2_NEON
    int16x8_t v=vabsq_s16(vld1q_s16(residual));
    static const int16_t indices[8]={0,1,2,3,4,5,6,7};
    uint16x8_t valid=vcltq_s16(vld1q_s16(indices),vdupq_n_s16((int16_t)n));
#endif
    for(int t=0;t<8;t++) {
        int a=punch?0:3*small[t],b=3*large[t],mid=(a+b)/2,err;
#if R10_ETC2_SSE2
        __m128i mask=_mm_cmpgt_epi16(v,_mm_set1_epi16((short)mid));
        __m128i mod=_mm_or_si128(_mm_and_si128(mask,_mm_set1_epi16((short)b)),_mm_andnot_si128(mask,_mm_set1_epi16((short)a)));
        __m128i d=_mm_and_si128(_mm_sub_epi16(v,mod),valid);
        __m128i e=_mm_madd_epi16(d,d);
        e=_mm_add_epi32(e,_mm_shuffle_epi32(e,_MM_SHUFFLE(1,0,3,2)));
        e=_mm_add_epi32(e,_mm_shuffle_epi32(e,_MM_SHUFFLE(2,3,0,1)));
        err=_mm_cvtsi128_si32(e);
#elif R10_ETC2_NEON
        int16x8_t mod=vbslq_s16(vcgtq_s16(v,vdupq_n_s16((int16_t)mid)),vdupq_n_s16((int16_t)b),vdupq_n_s16((int16_t)a));
        int16x8_t d=vreinterpretq_s16_u16(vandq_u16(vreinterpretq_u16_s16(vsubq_s16(v,mod)),valid));
        int32x4_t e=vaddq_s32(vmull_s16(vget_low_s16(d),vget_low_s16(d)),vmull_s16(vget_high_s16(d),vget_high_s16(d)));
#if defined(__aarch64__)
        err=vaddvq_s32(e);
#else
        int32x2_t pair=vadd_s32(vget_low_s32(e),vget_high_s32(e));
        err=vget_lane_s32(vpadd_s32(pair,pair),0);
#endif
#else
        err=0;
        for(int j=0;j<n;j++) {
            int r=residual[j],v=r<0?-r:r;
            int d=v-(v>mid?b:a);err+=d*d;
        }
#endif
        if(err<best) {best=err;table=t;}
    }
    return table;
}
static void opaque_sums(const uint8_t p[16][4],int sums[2][2][3])
{
#if R10_ETC2_SSE2
    __m128i z=_mm_setzero_si128(),r[4];
    for(int y=0;y<4;y++) r[y]=_mm_loadu_si128((const __m128i *)(const void *)p[y*4]);
    __m128i tl=_mm_add_epi16(_mm_unpacklo_epi8(r[0],z),_mm_unpacklo_epi8(r[1],z));
    __m128i tr=_mm_add_epi16(_mm_unpackhi_epi8(r[0],z),_mm_unpackhi_epi8(r[1],z));
    __m128i bl=_mm_add_epi16(_mm_unpacklo_epi8(r[2],z),_mm_unpacklo_epi8(r[3],z));
    __m128i br=_mm_add_epi16(_mm_unpackhi_epi8(r[2],z),_mm_unpackhi_epi8(r[3],z));
    __m128i half[4]={_mm_add_epi16(tl,bl),_mm_add_epi16(tr,br),_mm_add_epi16(tl,tr),_mm_add_epi16(bl,br)};
    for(int k=0;k<4;k++) {
        int v[4]; __m128i a=_mm_add_epi16(half[k],_mm_srli_si128(half[k],8));
        _mm_storeu_si128((__m128i *)(void *)v,_mm_unpacklo_epi16(a,z));
        for(int c=0;c<3;c++) sums[k/2][k%2][c]=v[c];
    }
#else
    for(int i=0;i<16;i++) for(int c=0;c<3;c++) {
        sums[0][(i%4)/2][c]+=p[i][c];sums[1][i/8][c]+=p[i][c];
    }
#endif
}
static int clamp(int x) { return x < 0 ? 0 : x > 255 ? 255 : x; }
static int nearest(const uint8_t *p,const int16_t pal[4][4],int punch,int *error)
{
    int e[4];
#if R10_ETC2_SSE2
    __m128i a=_mm_setr_epi16(p[0],p[1],p[2],0,p[0],p[1],p[2],0);
    __m128i d0=_mm_sub_epi16(a,_mm_loadu_si128((const __m128i *)(const void *)&pal[0][0]));
    __m128i d1=_mm_sub_epi16(a,_mm_loadu_si128((const __m128i *)(const void *)&pal[2][0]));
    __m128i e0=_mm_madd_epi16(d0,d0),e1=_mm_madd_epi16(d1,d1);
    e0=_mm_add_epi32(e0,_mm_shuffle_epi32(e0,_MM_SHUFFLE(2,3,0,1)));
    e1=_mm_add_epi32(e1,_mm_shuffle_epi32(e1,_MM_SHUFFLE(2,3,0,1)));
    e0=_mm_shuffle_epi32(e0,_MM_SHUFFLE(2,0,2,0));
    e1=_mm_shuffle_epi32(e1,_MM_SHUFFLE(2,0,2,0));
    _mm_storeu_si128((__m128i *)(void *)e,_mm_unpacklo_epi64(e0,e1));
#else
    for(int k=0;k<4;k++) {
        int r=p[0]-pal[k][0],g=p[1]-pal[k][1],b=p[2]-pal[k][2];e[k]=r*r+g*g+b*b;
    }
#endif
    if(punch) e[2]=INT_MAX;
    int sel=0;for(int k=1;k<4;k++) if(e[k]<e[sel]) sel=k;
    *error=e[sel];return sel;
}
static void be32(uint8_t *p, uint32_t v)
{ p[0]=(uint8_t)(v>>24); p[1]=(uint8_t)(v>>16); p[2]=(uint8_t)(v>>8); p[3]=(uint8_t)v; }

size_t r10_etc2_size(int w, int h, int fmt)
{
    if (w<=0 || h<=0 || fmt<0 || fmt>2) return 0;
    size_t x=((size_t)w+3)/4, y=((size_t)h+3)/4, b=fmt==2?16:8;
    if (x>SIZE_MAX/y || x*y>SIZE_MAX/b) return 0;
    return x*y*b;
}
static int valid(const uint8_t *p,int w,int h,int stride)
{ return p && w>0 && h>0 && w<=INT_MAX/4 && stride>=w*4 && (size_t)h<=SIZE_MAX/(size_t)stride; }
int r10_etc2_level_has_alpha(const uint8_t *p,int w,int h,int stride)
{
    if (!valid(p,w,h,stride)) return 0;
    for (int y=0;y<h;y++) for (int x=0;x<w;x++)
        if (p[(size_t)y*stride+x*4+3]!=255) return 1;
    return 0;
}

static int planar(const uint8_t p[16][4],uint8_t *out)
{
    int q[3][3],v[3][3],err=0;
#if R10_ETC2_VECTORS
    iv4 ss={0},xx={0},yy={0};
    for(int y=0;y<4;y++) for(int x=0;x<4;x++) {
        iv4 a=load4(p[y*4+x]);ss+=a;xx+=a*(2*x-3);yy+=a*(2*y-3);
    }
#endif
    for(int c=0;c<3;c++) {
#if R10_ETC2_VECTORS
        int sum=ss[c],sx=xx[c],sy=yy[c];
#else
        int sum=0,sx=0,sy=0;
        for(int y=0;y<4;y++) for(int x=0;x<4;x++) {
            int a=p[y*4+x][c]; sum+=a; sx+=(2*x-3)*a; sy+=(2*y-3)*a;
        }
#endif
        /* Least-squares plane: slopes sx/40,sy/40; H,V lie at x/y=4. */
        int o=5*sum-3*(sx+sy), num[3]={o,o+8*sx,o+8*sy};
        int bits=c==1?7:6,max=(1<<bits)-1;
        for(int k=0;k<3;k++) {
            int a=clamp((num[k]+40)/80);
            q[k][c]=(a*max+127)/255;
            v[k][c]=(q[k][c]<<(8-bits))|(q[k][c]>>(2*bits-8));
        }
#if !R10_ETC2_VECTORS
        for(int y=0;y<4;y++) for(int x=0;x<4;x++) {
            int a=clamp((x*(v[1][c]-v[0][c])+y*(v[2][c]-v[0][c])+4*v[0][c]+2)>>2);
            int d=p[y*4+x][c]-a; err+=d*d;
        }
        /* Don't finish the expensive planar trial on strongly nonplanar
         * blocks. Such blocks use individual/differential or T instead. */
        if(err>10000) return INT_MAX;
#endif
    }
#if R10_ETC2_VECTORS
    iv4 origin={v[0][0],v[0][1],v[0][2],0},
        dx={v[1][0]-v[0][0],v[1][1]-v[0][1],v[1][2]-v[0][2],0},
        dy={v[2][0]-v[0][0],v[2][1]-v[0][1],v[2][2]-v[0][2],0},sse={0};
    for(int y=0;y<4;y++) for(int x=0;x<4;x++) {
        iv4 a=(x*dx+y*dy+4*origin+2)>>2;
        a&=~(a<0); iv4 mask=a>255;a=(a&~mask)|(mask&255);
        iv4 d=load4(p[y*4+x])-a;sse+=d*d;
    }
    err=sse[0]+sse[1]+sse[2];
    if(err>10000) return INT_MAX;
#endif
    out[0]=(uint8_t)((q[0][0]<<1)|(q[0][1]>>6));
    out[1]=(uint8_t)(((q[0][1]&63)<<1)|(q[0][2]>>5));
    out[2]=(uint8_t)((q[0][2]&24)|((q[0][2]&6)>>1));
    out[3]=(uint8_t)(((q[0][2]&1)<<7)|((q[1][0]&62)<<1)|2|(q[1][0]&1));
    out[4]=(uint8_t)((q[1][1]<<1)|(q[1][2]>>5));
    out[5]=(uint8_t)((q[1][2]<<3)|(q[2][0]>>3));
    out[6]=(uint8_t)((q[2][0]<<5)|(q[2][1]>>2));
    out[7]=(uint8_t)((q[2][1]<<6)|q[2][2]);
    /* Free mode bits: valid R/G differential sums, overflow B. */
    for(int i=0;i<2;i++) {
        int d=(out[i]&7); if(d>=4) d-=8;
        if((out[i]>>3)+d<0) out[i]|=128;
    }
    if((out[2]>>3)+(out[2]&3)<4) out[2]|=4;
    else out[2]|=224;
    return err;
}

static int tmode(const uint8_t p[16][4],uint8_t *out,int limit)
{
    static const int distance[8]={3,6,11,16,23,32,41,64};
    int mn[3]={255,255,255},mx[3]={0},axis=0,center[2][3];
    for(int i=0;i<16;i++) for(int c=0;c<3;c++) {
        if(p[i][c]<mn[c]) mn[c]=p[i][c];
        if(p[i][c]>mx[c]) mx[c]=p[i][c];
    }
    for(int c=1;c<3;c++) if(mx[c]-mn[c]>mx[axis]-mn[axis]) axis=c;
    int sums[2][3]={{0}},n[2]={0};
    for(int i=0;i<16;i++) {
        int k=2*p[i][axis]>mn[axis]+mx[axis]; n[k]++;
        for(int c=0;c<3;c++) sums[k][c]+=p[i][c];
    }
    for(int k=0;k<2;k++) for(int c=0;c<3;c++) center[k][c]=n[k]?(sums[k][c]+n[k]/2)/n[k]:p[0][c];
    /* One RGB k-means refinement also handles non-monotone normal-map edges. */
    memset(sums,0,sizeof sums);n[0]=n[1]=0;
    for(int i=0;i<16;i++) {
        int e[2]={0}; for(int k=0;k<2;k++) for(int c=0;c<3;c++) { int d=p[i][c]-center[k][c]; e[k]+=d*d; }
        int k=e[1]<e[0]; n[k]++; for(int c=0;c<3;c++) sums[k][c]+=p[i][c];
    }
    for(int k=0;k<2;k++) for(int c=0;c<3;c++) if(n[k]) center[k][c]=(sums[k][c]+n[k]/2)/n[k];
    int spread[2]={0},members[2]={0};
    for(int i=0;i<16;i++) {
        int e[2]={0},r[2]={0};
        for(int k=0;k<2;k++) for(int c=0;c<3;c++) {int d=p[i][c]-center[k][c];e[k]+=d*d;r[k]+=d;}
        int k=e[1]<e[0];spread[k]+=r[k]<0?-r[k]:r[k];members[k]++;
    }
    for(int swap=0;swap<2;swap++) {
        int q[2][3]; for(int k=0;k<2;k++) for(int c=0;c<3;c++) q[k][c]=(center[k^swap][c]+8)/17;
        int k=swap^1,estimate=members[k]?spread[k]/(2*members[k]):0,dt=0;
        while(dt<7&&2*estimate>distance[dt]+distance[dt+1]) dt++;
        for(int t=0;t<8;t++) {
            /* Projected cluster spread predicts the three-level distance;
             * inspect its neighbours, plus the minimal-distance palette. */
            if(t!=0&&(t<dt-1||t>dt+1)) continue;
            int16_t pal[4][4]={{0}};int err=0;uint32_t lo=0;
            for(int c=0;c<3;c++) {
                pal[0][c]=q[0][c]*17;pal[2][c]=q[1][c]*17;
                pal[1][c]=clamp(pal[2][c]+distance[t]);pal[3][c]=clamp(pal[2][c]-distance[t]);
            }
            for(int i=0;i<16;i++) {
                int best,sel=nearest(p[i],pal,0,&best);
                err+=best;
                if(err>=limit) break;
                int bit=4*(i%4)+i/4;
                lo|=(uint32_t)(sel&1)<<bit;lo|=(uint32_t)(sel>>1)<<(bit+16);
            }
            if(err<limit) {
                limit=err;
                out[0]=(uint8_t)(((q[0][0]&12)<<1)|(q[0][0]&3));
                if((out[0]>>3)+(out[0]&3)<4) out[0]|=4;else out[0]|=224;
                out[1]=(uint8_t)((q[0][1]<<4)|q[0][2]);
                out[2]=(uint8_t)((q[1][0]<<4)|q[1][1]);
                out[3]=(uint8_t)((q[1][2]<<4)|((t&6)<<1)|2|(t&1));
                be32(out+4,lo);
            }
        }
    }
    return limit;
}

static void color(const uint8_t p[16][4],int a1,uint8_t *out)
{
    uint8_t plane[8]; int pe=INT_MAX;
    if(!a1) {
        pe=planar(p,plane);
        if(pe<=128) { memcpy(out,plane,8); return; }
    }
    int sums[2][2][3]={{{0}}}, counts[2][2]={{0}}, transparent=0;
    if(a1) for(int i=0;i<16;i++) transparent|=p[i][3]<128;
    if(!transparent) {
        opaque_sums(p,sums);
        counts[0][0]=counts[0][1]=counts[1][0]=counts[1][1]=8;
    } else for (int i=0;i<16;i++) {
        if (p[i][3]<128) continue;
        int sx=(i%4)/2, sy=i/8;
        counts[0][sx]++; counts[1][sy]++;
        for(int c=0;c<3;c++) { sums[0][sx][c]+=p[i][c]; sums[1][sy][c]+=p[i][c]; }
    }
    /* Minimize residual variance: maximizing squared mean energy suffices. */
    int energy[2]={0};
    if(!transparent) {
        for(int f=0;f<2;f++) for(int s=0;s<2;s++) for(int c=0;c<3;c++) energy[f]+=(sums[f][s][c]*sums[f][s][c])>>3;
    } else for(int f=0;f<2;f++) for(int s=0;s<2;s++) if(counts[f][s])
        for(int c=0;c<3;c++) energy[f]+=sums[f][s][c]*sums[f][s][c]/counts[f][s];
    int flip=energy[1]>energy[0], q[2][3], base[2][3], diff=1;
    for(int s=0;s<2;s++) for(int c=0;c<3;c++) {
        int n=counts[flip][s], mean=!transparent?(sums[flip][s][c]+4)>>3:n?(sums[flip][s][c]+n/2)/n:0;
        q[s][c]=(mean*31+127)/255;
    }
    for(int c=0;c<3;c++) if(q[1][c]-q[0][c]<-4 || q[1][c]-q[0][c]>3) diff=0;
    if(a1) {
        /* Punchthrough has differential endpoints even when opaque-bit=0.
         * Constrain the pair jointly rather than allowing a T/H escape. */
        if(!diff) for(int c=0;c<3;c++) {
            int d=q[1][c]-q[0][c];
            if(d < -4 || d > 3) {
                d=d<0?-4:3;
                int first=(q[0][c]+q[1][c]-d+1)/2;
                if(first<0) first=0;
                if(first>31) first=31;
                if(first+d<0) first=-d;
                if(first+d>31) first=31-d;
                q[0][c]=first; q[1][c]=first+d;
            }
        }
        diff=1;
    }
    uint32_t hi=0,lo=0;
    for(int c=0;c<3;c++) {
        if(!diff) for(int s=0;s<2;s++) {
            int n=counts[flip][s], mean=!transparent?(sums[flip][s][c]+4)>>3:n?(sums[flip][s][c]+n/2)/n:0;
            q[s][c]=(mean+8)/17;
        }
        for(int s=0;s<2;s++) base[s][c]=diff?((q[s][c]<<3)|(q[s][c]>>2)):q[s][c]*17;
        unsigned b=diff?(unsigned)((q[0][c]<<3)|((q[1][c]-q[0][c])&7)):(unsigned)((q[0][c]<<4)|q[1][c]);
        hi|=b<<(24-8*c);
    }
    int punch=a1&&transparent;
    hi|=(unsigned)flip | (unsigned)(a1?!transparent:diff)<<1;
    int rgb_error=0;
    for(int s=0;s<2;s++) {
        int ids[8], n=0; int16_t residual[8]={0};
        for(int i=0;i<16;i++) if((flip?i/8:(i%4)/2)==s && !(punch&&p[i][3]<128)) {
            ids[n]=i;
            residual[n]=(int)p[i][0]+p[i][1]+p[i][2]-base[s][0]-base[s][1]-base[s][2]; n++;
        }
        int table=table_for(residual,n,punch);
        hi|=(unsigned)table<<(s?2:5);
        int mods[4]={punch?0:small[table],large[table],punch?0:-small[table],-large[table]};
        int16_t pal[4][4]={{0}};
        for(int k=0;k<4;k++) for(int c=0;c<3;c++) pal[k][c]=clamp(base[s][c]+mods[k]);
        int unclipped=1;
        for(int c=0;c<3;c++) if(base[s][c]<large[table] || base[s][c]>255-large[table]) unclipped=0;
        for(int j=0;j<n;j++) {
            int i=ids[j], besterr=INT_MAX, selector=0;
            if(unclipped) {
                /* Without channel clipping the RGB nearest-neighbour problem
                 * projects exactly onto (1,1,1), requiring just two compares. */
                int r=residual[j],v=r<0?-r:r;
                int big=2*v>3*((punch?0:small[table])+large[table]);
                selector=big|(r<0?2:0);
                if(punch&&!big) selector=0;
                int dr=p[i][0]-pal[selector][0],dg=p[i][1]-pal[selector][1],db=p[i][2]-pal[selector][2];
                besterr=dr*dr+dg*dg+db*db;
            } else {
                selector=nearest(p[i],pal,punch,&besterr);
            }
            int bit=(i%4)*4+i/4;
            rgb_error+=besterr;
            lo|=(uint32_t)(selector&1)<<bit; lo|=(uint32_t)(selector>>1)<<(bit+16);
        }
    }
    if(punch) for(int i=0;i<16;i++) if(p[i][3]<128) lo|=UINT32_C(1)<<((i%4)*4+i/4+16);
    be32(out,hi); be32(out+4,lo);
    if(pe<rgb_error) { memcpy(out,plane,8); rgb_error=pe; }
    if(!a1&&rgb_error>3000&&rgb_error<50000) (void)tmode(p,out,rgb_error);
}

/* EAC table 0 in increasing order; selectors are the spec's nonmonotone
 * ordering. Three multipliers around range/29; midpoint compensates -15/+14. */
static void alpha(const uint8_t p[16][4],uint8_t *out)
{
    static const int mod[8]={-15,-9,-6,-3,2,5,8,14};
    static const int sel[8]={3,2,1,0,4,5,6,7};
    int mn=255,mx=0;
    for(int i=0;i<16;i++) { int a=p[i][3]; if(a<mn) mn=a; if(a>mx) mx=a; }
    if(mn==mx) { memset(out,0,8); out[0]=(uint8_t)mn; return; }
    int initial=(mx-mn+14)/29; if(initial<1) initial=1;
    int best=INT_MAX,bbase=0,bmult=0; uint64_t bits=0;
    for(int m=initial-1;m<=initial+1;m++) if(m>=1&&m<=15) {
        int base=(mn+mx+m)/2, pal[8],err=0; uint64_t idx=0;
        for(int k=0;k<8;k++) pal[k]=clamp(base+mod[k]*m);
        for(int i=0;i<16;i++) {
            int a=p[i][3], k=0;
            /* Binary search the nearest palette entry through midpoints. */
            k=a*2>pal[3]+pal[4]?4:0;
            k+=a*2>pal[k+1]+pal[k+2]?2:0;
            k+=a*2>pal[k]+pal[k+1]?1:0;
            int d=a-pal[k]; err+=d*d;
            idx|=(uint64_t)sel[k]<<(45-3*((i%4)*4+i/4));
        }
        if(err<best) { best=err; bbase=base; bmult=m; bits=idx; }
    }
    out[0]=(uint8_t)bbase; out[1]=(uint8_t)(bmult<<4);
    for(int j=0;j<6;j++) out[2+j]=(uint8_t)(bits>>(40-8*j));
}

void r10_etc2_encode(const uint8_t *rgba,int w,int h,int stride,int fmt,uint8_t *out)
{
    if(!out || !valid(rgba,w,h,stride) || !r10_etc2_size(w,h,fmt)) return;
    size_t bw=((size_t)w+3)/4,bh=((size_t)h+3)/4;
    for(size_t by=0;by<bh;by++) for(size_t bx=0;bx<bw;bx++) {
        uint8_t p[16][4];
        if(bx*4+4<=(size_t)w && by*4+4<=(size_t)h) {
            for(int y=0;y<4;y++) memcpy(p+y*4,rgba+(by*4+y)*stride+bx*16,16);
        } else for(int y=0;y<4;y++) for(int x=0;x<4;x++) {
            size_t sx=bx*4+x,sy=by*4+y;
            if(sx>=(size_t)w) sx=(size_t)w-1;
            if(sy>=(size_t)h) sy=(size_t)h-1;
            memcpy(p[y*4+x],rgba+sy*stride+sx*4,4);
        }
        if(fmt==R10_ETC2_RGBA8_EAC) { alpha(p,out); color(p,0,out+8); out+=16; }
        else { color(p,fmt==R10_ETC2_RGB8A1,out); out+=8; }
    }
}
