/* Test-only implementation from Khronos Data Format Specification 1.4 ch.22:
 * https://registry.khronos.org/DataFormat/specs/1.4/dataformat.1.4.html
 * No encoder helpers/tables included. Byte-level field extraction, deliberately
 * unlike the encoder's word assembly. Includes H (not emitted by encoder). */
#include "reference_decode.h"
#include <stddef.h>
static const int intensity[8][4]={
 {2,8,-2,-8},{5,17,-5,-17},{9,29,-9,-29},{13,42,-13,-42},
 {18,60,-18,-60},{24,80,-24,-80},{33,106,-33,-106},{47,183,-47,-183}};
static const int eac[16][8]={
 {-3,-6,-9,-15,2,5,8,14},{-3,-7,-10,-13,2,6,9,12},
 {-2,-5,-8,-13,1,4,7,12},{-2,-4,-6,-13,1,3,5,12},
 {-3,-6,-8,-12,2,5,7,11},{-3,-7,-9,-11,2,6,8,10},
 {-4,-7,-8,-11,3,6,7,10},{-3,-5,-8,-11,2,4,7,10},
 {-2,-6,-8,-10,1,5,7,9},{-2,-5,-8,-10,1,4,7,9},
 {-2,-4,-8,-10,1,3,7,9},{-2,-5,-7,-10,1,4,6,9},
 {-3,-4,-7,-10,2,3,6,9},{-1,-2,-3,-10,0,1,2,9},
 {-4,-6,-8,-9,3,5,7,8},{-3,-5,-7,-9,2,4,6,8}};
static uint8_t sat(int v) { return (uint8_t)(v<0?0:v>255?255:v); }
int etc2_reference_decode(const uint8_t *blocks,int w,int h,int fmt,uint8_t *rgba)
{
 for(int by=0;by<h;by+=4) for(int bx=0;bx<w;bx+=4) {
    const uint8_t *alpha=fmt==2?blocks:0,*b=blocks+(fmt==2?8:0);
    int diff=(b[3]>>1)&1, flip=b[3]&1, punch=fmt==1&&!diff, rgb[2][3],plane=0,tm=0,hm=0,ep[3][3],palette[4][3];
    for(int c=0;c<3;c++) {
        if(diff||fmt==1) {
            int a=b[c]>>3,delta=b[c]&7;
            if(delta>=4) delta-=8;
            int second=a+delta;
            if(second<0||second>31) {
                if(c==0) tm=1;
                else if(c==1&&!tm) hm=1;
                else if(c==2&&!tm&&!hm) plane=1;
                second=0;
            }
            /* Bit replication, not normalized scaling with rounding. */
            rgb[0][c]=(a<<3)|(a>>2); rgb[1][c]=(second<<3)|(second>>2);
        } else { rgb[0][c]=(b[c]>>4)*17; rgb[1][c]=(b[c]&15)*17; }
    }
    if(hm) {
        static const int dist[8]={3,6,11,16,23,32,41,64};
        int a[3]={(b[0]>>3)&15,((b[0]&7)<<1)|((b[1]>>4)&1),(b[1]&8)|((b[1]&3)<<1)|(b[2]>>7)};
        int z[3]={(b[2]>>3)&15,((b[2]&7)<<1)|(b[3]>>7),(b[3]>>3)&15};
        int packed_a=(a[0]<<8)|(a[1]<<4)|a[2],packed_z=(z[0]<<8)|(z[1]<<4)|z[2];
        int d=dist[(b[3]&4)|((b[3]&1)<<1)|(packed_a>=packed_z)];
        for(int c=0;c<3;c++) {palette[0][c]=sat(17*a[c]+d);palette[1][c]=sat(17*a[c]-d);palette[2][c]=sat(17*z[c]+d);palette[3][c]=sat(17*z[c]-d);}
    }
    if(tm) {
        static const int dist[8]={3,6,11,16,23,32,41,64};
        int a[3]={(((b[0]>>3)&3)*4+(b[0]&3))*17,(b[1]>>4)*17,(b[1]&15)*17};
        int z[3]={(b[2]>>4)*17,(b[2]&15)*17,(b[3]>>4)*17};
        int d=dist[((b[3]>>1)&6)|(b[3]&1)];
        for(int c=0;c<3;c++) {palette[0][c]=a[c];palette[1][c]=sat(z[c]+d);palette[2][c]=z[c];palette[3][c]=sat(z[c]-d);}
    }
    if(plane) {
        if(punch) return 0;
        /* 6:7:6 endpoints O,H,V from table 141(g). */
        ep[0][0]=(b[0]>>1)&63;
        ep[0][1]=((b[0]&1)<<6)|((b[1]>>1)&63);
        ep[0][2]=((b[1]&1)<<5)|(b[2]&24)|((b[2]&3)<<1)|(b[3]>>7);
        ep[1][0]=((b[3]>>1)&62)|(b[3]&1);
        ep[1][1]=b[4]>>1; ep[1][2]=((b[4]&1)<<5)|(b[5]>>3);
        ep[2][0]=((b[5]&7)<<3)|(b[6]>>5);
        ep[2][1]=((b[6]&31)<<2)|(b[7]>>6); ep[2][2]=b[7]&63;
        for(int k=0;k<3;k++) for(int c=0;c<3;c++) {
            int v=ep[k][c]; ep[k][c]=c==1?(v<<1)|(v>>6):(v<<2)|(v>>4);
        }
    }
    unsigned high=(unsigned)b[4]*256+b[5],low=(unsigned)b[6]*256+b[7];
    uint64_t abits=0;
    if(alpha) for(int i=2;i<8;i++) abits=abits*256+alpha[i];
    for(int y=0;y<4;y++) for(int x=0;x<4;x++) {
        if(bx+x>=w||by+y>=h) continue;
        int bit=4*x+y, idx=(int)((low>>bit)&1)+2*(int)((high>>bit)&1);
        int half=flip?y/2:x/2, table=half?((b[3]>>2)&7):(b[3]>>5);
        int mod=intensity[table][idx];
        if(punch&&(idx==0||idx==2)) mod=0;
        uint8_t *p=rgba+((size_t)(by+y)*w+bx+x)*4;
        for(int c=0;c<3;c++) p[c]=(tm||hm)?(uint8_t)palette[idx][c]:plane?sat((x*(ep[1][c]-ep[0][c])+y*(ep[2][c]-ep[0][c])+4*ep[0][c]+2)>>2):sat(rgb[half][c]+mod);
        p[3]=punch&&idx==2?0:255;
        if(p[3]==0) p[0]=p[1]=p[2]=0;
        if(alpha) {
            int ai=(int)((abits>>(45-3*bit))&7);
            p[3]=sat(alpha[0]+(alpha[1]>>4)*eac[alpha[1]&15][ai]);
        }
    }
    blocks+=fmt==2?16:8;
 }
 return 1;
}
