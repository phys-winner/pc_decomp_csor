"""android/native/sphere_field.c (0x538290) against the lifted body with a plain _CIsqrt that counts NaNs, on aarch64.
Compared: al, the strength and the direction, every byte of the field, esp, the callee-saved registers and the x87 stack. The rest of eax, ecx
and edx are not compared: the function is only called through the vtable, by compiler code that keeps nothing in them."""
from native_case import run

NAMES = ["sub_00538290"]
HARNESS = r"""
#include <math.h>
#define FIELD 0x20000000u
#define PLACE (FIELD + 0x100u)
#define STRENGTH (FIELD + 0x200u)
#define DIRECTION (FIELD + 0x300u)
#define SIZE 0x400u
#define SP 0x90000u
void sub_00538290(void);
void sub_00538290__lifted(void);
static uint32_t reports;
void sub_0060E030(void) { reports += g_st[0] != g_st[0]; g_st[0] = sqrt(g_st[0]); g_esp += 4; }     /* _CIsqrt; a NaN is reported to the CRT */
static float some(int odd) { return below(12) ? coordinate(odd) : below(2) ? 0.0f : -0.0f; }
int main(int argc, char **argv) {
    uint32_t cases = (uint32_t)atoi(argv[2]), bad = 0, nans = 0, in_reach = 0, full = 0;
    static uint8_t before[SIZE], want[SIZE];
    int cost = atoi(argv[3]) == 99;
    nc_map();
    nc_image(argv[1]);
    for (int i = 0; i < atoi(argv[3]) * 7; ++i) rnd();
    for (uint32_t c = 0; c < cases; ++c) {
        nc_regs in, a, b;
        const char *why;
        const int odd = cost ? 0 : below(3) ? 0 : 60;
        for (uint32_t i = 0; i < SIZE; i += 4) MEM32(FIELD + i) = bits_of(some(odd));
        float reach = 0;
        for (int i = 0; i < 3; ++i) { float d = MEMF(PLACE + 4 * i) - MEMF(FIELD + 4 + 4 * i); reach += d * d; }
        reach = sqrtf(reach);
        if (below(8)) MEMF(FIELD + 0x20) = reach * (float)(1 + below(80)) * 0.125f;      /* near, at the eighth and exactly at the edge */
        MEM8(FIELD + 0x24) = below(3) ? 0 : 1 + below(255);
        g_eax = rnd(); g_ecx = FIELD; g_edx = rnd(); g_ebx = rnd(); g_esi = rnd(); g_edi = rnd(); g_ebp = rnd(); g_esp = SP; g_fp_top = 0;
        uint32_t nan[2];
        const uint32_t arguments[5] = {0xDEAD0000u, PLACE, STRENGTH, DIRECTION, bits_of(below(2) ? 0.0f : some(odd))};
        memcpy(GPTR(SP), arguments, 20);
        nc_save(&in);
        memcpy(before, GPTR(FIELD), SIZE);
        reports = 0;
        if (cost) BEGIN(0);
        sub_00538290__lifted();
        if (cost) END(0);
        nc_save(&a); nan[0] = reports; reports = 0;
        memcpy(want, GPTR(FIELD), SIZE); memcpy(GPTR(FIELD), before, SIZE);
        nc_load(&in);
        memcpy(GPTR(SP), arguments, 20);
        if (cost) BEGIN(1);
        sub_00538290();
        if (cost) END(1);
        nc_save(&b); nan[1] = reports;
        a.eax &= 0xFF; b.eax &= 0xFF; a.ecx = b.ecx = a.edx = b.edx = 0;
        in_reach += a.eax; full += a.eax && MEM32(STRENGTH) == MEM32(FIELD + 0x18);
        why = nc_differs(&a, &b);
        if (nan[0] != nan[1]) why = "a NaN reported";
        nans += nan[0];
        for (uint32_t i = 0; i < SIZE && !why; i += 4) { uint32_t w; memcpy(&w, want + i, 4); if (!same_float(w, MEM32(FIELD + i))) { why = "memory"; printf("at +%x: %x, lifted %x\n", i, MEM32(FIELD + i), w); } }
        if (why && ++bad < 9) printf("case %u: %s\n", c, why);
    }
    printf("%u cases, %u within reach, %u of them with the full strength, %u NaN, %u mismatches\n", cases, in_reach, full, nans, bad);
    return bad != 0;
}
"""

if __name__ == "__main__":
    run("sphere_field", HARNESS, NAMES, ["sphere_field.c"], ["one sphere"], cases=60000, cost_cases=400)
