/* The sprites and particles of a pass, 0x49BB70 (thunk 0x408F9E) cdecl (wanted flags, refused flags): for every kind of the list at
 * 0x8FAAB0 (see sprites.c) the material is set up once, then each record becomes a quad in the shared streams at 0x6D9740: its
 * script colour, a turned rectangle, and a normal of (fog, cos, sin).
 *
 * The lift spends 45 calls on a quad, ten of them sines and cosines of one angle. Here a quad is written in one go when the
 * streams have room; if one has to grow, the original's appends run in their order. Everything else stays a guest call. */
#include "engine_math.h"
#include "crt_trig.h"
#include <stdlib.h>

void sub_00408F9E__lifted(void);
void sub_00405925(void); void sub_0040616D(void); void sub_00404C41(void); void sub_0040B2D5(void); void sub_00407CE8(void);
void sub_004063ED(void); void sub_00409DEF(void); void sub_00405DD0(void); void sub_004040B1(void); void sub_00407BE4(void);
void sub_00406FA0(void); void sub_0040A010(void); void sub_0060E4A0(void); void sub_00409DBD(void); void sub_00405F8D(void);
void sub_0040B40B(void); void sub_004044C6(void); void sub_00408FE9(void); void sub_00405560(void); void sub_004039D6(void);
void sub_0060E280(void); void sub_0060E3B0(void);

enum { COUNT = 0x8FAAB4, KINDS = 0x8FAAC0, FIRST = 0x8FBAC0, NUMBERS = 0x8FB2C0, ORDER = 0x8FF2E4, RECORDS = 0x91F2E4, RECORD = 0x34,
       MATERIALS = 0x877E148, MATERIAL = 716, VARIABLES = 0x87E1998, CURRENT = 0x877D2E0, STAGE = 0x6DC820, OBJECTS = 0x1BC0E7C,
       INDICES = 0x6D9740, COLOURS = 0x6D9750, POSITIONS = 0x6D9760, NORMALS = 0x6D9780, COORDINATES = 0x6D97B0,
       BUFFER = 0x6DC978, STATES = 0x6BAF08, FORCED = 0x6DCAE4, REPLACED = 0x6DCAE8, PASSES = 0x6DC88C, ALPHA_TEST = 0x877E0D8 };
#define F32(va) (*(float *)GPTR(va))

static inline void push(uint32_t v) { g_esp -= 4; MEM32(g_esp) = v; }
static inline void call(void (*f)(void)) { push(RECOMP_RETADDR); f(); }
static inline void method(uint32_t object, uint32_t slot)       /* the arguments are pushed */
{
    recomp_func_t f = RECOMP_SITE_RESOLVE(MEM32(MEM32(object) + slot));
    g_ecx = object;
    call(f);
}
static inline void on(uint32_t object, void (*f)(void)) { g_ecx = object; call(f); }
static inline void variable(uint32_t index_at, float v) { F32(VARIABLES + 4 * MEM32(index_at)) = v; }

