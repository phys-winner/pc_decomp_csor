/* Matrices that the engine builds again and again from the same few numbers: a hit in a small table copies what the lifted body made of the same
 * bits, a miss runs it and keeps the result. All results are written every time, whoever changed them in between.
 *   0x495F60 (thunk 0x405A10) cdecl ()   projection, view, view as seen from the world, from the camera at 0x6D69E0
 *   0x47A860 (thunk 0x4012A3) cdecl ()   the lens of the things in hand: puts the lens of the world on a stack, sets another, then 0x495F60
 *   0x476280 (thunk 0x4034EF) cdecl ()   back to the lens on the stack, then 0x495F60. Both run for every part in hand of every pass
 *   0x495610 (thunk 0x409BD3) cdecl ()   the matrices of the light in hand, 0xB85FA8 to 0xB86127; several times per light and frame, and only the
 *                                        last of them depends on the camera (it is multiplied here). The light of the player stays lifted.
 * The tables belong to nobody: a second thread that comes along at the same time takes the lifted body. */
#include "engine_math.h"
#include <string.h>

void sub_00405A10__lifted(void);
void sub_004012A3__lifted(void);
void sub_004034EF__lifted(void);
void sub_00409BD3__lifted(void);
void sub_00407CE8(void);
void sub_006117C0(void);
void void_cryo_aspect_viewmodel(void);        /* tools/aspect_seams.py puts it into the lifted body of 0x47A860 */
void void_cryo_viewmodel_shift(float shift[2]); /* off-centre term, which the seam at the end of 0x494B90 writes into the projection */

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

#define FLOATS(va) ((float *)GPTR(va))
#define VARIABLE(name) (0x87E1998u + 4 * MEM32(name))
enum { EYE = 0x6D69E0, TURNED = 0x6D6A50, ANGLE = 0x6D6A5C, SECOND = 0x6D6A60, THIRD = 0x6D6A64, WIDE = 0x6D6A68, HIGH = 0x6D6A6C, AXES = 0x8860A9C,
       VIEW = 0xB85D28, INVERSE = 0xB85E28, LIGHT = 0xB85FA8, LIGHT_SEEN = 0xB860E8, LIGHT_LAST = 0xB860A8, STACK = 0x1BC98F0, LIGHTS = 0x6BAF08 };

static uint8_t busy;
static inline int enter(void) { return !__atomic_exchange_n(&busy, 1, __ATOMIC_ACQUIRE); }
static inline void leave(void) { __atomic_store_n(&busy, 0, __ATOMIC_RELEASE); }

/* what the C library looks at beside its argument */
static inline uint32_t mode(void) { return (uint32_t)g_fpu_cw | (g_mxcsr & 0xFFC0u) << 16 | (MEM32(0x88633E4u) != 0) << 13 | (MEM32(0x88633F4u) != 0) << 14; }

static int all_finite(const uint32_t *words, int count)
{
    int fine = 1;
    for (int i = 0; i < count; ++i) fine &= (words[i] & 0x7F800000u) != 0x7F800000u;
    return fine;
}

enum { CAMERAS = 8, CAMERA_KEY = 12 };
static struct { uint32_t key[CAMERA_KEY], used, matrices[48], inverse[16], axes[9]; } cameras[CAMERAS];
static uint32_t next_camera;

