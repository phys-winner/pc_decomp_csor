/* 0x4B4290 (thunk 0x408AC6) cdecl (model, faces, batches): the visible faces of a model or a sector, already sorted, become draw batches.
 *
 * model: box offset +0xEC, corners +0x188, faces +0x190 (0x34 bytes), per face +0x194 (0x48 bytes, light map first) and +0x1A4 (mask),
 * materials +0x238 (0x268 bytes), corner numbers +0x470 (u16), triangles +0x480 (3 numbers), triangles of a face +0x490 {first, count}.
 * face: flags +0x24, texture +0x28, value +0x30. batch: 0x6C bytes, see below. faces and batches: {array, room, count}.
 *
 * Only the first triangle of a face can start a batch, because all that is compared belongs to the face. The other triangles only
 * grow the box and the range of numbers; the original did all comparisons for each triangle again. */
#include "engine_math.h"

void sub_00408AC6__lifted(void);
void sub_004064D3(void);
void sub_0040BF73(void);
void sub_00407270(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { FACE = 0x34, FACE_LIGHT = 0x48, MATERIAL = 0x268, BATCH = 0x6C, CAMERA = 0x6D69E0, FRAME = 0x877C524, TOTAL = 0xB8E6C4 };
enum { TEXT_OVERFLOW = 0x680F28 };      /* "Flush buffer overflow" */
#define FLOATS(va) ((float *)GPTR(va))

struct batch {
    uint32_t zero;
    float centre[3], low[3], high[3], distance;
    uint32_t zero2, one, triangles, first_index;
    int32_t lowest, highest;
    uint32_t texture;
    int32_t light_map;
    uint32_t material, own_material, value, zero3, frame, changes, flags, mask;
};
_Static_assert(sizeof(struct batch) == BATCH, "batch");

struct corners { const int32_t *triangles; const uint16_t *numbers; const float *points; };

MATH void grow(float32x4_t *low, float32x4_t *high, const struct corners *c, const int32_t *triangle)
{
    for (int i = 0; i < 3; ++i) grow_box(low, high, load_xyz(c->points + 3 * c->numbers[triangle[i]]));
}

/* Only a continuation contributes to the range of corner indices. Both limits start
 * at zero, making a zero fourth lane neutral for both reductions. The bounds
 * include the first triangle. Flush them before a call can move the array. */
struct limits {
    struct batch *batch;
    float32x4_t low, high;
    int32x4_t lowest, highest;
};

MATH void flush_limits(const struct limits *v)
{
    struct batch *b = v->batch;
    if (!b) return;
    store_xyz(b->low, v->low);
    store_xyz(b->high, v->high);
    b->lowest = vminvq_s32(v->lowest);
    b->highest = vmaxvq_s32(v->highest);
}

static void finish(struct batch *b, const float *offset)
{
    float32x4_t move = load_xyz(offset), low = vaddq_f32(load_xyz(b->low), move), high = vaddq_f32(load_xyz(b->high), move);
    store_xyz(b->low, low);
    store_xyz(b->high, high);
    store_xyz(b->centre, vmulq_n_f32(vaddq_f32(high, low), 0.5f));
}

void sub_00408AC6(void)
{
    uint32_t entry = g_esp, model = MEM32(entry + 4), faces = MEM32(entry + 8), out = MEM32(entry + 12);
    if (!cryo_native_on(0x00408AC6u)) { sub_00408AC6__lifted(); return; }
    uint32_t ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    const struct corners c = {GPTR(MEM32(model + 0x480)), GPTR(MEM32(model + 0x470)), GPTR(MEM32(model + 0x188))};
    const uint8_t *all = GPTR(MEM32(model + 0x190)), *lights = GPTR(MEM32(model + 0x194)), *materials = GPTR(MEM32(model + 0x238));
    const uint32_t *masks = GPTR(MEM32(model + 0x1A4)), *ranges = GPTR(MEM32(model + 0x490)), *first_index = GPTR(MEM32(0xB8E760));
    const uint16_t *list = GPTR(MEM32(faces));
    uint32_t texture = ~0u, value = ~0u, group = 0;
    int32_t style = -1, light_map = -1, count = (int32_t)MEM32(faces + 8);
    struct limits v = {0};
    MEM32(out + 8) = 0;
    for (int32_t i = 0; i < count; ++i) {
        uint32_t number = list[i], n = ranges[2 * number + 1], first = ranges[2 * number], changes = 0, from = 0;
        if (i + 6 < count) __builtin_prefetch(all + FACE * list[i + 6] + 0x24);
        if (!n) continue;
        const uint32_t *face = (const uint32_t *)(all + FACE * number);
        uint32_t flags = face[0x24 / 4], own = flags >> 24 & 0x3F, mine = own;
        int32_t mode = flags & 0x3000, light = *(const int16_t *)(lights + FACE_LIGHT * number);
        const int32_t *triangle = c.triangles + 3 * first;
        /* Compare bump and shine as one pair of state bits.
         * A negative light map takes the next face's map without splitting. */
        changes = (style >= 0 && style != mode) || (light_map >= 0 && light_map != light) || face[0x28 / 4] != texture;
        style = mode;
        light_map = light;
        texture = face[0x28 / 4];
        if ((flags & 0x11000) == 0x1000 && face[0x30 / 4] != value) { changes = 1; value = face[0x30 / 4]; }
        if (*(const uint32_t *)(materials + MATERIAL * own + 0x40) & 0x200) mine = 0;
        if (group != mine) { changes |= 4; group = mine; }
        uint32_t own_material = !mine && own ? *(const uint32_t *)(materials + MATERIAL * own + 0x70) : 0;
        if (changes) {
            flush_limits(&v);
            v.batch = NULL;
            struct batch fresh = {
                .low = {3.4028234663852886e38f, 3.4028234663852886e38f, 3.4028234663852886e38f},
                .high = {-3.4028234663852886e38f, -3.4028234663852886e38f, -3.4028234663852886e38f},
                .one = 1, .triangles = 1, .first_index = first_index[first], .texture = texture, .light_map = light,
                .material = *(const uint32_t *)(materials + MATERIAL * mine + 0x70), .own_material = own_material, .value = face[0x30 / 4],
                .changes = changes | ((flags & 0x1000) >> 4), .flags = flags, .mask = masks[number],
            };
            float32x4_t low = load_xyz(fresh.low), high = load_xyz(fresh.high);
            grow(&low, &high, &c, triangle);
            store_xyz(fresh.low, low);
            store_xyz(fresh.high, high);
            from = 1;
            if ((int32_t)MEM32(out + 8) >= 399) {
                g_esp = entry - 0xEC;
                PUSH32(g_esp, TEXT_OVERFLOW);
                RECOMP_CALL(sub_004064D3);
            }
            if ((int32_t)MEM32(out + 8) < (int32_t)MEM32(out + 4)) {
                memcpy(GPTR(MEM32(out) + BATCH * MEM32(out + 8)), &fresh, BATCH);
                MEM32(out + 8) += 1;
            } else {                                                        /* the array grows */
                memcpy(GPTR(entry - 0x6C), &fresh, BATCH);
                g_esp = entry - 0xEC;
                PUSH32(g_esp, entry - 0x6C);
                g_ecx = out;
                RECOMP_CALL(sub_0040BF73);
            }
            if (n == 1) continue;
        }
        if (!v.batch) {
            v.batch = GPTR(MEM32(out) + BATCH * MEM32(out + 8) - BATCH);
            v.low = load_xyz(v.batch->low);
            v.high = load_xyz(v.batch->high);
            v.lowest = v.highest = vdupq_n_s32(0);
        }
        for (uint32_t t = from; t < n; ++t) {
            const int32_t *corner = triangle + 3 * t;
            int32x4_t indices = {corner[0], corner[1], corner[2], 0};
            v.lowest = vminq_s32(v.lowest, indices);
            v.highest = vmaxq_s32(v.highest, indices);
            grow(&v.low, &v.high, &c, corner);
        }
        struct batch *batch = v.batch;
        batch->triangles += n - from;
        batch->flags &= flags;
        batch->mask &= masks[number];
        batch->value = face[0x30 / 4];
        batch->frame = MEM32(FRAME);
        if (!mine && own) batch->own_material = own_material;
    }
    flush_limits(&v);
    uint32_t made = MEM32(out + 8);
    for (uint32_t i = 0; (int32_t)i < (int32_t)made; ++i) {
        struct batch *b = GPTR(MEM32(out) + BATCH * i);
        finish(b, FLOATS(model + 0xEC));
        if (!nearest_corner(b->low, FLOATS(CAMERA), &b->distance)) {
            g_esp = entry - 0xEC;
            PUSH32(g_esp, CAMERA);
            g_ecx = MEM32(out) + BATCH * i + 0x10;
            RECOMP_CALL(sub_00407270);
            b->distance = (float)fp_pop();
        }
    }
    MEM32(TOTAL) += made;
    g_eax = made;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 4;
}
