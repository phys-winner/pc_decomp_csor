"""android/native/particle_quads.c (0x49BB70) against the lifted body with its appends, aarch64 under qemu.

The harness plays the engine calls: it logs each with esp, arguments and the globals that the loop sets for it, changes the texture,
the replaced material and the fog as the stage does, and hashes the streams at every draw. Compared: the log, the globals, eax not,
esp, the callee-saved registers, the x87 stack. The sines come from crt_trig.h on both sides (test_native_trig.py covers them).

CRYO_SNOW_CUT: every second pass runs with it. The harness follows which material and texture each quad was made with. Quads of snowflakes: the corners and
the coordinates have to be the lifted quad's, cut by the same part of its sides, and the part by size and distance; all other quads bit for bit as before.
check_picture: nothing of the game's texture lies outside of the two parts, at the mip levels that they are for."""
from pathlib import Path

from native_case import run

NAMES = ["sub_00408F9E"]
HARNESS = r"""
#include "crt_trig.h"
#define SP 0x90000u
#define TEXT 0x877E148u
#define MATERIALS 0x120000u
#define OBJECTS 0x130000u
#define STEPS 0x140000u
#define SHADERS 0x150000u
#define TABLE 0x158000u
#define LIGHTS 0x160000u
#define TEXTURES 0x180000u
extern int cryo_snow_cut;
typedef struct { float at[4][3], uv[4][2]; int snow; } quad_log;
static quad_log quads[2][30000];
static uint32_t logged, side, base, settled, cut_cases, cut_quads[3], other_quads;
static int marks[40000], snow_now;
static uint32_t turn;                   /* the numbers of the names, another one in each case */
static void settle(void) {              /* the quads since the last time were made with the state until now */
    uint32_t n = (MEM32(0x6D9768) - base) / 4;
    if (MEM32(0x6D9768) < base) n = 0;
    for (; settled < n && settled < 40000; ++settled) marks[settled] = snow_now;
}
static void look(uint32_t material) {   /* what the quads from now on are made with */
    uint32_t t = MEM32(0x6DC824);
    snow_now = ((material - MATERIALS) / 716 + turn) % 4 == 1 && t && ((t + turn) % 5 < 2 || (t + turn) % 5 == 4);
}
static void log_quads(void) {
    settle();
    for (uint32_t i = 0; i < settled; ++i) {
        quad_log *q = &quads[side][logged++];
        if (logged >= 30000) abort();
        memcpy(q->at, GPTR(MEM32(0x6D9760) + 12 * (base + 4 * i)), 48);
        memcpy(q->uv, GPTR(MEM32(0x6D97B0) + 8 * (MEM32(0x6D97B8) - 4 * (settled - i))), 32);
        q->snow = marks[i];
    }
}
/* the native quad against the lifted one */
static const char *compare(const quad_log *l, const quad_log *n) {
    static const float part[3][4] = {{0, 0, 1, 1}, {6 / 256.f, 2 / 256.f, 150 / 256.f, 162 / 256.f}, {0, 0, 156 / 256.f, 172 / 256.f}};
    double a[3], b[3], size = 0, w = 0, h = 0, far = l->at[0][2];         /* as in a trace of the game: positive in front of the eye */
    int kind = 0, ok = 0;
    if (l->snow != n->snow) return "state of a quad";
    for (int i = 0; i < 3; ++i) { a[i] = (double)l->at[1][i] - l->at[0][i]; b[i] = (double)l->at[3][i] - l->at[0][i]; w += a[i] * a[i]; h += b[i] * b[i]; }
    w = sqrt(w) / 2; h = sqrt(h) / 2; size = (w < h ? w : h) / far;
    if (l->snow && far > 0 && !(size != size)) kind = size >= 90 / 600. ? 1 : size >= 45 / 600. ? 2 : 0;
    for (int k = 0; k < 3; ++k) {       /* at a limit either side is right */
        double limit = k == 1 ? 90 / 600. : 45 / 600.;
        if (k != kind && !(l->snow && far > 0 && (fabs(size - limit) < 1e-3 || fabs(size - 90 / 600.) < 1e-3))) continue;
        const float *p = part[k];
        int same = 1;
        for (int c = 0; c < 4; ++c) {
            double u = c == 1 || c == 2 ? p[2] : p[0], v = c >= 2 ? p[3] : p[1];
            if (k == 0) { same &= !memcmp(l->uv[c], n->uv[c], 8); for (int i = 0; i < 3; ++i) same &= l->at[c][i] != l->at[c][i] ? n->at[c][i] != n->at[c][i] : bits_of(l->at[c][i]) == bits_of(n->at[c][i]); continue; }
            same &= n->uv[c][0] == u && n->uv[c][1] == v;
            for (int i = 0; i < 3; ++i) {
                double want = l->at[0][i] + a[i] * u + b[i] * v, room = 4e-7 * (fabs(l->at[0][i]) + fabs(l->at[1][i]) + fabs(l->at[2][i]) + fabs(l->at[3][i]) + 2 * w + 2 * h) + 1e-30;
                same &= fabs(want - n->at[c][i]) <= room;
            }
        }
        if (same) { ok = 1; kind = k; break; }
    }
    if (l->snow) ++cut_quads[kind]; else ++other_quads;
    return ok ? NULL : l->snow ? "a cut quad" : "a quad";
}
void sub_00408F9E(void);
void sub_00408F9E__lifted(void);
static uint32_t entries[60000][12], called, salt, state;
static uint32_t dice(uint32_t n) { state = state * 1664525u + 1013904223u; return (state >> 10) % n; }
static uint32_t mixed(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u + (h >> 15); }
static const uint32_t AT[] = {0x877C518, 0x877D2E0, 0x6DC9A4, 0x6DC9A8, 0x6DC9AC, 0x6DC88C, 0x877C55C, 0x6D9748, 0x6D9758, 0x6D9768, 0x6D9778, 0x6D9788,
                             0x6D9798, 0x6D97A8, 0x6D97B8, 0x6D97C8, 0x6D97D8, 0x6D97E8, 0x6DCB00, 0x6DCBAC, 0x6DCBB0, 0x877C57C, 0x6D9744, 0x6D9754, 0x6D9764, 0x6D9784, 0x6D97B4};
static uint32_t globals(void) {
    uint32_t h = MEM8(0x6DCB53);
    for (unsigned i = 0; i < sizeof AT / 4; ++i) h = mixed(h, MEM32(AT[i]));
    for (int i = 0; i < 8; ++i) h = mixed(h, MEM32(0x87E1998u + 4 * i));
    for (int i = 0; i < 96; ++i) h = mixed(h, MEM32(0xB85DE8u + 4 * i));
    return h;
}
/* Both passes start from the same globals: 0 keeps them, 1 puts them back. */
static void globals_kept(int back) {
    static uint32_t held[sizeof AT / 4 + 96];
    for (unsigned i = 0; i < sizeof held / 4; ++i) {
        uint32_t at = i < sizeof AT / 4 ? AT[i] : 0xB85DE8u + 4 * (i - sizeof AT / 4);
        if (back) MEM32(at) = held[i]; else held[i] = MEM32(at);
    }
}
static void note(uint32_t id, int self, int arguments) {
    if (called >= 60000) abort();
    uint32_t *e = entries[called++];
    memset(e, 0, 48);
    e[0] = id; e[1] = g_esp; e[2] = self ? g_ecx : 0; e[3] = globals();
    for (int i = 0; i < arguments; ++i) e[4 + i] = MEM32(g_esp + 4 + 4 * i);
    g_ecx = dice(1u << 20); g_edx = dice(1u << 20); g_eax = dice(1u << 20);
}
/* The counters jump to test the limits: what lies before them was never written. */
static void skipped(void) {
    static const uint32_t at[5] = {0x6D9740, 0x6D9750, 0x6D9760, 0x6D9780, 0x6D97B0}, size[5] = {4, 4, 12, 12, 8};
    for (int k = 0; k < 5; ++k) {
        uint32_t count = MEM32(at[k] + 8), from = count > 400 ? count - 400 : 0;
        for (uint32_t i = from * size[k]; i < count * size[k]; i += 4) MEM32(MEM32(at[k]) + i) = 0;
    }
}
#define PLAYED(name, self, arguments, pops, action) void name(void) { note(__COUNTER__, self, arguments); action; g_esp += 4 + 4 * (pops); }
PLAYED(sub_00405925, 1, 1, 1, fp_push((float)dice(1000) * 0.001f); ++MEM32(entries[called - 1][2] + 32); entries[called - 1][5] = MEM32(entries[called - 1][2] + 32))
PLAYED(sub_0040616D, 1, 2, 2, )
PLAYED(sub_00404C41, 0, 0, 0, )
PLAYED(sub_0040B2D5, 1, 0, 0, )
PLAYED(sub_00407CE8, 1, 1, 1, g_eax = dice(4) ? dice(6) : -1)
PLAYED(sub_004063ED, 1, 0, 0, )
PLAYED(sub_00405DD0, 1, 0, 0, )
PLAYED(sub_00409DEF, 0, 3, 0, settle(); uint32_t given = entries[called - 1][5]; if (dice(3) == 0) MEM32(0x6DC824) = dice(5); look(given); MEM32(0x6DCAE8) = dice(4) ? 0 : dice(8); MEM32(0x6DC88C) = dice(3); MEM32(0x8826B50) = bits_of(dice(100) * 0.01f);
       MEM32(0x6DC828) = dice(99); MEM32(0x6DC82C) = dice(99); MEM32(0x6DC830) = dice(99))
PLAYED(sub_004040B1, 1, 1, 1, g_eax = (entries[called - 1][4] & 1 && entries[called - 1][4] < 65) || (entries[called - 1][4] == 64 ? salt & 1 : dice(2)) ? SHADERS + 16 * dice(8) : 0)
PLAYED(sub_00407BE4, 1, 1, 1, )
PLAYED(sub_00406FA0, 0, 7, 0, )
PLAYED(sub_00409DBD, 0, 3, 0, )
PLAYED(sub_0040B40B, 0, 2, 0, )
PLAYED(sub_0060E4A0, 0, 0, 0, double x = fp_pop(); entries[called - 1][4] = bits_of((float)x); g_eax = (uint32_t)(int64_t)x)
PLAYED(sub_0040A010, 1, 0, 0, uint32_t n = salt % 5 == 0 ? 31996 - 4 * dice(12) : salt % 5 == 1 ? 63900 / 4 : 0;
       for (uint32_t at = 0x6D9748; at <= 0x6D97E8; at += 16) MEM32(at) = 0; MEM32(0x6D9768) = n; MEM32(0x6D9748) = salt % 5 == 1 ? 95872 - 6 * dice(12) : n; skipped(); base = n; settled = 0)
PLAYED(sub_0040B442, 1, 2, 2, MEM32(entries[called - 1][2] + 4) = entries[called - 1][4])
PLAYED(sub_004068F2, 1, 2, 2, MEM32(entries[called - 1][2] + 4) = entries[called - 1][4])
PLAYED(sub_00402D47, 1, 2, 2, MEM32(entries[called - 1][2] + 4) = entries[called - 1][4])
PLAYED(method24, 1, 2, 2, )
PLAYED(method28, 1, 1, 1, )
PLAYED(method2C, 1, 0, 0, )
PLAYED(method30, 1, 0, 0, )
PLAYED(method34, 1, 1, 1, )
static uint32_t stream(uint32_t at, uint32_t size) {
    uint32_t count = MEM32(at + 8), from = count > 400 ? count - 400 : 0, h = count;
    for (uint32_t i = from * size; i < count * size; i += 4) {
        uint32_t v = MEM32(MEM32(at) + i);
        h = mixed(h, size == 12 && (v & 0x7FFFFFFF) > 0x7F800000u ? 0x7FC00000u : v);         /* a NaN is a NaN: its sign draws nothing */
    }
    return h;
}
void sub_00405F8D(void) {
    note(__COUNTER__, 0, 3);
    log_quads();
    base = settled = 0;
    entries[called - 1][7] = stream(0x6D9740, 4); entries[called - 1][8] = stream(0x6D9750, 4); entries[called - 1][9] = MEM32(0x6D9768);
    entries[called - 1][10] = stream(0x6D9780, 12); entries[called - 1][11] = MEM32(0x6D97B8);
    g_esp += 4;
}
void sub_00407653(void) { g_esp += 20; }
void sub_0060E280(void) { g_st[0] = crt_trig_ready(g_st[0]) ? crt_cosine(g_st[0]) : cos(g_st[0]); g_esp += 4; }
void sub_0060E3B0(void) { g_st[0] = crt_trig_ready(g_st[0]) ? crt_sine(g_st[0]) : sin(g_st[0]); g_esp += 4; }
static recomp_func_t resolve(uint32_t va) {
    return va == 0x7F0024 ? method24 : va == 0x7F0028 ? method28 : va == 0x7F002C ? method2C : va == 0x7F0030 ? method30 : va == 0x7F0034 ? method34 : NULL;
}
static void put(uint32_t at, float f) { MEM32(at) = bits_of(f); }
static float F32_(uint32_t at) { return *(float *)GPTR(at); }
static void streams(void) {
    static const uint32_t at[5] = {0x6D9740, 0x6D9750, 0x6D9760, 0x6D9780, 0x6D97B0}, base[5] = {0x1000000, 0x1100000, 0x1200000, 0x1300000, 0x1400000};
    for (int i = 0; i < 5; ++i) { MEM32(at[i]) = base[i]; MEM32(at[i] + 4) = salt % 3 ? 96100 : salt % 5 ? 4 + (salt >> 8) % 40 : 31950 + (salt >> 8) % 90; MEM32(at[i] + 8) = 0; }
}
static void world(int cost, unsigned odd) {
    uint32_t kinds = cost ? 1 : below(5), records = 0;
    for (int i = 0; i < 8; ++i) put(0x87E1998u + 4 * i, (float)below(3));
    MEM32(0x877E0A4u) = 0; MEM32(0x877D0A4u) = 1; MEM32(0x877D0A8u) = 2; MEM32(0x877E0D8u) = 3;
    put(0x87E1998u, cost || below(20) ? 0 : 1);
    MEM32(0x8FAAB4u) = kinds; MEM32(0x8FAAB8u) = cost || below(12) ? rnd() | 0x60 : rnd(); MEM32(0x8FAABCu) = below(6) ? 0 : 2;
    MEM32(TEXT) = MATERIALS; MEM32(0x1BC0E7Cu) = OBJECTS; MEM32(0x4AD1460u) = LIGHTS; MEM32(0x1BB1FC0u) = 1 + below(7);
    MEM32(0x6DCAE4u) = cost || below(5) ? 0 : 1 + below(7); MEM32(0x6DCAE8u) = 0; MEM32(0x6D972Cu) = below(2) ? 10 : 3;
    for (int i = 0; i < 0x500; i += 4) put(LIGHTS + 1156 * (i / 0x100) + 0x64 + i % 12, coordinate(0));
    for (int i = 0; i < 12; i += 4) put(0x6D69E0u + i, coordinate(0));
    for (int i = 0; i < 64; i += 4) MEM32(0xB85D68u + i) = rnd();
    MEM32(0x1BB2068u) = rnd(); MEM32(0x877C55Cu) = rnd(); put(0x877C57Cu, 3.5f); MEM32(0x6DC890u) = 0x170000;
    MEM32(0x6BA24Cu) = TEXTURES; turn = below(20);
    for (uint32_t i = 0; i < 8; ++i) {
        uint32_t m = MATERIALS + 716 * i, s = STEPS + 0x200 * i, n = below(5);
        MEM32(m + 0x298) = (cost || below(8) ? 0x40 : 0) | (below(8) ? 0 : 2) | (cost || below(8) ? 0 : 0x10) | (below(2) ? 0x40000 : 0) | (below(4) ? 0x20 : 0);
        MEM32(m + 0x29C) = cost || below(2) ? 0x400 : 0; MEM32(m + 0x294) = n; MEM32(m + 0x2C4) = s;
        MEM32(m + 0x2C0) = SHADERS + 0x1000 + 0x80 * i;
        MEM32(SHADERS + 0x1000 + 0x80 * i + 0x44) = cost || below(12) ? SHADERS + 16 * i : 0;
        MEM32(SHADERS + 16 * i) = TABLE;
        for (uint32_t k = 0; k < n; ++k) { MEM32(s + 48 * k) = below(3) ? 58 : 7; put(s + 48 * k + 12, coordinate(0)); MEM32(s + 48 * k + 16) = below(3) ? bits_of(coordinate(0)) : below(4) ? 0 : 0x7FC00000u; }
        MEM32(OBJECTS + 0x114 * i + 0xA8) = below(4);
        static const char *const names[4] = {"particle_snowyhaze", "Particle_SnowStorm", "particle_plankton", "particle_snowstorm2"};
        strcpy((char *)GPTR(m), names[(i + turn) % 4]);
        static const char *const files[5] = {"gfx\\snow\\snowflakes01.tga", "gfx\\snow\\snowFlakes01.tga", "gfx\\snow\\snowyhaze01.tga", "gfx\\snow\\snowflakes0", "Data\\Textures\\gfx\\snow\\snowflakes01.tga"};
        if (i < 5) strcpy((char *)GPTR(TEXTURES + 272 * i), files[(i + turn) % 5]);
    }
    for (int i = 0x24; i <= 0x34; i += 4) MEM32(TABLE + i) = 0x7F0000 + i;
    for (uint32_t k = 0; k < kinds; ++k) {
        uint32_t kind = 3 * k + 1, n = cost ? 20 : below(6) ? 1 + below(14) : 1;
        MEM32(0x8FAAC0u + 4 * k) = kind; MEM32(0x8FBAC0u + 4 * kind) = records; MEM32(0x8FB2C0u + 4 * kind) = cost || below(30) ? n : 0;
        for (uint32_t i = 0; i < n; ++i, ++records) {
            uint32_t r = 0x91F2E4u + 0x34 * (records * 7 % 100);
            MEM32(0x8FF2E4u + 4 * records) = records * 7 % 100;
            for (int j = 0; j < 5; ++j) put(r + 4 * j, coordinate(odd));
            if (below(3)) { float far = 1 + (float)below(4000) * 0.25f; put(r + 8, below(9) ? -far : far); put(r + 12, far * 0.001f * (float)below(500)); put(r + 16, below(4) ? F32_(r + 12) : far * 0.001f * (float)below(500)); }
            MEM32(r + 0x14) = rnd(); MEM32(r + 0x18) = rnd(); MEM32(r + 0x1C) = (rnd() << 16) | below(8);
            put(r + 0x20, below(5) ? coordinate(odd) * 0.1f : below(2) ? 0.0f : 0.001f);
            MEM32(r + 0x24) = rnd(); MEM32(r + 0x28) = rnd() >> below(30); MEM32(r + 0x2C) = below(8);
        }
    }
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, total = 0, longest = 0, before[8], start[12], drawn = 0;
    static __typeof__(entries) want;
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    MEM32(0x88633E4u) = 1;
    nc_resolver = resolve;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t want_called, want_globals, seed = rnd(), first = 0;
        static const uint32_t kept[12] = {0x877C518, 0x877D2E0, 0x6DC824, 0x6DC88C, 0x877C55C, 0x6DCAE8, 0x877C57C, 0x8826B50, 0x6DC828, 0x6DC82C, 0x6DC830, 0x6DCB53};
        world(cost, c % 4 ? 0 : 60);
        salt = cost ? 3 * 5 * 7 + 1 : rnd() >> 4;
        if (cost) while (salt % 3 == 0 || salt % 5 < 2) ++salt;
        g_eax = rnd(); g_ecx = rnd(); g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; MEM32(SP + 4) = below(3) ? 0 : 0x40 | below(3) << 5; MEM32(SP + 8) = below(4) ? 0 : 2;
        if (cost) MEM32(SP + 4) = MEM32(SP + 8) = 0;
        nc_save(&in);
        for (int i = 0; i < 8; ++i) before[i] = MEM32(0x87E1998u + 4 * i);
        for (int i = 0; i < 12; ++i) start[i] = MEM32(kept[i]);
        streams(); globals_kept(0); state = seed; called = 0; side = logged = base = settled = 0; snow_now = 0; cryo_snow_cut = !cost && c & 1;
        cut_cases += cryo_snow_cut;
        if (cost) BEGIN(0);
        sub_00408F9E__lifted();
        if (cost) END(0);
        nc_save(&a);
        uint32_t want_logged = logged;
        want_called = called; memcpy(want, entries, called * sizeof *entries); want_globals = globals();
        for (int i = 0; i < 8; ++i) MEM32(0x87E1998u + 4 * i) = before[i];
        for (int i = 0; i < 12; ++i) MEM32(kept[i]) = start[i];
        nc_load(&in);
        streams(); globals_kept(1); state = seed; called = 0; side = 1; logged = base = settled = 0; snow_now = 0;
        MEM32(SP) = 0xDEAD0000u;
        if (cost) BEGIN(1);
        sub_00408F9E();
        if (cost) END(1);
        nc_save(&b);
        a.eax = b.eax = 0;
        why = nc_differs(&a, &b);
        if (called != want_called) why = "number of calls";
        else if (memcmp(want, entries, called * sizeof *entries)) why = "calls";
        else if (globals() != want_globals) why = "globals";
        else if (logged != want_logged) why = "number of quads";
        else for (uint32_t i = 0; i < logged && !why; ++i) { if (!cryo_snow_cut) quads[0][i].snow = quads[1][i].snow = 0; why = compare(&quads[0][i], &quads[1][i]); }
        total += called; if (called > longest) longest = called;
        drawn += called > 20;
        if (why && ++bad < 6) {
            while (first < called && first < want_called && !memcmp(want[first], entries[first], 48)) ++first;
            printf("case %u: %s (%u calls, lifted %u), first at %u\n", c, why, called, want_called, first);
            for (int i = 0; i < 12; ++i) printf("  %x/%x", want[first][i], entries[first][i]);
            printf("\n");
        }
    }
    printf("%u passes, %u that draw, %u calls, %u in the longest, %u mismatches\n", cases, drawn, total, longest, bad);
    if (!cost) printf("%u passes with the cut: snowflake quads %u whole, %u for level 2, %u for level 3; %u other quads in all passes\n", cut_cases, cut_quads[0], cut_quads[1], cut_quads[2], other_quads);
    return bad != 0;
}
"""


