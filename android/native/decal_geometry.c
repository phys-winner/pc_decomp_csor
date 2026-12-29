/* sub_005F1080, cdecl (x, y, z, radius, fixed_only). The projected effect
 * in 0x5F3980 asks which room faces can take a mark. This is the indoor
 * path only. If any terrain tile in the query is occupied, the original
 * handles both the terrain and rooms in their original order.
 *
 * The room tables are shared with near_geometry.c, but the query uses a
 * different map grid, translated boxes, and a normal test before the sphere.
 * The centre is rounded to float after translating it, then subtracted.
 * Reassociating the subtraction changes faces near the edge of a mark. */
#include "engine_math.h"

void sub_005F1080__lifted(void);
void sub_0040A583(void);
void sub_004081BB(void);
void sub_0060E030(void);

static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum {
    MAP = 0x2441020, CELLS = 0x4ACF420, OBJECTS = 0x76218C0, DIRECTION = 0x877E444,
    RESULT = 0x885F738, POINTS = RESULT + 0xAA0, FACES = RESULT + 0xAB0, CENTRE = 0x8860AE4
};
#define FLOATS(va) ((float *)GPTR(va))

/* Restrict the fast path to the range with a complete border of tiles. */
static int indoors(float x, float z, float radius)
{
    if (!(x >= 0 && x < 262144 && z >= 0 && z < 262144 && radius >= 0 && radius < 1500)) return 0;
    int cx = (int)(x / 512), cz = (int)(z / 512), span = 1 - (int)(float)((double)radius / -500.0);
    cx = cx < 6 ? 6 : cx > 508 ? 508 : cx;
    cz = cz < 6 ? 6 : cz > 508 ? 508 : cz;
    for (int row = cz - span; row <= cz + span; ++row)
        for (int col = cx - span; col <= cx + span; ++col)
            if (MEM16(MAP + 2 * (row * 512 + col)) != 0xFFFF) return 0;
    return 1;
}

/* 0x495F90 compares each component in double. */
static inline int contains(uint32_t box, const float *offset)
{
    const float *limit = FLOATS(box);
    for (int i = 0; i < 3; ++i) {
        double p = FLOATS(CENTRE)[i], t = offset[i];
        if (!(p >= t + limit[i] && t + limit[i + 3] >= p)) return 0;
    }
    return 1;
}

static void add_face(uint32_t object, uint32_t index, const uint16_t *f, uint32_t flags, float32x4_t offset)
{
    /* Keep the original calls on growth. A resize can move either array. */
    uint32_t n = MEM32(POINTS + 8);
    if ((int32_t)(n + 4) < (int32_t)MEM32(POINTS + 4)) MEM32(POINTS + 8) = n + 4;
    else {
        g_ecx = POINTS;
        PUSH32(g_esp, 4);
        RECOMP_CALL(sub_0040A583);
    }
    const float *vertices = FLOATS(MEM32(object + 0x188));
    float *out = FLOATS(MEM32(POINTS) + 12 * MEM32(RESULT));
    for (int k = 0; k < 4; ++k)
        store_xyz(out + 3 * k, vaddq_f32(offset, load_xyz(vertices + 3 * f[k])));
    MEM32(RESULT) += 4;
    n = MEM32(FACES + 8);
    if ((int32_t)n < (int32_t)MEM32(FACES + 4)) MEM32(FACES + 8) = n + 1;
    else {
        g_ecx = FACES;
        RECOMP_CALL(sub_004081BB);
    }
    uint32_t at = MEM32(FACES) + 32 * MEM32(RESULT + 8);
    MEM16(at) = MEM16(MEM32(object + 0x238) + 616 * (flags >> 24 & 63) + 112);
    MEM32(at + 4) = index;
    MEM32(at + 8) = ~0u;
    MEM32(at + 12) = object;
    MEM8(at + 16) = f[2] == f[3] ? 10 : 2;
    /* FMAX(x, x) reproduces the fld/fstp quieting of signalling NaNs. */
    float32x4_t normal = load_xyz((const float *)(f + 12));
    store_xyz(FLOATS(at + 20), vmaxq_f32(normal, normal));
    MEM32(RESULT + 8) += 1;
}

