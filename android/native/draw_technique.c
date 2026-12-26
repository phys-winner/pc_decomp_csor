/* 0x471710 (thunk 0x4012CB) cdecl (draw, number): the technique of an effect that fits the pass in hand is made the current one; al: found.
 * Asked for every draw of a scene, up to a dozen calls for one decision. effect: [[draw + 0x2C0] + 0x44 + 4 * number], a technique per kind of pass
 * at +4 to +0x28, read from the file when +0xAC is set (0x40BBC7 does it); the effect's virtual +0xC takes one. Without one the name of what
 * is missing goes to 0x6DE038. */
#include "engine_math.h"
#include <string.h>

void sub_004012CB__lifted(void);
void sub_00405B50(void);
void sub_0040BBC7(void);

/* RECOMP_CALL and RECOMP_ICALL publish these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { PASS = 0x6BAFD0, LIGHTS = 0x6BAF08, MISSING = 0x6DE038 };

/* 0x44EEB0 and nine more like it */
static int takes(uint32_t effect, uint32_t field, uint32_t S)
{
    g_esp = S - 0x10;
    if (!MEM8(effect + 0xAC)) {
        g_ecx = effect;
        RECOMP_CALL(sub_0040BBC7);
    }
    uint32_t technique = MEM32(effect + field);
    if (!technique) return 0;
    __builtin_prefetch(GPTR(technique));                    /* 0x4499A0 begins with it soon, and nothing looks at it before that */
    PUSH32(g_esp, technique);
    g_ecx = effect;
    RECOMP_ICALL(MEM32(MEM32(effect) + 0x0C));
    return LO8(g_eax) != 0;
}

static int choose(uint32_t S)
{
    static const struct { uint32_t pass, field, name, size; } special[] = {
        {0x300, 0x18, 0x67F488, 54}, {0x10000, 0x20, 0x67F458, 38}, {0x20000, 0x24, 0x67F430, 34}, {0x40000, 0x28, 0x67F400, 38},
    };
    uint32_t draw = MEM32(S + 4), effect = MEM32(MEM32(draw + 0x2C0) + 4 * MEM32(S + 8) + 0x44), pass = MEM32(PASS), name, size;
    MEM8(MISSING) = 0;
    if (__builtin_expect(pass & 0x70300, 0)) {
        for (int i = 0; ; ++i) if (pass & special[i].pass) {
            if (takes(effect, special[i].field, S)) return 1;
            memcpy(GPTR(MISSING), GPTR(special[i].name), special[i].size);
            return 0;
        }
    }
    if (MEM32(0x6D9734) == 1) {                             /* 0x46F2D0 looks at more, but says no without this */
        g_esp = S - 8;
        RECOMP_CALL(sub_00405B50);
        if (g_eax == 1 && takes(effect, 0x1C, S)) return 1;
    }
    if (takes(effect, 0x14, S)) return 1;
    pass = MEM8(PASS);
    if (pass & 5) {
        if (MEM32(draw + 0x29C) & 0x100) name = 0x67F3BC, size = 55;
        else if (takes(effect, 0x10, S)) return 1;
        else name = 0x67F37C, size = 53;
    } else if (pass & 2) {
        uint32_t light = MEM32(LIGHTS + 0x0C) + 0x108 * MEM32(LIGHTS + 0xCC);
        if (MEM8(light + 0x8C) & 1) {
            if (takes(effect, 0x0C, S)) return 1;
            name = 0x67F350, size = 35;
        } else if (MEM8(light + 0x8C) & 4) {
            if (takes(effect, 8, S)) return 1;
            name = 0x67F324, size = 37;
        } else {
            if (takes(effect, 4, S)) return 1;
            name = 0x67F2FC, size = 31;
        }
    } else name = 0x67F2D8, size = 29;
    memcpy(GPTR(MISSING), GPTR(name), size);
    return 0;
}

void sub_004012CB(void)
{
    if (!cryo_native_on(0x004012CBu)) { sub_004012CB__lifted(); return; }
    uint32_t S = g_esp;
    g_eax = (uint32_t)choose(S);
    g_esp = S + 4;
}
