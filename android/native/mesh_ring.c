/* Meshes with bones or soft parts go through two rings of vertices and indices that all of them share.
 *   0x4B61F0 (thunk 0x401186) cdecl (model)   puts the mesh into its ring unless it is there, returns the ring
 *   0x4B5910 (thunk 0x40B794) cdecl (model)   writes it: the original appends every value to one of eleven lists by a call, interleaves
 *                                             the lists into another one and copies that into the mapped ring. Here one pass writes the ring.
 * The number of the ring at +60 goes up with every mesh that is put in, and the original takes a mesh for lost as soon as it differs: two of them
 * in view write each other anew all the time, although the ring still has both. Here a mesh with bones stays valid until the ring starts over.
 * Only this function writes that ring, and a mesh that is alone in it was never written again by the original either: the vertices do not change.
 * The other ring has several writers and vertices that move: there the rule of the original stays.
 * Own switch 004B622C for the longer life; CRYO_NATIVE_VERIFY=004B622C writes a mesh that is taken from the ring once more and compares. */
#include "native_rt.h"
#include <arm_neon.h>
#include <string.h>
#include <stdlib.h>

void sub_00401186__lifted(void);
void sub_0040B794__lifted(void);
void sub_0040B794(void);
void sub_0040B852(void);
void sub_00402BD5(void);
void void_log(const char *fmt, ...);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { BONES = 0xB8EAD8, SOFT = 0xB8EB50, INDEX_START = 0xB8E6D0, VERTEX_START = 0xB8E6CC, MARK_A = 0x6DC99C, MARK_B = 0x6DC998, COLOURS = 0x6D9750 };
/* the ring */
enum { R_VERTICES = 4, R_INDICES = 48, R_START_OVER = 52, R_NUMBER = 60, R_TOO_LARGE = 64, R_VERTEX = 68, R_INDEX = 72, R_WRITTEN = 84, R_WRITTEN_INDICES = 88 };
/* the model */
enum { M_FLAGS = 59 * 4, M_UV0 = 155 * 4, M_UV1 = 156 * 4, M_FACES = 157 * 4, M_PLACE = 168 * 4, M_REST = 170 * 4, M_PLACE2 = 171 * 4, M_BONE1 = 180 * 4,
       M_BONE2 = 181 * 4, M_WEIGHT = 182 * 4, M_INDEX = 2017 * 4, M_INDICES = 2019 * 4, M_ORIGIN = 2021 * 4, M_VERTICES = 2023 * 4, M_UVS = 2025 * 4,
       M_FACE_OF = 2029 * 4, M_NORMAL = 2037 * 4, M_TANGENT = 2041 * 4, M_BINORMAL = 2045 * 4, M_NUMBER = 2049 * 4, M_AT_INDEX = 2050 * 4,
       M_AT_VERTEX = 2051 * 4, M_PALETTE = 2249 * 4, M_OFFSETS = 4806 * 4 };
enum { GREY = 0xFF808080u, DARK = 0x808080u };
#define AT(type, va) ((const type *)GPTR(va))

static inline float32x4_t three(const float *p) { return vld1q_lane_f32(p + 2, vcombine_f32(vld1_f32(p), vdup_n_f32(0)), 2); }

/* one colour per vertex, or NULL: all have the same. 0: the list is too small */
static int colours(uint32_t model, int32_t vertices, int32_t indices, const uint32_t **out)
{
    uint32_t a = MEM32(MARK_A), b = MEM32(MARK_B);
    *out = NULL;
    if (!(a | b)) return 1;
    if ((int32_t)MEM32(COLOURS + 4) < vertices || !MEM32(COLOURS)) return 0;
    uint32_t *to = (uint32_t *)GPTR(MEM32(COLOURS));
    const uint16_t *face_of = AT(uint16_t, MEM32(model + M_FACE_OF)), *index = AT(uint16_t, MEM32(model + M_INDEX));
    const uint8_t *faces = AT(uint8_t, MEM32(model + M_FACES));
    for (int32_t i = 0; i < vertices; ++i) to[i] = GREY;
    for (int32_t i = 0; i < indices / 3; ++i) {
        const uint32_t *face = (const uint32_t *)(faces + 32 * (size_t)face_of[i]);
        if ((face[6] & a) | (face[5] & b)) to[index[3 * i]] = to[index[3 * i + 1]] = to[index[3 * i + 2]] = DARK;
    }
    *out = to;
    return 1;
}