static void collect(uint32_t object, const float *origin, float radius, uint32_t exclude)
{
    if (MEM8(object + 269) || !contains(object + 0xA4, origin)) return;
    uint32_t first = MEM32(object + 0x268), zone = first;
    for (int32_t i = 0; i < (int32_t)MEM32(object + 0x270); ++i) {
        uint32_t candidate = first + 76u * (uint32_t)i;
        if (contains(candidate + 20, origin)) { zone = candidate; break; }
    }
    int32_t count = (int32_t)MEM32(zone);
    if (count <= 0) return;
    const uint16_t *list = GPTR(MEM32(zone + 68));
    uint32_t all = MEM32(object + 0x190);
    const float *spheres = FLOATS(MEM32(object + 0x1E4));
    float32x4_t offset = load_xyz(origin), centre = load_xyz(FLOATS(CENTRE)), dir = load_xyz(FLOATS(DIRECTION));
    for (int32_t i = 0; i < count; ++i) {
        uint32_t index = list[i];
        if (count - i > 10) __builtin_prefetch(GPTR(all + 52 * list[i + 10] + 36));
        const uint16_t *f = GPTR(all + 52 * index);
        uint32_t flags = MEM32(all + 52 * index + 36);
        if (flags & exclude) continue;
        /* The normal and flags form a readable 16-byte range. dot_xyz
         * ignores the fourth lane, as it does for the sphere radius. */
        if ((double)dot_xyz(vld1q_f32((const float *)(f + 12)), dir) < 0.4) continue;
        float32x4_t sphere = vld1q_f32(spheres + 4 * index);
        float32x4_t d = vsubq_f32(centre, vaddq_f32(sphere, offset));
        float square = dot_xyz(d, d), distance;
        if (__builtin_expect(isfinite(square), 1)) distance = sqrtf(square);
        else {
            fp_push(square);
            RECOMP_CALL(sub_0060E030);
            distance = (float)fp_pop();
        }
        if ((double)vgetq_lane_f32(sphere, 3) + radius < (double)distance) continue;
        add_face(object, index, f, flags, offset);
    }
}

void sub_005F1080(void)
{
    uint32_t entry = g_esp;
    const float *arg = FLOATS(entry + 4);
    float x = arg[0], y = arg[1], z = arg[2], radius = arg[3];
    if (!cryo_native_on(0x005F1080u) || g_fpu_cw != 0x027F || !isfinite(y) || !indoors(x, z, radius)) {
        sub_005F1080__lifted();
        return;
    }
    uint32_t exclude = 0x40000030u | (MEM8(entry + 20) ? 0x3F000000u : 0);
    FLOATS(CENTRE)[0] = x;
    FLOATS(CENTRE)[1] = (float)((double)radius * 0.5 + y);
    FLOATS(CENTRE)[2] = z;
    memset(GPTR(RESULT), 0, 28);
    MEM32(POINTS + 8) = MEM32(FACES + 8) = 0;
    g_esp = entry - 0xD0;
    int cx = (int)(x / 16384), cz = (int)(z / 16384);
    uint32_t result = 5;
    for (int row = cz - 2; row <= cz + 2; ++row)
        for (int col = cx - 2; col <= cx + 2; ++col) {
            if ((unsigned)row > 15 || (unsigned)col > 15) continue;
            uint32_t cell = CELLS + 32 * (row * 16 + col);
            int32_t count = (int32_t)MEM32(cell + 8);
            if (count <= 0) continue;
            result = (uint32_t)count;
            for (int32_t i = 0; i < count; ++i) {
                uint32_t item = MEM32(cell) + 44u * (uint32_t)i;
                if (MEM16(item) != 1) continue;
                uint32_t room = 4 * (uint32_t)(int32_t)(int16_t)MEM16(item + 2);
                for (int32_t j = 0; j < (int32_t)MEM32(0x1BBFA50 + room); ++j)
                    collect(MEM32(OBJECTS) + 1380 * (MEM32(0x1BBF654 + room) + (uint32_t)j),
                            FLOATS(item + 28), radius, exclude);
            }
        }
    g_eax = result;
    g_esp = entry + 4;
}
