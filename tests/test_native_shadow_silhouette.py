"""android/native/shadow_silhouette.c (body 0x4C0A10) against the lifted body: random meshes and lights, aarch64 under qemu.

The guest heap and the two getters of the light are stubs, the list helpers and the extrusion are the lifted bodies.
Compared: the shape with all its lists, eax, esp, the callee-saved registers and the x87 stack."""
from native_case import run

HARNESS = r"""
#define MESH 0x100000u
#define TRI 0x110000u
#define POS 0x140000u
#define NORMAL 0x160000u
#define EDGE 0x180000u
#define LIGHT 0x1C0000u
#define SHAPE 0x200000u
#define HEAP 0x20000000u
#define SP 0x90000u
#define MOST 700
void sub_00409287(void);
void sub_00409287__lifted(void);
static uint32_t brk, shape_mode;
static float where[3], heading[3];
static uint32_t guest_alloc(uint32_t bytes) { uint32_t p = brk; brk += (bytes + 31) & ~15u; if (brk > HEAP + 0x4000000u) { puts("guest heap full"); exit(3); } return p; }
void sub_0060EDE0(void) { g_esp = (g_esp + 4 - g_eax) & ~15u; }     /* __alloca_probe_16 */
void sub_0060EA60(void) { g_esp += 4; }                          /* stack cookie check */
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; } /* _CIsqrt */
void sub_0060E580(void) { memset(GPTR(MEM32(g_esp + 4)), (int)MEM32(g_esp + 8), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }
void sub_004032C9(void) { uint32_t to = MEM32(g_esp + 4); memcpy(GPTR(to), where, 12); g_eax = to; g_ecx = g_edx = 0x1111; g_esp += 8; }
void sub_004099E9(void) { uint32_t to = MEM32(g_esp + 4); memcpy(GPTR(to), heading, 12); g_eax = to; g_ecx = g_edx = 0x2222; g_esp += 8; }
void sub_0040936D(void) { g_eax = g_ecx = 0x3333; g_esp += 8; }
void sub_0040307B(void) { g_eax = 0x4444; g_esp += 4; }
void sub_00402626(void) { g_eax = guest_alloc(MEM32(g_esp + 4)); g_esp += 8; }
/* The reallocation of a list: moves it, and leaves something in the dead stack like the real one. */
static void resize(uint32_t unit) {
    uint32_t l = g_ecx, n = MEM32(g_esp + 4), p = guest_alloc(n * unit), old = MEM32(l + 4);
    memcpy(GPTR(p), GPTR(MEM32(l)), (old < n ? old : n) * unit);
    for (uint32_t k = 4; k < 64; k += 4) MEM32(g_esp - k) = p ^ k * 0x01010101u;
    MEM32(l) = p; MEM32(l + 4) = n; g_eax = p; g_ecx = g_edx = 0x5555;
    g_esp += 12;
}
void sub_0040B442(void) { resize(12); }
void sub_00402D47(void) { resize(4); }
void sub_00408558(void) { resize(16); }

static void fill(uint32_t at, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) MEM32(at + i) = 0xCDCDCDCDu ^ i; }
static uint32_t vertices, triangles, edges;
static void mesh(int real) {
    unsigned odd = real || below(3) ? 0 : 20;
    vertices = real ? 300 : 3 + below(below(4) ? 24 : 200);
    triangles = real ? 500 : below(8) ? below(below(4) ? 40 : MOST) : 0;
    edges = triangles * 3 / 2 + 1;
    MEM32(MESH + 0xE0) = vertices; MEM32(MESH + 0xE4) = triangles;
    MEM32(MESH + 0x274) = TRI; MEM32(MESH + 0x2B0) = POS; MEM32(MESH + 0x2B4) = NORMAL; MEM32(MESH + 0x2C0) = EDGE;
    MEM32(0x6DC99Cu) = below(3) ? 0 : 1u << below(32);
    for (uint32_t i = 0; i < vertices * 3; ++i) MEM32(POS + i * 4) = bits_of(coordinate(odd));
    for (uint32_t i = 0; i < triangles * 3; ++i) MEM32(NORMAL + i * 4) = bits_of(coordinate(odd));
    int two_sided = real || below(3), hidden = real ? 0 : below(3) == 0;
    for (uint32_t t = 0; t < triangles; ++t) {
        for (int k = 0; k < 3; ++k) {
            MEM16(TRI + t * 32 + k * 2) = (uint16_t)(real ? (t / 2 + (k * 17 + (t & 1) * k)) % vertices : below(vertices));
            MEM16(TRI + t * 32 + 6 + k * 2) = (uint16_t)(real ? (t * 3 + k) / 2 : below(edges));
        }
        MEM32(TRI + t * 32 + 12) = rnd(); MEM32(TRI + t * 32 + 16) = rnd(); MEM32(TRI + t * 32 + 28) = rnd();
        MEM32(TRI + t * 32 + 20) = (rnd() & ~0x40001u) | (two_sided ? below(8) != 0 : below(2)) | (hidden && below(4) == 0 ? 0x40000u : 0);
        MEM32(TRI + t * 32 + 24) = hidden ? rnd() & rnd() : 0;
    }
    for (uint32_t e = 0; e < edges; ++e) {
        fill(EDGE + e * 36, 36);
        MEM32(EDGE + e * 36 + 0x14) = below(12) && triangles ? real ? (e * 2 / 3) % triangles : below(triangles) : ~0u;
        MEM32(EDGE + e * 36 + 0x18) = below(12) && triangles ? real ? (e * 2 / 3 + 1) % triangles : below(triangles) : ~0u;
    }
    for (int k = 0; k < 3; ++k) { where[k] = coordinate(odd) * 2; heading[k] = coordinate(odd) * 0.01f; }
    MEM32(LIGHT + 0x54) = bits_of(below(4) ? 20.0f + (float)below(300) : coordinate(odd));
    MEM8(LIGHT + 0x8C) = (uint8_t)(real ? 0 : rnd());
    MEM32(0x877DFA8u) = below(4);
    for (int k = 0; k < 4; ++k) MEM32(0x87E1998u + k * 4) = bits_of(k ? coordinate(odd) : 1.0f);
    MEM32(0x1BC0E9Cu) = 0x7770000u + below(2) * rnd();
}
static void shape(void) {
    static const uint32_t lists[] = {0x30, 0x40, 0x50, 0x60, 0xB0};
    fill(SHAPE, 0x300);
    brk = HEAP;
    for (int i = 0; i < 5; ++i) {
        uint32_t unit = lists[i] == 0x30 ? 16 : lists[i] == 0xB0 ? 4 : 12;
        uint32_t room = shape_mode == 0 ? 0 : shape_mode == 1 ? 40 + 37 * i : 20000;
        MEM32(SHAPE + lists[i]) = room ? guest_alloc(room * unit) : 0;
        MEM32(SHAPE + lists[i] + 4) = room;
    }
}
static uint32_t want[0x4000000 / 4], want_shape[0x300 / 4];
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, records = 0;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    MEM32(g_fs_base) = 0x12345678u;
    memset(GPTR(HEAP), 0, 0x1000000);
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        mesh(cost || c % 16 == 0);
        shape_mode = cost ? 2 : below(3);
        g_esp = SP + below(4) * 4; g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_eax = rnd(); g_ecx = rnd(); g_edx = rnd();
        fill(g_esp - 0x4000, 0x4000);
        MEM32(g_esp) = 0xDEAD0000u; MEM32(g_esp + 4) = MESH; MEM32(g_esp + 8) = SHAPE; MEM32(g_esp + 12) = LIGHT;
        g_fp_top = 0;
        nc_save(&in);
        shape();
        if (cost) BEGIN(0);
        sub_00409287__lifted();
        if (cost) END(0);
        nc_save(&a);
        uint32_t used = brk - HEAP;
        memcpy(want, GPTR(HEAP), used);
        memcpy(want_shape, GPTR(SHAPE), sizeof want_shape);
        records += MEM32(SHAPE + 4);
        memset(GPTR(HEAP), 0, used);
        nc_load(&in);
        fill(g_esp - 0x4000, 0x4000);
        shape();
        if (cost) BEGIN(1);
        sub_00409287();
        if (cost) END(1);
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (brk - HEAP != used) why = "allocations";
        if (memcmp(want_shape, GPTR(SHAPE), sizeof want_shape)) why = "shape";
        for (uint32_t i = 0; i < used / 4 && !why; ++i) if (!same_float(want[i], MEM32(HEAP + i * 4))) {
            why = "lists";
            printf("at %x of %x: %08x, lifted %08x\n", i * 4, used, MEM32(HEAP + i * 4), want[i]);
        }
        memset(GPTR(HEAP), 0, used);
        if (why && ++bad < 6) printf("case %u: %s (%u vertices, %u triangles, direction %d, lists %u)\n", c, why, vertices, triangles, MEM8(LIGHT + 0x8C) & 4, shape_mode);
    }
    printf("%u cases, %u records, %u mismatches\n", cases, records, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("shadow_silhouette", HARNESS, ["sub_00409287"], ["shadow_silhouette.c"], ["mesh of 500 triangles"], cases=8000,
        plain=["sub_0040A583", "sub_00409A34", "sub_00401EFB", "sub_0040AC86", "sub_0040A547", "sub_0040159B", "sub_0040325B", "sub_00403B0C",
               "sub_00402D60", "sub_00402694", "sub_00409C64", "sub_00403846", "sub_00407BC6"])
