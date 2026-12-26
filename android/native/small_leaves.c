/* Small bodies that are called very often:
 *   0x418770 (thunk 0x40730B) thiscall ()        length of a vector, in st0
 *   0x421200 (thunk 0x403F94) thiscall (from)    copy of a 3x3 matrix (three times the same bytes in the original)
 *   0x43DCC0 (thunk 0x404E08) thiscall (value)   append to an array of dwords that has room; growing is the lifted body's
 *   0x5ADAD0 (thunk 0x409A9D) cdecl (name)       number of a script variable, 0 when there is none
 *   0x551840 cdecl ()                            place and axes of every body are kept for the next frame
 *   0x538750 cdecl (body, time)                  state bits of a body: on the ground, asleep, moved away from the listener
 *   0x452820 (thunk 0x405925) thiscall (restart) stopwatch: seconds since its last start, in st0 */
#include "counter_clock.h"
#include "engine_math.h"

void sub_0040730B__lifted(void);
void sub_00403F94__lifted(void);
void sub_00404E08__lifted(void);
void sub_00409A9D__lifted(void);
void sub_00551840__lifted(void);
void sub_00538750__lifted(void);
void sub_00405925__lifted(void);

#define FLOATS(va) ((float *)GPTR(va))
#define ARG(n) MEM32(g_esp + 4 * (n))
enum { NAMES = 0x87C1998, NAME = 32, NAME_COUNT = 0x87E5998, BODIES = 0x8782C24, BODY_COUNT = 0x8782C2C, BODY = 8076, LISTENER = 0x8781080, STARTED = 0x8781074 };

void sub_0040730B(void)
{
    float32x4_t v = load_xyz(FLOATS(g_ecx));
    float square = dot_xyz(v, v);
    if (!cryo_native_on(0x0040730Bu) || square != square) { sub_0040730B__lifted(); return; }
    fp_push((double)sqrtf(square));
    g_esp += 4;
}

void sub_00403F94(void)
{
    uint32_t to = g_ecx, from = ARG(1);
    if (!cryo_native_on(0x00403F94u) || (to != from && to - from + 35 < 71)) { sub_00403F94__lifted(); return; }
    memmove(GPTR(to), GPTR(from), 36);
    g_eax = to;
    g_esp += 8;
}

void sub_00404E08(void)
{
    uint32_t list = g_ecx, count = MEM32(list + 8), at;
    if (!cryo_native_on(0x00404E08u) || (int32_t)count >= (int32_t)MEM32(list + 4)) { sub_00404E08__lifted(); return; }
    at = MEM32(list) + 4 * count;
    MEM32(list + 8) = count + 1;
    MEM32(at) = MEM32(ARG(1));
    g_eax = at;
    g_esp += 8;
}

void sub_00409A9D(void)
{
    if (!cryo_native_on(0x00409A9Du)) { sub_00409A9D__lifted(); return; }
    const char *name = GPTR(ARG(1)), *known = GPTR(NAMES);
    int32_t count = (int32_t)MEM32(NAME_COUNT);
    g_eax = 0;
    for (int32_t i = 0; i < count; ++i, known += NAME)
        if (*known == *name && !strcmp(known, name)) { g_eax = (uint32_t)i; break; }
    g_esp += 4;
}

void sub_00551840(void)
{
    if (!cryo_native_on(0x00551840u)) { sub_00551840__lifted(); return; }
    int32_t count = (int32_t)MEM32(BODY_COUNT);
    uint8_t *body = GPTR(MEM32(BODIES));
    for (int32_t i = 0; i < count; ++i, body += BODY) {
        memcpy(body + 0x1E14, body + 0x1DFC, 12);
        memcpy(body + 0x1E20, body + 0x1D78, 36);
    }
    g_esp += 4;
}

void sub_00538750(void)
{
    if (!cryo_native_on(0x00538750u)) { sub_00538750__lifted(); return; }
    uint32_t body = ARG(1), state = MEM32(body + 0x1F88), changed = 0, flags;
    float time = *FLOATS(g_esp + 8);
    if (state + 0x58 > body && body + 0x1F8C > state) { sub_00538750__lifted(); return; }
    g_esp += 4;
    /* The only caller (0x55AF40) goes through the table of bodies, two pages each: what this function and the loop around it read next */
    static const uint16_t read_next[] = {0x0C, 0xD0, 0x17C, 0xC6C, 0x1F20, 0x1F84};
    for (unsigned i = 0; i < sizeof read_next / sizeof *read_next; ++i) __builtin_prefetch(GPTR(body + 5 * BODY + read_next[i]));
    if (body + 3 * BODY - MEM32(BODIES) < BODY * MEM32(BODY_COUNT)) {
        uint32_t next = MEM32(body + 3 * BODY + 0x1F88);
        __builtin_prefetch(GPTR(next));
        __builtin_prefetch(GPTR(next + 0x40));
    }
    MEM32(body + 0x1F84) = 0;
    if (*FLOATS(state + 0x54) < 0.0f) return;
    flags = MEM32(state + 0x50);
    if (*FLOATS(STARTED) <= 0.0f && !(flags & 1)) changed |= 1, flags |= 1;
    if (*FLOATS(body + 12) > *FLOATS(body + 16)) {
        changed |= 0x20;
        if (MEM32(state) & 0x20) { MEM32(state + 8) = 0; MEM8(state + 4) = 0; MEM8(state + 0x40) = 0; }
    }
    if (MEM32(body + 0x17C) & 0x4000) {
        if (MEM8(body + 0xD0) & 1 && !(flags & 8)) changed |= 8, flags |= 8;
        if (!(flags & 2)) changed |= 2, flags = (flags | 2) & ~0x10u;
    } else if (!(flags & 0x10)) changed |= 0x10, flags = (flags | 0x10) & ~2u;
    MEM32(state + 0x50) = flags;
    float32x4_t listener = load_xyz(FLOATS(LISTENER)), away = vsubq_f32(listener, load_xyz(FLOATS(state + 0x44)));
    if (dot_xyz(away, away) > 589824.0f) { changed |= 0x80; store_xyz(FLOATS(state + 0x44), listener); }
    MEM32(body + 0x1F84) = changed;
    *FLOATS(state + 0x14) += time;
    float left = *FLOATS(state + 0x18) - time;
    *FLOATS(state + 0x18) = left < 0.0f ? 0.0f : left;
}

/* watch: frequency, first start, last start (64 bits each), a dword, number of calls. Switch 0x45282B (the call that reads the clock)
 * takes the host's clock instead of counter_clock.h. */
#ifndef FAST_WATCH
#define FAST_WATCH cryo_native_on(0x0045282Bu)
#endif
void sub_00405925(void)
{
    if (!cryo_native_on(0x00405925u)) { sub_00405925__lifted(); return; }
    uint32_t watch = g_ecx;
    int fast = FAST_WATCH;
    uint64_t now = fast ? counter_clock() : void_performance_counter();
    double seconds = 0.0;
    if (++MEM32(watch + 0x20) == 1) {
        MEM64(watch) = 10000000u;
        MEM64(watch + 8) = now;
        MEM64(watch + 16) = now;
    } else {
        if (fast && (int64_t)(now - MEM64(watch + 16)) < 0) now = MEM64(watch + 16);
        seconds = (float)((double)(int64_t)(now - MEM64(watch + 16)) / (double)(int64_t)MEM64(watch));
        if (MEM8(g_esp + 4)) MEM64(watch + 16) = now;
    }
    fp_push(seconds);
    g_esp += 8;
}
