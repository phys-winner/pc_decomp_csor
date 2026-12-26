/* Stereo PCM16 linear interpolation, 0A081670..0A08174A.
 * Batch all but the final pair: lifted tail materializes every scratch/XMM/
 * integer/flag result. Disjoint ranges make earlier scratch writes dead.
 * Large batches drop the guest machine (CRYO_FMOD_UNLOCK). No fast math. */
static int ssemix_mode = -1;
static int ssemix_overlap(uint64_t a, uint64_t n, uint64_t b, uint64_t m)
{ return a < b + m && b < a + n; }
int void_cryo_fmod_ssemix(uint32_t *phase, uint32_t *source,
                        uint32_t *output, uint32_t *pairs,
                        uint32_t step, uint32_t stride, uint32_t stack)
{
    if (ssemix_mode < 0) {
        const char *e = getenv("CRYO_FMOD_SSEMIX_NATIVE");
        ssemix_mode = !(e && !strcmp(e, "0")); /* PC bit-exact, >1.5x at -O2 */
    }
    uint32_t n = *pairs;
    if (!ssemix_mode || n < 2 || n > 2048 || stride > 16) return 0;
    uint64_t lo = (uint64_t)*source * 4;
    uint64_t extent = ((uint64_t)stride + 1) * (2u*n) * 4 + 8;
    uint64_t dst = *output, bytes = (uint64_t)n * 16;
    if (lo + extent > 0x100000000ull || dst + bytes > 0x100000000ull ||
        ssemix_overlap(lo, extent, dst, bytes) ||
        ssemix_overlap(lo, extent, stack, 96) ||
        ssemix_overlap(dst, bytes, stack, 96) ||
        ssemix_overlap(dst, bytes, 0x0A081400u, 48) ||
        ssemix_overlap(stack, 96, 0x0A081400u, 48)) return 0;
    float scale[4], fraction[4], one[4];
    memcpy(scale, GPTR(0x0A081400u), 16);
    memcpy(fraction, GPTR(0x0A081410u), 16);
    memcpy(one, GPTR(0x0A081420u), 16);
    uint32_t p = *phase, s = *source, d = *output;
    int unlock = n >= 256u;
    if (unlock) void_machine_unlocked_begin();
    uint32_t i=0;
#if defined(__aarch64__)
    if (fmod_simd()) { ssemix_simd(&p, &s, &d, n-1, step, stride, scale, fraction, one); i=n-1; }
#endif
    for (; i<n-1; ++i) {
        float a[4], b[4], t[4];
        for (unsigned j=0; j<2; ++j) {
            for (unsigned c=0; c<2; ++c) {
                a[2*j+c] = (float)(int16_t)MEM16(s*4u+c*2u);
                b[2*j+c] = (float)(int16_t)MEM16(s*4u+4u+c*2u);
                t[2*j+c] = (float)(p >> 1);
            }
            uint32_t old=p; p+=step; s+=stride+(p<old);
        }
        for (unsigned k=0; k<4; ++k) {
            float x=a[k]*scale[k], y=b[k]*scale[k];
            float f=t[k]*fraction[k], inv=one[k]-f;
            y=y*f; x=x*inv; x=x+y;
            memcpy(GPTR(d+k*4u), &x, 4);
        }
        d+=16;
    }
    if (unlock) void_machine_unlocked_end();
    *phase=p; *source=s; *output=d; *pairs=1;
    return 1;
}
