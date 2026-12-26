"""android/native/face_trace.c (0x5E09A0, 0x407225, 0x409791, 0x4015F5) against the lifted bodies, aarch64 under qemu.

The texel lookup 0x4051E6 is played by the harness, which logs its arguments. Compared: that log, the query, the leaf, the segment
object of the four face tests, eax, esp, the callee-saved registers, the x87 stack. A normal with a NaN makes the original use unset
stack; such faces are left out for quads."""
from native_case import run

NAMES = ["sub_005E09A0", "sub_00407225", "sub_00409791", "sub_004015F5"]
HARNESS = r"""
#define QUERY 0x100000u
#define LEAF 0x100200u
#define OBJECT 0x100400u
#define NORMAL 0x100500u
#define LIST 0x101000u
#define MESH 0x102000u
#define VERTICES 0x103000u
#define FACES 0x110000u
#define MATERIALS 0x120000u
#define SURFACES 0x130000u
#define SP 0x90000u
#define F(n) void sub_##n(void); void sub_##n##__lifted(void);
F(005E09A0) F(00407225) F(00409791) F(004015F5)
static uint32_t texel[4000][6], called, salt;
void sub_00407653(void) { g_esp += 20; }                                 /* the vector constructor of empty points */
void sub_004051E6(void) {                                                /* the kind of a texel */
    if (called >= 4000) abort();
    texel[called][0] = g_esp;
    for (int i = 0; i < 5; ++i) texel[called][i + 1] = MEM32(g_esp + 4 + 4 * i);
    ++called;
    g_eax = (int32_t)((MEM32(g_esp + 8) ^ salt) * 2654435761u >> 28) - 5; g_ecx = salt; g_edx = salt * 3;
    g_esp += 4;
}
static recomp_func_t resolve(uint32_t va) { return NULL; }
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static float get(uint32_t at) { return float_of(MEM32(at)); }
static void vectors(uint32_t at, int n, unsigned odd) { for (int i = 0; i < n; ++i) put(at + 4 * i, coordinate(odd)); }
static void normal_of(uint32_t to, const uint16_t *v, unsigned odd) {
    float a[3], b[3], n[3], l = 0;
    for (int i = 0; i < 3; ++i) { a[i] = get(VERTICES + 12 * v[1] + 4 * i) - get(VERTICES + 12 * v[0] + 4 * i); b[i] = get(VERTICES + 12 * v[2] + 4 * i) - get(VERTICES + 12 * v[0] + 4 * i); }
    for (int i = 0; i < 3; ++i) { n[i] = a[(i + 1) % 3] * b[(i + 2) % 3] - a[(i + 2) % 3] * b[(i + 1) % 3]; l += n[i] * n[i]; }
    l = sqrtf(l) * (below(2) ? 1 : -1);
    for (int i = 0; i < 3; ++i) { float f = n[i] / l; if (f != f || below(12) == 0) f = (float)(int)below(3) - 1.0f; if (odd && below(odd) == 0) do f = coordinate(1); while (f != f); put(to + 4 * i, f); }
}
static void world(unsigned odd, int cost) {
    uint32_t faces = 40, count = cost ? 24 : below(30), points = 60, flat = below(3);
    for (int i = 0; i < 0x500; i += 4) MEM32(QUERY + i) = rnd();
    vectors(QUERY + 0x38, 6, odd); vectors(QUERY + 0x60, 3, odd);
    if (below(3)) for (int i = 0; i < 3; ++i) put(QUERY + 0x60 + 4 * i, 0);
    if (below(10) == 0) memcpy(GPTR(QUERY + 0x44), GPTR(QUERY + 0x38), 12);
    MEM32(QUERY + 0x50) = below(3) ? 0 : 1u << below(32);
    MEM32(QUERY + 0x58) = cost || below(3) ? 0 : below(3) ? below(12) : 24;
    MEM8(QUERY + 0x5C) = below(2);
    MEM32(LEAF + 0x3C) = LIST; MEM32(LEAF + 0x44) = below(20) ? count : -below(3);
    MEM32(LEAF + 0x80) = cost || below(20) ? MESH : 0; MEM32(LEAF + 0x84) = rnd() | (cost || below(10) ? 2 : 0);
    MEM32(MESH + 0x188) = VERTICES; MEM32(MESH + 0x190) = FACES; MEM32(MESH + 0x114) = rnd(); MEM32(MESH + 0x238) = SURFACES;
    MEM32(0x877E148u) = MATERIALS;
    vectors(VERTICES, 3 * points, odd);
    if (flat) for (uint32_t i = 0; i < points; ++i) put(VERTICES + 12 * i + 4 * (flat - 1), (float)(int)below(3) - 1.0f);
    if (below(6) == 0) memcpy(GPTR(VERTICES + 12 * below(points)), GPTR(QUERY + 0x38), 12);
    for (uint32_t i = 0; i < 12; ++i) { MEM32(MATERIALS + 716 * i + 0x2A0) = below(4) ? below(12) : 24; MEM8(MATERIALS + 716 * i + 0x29C) = rnd(); }
    for (uint32_t i = 0; i < 64; ++i) MEM32(SURFACES + 616 * i + 112) = rnd();
    for (uint32_t i = 0; i < faces; ++i) {
        uint16_t *v = (uint16_t *)GPTR(FACES + 52 * i);
        for (int k = 0; k < 13; ++k) MEM32(FACES + 52 * i + 4 * k) = rnd();
        for (int k = 0; k < 4; ++k) v[k] = below(points);
        if (below(2)) v[3] = v[2]; else if (below(5) == 0) v[below(4)] = v[below(4)];
        MEM32(FACES + 52 * i + 0x24) = below(3) ? (rnd() & 0x3F000000u) : 1u << below(32);
        MEM32(FACES + 52 * i + 0x28) = below(12);
        normal_of(FACES + 52 * i + 0x18, v, odd);
    }
    for (int i = 0; i < 40; ++i) MEM16(LIST + 2 * i) = below(faces);
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, hits = 0, met = 0, texels = 0;
    static uint32_t before[320], want[320];
    static __typeof__(texel) want_texel;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        world(cost || c % 4 ? 0 : 300, cost);
        for (int k = 0; k < 13; ++k) {
            nc_regs in, a, b;
            const char *why;
            int which = k == 0 ? 0 : 1 + (k & 3), corners = which == 0 ? 0 : which & 1 ? 3 : 4;
            uint32_t stack[8] = {0xDEAD0000u, LEAF}, face = FACES + 52 * below(40), want_called;
            const uint16_t *v = (const uint16_t *)GPTR(face);
            if (which) {
                vectors(OBJECT, 12, 0);
                for (int i = 0; i < corners; ++i) stack[1 + i] = VERTICES + 12 * v[i];
                stack[1 + corners] = face + 0x18;
            }
            salt = rnd();
            g_eax = rnd(); g_ecx = which ? OBJECT : QUERY; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
            memcpy(GPTR(SP), stack, sizeof stack);
            nc_save(&in);
            memcpy(before, GPTR(QUERY), 1280);
            called = 0;
#define RUN(n, f) case n: if (cost) BEGIN(2 * n); f##__lifted(); if (cost) END(2 * n); break
#define ALL switch (which) { RUN(0, sub_005E09A0); RUN(1, sub_00407225); RUN(3, sub_00409791); RUN(4, sub_004015F5); }
            ALL
#undef RUN
            nc_save(&a);
            want_called = called; memcpy(want_texel, texel, called * sizeof *texel);
            memcpy(want, GPTR(QUERY), 1280);
            memcpy(GPTR(QUERY), before, 1280);
            nc_load(&in);
            memcpy(GPTR(SP), stack, sizeof stack);
            called = 0;
#define RUN(n, f) case n: if (cost) BEGIN(2 * n + 1); f(); if (cost) END(2 * n + 1); break
            ALL
#undef RUN
            nc_save(&b);
            if (which == 0) { a.eax = b.eax = 0; texels += called; hits += MEM32(QUERY) == 8 && before[0] != 8; } else met += b.eax & 1;
            why = nc_differs(&a, &b);
            if (called != want_called) why = "number of texels";
            for (uint32_t i = 0; i < called && !why; ++i) for (int j = 0; j < 6; ++j) if (!same_float(texel[i][j], want_texel[i][j])) why = "texels";
            for (int i = 0; i < 320 && !why; ++i) if (!same_float(want[i], MEM32(QUERY + 4 * i))) { why = "memory"; printf("at %x: %x %x\n", i * 4, want[i], MEM32(QUERY + 4 * i)); }
            if (why && ++bad < 9) printf("case %u, function %d: %s (eax %x %x)\n", c, which, why, a.eax, b.eax);
        }
    }
    printf("%u leaves, %u with a hit, %u texels, %u of %u faces met, %u mismatches\n", cases, hits, texels, met, cases * 12, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("face_trace", HARNESS, NAMES, ["face_trace.c"], ["leaf of 24", "triangle", "-", "triangle, front", "quad, front"], cases=20000, cost_cases=300,
        plain=["sub_00403224", "sub_00409FC5", "sub_0040A448"])
