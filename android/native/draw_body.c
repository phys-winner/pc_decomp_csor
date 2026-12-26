/* What is set up before one body is drawn:
 *   0x483B80 (thunk 0x40BC12) cdecl (character, needed, not, number, model)   a character
 *   0x476030 (thunk 0x40A6BE) cdecl (entry, needed, not)                      anything else in the list of bodies
 *   0x498BB0 (thunk 0x40515A) thiscall (list, count, bones)                   turns and places of the bones for the shader
 *   0x471980 (thunk 0x402ADB) thiscall (from)                                 a pose: number, time, 8 and 6 values with their counts
 * The decisions, copies and small leaves are done here (0x548F60, 0x46C020, 0x46BFB0, 0x46C070, 0x5487E0, 0x5482C0, 0x41CDF0, 0x41CF90,
 * 0x4702E0, 0x491890, 0x4F80F0), everything else is called as before. 0x4A0B90, which both end in, costs 1147 instructions with its
 * callees played by stand-ins and 996 rewritten: it stays as it is. */
#include "engine_math.h"

void sub_0040BC12__lifted(void);
void sub_0040A6BE__lifted(void);
void sub_0040515A__lifted(void);
void sub_00402ADB__lifted(void);
void sub_00401591(void);
void sub_004012A3(void);
void sub_004034EF(void);
void sub_00404A2A(void);
void sub_00404E94(void);
void sub_004016D1(void);
void sub_0040A15A(void);

/* RECOMP_CALL and RECOMP_ICALL publish these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { FLAGS = 0x6BAFD0, LIGHTS = 0x6BAF14, LIGHT_NUMBER = 0x6BAFD4, DEVICE = 0x6DC890, KINDS = 0x8782C14, MODELS = 0x6BA474,
       TURN = 0x6D9010, FRESH_TURN = 0x6DC986, MARK = 0x6DCB0C, MARK_PICTURE = 0x6DCAE8, POSES = 0x6DCA04, BONES = 0xB862E0, VARIABLES = 0x87E1998 };
#define FLOATS(va) ((float *)GPTR(va))
#define VARIABLE(slot) FLOATS(VARIABLES + 4 * MEM32(slot))

static inline uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

/* 0x471980; the counts are 8 and 5 or 6 in the engine */
static inline void copy_pose(uint32_t to, uint32_t from)
{
    uint32_t values = MEM32(from + 40), more;
    MEM64(to) = MEM64(from);
    if (values == 8) memcpy(GPTR(to + 8), GPTR(from + 8), 32);
    else memmove(GPTR(to + 8), GPTR(from + 8), 4 * values);
    MEM32(to + 40) = MEM32(from + 40);
    more = MEM32(from + 68);
    if (more == 5) memcpy(GPTR(to + 44), GPTR(from + 44), 20);
    else memmove(GPTR(to + 44), GPTR(from + 44), 4 * more);
    MEM32(to + 68) = MEM32(from + 68);
}

void sub_00402ADB(void)
{
    uint32_t to = g_ecx, from = MEM32(g_esp + 4);
    if (!cryo_native_on(0x00402ADBu) || MEM32(from + 40) > 8 || MEM32(from + 68) > 6) { sub_00402ADB__lifted(); return; }
    copy_pose(to, from);
    g_eax = to;
    g_esp += 8;
}

/* 0 when a turn is none: then nothing is said about the list, and the engine's own body makes it again */
static int bones(uint32_t to, uint32_t list, uint32_t count, uint32_t from)
{
    uint32_t i;
    for (i = 0; i < count; ++i) {
        uint32_t bone = MEM32(list + 4 * i);
        if (count - i > 4) {                            /* the pose was made for all bodies before, it is not at hand any more */
            uint32_t later = MEM32(list + 4 * i + 16);
            __builtin_prefetch(GPTR(from + 36 * later));
            __builtin_prefetch(GPTR(from + 36 * later + 32));
            __builtin_prefetch(GPTR(from + 0x1B90 + 12 * later));
        }
        float *out = FLOATS(to + 32 * i);
        if (!matrix_to_quaternion(FLOATS(from + 36 * bone), out)) return 0;
        memcpy(out + 4, GPTR(from + 0x1B90 + 12 * bone), 12);
        out[7] = 1.0f;
    }
    MEM32(to + 0x24C0) = 2 * i;
    return 1;
}

void sub_0040515A(void)
{
    if (!cryo_native_on(0x0040515Au) || MEM32(g_esp + 8) > 0x126 || !bones(g_ecx, MEM32(g_esp + 4), MEM32(g_esp + 8), MEM32(g_esp + 12))) { sub_0040515A__lifted(); return; }
    g_esp += 16;
}

