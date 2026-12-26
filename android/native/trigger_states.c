/* 0x529C90 (own symbol) thiscall (): one frame of all triggers. this: {records of 0x648 bytes, -, number, -, sounds of 0x208 bytes at +0x10}.
 *
 * First every trigger gets its place and axes in the world (0x528AC0, 0x528CC0, written out here: its own numbers, the place's origin at +0xEC and,
 * on a moving part of the place, the part's frame), and the ones that something touched run their scripts. Then the triggers that changed their
 * state, or that the player stands before, run the two scripts of their sound in turn.
 * Most triggers have nothing to do: they cost five cache lines, which are asked for ahead of time. Callers read no result. */
#include "engine_math.h"
#include <string.h>

void sub_00529C90__lifted(void);
void sub_00405CDB(void);
void sub_00406B7C(void);
void sub_00406D75(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { TRIGGER = 0x648, PLACE = 0x564, FRAME = 0x268, SOUND = 0x208, ITEM = 0x830 };
#define PLACES MEM32(0x76218C0u)
#define PLACE_COUNT ((int32_t)MEM32(0x76218C8u))
#define FLOATS(va) ((float *)GPTR(va))
#define F(va) (*FLOATS(va))
#define SLOT(name) (0x87E1998u + 4 * MEM32(name))       /* a script variable, or the first of several */

/* 0x5AA710: runs a script (its text, 0) */
static void run_text(uint32_t text, uint32_t B)
{
    g_esp = B;
    PUSH32(g_esp, 0);
    PUSH32(g_esp, text);
    RECOMP_CALL(sub_00406B7C);
}

static inline int in_closed_place(int32_t place)
{
    return place >= 0 && place < PLACE_COUNT && MEM8(PLACES + PLACE * (uint32_t)place + 0x10D);
}

/* 0x528AC0, 0x528CC0 */
static void to_world(uint32_t T, uint32_t B)
{
    int32_t place = (int32_t)MEM32(T + 0x1EC), part = (int32_t)MEM32(T + 0x1F0);
    float at[3];
    memcpy(at, GPTR(T + 4), 12);
    if (place < 0 || place >= PLACE_COUNT) {
        memcpy(GPTR(T + 0x10), at, 12);
        memmove(GPTR(T + 0x1C), GPTR(T + 0x40), 36);
        return;
    }
    uint32_t record = PLACES + PLACE * (uint32_t)place, frame = 0;
    if (part > 0) {
        float turned[3];
        frame = FRAME * (uint32_t)part + MEM32(record + 0x238);
        const float *m = FLOATS(frame + 0x18C);
        for (int i = 0; i < 3; ++i) turned[i] = (float)(((double)m[i] * at[0] + (double)m[i + 3] * at[1]) + (double)m[i + 6] * at[2]);
        for (int i = 0; i < 3; ++i) at[i] = turned[i] + F(frame + 0x150 + 4 * i);
    }
    for (int i = 0; i < 3; ++i) F(T + 0x10 + 4 * i) = at[i] + F(record + 0xEC + 4 * i);
    memmove(GPTR(T + 0x1C), GPTR(T + 0x40), 36);
    if (frame) {
        g_esp = B - 0x34;                               /* inside 0x528CC0, with its three saved registers */
        PUSH32(g_esp, T + 0x40);
        PUSH32(g_esp, B - 0x28);
        g_ecx = frame + 0x18C;
        RECOMP_CALL(sub_00405CDB);
        memmove(GPTR(T + 0x1C), GPTR(g_eax), 36);
    }
}

/* what touched the trigger is in +0x1E8, what it wants to be touched by in +0x1E4 */
static void touched(uint32_t T, uint32_t i, uint32_t self, uint32_t B)
{
    if (MEM32(T + 0x1E4) >> 11 & 1) { MEM32(T + 0x1E8) = 0; return; }
    if (in_closed_place((int32_t)MEM32(((int32_t)i < (int32_t)MEM32(self + 8) ? MEM32(self) + TRIGGER * i : 0) + 0x1EC))) return;
    uint32_t item = MEM32(T + 0x1F4), flags, wanted;
    if (item != ~0u) {
        if (MEM32(T + 0x1F8) && MEM32(MEM32(0x8776614u) + ITEM * item + 0x724)) { MEM32(T + 0x1E8) = 0; return; }
        if ((int32_t)MEM32(T + 0x1FC) >= 0 && (int32_t)MEM32(T + 0x200) > 0) {
            g_esp = B;
            PUSH32(g_esp, 0);
            PUSH32(g_esp, MEM32(T + 0x200));
            PUSH32(g_esp, MEM32(T + 0x1FC));
            PUSH32(g_esp, item);
            RECOMP_CALL(sub_00406D75);
            if ((int32_t)g_eax >= 0) { MEM32(T + 0x1E8) = 0; return; }
        }
    }
    flags = MEM32(T + 0x1E8);
    if (flags & 0x80 && !(flags & 0x1F)) {
        if (MEM8(T + 0x548)) run_text(T + 0x548, B);
        MEM32(T + 0x1E8) = 0;
        return;
    }
    wanted = MEM32(T + 0x1E4);
    MEM32(T + 0x1E8) = 0;
    if (!(wanted & flags & 0x1F)) return;
    if (wanted & 0x100) MEM32(T + 0x1E4) = wanted |= 0x800;
    if (wanted & 0x2000) MEM32(T + 0x1E4) = wanted | 0x1000;
    if ((int32_t)MEM32(T + 0x208) < 0) {
        memcpy(GPTR(SLOT(0x877D228u)), GPTR(T + 0x220), 12);
        MEM32(SLOT(0x877D078u)) = MEM32(T + 0x22C);
        MEM32(SLOT(0x877D074u)) = MEM32(T + 0x230);
        MEM32(SLOT(0x877D070u)) = MEM32(T + 0x234);
        F(SLOT(0x877D21Cu)) = (float)(int32_t)MEM32(T + 0x238);
        F(SLOT(0x877D0E0u)) = (float)(int32_t)MEM32(T + 0x238);
        uint32_t from = T + 0x64, to = 0x880D9A4u + 0x64 * MEM32(0x877D17Cu);     /* a string variable */
        uint8_t letter;
        do { letter = MEM8(from); MEM8(to) = letter; ++from; ++to; } while (letter);
        if (MEM32(T + 0x204) && MEM8(T + 0x448)) run_text(T + 0x448, B);
        run_text(T + 0x248, B);
    }
    MEM8(T + 0x241) = 1;
}

/* the player is behind the plane of the trigger, seen from the side the sound was last on (+0x204, 1 or -1) */
static int passed(uint32_t T, uint32_t sound)
{
    float way[3], side;
    for (int i = 0; i < 3; ++i) way[i] = F(0x8781080u + 4 * i) - F(T + 0x10 + 4 * i);
    side = (float)(((double)F(T + 0x2C) * way[1] + (double)way[0] * F(T + 0x28)) + (double)F(T + 0x30) * way[2]);
    if ((double)side * F(sound + 0x204) <= 0.0) return 1;
    F(sound + 0x204) *= -1.0f;
    return 0;
}

void sub_00529C90(void)
{
    if (!cryo_native_on(0x00529C90u)) { sub_00529C90__lifted(); return; }
    uint32_t S = g_esp, B = S - 0x28, self = g_ecx, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    F(SLOT(0x877D18Cu)) = 0.0f;
    for (uint32_t i = 0; (int32_t)i < (int32_t)MEM32(self + 8); ++i) {
        uint32_t T = MEM32(self) + TRIGGER * i;
        static const uint16_t lines[] = {0, 0x40, 0x1E4, 0x200, 0x240};
        for (unsigned k = 0; k < sizeof lines / sizeof *lines; ++k) __builtin_prefetch(GPTR(T + 2 * TRIGGER + lines[k]), 1);
        to_world(T, B);
        uint8_t was = MEM8(T + 0x241);
        int any = (MEM32(T + 0x1E8) & 0x9F) != 0;
        MEM8(T + 0x240) = was;
        MEM8(T + 0x241) = 0;
        if (any) touched(T, i, self, B);
    }
    for (uint32_t i = 0; (int32_t)i < (int32_t)MEM32(self + 8); ++i) {
        uint32_t T = MEM32(self) + TRIGGER * i, sound;
        int run;
        if (in_closed_place((int32_t)MEM32(T + 0x1EC))) continue;
        sound = MEM32(T + 0x208);
        run = MEM8(T + 0x1E8) >> 3 & 1;
        if (!run && ((int32_t)sound < 0 || MEM8(T + 0x241) == MEM8(T + 0x240))) continue;
        sound = SOUND * sound + MEM32(self + 0x10);
        if (!(MEM8(T + 0x1E4) & 8) && !MEM8(T + 0x241)) run |= passed(T, sound);
        if (!run && !MEM8(T + 0x241)) continue;
        run_text(MEM32(sound + 0x200) ? sound + 0x100 : sound, B);
        MEM32(sound + 0x200) = MEM32(sound + 0x200) == 0;
    }
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 4;
}
