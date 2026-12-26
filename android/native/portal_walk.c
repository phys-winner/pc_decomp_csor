/* 0x508310 (thunk 0x40896D) thiscall (place, volume, depth): from one place through its portals to all places that can be seen.
 *
 * walker: callback virtual +4, collect +0x14, use volumes +0x15, deepest +0x18, depth now +0x1C, wanted flags +0x20, outside seen +0x28
 *   and +0x29, length +0x2C, eye +0x30, direction +0x3C (all zero: look from the eye), outer volume +0x48, queue {array +0x4C, capacity
 *   +0x50, count +0x54, saved count +0x58}.
 * queue item, 0x74 bytes: parent +0, place +4, depth +8, volume (6 planes, tag) +0xC, has a volume +0x70.
 * place, 0x564 bytes at [0x76218C0]: flags +0x54, origin +0xEC, closed +0x10D, kinds +0x144, points +0x188, portals {array +0x190,
 *   count +0x230}, middles of the portals +0x1E4, least depth +0x20C, volumes seen through {array +0x248, capacity, count}.
 * portal, 0x34 bytes: 4 corners (u16) +0, normal +0x18, flags +0x24, place behind +0x2C (negative: outside).
 *
 * The original moves the four corners before it looks whether the portal faces the eye, and builds the volume behind it before it asks
 * whether the next place is closed. These tests have no effect on memory, so here the cheap ones come first. */
#include "planes.h"

void sub_0040896D__lifted(void);
void sub_0040B96A(void);
void sub_004085D0(void);
void sub_004065F0(void);
void sub_00403724(void);
void sub_004042D7(void);
void sub_00407662(void);
void sub_0060E030(void);

/* RECOMP_CALL and RECOMP_ICALL publish these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { PLACE = 0x564, ITEM = 0x74, PORTAL = 0x34, VOLUME = 100, SEEN = 0x100000 };
#define PLACES 0x76218C0u
#define FLOATS(va) ((float *)GPTR(va))

struct volume { float64x2_t x[3], y[3], z[3]; float32x2_t distance[3]; };
typedef struct { float plane[24]; uint32_t tag; } portal_volume;

static inline void load_volume(uint32_t at, struct volume *v)
{
    const float *p = FLOATS(at);
    for (int i = 0; i < 3; ++i, p += 8) {
        float32x4x2_t t = vtrnq_f32(vld1q_f32(p), vld1q_f32(p + 4));      /* x0 x1 z0 z1, y0 y1 d0 d1 */
        v->x[i] = vcvt_f64_f32(vget_low_f32(t.val[0]));
        v->z[i] = vcvt_high_f64_f32(t.val[0]);
        v->y[i] = vcvt_f64_f32(vget_low_f32(t.val[1]));
        v->distance[i] = vget_high_f32(t.val[1]);
    }
}

/* 0x46FE70 for four points: there is a plane with all of them behind it or on it */
static inline int all_behind(const struct volume *v, const float32x4_t *point)
{
    uint32x2_t behind[3] = {vdup_n_u32(~0u), vdup_n_u32(~0u), vdup_n_u32(~0u)};
    for (int k = 0; k < 4; ++k) {
        float64x2_t xy = vcvt_f64_f32(vget_low_f32(point[k])), zz = vcvt_high_f64_f32(point[k]);
        for (int i = 0; i < 3; ++i) {
            float64x2_t sum = vaddq_f64(vmulq_laneq_f64(v->y[i], xy, 1), vmulq_laneq_f64(v->x[i], xy, 0));
            float32x2_t height = vsub_f32(vcvt_f32_f64(vaddq_f64(sum, vmulq_laneq_f64(v->z[i], zz, 0))), v->distance[i]);
            behind[i] = vand_u32(behind[i], vclez_f32(height));
        }
        if (!vget_lane_u64(vreinterpret_u64_u32(vorr_u32(vorr_u32(behind[0], behind[1]), behind[2])), 0)) return 0;
    }
    return 1;
}

static inline float root(float square)
{
    if (square <= 3.4028234663852886e38f) return sqrtf(square);
    fp_push(square);
    RECOMP_CALL(sub_0060E030);
    return (float)fp_pop();
}

/* the next free item of {array, capacity, count}; grow is the original's append */
static uint32_t append(uint32_t list, uint32_t size, void (*grow)(void), uint32_t sp)
{
    uint32_t count = MEM32(list + 8);
    if ((int32_t)count < (int32_t)MEM32(list + 4)) {
        MEM32(list + 8) = count + 1;
        return MEM32(list) + size * count;
    }
    g_esp = sp;
    g_ecx = list;
    RECOMP_CALL(grow);
    return g_eax;
}

