/* 0x5242E0 (vtable entry 0x40B86B) thiscall (place, frustum): the walk through the portals visits a place, its emitters get the distance
 * in portals of this visit when it is smaller. The walk calls it for every visit.
 *
 * this: distance +0x1C, three switches +0x5C. places, 0x564 bytes at [0x76218C0]: ids of the emitters +0x1EC, their number +0x1F4.
 * ids of all emitters, sorted: {array, -, count} at 0x4AD1470; the position in it is the number of the record, 0x484 bytes at [0x4AD1460]:
 * centre +0x64, kinds +0xA8 (1 and 0x8000000 always, 2 and 4 by a sphere), radius +0x340 and +0x364, distance +0x464 (-1 none).
 *
 * The records are far apart and each one costs two or three cache misses, so the ids are looked up in groups before they are read. */
#include "engine_math.h"
#include "emitter_ids.h"

void sub_005242E0__lifted(void);

enum { PLACE = 0x564, EMITTER = 0x484, IDS = 0x4AD1470, SEEN = 0x877C6D0, GROUP = 16 };
#define FLOATS(va) ((float *)GPTR(va))

/* 0x4961C0: six planes {normal, distance}; an unordered comparison counts as inside */
static int sphere_in(uint32_t frustum, const float *centre, float radius)
{
    const float *p = FLOATS(frustum);
    float32x4x4_t first = vld4q_f32(p);
    float32x2x4_t last = vld4_f32(p + 16);
    float64x2_t x = vdupq_n_f64(centre[0]), y = vdupq_n_f64(centre[1]), z = vdupq_n_f64(centre[2]);
    /* the products are exact in double, so the fused sums have the same bits */
#define SUMS(nx, ny, nz) vfmaq_f64(vfmaq_f64(vmulq_f64(nx, x), ny, y), nz, z)
    float32x2_t a = vcvt_f32_f64(SUMS(vcvt_f64_f32(vget_low_f32(first.val[0])), vcvt_f64_f32(vget_low_f32(first.val[1])), vcvt_f64_f32(vget_low_f32(first.val[2]))));
    float32x4_t ab = vcvt_high_f32_f64(a, SUMS(vcvt_high_f64_f32(first.val[0]), vcvt_high_f64_f32(first.val[1]), vcvt_high_f64_f32(first.val[2])));
    float32x2_t c = vcvt_f32_f64(SUMS(vcvt_f64_f32(last.val[0]), vcvt_f64_f32(last.val[1]), vcvt_f64_f32(last.val[2])));
#undef SUMS
    uint32x4_t out = vcleq_f32(vsubq_f32(ab, first.val[3]), vdupq_n_f32(-radius));
    uint32x2_t out2 = vcle_f32(vsub_f32(c, last.val[3]), vdup_n_f32(-radius));
    return (vmaxvq_u32(out) | vmaxv_u32(out2)) == 0;
}

/* Which of the three switches a kind needs. */
static inline int wanted(uint32_t self, uint32_t kinds)
{
    if ((kinds & 0x70) || !(kinds & 0x8000007)) return 0;
    return !((kinds & 2) && !MEM8(self + 0x5D)) && !((kinds & 1) && !MEM8(self + 0x5C)) && !((kinds & 4) && !MEM8(self + 0x5E));
}

static void visit(uint32_t self, uint32_t emitter, uint32_t frustum)
{
    uint32_t kinds = MEM32(emitter + 0xA8);
    int32_t distance = (int32_t)MEM32(self + 0x1C), now;
    if (!wanted(self, kinds)) return;
    if (frustum) {
        if (!(kinds & 0x8000001)) {
            float radius = 256.0f, other = *FLOATS(emitter + 0x364);
            if (kinds & 2) radius = *FLOATS(emitter + 0x340);
            if ((kinds & 4) && !(other < radius)) radius = other;
            if (!sphere_in(frustum, FLOATS(emitter + 0x64), radius)) return;
        }
        if (MEM32(emitter + 0x464)) MEM32(SEEN) += 1;
    }
    now = (int32_t)MEM32(emitter + 0x464);
    if (distance < now || now == -1) MEM32(emitter + 0x464) = (uint32_t)distance;
}

void sub_005242E0(void)
{
    uint32_t sp = g_esp, place = MEM32(0x76218C0) + PLACE * MEM32(sp + 4), frustum = MEM32(sp + 8), self = g_ecx, records = MEM32(0x4AD1460);
    int32_t count = (int32_t)MEM32(place + 0x1F4), known = (int32_t)MEM32(IDS + 8);
    if (!cryo_native_on(0x005242E0u)) { sub_005242E0__lifted(); return; }
    const int32_t *own = GPTR(MEM32(place + 0x1EC)), *ids = GPTR(MEM32(IDS));
    for (int32_t from = 0; from < count; from += GROUP) {
        uint32_t group[GROUP];
        int32_t n = count - from < GROUP ? count - from : GROUP;
        for (int32_t i = 0; i < n; ++i) {
            group[i] = records + EMITTER * (uint32_t)place_of_id(ids, known, own[from + i]);
            __builtin_prefetch(GPTR(group[i] + 0xA8));
            __builtin_prefetch(GPTR(group[i] + 0x464), 1);
        }
        for (int32_t i = 0; i < n; ++i) visit(self, group[i], frustum);
    }
    g_eax = count > 0 ? (uint32_t)count : 0;
    g_esp = sp + 12;
}