static void yield(void)
{
    if (__builtin_expect(++g_backedges >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
}

static void set_material(uint32_t number, uint32_t whole)
{
    push(whole); push(MEM32(CURRENT)); push(number);
    call(sub_00409DEF);
    g_esp += 12;
}

/* 0x409DEF with the material of the batch, then the one that it was replaced by. */
static uint32_t stage(uint32_t number, uint32_t whole)
{
    set_material(number, whole);
    if (!whole) MEM32(PASSES) = 0;
    if (MEM32(REPLACED)) {
        number = MEM32(REPLACED);
        MEM32(CURRENT) = MEM32(MATERIALS) + MATERIAL * number;
        set_material(number, 0);
    }
    return number;
}

static void draw(void)
{
    push(0); push(333); push(INDICES);
    call(sub_00405F8D);
    g_esp += 12;
}

static void empty(void)
{
    for (uint32_t at = INDICES + 8; at <= INDICES + 0xA8; at += 16) MEM32(at) = 0;
}

static inline int full(void) { return (int32_t)MEM32(INDICES + 8) >= 95872 || (int32_t)MEM32(POSITIONS + 8) >= 31996; }

static uint32_t parameter(uint32_t shader, uint32_t name)
{
    push(name);
    on(shader, sub_004040B1);
    return g_eax;
}

static void set_texture(uint32_t target, uint32_t name, uint32_t texture_at)
{
    push(name); push(MEM32(texture_at));
    call(sub_0040B40B);
    g_esp += 8;
    push(g_eax);
    method(target, 0x34);
}

static uint32_t to_int(double x)
{
    fp_push(x);
    call(sub_0060E4A0);
    return g_eax;
}

static float turn(double angle, void (*f)(void))
{
    fp_push(angle);
    call(f);
    return (float)fp_pop();
}

static inline int room(uint32_t stream, uint32_t more)
{
    int64_t count = (int32_t)MEM32(stream + 8);
    return count >= 0 && count + more <= (int32_t)MEM32(stream + 4);
}

/* CRYO_SNOW_CUT (default 1, 0 = whole quads): the quads of snowflakes shrink to the part of their picture that has flakes. snowflakes01.tga is 256 x 256, everything that is not
 * fully transparent lies in x 12 to 143, y 9 to 153; the rest costs a texture read for each pixel and changes nothing. Place and texture coordinate of a corner move
 * together, so every flake stays where it was. The limits have room for what smaller mip levels spread: level 2 at most, and level 3 at most. The level follows from
 * the size on the screen: 1200 x 540 has 480 pixels for a slope of 1 (par_WorldViewProj 0.8), here it is taken with 300, and half a level is kept free; smaller
 * quads stay whole. The depth of a quad is positive in front of the eye, in the record it has the other sign.
 * Only the material particle_snowstorm (it blends, writes no depth) with this texture; particle_plankton has the same texture, but does not blend.
 * materials: name +0. textures: 272 bytes each at [0x6BA24C], name +0. */
extern void void_log(const char *fmt, ...);
int cryo_snow_cut = -1;                 /* -1: not asked yet */
static struct { uint32_t material, texture; int yes, told; } flakes;    /* the last answer, for one pass: another level can use the numbers again */

static int holds(uint32_t at, const char *word, int whole)      /* word in lower case */
{
    const char *text = (const char *)GPTR(at);
    for (int from = 0; from < 96 && text[from]; ++from) {
        int n = 0;
        for (; word[n]; ++n) {
            unsigned c = (uint8_t)text[from + n];
            if (c - 'A' < 26u) c += 'a' - 'A';
            if (c != (uint8_t)word[n]) break;
        }
        if (!word[n] && (!whole || !text[from + n])) return 1;
        if (whole) return 0;
    }
    return 0;
}

static int is_snow(void)
{
    uint32_t material = MEM32(CURRENT), texture = MEM32(0x6DC824);
    if (__builtin_expect(cryo_snow_cut < 0, 0)) {
        const char *e = getenv("CRYO_SNOW_CUT");
        cryo_snow_cut = !e || e[0] != '0';      /* 0: whole quads */
        void_log("[cryo] snowflake quads: %s\n", cryo_snow_cut ? "only the part with flakes" : "whole");
    }
    if (!cryo_snow_cut || !material || (int32_t)texture <= 0) return 0;
    if (material != flakes.material || texture != flakes.texture) {
        flakes.material = material;
        flakes.texture = texture;
        flakes.yes = holds(material, "particle_snowstorm", 1) && holds(MEM32(0x6BA24C) + 272 * texture, "snowflakes01", 0);
        if (flakes.yes && !flakes.told++) void_log("[cryo] snowflake quads: material %u, texture %u\n", (material - MEM32(MATERIALS)) / MATERIAL, texture);
    }
    return flakes.yes;
}

static void quad(uint32_t record, float fog, uint32_t frame)
{
    static const float whole[2][4][2] = {{{-1, 1}, {1, 1}, {1, -1}, {-1, -1}}, {{0, 0}, {1, 0}, {1, 1}, {0, 1}}};
#define CUT(l, t, r, b) {{{l / 128.0f - 1, 1 - t / 128.0f}, {r / 128.0f - 1, 1 - t / 128.0f}, {r / 128.0f - 1, 1 - b / 128.0f}, {l / 128.0f - 1, 1 - b / 128.0f}}, \
                         {{l / 256.0f, t / 256.0f}, {r / 256.0f, t / 256.0f}, {r / 256.0f, b / 256.0f}, {l / 256.0f, b / 256.0f}}}
    static const float level2[2][4][2] = CUT(6, 2, 150, 162), level3[2][4][2] = CUT(0, 0, 156, 172);
    static const uint8_t order[6] = {0, 1, 2, 0, 2, 3};
    float angle = F32(record + 0x20), width = F32(record + 0xC), height = F32(record + 0x10), cosine, sine, c = 1.0f, s = 0.0f;
    float m0, m1, m4, m5, at[4][3];
    uint32_t first = MEM32(POSITIONS + 8), colour = MEM32(record + 0x14);
    if (crt_trig_sse2() && crt_trig_ready(angle)) { cosine = (float)crt_cosine(angle); sine = (float)crt_sine(angle); }
    else { cosine = turn(angle, sub_0060E280); sine = turn(angle, sub_0060E3B0); }
    if ((double)fabsf(angle) > 0.001) { c = cosine; s = sine; }
    m0 = c * width; m1 = width * s; m4 = s * -height; m5 = c * height;
    const float (*corners)[2] = whole[0], (*coordinates)[2] = whole[1];
    if (is_snow() && F32(record + 8) < 0.0f) {
        float slope = fminf(fabsf(width), fabsf(height)) / -F32(record + 8);     /* half the size */
        if (slope >= 90.0f / 600.0f) { corners = level2[0]; coordinates = level2[1]; }
        else if (slope >= 45.0f / 600.0f) { corners = level3[0]; coordinates = level3[1]; }
    }
    for (int i = 0; i < 4; ++i) {
        double x = corners[i][0], y = corners[i][1];
        at[i][0] = (float)((((double)m4 * y + (double)m0 * x) + 0.0) + (double)F32(record));
        at[i][1] = (float)((((double)m1 * x + (double)m5 * y) + 0.0) + (double)F32(record + 4));
        at[i][2] = (float)(0.0 + (double)-F32(record + 8));
    }
    if (room(POSITIONS, 4) && room(COLOURS, 4) && room(COORDINATES, 4) && room(NORMALS, 4) && room(INDICES, 6)) {
        float *normal = (float *)GPTR(MEM32(NORMALS) + 12 * MEM32(NORMALS + 8));
        uint32_t *colours = (uint32_t *)GPTR(MEM32(COLOURS) + 4 * MEM32(COLOURS + 8)), *index = (uint32_t *)GPTR(MEM32(INDICES) + 4 * MEM32(INDICES + 8));
        uint32_t stored = MEM32(0x6D972C) == 10 ? (colour & 0xFF00FF00u) | (colour >> 16 & 0xFF) | (colour & 0xFF) << 16 : colour;
        memcpy(GPTR(MEM32(POSITIONS) + 12 * first), at, sizeof at);
        memcpy(GPTR(MEM32(COORDINATES) + 8 * MEM32(COORDINATES + 8)), coordinates, sizeof whole[1]);
        for (int i = 0; i < 4; ++i) { colours[i] = stored; normal[3 * i] = fog; normal[3 * i + 1] = cosine; normal[3 * i + 2] = sine; }
        for (int i = 0; i < 6; ++i) index[i] = first + order[i];
        MEM32(POSITIONS + 8) += 4; MEM32(COLOURS + 8) += 4; MEM32(COORDINATES + 8) += 4; MEM32(NORMALS + 8) += 4; MEM32(INDICES + 8) += 6;
        return;
    }
    for (int i = 0; i < 4; ++i) {                               /* temporaries in the frame of the original */
        memcpy(GPTR(frame + 0x8C), at[i], 12); push(frame + 0x8C); on(POSITIONS, sub_004044C6);
        push(colour); on(INDICES, sub_00408FE9);
        memcpy(GPTR(frame + 0x3C), coordinates[i], 8); push(frame + 0x3C); on(COORDINATES, sub_00405560);
        F32(frame + 0x30) = fog; F32(frame + 0x34) = cosine; F32(frame + 0x38) = sine; push(frame + 0x30); on(NORMALS, sub_004044C6);
    }
    push(first + 3); push(first + 2); push(first + 1); push(first);
    on(INDICES, sub_004039D6);
}

/* A new step of the material's animation; its textures go to the shader if they changed. */
static uint32_t restage(uint32_t record, uint32_t number, uint32_t shader, int second)
{
    uint32_t texture = MEM32(0x6DC824), changed;
    MEM32(0x877C518) = MEM32(record + 0x24);
    variable(0x877D0A4, (float)(int32_t)MEM32(record + 0x24));
    variable(0x877D0A8, (float)(int32_t)MEM32(record + 0x28));
    on(STAGE, sub_0040B2D5);
    if (!MEM32(FORCED)) number = stage(number, 0);
    changed = texture != MEM32(0x6DC824);
    if (full() || changed) {
        if ((int32_t)MEM32(INDICES + 8) > 0) { draw(); empty(); }
        if (changed) {
            uint32_t target;
            set_texture(parameter(shader, 63), 63, 0x6DC824);
            if ((target = parameter(shader, 65)) != 0) set_texture(target, 65, 0x6DC82C);
            if (second) {
                set_texture(parameter(shader, 64), 64, 0x6DC828);
                if ((target = parameter(shader, 66)) != 0) set_texture(target, 66, 0x6DC830);
            }
            push(1);
            method(shader, 0x34);
        }
    }
    return number;
}

static void ambient(uint32_t object)
{
    uint32_t from = 0x6D69E0;
    if ((int32_t)MEM32(object + 0xA8) > 0) {
        push(MEM32(object + 0xA8)); on(0x1F81020, sub_00407CE8);
        if ((int32_t)g_eax > 0) {
            push(MEM32(object + 0xA8)); on(0x1F81020, sub_00407CE8);
            from = g_eax * 1156 + MEM32(0x4AD1460) + 0x64;
        }
    }
    MEM32(0x6DC9A4) = MEM32(from); MEM32(0x6DC9A8) = MEM32(from + 4); MEM32(0x6DC9AC) = MEM32(from + 8);
}

static void set_white(uint32_t shader)
{
    push(0); push(0);
    for (int i = 0; i < 4; ++i) push(0x3F800000u);
    push(shader);
    call(sub_00406FA0);
}

/* The order of the records by the arguments of stage operation 58, if there is one. */
static void sort_records(uint32_t kind)
{
    uint32_t material = MEM32(CURRENT), step = MEM32(material + 0x2C4), by = 0xFFFFFFFFu, range = 0xFFFFFFFFu;
    for (int32_t i = 0; i < (int32_t)MEM32(material + 0x294); ++i, step += 48) {
        if (MEM32(step) != 58) continue;
        if (F32(step + 16) != 0.0f) {
            if (F32(step + 16) > 0.0f) range = to_int((double)F32(step + 16) * 1000.0);
            by = to_int(F32(step + 12));
        }
        break;
    }
    push(range); push(by); push(kind);
    call(sub_00409DBD);
    g_esp += 12;
}

static void finish(uint32_t shader) { method(shader, 0x2C); method(shader, 0x30); }

void sub_00408F9E(void)
{
    uint32_t entry = g_esp, frame = entry - 0x100, wanted = MEM32(entry + 4), refused = MEM32(entry + 8), shader = 0;
    uint32_t ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    if (!cryo_native_on(0x00408F9Eu)) { sub_00408F9E__lifted(); return; }
    if (F32(VARIABLES + 4 * MEM32(0x877E0A4)) != 0.0f || !MEM32(COUNT)) { g_esp = entry + 4; return; }
    if (!wanted) wanted = 64;
    if ((MEM32(COUNT + 4) & wanted) != wanted || (MEM32(COUNT + 8) & refused)) { g_esp = entry + 4; return; }
    g_esp = frame;
    flakes.material = 0;
    MEM32(entry - 0x48) = 0;
    push(1); on(entry - 0x68, sub_00405925); fp_pop();
    memmove(GPTR(0xB85E68), GPTR(0xB85D68), 64);
    for (int i = 0; i < 16; ++i) F32(0xB85DE8 + 4 * i) = F32(0xB85EE8 + 4 * i) = i % 5 ? 0.0f : 1.0f;
    push(1); push(64); on(STATES, sub_0040616D);
    call(sub_00404C41);
    for (int32_t k = 0; k < (int32_t)MEM32(COUNT); ++k, yield()) {
        uint32_t kind = MEM32(KINDS + 4 * k), first = ORDER + 4 * MEM32(FIRST + 4 * kind), record = RECORDS + RECORD * MEM32(first), object, flags;
        uint32_t number = MEM32(FORCED), sprites = MEM32(NUMBERS + 4 * kind);
        int second;
        if (!number) number = MEM16(record + 0x1C);
        if (!number) number = MEM32(0x1BB1FC0);
        flags = MEM32(MEM32(MATERIALS) + MATERIAL * number + 0x298);
        if ((flags & wanted) != wanted || (int32_t)(flags & refused) > 0 || (flags & 0x10)) continue;
        on(STAGE, sub_0040B2D5);
        if (shader) finish(shader);
        object = MEM32(OBJECTS) + 0x114 * MEM32(record + 0x2C);
        MEM32(0x877C518) = MEM32(record + 0x24);
        variable(0x877D0A4, (float)(int32_t)MEM32(record + 0x24));
        variable(0x877D0A8, (float)(int32_t)MEM32(record + 0x28));
        MEM32(CURRENT) = MEM32(MATERIALS) + MATERIAL * number;
        ambient(object);
        on(BUFFER, sub_004063ED);
        number = stage(number, 1);
        on(BUFFER, sub_00405DD0);
        shader = MEM32(MEM32(MEM32(MATERIALS) + MATERIAL * number + 0x2C0) + 0x44);
        if (!shader) goto end;
        second = parameter(shader, 64) != 0;
        if (MEM32(PASSES)) {
            MEM8(0x6DCB53) = 1;
            push(MEM32(PASSES)); on(MEM32(0x6DC890), sub_00407BE4);
            MEM32(PASSES) = 0;
        }
        if ((MEM32(MEM32(CURRENT) + 0x298) & 0x40000) && F32(VARIABLES + 4 * MEM32(ALPHA_TEST)) != 0.0f) {
            variable(ALPHA_TEST, 0.0f);
            set_white(shader);
            variable(ALPHA_TEST, 1.0f);
        } else set_white(shader);
        g_esp = frame;
        push(0); push(0); method(shader, 0x24);
        push(0); method(shader, 0x28);
        MEM32(0x877C55C) += sprites;
        on(INDICES, sub_0040A010);
        if (MEM32(MEM32(CURRENT) + 0x29C) & 0x400) sort_records(kind);
        for (uint32_t i = 0; (int32_t)i < (int32_t)sprites; ++i, yield()) {
            float fog = 0.0f;
            record = RECORDS + RECORD * MEM32(first + 4 * i);
            if (MEM32(MEM32(CURRENT) + 0x29C) & 0x400) {
                number = restage(record, number, shader, second);
                fog = F32(0x8826B50);
            }
            quad(record, fog, frame);
            if (full()) { draw(); empty(); }
        }
        draw();
    }
    if (shader) { push(0); method(shader, 0x34); finish(shader); }
end:
    push(0); push(64); on(STATES, sub_0040616D);
    MEM32(0x6DCB00) = MEM32(0x1BB2068);
    MEM32(0x6DCBAC) = 0;
    MEM32(0x6DCBB0) = 0;
    on(BUFFER, sub_004063ED);
    push(1); on(entry - 0x68, sub_00405925);
    F32(0x877C57C) = (float)(fp_pop() + (double)F32(0x877C57C));
    g_esp = entry + 4;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
}
