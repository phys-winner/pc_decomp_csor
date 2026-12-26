"""android/native/field_scan.c (0x537180) against the lifted body with everything it asks lifted too: the field's methods (0x537000, 0x537080,
0x538290, 0x5385E0), the place of a model, the getters of the bodies and the PhysX methods behind them; on aarch64.
What a reached thing sets off (forces, script events, orders) is played by stubs that note their arguments.
Compared: the notes, every byte of the world and of the script variables, eax, edx, esp, the callee-saved registers and the x87 stack."""
from native_case import run

NAMES = ["sub_00537180"]
PLAIN = ["sub_00405EA2", "sub_0040876F", "sub_004053DF", "sub_00403EEA", "sub_0040A6B9", "sub_00406EC9", "sub_0040BECE", "sub_004037AB", "sub_0040644C",
         "sub_004072E8", "sub_0040B4BA", "sub_00404F52", "sub_00408805", "sub_004074FA", "sub_0040BDBB", "sub_0040323D", "sub_00408DAA",
         "sub_18114630", "sub_18112960", "sub_18113E90", "sub_181CD840", "sub_180264C0", "sub_00538290"]
HARNESS = r"""
#include <math.h>
#define WORLD 0x20000000u
#define FIELD WORLD
#define PHYS (WORLD + 0x100u)
#define ACTOR_METHODS (WORLD + 0x200u)
#define MOVING_METHODS (WORLD + 0x400u)
#define BODIES (WORLD + 0x1000u)
#define ACTORS (WORLD + 0x3000u)
#define MOVING (WORLD + 0x6000u)
#define LAMPS_AT (WORLD + 0x10000u)
#define KINDS_AT (WORLD + 0x18000u)
#define MODELS_AT (WORLD + 0x28000u)
#define OBJECTS_AT (WORLD + 0x40000u)
#define PARTS_AT (WORLD + 0x50000u)
#define LISTS (WORLD + 0x80000u)
#define SIZE 0x90000u
#define SP 0x90000u
void sub_00537180(void);
void sub_00537180__lifted(void);
void cryo_native_report(uint32_t va, unsigned calls, unsigned mismatches, const char *detail);
unsigned cryo_sphere_hits;
static uint64_t notes; static unsigned noted;
static void note(uint32_t v) { notes = (notes ^ v) * 0x9E3779B97F4A7C15ull; notes ^= notes >> 29; }
static void act(uint32_t which, int words, int popped) { ++noted; note(which); for (int i = 1; i <= words; ++i) note(MEM32(g_esp + 4 * i)); g_esp += 4 + 4 * popped; }
void sub_00401591(void) { act(1, 2, 0); }
void sub_00403A6C(void) { note(g_ecx & 0); act(2, 1, 1); }
void sub_0040B181(void) { act(3, 1, 4); }
void sub_00406875(void) { note(g_ecx); act(4, 1, 1); }
void sub_004026CB(void) { act(5, 2, 0); g_eax = MEM32(g_esp) & 1; }
void sub_004078DD(void) { act(6, 1, 0); fp_push(MEMF(g_esp) * 0.5); }
void sub_00401343(void) { act(7, 11, 0); }
void sub_00405D85(void) { note(g_ecx); act(8, 0, 3); }
void sub_00402D83(void) { uint32_t to = MEM32(g_esp + 4); for (int i = 0; i < 5; ++i) MEM32(to + 4 * i) = MEM32(0x8781080u + 4 * i); g_eax = to; g_esp += 8; }
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }
void sub_0060E4A0(void) { double v = fp_pop(); g_eax = (uint32_t)(int64_t)v; g_esp += 4; }
void sub_18001080(void) { fprintf(stderr, "PhysX report\n"); exit(3); }
static void put(uint32_t va, float f) { MEM32(va) = bits_of(f); }
static float centre[3], reach; static int calm;
/* a place around the field: mostly out of reach, some just at the edge */
static void place(uint32_t at, float scale, float add) {
    float d[3], n = 0;
    for (int i = 0; i < 3; ++i) { d[i] = (float)(int32_t)rnd(); n += d[i] * d[i] * 1e-10f; }
    n = sqrtf(n) * 1e5f;
    static const float edge[] = {1.0000001f, 1.0f, 0.9999999f, 1.00001f, 0.5f, 0.0f};
    const float far = calm || below(12) ? 1.001f + (float)below(4000) * 0.01f : edge[below(6)];
    for (int i = 0; i < 3; ++i) put(at + 4 * i, ((centre[i] + d[i] / n * reach * far) + add) * scale);
    if (!calm && below(400) == 0) MEM32(at + 4 * below(3)) = 0x7FC00000u;
}
static const uint32_t areas[][2] = {{0x8781000, 0x100}, {0x87E1998, 0x400}, {0x877D000, 0x1000}, {WORLD, SIZE}};
static void keep(uint8_t *to) { for (int i = 0; i < 4; ++i) { memcpy(to, GPTR(areas[i][0]), areas[i][1]); to += areas[i][1]; } }
static void back(const uint8_t *from) { for (int i = 0; i < 4; ++i) { memcpy(GPTR(areas[i][0]), from, areas[i][1]); from += areas[i][1]; } }
enum { KEPT = 0x1500 + SIZE };
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, quiet = 0, acted = 0, same = 0;
    static uint8_t before[KEPT], want[KEPT], got[KEPT];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        calm = cost || below(2);
        for (uint32_t i = 0; i < SIZE; i += 4) MEM32(WORLD + i) = 0;
        reach = (float)(1 + below(3000)) * (below(4) ? 1.0f : 0.01f);
        for (int i = 0; i < 3; ++i) centre[i] = (float)below(below(9) ? 65536 : 400000) + (float)below(256) / 256.0f - (below(20) ? 0.0f : 70000.0f);
        MEM32(FIELD) = 0x6942BC; for (int i = 0; i < 3; ++i) put(FIELD + 4 + 4 * i, centre[i]);
        MEM32(FIELD + 0x10) = below(3) ? 0xFFFFFFFFu : below(8); MEM32(FIELD + 0x14) = below(50); put(FIELD + 0x18, (float)below(20)); MEM8(FIELD + 0x1C) = below(3) == 0;
        MEM8(FIELD + 0x1D) = below(2); put(FIELD + 0x20, reach); MEM8(FIELD + 0x24) = !calm && below(6) == 0;
        for (int i = 0; i < 0x400; i += 4) put(0x87E1998 + i, coordinate(0));
        for (int i = 0; i < 0x1000; i += 4) MEM32(0x877D000 + i) = below(0x80);
        MEM32(0x8781000) = rnd(); for (int i = 0; i < 5; ++i) put(0x8781080 + 4 * i, 5.0f); place(0x8781080, 1, 0); put(0x8781084, MEMF(0x8781084) - 168.0f);
        /* bodies */
        MEM32(0x87B8D78 + 4) = PHYS; MEM32(PHYS + 0x14) = BODIES; MEM32(PHYS + 0x1C) = cost ? 40 : below(20);
        MEM32(ACTOR_METHODS + 0x74) = 0x18114630; MEM32(ACTOR_METHODS + 0x16C) = 0x18112960; MEM32(ACTOR_METHODS + 0x28) = 0x18113E90;
        MEM32(MOVING_METHODS + 0x78) = 0x181CD840; MEM32(MOVING_METHODS + 4) = 0x180264C0;
        for (uint32_t i = 0; i < MEM32(PHYS + 0x1C); ++i) {
            const uint32_t body = BODIES + 0xAC * i, actor = ACTORS + 0x100 * i, moving = MOVING + 0x200 * i;
            MEM32(body + 0x10) = below(5) ? rnd() & 0xB7FFFFFFu : rnd(); MEM32(body + 0xC) = below(30); MEM32(body + 8) = below(12) ? actor : 0;
            MEM32(actor) = ACTOR_METHODS; MEM32(actor + 0x20) = below(5) ? moving : 0; place(actor + 0x64, 0.0078125f, 0);
            MEM32(moving) = MOVING_METHODS; MEM32(moving + 0x114) = below(5) ? rnd() & ~0x80u : rnd(); place(moving + 0x19C, 0.0078125f, 0);
        }
        MEM32(0xB90068) = KINDS_AT; MEM32(0xB90058) = KINDS_AT;
        /* models */
        MEM32(0x8782C24) = MODELS_AT; MEM32(0x8782C2C) = cost ? 6 : below(8); MEM32(0x8782C14) = KINDS_AT;
        for (uint32_t i = 0; i < 4; ++i) { MEM32(KINDS_AT + 0x2E78 * i + 0x2E68) = below(4) ? 0 : rnd(); for (int k = 0; k < 3; ++k) put(KINDS_AT + 0x2E78 * i + 0x2E6C + 4 * k, (float)below(3)); }
        for (uint32_t i = 0; i < 8; ++i) {
            const uint32_t model = MODELS_AT + 0x1F8C * i;
            float at[3];
            put(model + 0x10, (float)below(3) - 1.0f); MEM32(model + 0xD0) = below(3) ? 1 : rnd(); MEM32(model + 0xD4) = below(8); MEM32(model + 0x164) = below(4); MEM32(model + 0x17C) = below(2) ? 0x40000 : 0;
            MEM32(model + 0xC6C) = below(4); MEM32(model + 0xC7C) = below(2) ? 0xFFFFFFFFu : below(16);
            place(model + 0xEEC, 1, 0); for (int k = 0; k < 3; ++k) { at[k] = MEMF(model + 0xEEC + 4 * k); put(model + 0xEEC + 4 * k, at[k] - (float)below(40)); put(model + 0xEF8 + 4 * k, at[k] + (float)below(40)); }
            for (int k = 0; k < 8; ++k) put(model + 0xF1C + 4 * k, (float)below(64));
            for (int k = 0; k < 20; ++k) put(model + 0x1D0C + 4 * k, (float)below(64));
        }
        /* lamps */
        MEM32(0x6BD89C) = LAMPS_AT; MEM32(0x6BD8A4) = cost ? 12 : below(12);
        for (uint32_t i = 0; i < 12; ++i) { const uint32_t lamp = LAMPS_AT + 0x648 * i; MEM32(lamp + 0x1E4) = below(4) ? 0x10 | (rnd() & ~0x1800u) : rnd(); place(lamp + 0x10, 1, 0); put(lamp + 0x210, (float)below(30)); }
        /* the level around the field */
        MEM32(0x76218C0) = OBJECTS_AT;
        for (uint32_t i = 0; i < 16; ++i) {
            const uint32_t object = OBJECTS_AT + 0x564 * i;
            MEM32(object + 0x54) = below(4) ? 0x4000000 | rnd() : rnd(); MEM8(object + 0x10D) = below(5) == 0;
            for (int k = 0; k < 3; ++k) { const float m = centre[k] + (float)((int)below(4001) - 2000) * reach * 0.001f, w = (float)below(1000) * reach * 0.001f; put(object + 0x8C + 4 * k, m - w); put(object + 0x98 + 4 * k, m + w); put(object + 0xEC + 4 * k, (float)below(50)); }
            MEM32(object + 0x238) = PARTS_AT + 0x268 * 6 * i; MEM32(object + 0x240) = below(7);
            for (uint32_t p = 0; p < 6; ++p) { const uint32_t part = PARTS_AT + 0x268 * (6 * i + p); MEM32(part + 0x40) = below(3) ? 0x8000 : rnd(); MEM32(part + 0x6C) = PARTS_AT; place(part + 0x150, 1, 0); for (int k = 0; k < 3; ++k) put(part + 0x150 + 4 * k, MEMF(part + 0x150 + 4 * k) - MEMF(object + 0xEC + 4 * k)); }
        }
        for (uint32_t i = 0; i < 256; ++i) {
            const uint32_t cell = 0x4ACF420 + 32 * i, list = LISTS + 0x80 * i; const uint32_t n = below(4) ? 0 : below(3);
            MEM32(cell) = list; MEM32(cell + 8) = below(30) ? n : 0xFFFFFFFFu;
            for (uint32_t e = 0; e < 2; ++e) { MEM16(list + 44 * e) = below(5) ? 1 : below(4); MEM16(list + 44 * e + 2) = below(8); for (int k = 0; k < 3; ++k) put(list + 44 * e + 0x1C + 4 * k, below(3) ? 0.0f : (float)below(9)); }
        }
        for (uint32_t i = 0; i < 8; ++i) { MEM32(0x1BBF654 + 4 * i) = below(12); MEM32(0x1BBFA50 + 4 * i) = below(5); }
        g_eax = rnd(); g_ecx = FIELD; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u;
        nc_save(&in); keep(before);
        notes = 1; noted = 0;
        if (cost) BEGIN(0);
        sub_00537180__lifted();
        if (cost) END(0);
        nc_save(&a); keep(want); back(before);
        const uint64_t lifted_notes = notes; const unsigned lifted_noted = noted;
        nc_load(&in); MEM32(SP) = 0xDEAD0000u;
        notes = 1; noted = 0;
        if (cost) BEGIN(1);
        sub_00537180();
        if (cost) END(1);
        nc_save(&b); keep(got);
        quiet += !lifted_noted; acted += lifted_noted != 0;
        a.ecx = b.ecx = 0;
        why = notes != lifted_notes ? "what it set off" : nc_differs(&a, &b);
        for (uint32_t i = 0; i < KEPT && !why; i += 4) { uint32_t w, g; memcpy(&w, want + i, 4); memcpy(&g, got + i, 4); if (!same_float(w, g)) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, g, w); } }
        if (why && ++bad < 9) printf("case %u: %s (set off %u, lifted %u)\n", c, why, noted, lifted_noted);
    }
    printf("%u cases, %u with nothing to do, %u with something, %u mismatches\n", cases, quiet, acted, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("field_scan", HARNESS, NAMES, ["field_scan.c"], ["one field, nothing in reach"], cases=6000, cost_cases=40, plain=PLAIN, modules=("physxcore",))