struct walk { uint32_t self, sp, places; float32x4_t eye, direction; float length; int parallel; };

/* The volume behind a portal: through its corners from the eye or along the direction, and in front of it as seen from its middle. */
static void volume_behind(const struct walk *w, const float32x4_t *corner, float32x4_t middle, portal_volume *to)
{
    struct plane plane[6];
    if (__builtin_expect(w->parallel ? prism_planes(corner, w->direction, w->length, plane) : pyramid_planes(w->eye, corner, plane), 1)) {
        for (int i = 0; i < 6; ++i) store_plane(to->plane + 4 * i, &plane[i]);
    } else {
        uint32_t points = w->sp + 0x198 - 0xB0, volume = w->sp + 0x198 - 0x74;
        store_xyz(FLOATS(points), w->eye);
        for (int i = 0; i < 4; ++i) store_xyz(FLOATS(points) + 3 + 3 * i, corner[i]);
        g_esp = w->sp;
        g_ecx = volume;
        if (w->parallel) {
            PUSH32(g_esp, MEM32(w->self + 0x2C));
            PUSH32(g_esp, w->self + 0x3C);
            PUSH32(g_esp, points + 12);
            RECOMP_CALL(sub_00407662);
        } else {
            PUSH32(g_esp, points);
            RECOMP_CALL(sub_004042D7);
        }
        memcpy(to->plane, GPTR(volume), sizeof to->plane);
    }
    if (!w->parallel) {
        vst1q_f32(to->plane + 16, vnegq_f32(vld1q_f32(to->plane + 20)));
        to->plane[19] = (float)((double)to->plane[19] - 8.0);
    }
    float32x4_t way = vsubq_f32(middle, w->eye);
    way = vmulq_n_f32(way, (float)(1.0 / ((double)root(dot_xyz(way, way)) + 1.1920928955078125e-07)));
    float32x4_t back = vnegq_f32(way);
    vst1q_f32(to->plane + 20, vsetq_lane_f32(dot_xyz(back, vaddq_f32(w->eye, vmulq_n_f32(way, w->length))), back, 3));
}

static void through_portals(const struct walk *w, uint32_t parent, uint32_t place, uint32_t from, int32_t portals, int32_t depth, uint32_t inner)
{
    uint32_t self = w->self, wanted = MEM32(self + 0x20), outer = MEM32(self + 0x48);
    int32_t deepest = (int32_t)MEM32(self + 0x18);
    const uint8_t *places = GPTR(w->places), *here = GPTR(from), *points = GPTR(MEM32(from + 0x188)), *portal = GPTR(MEM32(from + 0x190));
    float32x4_t origin = load_xyz((const float *)(here + 0xEC));
    struct volume in, out;
    if ((MEM32(from + 0x144) & wanted) != wanted) return;
    if (inner) load_volume(inner, &in);
    if (outer) load_volume(outer, &out);
    for (int32_t i = 0; i < portals; ++i, portal += PORTAL) {
        const uint16_t *index = (const uint16_t *)portal;
        const float *normal = (const float *)(portal + 0x18);
        uint32_t flags = *(const uint32_t *)(portal + 0x24);
        int32_t behind = *(const int32_t *)(portal + 0x2C);
        float32x4_t corner[4], to_eye;
        if (!(flags & 0x20)) return;
        int outside = behind < 0;
        if (i == 0xFF) behind = -1;
        const uint8_t *next = places + (int64_t)behind * PLACE;
        if (outside ? MEM8(self + 0x28) == 1 && MEM8(self + 0x29) == 1 : (*(const uint32_t *)(next + 0x54) & SEEN) != 0) continue;
        if ((flags & 1) && deepest >= 0 && depth >= deepest) continue;
        corner[0] = vaddq_f32(load_xyz((const float *)(points + 12 * index[0])), origin);
        to_eye = w->parallel ? vnegq_f32(w->direction) : vsubq_f32(w->eye, corner[0]);
        if (dot_xyz(to_eye, load_xyz(normal)) <= 0.0f) continue;
        for (int k = 1; k < 4; ++k) corner[k] = vaddq_f32(load_xyz((const float *)(points + 12 * index[k])), origin);
        if (inner && all_behind(&in, corner)) continue;
        if (outer && all_behind(&out, corner)) continue;
        if (outside) {
            MEM8(self + 0x28) = 1;
            MEM8(self + 0x29) = 1;
            continue;
        }
        if (next[0x10D]) continue;
        portal_volume volume;
        volume.tag = 0;
        volume_behind(w, corner, vaddq_f32(load_xyz((const float *)GPTR(MEM32(from + 0x1E4) + 16u * (uint32_t)i)), origin), &volume);
        if (MEM8(self + 0x14)) {
            uint32_t list = w->places + (uint32_t)behind * PLACE + 0x248;
            volume.tag = place + ((uint32_t)i << 16);
            if ((int32_t)MEM32(list + 8) < (int32_t)MEM32(list + 4)) {
                memcpy(GPTR(append(list, VOLUME, NULL, 0)), &volume, VOLUME);
            } else {
                uint32_t copy = w->sp + 0x198 - 0x74;
                memcpy(GPTR(copy), &volume, VOLUME);
                g_esp = w->sp;
                PUSH32(g_esp, copy);
                g_ecx = list;
                RECOMP_CALL(sub_00403724);
            }
        }
        uint32_t item = append(self + 0x4C, ITEM, sub_0040B96A, w->sp);
        MEM32(item) = parent;
        MEM32(item + 4) = (uint32_t)behind;
        MEM8(item + 0x70) = 1;
        memcpy(GPTR(item + 0x0C), &volume, VOLUME);
        MEM32(item + 8) = (uint32_t)depth + (flags & 1);
        for (int line = 0x40; line < 0x240; line += 0x40) __builtin_prefetch(next + line);
    }
}

