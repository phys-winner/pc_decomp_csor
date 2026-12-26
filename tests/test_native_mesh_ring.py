"""android/native/mesh_ring.c (0x4B5910, 0x4B61F0) against the lifted bodies, aarch64 under an emulator.
First: one mesh written by both, the mapped vertices and indices have to be equal (the lists in between are not kept by the native).
Second: a long play with many meshes on small rings that are full soon. Mapping and unmapping are stand-ins with the arithmetic of 0x44E090 and
0x44CF60; now and then somebody else takes the ring, all of it is made anew, or a mesh is changed the way a new one in its place would be. After
every call the ring has to hold the mesh at the place that the native names, byte for byte what the lifted body writes."""
from native_case import run

NAMES = ["sub_00401186", "sub_0040B794"]
HARNESS = r"""
#define WORLD 0x20000000u
#define MODEL(m) (WORLD + 0x10000u * (m))          /* 16 models of 0x8E5C bytes */
#define ARRAYS(m) (WORLD + 0x200000u + 0x40000u * (m))
#define RINGS 0x20800000u                          /* 2 rings of vertices, 2 of indices */
#define WORLD_END 0x20C00000u
#define SP 0x90000u
#define BONES 0xB8EAD8u
#define SOFT 0xB8EB50u
#define OBJECTS 0x207F0000u
""" + "".join(f"void {n}(void);\nvoid {n}__lifted(void);\n" for n in NAMES) + r"""
static int total_v[2], total_i[2], discards, reserved, cost;
void sub_0060EA60(void) { g_esp += 4; }              /* the check of the stack cookie */
static uint32_t which(void) { return g_ecx == SOFT; }
void sub_0040B852(void) {                          /* 0x44E090: room for (indices, vertices), maps */
    uint32_t ring = g_ecx, k = which(), ni = MEM32(g_esp + 4), nv = MEM32(g_esp + 8);
    ++reserved;
    MEM32(ring + 76) = ni; MEM32(ring + 80) = nv;
    if ((int)nv >= total_v[k]) { printf("mesh too large for the test\n"); exit(3); }
    if ((int)(nv + MEM32(ring + 68)) >= total_v[k] || MEM8(ring + 52)) MEM32(ring + 68) = 0, ++discards;
    if ((int)(ni + MEM32(ring + 72)) >= total_i[k] || MEM8(ring + 52)) MEM32(ring + 72) = 0, ++discards;
    ++MEM32(ring + 60); ++MEM32(ring + 56);
    if (!MEM32(ring + 68) || !MEM32(ring + 72)) for (uint32_t i = 0; i < 0x100000u; i += 64) MEM32(RINGS + 0x100000u * k + i) = 0x55555555u;   /* a map that discards: old data is lost */
    MEM8(ring + 52) = 0; MEM8(ring + 53) = 1;
    MEM32(MEM32(ring + 4) + 20) = RINGS + 0x100000u * k + (k ? 68 : 96) * MEM32(ring + 68);
    MEM32(MEM32(ring + 48) + 24) = RINGS + 0x200000u + 0x100000u * k + MEM32(MEM32(ring + 48) + 4) * MEM32(ring + 72);
    g_eax = 1; g_ecx = g_edx = 0x1234; g_esp += 12;
}
void sub_00402BD5(void) {                          /* 0x44CF60 */
    uint32_t ring = g_ecx;
    MEM8(ring + 53) = 0;
    MEM32(ring + 68) += MEM32(ring + 84); MEM32(ring + 72) += MEM32(ring + 88);
    MEM32(ring + 84) = MEM32(ring + 88) = 0; MEM8(ring + 64) = 0;
    g_eax = g_ecx = g_edx = 0x4321; g_esp += 8;
}
static void copy(void) { memcpy(GPTR(MEM32(g_esp + 4)), GPTR(MEM32(g_esp + 8)), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }
static recomp_func_t resolver(uint32_t va) { return va == MEM32(0x6B5284) ? copy : 0; }

static float number(void) { return below(40) ? (float)((int)below(2000001) - 1000000) * 0.00037f : (float)(int)rnd(); }
static void ring_new(uint32_t k) {
    uint32_t ring = k ? SOFT : BONES, vb = OBJECTS + 0x100 * k + 0x1000 * below(3), ib = vb + 0x80;
    for (uint32_t i = 0; i < 0x74; i += 4) MEM32(ring + i) = 0;
    MEM32(ring + 4) = vb; MEM32(ring + 48) = ib; MEM32(ring + 60) = rnd(); MEM32(ib + 4) = below(2) ? 4 : 2;
}
static void lists_new(void) {
    static const uint8_t sizes[11] = {4, 4, 12, 12, 12, 12, 12, 8, 8, 8, 8};
    uint32_t at = 0x20700000u;
    for (int l = 0; l < 11; ++l) { uint32_t list = 0x6D9740 + 16 * l; MEM32(list) = at; MEM32(list + 4) = 2100; MEM32(list + 8) = below(9); at += sizes[l] * 2100u; }
    MEM32(0xB8EDC4) = at; MEM32(0xB8EDC8) = 300; MEM32(0xB8EDCC) = 0; at += 96 * 300;
    MEM32(0xB8EDD4) = at; MEM32(0xB8EDD8) = 300; MEM32(0xB8EDDC) = 0;
}
#define W(m, i) MEM32(MODEL(m) + 4 * (i))
static void model_new(uint32_t m, int bones) {
    uint32_t a = ARRAYS(m), nv = 1 + below(cost ? 1 : 200), ni = 3 * (1 + below(400)), originals = 250;
    if (cost) nv = 200, ni = 600;
    for (uint32_t i = 0; i < 0x8E5C; i += 4) MEM32(MODEL(m) + i) = 0;
    W(m, 59) = (rnd() & ~0x2000u) | (bones ? 0x2000u : 0);
    W(m, 2023) = nv; W(m, 2019) = ni;
#define ARRAY(field, bytes) W(m, field) = a; a += ((bytes) + 15) & ~15u
    ARRAY(155, 8 * 300); ARRAY(156, 8 * 300); ARRAY(157, 32 * 100); ARRAY(168, 12 * originals); ARRAY(170, 12 * originals); ARRAY(171, 12 * originals);
    ARRAY(180, originals); ARRAY(181, originals); ARRAY(182, 4 * originals); ARRAY(2017, 2 * ni); ARRAY(2021, 2 * nv); ARRAY(2025, 2 * nv); ARRAY(2029, 2 * (ni / 3));
    ARRAY(2037, 12 * nv); ARRAY(2041, 12 * nv); ARRAY(2045, 12 * nv);
    if (a > ARRAYS(m + 1)) { printf("arrays too long\n"); exit(3); }
    for (uint32_t i = 0; i < 600; ++i) { MEM32(W(m, 155) + 4 * i) = bits_of(number()); MEM32(W(m, 156) + 4 * i) = bits_of(number()); }
    for (uint32_t i = 0; i < 800; ++i) MEM32(W(m, 157) + 4 * i) = below(4) ? 0 : 1u << below(32);
    for (uint32_t i = 0; i < 3 * originals; ++i) { MEM32(W(m, 168) + 4 * i) = bits_of(number()); MEM32(W(m, 170) + 4 * i) = bits_of(number()); MEM32(W(m, 171) + 4 * i) = bits_of(number()); }
    for (uint32_t i = 0; i < originals; ++i) { MEM8(W(m, 180) + i) = below(120); MEM8(W(m, 181) + i) = below(120); MEM32(W(m, 182) + 4 * i) = bits_of(below(3) ? (float)below(1001) * 0.001f : number()); }
    for (uint32_t i = 0; i < ni; ++i) MEM16(W(m, 2017) + 2 * i) = below(nv);
    for (uint32_t i = 0; i < nv; ++i) { MEM16(W(m, 2021) + 2 * i) = below(originals); MEM16(W(m, 2025) + 2 * i) = below(300); }
    for (uint32_t i = 0; i < ni / 3; ++i) MEM16(W(m, 2029) + 2 * i) = below(100);
    for (uint32_t i = 0; i < 3 * nv; ++i) { MEM32(W(m, 2037) + 4 * i) = bits_of(number()); MEM32(W(m, 2041) + 4 * i) = bits_of(number()); MEM32(W(m, 2045) + 4 * i) = bits_of(number()); }
    for (uint32_t i = 0; i < 120; ++i) { W(m, 2249 + i) = below(20) ? below(60) : rnd(); for (int j = 0; j < 12; ++j) W(m, 4806 + 12 * i + j) = bits_of(number()); }
}
static void marks(void) { MEM32(0x6DC99C) = below(2) || cost ? 0 : 1u << below(32); MEM32(0x6DC998) = below(2) || cost ? 0 : 1u << below(32); }
static int equal(const uint8_t *a, const uint8_t *b, uint32_t bytes) {
    for (uint32_t i = 0; i < bytes; i += 4) { uint32_t x, y; memcpy(&x, a + i, 4); memcpy(&y, b + i, 4); if (x != y && !same_float(x, y)) return 0; }
    return 1;
}
static void enter(uint32_t m) {
    g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
    MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = MODEL(m);
}
static uint8_t want_v[96 * 256], want_i[4 * 1600];
/* what the lifted body writes for this mesh into an empty place, for the first index 0 */
static void reference(uint32_t m, uint32_t *bytes_v, uint32_t *bytes_i) {
    nc_regs now;
    uint32_t k = !(W(m, 59) & 0x2000), ring = k ? SOFT : BONES, vb = MEM32(ring + 4), ib = MEM32(ring + 48), keep[4] = {MEM32(vb + 20), MEM32(ib + 24), MEM32(ring + 84), MEM32(ring + 88)};
    nc_save(&now);
    MEM32(vb + 20) = 0x20780000u; MEM32(ib + 24) = 0x207A0000u; MEM32(ring + 84) = MEM32(ring + 88) = 0;
    lists_new();
    enter(m);
    sub_0040B794__lifted();
    *bytes_v = (k ? 68 : 96) * W(m, 2023); *bytes_i = MEM32(ib + 4) * W(m, 2019);
    memcpy(want_v, GPTR(0x20780000u), *bytes_v); memcpy(want_i, GPTR(0x207A0000u), *bytes_i);
    MEM32(vb + 20) = keep[0]; MEM32(ib + 24) = keep[1]; MEM32(ring + 84) = keep[2]; MEM32(ring + 88) = keep[3];
    nc_load(&now);
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, kept = 0, wrote = 0, plays = 0;
    static uint8_t out[2][96 * 256 + 4 * 1600 + 64];
    cost = atoi(argv[3]) == 99;
    nc_map(); nc_image(argv[1]); nc_resolver = resolver;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(0x1BEDD80) = 1;
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        int bones = c & 1;
        uint32_t ring = bones ? BONES : SOFT, first = below(4) ? 0 : below(70000), state[2][29];
        const char *why = 0;
        model_new(0, bones); ring_new(!bones); marks();
        for (int native = 0; native < 2; ++native) {
            lists_new();
            if (native && !below(5)) { MEM32(0x6D9754) = below(2) ? 0 : below(200); if (!MEM32(0x6D9754) || MEM32(0x6DC99C) | MEM32(0x6DC998)) lists_new(); }
            MEM32(MEM32(ring + 4) + 20) = RINGS; MEM32(MEM32(ring + 48) + 24) = RINGS + 0x8000; MEM32(ring + 84) = first; MEM32(ring + 88) = 7;
            for (uint32_t i = 0; i < sizeof out[0]; i += 4) MEM32(RINGS + i) = 0x11111111u;
            for (uint32_t i = 0; i < 4 * 1600; i += 4) MEM32(RINGS + 0x8000 + i) = 0x11111111u;
            if (!native) { enter(0); nc_save(&in); } else { nc_load(&in); MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = MODEL(0); }
            if (native) { if (bones) { BEGIN(3); sub_0040B794(); END(3); } else { BEGIN(1); sub_0040B794(); END(1); } nc_save(&b); }
            else { if (bones) { BEGIN(2); sub_0040B794__lifted(); END(2); } else { BEGIN(0); sub_0040B794__lifted(); END(0); } nc_save(&a); }
            memcpy(out[native], GPTR(RINGS), 96 * 256); memcpy(out[native] + 96 * 256, GPTR(RINGS + 0x8000), 4 * 1600);
            memcpy(state[native], GPTR(ring), sizeof state[0]);
        }
        why = nc_differs(&a, &b);
        if (!why && !equal(out[0], out[1], 96 * 256)) why = "vertices";
        if (!why && memcmp(out[0] + 96 * 256, out[1] + 96 * 256, 4 * 1600)) why = "indices";
        if (!why && memcmp(state[0], state[1], sizeof state[0])) why = "ring";
        for (int l = 0; l < 11 && !why; ++l) if (MEM32(0x6D9748 + 16 * l)) why = "a list is not empty";
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    /* the play */
    for (uint32_t play = 0; play < (cost ? 1 : cases / 40 + 1) && bad < 9; ++play) {
        for (int k = 0; k < 2; ++k) { ring_new(k); total_v[k] = 300 + below(2000); total_i[k] = 1700 + below(9000); }
        for (uint32_t m = 0; m < 16; ++m) model_new(m, below(3) != 0);
        marks(); lists_new();
        ++plays;
        uint32_t seen = 1 + below(16);
        for (int step = 0; step < 300; ++step) {
            uint32_t m = below(seen), bytes_v, bytes_i;
            if (!below(60)) { uint32_t ring = below(2) ? BONES : SOFT; ++MEM32(ring + 60); if (below(2)) MEM8(ring + 52) = 1; }       /* 0x44CFA0 */
            if (!below(90)) ring_new(below(2));
            if (!below(40)) { uint32_t n = below(16); uint32_t was[3] = {W(n, 2049), W(n, 2050), W(n, 2051)}; model_new(n, below(3) != 0); if (below(2)) { W(n, 2049) = was[0]; W(n, 2050) = was[1]; W(n, 2051) = was[2]; } if (W(n, 2049) == MEM32((W(n, 59) & 0x2000 ? BONES : SOFT) + 60)) W(n, 2049) = 0; if (below(2)) W(n, 2023) = 1 + below(W(n, 2023)), W(n, 2049) = 0; }
            if (!below(80)) seen = 1 + below(16);
            if (!below(10)) MEM32(0x1BEDD80) = 0;
            uint32_t k = !(W(m, 59) & 0x2000), ring = k ? SOFT : BONES;
            int none = !MEM32(0x1BEDD80);
            nc_regs in, b;
            enter(m); nc_save(&in);
            uint32_t before = reserved;
            sub_00401186();
            nc_save(&b);
            if (reserved == before) ++kept; else ++wrote;
            MEM32(0x1BEDD80) = 1;
            if (b.eax != (none ? 0 : ring)) { ++bad; printf("play %u step %d: result %x\n", play, step, b.eax); break; }
            if (none) continue;
            if (g_esp != SP + 4 || g_ebx != in.ebx || g_esi != in.esi || g_edi != in.edi || g_ebp != in.ebp) { ++bad; printf("play %u step %d: registers\n", play, step); break; }
            reference(m, &bytes_v, &bytes_i);
            if (!equal(want_v, GPTR(RINGS + 0x100000u * k + (k ? 68 : 96) * MEM32(0xB8E6CC)), bytes_v)
                || memcmp(want_i, GPTR(RINGS + 0x200000u + 0x100000u * k + MEM32(MEM32(ring + 48) + 4) * MEM32(0xB8E6D0)), bytes_i)) {
                ++bad; printf("play %u step %d: the ring does not hold model %u (%s)\n", play, step, m, k ? "soft" : "bones"); break; }
        }
    }
    printf("%u cases, %u plays: %u calls left the ring as it was, %u wrote, %d times it started over, %u mismatches\n", cases, plays, kept, wrote, discards, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("mesh_ring", HARNESS, NAMES, ["mesh_ring.c"], ["a soft mesh, 200 vertices", "a mesh with bones, 200 vertices"], cases=2000, cost_cases=40,
        plain=["sub_004044C6", "sub_00408FE9", "sub_00405560", "sub_0040B145", "sub_00405781", "sub_004091EC", "sub_004047D7", "sub_0060EDE0"])