def check_picture():
    """The alpha of the game's texture and of its mip levels (a box, and a wider filter without rounding): how far a texel reaches with bilinear filtering."""
    import numpy as np
    from PIL import Image
    path = Path("C:/Games/Cryostasis/Data/Textures/gfx/snow/snowflakes01.tga")
    level = np.asarray(Image.open(path).convert("RGBA"))[..., 3].astype(float)
    assert level.shape == (256, 256)
    wide = [1 / 8, 3 / 8, 3 / 8, 1 / 8]
    for kind in ("box", "wide"):
        m = level
        for number in range(4):
            y, x = np.nonzero(m)
            t = 256 // len(m)
            left, top, right, bottom = (6, 2, 150, 162) if number < 3 else (0, 0, 156, 172)
            reach = [(x.min() - .5) * t, (y.min() - .5) * t, (x.max() + 1.5) * t, (y.max() + 1.5) * t]
            assert max(reach[0], 0) >= left and max(reach[1], 0) >= top and reach[2] <= right and reach[3] <= bottom, (kind, number, reach)
            for axis in (0, 1):
                weights = wide if kind == "wide" else [0, .5, .5, 0]
                m = sum(np.roll(m, 1 - i, axis) * w for i, w in enumerate(weights))
                m = m[::2] if axis == 0 else m[:, ::2]
    print("snowflakes01.tga: levels 0 to 2 inside of the first part, level 3 inside of the second")

if __name__ == "__main__":
    check_picture()
    run("particle_quads", HARNESS, NAMES, ["particle_quads.c"], ["pass with 20 particles"], cases=2000, cost_cases=100,
        plain=["sub_0040B83E", "sub_004054ED", "sub_00401B1D", "sub_004044C6", "sub_00408FE9", "sub_00405560", "sub_004039D6", "sub_0040B145"])