void sub_0040896D(void)
{
    uint32_t entry = g_esp, self = g_ecx, first = MEM32(entry + 4), volume = MEM32(entry + 8), sp = entry - 0x198;
    uint32_t ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp, item, count, i;
    if (!cryo_native_on(0x0040896Du)) { sub_0040896D__lifted(); return; }
    if (MEM8(MEM32(PLACES) + PLACE * first + 0x10D)) {
        g_eax = PLACE * first;
        g_esp = entry + 16;
        return;
    }
    item = append(self + 0x4C, ITEM, sub_0040B96A, sp);
    MEM32(item + 8) = MEM32(entry + 12);
    MEM32(item + 4) = first;
    MEM8(item + 0x70) = volume != 0;
    if (volume) {
        g_esp = sp;
        PUSH32(g_esp, volume);
        g_ecx = item + 0x0C;
        RECOMP_CALL(sub_004085D0);
    }
    count = MEM32(self + 0x54);
    for (i = count - 1; (int32_t)i < (int32_t)count; count = MEM32(self + 0x54)) {
        for (; (int32_t)i < (int32_t)count; ++i) {
            struct walk w = {.self = self, .sp = sp};
            uint32_t at = MEM32(self + 0x4C) + ITEM * i, place = MEM32(at + 4), depth = MEM32(at + 8), from = MEM32(PLACES) + PLACE * place, inner;
            uint32_t portals = MEM32(from + 0x230), known = MEM32(self + 0x54);
            MEM32(self + 0x58) = known;
            if ((int32_t)(portals + known) >= (int32_t)MEM32(self + 0x50)) {      /* room for all portals: the queue does not move below */
                g_esp = sp;
                PUSH32(g_esp, portals);
                g_ecx = self + 0x4C;
                RECOMP_CALL(sub_004065F0);
                MEM32(self + 0x54) = MEM32(self + 0x58);
            }
            at = MEM32(self + 0x4C) + ITEM * i;
            if (i + 1 < known) {                                /* the portals of the next place (its record was asked for when it got into the queue) */
                uint32_t next = MEM32(PLACES) + PLACE * MEM32(at + ITEM + 4), size = PORTAL * MEM32(next + 0x230);
                const uint8_t *its = GPTR(MEM32(next + 0x190)), *points = GPTR(MEM32(next + 0x188));
                for (uint32_t line = 0; line < size && line < 0x240; line += 0x40) __builtin_prefetch(its + line);
                for (uint32_t line = 0; line < 0x100; line += 0x40) __builtin_prefetch(points + line);
            }
            inner = MEM8(at + 0x70) && MEM8(self + 0x15) ? at + 0x0C : 0;
            MEM32(from + 0x54) |= SEEN;
            MEM32(self + 0x1C) = depth;
            g_esp = sp;
            PUSH32(g_esp, inner);
            PUSH32(g_esp, place);
            g_ecx = self;
            RECOMP_ICALL(MEM32(MEM32(self) + 4));
            int32_t least = (int32_t)MEM32(from + 0x20C);
            if (least < 0 || least >= (int32_t)depth) MEM32(from + 0x20C) = depth;
            w.places = MEM32(PLACES);
            w.eye = load_xyz(FLOATS(self + 0x30));
            w.direction = load_xyz(FLOATS(self + 0x3C));
            w.length = *FLOATS(self + 0x2C);
            w.parallel = vminvq_u32(vceqzq_f32(w.direction)) == 0;      /* the fourth lane is 0 */
            through_portals(&w, i, place, from, (int32_t)portals, (int32_t)depth, inner);
        }
    }
    g_eax = count;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_esp = entry + 16;
}
