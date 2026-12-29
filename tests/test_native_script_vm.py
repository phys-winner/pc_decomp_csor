"""Compare android/native/script_stage.c and script_run.c with the lifted sub_005C9370, sub_005C6860 and sub_005B7410 on
random procedures, aarch64 (CRYO_TEST_UNICORN=1: without WSL).

The expression, condition, clamp, colour and wave bodies are the lifted ones on the lifted side; every other engine call is a
stub that records its arguments and changes a few registers, the same way on both sides."""
from native_case import run

HARNESS = r"""
void sub_005C9370(void);
void sub_005C9370__lifted(void);
void sub_005BC8F0(void);
void sub_005C6860(void);
void sub_005C6860__lifted(void);
void sub_005B7410(void);
void sub_005B7410__lifted(void);
void sub_005B2920(void);
void sub_005B5520(void);
void sub_005B6C20__lifted(void);
void sub_005AF100__lifted(void);
/* not the identity: a native op that forgets the mapping differs */
float void_cryo_aspect_map_2d_output(float pixel, int horizontal, int kind) { return pixel * 1.25f + (float)(horizontal * 2 + kind + 1); }
void sub_0040689D(void) { sub_005B6C20__lifted(); }
void sub_00401DF2(void) { sub_005AF100__lifted(); }

static uint32_t value(void) {
    static const uint32_t odd[] = { 0, 0x80000000u, 0x3F800000u, 0xBF800000u, 0x3F000000u, 0xBF000000u, 0x437F0000u, 0x7F800000u, 0xFF800000u,
        0x7FC00000u, 1u, 0x80000001u, 0x007FFFFFu, 0x7F7FFFFFu, 0x4F000000u, 0xCF000000u };
    float f;
    uint32_t u, k = rnd() % 40;
    if (k == 0) return odd[rnd() % (sizeof odd / sizeof *odd)];
    if (k == 1) { u = rnd(); return (u & 0x7F800000u) == 0x7F800000u ? u | 0x00400000u : u; }
    f = k < 20 ? (float)(int)(rnd() % 420) - 50.0f : ((int)rnd() / 2147483648.0f) * 300.0f;
    memcpy(&u, &f, 4);
    return u;
}

#define REGS 0x87E1998u
#define PROC 0x100000u
#define OPS 0x110000u
#define EXPR 0x120000u
#define PARAM 0x130000u
#define THING 0x140000u
#define TEXTS 0x150000u
#define SP 0x50000u
#define NREG 0x1040
#define BEASTS 0x160000u
#define STACK 0x170000u
#define TEXTURES 0x180000u
#define DEVICE 0x190000u

void sub_0060FCC0(void) { g_esp = g_esp + 4 - g_eax; }                    /* _chkstk */
void sub_0060EA60(void) { g_esp += 4; }                                 /* stack cookie check */
void sub_0060E030(void) { g_st[0] = sqrt(g_st[0]); g_esp += 4; }        /* _CIsqrt */
static uint32_t record[20000], recorded;
static void note(uint32_t v) { if (recorded < 20000) record[recorded++] = v; }
/* same changes on both sides: they depend on the record only */
static void stir(void) {
    uint32_t h = recorded * 2654435761u;
    float f = (float)(h >> 20) - 1000.0f;
    memcpy((void *)ADDR(REGS + (h >> 8 & 15) * 4), &f, 4);
}
static void by_op(uint32_t id) { note(id); note(MEM32(g_esp + 4)); stir(); g_esp += 4; }
static int particle(void) { uint32_t w = MEM32(MEM32(g_esp + 4) + 4); return w == 19 || w == 28 || w == 30; }
void sub_0040141A(void) { if (particle()) sub_005B5520(); else by_op(1); }
static void text(int id, uint32_t pops) { note(id); note(MEM32(g_esp + 4)); g_eax = TEXTS + 16 * (recorded % 4); g_ecx = 0x77; g_edx = 0x78; g_esp += 4 + pops; }
void sub_00407C66(void) { note(MEM32(g_esp + 4)); note(MEM32(g_esp + 12)); strcpy((char *)ADDR(MEM32(g_esp + 8)), recorded % 3 ? "bricks" : "snow"); MEM32(MEM32(g_esp + 12)) = recorded; g_eax = 0x99; g_esp += 4; }
void sub_00404B65(void) { note(21); note(g_ecx); note(MEM32(MEM32(g_esp + 4))); note(MEM32(MEM32(g_esp + 8))); MEM32(MEM32(g_esp + 8)) = recorded; g_eax = recorded * 3 + 1; g_ecx = 0x77; g_esp += 12; }
void sub_0040621C(void) { text(22, 0); }
void sub_00406B7C(void) { note(MEM32(g_esp + 8)); text(23, 0); }
void sub_0040A529(void) { text(24, 0); }
void sub_00409E44(void) { note(25); g_eax = recorded * 7; g_esp += 4; }
void sub_0040369D(void) { memmove((void *)ADDR(g_ecx), (void *)ADDR(MEM32(g_esp + 4)), 12); g_eax = g_ecx; g_ecx = 0x77; g_esp += 8; }
void sub_00404386(void) {
    uint32_t to = MEM32(g_esp + 4), by = MEM32(g_esp + 8);
    note(26); for (int i = 0; i < 3; ++i) { note(MEM32(to + 4 * i)); note(MEM32(by + 4 * i)); MEM32(to + 4 * i) = 0x42000000u + recorded; }
    g_eax = 0x79; g_ecx = 0x77; g_esp += 4;
}
void sub_0040B424(void) { note(27); for (int i = 1; i < 9; ++i) note(MEM32(g_esp + 4 * i)); g_eax = 1; g_esp += 4; }
void sub_0040463D(void) {
    note(28); for (int i = 1; i < 6; ++i) note(MEM32(g_esp + 4 * i));
    if (MEM32(0x1BC0E84) < 6 && recorded % 3) ++MEM32(0x1BC0E84);
    g_eax = 1; g_ecx = 0x77; g_edx = 0x78; g_esp += 4;
}
static void pixels(int id) { float f; memcpy(&f, (void *)ADDR(g_esp + 4), 4); note(id); note(MEM32(g_esp + 4)); fp_push((double)(f * 0.5f)); g_esp += 4; }
void sub_004024DC(void) { pixels(29); }
void sub_00408224(void) { pixels(30); }
void sub_004064D3(void) { note(17); g_esp += 4; }
void sub_004035BC(void) { note(18); g_esp += 4; }
void sub_00406F05(void) { by_op(11); }
void sub_00407BAD(void) { by_op(12); }
void sub_00408A76(void) { by_op(13); }
void sub_00409C37(void) { by_op(14); g_eax = 0x5500u | recorded % 2; }
void sub_00407EF5(void) { note(MEM32(g_esp + 8)); by_op(15); }
void sub_00404E08(void) {
    if (MEM32(0x8826D4C) < 16) { MEM32(STACK + MEM32(0x8826D4C)++ * 4) = MEM32(MEM32(g_esp + 4)); g_esp += 8; return; }
    note(16); note(g_ecx); note(MEM32(MEM32(g_esp + 4))); MEM32(0x8826D4C) += 1; g_esp += 8; }
void sub_00404692(void) { by_op(2); }
void sub_00403E54(void) { note(31); note(g_ecx); note(MEM32(g_esp + 4)); MEM32(MEM32(g_esp + 8)) = recorded % 7 ? recorded % 60 : 0; g_eax = 0x99; g_ecx = 0x77; g_edx = 0x78; g_esp += 12; }
void sub_0040A6EB(void) { note(32); note(g_ecx); g_eax = TEXTURES + recorded % 64 * 4; g_ecx = 0x77; g_edx = 0x78; g_esp += 4; }
void sub_00405B50(void) { note(33); g_eax = recorded % 4 ? 1 : recorded; g_ecx = 0x77; g_edx = 0x78; g_esp += 4; }
void sub_00409CAF(void) { note(34); note(MEM32(g_esp + 4)); g_eax = 0x99; g_ecx = 0x77; g_edx = 0x78; g_esp += 4; }
void sub_00404DEF(void) { if (particle() || MEM32(MEM32(g_esp + 4) + 4) == 1) sub_005B2920(); else by_op(3); }
void sub_00401591(void) { note(4); note(MEM32(g_esp + 4)); note(MEM32(g_esp + 8)); stir(); g_esp += 4; }
void sub_004033F0(void) { note(5); stir(); g_esp += 4; }
void sub_004045D4(void) { note(6); for (int i = 1; i < 4; ++i) note(MEM32(g_esp + i * 4)); g_esp += 4; }
void sub_0040798C(void) { note(7); for (int i = 1; i < 8; ++i) note(MEM32(g_esp + i * 4)); note(MEM32(0x6DC994)); stir(); g_esp += 4; }
void sub_004081AC(void) { note(8); note(g_ecx); for (int i = 1; i < 4; ++i) note(MEM32(g_esp + i * 4)); g_eax = recorded % 5 ? recorded % 300 + 1 : (uint32_t)-1; g_esp += 16; }
void sub_00402F7C(void) {
    uint32_t to = MEM32(g_esp + 4);
    note(9); note(g_ecx); note(MEM32(g_esp + 8)); note(MEM32(g_esp + 12));
    for (int i = 0; i < 4; ++i) MEM32(to + i * 4) = 0x42000000u + recorded * 64 + i;
    g_eax = to; g_ecx = 0x77; g_edx = 0x78; g_esp += 16;
}
/* the lifted dispatcher of the engine procedures, but only for the two waves */
void sub_00406C2B(void) {
    uint32_t what = MEM32(MEM32(g_esp + 4) + 4);
    if (what == 140 || what == 142) sub_005BC8F0(); else by_op(10);
}

static const uint16_t codes_stage[] = { 144, 144, 144, 144, 144, 72, 73, 74, 75, 75, 76, 76, 77, 78, 79, 79, 81, 81, 82, 100, 101, 103, 104, 106, 107, 108, 109, 110, 126, 126, 135, 139, 143, 142, 142,
    167, 168, 193, 193, 193, 194, 198, 199, 200, 200, 200, 200, 208, 209, 210, 36, 36, 39, 40, 145, 219, 346, 349, 352, 132, 52, 53, 201, 0, 400,
    4, 8, 12, 13, 13, 13, 14, 15, 18, 21, 22, 23, 24, 25, 26, 27, 28, 30, 30, 31, 32, 33, 34, 35, 37, 54, 55, 63, 64, 65, 66, 67, 69, 70, 70, 71, 117 };
static const uint16_t codes_run[] = { 144, 144, 144, 144, 145, 147, 147, 148, 146, 135, 139, 140, 143, 142, 142, 167, 167, 168, 168, 184, 184, 185, 186, 191, 192,
    193, 193, 194, 198, 199, 199, 200, 200, 201, 201, 202, 203, 204, 205, 149, 196, 197, 346, 350, 52, 53, 206, 0, 400 };
static const uint16_t codes_event[] = { 144, 144, 144, 144, 145, 147, 147, 148, 146, 135, 139, 140, 143, 142, 142, 167, 167, 168, 168, 184, 184, 185, 186,
    193, 193, 194, 195, 198, 199, 200, 200, 206, 206, 207, 207, 208, 209, 210, 211, 212, 213, 215, 216, 217, 218, 220, 273, 273, 274, 275, 276, 277, 279, 339, 340,
    80, 115, 129, 130, 131, 196, 197, 221, 222, 223, 224, 225, 226, 227, 228, 257, 257, 258, 258, 259, 259, 52, 53, 201, 0, 400 };
static const struct { void (*lifted)(void), (*native)(void); const uint16_t *codes; uint32_t n; uint16_t rare; } kinds_of[3] = {
    { sub_005C9370__lifted, sub_005C9370, codes_stage, sizeof codes_stage / 2, 87 },
    { sub_005C6860__lifted, sub_005C6860, codes_run, sizeof codes_run / 2, 150 },
    { sub_005B7410__lifted, sub_005B7410, codes_event, sizeof codes_event / 2, 280 },
};
static const uint8_t pure[] = { 1, 1, 4, 5, 6, 7, 21, 27, 31, 28, 8, 9, 2 };
static uint32_t operand(void) {
    static const uint8_t kind[] = { 0, 1, 1, 1, 3, 3, 4, 4, 4, 4, 5, 6 };
    return (rnd() % 6 == 0) << 15 | kind[rnd() % 12] << 12 | rnd() % 16;
}
static uint32_t small(uint32_t n) { float f = (float)(rnd() % n); uint32_t u; memcpy(&u, &f, 4); return u; }

struct region { uint32_t at, words; };
static const struct region regions[] = { { REGS, NREG }, { PROC, 0x2CC / 4 }, { OPS, 12 * 64 }, { EXPR, 4 * 256 }, { PARAM, 40 }, { THING, 64 },
    { 0x88269A0, 0x1D0 / 4 }, { 0x6DCB50, 24 }, { 0x6DC990, 2 }, { 0x6DC824, 28 }, { 0x6DD564, 9 }, { TEXTURES, 60 * 68 }, { 0x6DCAE8, 2 }, { 0x6BAFD0, 1 }, { 0x6BA474, 1 }, { 0x877E444, 3 }, { 0x1BC0E84, 1 }, { 0x877C520, 1 }, { 0x877D070, 0x200 },
    { BEASTS, 6 * 69 }, { STACK, 20 }, { 0x8826D44, 3 }, { 0x87BDF0C, 1 }, { 0x877C70C, 4 }, { REGS - 0x1400, 0x500 } };
enum { REGIONS = sizeof regions / sizeof *regions };
static uint32_t before[REGIONS][NREG], after[REGIONS][NREG], record_lifted[20000];

static int same(uint32_t a, uint32_t b) { return a == b || ((a & 0x7FFFFFFFu) > 0x7F800000u && (b & 0x7FFFFFFFu) > 0x7F800000u); }

static void enable(void) { note(35); note(MEM32(g_esp + 4) & 0xFF); note(g_ecx); g_eax = 0x99; g_ecx = 0x77; g_edx = 0x78; g_esp += 8; }
static void enable2(void) { note(36); enable(); }
static recomp_func_t of_device(uint32_t va) { return va == 0x700054 ? enable : va == 0x700055 ? enable2 : 0; }
int main(int argc, char **argv) {
    unsigned long rounds = strtoul(argv[2], 0, 10), done[3][401] = { { 0 } }, calls[16] = { 0 }, unsupported = 0, skipped = 0;
    nc_map(); nc_resolver = of_device;
    nc_image(argv[1]);
    MEM32(0x6C32A0) = 0xBB40E64Eu;
    for (int i = 0; i < 5; ++i) MEM32(0x6D9068 + 4 * i) = 0x40000000u + i;
    MEM32(0x88633F4) = 1;
    MEM32(0x877D2E0) = PARAM;
    strcpy((char *)ADDR(TEXTS), "text"); strcpy((char *)ADDR(TEXTS + 16), "\\ab"); strcpy((char *)ADDR(TEXTS + 32), "\\\\b"); strcpy((char *)ADDR(TEXTS + 48), "\\\\\\");
    for (unsigned long r = 0; r < rounds; ++r) {
        int n = 1 + rnd() % 30, rare = r % 50 == 0, kind = r / 2 % 3;
        uint32_t at = EXPR, end[8];
        static const uint32_t names[] = { 0x877D07C, 0x877D080, 0x877D084, 0x877D088, 0x877D0A4, 0x877D0A8, 0x877D258, 0x877D25C };
        for (int i = 0; i < 8; ++i) MEM32(names[i]) = i < 7 ? 16 + i * 3 : 40;
        MEM32(0x877D0AC) = 61; MEM32(0x877E04C) = 63; MEM32(0x877C520) = rnd() % 200; MEM32(0x1BC0E84) = rnd() % 7;
        for (int i = 0; i < 28; ++i) MEM32(0x6DC824 + i * 4) = rnd() % 3 ? value() : 0;
        for (int i = 0; i < 9; ++i) MEM32(0x6DD564 + i * 4) = value();
        for (int i = 0; i < 60 * 68; ++i) MEM32(TEXTURES + i * 4) = rnd();
        for (int i = 0; i < 8; ++i) MEM32(PARAM - 0x174 + i * 4) = DEVICE;
        MEM32(0x6BA24C) = TEXTURES; MEM32(DEVICE + 0xFC) = 0x700054; MEM32(DEVICE + 0xF0) = 0x700055;
        MEM32(0x6BAFD0) = rnd() % 4 ? 0x2000u | rnd() : rnd(); MEM32(0x6BA474) = rnd(); MEM32(0x6DC890) = PARAM - 0x174 + 4 * (rnd() % 8); MEM32(0x6DC88C) = 340 + rnd() % 12;
        MEM32(0x877D21C) = 60; MEM32(0x877D2B8) = 70; MEM32(0x877D218) = 62;
        for (int i = 0; i < 10; ++i) MEM32(0x877D1C0 + i * 4) = 44 + i;
        MEM32(0x877C52C) = value(); for (int i = 0; i < 4; ++i) MEM32(0x877C70C + i * 4) = value();
        for (int i = 0; i < 16; ++i) MEM32(0x6D69E0 + i * 4) = MEM32(0x6D6A40 + i * 4) = value();
        MEM32(0x1BC0E7C) = BEASTS; for (int i = 0; i < 6 * 69; ++i) MEM32(BEASTS + i * 4) = rnd() % 3 ? value() : rnd() % 1000;
        MEM32(0x8826D44) = STACK; MEM32(0x8826D48) = 16; MEM32(0x8826D4C) = rnd() % 17;
        MEM32(0x877E168) = PROC - 716 * 77;
        for (int i = 0; i < 100; ++i) MEM32(REGS + i * 4) = i < 8 ? small(60) : value();
        MEM32(REGS + 60 * 4) = small(6); MEM32(REGS + 61 * 4) = small(4);
        for (int i = 0; i < 16; ++i) MEM32(PARAM + 0x50 + i * 4) = i < 8 ? small(60) : value();
        for (int i = 0; i < 64; ++i) MEM32(THING + i * 4) = value();
        for (int i = 0; i < 0x1D0 / 4; ++i) MEM32(0x88269A0 + i * 4) = value();
        for (int i = 0; i < 24; ++i) MEM32(0x6DCB50 + i * 4) = value();
        MEM32(0x6DCB78) = rnd() % 8 ? THING : 0;
        MEM32(0x6DC994) = rnd(); MEM32(0x6DCB34) = value(); MEM32(0x6DCB38) = value(); MEM32(0x6DC980) = rnd() % 3 ? value() : rnd() % 2 ? 0 : rnd() % 2 ? 0x80000000u : 0x7FC00000u;
        MEM32(PROC + 660) = n; MEM32(PROC + 668) = rnd(); MEM32(PROC + 664) = r % 40 == 7 ? 0x10 : 0x20; MEM32(PROC + 712) = r % 41 == 7 ? 5 : 0; MEM32(PROC + 708) = OPS;
        for (int i = 0; i < n + 3; ++i) {
            uint32_t op = OPS + i * 48, code = kinds_of[kind].codes[rnd() % kinds_of[kind].n];
            if (rare && i == n - 1) code = kinds_of[kind].rare;
            if (i >= n) code = 139;
            if (code == 132 && !(MEM32(PROC + 668) & 1)) code = 139;      /* the first run: lifted, with engine calls that are not played */
            for (int k = 0; k < 12; ++k) MEM32(op + k * 4) = value();
            MEM32(op) = code;
            MEM32(op + 0x14) = code == 145 ? rnd() % 8 : code == 147 || code == 148 ? rnd() % (code == 148 ? 8 : 16) : rnd() % 60;
            MEM32(op + 0x2C) = 0;
            if (code == 167 || code == 168) {
                static const uint8_t what[] = { 1, 19, 19, 28, 30, 9 };
                MEM32(op + 4) = what[rnd() % 6]; continue;
            }
            if (code == 257) { MEM32(op + 12) = rnd() % 6 ? small(50) : value(); continue; }
            if (code == 258 || code == 259 || code == 224) { MEM32(op + 0x1C) = rnd(); continue; }
            if (code >= 4 && code <= 28) { MEM32(op + 4) = rnd() % 3 ? rnd() % 60 : 0; MEM32(op + 8) = rnd() % 2 ? rnd() % 60 : 0; MEM32(op + 0x1C) = TEXTS; continue; }
            if (code == 36 || code == 39 || (code >= 31 && code <= 37)) { MEM32(op + 4) = rnd() % 2 ? rnd() % 300 : 0; MEM32(op + 0x1C) = code == 39 || rnd() % 4 ? TEXTS : 0; continue; }
            if (code >= 106 && code <= 110) { MEM32(op + 12) = value(); MEM32(op + 16) = value(); continue; }
            if (code == 145) MEM32(op + 0x14) = rnd() % 8;
            /* jumps go forward only, else a round may never end */
            if (code == 185 || code == 186) { MEM32(op + 4) = i + 1 + rnd() % 4; continue; }
            if (code == 184) { MEM32(op + 8) = rnd() % 4; if (rnd() % 2) { MEM32(op + 12) = small(50); MEM32(op + 16) = small(400); } continue; }
            if (code == 191) MEM32(op + 8) = rnd() % 4;
            if (code == 193) {
                static const uint8_t kinds[] = { 1, 3, 4, 4, 5, 6 };
                MEM32(op + 4) = 1 + rnd() % 8;
                MEM32(op + 8) = rnd() % 4;
                MEM32(op + 0x14) = kinds[rnd() % 6] << 16 | rnd() % 8;
                MEM32(op + 0x18) = kinds[rnd() % 6] << 16 | rnd() % 8;
            } else if (code == 200) MEM32(op + 4) = rnd() % 8 ? 140 + rnd() % 2 * 2 : 7;
            else if (code == 198 || code == 199) { MEM32(op + 4) = rnd() % 2 * 9; MEM32(op + 0x1C) = TEXTS; }
            else if (code == 142) { MEM32(op + 4) = rnd() % 4 ? rnd() % 300 : (uint32_t)-1; MEM32(op + 0x1C) = TEXTS; }
            else {
                int ops = 1 + rnd() % 4;
                MEM32(op + 4) = ops;
                MEM32(op + 0x1C) = at;
                /* 2dscale looks at the first bytes of the expression text for a backslash */
                for (int k = 0; k < ops; ++k, at += 16) {
                    MEM32(at) = pure[rnd() % (sizeof pure)] | (k == ops - 1 || rnd() % 2 ? 1u : 48 + rnd() % 8) << 16;
                    MEM32(at + 4) = operand() | operand() << 16;
                    MEM32(at + 8) = rnd() % 3 ? value() : small(300);
                    MEM32(at + 12) = rnd() % 3 ? value() : small(300);
                }
                if ((code == 79 || code == 70) && rnd() % 2) MEM32(op + 0x1C) = TEXTS + 16 + rnd() % 3 * 16;
                if (code == 81 && rnd() % 2) MEM32(op + 0x1C) = 0;
            }
        }
        for (int i = 0; i < REGIONS; ++i) memcpy(before[i], (void *)ADDR(regions[i].at), regions[i].words * 4);
        uint32_t count = 0;
        /* Odd register numbers write outside the regions, and that is not put back. Where it matters the lifted body does not
         * even agree with itself in a second run; those rounds are left out and counted. */
        int odd = 0;
        for (int pass = 0; pass < 3 && !odd; ++pass) {
            for (int i = 0; i < REGIONS; ++i) memcpy((void *)ADDR(regions[i].at), before[i], regions[i].words * 4);
            g_ebx = 0xB1; g_esi = 0x51; g_edi = 0xD1; g_ebp = 0xEB;
            g_fp_sp = 128; g_fp_top = 0; g_esp = SP;
            MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = 77; MEM32(SP + 8) = kind == 0 ? PROC : kind == 1 ? r & 1 : THING; MEM32(SP + 12) = r & 1; g_eax = 0;
            memset((void *)ADDR(SP - 0x3000), 0, 0x3000);
            recorded = 0;
            if (pass == 2) kinds_of[kind].native(); else kinds_of[kind].lifted();
            uint32_t now[8] = { g_esp, g_ebx, g_esi, g_edi, g_ebp, kind == 2 ? g_eax & 0xFF : 0, g_fp_top, recorded };
            if (!pass) {
                memcpy(end, now, sizeof end); memcpy(record_lifted, record, sizeof record); count = recorded;
                for (int i = 0; i < REGIONS; ++i) memcpy(after[i], (void *)ADDR(regions[i].at), regions[i].words * 4);
                continue;
            }
            int bad = memcmp(end, now, sizeof end) != 0;
            if (pass == 1) {
                odd = bad;
                for (uint32_t i = 0; i < count && !odd; ++i) odd = !same(record[i], record_lifted[i]);
                for (int i = 0; i < REGIONS && !odd; ++i) for (uint32_t k = 0; k < regions[i].words && !odd; ++k) odd = !same(after[i][k], MEM32(regions[i].at + k * 4));
                skipped += odd;
                continue;
            }
            if (bad) for (int i = 0; i < 8; ++i) fprintf(stderr, "cpu %d: %08x %08x\n", i, end[i], now[i]);
            for (uint32_t i = 0; i < count && !bad; ++i) if (!same(record[i], record_lifted[i])) { fprintf(stderr, "record %u: %08x %08x\n", i, record_lifted[i], record[i]); bad = 1; }
            for (int i = 0; i < REGIONS && !bad; ++i) for (uint32_t k = 0; k < regions[i].words && !bad; ++k)
                if (!same(after[i][k], MEM32(regions[i].at + k * 4))) { fprintf(stderr, "%08x: was %08x lifted %08x native %08x\n", regions[i].at + k * 4, before[i][k], after[i][k], MEM32(regions[i].at + k * 4)); bad = 1; }
            if (bad) {
                fprintf(stderr, "records lifted:"); for (uint32_t i = 0; i < count && i < 40; ++i) fprintf(stderr, " %x", record_lifted[i]);
                fprintf(stderr, "\nrecords native:"); for (uint32_t i = 0; i < recorded && i < 40; ++i) fprintf(stderr, " %x", record[i]);
                fprintf(stderr, "\n");
                fprintf(stderr, "round %lu, interpreter %d, ops", r, kind);
                for (int i = 0; i < n; ++i) fprintf(stderr, " %u", before[2][i * 12]);
                fprintf(stderr, "\n");
                return 1;
            }
        }
        unsupported += rare;
        if (!rare) for (int i = 0; i < n; ++i) ++done[kind][before[2][i * 12]];
        for (uint32_t i = 0; i < count; ++i) if (record[i] < 16) ++calls[record[i]];
    }
    printf("script_vm: %lu procedures equal, %lu left out (%lu handed over)\n", rounds - skipped, skipped, unsupported);
    for (int k = 0; k < 3; ++k) {
        printf("%s ops:", k == 0 ? "stage" : k == 1 ? "run" : "event");
        for (int i = 0; i < 401; ++i) if (done[k][i]) printf(" %d:%lu", i, done[k][i]);
        printf("\n");
    }
    /* cost: the snow procedure shape, everything but the engine calls */
    {
        static const uint16_t snow[27] = { 52, 72, 73, 74, 167, 144, 144, 144, 144, 200, 144, 75, 144, 144, 144, 144, 200, 144, 79, 142, 81, 144, 126, 144, 53, 144, 53 };
        for (int i = 0; i < 27; ++i) {
            uint32_t op = OPS + i * 48;
            MEM32(op) = snow[i]; MEM32(op + 4) = snow[i] == 200 ? 140 : 1; MEM32(op + 0x14) = 40 + i % 4; MEM32(op + 0x1C) = EXPR;
        }
        MEM32(EXPR) = 1 | 1 << 16; MEM32(EXPR + 4) = 1 << 12; MEM32(EXPR + 8) = 0x3F800000u;
        MEM32(PROC + 660) = 27; MEM32(0x6DCB78) = THING;
        for (int i = 0; i < 400; ++i) {
            g_esp = SP; MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = 77; MEM32(SP + 8) = PROC; MEM32(SP + 12) = 0; recorded = 0;
            if (i & 1) { BEGIN(1); sub_005C9370(); END(1); } else { BEGIN(0); sub_005C9370__lifted(); END(0); }
        }
    }
    /* A block of copies and vector differences as in the shooting scripts.
     * Exercise both the sign bit of MOV and the ordinary arithmetic path.
     * Inputs stay separate from the outputs so the same procedure can run
     * repeatedly, with a bit-for-bit check after every native call. */
    for (int arithmetic = 0; arithmetic <= 1; ++arithmetic) {
        uint32_t expected[24];
        MEM32(0x877E168) = PROC - 716 * 77;
        MEM32(PROC + 660) = 24; MEM32(PROC + 664) = MEM32(PROC + 712) = 0;
        MEM32(PROC + 708) = OPS;
        MEM32(0x8826D44) = STACK; MEM32(0x8826D48) = 16; MEM32(0x8826D4C) = 0;
        for (int i = 0; i < 24; ++i) {
            uint32_t op = OPS + 48 * i, at = EXPR + 16 * i, reg = 160 + i;
            MEM32(op) = 144; MEM32(op + 4) = 1; MEM32(op + 0x14) = 192 + i; MEM32(op + 0x1C) = at;
            MEM32(at) = (i % 4 == 3 ? 5 : 1) | 1 << 16;
            MEM32(at + 4) = (i % 4 == 0 ? 0x1000u : (i % 4 == 1 ? 0xC000u : 0x4000u) | reg) | 0x10000000u;
            if (arithmetic) {
                uint32_t a = i & 4 ? 0x4000u | reg : 0x1000u;
                uint32_t b = i & 8 ? 0x4000u | (reg ^ 1) : 0x1000u;
                MEM32(at) = 0x10004u + i % 4;
                MEM32(at + 4) = a | b << 16 | (i % 3 == 0 ? 0x8000u : i % 3 == 1 ? 0x80000000u : 0);
            }
            MEM32(at + 8) = MEM32(REGS + 4 * reg) = 0x3F800000u + (i << 17);
            MEM32(at + 12) = 0x3F000000u;
        }
        for (int i = 0; i < 80; ++i) {
            g_esp = SP; MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = 77; MEM32(SP + 8) = 0;
            memset((void *)ADDR(REGS + 192 * 4), 0xCD, sizeof expected);
            if (i & 1) {
                if (arithmetic) { BEGIN(5); sub_005C6860(); END(5); }
                else { BEGIN(3); sub_005C6860(); END(3); }
                if (memcmp(expected, (void *)ADDR(REGS + 192 * 4), sizeof expected)) return 1;
            } else {
                if (arithmetic) { BEGIN(4); sub_005C6860__lifted(); END(4); }
                else { BEGIN(2); sub_005C6860__lifted(); END(2); }
                memcpy(expected, (void *)ADDR(REGS + 192 * 4), sizeof expected);
            }
        }
    }
    return 0;
}
"""

LIFTED = ["sub_005C9370", "sub_005C6860", "sub_005B7410", "sub_005B6C20", "sub_005AF100"]
PLAIN = ["sub_00404584", "sub_00403071", "sub_00404E8F", "sub_0040A8FD", "sub_00406C80", "sub_005BC8F0", "sub_005B2920", "sub_005B5520", "sub_0060E4A0"]


if __name__ == "__main__":
    run("script_vm", HARNESS, LIFTED, ["script_stage.c", "script_run.c"], ["snow-shaped procedure", "24 script assignments", "24 arithmetic ops"],
        cases=4000, seeds=8, cost_cases=2, plain=PLAIN)