static void write_bones(uint32_t model, int32_t vertices, const uint32_t *colour, float *to)
{
    const uint16_t *origin = AT(uint16_t, MEM32(model + M_ORIGIN)), *uvs = AT(uint16_t, MEM32(model + M_UVS));
    const uint8_t *bone1 = AT(uint8_t, MEM32(model + M_BONE1)), *bone2 = AT(uint8_t, MEM32(model + M_BONE2));
    const float *weight = AT(float, MEM32(model + M_WEIGHT)), *rest = AT(float, MEM32(model + M_REST)), *offsets = AT(float, model + M_OFFSETS);
    const float *normal = AT(float, MEM32(model + M_NORMAL)), *tangent = AT(float, MEM32(model + M_TANGENT)), *binormal = AT(float, MEM32(model + M_BINORMAL));
    const float *uv0 = AT(float, MEM32(model + M_UV0)), *uv1 = AT(float, MEM32(model + M_UV1));
    const int32_t *palette = AT(int32_t, model + M_PALETTE);
    for (int32_t i = 0; i < vertices; ++i, to += 24, normal += 3, tangent += 3, binormal += 3) {
        size_t v = origin[i], one = bone1[v], two = bone2[v], uv = 2 * (size_t)uvs[i];
        float32x4_t place = three(rest + 3 * v);
        float w = weight[v];
        /* each store of four is followed by the one that owns its last word */
        vst1q_f32(to, place);
        vst1q_f32(to + 3, vsubq_f32(vaddq_f32(three(offsets + 12 * one), place), three(offsets + 12 * two)));
        ((uint32_t *)to)[6] = colour ? colour[i] : GREY;
        vst1q_f32(to + 7, three(normal));
        vst1q_f32(to + 10, three(tangent));
        vst1q_f32(to + 13, three(binormal));
        vst1_f32(to + 16, vld1_f32(uv0 + uv));
        vst1_f32(to + 18, vld1_f32(uv1 + uv));
        to[20] = (float)palette[one];
        to[21] = (float)palette[two];
        to[22] = w;
        to[23] = 1.0f - w;
    }
}

static void write_soft(uint32_t model, int32_t vertices, const uint32_t *colour, float *to)
{
    const uint16_t *origin = AT(uint16_t, MEM32(model + M_ORIGIN)), *uvs = AT(uint16_t, MEM32(model + M_UVS));
    const float *place = AT(float, MEM32(model + (MEM32(model + M_FLAGS) & 0x10000 ? M_PLACE2 : M_PLACE)));
    const float *normal = AT(float, MEM32(model + M_NORMAL)), *tangent = AT(float, MEM32(model + M_TANGENT)), *binormal = AT(float, MEM32(model + M_BINORMAL));
    const float *uv0 = AT(float, MEM32(model + M_UV0)), *uv1 = AT(float, MEM32(model + M_UV1));
    for (int32_t i = 0; i < vertices; ++i, to += 17, normal += 3, tangent += 3, binormal += 3) {
        size_t uv = 2 * (size_t)uvs[i];
        vst1q_f32(to, three(place + 3 * (size_t)origin[i]));
        ((uint32_t *)to)[3] = colour ? colour[i] : GREY;
        vst1q_f32(to + 4, three(normal));
        vst1q_f32(to + 7, three(tangent));
        vst1q_f32(to + 10, three(binormal));
        vst1_f32(to + 13, vld1_f32(uv0 + uv));
        vst1_f32(to + 15, vld1_f32(uv1 + uv));
    }
}

static void write_indices(uint32_t model, int32_t indices, uint32_t first, int wide, void *to)
{
    const uint16_t *index = AT(uint16_t, MEM32(model + M_INDEX));
    int32_t i = 0;
    if (wide) {
        uint32_t *out = to;
        for (; i + 8 <= indices; i += 8) {
            uint16x8_t eight = vld1q_u16(index + i);
            uint32x4_t add = vdupq_n_u32(first);
            vst1q_u32(out + i, vaddw_u16(add, vget_low_u16(eight)));
            vst1q_u32(out + i + 4, vaddw_high_u16(add, eight));
        }
        for (; i < indices; ++i) out[i] = first + index[i];
        return;
    }
    uint16_t *out = to;
    for (; i + 8 <= indices; i += 8) vst1q_u16(out + i, vaddq_u16(vld1q_u16(index + i), vdupq_n_u16((uint16_t)first)));
    for (; i < indices; ++i) out[i] = (uint16_t)(first + index[i]);
}

