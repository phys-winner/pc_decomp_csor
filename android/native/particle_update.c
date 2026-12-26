/* All particles of the frame, 0x51E210 (no arguments): age, colour towards its target, movement by the speeds, place on the owner's
 * path, the variables of the script and the script of the kind; then dead particles leave the array (the last one takes the place).
 *
 * The scripts and everything that touches other systems stay guest calls with the original's stack addresses. The small leaves are
 * done in place: 0x409A98 (four values towards targets), 0x40A0DD (is the place inside the world), 0x40829C and 0x40AAEC (3 and 9
 * values into variables). They compute float + float or a double expression that is rounded once, as the lift does. */
#include "engine_math.h"
#include <string.h>

void sub_0051E210__lifted(void);
void sub_0040B258(void); void sub_004097E1(void); void sub_0060E580(void); void sub_00407CE8(void); void sub_004021A3(void);
void sub_0040A880(void); void sub_00403E3B(void); void sub_004098C2(void); void sub_00403279(void);

enum { ARRAY = 0x1BC0E7C, COUNT = 0x1BC0E84, PARTICLE = 0x114, KINDS = 0x1BC0E5C, KIND = 0x70, VARIABLES = 0x87E1998, TIME = 0x877C52C, STEP = 0x877C520,
       RESULT = 0x877C70C, ATTACHED = 0x87B8D78, ENTITIES = 0x6BA3BC, ENTITY = 6140, ROOMS = 0x4AD1460, ROOM = 1156, FRAME = 0xB8, PATH = 0x5C };
#define F32(va) (*(float *)GPTR(va))
#define VAR(index_at) F32(VARIABLES + 4 * MEM32(index_at))

static inline void push(uint32_t v) { g_esp -= 4; MEM32(g_esp) = v; }
static inline void pushf(float v) { g_esp -= 4; F32(g_esp) = v; }
static inline void call(void (*f)(void)) { push(RECOMP_RETADDR); f(); }
static inline void on(uint32_t object, void (*f)(void)) { g_ecx = object; call(f); }

static void yield(void)
{
    if (__builtin_expect(++g_backedges >= RECOMP_YIELD_EVERY, 0) && recomp_yield_hook) {
        g_backedges = 0;
        recomp_yield_hook();
    }
}

/* 0x409A98: an unordered comparison goes down and never ends at the target. */
static inline void approach(uint32_t at, uint32_t target_at, float step)
{
    float32x4_t v = vld1q_f32(&F32(at)), target = vld1q_f32(&F32(target_at)), s = vdupq_n_f32(step);
    uint32x4_t below = vcltq_f32(v, target);
    float32x4_t moved = vbslq_f32(below, vaddq_f32(v, s), vsubq_f32(v, s));
    uint32x4_t past = vbslq_u32(below, vcgtq_f32(moved, target), vcltq_f32(moved, target));
    vst1q_f32(&F32(at), vbslq_f32(past, target, moved));
}

/* 0x40A0DD */
static inline int inside(uint32_t place)
{
    float x = F32(place), z = F32(place + 8), top = F32(0x6805F8);
    return x >= 0.0f && F32(place + 4) >= F32(0x67A514) && z >= 0.0f && x < top && z < top;
}

static inline void publish(uint32_t index_at, uint32_t from, int n)
{
    uint32_t to = VARIABLES + 4 * MEM32(index_at);
    for (int i = 0; i < n; ++i) MEM32(to + 4 * i) = MEM32(from + 4 * i);
}

static inline void script(uint32_t procedure, uint32_t p)
{
    push(p); push(procedure);
    call(sub_0040A880);
    g_esp += 8;
}

/* The place on the path of the entity that carries the particle. */
static void follow(uint32_t p, float time, uint32_t frame)
{
    uint32_t entity, room, path = frame + PATH;
    push(0x5C); push(0); push(path);
    call(sub_0060E580);
    g_esp += 12;
    entity = MEM32(p + 0xDC) * ENTITY + MEM32(ENTITIES);
    push(MEM32(p + 0xA8));
    on(0x1F81020, sub_00407CE8);
    room = g_eax * ROOM + MEM32(ROOMS);
    push(0); pushf(1.0f); push(path); pushf(time);
    pushf(-F32(entity + 0xFC)); pushf(-F32(entity + 0xF8)); pushf(-F32(entity + 0xF4));
    on(entity, sub_004021A3);
    double x = F32(path), y = F32(path + 4), z = F32(path + 8);
    float to[3], turned[3];
    for (int i = 0; i < 3; ++i) {
        const float *m = &F32(entity + 0x124 + 12 * i);
        to[i] = (float)((y * (double)m[1] + x * (double)m[0]) + z * (double)m[2]);
    }
    for (int i = 0; i < 3; ++i) {
        const float *m = &F32(room + 4 + 4 * i);
        turned[i] = (float)(((double)to[1] * (double)m[3] + (double)to[0] * (double)m[0]) + (double)to[2] * (double)m[6]);
    }
    for (int i = 0; i < 3; ++i) turned[i] = F32(p + 0xC + 4 * i) + turned[i];
    for (int i = 0; i < 3; ++i) F32(p + 0x18 + 4 * i) = turned[i];
}