static void camera(uint32_t S)
{
    uint32_t key[CAMERA_KEY];
    memcpy(key, GPTR(WIDE), 8);                             /* what differs most often comes first */
    memcpy(key + 2, GPTR(EYE), 12);
    memcpy(key + 5, GPTR(TURNED), 12);
    key[8] = MEM32(VARIABLE(0x877DEC0u));
    key[9] = mode();
    float shift[2];
    void_cryo_viewmodel_shift(shift);
    memcpy(key + 10, shift, 8);
    for (int i = 0; i < CAMERAS; ++i) if (cameras[i].key[0] == key[0] && cameras[i].used && !memcmp(cameras[i].key, key, sizeof key)) {
        memcpy(GPTR(VIEW), cameras[i].matrices, sizeof cameras[i].matrices);
        memcpy(GPTR(INVERSE), cameras[i].inverse, sizeof cameras[i].inverse);
        memcpy(GPTR(AXES), cameras[i].axes, sizeof cameras[i].axes);
        g_esp = S + 4;
        return;
    }
    g_esp = S;
    sub_00405A10__lifted();
    uint32_t i = next_camera;
    cameras[i].used = 0;
    memcpy(cameras[i].matrices, GPTR(VIEW), sizeof cameras[i].matrices);
    memcpy(cameras[i].inverse, GPTR(INVERSE), sizeof cameras[i].inverse);
    memcpy(cameras[i].axes, GPTR(AXES), sizeof cameras[i].axes);
    if (!all_finite(key, 9) || !all_finite(cameras[i].matrices, 48) || !all_finite(cameras[i].inverse, 16)) return;
    memcpy(cameras[i].key, key, sizeof key);
    cameras[i].used = 1;
    next_camera = (i + 1) % CAMERAS;
}

void sub_00405A10(void)
{
    if (!cryo_native_on(0x00405A10u) || !enter()) { sub_00405A10__lifted(); return; }
    camera(g_esp);
    leave();
}

/* (float)tan(half of the angle) by the C library; -1 for an angle that no lens has */
static float tangent(uint32_t S)
{
    static struct { uint32_t angle, mode; float is; } known[4];
    static uint32_t next;
    float half = (float)((double)*FLOATS(ANGLE) * 0.5);
    uint32_t angle = sse_u32(half), now = mode();
    if (!(half > 0.001f && half < 1.5f)) return -1.0f;
    for (int i = 0; i < 4; ++i) if (known[i].angle == angle && known[i].mode == now) return known[i].is;
    g_esp = S - 0x10;
    fp_push((double)half);
    RECOMP_CALL(sub_006117C0);
    float is = (float)fp_pop();
    known[next].angle = angle;
    known[next].mode = now;
    known[next].is = is;
    next = (next + 1) & 3;
    return is;
}

void sub_004012A3(void)
{
    uint32_t S = g_esp, data = MEM32(STACK), ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi, old[3];
    int32_t count = (int32_t)MEM32(STACK + 8);
    if (!cryo_native_on(0x004012A3u) || count < 0 || count >= (int32_t)MEM32(STACK + 4) - 2 || !enter()) { sub_004012A3__lifted(); return; }
    memcpy(old, GPTR(ANGLE), 12);
    *FLOATS(ANGLE) = (float)((double)(float)((double)*FLOATS(VARIABLE(0x877DEBCu)) / (double)*FLOATS(VARIABLE(0x877D2A0u))) * 0.01745329238474369);
    float t = tangent(S);
    if (t < 0.0f) {
        memcpy(GPTR(ANGLE), old, 12);
        leave();
        g_esp = S;
        sub_004012A3__lifted();
        return;
    }
    MEM32(data + 4 * (uint32_t)count) = old[0];
    MEM32(data + 4 * (uint32_t)count + 4) = old[2];
    MEM32(data + 4 * (uint32_t)count + 8) = old[1];
    MEM32(STACK + 8) = (uint32_t)count + 3;
    MEM32(SECOND) = 0x3FAAAAABu;                            /* 4 / 3 */
    MEM32(THIRD) = 0x3F800000u;
    *FLOATS(WIDE) = (float)(1.0 / (double)t);
    *FLOATS(HIGH) = (float)(1.3333333730697632 / (double)t);
    void_cryo_aspect_viewmodel();
    camera(S);
    leave();
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
}

