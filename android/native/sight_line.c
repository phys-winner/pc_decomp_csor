/* What a line meets first.
 *   0x5E8090 (own symbol) thiscall (kinds of things, 0: 0x7FF)  asks the walls, the sprites, the models, the objects and the triggers in turn, each
 *                                     of them shortens the line. this: from +8, to +0xC8, way +0x188 / +0x248, hit +0x308 ...
 *   0x5E7B20 (own symbol) thiscall (from, to, mask) -> number of the nearest trigger that the line meets, -1: none
 * The walls (0x5E2500, 0x5E52F0), sprites (0x5E35F0), objects (0x5E77A0, 0x5E7900) and single models (0x5E2F40, 0x5E27A0) stay calls. What is done
 * here is the loop over the models, of which most are not there or not to be hit (the first thing the two calls look at), and the loop over the
 * triggers, of which most are only points; both ask for the records ahead of time. */
#include "engine_math.h"

void sub_005E8090__lifted(void);
void sub_005E7B20__lifted(void);
void sub_004076E9(void);
void sub_00405925(void);
void sub_00407EB9(void);
void sub_0040A04C(void);
void sub_00407E9B(void);
void sub_0040985E(void);
void sub_00406096(void);
void sub_004095E3(void);
void sub_00403CC4(void);
void sub_0040A015(void);
void sub_0040BDA2(void);
void sub_004068E8(void);
void sub_00403F94(void);
void sub_00409750(void);
void sub_0040AE16(void);
void sub_00406D4D(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { MODEL = 0x1F8C, KIND = 0x2E78, PLACE = 0x564, OBJECT = 0xC8, TRIGGER = 0x648, SSE2_PRESENT = 0x88633F4 };
#define MODELS MEM32(0x8782C24u)
#define MODEL_COUNT ((int32_t)MEM32(0x8782C2Cu))
#define TRIGGERS MEM32(0x6BD89Cu)
#define TRIGGER_COUNT ((int32_t)MEM32(0x6BD8A4u))
#define FLOATS(va) ((float *)GPTR(va))

static inline void copy3(uint32_t to, uint32_t from) { store_xyz(FLOATS(to), load_xyz(FLOATS(from))); }

/* 0x5E7B20 */
static int nearest_trigger(uint32_t S, int32_t *found)
{
    uint32_t from = MEM32(S + 4), to = MEM32(S + 8), mask = MEM32(S + 12), line = S - 0xCC;
    float32x4_t start = load_xyz(FLOATS(from)), end = load_xyz(FLOATS(to)), way = vsubq_f32(end, start);
    float square = dot_xyz(way, way), length, nearest = 3.4028234663852886e38f;
    int line_made = 0;
    if (!(square <= 3.4028234663852886e38f)) return 0;
    length = sqrtf(square);
    way = vdivq_f32(way, vdupq_n_f32(length == 0.0f ? 1.0f : length));
    *found = -1;
    for (int32_t i = 0; i < TRIGGER_COUNT; ++i) {
        uint32_t trigger = TRIGGERS + TRIGGER * (uint32_t)i, flags;
        __builtin_prefetch(GPTR(trigger + 4 * TRIGGER + 0x1E4));
        flags = MEM32(trigger + 0x1E4);
        if (!(mask & flags)) continue;
        if (flags >> 12 & 1) { MEM32(trigger + 0x1E8) = 0; continue; }
        if (!(flags & 0x200) || (int32_t)MEM32(trigger + 0x1EC) < 0) continue;
        float radius = *FLOATS(trigger + 0x23C);
        g_esp = S - 0x180;
        if (radius != 0.0f) {                                                       /* a ball */
            float reach = (float)((double)length + (double)radius), distance;
            copy3(S - 0x114, trigger + 0x10);
            store_xyz(FLOATS(S - 0x108), vaddq_f32(start, vmulq_n_f32(way, reach)));
            PUSH32(g_esp, sse_u32(reach));
            PUSH32(g_esp, S - 0x108);
            PUSH32(g_esp, from);
            PUSH32(g_esp, S - 0x114);
            RECOMP_CALL(sub_004068E8);
            distance = (float)fp_pop();
            if (!(distance < 0.0f) && radius > distance && nearest > distance) { nearest = distance; *found = i; }
        } else {                                                                    /* a box with axes of its own */
            float32x4_t half = vmulq_n_f32(load_xyz(FLOATS(trigger + 0x214)), 0.5f);
            if (!line_made) {
                line_made = 1;
                store_xyz(FLOATS(S - 0xE4), start);
                store_xyz(FLOATS(S - 0xD8), end);
                for (int k = 0; k < 6; ++k) MEM32(S - 0x84 + 4 * k) = 0;
                PUSH32(g_esp, S - 0xE4);
                g_ecx = line;
                RECOMP_CALL(sub_0040BDA2);
                g_esp = S - 0x180;
            }
            store_xyz(FLOATS(S - 0xFC), vnegq_f32(half));
            store_xyz(FLOATS(S - 0xF0), half);
            copy3(S - 0x120, trigger + 0x10);
            PUSH32(g_esp, trigger + 0x1C);
            g_ecx = S - 0x6C;
            RECOMP_CALL(sub_00403F94);
            g_esp = S - 0x180;
            PUSH32(g_esp, S - 0x6C);
            PUSH32(g_esp, S - 0x120);
            PUSH32(g_esp, S - 0xFC);
            g_ecx = S - 0x48;
            RECOMP_CALL(sub_00409750);
            g_esp = S - 0x180;
            PUSH32(g_esp, g_eax);
            g_ecx = line;
            RECOMP_CALL(sub_0040AE16);
            if (LO8(g_eax)) {                                                       /* the line ends here from now on */
                g_esp = S - 0x180;
                g_ecx = line + 4;
                RECOMP_CALL(sub_00406D4D);
                *found = i;
            }
        }
    }
    return 1;
}

void sub_005E7B20(void)
{
    uint32_t S = g_esp, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    int32_t found;
    if (!cryo_native_on(0x005E7B20u) || !nearest_trigger(S, &found)) { sub_005E7B20__lifted(); return; }
    g_eax = (uint32_t)found;
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 0x10;
}

/* The first checks of 0x5E2F40 and 0x5E27A0 (0x54A790 is one of them), and the one of the loops */
static inline int can_be_hit(uint32_t model, int32_t index)
{
    uint32_t state = MEM32(model + 0xC6C), place = MEM32(model + 0xC7C);
    if (!(state & ~2u) || state == 3 || !(MEM32(model + 0x17C) >> 12 & 1)) return 0;
    if ((int32_t)place >= 0 && MEM8(MEM32(0x76218C0u) + PLACE * place + 0x10D)) return 0;
    if ((double)index == (double)*FLOATS(0x87E1998u + 4 * MEM32(0x877D0E0u))) return 0;
    return !(MEM32(MEM32(0x8782C14u) + KIND * MEM32(model + 0x164) + 0x2E68) >> 4 & 1);
}

static void every_model(uint32_t S, uint32_t self, void (*ask)(void))
{
    for (int32_t i = 0; i < MODEL_COUNT; ++i) {
        uint32_t model = MODELS + MODEL * (uint32_t)i;
        __builtin_prefetch(GPTR(model + 3 * MODEL + 0xC6C));
        __builtin_prefetch(GPTR(model + 2 * MODEL + 0x17C));
        if (!can_be_hit(model, i)) continue;
        g_esp = S - 0xE8;
        PUSH32(g_esp, (uint32_t)i);
        g_ecx = self;
        RECOMP_CALL(ask);
    }
}

static inline int32_t cell(uint32_t at) { return sse_cvt_i32((double)(float)((double)*FLOATS(at) * 0.001953125), 1); }     /* 512 wide */

static double clock_of(uint32_t S, uint32_t base)
{
    g_esp = base;
    PUSH32(g_esp, 1);
    g_ecx = S - 0x28;
    RECOMP_CALL(sub_00405925);
    return fp_pop();
}

static inline void four_cells(uint32_t S, uint32_t self, const int32_t *cells)
{
    g_esp = S - 0xE8;
    for (int i = 3; i >= 0; --i) PUSH32(g_esp, (uint32_t)cells[i]);
    g_ecx = self;
}

void sub_005E8090(void)
{
    uint32_t S = g_esp, self = g_ecx, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi, line = S - 0xB0, kinds;
    float32x4_t way = vsubq_f32(load_xyz(FLOATS(self + 0xC8)), load_xyz(FLOATS(self + 8))), unit;
    if (!cryo_native_on(0x005E8090u) || !MEM32(SSE2_PRESENT) || !normalise(way, &unit)) { sub_005E8090__lifted(); return; }
    kinds = MEM32(S + 4) ? MEM32(S + 4) : 0x7FF;
    MEM32(S - 8) = 0;
    clock_of(S, S - 0xE8);
    store_xyz(FLOATS(self + 0x248), way);
    store_xyz(FLOATS(self + 0x188), unit);
    MEM32(self + 0x488) = 0xFFFFFFFFu;
    *FLOATS(self + 0x608) = 1048576.0f;
    MEM32(self + 0x588) = 0;
    MEM32(self + 0x4C8) = 0;
    copy3(self + 0x308, self + 0xC8);
    copy3(self + 0x3C8, 0x6D9068u);
    MEM32(self + 0x688) = 0;
    int32_t x0 = cell(self + 8), y0 = cell(self + 0x10), x1 = cell(self + 0xC8), y1 = cell(self + 0xD0);
#define LOW(a, b) ((int32_t)((uint32_t)((a) < (b) ? (a) : (b)) - 2u) / 32 - 2)
#define HIGH(a, b) ((int32_t)((uint32_t)((a) < (b) ? (b) : (a)) + 2u) / 32 + 2)
    int32_t cells[4] = {LOW(x0, x1), HIGH(x0, x1), LOW(y0, y1), HIGH(y0, y1)};
    if (kinds & 8) {
        for (int i = 0; i < 14; ++i) MEM32(line + 4 * i) = 0;
        MEM32(S - 0x60) = MEM32(S - 0x5C) = MEM32(S - 0x58) = 0;
        MEM8(S - 0x54) = 0;
        g_esp = S - 0xE8;
        PUSH32(g_esp, 8);
        PUSH32(g_esp, 0x6C19D0);
        PUSH32(g_esp, 0x6C1910);
        g_ecx = line;
        RECOMP_CALL(sub_00407EB9);
        MEM32(S - 0x60) = MEM32(self + 0x70C) | 0x40000020u;
        g_esp = S - 0xE8;
        PUSH32(g_esp, 0);
        g_ecx = line;
        RECOMP_CALL(sub_0040A04C);
        if (MEM32(line) == 8) {
            copy3(0x6C19D0, S - 0x90);
            g_esp = S - 0xE8;
            PUSH32(g_esp, line);
            PUSH32(g_esp, 0);
            g_ecx = self;
            RECOMP_CALL(sub_00407E9B);
            if (kinds & 0x40 && (int32_t)MEM32(S - 0xA8) > 0) {
                int32_t number = (int32_t)MEM32(MEM32(0x76218B0u) + OBJECT * MEM32(S - 0xA8) + 0x48);
                if (number >= 0) {
                    uint32_t trigger = number < TRIGGER_COUNT ? TRIGGERS + TRIGGER * (uint32_t)number : 0, flags = MEM32(trigger + 0x1E4);
                    if (flags >> 9 & 1 ? 0 : flags >> 3 & 1) { MEM32(self + 0x688) = (uint32_t)number; MEM32(self + 0x488) = 0x40; }
                }
            }
        }
    }
    if (kinds & 0x20) {
        g_esp = S - 0xE8;
        PUSH32(g_esp, 0);
        g_ecx = self;
        RECOMP_CALL(sub_0040985E);
    }
    if (kinds & 0x10) every_model(S, self, sub_00406096);
    if (kinds & 0x180) { four_cells(S, self, cells); RECOMP_CALL(sub_004095E3); }
    if (kinds & 0x200000) every_model(S, self, sub_00403CC4);
    if (kinds & 0x200 && MEM32(self + 0x488) != 0x100 && MEM32(self + 0x488) != 0x80) { four_cells(S, self, cells); RECOMP_CALL(sub_0040A015); }
    if (kinds & 0x40) {
        MEM32(self + 0x688) = 0;
        MEM32(self + 0x6C8) = 0;
        copy3(S - 0xBC, self + 8);
        copy3(S - 0xCC, self + 0xC8);
        g_esp = S - 0xE0;
        PUSH32(g_esp, 8);
        PUSH32(g_esp, S - 0xCC);
        PUSH32(g_esp, S - 0xBC);
        g_ecx = self;
        RECOMP_CALL(sub_004076E9);
        int32_t number = (int32_t)g_eax;
        if (number >= 0) {
            copy3(self + 0x308, (number < TRIGGER_COUNT ? TRIGGERS + TRIGGER * (uint32_t)number : 0) + 0x10);
            for (int i = 0; i < 3; ++i) MEM32(self + 0x3C8 + 4 * i) = 0;
            MEM32(self + 0x688) = (uint32_t)number;
            MEM32(self + 0x488) = 0x40;
        }
    }
    *FLOATS(0x877C68Cu) = (float)(clock_of(S, S - 0xE0) + (double)*FLOATS(0x877C68Cu));
    MEM32(0x877C548u) += 1;
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 8;
}