static void no_turn(void)
{
    static const float none[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    memcpy(GPTR(TURN), none, sizeof none);
}

/* bit 4: a body of the hands, with a view of its own */
static inline uint32_t kind(uint32_t who) { return MEM32(MEM32(KINDS) + 11896 * MEM32(who + 0x164) + 11880); }

static void depth_range(float from, float to)
{
    uint32_t device = MEM32(DEVICE);
    g_ecx = device;
    PUSH32(g_esp, bits(to));
    PUSH32(g_esp, bits(from));
    RECOMP_ICALL(MEM32(MEM32(device) + 96));
}

/* a hit or a highlight on the body */
static void mark(uint32_t who)
{
    uint32_t from = who + 0xC98;
    if (!MEM8(from) || !(0.0f < *FLOATS(from + 84)) || (kind(who) & 16)) return;
    MEM8(MARK) = 1;
    MEM8(MARK + 1) = MEM8(from + 20);
    memcpy(GPTR(MARK + 4), GPTR(from + 52), 32);
    float left = *FLOATS(from + 68);
    MEM32(MARK_PICTURE) = left >= 0.0f ? MEM32(0x1BB2000) : MEM32(0x1BB1FFC);
}

static uint32_t fading(uint32_t who)
{
    uint32_t from = who + 0xCF0;
    if (!MEM8(from)) return ~0u;
    double left = (1.0 - (double)*FLOATS(who + 0xCF8) / (double)*FLOATS(who + 0xCF4)) * 255.0;
    uint32_t alpha = left > -2147483649.0 && left < 2147483648.0 ? (uint32_t)(int32_t)left : 0x80000000u;
    MEM8(MARK) = 1;
    MEM8(MARK + 1) = 0;
    memcpy(GPTR(MARK + 4), GPTR(from + 32), 16);
    *FLOATS(MARK + 20) = -1.0f;
    MEM32(MARK_PICTURE) = MEM32(0x1BB2004);
    return alpha << 24 | 0xFFFFFF;
}

static void turn(uint32_t who)
{
    uint32_t state = MEM32(who + 0x17C), from = state & 0x100 ? who + 0x1D78 : 0;
    if (MEM32(FLAGS) & 0x1000) { no_turn(); return; }
    if (state & 0x40000) no_turn();
    else if (from) memmove(GPTR(TURN), GPTR(from), 36);
    else {
        PUSH32(g_esp, MEM32(who + 0x1E64));
        PUSH32(g_esp, MEM32(who + 0x1E5C));
        PUSH32(g_esp, MEM32(who + 0x1E60));
        PUSH32(g_esp, TURN);
        RECOMP_CALL(sub_004016D1);
        g_esp += 16;
    }
    float size = *FLOATS(who + 0x1AC), *m = FLOATS(TURN);
    vst1q_f32(m, vmulq_n_f32(vld1q_f32(m), size));
    vst1q_f32(m + 4, vmulq_n_f32(vld1q_f32(m + 4), size));
    m[8] *= size;
}

static void view_of_hands(uint32_t who, uint32_t base)
{
    uint32_t own = base + 0x20, product = base + 0x44;
    *VARIABLE(0x877D25C) = (float)(int32_t)MEM32(who + 0xDC);
    PUSH32(g_esp, 1);
    PUSH32(g_esp, MEM32(0x877CFA8));
    RECOMP_CALL(sub_00401591);
    RECOMP_CALL(sub_004012A3);
    g_esp += 8;
    depth_range(0.0f, 0.5f);
    PUSH32(g_esp, bits(*VARIABLE(0x877D03C)));
    PUSH32(g_esp, bits(*VARIABLE(0x877D044)));
    PUSH32(g_esp, bits(*VARIABLE(0x877D040)));
    PUSH32(g_esp, own);
    RECOMP_CALL(sub_004016D1);
    g_esp += 16;
    if (MEM32(FLAGS) & 0x1000) product = own;
    else {
        PUSH32(g_esp, product);
        PUSH32(g_esp, own);
        PUSH32(g_esp, TURN);
        RECOMP_CALL(sub_00404A2A);
        g_esp += 12;
    }
    memcpy(GPTR(TURN), GPTR(product), 36);
}

static void draw(uint32_t model, uint32_t colour, uint32_t place, uint32_t alpha, uint32_t needed, uint32_t banned)
{
    uint32_t all[6] = {model, colour, place, alpha, needed, banned};
    g_esp -= 24;
    memcpy(GPTR(g_esp), all, sizeof all);
    RECOMP_CALL(sub_0040A15A);
    g_esp += 24;
}

void sub_0040BC12(void)
{
    uint32_t start = g_esp, who = MEM32(start + 4), needed = MEM32(start + 8), banned = MEM32(start + 12), model = MEM32(start + 20), colour = ~0u;
    if (!cryo_native_on(0x0040BC12u)) { sub_0040BC12__lifted(); return; }
    uint32_t base = start - 0x68;                       /* the frame of the original */
    if (!model && !(model = MEM32(who + 0x248))) {
        g_esp = base;
        g_ecx = MEM32(KINDS) + 11896 * MEM32(who + 0x164);
        RECOMP_CALL(sub_00404E94);
        model = g_eax;
    }
    g_esp = start + 4;
    uint32_t flags = MEM32(FLAGS);
    if ((flags & 0x80) && (!(MEM32(model + 0xEC) & 0x8000000) || !(0.0f < *FLOATS(model + 0x1FC)))) return;
    if ((MEM32(model + 0x1CC) & banned) || (MEM32(model + 0x1C8) & needed) != needed) return;
    if ((flags & 0x8000600) && (kind(who) & 16)) return;
    if (flags & 0x8000100) mark(who);
    if (flags & 0x8000000) colour = fading(who);
    if ((flags & 0x4000) && !MEM8(who + 0x208)) return;
    g_esp = base;
    MEM32(model + 0x2AC) = MEM32(who + 0x1E4);
    MEM32(model + 0x2B8) = MEM32(who + 0x1F4);
    MEM32(model + 0x2B0) = MEM32(who + 0x1E8);
    MEM32(model + 0x2B4) = MEM32(who + 0x1FC);
    MEM32(0x6DC998) = 2;
    MEM32(0x6DC99C) = MEM32(start + 16);
    MEM8(FRESH_TURN) = 0;
    turn(who);
    int hands = (kind(who) & 16) && !(flags & 0x1000000);
    if (hands) view_of_hands(who, base);
    memcpy(VARIABLE(0x877D25C), GPTR(who + 0x1D68), 16);
    copy_pose(POSES, who + 0xD48);
    copy_pose(POSES + 0x48, who + 0xD90);
    copy_pose(POSES + 0x90, who + 0xDD8);
    MEM32(0x6DC9B4) = MEM32(who + 0xD40);
    MEM32(0x6DC9B8) = MEM32(who + 0xD44);
    MEM32(0x6DC9B0) = MEM32(who + 0xD3C);
    uint32_t list = model + 0x2014, count = MEM32(model + 0x2010), from = MEM32(who + 0x1BC), place = base + 0x14;
    if (count > 0x126 || !bones(BONES, list, count, from)) {
        PUSH32(g_esp, from);
        PUSH32(g_esp, count);
        PUSH32(g_esp, list);
        g_ecx = BONES;
        RECOMP_CALL(sub_0040515A);
    }
    memcpy(GPTR(place), GPTR(who + 0x1DF0), 12);
    draw(model, colour, place, 0, needed, banned);
    if ((kind(who) & 16) && !(MEM32(FLAGS) & 0x1000000)) {
        depth_range(0.0f, 1.0f);
        RECOMP_CALL(sub_004034EF);
    }
    if (MEM32(FLAGS) & 0x8000100) {
        MEM8(MARK) = 0;
        MEM32(MARK_PICTURE) = 0;
    }
    g_esp = start + 4;
}

void sub_0040A6BE(void)
{
    uint32_t start = g_esp, entry = MEM32(start + 4), needed = MEM32(start + 8), banned = MEM32(start + 12), flags = MEM32(FLAGS);
    if (!cryo_native_on(0x0040A6BEu) || (flags & 0x10000000)) { sub_0040A6BE__lifted(); return; }
    uint32_t model = MEM32(entry + 0x58);
    g_esp = start + 4;
    if (!model) model = MEM32(MODELS) + 36444 * MEM32(entry + 0x54);
    if ((flags & 2) && (MEM32(model + 0xEC) & 0x200000) && (MEM8(MEM32(LIGHTS) + 264 * MEM32(LIGHT_NUMBER) + 0x8C) & 64)) return;
    if ((MEM32(model + 0x1CC) & banned) || (MEM32(model + 0x1C8) & needed) != needed) return;
    if (MEM8(entry + 17)) {
        memmove(GPTR(TURN), GPTR(entry + 20), 36);
        MEM8(FRESH_TURN) = 1;
    }
    copy_pose(POSES, entry + 0x6C);
    MEM32(0x6DC9B0) = MEM32(entry + 0xB4);
    g_esp = start - 0x64;
    draw(model, MEM32(entry + 0x50), entry + 0x38, MEM32(entry + 0x44), needed, banned);
    static const uint32_t none[16] = {~0u, 0xBF800000u, 0x3F800000u, 0, 0, 0x3F800000u, 0, 0x3F800000u, 0, 0, 8, 0, 0, 0, 0x3F800000u, 0};
    memcpy(GPTR(POSES), none, 64);
    MEM32(POSES + 0x44) = 5;
    MEM32(0x6DC9B0) = ~0u;
    MEM8(FRESH_TURN) = 0;
    g_esp = start + 4;
}
