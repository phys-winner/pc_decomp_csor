/* Loops over the table of models (records of 0x1F8C bytes at [0x8782C24], number at 0x8782C2C) that find little to do.
 *   0x52BBB0 (own symbol) thiscall ()  the boxes of the player and of every model that lives go to 0x52B7B0 (box, kind, group)
 *   0x5722D0 (own symbol) thiscall ()  before a step of the physics: 0x553620 for the active models with flag 12, 0x564D40 moves those with
 *                                      flag 5, 0x582D30 / 0x58A8B0 watch the body in hand, and all bodies lose their mark 0x1000000
 *   0x5E2F40 (own symbol) thiscall (index)  a line against one model, called for all of them in a row (0x5E8090): the models that are not
 *                                      there, are in state 3 or have flag 12 clear are done here, the others go to the lifted body
 * Of a record they read: health +0x10, flags +0x17C, kind +0x164 (0x2E78 bytes at [0x8782C14], flags +0x2E68), state +0xC6C, place +0xC7C.
 * A record is two pages long, so nothing of the next one is ever in the cache: both ask for it ahead of time. Callers read no result. */
#include "engine_math.h"

void sub_0052BBB0__lifted(void);
void sub_005722D0__lifted(void);
void sub_005E2F40__lifted(void);
void sub_00406348(void);
void sub_0040353A(void);
void sub_00402AEF(void);
void sub_0040465B(void);
void sub_00404EA3(void);
void sub_0040623F(void);
void sub_00409D68(void);
void sub_00403EEA(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { MODEL = 0x1F8C, KIND = 0x2E78, PLACE = 0x564, BODY = 0xAC };
#define MODELS MEM32(0x8782C24u)
#define MODEL_COUNT ((int32_t)MEM32(0x8782C2Cu))
#define FLOATS(va) ((float *)GPTR(va))
#define NUMBER_OF_MODEL (*FLOATS(0x87E1998u + 4 * MEM32(0x877D0E0u)))

/* 0x54A790: the model is there, and not in a place that is switched off */
static inline int present(uint32_t model)
{
    uint32_t place = MEM32(model + 0xC7C);
    if ((int32_t)place >= 0 && MEM8(MEM32(0x76218C0u) + PLACE * place + 0x10D)) return 0;
    return (MEM32(model + 0xC6C) & ~2u) != 0;           /* 0 and 2 */
}

void sub_0052BBB0(void)
{
    if (!cryo_native_on(0x0052BBB0u)) { sub_0052BBB0__lifted(); return; }
    uint32_t S = g_esp, self = g_ecx, box = S - 0x18, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    if (*FLOATS(0x8781074u) > 0.0f) {
        g_esp = S - 0x24;
        PUSH32(g_esp, box);
        g_ecx = 0x8781000u;
        RECOMP_CALL(sub_00406348);
        g_esp = S - 0x24;
        PUSH32(g_esp, MEM32(0x8781070u));
        PUSH32(g_esp, 1);
        PUSH32(g_esp, box);
        g_ecx = self;
        RECOMP_CALL(sub_0040353A);
    }
    for (int32_t i = 0; i < MODEL_COUNT; ++i) {
        uint32_t model = MODELS + MODEL * (uint32_t)i;
        __builtin_prefetch(GPTR(model + 3 * MODEL + 0x10));
        __builtin_prefetch(GPTR(model + 2 * MODEL + 0xC7C));
        if (*FLOATS(model + 0x10) <= 0.0f || !present(model)) continue;
        if (MEM32(MEM32(0x8782C14u) + KIND * MEM32(model + 0x164) + 0x2E68) >> 4 & 1) continue;
        g_esp = S - 0x2C;
        PUSH32(g_esp, box);
        g_ecx = model;
        RECOMP_CALL(sub_00402AEF);
        NUMBER_OF_MODEL = (float)i;
        g_esp = S - 0x2C;
        PUSH32(g_esp, MEM32(model + 0xD24));
        PUSH32(g_esp, 4);
        PUSH32(g_esp, box);
        g_ecx = self;
        RECOMP_CALL(sub_0040353A);
    }
    NUMBER_OF_MODEL = -1.0f;
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 4;
}

void sub_005722D0(void)
{
    if (!cryo_native_on(0x005722D0u)) { sub_005722D0__lifted(); return; }
    uint32_t S = g_esp, B = S - 0x40, self = g_ecx, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    for (int32_t i = 0; i < MODEL_COUNT; ++i) {
        uint32_t model = MODELS + MODEL * (uint32_t)i;
        __builtin_prefetch(GPTR(model + 2 * MODEL + 0xC7C));
        __builtin_prefetch(GPTR(model + 2 * MODEL + 0x17C));
        if (!present(model) || !(MEM32(model + 0x17C) >> 12 & 1)) continue;
        g_esp = B;
        PUSH32(g_esp, 1);
        g_ecx = model;
        RECOMP_CALL(sub_0040465B);
    }
    for (int32_t i = 0; i < MODEL_COUNT; ++i) {
        uint32_t model = MODELS + MODEL * (uint32_t)i;
        __builtin_prefetch(GPTR(model + 3 * MODEL + 0x17C));
        if (!(MEM32(model + 0x17C) >> 5 & 1)) continue;
        for (int k = 0; k < 3; ++k) MEM32(B + 0x28 + 4 * k) = MEM32(model + 0x1DFC + 4 * k);
        g_esp = B;
        PUSH32(g_esp, B + 0x14);
        PUSH32(g_esp, B + 0x18);
        PUSH32(g_esp, B + 0x10);
        PUSH32(g_esp, B + 0x1C);
        PUSH32(g_esp, B + 0x28);
        PUSH32(g_esp, MEM32(model + 0x244));
        g_ecx = 0x87BE114u;
        RECOMP_CALL(sub_00404EA3);
        for (int k = 0; k < 3; ++k) FLOATS(model + 0x1DFC)[k] += FLOATS(B + 0x1C)[k];
        *FLOATS(model + 0x1E5C) += *FLOATS(B + 0x10);
        g_esp = B;
        g_ecx = model;
        RECOMP_CALL(sub_0040623F);
    }
    if (MEM8(0x87BA62Cu)) {
        g_esp = B;
        PUSH32(g_esp, MEM32(0x87BA628u));
        g_ecx = MEM32(0x87B8D7Cu);
        RECOMP_CALL(sub_00409D68);
        uint32_t body = g_eax;
        if (body) {
            float was[3], way[3];
            for (int k = 0; k < 3; ++k) was[k] = FLOATS(body + 0x7C)[k];
            g_esp = B;
            PUSH32(g_esp, B + 0x34);
            g_ecx = body;
            RECOMP_CALL(sub_00403EEA);
            for (int k = 0; k < 3; ++k) way[k] = FLOATS(g_eax)[k] - was[k];
            if ((float)(((double)way[0] * way[0] + (double)way[1] * way[1]) + (double)way[2] * way[2]) > 0.0f) MEM8(0x87BA62Cu) = 1;
        }
    }
    for (uint32_t i = 0; i < MEM32(MEM32(self + 4) + 0x1C); ++i) {
        uint32_t body = MEM32(MEM32(self + 4) + 0x14) + BODY * i;
        if (body) MEM32(body + 0x10) &= 0xFEFFFFFFu;
    }
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 4;
}

void sub_005E2F40(void)
{
    if (!cryo_native_on(0x005E2F40u)) { sub_005E2F40__lifted(); return; }
    uint32_t model = MODELS + MODEL * MEM32(g_esp + 4);
    __builtin_prefetch(GPTR(model + 2 * MODEL + 0xC7C));
    __builtin_prefetch(GPTR(model + 2 * MODEL + 0x17C));
    if (present(model) && MEM32(model + 0xC6C) != 3 && MEM32(model + 0x17C) >> 12 & 1) { sub_005E2F40__lifted(); return; }
    g_esp += 8;
}
