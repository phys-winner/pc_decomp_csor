"""android/native/shadow_volume.c (body 0x4BE850) against the lifted body: random models, lists and lights, aarch64 under qemu or Unicorn.

The guest heap and one function without influence on the volume are stubs; the list helpers, the set-up of the bit sets and the push away
from the light are the lifted bodies.
Compared: the shape with all its lists (also the fourth word of a record, which the original copies from its dead stack), the bit sets and
their lists, the reversed flag, every other word of the globals around them, eax, esp, the callee-saved registers and the x87 stack.
A fast run without WSL: CRYO_TEST_UNICORN=1 python tests/test_native_shadow_volume.py 400 2"""
from native_case import run

HARNESS = r"""
#define MODEL 0x100000u
#define SHAPE 0x101000u
#define LIGHT 0x102000u
#define LIST 0x103000u
#define NUMBERS 0x104000u
#define FACES 0x200000u
#define POS 0x400000u
#define EDGES 0x500000u
#define HEAP 0x20000000u
#define SP 0xC0000u
#define STATICS 0xB8F4B0u
void sub_00409561(void);
void sub_00409561__lifted(void);
static uint32_t brk, room_mode, dirt;
static uint32_t guest_alloc(uint32_t bytes) { uint32_t p = brk; brk += (bytes + 31) & ~15u; if (brk > HEAP + 0x4000000u) { puts("guest heap full"); exit(3); } return p; }
void sub_0060EDE0(void) { g_esp = (g_esp + 4 - g_eax) & ~15u; }     /* __alloca_probe_16 */
void sub_0060EA60(void) { g_esp += 4; }                          /* stack cookie check */
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; } /* _CIsqrt */
void sub_0060E580(void) { memset(GPTR(MEM32(g_esp + 4)), (int)MEM32(g_esp + 8), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4; }
void sub_0040936D(void) { MEM32(g_ecx + 0x230) = 0; g_eax = g_ecx = 0x3333; g_esp += 8; }
void sub_00402626(void) { g_eax = guest_alloc(MEM32(g_esp + 4)); g_esp += 8; }
/* The reallocation of a list: moves it, and leaves something in the dead stack like the real one. */
static void resize(uint32_t unit) {
    uint32_t l = g_ecx, n = MEM32(g_esp + 4), p = guest_alloc(n * unit), old = MEM32(l + 4);
    if ((int32_t)old > 0) memcpy(GPTR(p), GPTR(MEM32(l)), (old < n ? old : n) * unit);
    for (uint32_t k = 4; k < 64; k += 4) MEM32(g_esp - k) = p ^ k * 0x01010101u;
    MEM32(l) = p; MEM32(l + 4) = n; MEM32(l + 8) = n; g_eax = p; g_ecx = g_edx = 0x5555;
    g_esp += 12;
}
void sub_0040B442(void) { resize(12); }
void sub_00402D47(void) { resize(4); }
void sub_00408558(void) { resize(16); }

static void fill(uint32_t at, uint32_t n) { for (uint32_t i = 0; i < n; i += 4) MEM32(at + i) = dirt ^ i; }
static uint32_t vertices, faces, listed;
/* kind 0: anything; 1: a sheet of quads whose edges are right, all or a part of it listed; 2: more vertices than 16 bits can number in a shape */
static void model(int kind) {
    unsigned odd = kind || below(3) ? 0 : 20;
    uint32_t w = 1 + below(12), h = 1 + below(12), edges;
    if (kind == 3) { w = 25; h = 20; }
    if (kind == 1 || kind == 3) { vertices = (w + 1) * (h + 1); faces = w * h; edges = 2 * faces + w + h; }
    else if (kind == 2) { vertices = 40000; faces = 13000; edges = 1000; }
    else { vertices = 1 + below(below(4) ? 24 : 200); faces = 1 + below(below(4) ? 40 : 300); edges = 1 + below(faces * 4); }
    MEM32(MODEL + 0x44) = vertices; MEM32(MODEL + 0x48) = faces;
    MEM32(MODEL + 0x188) = POS; MEM32(MODEL + 0x190) = FACES; MEM32(MODEL + 0x1B8) = EDGES;
    for (int k = 0; k < 3; ++k) MEM32(MODEL + 0xEC + k * 4) = bits_of(below(3) ? coordinate(odd) * 4 : 0.0f);
    for (uint32_t i = 0; i < vertices * 3; ++i) MEM32(POS + i * 4) = bits_of(coordinate(odd));
    int triangles = below(3) == 0, flat = below(3) == 0;
    for (uint32_t f = 0; f < faces; ++f) {
        uint32_t at = FACES + f * 52, v[4], e[4];
        if (kind == 1 || kind == 3) {
            uint32_t x = f % w, y = f / w, a = y * (w + 1) + x;
            v[0] = a; v[1] = a + 1; v[2] = a + w + 2; v[3] = a + w + 1;
            e[0] = f; e[1] = faces + w + f + y + 1; e[2] = f + w; e[3] = faces + w + f + y;
            if (kind == 1 && (triangles || below(6) == 0)) v[3] = v[below(3)];
        } else if (kind == 2) { for (int k = 0; k < 4; ++k) { v[k] = (f * 3 + (k == 3 ? 2 : k)) % vertices; e[k] = below(edges); } }
        else for (int k = 0; k < 4; ++k) { v[k] = below(vertices); e[k] = below(edges); }
        if (!kind && triangles && below(4)) v[3] = v[2];
        for (int k = 0; k < 4; ++k) { MEM16(at + k * 2) = (uint16_t)v[k]; MEM32(at + 8 + k * 4) = e[k]; }
        for (uint32_t k = 24; k < 52; k += 4) MEM32(at + k) = rnd();
        if (flat) MEM32(at + 0x24) &= 0x7FFFFFFFu;
    }
    for (uint32_t e = 0; e < edges; ++e) {
        uint32_t at = EDGES + e * 32;
        for (uint32_t k = 0; k < 32; k += 4) MEM32(at + k) = rnd();
        for (int k = 0; k < 2; ++k) MEM32(at + 0x14 + k * 4) = below(8) ? below(faces) : ~0u - below(2) * 5;
    }
    if (kind == 1 || kind == 3) {
        for (uint32_t e = 0; e < edges; ++e) MEM32(EDGES + e * 32 + 0x14) = MEM32(EDGES + e * 32 + 0x18) = ~0u;
        for (uint32_t f = 0; f < faces; ++f) for (int k = 0; k < 4; ++k) {
            uint32_t at = EDGES + MEM32(FACES + f * 52 + 8 + k * 4) * 32 + 0x14;
            MEM32(at + (MEM32(at) == ~0u ? 0 : 4)) = f;
        }
    }
    listed = kind == 2 ? faces : below(12) == 0 ? 0 : 1 + below(faces);
    if (kind == 3) listed = faces;
    if (listed && below(12) == 0) listed += below(8);
    int ordered = kind || below(2), whole = kind >= 2 || below(2);
    for (uint32_t i = 0; i < listed; ++i) MEM16(NUMBERS + i * 2) = (uint16_t)(ordered && i < faces ? (whole ? i : i * (faces / listed ? faces / listed : 1)) % faces : below(faces));
    MEM32(LIST) = NUMBERS; MEM32(LIST + 4) = listed + below(100); MEM32(LIST + 8) = !listed && below(2) ? 0x80000001u : listed;
    for (uint32_t k = 0; k < 0x100; k += 4) MEM32(LIGHT + k) = bits_of(coordinate(odd));
    MEM32(LIGHT + 0x54) = bits_of(below(4) || kind ? 20.0f + (float)below(300) : coordinate(odd));
    MEM8(LIGHT + 0x8C) = (uint8_t)(kind == 3 ? 0 : rnd());
    MEM32(0x877DFA8u) = below(4);
    for (int k = 0; k < 4; ++k) MEM32(0x87E1998u + k * 4) = bits_of(k ? coordinate(odd) : 1.0f);
    MEM32(0x1BC0E9Cu) = 0x7770000u + below(2) * rnd();
}
static uint32_t with_sets;
static void lists(uint32_t reversed) {
    static const uint32_t at[] = {0x30, 0x40, 0x50, 0x60, 0xB0, 0x228};
    fill(SHAPE, 0x300);
    brk = HEAP;
    for (int i = 0; i < 6; ++i) {
        uint32_t unit = at[i] == 0x30 ? 16 : at[i] == 0xB0 || at[i] == 0x228 ? 4 : 12;
        uint32_t room = room_mode == 0 ? 0 : room_mode == 1 ? 40 + 37 * i : room_mode == 2 ? (at[i] == 0xB0 ? 20000 : 6500) : room_mode == 4 ? (at[i] == 0xB0 ? 350000 : 119900) : 30 + (dirt >> (4 * i) & 1023);
        MEM32(SHAPE + at[i]) = room ? guest_alloc(room * unit) : 0;
        MEM32(SHAPE + at[i] + 4) = room;
        MEM32(SHAPE + at[i] + 8) = dirt;
    }
    fill(STATICS, 0x80);
    for (uint32_t l = 0xB8F4CCu; l < 0xB8F514u; l += 16) {     /* the five bit sets */
        MEM32(l) = with_sets ? guest_alloc(0x2004) : 0; MEM32(l + 4) = with_sets ? 0x801 : 0;
        if (with_sets) fill(MEM32(l), 0x100);
    }
    MEM8(0xB8F4BCu) = (uint8_t)reversed;
    MEM32(0x6D9720u) = 1; MEM32(0x6D9724u) = 2; MEM32(0x6D9728u) = 3;
}
static uint32_t want[0x2000000 / 4], want_shape[0x300 / 4], want_statics[0x80 / 4 + 3];
static uint32_t statics(uint32_t i) { return i < 0x80 / 4 ? MEM32(STATICS + i * 4) : MEM32(0x6D9720u + (i - 0x80 / 4) * 4); }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, records = 0, grown = 0;
    int cost = atoi(argv[3]) == 99, seed = atoi(argv[3]), phone = seed == 3;    /* seed 3: the comparison that runs on the phone, no line with "call" */
    if (phone) { nc_log = 1; setenv("CRYO_NATIVE_VERIFY", "00409561", 1); }
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < seed * 7; ++i) rnd();
    MEM32(g_fs_base) = 0x12345678u;
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why = NULL;
        dirt = below(3) ? rnd() : 0;
        int kind = cost ? 3 : c == 0 && seed == 2 ? 2 : below(3) ? 0 : 1;
        model(kind);
        room_mode = cost ? 2 : kind == 2 ? 4 : below(4);
        with_sets = cost || (kind != 2 && below(4));
        uint32_t reversed = cost || below(3) ? 0 : below(255) + 1;
        g_esp = SP + below(4) * 4; g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_eax = rnd(); g_ecx = rnd(); g_edx = rnd();
        fill(g_esp - 0x3000, 0x3000);
        MEM32(g_esp) = 0xDEAD0000u; MEM32(g_esp + 4) = MODEL; MEM32(g_esp + 8) = SHAPE; MEM32(g_esp + 12) = LIST; MEM32(g_esp + 16) = LIGHT;
        MEM32(g_esp + 20) = bits_of(below(3) ? 1.0f : coordinate(0));
        g_fp_top = 0;
        nc_save(&in);
        lists(reversed);
        uint32_t start = brk;
        if (cost) BEGIN(0);
        sub_00409561__lifted();
        if (cost) END(0);
        nc_save(&a);
        uint32_t used = brk - HEAP;
        grown += brk != start;
        if (used > sizeof want) { puts("too much"); return 3; }
        memcpy(want, GPTR(HEAP), used);
        memcpy(want_shape, GPTR(SHAPE), sizeof want_shape);
        for (uint32_t i = 0; i < 0x80 / 4 + 3; ++i) want_statics[i] = statics(i);
        records += MEM32(SHAPE + 4);
        memset(GPTR(HEAP), 0, used);
        nc_load(&in);
        fill(g_esp - 0x3000, 0x3000);
        lists(reversed);
        if (cost) BEGIN(1);
        sub_00409561();
        if (cost) END(1);
        nc_save(&b);
        if (phone) { if (c + 1 == cases) for (int i = 0; i < 2000; ++i) { nc_load(&in); sub_00409561(); } brk = HEAP; memset(GPTR(HEAP), 0, 0x400000); continue; }
        why = nc_differs(&a, &b);
        if (brk - HEAP != used) why = "allocations";
        if (memcmp(want_shape, GPTR(SHAPE), sizeof want_shape)) why = "shape";
        for (uint32_t i = 0; i < 0x80 / 4 + 3 && !why; ++i) if (statics(i) != want_statics[i]) why = "globals";
        if (MEM32(0x1BC0E9Cu) != b.eax) why = "eax is not the heap";
        for (uint32_t i = 0; i < used / 4 && !why; ++i) if (!same_float(want[i], MEM32(HEAP + i * 4))) {
            why = "lists";
            printf("at %x of %x: %08x, lifted %08x\n", i * 4, used, MEM32(HEAP + i * 4), want[i]);
        }
        memset(GPTR(HEAP), 0, used);
        if (why && ++bad < 6) printf("case %u: %s (kind %d, %u vertices, %u faces, %u listed, reversed %u, direction %d, lists %u, sets %u)\n", c, why, kind,
                                     vertices, faces, listed, reversed, MEM8(LIGHT + 0x8C) & 4, room_mode, with_sets);
    }
    printf("%u cases, %u with growth, %u records, %u mismatches\n", cases, grown, records, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("shadow_volume", HARNESS, ["sub_00409561"], ["shadow_volume.c"], ["sheet of 500 quads"], cases=4000, cost_cases=3,
        plain=["sub_0040A583", "sub_00409A34", "sub_00401EFB", "sub_0040AC86", "sub_0040A547", "sub_0040159B", "sub_0040325B", "sub_00403B0C",
               "sub_00402D60", "sub_00402694", "sub_004045E3", "sub_00409C64", "sub_00403846", "sub_00407BC6", "sub_0040307B"])