void sub_004034EF(void)
{
    uint32_t S = g_esp, last = MEM32(STACK) + 4 * MEM32(STACK + 8), ebx_ = g_ebx, ebp_ = g_ebp, esi_ = g_esi, edi_ = g_edi, old = MEM32(ANGLE);
    if (!cryo_native_on(0x004034EFu) || !enter()) { sub_004034EF__lifted(); return; }
    MEM32(ANGLE) = MEM32(last - 12);
    float t = tangent(S);
    if (t < 0.0f) {
        MEM32(ANGLE) = old;
        leave();
        g_esp = S;
        sub_004034EF__lifted();
        return;
    }
    MEM32(SECOND) = MEM32(last - 4);
    MEM32(THIRD) = MEM32(last - 8);
    MEM32(STACK + 8) -= 3;
    *FLOATS(WIDE) = *FLOATS(THIRD) / t;
    *FLOATS(HIGH) = *FLOATS(SECOND) / t;
    camera(S);
    leave();
    g_ebx = ebx_; g_ebp = ebp_; g_esi = esi_; g_edi = edi_;
}

enum { LIGHT_MEMOS = 64, LIGHT_KEY = 22 };
static struct { uint32_t key[LIGHT_KEY], used, matrices[80], axes[9]; } lights[LIGHT_MEMOS];

/* The numbers that the matrices of a light come from; its owner in the list of the emitters turns it */
static void light_key(uint32_t light, uint32_t owner, uint32_t *key)
{
    memcpy(key, GPTR(light), 12);
    memcpy(key + 3, GPTR(light + 0x30), 12);
    memcpy(key + 6, GPTR(light + 0x48), 16);                /* two angles, how far back, radius */
    key[10] = mode();
    key[11] = (MEM32(light + 0x8C) & 4) | (owner != 0);
    if (owner) memcpy(key + 12, GPTR(owner + 0x28), 36);
    else memset(key + 12, 0, 40);
    key[21] = 0;
}

void sub_00409BD3(void)
{
    uint32_t S = g_esp, number = MEM32(LIGHTS + 0xCC), light = MEM32(LIGHTS + 0x0C) + 0x108 * number, owner = 0, key[LIGHT_KEY], after[LIGHT_KEY];
    uint32_t i = number % LIGHT_MEMOS;
    if (!cryo_native_on(0x00409BD3u) || MEM8(light + 0x8C) & 0x40 || !enter()) { sub_00409BD3__lifted(); return; }
    if ((int32_t)MEM32(light + 0x88) > 0) {
        g_esp = S - 0xA8;
        PUSH32(g_esp, MEM32(light + 0x88));
        g_ecx = 0x1F81020u;
        RECOMP_CALL(sub_00407CE8);
        if ((int32_t)g_eax >= 0) owner = MEM32(0x4AD1460u) + 0x484 * g_eax;
        g_esp = S;
    }
    light_key(light, owner, key);
    if (lights[i].used && !memcmp(lights[i].key, key, sizeof key)) {
        memcpy(GPTR(LIGHT), lights[i].matrices, sizeof lights[i].matrices);
        if (!owner) memcpy(GPTR(AXES), lights[i].axes, sizeof lights[i].axes);
        multiply_4x4(FLOATS(LIGHT_SEEN), FLOATS(INVERSE), FLOATS(LIGHT_LAST));
        leave();
        g_esp = S + 4;
        return;
    }
    sub_00409BD3__lifted();
    light_key(light, owner, after);                         /* an angle of 0 becomes another one on the way */
    lights[i].used = 0;
    memcpy(lights[i].matrices, GPTR(LIGHT), sizeof lights[i].matrices);
    memcpy(lights[i].axes, GPTR(AXES), sizeof lights[i].axes);
    if (!memcmp(key, after, sizeof key) && all_finite(key, 10) && all_finite(key + 12, 9) && all_finite(lights[i].matrices, 80)) {
        memcpy(lights[i].key, key, sizeof key);
        lights[i].used = 1;
    }
    leave();
}