static void leave(uint32_t p, uint32_t number)
{
    uint32_t last = MEM32(KINDS) + KIND * MEM32(p), attached, count;
    last = MEM32(last + 0x60);
    if (last) {
        publish(0x877D228, p + 0x18, 3);
        script(last, p);
    }
    if (MEM32(p + 0x74)) {
        push(p + 0x74);
        call(sub_004098C2);
        g_esp += 4;
        MEM32(p + 0x74) = 0;
    }
    attached = MEM32(p + 0xD0);
    if ((int32_t)attached > 0) {
        push(attached);
        on(ATTACHED, sub_00403279);
    }
    count = MEM32(COUNT);
    if (number != count - 1) memmove(GPTR(MEM32(ARRAY) + PARTICLE * number), GPTR(MEM32(ARRAY) + PARTICLE * (count - 1)), PARTICLE);
    MEM32(COUNT) -= 1;
    MEM32(0x6DCB78) = 0;
    MEM32(0x6DCB7C) = 0;
}

/* 1: the particle stays */
static int update(uint32_t p, uint32_t frame)
{
    const uint32_t place = p + 0x18;
    while ((int32_t)MEM32(p + 0x64) < (int32_t)MEM32(p + 0x68) && inside(place)) {
        uint32_t carrier, ground;
        float time = 0.0f, dt;
        int carried = 0;
        if ((MEM32(p + 4) & 0x8000) || MEM32(p + 0xD0)) return 1;
        MEM32(RESULT) = 0;
        MEM32(0x877C518) = MEM32(p + 0x64);
        uint32_t end_at = MEM32(0x877D0A8);
        VAR(0x877D0A4) = (float)(int32_t)MEM32(p + 0x64);
        F32(VARIABLES + 4 * end_at) = (float)(int32_t)MEM32(p + 0x68);
        carrier = MEM32(p + 0xDC);
        if (carrier) {
            time = (float)((double)(int32_t)MEM32(p + 0x64) / *(const double *)GPTR(0x67C748));
            carried = F32(carrier * ENTITY + MEM32(ENTITIES) + 0x17F4) > time;
        }
        dt = F32(TIME);
        for (int i = 0; i < 12; i += 4) {
            float speed = F32(p + 0x3C + i) + F32(p + 0x24 + i);
            F32(place + i) = dt * speed + F32(place + i);       /* two roundings: the product went through a float */
        }
        for (int i = 0; i < 12; i += 4) F32(p + 0x54 + i) = (float)((double)F32(p + 0x30 + i) * (double)dt + (double)F32(p + 0x54 + i));
        if (carried) follow(p, time, frame);
        publish(0x877D228, place, 3);
        publish(0x877D078, p + 0xB8, 3);
        publish(0x877D210, p + 0xAC, 9);
        script(MEM32(MEM32(KINDS) + KIND * MEM32(p) + 0x4C), p);
        if (MEM32(RESULT) == 0x114) {
            float bottom = F32(0x683B50);
            MEM32(RESULT) = 0;
            ground = MEM32(p + 4) & 1;
            if (ground ? bottom > F32(p + 0x1C) : bottom < F32(p + 0x1C)) {
                F32(p + 0x1C) = bottom;
                MEM32(p + 0x68) = MEM32(p + 0x64) = ~0u;
            }
        }
        if (MEM32(RESULT) && !carried) {
            push(0); push(0); push(p);
            call(sub_00403E3B);
            g_esp += 12;
        }
        if ((int32_t)MEM32(p + 0x64) >= 0) return 1;
        yield();
    }
    return 0;
}

void sub_0051E210(void)
{
    uint32_t entry = g_esp, frame = entry - FRAME;
    if (!cryo_native_on(0x0051E210u)) { sub_0051E210__lifted(); return; }
    g_esp = entry + 4;
    if (VAR(0x877DE58) != 0.0f || MEM32(VARIABLES + 4 * MEM32(0x877D1B4))) return;
    g_esp = frame;
    for (int32_t number = 0; number < (int32_t)MEM32(COUNT); ++number, yield()) {
        uint32_t p = MEM32(ARRAY) + PARTICLE * (uint32_t)number, index_at, attached;
        VAR(0x877D21C) = (float)number;
        MEM32(p + 0x6C) -= MEM32(STEP);
        if ((int32_t)MEM32(p + 0x6C) > 0) continue;
        attached = MEM32(p + 0xD0);
        if (attached) {
            push(attached);
            on(ATTACHED, sub_0040B258);
            if (g_eax) {
                uint32_t object = g_eax;
                push(0);
                on(object, sub_004097E1);
            }
        }
        index_at = MEM32(0x877D18C);
        F32(VARIABLES + 4 * index_at) = (float)(int32_t)(p + 0x18);
        MEM32(p + 0x64) += MEM32(STEP);
        approach(p + 0x94, p + 0x84, F32(TIME) + F32(TIME));
        if (!update(p, frame)) leave(p, (uint32_t)number--);
    }
    VAR(0x877D18C) = 0.0f;
    g_esp = entry + 4;
}
