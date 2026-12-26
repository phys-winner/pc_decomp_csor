"""android/native/state_objects.c (0x448CA0, 0x4490C0) against the lifted bodies with their callees, aarch64 under qemu.

A device lives through many calls: descriptions change, new ones are created (now and then in vain), the arrays move or are emptied.
The native keeps what it learned from call to call. Compared after each call: the log of the device functions with the stack pointer
and the arguments, the device, the arrays, eax, esp, the callee-saved registers and the x87 stack."""
from native_case import run

NAMES = ["sub_0040A664", "sub_00406956"]
HARNESS = r"""
#define DEVICE 0x100000u
#define ARRAYS 0x110000u
#define AREA 0x80000u
#define CONTEXT 0x102000u
#define TABLE 0x102100u
#define SP 0x90000u
void sub_0040A664(void);
void sub_0040A664__lifted(void);
void sub_00406956(void);
void sub_00406956__lifted(void);
static uint32_t calls[64][8], called, salt, serial;
static int cost;
static void log_call(uint32_t which, int arguments) {
    uint32_t *c = calls[called++ % 64];
    if (cost) { g_esp += 4 + 4 * arguments; return; }
    memset(c, 0, 32);
    c[0] = which; c[1] = g_esp;
    for (int i = 0; i < arguments; ++i) c[2 + i] = MEM32(g_esp + 4 + 4 * i);
}
static void done(int arguments) { g_eax = salt ^ called; g_ecx = salt; g_edx = salt * 3; g_esp += 4 + 4 * arguments; }
static void set3(void) { log_call(3, 3); if (!cost) done(3); }
static void set4(void) { log_call(4, 4); if (!cost) done(4); }
static void set2(void) { log_call(2, 2); if (!cost) done(2); }
static void draw5(void) { log_call(5, 5); if (!cost) done(5); }
static void draw6(void) { log_call(6, 6); if (!cost) done(6); }
static void create(void) {
    uint32_t out = MEM32(g_esp + 12);
    log_call(9, 3);
    MEM32(out) = !cost && (salt + called) % 11 == 0 ? 0 : 0x500000u + 16 * (serial + called);
    if (!cost) done(3);
}
void sub_0040AB8C(void) {                                     /* does nothing without one of its three marks */
    if (MEM8(DEVICE + 0x17C) | MEM8(DEVICE + 0x184) | MEM8(DEVICE + 0x190)) log_call(7, 0);
    MEM8(DEVICE + 0x17C) = MEM8(DEVICE + 0x184) = MEM8(DEVICE + 0x190) = 0; done(0); }
static recomp_func_t resolve(uint32_t va) {
    switch (va - 0x22220000u) {
    case 0x68: case 0x24: return set3;
    case 0x64: case 0x20: return set4;
    case 0x74: return set2;
    case 0x3C: return draw5;
    case 0x38: return draw6;
    case 0x14C: case 0x150: case 0x154: case 0x158: return create;
    }
    return NULL;
}
static const struct { uint32_t descriptions, objects, key, size, slots; } kinds[4] = {
    {0x4A4, 0x4E4, 0x440, 52, 1}, {0x474, 0x4B4, 0x234, 68, 1}, {0x494, 0x4D4, 0x278, 40, 1}, {0x484, 0x4C4, 0x2A0, 52, 8}};
static uint32_t choices[4][12][17];
static void place(int empty) {
    for (int k = 0; k < 4; ++k) {
        uint32_t list = DEVICE + kinds[k].descriptions, objects = DEVICE + kinds[k].objects, at = ARRAYS + 0x10000 * k + 0x2000 * below(2), n = empty ? 0 : MEM32(list + 8);
        if (n) { memmove(GPTR(at), GPTR(MEM32(list)), n * kinds[k].size); memmove(GPTR(at + 0x8000), GPTR(MEM32(objects)), n * 4); }
        MEM32(list) = at; MEM32(list + 4) = 0x1000; MEM32(list + 8) = n;
        MEM32(objects) = at + 0x8000; MEM32(objects + 4) = 0x1000; MEM32(objects + 8) = n;
    }
}
static void choose(int k, int slot, int which) { memcpy(GPTR(DEVICE + kinds[k].key + slot * kinds[k].size), choices[k][which], kinds[k].size); }
static void change(void) {
    uint32_t what = below(100);
    if (cost) { if (what < 60) choose(3, below(8), below(8)); if (what < 30) choose(below(3), 0, below(6)); return; }
    if (what == 0) place(1);
    else if (what == 1) place(0);
    for (int i = below(4); i > 0; --i) { int k = below(4); choose(k, below(kinds[k].slots), below(12)); }
    if (below(60) == 0) { int k = below(4); choices[k][below(12)][below(kinds[k].size / 4)] ^= 1u << below(32); }
    if (below(20) == 0) MEM32(DEVICE + 0x4F4 + 4 * below(3)) = 0;
    MEM32(DEVICE + 0x178) = CONTEXT + 0x800; MEM32(CONTEXT + 0x830) = below(2);
    MEM32(DEVICE + 0x180) = below(2); MEM32(DEVICE + 0x230) = below(3) ? 0 : below(100); MEM32(DEVICE + 0x164) = below(6);
    MEM8(DEVICE + 0x17C) = below(5) == 0; MEM8(DEVICE + 0x184) = below(5) == 0; MEM8(DEVICE + 0x190) = below(5) == 0;
}
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, total = 0;
    static uint8_t before[AREA], want[AREA];
    static uint32_t want_calls[64][8];
    cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    nc_resolver = resolve;
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (int i = 0; i < 0x400; ++i) MEM32(DEVICE + 4 * i) = rnd();
    for (int i = 0; i < 0x80; ++i) MEM32(TABLE + 4 * i) = 0x22220000u + 4 * i;
    MEM32(CONTEXT) = TABLE; MEM32(DEVICE + 0x210) = CONTEXT;
    MEM32(DEVICE + 0x178) = CONTEXT + 0x800;
    if (cost) { MEM32(DEVICE + 0x180) = 1; MEM32(DEVICE + 0x230) = 0; MEM32(DEVICE + 0x164) = 0; MEM8(DEVICE + 0x17C) = MEM8(DEVICE + 0x184) = MEM8(DEVICE + 0x190) = 0; }
    for (int k = 0; k < 4; ++k) for (int i = 0; i < 12; ++i) for (int w = 0; w < 17; ++w) choices[k][i][w] = i && below(5) ? choices[k][below(i)][w] : rnd();
    place(1);
    for (int k = 0; k < 4; ++k) for (int i = 0; i < kinds[k].slots; ++i) choose(k, i, 0);
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        uint32_t want_called, k = cost ? c >= 100 && below(2) : below(3) == 0;
        change();
        salt = rnd(); serial = c;
        g_eax = rnd(); g_ecx = DEVICE; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        MEM32(SP) = 0xDEAD0000u; for (int i = 1; i < 6; ++i) MEM32(SP + 4 * i) = below(5000);
        nc_save(&in);
        memcpy(before, GPTR(DEVICE), AREA);
        called = 0;
        if (k == 0) { if (cost && c >= 100) BEGIN(0); sub_0040A664__lifted(); if (cost && c >= 100) END(0); }
        else { if (cost) BEGIN(2); sub_00406956__lifted(); if (cost) END(2); }
        nc_save(&a);
        want_called = called; memcpy(want_calls, calls, sizeof calls);
        memcpy(want, GPTR(DEVICE), AREA);
        memcpy(GPTR(DEVICE), before, AREA);
        nc_load(&in);
        memset(calls, 0, sizeof calls); called = 0;
        if (k == 0) { if (cost && c >= 100) BEGIN(1); sub_0040A664(); if (cost && c >= 100) END(1); }
        else { if (cost) BEGIN(3); sub_00406956(); if (cost) END(3); }
        nc_save(&b);
        why = nc_differs(&a, &b);
        if (memcmp(want, GPTR(DEVICE), AREA)) why = "device";
        if (called != want_called) why = "number of device calls";
        else if (memcmp(calls, want_calls, (called < 64 ? called : 64) * 32)) why = "device calls";
        memset(calls, 0, sizeof calls);
        total += called;
        if (why && ++bad < 9) printf("call %u, function %u: %s (%u calls, lifted %u)\n", c, k, why, called, want_called);
        if (MEM32(DEVICE + 0x474 + 8) > 200) { place(1); MEM32(DEVICE + 0x474 + 8) = MEM32(DEVICE + 0x4B4 + 8) = 0; }
    }
    printf("%u calls, %u device functions, %u mismatches\n", cases, total, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("state_objects", HARNESS, NAMES, ["state_objects.c"], ["states of a draw", "draw call"], cases=100000, cost_cases=1000,
        plain=["sub_00407464", "sub_0040AFC4", "sub_00403FB2", "sub_00402B9E", "sub_00402031", "sub_00402D97", "sub_00409F70", "sub_00404052", "sub_0040AC0E",
               "sub_004049DA", "sub_0040900C", "sub_00409052", "sub_00408D41"])