/* 0x4B5910 */
void sub_0040B794(void)
{
    uint32_t entry = g_esp, model = MEM32(entry + 4);
    int32_t vertices = (int32_t)MEM32(model + M_VERTICES), indices = (int32_t)MEM32(model + M_INDICES);
    int bones = (MEM32(model + M_FLAGS) & 0x2000) != 0;
    uint32_t ring = bones ? BONES : SOFT, buffer = MEM32(ring + R_VERTICES), index_buffer = MEM32(ring + R_INDICES);
    const uint32_t *colour;
    if (!cryo_native_on(0x0040B794u) || vertices < 0 || indices < 0 || !buffer || !index_buffer || !MEM32(buffer + 20) || !MEM32(index_buffer + 24)
        || !colours(model, vertices, indices, &colour)) { sub_0040B794__lifted(); return; }
    if (bones) write_bones(model, vertices, colour, (float *)GPTR(MEM32(buffer + 20)));
    else write_soft(model, vertices, colour, (float *)GPTR(MEM32(buffer + 20)));
    write_indices(model, indices, MEM32(ring + R_WRITTEN), MEM32(index_buffer + 4) == 4, GPTR(MEM32(index_buffer + 24)));
    /* The eleven lists and the interleaved one belong to whoever draws next, who starts them at 0. They are left empty. */
    for (uint32_t list = 0x6D9740; list <= 0x6D97E0; list += 16) MEM32(list + 8) = 0;
    MEM32(bones ? 0xB8EDCCu : 0xB8EDDCu) = 0;
    MEM32(ring + R_WRITTEN) += (uint32_t)vertices;
    MEM32(ring + R_WRITTEN_INDICES) += (uint32_t)indices;
    g_eax = (uint32_t)indices;
    g_esp = entry + 4;
}

/* What the ring with bones holds since it started over ("round"). An entry is of use when everything that the mesh is made of is where it was. */
enum { KEYS = 18, PLACES = 512 };
static struct held { uint32_t round, key[KEYS], vertex_at, index_at; } held[PLACES];
static uint32_t round_now = 1, number_now, buffers_now[2];
static uint32_t hits, writes, wrong, soft_writes;

static void key_of(uint32_t model, uint32_t *key)
{
    static const uint16_t from[KEYS - 3] = {M_NUMBER, M_AT_INDEX, M_AT_VERTEX, M_VERTICES, M_INDICES, M_INDEX, M_ORIGIN, M_UVS, M_NORMAL, M_BINORMAL, M_REST,
                                            M_BONE1, M_WEIGHT, M_UV0, M_FACES};
    key[0] = model;
    key[1] = MEM32(MARK_A);
    key[2] = MEM32(MARK_B);
    for (int i = 3; i < KEYS; ++i) key[i] = MEM32(model + from[i - 3]);
}

static inline struct held *place_of(uint32_t model) { return &held[(model * 0x9E3779B1u) >> 23]; }

static int same_ring(void) { return MEM32(BONES + R_NUMBER) == number_now && MEM32(BONES + R_VERTICES) == buffers_now[0] && MEM32(BONES + R_INDICES) == buffers_now[1]; }

static int still_there(uint32_t model)
{
    const struct held *h = place_of(model);
    uint32_t key[KEYS];
    if (h->round != round_now || h->key[0] != model || !same_ring() || MEM8(BONES + R_START_OVER)) return 0;
    key_of(model, key);
    return !memcmp(key, h->key, sizeof key);
}

