/* Steady-gain batches from sub_0A02352E. Binary64 multiply/add followed by
 * binary32 store matches the shipped lifted x87 model; no FMA/fast math.
 * Leave one complete lifted iteration to reconstruct x87 shadows and flags.
 * No machine-ticket release. Ramps, general matrices and SIMD helpers fall back. */
static int gainmix_mode = -1;
static int gainmix_overlap(uint64_t a, uint64_t n, uint64_t b, uint64_t m)
{ return a < b+m && b < a+n; }
static float gainmix_load(uint32_t p) { float f; memcpy(&f, GPTR(p), 4); return f; }
static void gainmix_store(uint32_t p, float f) { memcpy(GPTR(p), &f, 4); }
int void_cryo_fmod_gainmix(uint32_t *source, uint32_t *dest, uint32_t *count,
                          uint32_t frame, unsigned path)
{
    if (gainmix_mode < 0) {
        const char *e = getenv("CRYO_FMOD_GAINMIX_NATIVE");
        gainmix_mode = e && !strcmp(e, "1"); /* default OFF: slower than production x87 locals on PC */
    }
    uint32_t n=*count, s=*source, d=*dest, ss, ds;
    if (!gainmix_mode || n<2 || n>1024 || frame<0x44c) return 0;
    switch (path) {
    case 0: ss=16; ds=32; break; /* L_0A0236B2 */
    case 1: ss=32; ds=32; break; /* L_0A023802 */
    case 2: ss=16; ds=96; break; /* L_0A023BCF */
    case 3: ss=32; ds=96; break; /* L_0A023F34 */
    case 4: ss=96; ds=96; break; /* L_0A0242C1 */
    case 5: ss=8; ds=64; break; /* L_0A024767 */
    case 6: ss=32; ds=128; break; /* L_0A024B0E */
    case 7: ss=64; ds=64; break; /* L_0A024ED7 */
    default: return 0;
    }
    uint64_t sb=(uint64_t)n*ss, db=(uint64_t)n*ds;
    if ((uint64_t)s+sb>0x100000000ull || (uint64_t)d+db>0x100000000ull ||
        (uint64_t)frame+28>0x100000000ull ||
        gainmix_overlap(s,sb,d,db) ||
        gainmix_overlap(s,sb,frame-0x44c,0x468) ||
        gainmix_overlap(d,db,frame-0x44c,0x468)) return 0;
    for (uint64_t i=0;i<sb;i+=4)
        if ((MEM32(s+(uint32_t)i)&0x7f800000u)==0x7f800000u) return 0;
    for (uint64_t i=0;i<db;i+=4)
        if ((MEM32(d+(uint32_t)i)&0x7f800000u)==0x7f800000u) return 0;
    switch (path) {
    case 0: { /* L_0A0236B2, 8 outputs per iteration */
        double c0=(double)gainmix_load(frame-1088u);
        double c1=(double)gainmix_load(frame-1024u);
        if (!isfinite(c0) || !isfinite(c1)) return 0;
        for (uint32_t i=0;i<n-1;++i) {
            gainmix_store(d+0u, (float)(c0*(double)gainmix_load(s+0u)+(double)gainmix_load(d+0u)));
            gainmix_store(d+4u, (float)(c1*(double)gainmix_load(s+0u)+(double)gainmix_load(d+4u)));
            gainmix_store(d+8u, (float)(c0*(double)gainmix_load(s+4u)+(double)gainmix_load(d+8u)));
            gainmix_store(d+12u, (float)(c1*(double)gainmix_load(s+4u)+(double)gainmix_load(d+12u)));
            gainmix_store(d+16u, (float)(c0*(double)gainmix_load(s+8u)+(double)gainmix_load(d+16u)));
            gainmix_store(d+20u, (float)(c1*(double)gainmix_load(s+8u)+(double)gainmix_load(d+20u)));
            gainmix_store(d+24u, (float)(c0*(double)gainmix_load(s+12u)+(double)gainmix_load(d+24u)));
            gainmix_store(d+28u, (float)(c1*(double)gainmix_load(s+12u)+(double)gainmix_load(d+28u)));
            s+=ss; d+=ds;
        }
        break;
    }
    case 1: { /* L_0A023802, 8 outputs per iteration */
        double c0=(double)gainmix_load(frame-1088u);
        double c1=(double)gainmix_load(frame-1020u);
        if (!isfinite(c0) || !isfinite(c1)) return 0;
        for (uint32_t i=0;i<n-1;++i) {
            gainmix_store(d+0u, (float)(c0*(double)gainmix_load(s+0u)+(double)gainmix_load(d+0u)));
            gainmix_store(d+4u, (float)(c1*(double)gainmix_load(s+4u)+(double)gainmix_load(d+4u)));
            gainmix_store(d+8u, (float)(c0*(double)gainmix_load(s+8u)+(double)gainmix_load(d+8u)));
            gainmix_store(d+12u, (float)(c1*(double)gainmix_load(s+12u)+(double)gainmix_load(d+12u)));
            gainmix_store(d+16u, (float)(c0*(double)gainmix_load(s+16u)+(double)gainmix_load(d+16u)));
            gainmix_store(d+20u, (float)(c1*(double)gainmix_load(s+20u)+(double)gainmix_load(d+20u)));
            gainmix_store(d+24u, (float)(c0*(double)gainmix_load(s+24u)+(double)gainmix_load(d+24u)));
            gainmix_store(d+28u, (float)(c1*(double)gainmix_load(s+28u)+(double)gainmix_load(d+28u)));
            s+=ss; d+=ds;
        }
        break;
    }
    case 2: { /* L_0A023BCF, 24 outputs per iteration */
        double c0=(double)gainmix_load(frame-1088u);
        double c1=(double)gainmix_load(frame-1024u);
        double c2=(double)gainmix_load(frame-960u);
        double c3=(double)gainmix_load(frame-896u);
        double c4=(double)gainmix_load(frame-832u);
        double c5=(double)gainmix_load(frame-768u);
        if (!isfinite(c0) || !isfinite(c1) || !isfinite(c2) || !isfinite(c3) || !isfinite(c4) || !isfinite(c5)) return 0;
        for (uint32_t i=0;i<n-1;++i) {
            gainmix_store(d+0u, (float)(c0*(double)gainmix_load(s+0u)+(double)gainmix_load(d+0u)));
            gainmix_store(d+4u, (float)(c1*(double)gainmix_load(s+0u)+(double)gainmix_load(d+4u)));
            gainmix_store(d+8u, (float)(c2*(double)gainmix_load(s+0u)+(double)gainmix_load(d+8u)));
            gainmix_store(d+12u, (float)(c3*(double)gainmix_load(s+0u)+(double)gainmix_load(d+12u)));
            gainmix_store(d+16u, (float)(c4*(double)gainmix_load(s+0u)+(double)gainmix_load(d+16u)));
            gainmix_store(d+20u, (float)(c5*(double)gainmix_load(s+0u)+(double)gainmix_load(d+20u)));
            gainmix_store(d+24u, (float)(c0*(double)gainmix_load(s+4u)+(double)gainmix_load(d+24u)));
            gainmix_store(d+28u, (float)(c1*(double)gainmix_load(s+4u)+(double)gainmix_load(d+28u)));
            gainmix_store(d+32u, (float)(c2*(double)gainmix_load(s+4u)+(double)gainmix_load(d+32u)));
            gainmix_store(d+36u, (float)(c3*(double)gainmix_load(s+4u)+(double)gainmix_load(d+36u)));
            gainmix_store(d+40u, (float)(c4*(double)gainmix_load(s+4u)+(double)gainmix_load(d+40u)));
            gainmix_store(d+44u, (float)(c5*(double)gainmix_load(s+4u)+(double)gainmix_load(d+44u)));
            gainmix_store(d+48u, (float)(c0*(double)gainmix_load(s+8u)+(double)gainmix_load(d+48u)));
            gainmix_store(d+52u, (float)(c1*(double)gainmix_load(s+8u)+(double)gainmix_load(d+52u)));
            gainmix_store(d+56u, (float)(c2*(double)gainmix_load(s+8u)+(double)gainmix_load(d+56u)));
            gainmix_store(d+60u, (float)(c3*(double)gainmix_load(s+8u)+(double)gainmix_load(d+60u)));
            gainmix_store(d+64u, (float)(c4*(double)gainmix_load(s+8u)+(double)gainmix_load(d+64u)));
            gainmix_store(d+68u, (float)(c5*(double)gainmix_load(s+8u)+(double)gainmix_load(d+68u)));
            gainmix_store(d+72u, (float)(c0*(double)gainmix_load(s+12u)+(double)gainmix_load(d+72u)));
            gainmix_store(d+76u, (float)(c1*(double)gainmix_load(s+12u)+(double)gainmix_load(d+76u)));
            gainmix_store(d+80u, (float)(c2*(double)gainmix_load(s+12u)+(double)gainmix_load(d+80u)));
            gainmix_store(d+84u, (float)(c3*(double)gainmix_load(s+12u)+(double)gainmix_load(d+84u)));
            gainmix_store(d+88u, (float)(c4*(double)gainmix_load(s+12u)+(double)gainmix_load(d+88u)));
            gainmix_store(d+92u, (float)(c5*(double)gainmix_load(s+12u)+(double)gainmix_load(d+92u)));
            s+=ss; d+=ds;
        }
        break;
    }
    case 3: { /* L_0A023F34, 8 outputs per iteration */
        double c0=(double)gainmix_load(frame-1088u);
        double c1=(double)gainmix_load(frame-1020u);
        if (!isfinite(c0) || !isfinite(c1)) return 0;
        for (uint32_t i=0;i<n-1;++i) {
            gainmix_store(d+0u, (float)(c0*(double)gainmix_load(s+0u)+(double)gainmix_load(d+0u)));
            gainmix_store(d+4u, (float)(c1*(double)gainmix_load(s+4u)+(double)gainmix_load(d+4u)));
            gainmix_store(d+24u, (float)(c0*(double)gainmix_load(s+8u)+(double)gainmix_load(d+24u)));
            gainmix_store(d+28u, (float)(c1*(double)gainmix_load(s+12u)+(double)gainmix_load(d+28u)));
            gainmix_store(d+48u, (float)(c0*(double)gainmix_load(s+16u)+(double)gainmix_load(d+48u)));
            gainmix_store(d+52u, (float)(c1*(double)gainmix_load(s+20u)+(double)gainmix_load(d+52u)));
            gainmix_store(d+72u, (float)(c0*(double)gainmix_load(s+24u)+(double)gainmix_load(d+72u)));
            gainmix_store(d+76u, (float)(c1*(double)gainmix_load(s+28u)+(double)gainmix_load(d+76u)));
            s+=ss; d+=ds;
        }
        break;
    }
    case 4: { /* L_0A0242C1, 24 outputs per iteration */
        double c0=(double)gainmix_load(frame-1088u);
        double c1=(double)gainmix_load(frame-1020u);
        double c2=(double)gainmix_load(frame-952u);
        double c3=(double)gainmix_load(frame-884u);
        double c4=(double)gainmix_load(frame-816u);
        double c5=(double)gainmix_load(frame-748u);
        if (!isfinite(c0) || !isfinite(c1) || !isfinite(c2) || !isfinite(c3) || !isfinite(c4) || !isfinite(c5)) return 0;
        for (uint32_t i=0;i<n-1;++i) {
            gainmix_store(d+0u, (float)(c0*(double)gainmix_load(s+0u)+(double)gainmix_load(d+0u)));
            gainmix_store(d+4u, (float)(c1*(double)gainmix_load(s+4u)+(double)gainmix_load(d+4u)));
            gainmix_store(d+8u, (float)(c2*(double)gainmix_load(s+8u)+(double)gainmix_load(d+8u)));
            gainmix_store(d+12u, (float)(c3*(double)gainmix_load(s+12u)+(double)gainmix_load(d+12u)));
            gainmix_store(d+16u, (float)(c4*(double)gainmix_load(s+16u)+(double)gainmix_load(d+16u)));
            gainmix_store(d+20u, (float)(c5*(double)gainmix_load(s+20u)+(double)gainmix_load(d+20u)));
            gainmix_store(d+24u, (float)(c0*(double)gainmix_load(s+24u)+(double)gainmix_load(d+24u)));
            gainmix_store(d+28u, (float)(c1*(double)gainmix_load(s+28u)+(double)gainmix_load(d+28u)));
            gainmix_store(d+32u, (float)(c2*(double)gainmix_load(s+32u)+(double)gainmix_load(d+32u)));
            gainmix_store(d+36u, (float)(c3*(double)gainmix_load(s+36u)+(double)gainmix_load(d+36u)));
            gainmix_store(d+40u, (float)(c4*(double)gainmix_load(s+40u)+(double)gainmix_load(d+40u)));
            gainmix_store(d+44u, (float)(c5*(double)gainmix_load(s+44u)+(double)gainmix_load(d+44u)));
            gainmix_store(d+48u, (float)(c0*(double)gainmix_load(s+48u)+(double)gainmix_load(d+48u)));
            gainmix_store(d+52u, (float)(c1*(double)gainmix_load(s+52u)+(double)gainmix_load(d+52u)));
            gainmix_store(d+56u, (float)(c2*(double)gainmix_load(s+56u)+(double)gainmix_load(d+56u)));
            gainmix_store(d+60u, (float)(c3*(double)gainmix_load(s+60u)+(double)gainmix_load(d+60u)));
            gainmix_store(d+64u, (float)(c4*(double)gainmix_load(s+64u)+(double)gainmix_load(d+64u)));
            gainmix_store(d+68u, (float)(c5*(double)gainmix_load(s+68u)+(double)gainmix_load(d+68u)));
            gainmix_store(d+72u, (float)(c0*(double)gainmix_load(s+72u)+(double)gainmix_load(d+72u)));
            gainmix_store(d+76u, (float)(c1*(double)gainmix_load(s+76u)+(double)gainmix_load(d+76u)));
            gainmix_store(d+80u, (float)(c2*(double)gainmix_load(s+80u)+(double)gainmix_load(d+80u)));
            gainmix_store(d+84u, (float)(c3*(double)gainmix_load(s+84u)+(double)gainmix_load(d+84u)));
            gainmix_store(d+88u, (float)(c4*(double)gainmix_load(s+88u)+(double)gainmix_load(d+88u)));
            gainmix_store(d+92u, (float)(c5*(double)gainmix_load(s+92u)+(double)gainmix_load(d+92u)));
            s+=ss; d+=ds;
        }
        break;
    }
    case 5: { /* L_0A024767, 16 outputs per iteration */
        double c0=(double)gainmix_load(frame-1088u);
        double c1=(double)gainmix_load(frame-1024u);
        double c2=(double)gainmix_load(frame-960u);
        double c3=(double)gainmix_load(frame-896u);
        double c4=(double)gainmix_load(frame-832u);
        double c5=(double)gainmix_load(frame-768u);
        double c6=(double)gainmix_load(frame-704u);
        double c7=(double)gainmix_load(frame-640u);
        if (!isfinite(c0) || !isfinite(c1) || !isfinite(c2) || !isfinite(c3) || !isfinite(c4) || !isfinite(c5) || !isfinite(c6) || !isfinite(c7)) return 0;
        for (uint32_t i=0;i<n-1;++i) {
            gainmix_store(d+0u, (float)(c0*(double)gainmix_load(s+0u)+(double)gainmix_load(d+0u)));
            gainmix_store(d+4u, (float)(c1*(double)gainmix_load(s+0u)+(double)gainmix_load(d+4u)));
            gainmix_store(d+8u, (float)(c2*(double)gainmix_load(s+0u)+(double)gainmix_load(d+8u)));
            gainmix_store(d+12u, (float)(c3*(double)gainmix_load(s+0u)+(double)gainmix_load(d+12u)));
            gainmix_store(d+16u, (float)(c4*(double)gainmix_load(s+0u)+(double)gainmix_load(d+16u)));
            gainmix_store(d+20u, (float)(c5*(double)gainmix_load(s+0u)+(double)gainmix_load(d+20u)));
            gainmix_store(d+24u, (float)(c6*(double)gainmix_load(s+0u)+(double)gainmix_load(d+24u)));
            gainmix_store(d+28u, (float)(c7*(double)gainmix_load(s+0u)+(double)gainmix_load(d+28u)));
            gainmix_store(d+32u, (float)(c0*(double)gainmix_load(s+4u)+(double)gainmix_load(d+32u)));
            gainmix_store(d+36u, (float)(c1*(double)gainmix_load(s+4u)+(double)gainmix_load(d+36u)));
            gainmix_store(d+40u, (float)(c2*(double)gainmix_load(s+4u)+(double)gainmix_load(d+40u)));
            gainmix_store(d+44u, (float)(c3*(double)gainmix_load(s+4u)+(double)gainmix_load(d+44u)));
            gainmix_store(d+48u, (float)(c4*(double)gainmix_load(s+4u)+(double)gainmix_load(d+48u)));
            gainmix_store(d+52u, (float)(c5*(double)gainmix_load(s+4u)+(double)gainmix_load(d+52u)));
            gainmix_store(d+56u, (float)(c6*(double)gainmix_load(s+4u)+(double)gainmix_load(d+56u)));
            gainmix_store(d+60u, (float)(c7*(double)gainmix_load(s+4u)+(double)gainmix_load(d+60u)));
            s+=ss; d+=ds;
        }
        break;
    }
    case 6: { /* L_0A024B0E, 8 outputs per iteration */
        double c0=(double)gainmix_load(frame-1088u);
        double c1=(double)gainmix_load(frame-1020u);
        if (!isfinite(c0) || !isfinite(c1)) return 0;
        for (uint32_t i=0;i<n-1;++i) {
            gainmix_store(d+0u, (float)(c0*(double)gainmix_load(s+0u)+(double)gainmix_load(d+0u)));
            gainmix_store(d+4u, (float)(c1*(double)gainmix_load(s+4u)+(double)gainmix_load(d+4u)));
            gainmix_store(d+32u, (float)(c0*(double)gainmix_load(s+8u)+(double)gainmix_load(d+32u)));
            gainmix_store(d+36u, (float)(c1*(double)gainmix_load(s+12u)+(double)gainmix_load(d+36u)));
            gainmix_store(d+64u, (float)(c0*(double)gainmix_load(s+16u)+(double)gainmix_load(d+64u)));
            gainmix_store(d+68u, (float)(c1*(double)gainmix_load(s+20u)+(double)gainmix_load(d+68u)));
            gainmix_store(d+96u, (float)(c0*(double)gainmix_load(s+24u)+(double)gainmix_load(d+96u)));
            gainmix_store(d+100u, (float)(c1*(double)gainmix_load(s+28u)+(double)gainmix_load(d+100u)));
            s+=ss; d+=ds;
        }
        break;
    }
    case 7: { /* L_0A024ED7, 16 outputs per iteration */
        double c0=(double)gainmix_load(frame-1088u);
        double c1=(double)gainmix_load(frame-1020u);
        double c2=(double)gainmix_load(frame-952u);
        double c3=(double)gainmix_load(frame-884u);
        double c4=(double)gainmix_load(frame-816u);
        double c5=(double)gainmix_load(frame-748u);
        double c6=(double)gainmix_load(frame-680u);
        double c7=(double)gainmix_load(frame-612u);
        if (!isfinite(c0) || !isfinite(c1) || !isfinite(c2) || !isfinite(c3) || !isfinite(c4) || !isfinite(c5) || !isfinite(c6) || !isfinite(c7)) return 0;
        for (uint32_t i=0;i<n-1;++i) {
            gainmix_store(d+0u, (float)(c0*(double)gainmix_load(s+0u)+(double)gainmix_load(d+0u)));
            gainmix_store(d+4u, (float)(c1*(double)gainmix_load(s+4u)+(double)gainmix_load(d+4u)));
            gainmix_store(d+8u, (float)(c2*(double)gainmix_load(s+8u)+(double)gainmix_load(d+8u)));
            gainmix_store(d+12u, (float)(c3*(double)gainmix_load(s+12u)+(double)gainmix_load(d+12u)));
            gainmix_store(d+16u, (float)(c4*(double)gainmix_load(s+16u)+(double)gainmix_load(d+16u)));
            gainmix_store(d+20u, (float)(c5*(double)gainmix_load(s+20u)+(double)gainmix_load(d+20u)));
            gainmix_store(d+24u, (float)(c6*(double)gainmix_load(s+24u)+(double)gainmix_load(d+24u)));
            gainmix_store(d+28u, (float)(c7*(double)gainmix_load(s+28u)+(double)gainmix_load(d+28u)));
            gainmix_store(d+32u, (float)(c0*(double)gainmix_load(s+32u)+(double)gainmix_load(d+32u)));
            gainmix_store(d+36u, (float)(c1*(double)gainmix_load(s+36u)+(double)gainmix_load(d+36u)));
            gainmix_store(d+40u, (float)(c2*(double)gainmix_load(s+40u)+(double)gainmix_load(d+40u)));
            gainmix_store(d+44u, (float)(c3*(double)gainmix_load(s+44u)+(double)gainmix_load(d+44u)));
            gainmix_store(d+48u, (float)(c4*(double)gainmix_load(s+48u)+(double)gainmix_load(d+48u)));
            gainmix_store(d+52u, (float)(c5*(double)gainmix_load(s+52u)+(double)gainmix_load(d+52u)));
            gainmix_store(d+56u, (float)(c6*(double)gainmix_load(s+56u)+(double)gainmix_load(d+56u)));
            gainmix_store(d+60u, (float)(c7*(double)gainmix_load(s+60u)+(double)gainmix_load(d+60u)));
            s+=ss; d+=ds;
        }
        break;
    }
    }
    *source=s; *dest=d; *count=1;
    return 1;
}
