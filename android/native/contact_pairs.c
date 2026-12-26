/* 0x57A940 (thunk 0x405ADD) cdecl (pair, table of records): PhysX reports a contact of two actors.
 *
 * A record with flag 7 is remembered as pushed (number of the other actor at 0x87BA628, 0x87BA62C set). Then the speeds of both bodies are
 * asked; if they differ by more than a script variable, no record has flag 15 and the pair can make a sound (0x579FD0), the sound function
 * 0x57A170 gets the place and the speed in the block at 0x87BA640. The methods of the actors and both functions stay calls. */
#include "engine_math.h"

void sub_00405ADD__lifted(void);
void sub_00409D68(void);
void sub_004071B7(void);
void sub_0040782E(void);
void sub_0060E030(void);

/* RECOMP_CALL and RECOMP_ICALL publish these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { BLOCK = 0x87BA640, IS_DYNAMIC = 0x74, GET_SPEED = 0xE8 };
#define FLOATS(va) ((float *)GPTR(va))
#define FLAG(record, n) ((record) && MEM32((record) + 0x10) >> (n) & 1)

static uint32_t record_of(uint32_t table, uint32_t actor, uint32_t sp)
{
    g_esp = sp;
    PUSH32(g_esp, MEM32(actor + 4));
    g_ecx = table;
    RECOMP_CALL(sub_00409D68);
    return g_eax;
}

static int is_dynamic(uint32_t actor, uint32_t sp)
{
    g_esp = sp;
    g_ecx = actor;
    RECOMP_ICALL(MEM32(MEM32(actor) + IS_DYNAMIC));
    return LO8(g_eax);
}

static float32x4_t speed(uint32_t actor, uint32_t to, uint32_t sp)
{
    g_esp = sp;
    PUSH32(g_esp, to);
    g_ecx = actor;
    RECOMP_ICALL(MEM32(MEM32(actor) + GET_SPEED));
    return load_xyz(FLOATS(g_eax));
}

void sub_00405ADD(void)
{
    uint32_t entry = g_esp, pair = MEM32(entry + 4), table = MEM32(entry + 8), sp = entry - 0x38, vector = entry - 0x0C, a, b;
    if (!cryo_native_on(0x00405ADDu)) { sub_00405ADD__lifted(); return; }
    if (!table) { g_esp = entry + 4; return; }
    uint32_t ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    float least = *FLOATS(0x87E1998u + 4 * MEM32(0x877DD5Cu));
    MEM8(0x87BA62Cu) = 0;
    uint32_t first = MEM32(MEM32(pair)), second = MEM32(MEM32(pair) + 4);
    a = record_of(table, first, sp);
    b = record_of(table, second, sp);
    if (FLAG(a, 7) || FLAG(b, 7)) {
        MEM32(0x87BA628u) = FLAG(a, 7) ? MEM32(second + 4) : MEM32(first + 4);
        MEM8(0x87BA62Cu) = 1;
    }
    int moves = is_dynamic(MEM32(MEM32(pair)), sp), other = is_dynamic(MEM32(MEM32(pair) + 4), sp);
    float32x4_t way = vdupq_n_f32(0.0f);
    if (moves) way = speed(MEM32(MEM32(pair)), vector, sp);
    if (other) way = vsubq_f32(way, speed(MEM32(MEM32(pair) + 4), vector, sp));
    store_xyz(FLOATS(vector), way);
    float square = dot_xyz(way, way), length;
    if (__builtin_expect(square == square, 1)) length = sqrtf(square);
    else {                                              /* the guest's square root reports the error */
        g_esp = sp;
        fp_push(square);
        RECOMP_CALL(sub_0060E030);
        length = (float)fp_pop();
    }
    if (least < length && !FLAG(a, 15) && !FLAG(b, 15)) {
        MEM32(BLOCK + 0x14) = 0;                        /* 0x579FD0 */
        MEM32(BLOCK + 0x18) = 0;
        MEM32(BLOCK) = a;
        MEM32(BLOCK + 4) = b;
        if ((a && *FLOATS(a + 0x78) > 1.5f) || (b && *FLOATS(b + 0x78) > 1.5f)) {
            *FLOATS(BLOCK + 0x14) = length;
            g_esp = sp;
            PUSH32(g_esp, vector);
            g_ecx = pair;
            RECOMP_CALL(sub_004071B7);
            uint32_t from = g_eax;
            for (uint32_t i = 0; i < 12; i += 4) MEM32(BLOCK + 8 + i) = MEM32(from + i);
            g_esp = sp;
            PUSH32(g_esp, MEM32(BLOCK + 0x14));
            g_ecx = BLOCK;
            RECOMP_CALL(sub_0040782E);
            MEM32(BLOCK + 0x14) = 0;
        }
    }
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 4;
}