static void compare(uint32_t model)
{
    static uint8_t *scratch;
    int32_t vertices = (int32_t)MEM32(model + M_VERTICES), indices = (int32_t)MEM32(model + M_INDICES);
    const struct held *h = place_of(model);
    const uint32_t *colour;
    size_t bytes = 96 * (size_t)vertices;
    if (!scratch) scratch = malloc(96000 * 96 + 576000 * 4);
    if (!scratch || vertices > 96000 || indices > 576000 || !colours(model, vertices, indices, &colour)) return;
    write_bones(model, vertices, colour, (float *)scratch);
    int wide = MEM32(MEM32(BONES + R_INDICES) + 4) == 4;
    write_indices(model, indices, 0, wide, scratch + bytes);
    if (memcmp(scratch, GPTR(h->vertex_at), bytes) || memcmp(scratch + bytes, GPTR(h->index_at), (wide ? 4 : 2) * (size_t)indices)) {
        if (wrong++ < 40) {
            uint32_t at = 0;
            while (at < bytes && scratch[at] == AT(uint8_t, h->vertex_at)[at]) ++at;
            void_log("mesh ring: model %x (flags %x, %d vertices) is not what the ring holds, first at byte %u of %u, word %u", model, MEM32(model + M_FLAGS), vertices, at,
                     (unsigned)bytes, at % 96 / 4);
        }
    }
}

static void report(void)
{
    static uint32_t calls;
    if (++calls % 2000 == 0) void_log("mesh ring: %u taken from the ring, %u written, round %u, %u wrong; soft %u written", hits, writes, round_now, wrong, soft_writes);
}

/* 0x4B61F0 */
void sub_00401186(void)
{
    uint32_t entry = g_esp, model = MEM32(entry + 4);
    if (!cryo_native_on(0x00401186u)) { sub_00401186__lifted(); return; }
    if (!MEM32(0x1BEDD80u) || !MEM32(model + M_VERTICES)) { g_eax = 0; g_esp = entry + 4; return; }
    int bones = (MEM32(model + M_FLAGS) & 0x2000) != 0, longer = bones && cryo_native_on(0x004B622Cu), checked = cryo_native_verify(0x004B622Cu);
    uint32_t ring = bones ? BONES : SOFT;
    MEM8(0xB8E6C9u) = 1;
    if (__builtin_expect(checked, 0)) report();
    if (MEM32(model + M_NUMBER) == MEM32(ring + R_NUMBER) || (longer && still_there(model))) {
        MEM32(INDEX_START) = MEM32(model + M_AT_INDEX);
        MEM32(VERTEX_START) = MEM32(model + M_AT_VERTEX);
        if (__builtin_expect(checked, 0) && longer && still_there(model)) { ++hits; compare(model); }
        g_eax = ring;
        g_esp = entry + 4;
        return;
    }
    if (longer && !same_ring()) ++round_now;           /* somebody else had it: nothing is known */
    g_esp = entry;
    PUSH32(g_esp, MEM32(model + M_VERTICES));
    PUSH32(g_esp, MEM32(model + M_INDICES));
    g_ecx = ring;
    RECOMP_CALL(sub_0040B852);                         /* room for so many, maps both */
    uint32_t vertex = MEM32(ring + R_VERTEX), index = MEM32(ring + R_INDEX), number = MEM32(ring + R_NUMBER);
    MEM32(INDEX_START) = index;
    MEM32(VERTEX_START) = vertex;
    MEM32(model + M_NUMBER) = number;
    MEM32(model + M_AT_INDEX) = index;
    MEM32(model + M_AT_VERTEX) = vertex;
    if (longer) {
        if (!vertex || !index) ++round_now;            /* started over */
        number_now = number;
        buffers_now[0] = MEM32(ring + R_VERTICES);
        buffers_now[1] = MEM32(ring + R_INDICES);
        struct held *h = place_of(model);
        h->round = MEM8(ring + R_TOO_LARGE) || MEM32(ring + R_WRITTEN) || !buffers_now[0] || !buffers_now[1] ? 0 : round_now;
        key_of(model, h->key);
        if (h->round) { h->vertex_at = MEM32(buffers_now[0] + 20); h->index_at = MEM32(buffers_now[1] + 24); }
        ++writes;
    } else ++soft_writes;
    g_esp = entry;
    PUSH32(g_esp, model);
    RECOMP_CALL(sub_0040B794);
    g_esp = entry;
    PUSH32(g_esp, 0);
    g_ecx = ring;
    RECOMP_CALL(sub_00402BD5);                         /* unmaps */
    g_eax = ring;
    g_esp = entry + 4;
}
