/* Loops over whole tables whose records are larger than a page is wide for the cache, and of which few have something to do: they ask for the
 * records ahead of time. The work on the ones that do stays with the guest functions. Callers read no result.
 *   0x4975E0 (thunk 0x4029DC) cdecl ()  objects with the flag 0x2000000 and a text: 0x4A5B90 (place, text, 0, colour)
 *   0x522750 (own symbol) cdecl ()      objects with a body: when 0x5E70C0 finds them in another place, they move to that place's list
 *   0x5608F0 (own symbol) cdecl ()      the bodies of a model get its place, those of its parts its place and room
 * Objects: records of 0x484 bytes at [0x4AD1460], number at 0x4AD1468; models: 0x1F8C at [0x8782C24], number at 0x8782C2C. */
#include "native_rt.h"

void sub_004029DC__lifted(void);
void sub_00522750__lifted(void);
void sub_005608F0__lifted(void);
void sub_00407C8E(void);
void sub_0040B258(void);
void sub_0040573B(void);
void sub_004089DB(void);
void sub_00402C2A(void);
void sub_004094D0(void);
void sub_00405A42(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { ITEM = 0x484, PLACE = 0x564, MODEL = 0x1F8C, BODIES = 0x87B8D78 };
#define ITEMS MEM32(0x4AD1460u)
#define ITEM_COUNT ((int32_t)MEM32(0x4AD1468u))
#define PLACES MEM32(0x76218C0u)
#define PLACE_COUNT ((int32_t)MEM32(0x76218C8u))
#define MODELS MEM32(0x8782C24u)
#define MODEL_COUNT ((int32_t)MEM32(0x8782C2Cu))

void sub_004029DC(void)
{
    if (!cryo_native_on(0x004029DCu)) { sub_004029DC__lifted(); return; }
    uint32_t S = g_esp, esi_ = g_esi, edi_ = g_edi;
    for (int32_t i = 0; i < ITEM_COUNT; ++i) {
        uint32_t item = ITEMS + ITEM * (uint32_t)i;
        __builtin_prefetch(GPTR(item + 6 * ITEM + 0xA8));
        if (!(MEM32(item + 0xA8) & 0x2000000) || !MEM32(item + 0x47C)) continue;
        g_esp = S - 8;
        PUSH32(g_esp, 0xFF00FF00u);
        PUSH32(g_esp, 0);
        PUSH32(g_esp, MEM32(item + 0x47C));
        PUSH32(g_esp, item + 0x64);
        RECOMP_CALL(sub_00407C8E);
    }
    g_esi = esi_; g_edi = edi_;
    g_esp = S + 4;
}

static uint32_t with_argument(uint32_t base, uint32_t self, uint32_t argument, void (*function)(void))
{
    g_esp = base;
    PUSH32(g_esp, argument);
    g_ecx = self;
    RECOMP_CALL(function);
    return g_eax;
}

void sub_00522750(void)
{
    if (!cryo_native_on(0x00522750u)) { sub_00522750__lifted(); return; }
    uint32_t S = g_esp, B = S - 0x14, ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi;
    for (int32_t i = 0; i < ITEM_COUNT; ++i) {
        uint32_t item = ITEMS + ITEM * (uint32_t)i;
        __builtin_prefetch(GPTR(item + 6 * ITEM));
        if (!MEM8(item) || !with_argument(B, BODIES, MEM32(item + 0x414), sub_0040B258)) continue;
        int32_t old = (int32_t)MEM32(item + 0x418), place = (int32_t)with_argument(B, g_ecx, item + 0x64, sub_0040573B);
        if (old == place) continue;
        if (old >= 0 && old < PLACE_COUNT) {
            uint32_t list = PLACES + PLACE * (uint32_t)old + 0x1EC;
            int32_t at = (int32_t)with_argument(B, list, MEM32(item + 0xA0), sub_004089DB);
            if (at >= 0) {
                g_esp = B;
                PUSH32(g_esp, 1);
                PUSH32(g_esp, (uint32_t)at);
                g_ecx = list;
                RECOMP_CALL(sub_00402C2A);
            }
        }
        if (place >= 0 && place < PLACE_COUNT) {
            with_argument(B, PLACES + PLACE * (uint32_t)place + 0x1EC, item + 0xA0, sub_004094D0);
            MEM32(item + 0x418) = (uint32_t)place;
        }
    }
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 4;
}

void sub_005608F0(void)
{
    if (!cryo_native_on(0x005608F0u)) { sub_005608F0__lifted(); return; }
    uint32_t S = g_esp, B = S - 0xC, ebx_ = g_ebx, esi_ = g_esi, edi_ = g_edi;
    for (int32_t i = 0; i < MODEL_COUNT; ++i) {
        uint32_t model = MODELS + MODEL * (uint32_t)i;
        __builtin_prefetch(GPTR(model + 3 * MODEL + 0x17C));
        __builtin_prefetch(GPTR(model + 3 * MODEL + 0x20C));
        if ((int32_t)MEM32(model + 0x20C) > 0) {
            uint32_t body = with_argument(B, BODIES, MEM32(model + 0x20C), sub_00405A42);
            model = MODELS + MODEL * (uint32_t)i;
            if (body) MEM32(body + 8) = MEM32(model + 0xC7C);
        }
        if (!(MEM32(model + 0x17C) >> 18 & 1)) continue;
        for (int32_t k = 0; k < (int32_t)MEM32(MEM32(model + 0xE20) + 0x1C); ++k) {
            uint32_t body = with_argument(B, BODIES, MEM32(MEM32(MEM32(model + 0xE20) + 0x14) + 4 * (uint32_t)k), sub_0040B258);
            model = MODELS + MODEL * (uint32_t)i;
            if (body) { MEM32(body + 0x5C) = MEM32(model + 0xC7C); MEM32(body + 0x60) = MEM32(model + 0x1F54); }
        }
    }
    g_ebx = ebx_; g_esi = esi_; g_edi = edi_;
    g_esp = S + 4;
}
