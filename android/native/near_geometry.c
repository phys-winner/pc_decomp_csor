/* 0x5DC930 thiscall (place, what, radius, ignored): the walls and bodies near a place, for the collision of one character. this:
 *   +0 points, +4 bodies, +8 faces, +0Ch faces looked at, +10h and +14h faces and points of the world without moving things, +1Ch bodies
 *   (28 bytes), +0A9Ch own radius, +0AA0h points {list, capacity, count}, +0AB0h faces (32 bytes), +0AC4h own number, +0AF8h place
 * what: 4 map cells, 8 rooms, 10h characters, 40h parts of a body, 100h moving things; 0 everything.
 * The faces of the rooms are done here, a sphere for each before anything else. Map cells with something in them run in the lifted body,
 * which is asked for nothing else then. Called once and more per character and frame; no caller reads eax. */
#include "engine_math.h"

void sub_005DC930__lifted(void);
void sub_00405925(void);
void sub_0040B258(void);
void sub_004074F5(void);
void sub_0040A6B9(void);
void sub_0040BECE(void);
void sub_004030FD(void);
void sub_00406EC9(void);
void sub_00404E94(void);
void sub_0040B73A(void);
void sub_004020A4(void);
void sub_0040A583(void);
void sub_004081BB(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { MAP = 0x2501020, ROOM_CELLS = 0x4ACF420, OBJECTS = 0x76218C0, PARTS = 0x76218B0, MATERIALS = 0x6BD89C, MATERIAL_COUNT = 0x6BD8A4,
       CHARACTERS = 0x8782C24, CHARACTER_COUNT = 0x8782C2C, CHARACTER = 8076, OBJECT = 1380, BONE = 616, THINGS = 0x87B8D78, SPENT = 0x877C64C };
#define FLOATS(va) ((float *)GPTR(va))

struct near {
    uint32_t to, ignored, parts;                /* parts: mask of the bits of a face with its bone */
    float reach;
    float32x4_t place, here, offset;            /* the place, and the same from the room's origin */
};

static uint32_t material_or_none(uint32_t part, int *kept)
{
    uint32_t body = MEM32(PARTS) + 200 * part, material = MEM32(body + 72);
    *kept = MEM8(body + 76) & 1;
    if ((int32_t)material < 0) return material;
    uint32_t at = (int32_t)material < (int32_t)MEM32(MATERIAL_COUNT) ? MEM32(MATERIALS) + 1608 * material : 0;
    return MEM8(at + 484) & 1 ? material : ~0u;
}

static void add_face(const struct near *n, uint32_t object, const uint16_t *face, uint32_t index, uint32_t flags, uint32_t part)
{
    uint32_t to = n->to, points = to + 0xAA0, faces = to + 0xAB0, first = MEM32(points + 8);
    if ((int32_t)(first + 4) < (int32_t)MEM32(points + 4)) MEM32(points + 8) = first + 4;
    else {
        g_ecx = points;
        PUSH32(g_esp, 4);
        RECOMP_CALL(sub_0040A583);
    }
    const float *from = FLOATS(MEM32(object + 0x188));
    uint32_t next = MEM32(to);
    float *point = FLOATS(MEM32(points) + 12 * next);
    for (int i = 0; i < 4; ++i, point += 3) store_xyz(point, vaddq_f32(n->offset, load_xyz(from + 3 * face[i])));
    MEM32(to) = next + 4;
    uint32_t count = MEM32(faces + 8);
    if ((int32_t)count < (int32_t)MEM32(faces + 4)) MEM32(faces + 8) = count + 1;
    else {
        g_ecx = faces;
        RECOMP_CALL(sub_004081BB);
    }
    uint32_t at = MEM32(faces) + 32 * MEM32(to + 8);
    MEM16(at) = (uint16_t)part;
    MEM32(at + 4) = index;
    MEM32(at + 12) = object;
    MEM8(at + 16) = (uint8_t)(2 | (face[2] == face[3] ? 8 : 0) | (flags & n->ignored ? 16 : 0));
    memcpy(GPTR(at + 20), face + 12, 12);
    ++MEM32(to + 8);
}

/* the faces of one list. bone_part: the part that they all hang on, or -1 when each names its bone */
static void near_faces(const struct near *n, uint32_t object, uint32_t list, uint32_t count, int32_t whole, int32_t material, int kept)
{
    const uint16_t *indices = GPTR(list);
    uint32_t looked = 0, all = MEM32(object + 0x190), bones = MEM32(object + 0x238);
    const float *spheres = FLOATS(MEM32(object + 0x1E4)), *vertices = FLOATS(MEM32(object + 0x188));
    float32x4_t here = n->here;
    float reach = n->reach;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t index = indices[i];
        const uint16_t *face = GPTR(all + 52 * index);
        if (count - i > 10) __builtin_prefetch(GPTR(all + 52 * indices[i + 10] + 36));
        uint32_t flags;
        memcpy(&flags, face + 18, 4);
        if (flags & 0x40000020u) continue;
        uint32_t bone = flags & n->parts;
        if (whole < 0) {
            material = -1;
            kept = 0;
            if (bone) material = (int32_t)material_or_none(MEM32(bones + BONE * (bone >> 24) + 112), &kept);
        }
        if ((int32_t)(flags & n->ignored) > 0 && material < 0 && !kept) continue;
        ++looked;
        const float *sphere = spheres + 4 * index;
        float32x4_t away = vsubq_f32(here, vld1q_f32(sphere));
        float distance = dot_xyz(away, away), sum = sphere[3] + reach;
        if ((double)distance > (double)sum * (double)sum) continue;
        away = vsubq_f32(here, load_xyz(vertices + 3 * face[0]));
        if (0.0f > dot_xyz(load_xyz((const float *)(const void *)(face + 12)), away)) continue;
        add_face(n, object, face, index, flags, whole < 0 ? MEM32(bones + BONE * (bone >> 24) + 112) : (uint32_t)whole);
    }
    MEM32(n->to + 12) += looked;
}

