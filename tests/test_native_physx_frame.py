"""PhysX normal-to-rotation, body frame getter (android/native/physx_frame.c), memset and memcpy (physx_crt.c) against the lifted
sub_181B0760, sub_181A9A20, sub_18288B00 and sub_182886D0. usage: [cases] [seeds] [raw]"""
import module_case

HARNESS = r"""
#define OBJ 0x9000000u
#define SPAN 0x10000u
#define STACK (OBJ + 0xF000)
#define F(p) (*(float *)ADDR(p))
#define PAIR(n) void sub_##n(void); void sub_##n##__lifted(void);
PAIR(181B0760) PAIR(181A9A20) PAIR(18288B00) PAIR(182886D0)
static recomp_func_t const bodies[4][2] = { { sub_181B0760__lifted, sub_181B0760 }, { sub_181A9A20__lifted, sub_181A9A20 }, { sub_18288B00__lifted, sub_18288B00 }, { sub_182886D0__lifted, sub_182886D0 } };
void sub_18288AEB(void) { g_esp += 4; }        /* the stack cookie check */
void sub_18290CA0(void) { g_eax = OBJ + 0x8000; g_esp += 4; }  /* _errno */
static void matherr(void) { g_eax = 0; g_esp += 4; }
static recomp_func_t played(uint32_t va) { return va == 0x18299A03u ? matherr : 0; }
static float unit(void) { return (float)((int)below(20001) - 10000) / 10000; }
static float value(unsigned odd) { return odd ? coordinate(odd) : unit(); }
static void normal(uint32_t p, unsigned odd)
{
    float x = value(odd), y = value(odd), z = value(odd), l = sqrtf(x * x + y * y + z * z);
    if (odd == 0 || below(2)) { if (l > 0) { x /= l; y /= l; z /= l; } }
    if (below(4) == 0) { static const float edge[] = { 0.9999f, -0.9999f, 1, -1, 0, -0.0f, 0.99989998f, -0.99989998f }; x = edge[below(8)]; if (below(3)) { const float r = sqrtf(fabsf(1 - x * x)), a = unit(); y = r * a; z = r * sqrtf(1 - a * a); } }
    F(p) = x; F(p + 4) = y; F(p + 8) = z;
}
static uint8_t before[SPAN], after[SPAN], vectors[2][sizeof g_xmm];
int main(int argc, char **argv)
{
    unsigned cases = atoi(argv[2]), seed = atoi(argv[3]), kinds[4] = { 0 }, sse = 0, payloads = 0, turned = 0; const int cost = seed == 99;
    nc_map(); nc_image(argv[1]); nc_resolver = played; nc_seed ^= seed * 0x1234567ull * 2654435761ull;
    for (unsigned n = 0; n < cases; ++n) {
        const uint32_t S = STACK, what = n & 3; const unsigned odd = cost || below(4) ? 0 : 3 + below(30);
        for (uint32_t p = OBJ; p < OBJ + 0x2000; p += 4) F(p) = what < 2 ? value(odd) : float_of(rnd());
        MEM32(S) = 0xDEAD0000u;
        MEM32(0x18305F68) = !cost && below(3) == 0; g_mxcsr = !cost && below(8) == 0 ? 0x1FA0 + 0x40 * below(4) : 0x1F80; g_fpu_cw = cost || below(3) ? 0x27F : below(2) ? 0x37F : 0x7F; MEM32(0x18304130) = !cost && below(4) == 0; MEM32(0x18304F40) = cost || below(4);
        const uint16_t cw = g_fpu_cw, sw = cost ? 0x20 : rnd() & 0x3F;
        sse += MEM32(0x18305F68) != 0;
        if (what == 0) { normal(OBJ + 0x100, odd); MEM32(S + 4) = below(20) ? OBJ + 0x200 : OBJ + 0x100 - 4 * below(3); MEM32(S + 8) = OBJ + 0x100; }
        else if (what == 1) {
            const uint32_t index = below(24);
            MEM32(OBJ + 4) = OBJ + 0x20; MEM32(OBJ + 12) = index; MEM32(OBJ + 0x40) = OBJ + 0x1000; MEM32(OBJ + 0x28) = OBJ + 0x80; MEM32(OBJ + 0x8C) = cost || below(4) ? OBJ + 0x300 : 0;
            normal(OBJ + 0x1000 + (index >> 3 << 7), odd);
            float q = 0; for (int k = 0; k < 4; ++k) q += F(OBJ + 0x370 + 4 * k) * F(OBJ + 0x370 + 4 * k);
            if (!odd && q > 0) for (int k = 0; k < 4; ++k) F(OBJ + 0x370 + 4 * k) /= sqrtf(q);
            MEM32(S + 4) = OBJ + 0x200;
        } else {
            const uint32_t size = cost ? what == 2 ? 512 : 36 : below(3) ? below(40) : below(2) ? below(600) : 128 * below(20), to = OBJ + 0x1000 + (cost ? 0 : below(3) ? 4 * below(300) : below(1500));
            MEM32(S + 4) = to; MEM32(S + 12) = size;
            MEM32(S + 8) = what == 2 ? cost || below(3) ? 0xAB00 * below(2) : rnd() : below(3) ? OBJ + 0x3000 + (below(2) ? (to & 15) : below(64)) : to + below(2 * size + 1) - size;
        }
        nc_regs r = { .eax = rnd(), .ecx = OBJ, .edx = rnd(), .ebx = rnd(), .esp = S, .esi = rnd(), .edi = rnd(), .ebp = rnd(), .fp_sp = 128 }, got[2];
        memcpy(before, (void *)ADDR(OBJ), SPAN); uint16_t left[2];
        for (int set = 0; set < 2; ++set) {
            if (set) memcpy((void *)ADDR(OBJ), before, SPAN);
            g_fpu_cw = cw; g_fpu_sw = sw; memset(g_xmm, 0x5A, sizeof g_xmm);
            nc_load(&r); recomp_func_t f = bodies[what][set];
#define CASE(k) case k: if (set) { BEGIN(2 * k + 1); f(); END(2 * k + 1); } else { BEGIN(2 * k); f(); END(2 * k); } break;
            switch (what) { CASE(0) CASE(1) CASE(2) CASE(3) }
            nc_save(&got[set]); left[set] = g_fpu_cw; memcpy(vectors[set], g_xmm, sizeof g_xmm); memset((void *)ADDR(S - 0x1000), 0, 0x1040);
            if (!set) memcpy(after, (void *)ADDR(OBJ), SPAN);
        }
        const char *bad = nc_differs(&got[0], &got[1]); char why[100];
        if (!bad && left[0] != left[1]) bad = "control word";
        for (unsigned k = 0; k < sizeof g_xmm && !bad && what < 2; k += 8) {       /* only the SSE2 arc sine leaves its values in xmm (integer parts of a NaN too) */
            double u, v; memcpy(&u, vectors[0] + k, 8); memcpy(&v, vectors[1] + k, 8);
            const float turn = F(got[0].eax + (what ? 24 : 12));
            if (memcmp(&u, &v, 8) && turn == turn) { sprintf(why, "xmm%u: %a %a", k / 16, u, v); bad = why; }
        }
        for (uint32_t k = 0; k < SPAN && !bad; k += 4) {
            const uint32_t was = *(uint32_t *)(after + k), is = MEM32(OBJ + k);
            if (was != is && !(what < 2 && same_float(was, is))) { sprintf(why, "+%x: %08x %08x", k, was, is); bad = why; }
            payloads += was != is;
        }
        if (bad) { printf("case %u, body %u, odd %u: %s\n", n, what, odd, bad); return 1; }
        ++kinds[what]; turned += what == 0 && F(OBJ + 0x100) < 0.9999f && F(OBJ + 0x100) > -0.9999f;
    }
    printf("%u rotations (%u with an angle), %u frames, %u memset, %u memcpy equal; %u with the SSE2 arc sine allowed, %u NaN payloads differ\n", kinds[0], turned, kinds[1], kinds[2], kinds[3], sse, payloads);
    return 0;
}
"""

if __name__ == "__main__":
    module_case.run("physx_frame", "physxcore", HARNESS, ["181B0760, rotation to a normal", "181A9A20, point and normal in a body frame", "18288B00, memset of 512 bytes", "182886D0, memcpy of 36 bytes"],
                    cases=80000, seeds=6, cost_cases=2000, lifted=["sub_181B0760", "sub_181A9A20", "sub_18288B00", "sub_182886D0"],
                    plain=["sub_18289970", "sub_182899C8", "sub_1828F5B8", "sub_1828F545", "sub_1828F4E7", "sub_18299A1A", "sub_18290051", "sub_182904A1", "sub_18290476", "sub_18290235", "sub_1828F55C", "sub_182915DE", "sub_1828E1EF"],
                    sources=[module_case.ROOT / "android/native/physx_frame.c", module_case.ROOT / "android/native/physx_crt.c"])
