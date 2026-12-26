"""android/native/skin_append.c (0x49C690) against the lifted body, aarch64: meshes of 1 to 90 vertices with shared, hidden and two-sided
triangles, with and without basis, matrix and Direct3D 10 colours. Every third mesh also names vertices it does not have (as one mesh of the
game's first level does): then the result has to be that of the lifted body with those triangles hidden, and nothing around the kernel's own
table may change (until b72 it wrote into the heap blocks behind it)."""
from native_case import run

NAMES = ["sub_00409EB7"]
HARNESS = r"""
#undef calloc
#undef free
#define WORLD 0x20000000u
#define MESH WORLD
#define BUILDER (WORLD + 0x1000u)
#define TRIANGLES (WORLD + 0x2000u)
#define UV (WORLD + 0x6000u)
#define POINTS (WORLD + 0x10000u)          /* 0x10000 bytes each: an index is below 0x1200 here */
#define LISTS (WORLD + 0x100000u)
#define ROOM 0x1000u
#define SP 0x90000u
void sub_00409EB7(void);
void sub_00409EB7__lifted(void);
/* the kernel's table, in the middle of a field of zeros that has to stay zero */
static _Alignas(16) uint8_t field[0x4000];
static size_t field_used;
static unsigned tables;
void *nc_calloc(size_t a, size_t b) { field_used = a * b; ++tables; memset(field, 0, sizeof field); return field + 0x800; }
void nc_free(void *p) { if (p != field + 0x800) abort(); memset(p, 0, field_used); }
/* the CRT's memset, cdecl */
void sub_0060E580(void) {
    memset(GPTR(MEM32(g_esp + 4)), (int)MEM32(g_esp + 8), MEM32(g_esp + 12)); g_eax = MEM32(g_esp + 4); g_esp += 4;
}
void sub_0060EA60(void) { g_esp += 4; }      /* the check of the stack cookie */
static const uint8_t at[9] = {0, 0x10, 0x20, 0x40, 0x50, 0x60, 0x70, 0x80, 0x90}, wide[9] = {4, 4, 12, 12, 12, 12, 8, 8, 8};
static void lists(const uint32_t *start) {
    for (int i = 0; i < 9; ++i) {
        MEM32(BUILDER + at[i]) = LISTS + ROOM * i; MEM32(BUILDER + at[i] + 4) = ROOM / wide[i]; MEM32(BUILDER + at[i] + 8) = start[i];
        memset(GPTR(LISTS + ROOM * i), 0xA5, ROOM);
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, appended = 0, wild = 0;
    int cost = atoi(argv[3]) == 99;
    static uint8_t want[9 * ROOM];
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t i = 0; i < 0x40000; i += 4) MEM32(POINTS + i) = bits_of(coordinate(rnd()));
    for (uint32_t c = 0; c < cases; ++c) {
        uint32_t vertices = cost ? 84 : 1 + below(90), triangles = cost ? 28 : below(41), want_count[9], start[9], args[6], keep[8];
        int odd = !cost && below(3) == 0, hidden[64] = {0}, wrong = 0;
        for (uint32_t i = 0; i < 9; ++i) start[i] = cost ? 0 : below(20);
        for (uint32_t n = 0; n < triangles; ++n) {
            uint32_t t = TRIANGLES + 32 * n;
            for (int k = 0; k < 32; k += 4) MEM32(t + k) = rnd();
            for (int k = 0; k < 3; ++k) MEM16(t + 2 * k) = cost ? 3 * n + k : below(vertices);
            MEM8(t + 20) = cost ? 0 : (rnd() & 0xFC) | (below(5) == 0) | (below(8) == 0) << 1;
            if (odd && below(6) == 0) {
                MEM16(t + 2 * below(3)) = below(4) ? vertices + below(0x1100) : vertices;
                hidden[n] = !(MEM8(t + 20) & 2); wild += hidden[n];
            }
            for (int k = 0; k < 8; ++k) MEM32(UV + 32 * n + 4 * k) = bits_of(coordinate(rnd()));
        }
        MEM32(MESH + 0xE0) = vertices; MEM32(MESH + 0xE4) = triangles; MEM32(MESH + 0x26C) = UV; MEM32(MESH + 0x274) = TRIANGLES;
        for (int i = 0; i < 3; ++i) MEM32(MESH + 0x294 + 4 * i) = POINTS + 0x10000 * (i + 1);
        MEM32(MESH + 0x2A4) = POINTS;
        for (int i = 0; i < 16; ++i) MEM32(0xB85DE8u + 4 * i) = bits_of(i % 5 == 0 && below(3) ? 1.0f : i > 11 || below(3) ? coordinate(rnd()) : 0.0f);
        MEM32(0x6D972Cu) = below(2) ? 10 : 9;
        args[0] = 0xDEAD0000u; args[1] = BUILDER; args[2] = MESH; args[3] = rnd(); args[4] = below(2); args[5] = bits_of(below(2) ? 1.0f : coordinate(rnd()));
        g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        keep[0] = g_ebx; keep[1] = g_esi; keep[2] = g_edi; keep[3] = g_ebp;

        for (uint32_t n = 0; n < triangles; ++n) if (hidden[n]) MEM8(TRIANGLES + 32 * n + 20) |= 2;
        lists(start);
        memcpy(GPTR(SP), args, sizeof args);
        BEGIN(0); sub_00409EB7__lifted(); END(0);
        if (g_esp != SP + 4) { printf("lifted stack\n"); return 2; }
        for (int i = 0; i < 9; ++i) want_count[i] = MEM32(BUILDER + at[i] + 8);
        appended += want_count[2] - start[2];
        memcpy(want, GPTR(LISTS), sizeof want);
        for (uint32_t n = 0; n < triangles; ++n) if (hidden[n]) MEM8(TRIANGLES + 32 * n + 20) &= ~2;

        lists(start);
        memcpy(GPTR(SP), args, sizeof args);
        g_ebx = keep[0]; g_esi = keep[1]; g_edi = keep[2]; g_ebp = keep[3]; g_esp = SP; g_fp_top = 0;
        BEGIN(1); sub_00409EB7(); END(1);
        const char *why = g_esp != SP + 4 || g_ebx != keep[0] || g_esi != keep[1] || g_edi != keep[2] || g_ebp != keep[3] ? "registers" : 0;
        for (int i = 0; i < 9 && !why; ++i) if (MEM32(BUILDER + at[i] + 8) != want_count[i]) why = "counts";
        if (!why && memcmp(want, GPTR(LISTS), sizeof want)) why = "bytes";
        for (size_t i = 0; i < sizeof field; i += 8) wrong |= *(uint64_t *)(field + i) != 0;
        if (!why && wrong) why = "somebody else's memory";
        if (why && ++bad < 9) printf("case %u: %s (%u vertices, %u triangles)\n", c, why, vertices, triangles);
    }
    printf("%u meshes, %u vertices appended, %u triangles with a missing vertex, %u tables, %u mismatches\n", cases, appended, wild, tables, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("skin_append", HARNESS, NAMES, ["skin_append.c"], ["84 vertices, 28 triangles"], cases=4000, cost_cases=400,
        plain=["sub_00408FE9", "sub_00405560", "sub_004044C6", "sub_00404D90", "sub_00401B1D", "sub_00406640", "sub_0040B145", "sub_0060EDE0"], defines=["-Dcalloc=nc_calloc", "-Dfree=nc_free"])