static void near_object(const struct near *n, uint32_t object)
{
    if (MEM8(object + 269) || ((n->ignored & 4) && (MEM32(object + 84) & 0x10000))) return;
    const float *box = FLOATS(object + 0x8C);
    double reach = (double)n->reach;
    for (int i = 0; i < 3; ++i) {
        double at = (double)(i == 0 ? vgetq_lane_f32(n->here, 0) : i == 1 ? vgetq_lane_f32(n->here, 1) : vgetq_lane_f32(n->here, 2));
        if (!(at + reach >= box[i]) || !(at - reach <= box[i + 3])) return;
    }
    if (!(n->ignored & 4)) {
        /* the zone of the object that the place is in, or the first */
        int32_t zones = (int32_t)MEM32(object + 0x270), zone = 0;
        uint32_t first = MEM32(object + 0x268);
        float64x2_t xy = vcvt_f64_f32(vget_low_f32(n->place)), from_xy = vcvt_f64_f32(vget_low_f32(n->offset));
        double z = (double)vgetq_lane_f32(n->place, 2), from_z = (double)vgetq_lane_f32(n->offset, 2);
        for (int32_t i = 0; i < zones; ++i) {
            const float *b = FLOATS(first + 76 * (uint32_t)i + 20);
            uint64x2_t in = vandq_u64(vcgeq_f64(xy, vaddq_f64(vcvt_f64_f32(vld1_f32(b)), from_xy)), vcgeq_f64(vaddq_f64(from_xy, vcvt_f64_f32(vld1_f32(b + 3))), xy));
            if (vminvq_u32(vreinterpretq_u32_u64(in)) && z >= (double)b[2] + from_z && from_z + (double)b[5] >= z) { zone = i; break; }
        }
        if (zone > zones) zone = 0;
        uint32_t at = first + 76 * (uint32_t)zone;
        int32_t count = (int32_t)MEM32(at);
        if (count > 0) near_faces(n, object, MEM32(at + 68), (uint32_t)count, -1, -1, 0);
        return;
    }
    for (uint32_t i = 1; i < MEM32(object + 0x240); ++i) {
        uint32_t bone = MEM32(object + 0x238) + BONE * i, part = MEM32(bone + 112);
        int kept;
        int32_t material = (int32_t)material_or_none(part, &kept);
        if (MEM8(object + 270) || MEM32(MEM32(PARTS) + 200 * part + 88)) continue;
        near_faces(n, object, MEM32(bone + 108), MEM32(bone + 100), (int32_t)(part & 0xFFFF), material, kept);
    }
}

static void near_rooms(struct near *n, int32_t x, int32_t z)
{
    for (int32_t row = 16 * (z - 2), last = 16 * (z + 2); row <= last; row += 16)
        for (int32_t column = x - 2; column <= x + 2; ++column) {
            if (column < 0 || row < 0 || column > 15 || row > 240) continue;
            uint32_t cell = ROOM_CELLS + 32 * (uint32_t)(row + column);
            for (int32_t i = 0; i < (int32_t)MEM32(cell + 8); ++i) {
                uint32_t entry = MEM32(cell) + 44 * (uint32_t)i;
                if (MEM16(entry) != 1) continue;
                uint32_t room = 4 * (uint32_t)(int32_t)(int16_t)MEM16(entry + 2);
                n->offset = load_xyz(FLOATS(entry + 28));
                n->here = vsubq_f32(n->place, n->offset);
                for (int32_t k = 0; k < (int32_t)MEM32(0x1BBFA50 + room); ++k)
                    near_object(n, MEM32(OBJECTS) + OBJECT * (MEM32(0x1BBF654 + room) + (uint32_t)k));
            }
        }
}

/* 0x548F60: what the character is */
static uint32_t kind(uint32_t who)
{
    g_ecx = who;
    RECOMP_CALL(sub_00406EC9);
    return g_eax;
}

static int stands(uint32_t who)
{
    g_ecx = who;
    RECOMP_CALL(sub_004030FD);
    return LO8(g_eax) != 0;
}

static void near_character(const struct near *n, uint32_t who, uint32_t number, uint32_t shape)
{
    uint32_t to = n->to;
    if (MEM32(to + 0xAC4) == number || *FLOATS(who + 16) <= 0.0f) return;
    g_ecx = who;
    RECOMP_CALL(sub_0040A6B9);
    if (!LO8(g_eax)) return;
    if (n->ignored & 4) {
        uint32_t object = MEM32(who + 3196);
        if (object != ~0u && (MEM32(MEM32(OBJECTS) + OBJECT * object + 84) & 0x10000)) return;
    }
    g_ecx = who;
    PUSH32(g_esp, shape);
    RECOMP_CALL(sub_0040BECE);
    float at[5];                                        /* x, y, z, radius, height */
    memcpy(at, GPTR(shape), sizeof at);
    float x = at[0] - *FLOATS(to + 0xAF8), z = at[2] - *FLOATS(to + 0xB00), distance = sqrtf((float)((double)x * x + (double)z * z));
    if ((double)at[3] + 512.0 < (double)distance) return;
    if ((int32_t)MEM32(to + 0xAC4) < 0) {
        if (MEM32(who + 216) & 0x40) return;
        if ((MEM32(kind(who) + 11880) & 0x10) && !stands(who)) return;
    } else if (stands(who)) {
        if ((MEM32(who + 216) & 0x210) || (MEM32(kind(who) + 11880) & 8)) return;
    }
    if (MEM32(kind(who) + 11880) & 0x100) {
        if ((float)((double)at[3] + 128.0) < distance) return;
        if ((float)((double)at[4] + 200.0) < fabsf(at[1] - *FLOATS(to + 0xAFC))) return;
        if (!MEM8(who + 505)) {
            uint32_t what = MEM32(who + 584);
            if (!what) {
                g_ecx = kind(who);
                RECOMP_CALL(sub_00404E94);
                what = g_eax;
            }
            PUSH32(g_esp, MEM32(who + 508));
            PUSH32(g_esp, what);
            RECOMP_CALL(sub_0040B73A);
            g_esp += 8;
            MEM8(who + 505) = 1;
        }
        PUSH32(g_esp, who);
        g_ecx = to;
        RECOMP_CALL(sub_004020A4);
        return;
    }
    uint32_t count = MEM32(to + 4), body = to + 28 * count + 28;
    double wider = (n->ignored & 4) && ((MEM32(who + 208) & 0x100) || MEM8(who + 8049)) ? 32.0 : 0.0;
    float shown[5] = {at[0], at[2], at[1], at[1] + at[4], (float)((double)*FLOATS(to + 0xA9C) + at[3] + wider)};
    memcpy(GPTR(body), shown, sizeof shown);
    MEM16(body + 20) = 0x208;
    MEM32(body + 24) = number;
    MEM32(to + 4) = count + 1;
}

/* 1 when none of the 11 x 11 map cells around has something in it */
static int map_is_empty(int32_t x, int32_t z)
{
    uint16x8_t all = vdupq_n_u16(0xFFFF);
    for (int32_t row = z - 5; row <= z + 5; ++row) {
        const uint16_t *cells = GPTR(MAP + 2 * (uint32_t)(1024 * row + x - 5));
        all = vandq_u16(all, vandq_u16(vld1q_u16(cells), vld1q_u16(cells + 3)));
    }
    return vminvq_u16(all) == 0xFFFF;
}

/* a coordinate as a map cell, 8 to 1000 */
static int32_t map_cell(float at)
{
    if (at < 8192.0f) at = 8192.0f;
    if (at > 256000.0f) at = 256000.0f;
    int32_t cell = (int32_t)(at * 0.00390625f);
    return cell < 8 ? 8 : cell;
}

void sub_005DC930(void)
{
    uint32_t start = g_esp, what = MEM32(start + 8), to = g_ecx, watch = start - 0x28;
    const float *place = FLOATS(MEM32(start + 4));
    float at_x = place[0], at_y = place[1], at_z = place[2];
    if (!what) what = 0x7DF;
    if (!cryo_native_on(0x005DC930u) || what == 0x10000 || !(what & 8) || at_x != at_x || at_z != at_z) { sub_005DC930__lifted(); return; }
    struct near n = {.to = to, .ignored = MEM32(start + 16), .parts = what & 0x40 ? 0x3F000000u : 0, .reach = *FLOATS(start + 12)};
    int32_t x = map_cell(at_x), z = map_cell(at_z);
    if ((n.ignored & 4) || !(what & 4) || map_is_empty(x, z)) {
        float now[3] = {at_x, (float)((double)at_y + 140.0), at_z};
        memset(GPTR(to), 0, 28);
        MEM32(to + 0xAA8) = 0;
        MEM32(to + 0xAB8) = 0;
        MEM32(to + 0xAE8) = n.ignored & 8 ? 4 : 1;
        memcpy(GPTR(to + 0xAF8), now, sizeof now);
    } else {                                            /* bit 15 means nothing: the list must not be 0 */
        uint32_t all[5] = {MEM32(start), MEM32(start + 4), 0x8004, MEM32(start + 12), n.ignored};
        g_esp = start - 20;
        memcpy(GPTR(g_esp), all, sizeof all);
        sub_005DC930__lifted();
    }
    g_esp = start - 0x184;
    MEM32(watch + 32) = 0;
    g_ecx = watch;
    PUSH32(g_esp, 1);
    RECOMP_CALL(sub_00405925);
    (void)fp_pop();
    n.place = load_xyz(FLOATS(to + 0xAF8));
    near_rooms(&n, x / 64, z / 64);
    MEM32(to + 16) = MEM32(to + 8);
    MEM32(to + 20) = MEM32(to);
    if (!(n.ignored & 4) && (what & 0x100)) {
        g_ecx = THINGS;
        PUSH32(g_esp, MEM32(to + 0xADC));
        RECOMP_CALL(sub_0040B258);
        uint32_t thing = g_eax, own = MEM32(to + 0xAC4);
        float height = 0.0f;
        if ((int32_t)own >= 0) height = *FLOATS(kind(MEM32(CHARACTERS) + CHARACTER * own) + 3588) * 0.0625f;
        g_esp -= 24;
        MEM32(g_esp) = thing;
        MEM32(g_esp + 4) = to;
        memcpy(GPTR(g_esp + 8), GPTR(to + 0xAF8), 12);
        memcpy(GPTR(g_esp + 20), &height, 4);
        g_ecx = THINGS;
        RECOMP_CALL(sub_004074F5);
    }
    if (what & 0x10)
        for (int32_t i = 0; i < (int32_t)MEM32(CHARACTER_COUNT); ++i) near_character(&n, MEM32(CHARACTERS) + CHARACTER * (uint32_t)i, (uint32_t)i, start - 0xB4);
    g_ecx = watch;
    PUSH32(g_esp, 1);
    RECOMP_CALL(sub_00405925);
    *FLOATS(SPENT) = (float)(fp_pop() + (double)*FLOATS(SPENT));
    g_esp = start + 20;
}
