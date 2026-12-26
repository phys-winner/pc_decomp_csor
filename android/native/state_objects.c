/* The D3D10 state objects of a draw call: 0x448CA0 thiscall () finds the objects of the current descriptions and sets the changed
 * ones; 0x4490C0 thiscall (vertices, first, primitives, start, -) is the draw call around it.
 *
 * The device keeps, for each kind of state, an array of descriptions and an array of objects. A description without an object is
 * created and added at the end; nothing else writes the arrays (their users are 0x448CA0, 0x448F90 and the release 0x448130, which
 * empties them). The original compares every description from the first on, 11 searches per draw. Here the index of the last find
 * is tried first. It is the first match again: records in front of it do not change while the array grows, and an array that was
 * emptied or moved forgets the indices. If an object is missing, the lifted body does everything; until then nothing was written. */
#include "native_rt.h"
#include <arm_neon.h>

#define VA_STATES 0x0040A664u
#define VA_DRAW 0x00406956u
void sub_0040A664__lifted(void);
void sub_00406956__lifted(void);
void sub_0040AB8C(void);
void sub_0040A664(void);

/* RECOMP_ICALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { DEPTH, BLEND, RASTER, SAMPLER, KINDS };
enum { FIRST_SAMPLER = 3, SLOTS = 11 };
static const struct { uint16_t descriptions, objects, key, size; } kinds[KINDS] = {
    {0x4A4, 0x4E4, 0x440, 52}, {0x474, 0x4B4, 0x234, 68}, {0x494, 0x4D4, 0x278, 40}, {0x484, 0x4C4, 0x2A0, 52}};
static uint32_t known_device, known_array[KINDS], known_count[KINDS], known_index[SLOTS];

static inline __attribute__((always_inline)) int same(const uint8_t *a, const uint8_t *b, uint32_t size)
{
    uint8x16_t d = veorq_u8(vld1q_u8(a + size - 16), vld1q_u8(b + size - 16));
    for (uint32_t i = 0; i + 16 < size; i += 16) d = vorrq_u8(d, veorq_u8(vld1q_u8(a + i), vld1q_u8(b + i)));
    return vmaxvq_u32(vreinterpretq_u32_u8(d)) == 0;
}

static __attribute__((noinline)) uint32_t search(const uint8_t *records, const uint8_t *key, uint32_t count, int kind)
{
    for (uint32_t i = 0; i < count; ++i, records += kinds[kind].size) {
        int equal = kind == BLEND ? same(records, key, 68) : kind == RASTER ? same(records, key, 40) : same(records, key, 52);
        if (equal) return i;
    }
    return ~0u;
}

/* The object of a description, 0 for none. */
static inline __attribute__((always_inline)) uint32_t object_of(uint32_t device, int kind, uint32_t slot, uint32_t size)
{
    uint32_t list = device + kinds[kind].descriptions, array = MEM32(list), index = known_index[slot];
    int32_t count = (int32_t)MEM32(list + 8);
    const uint8_t *records = GPTR(array), *key = GPTR(device + kinds[kind].key + (slot - (uint32_t)kind) * size);
    if (count <= 0) return 0;
    if (!((int32_t)index < count && same(records + (uint64_t)index * size, key, size))) {
        index = search(records, key, (uint32_t)count, kind);
        if (index == ~0u) return 0;
        known_index[slot] = index;
    }
    return MEM32(MEM32(device + kinds[kind].objects) + 4 * index);
}

static int impl_00448CA0(void)
{
    uint32_t entry = g_esp, device = g_ecx, context, found[SLOTS], ebx0, esi0, edi0, ebp0;
    int forget = known_device != device;
    for (int k = 0; k < KINDS; ++k) {
        uint32_t array = MEM32(device + kinds[k].descriptions), count = MEM32(device + kinds[k].descriptions + 8);
        forget |= (array != known_array[k]) | (count < known_count[k]);
        known_array[k] = array;
        known_count[k] = count;
    }
    if (__builtin_expect(forget, 0)) {
        known_device = device;
        for (int i = 0; i < SLOTS; ++i) known_index[i] = 0x7FFFFFFFu;
    }
    if (!(found[DEPTH] = object_of(device, DEPTH, DEPTH, 52))) return 0;
    if (!(found[BLEND] = object_of(device, BLEND, BLEND, 68))) return 0;
    if (!(found[RASTER] = object_of(device, RASTER, RASTER, 40))) return 0;
    for (uint32_t i = FIRST_SAMPLER; i < SLOTS; ++i) if (!(found[i] = object_of(device, SAMPLER, i, 52))) return 0;

    ebx0 = g_ebx; esi0 = g_esi; edi0 = g_edi; ebp0 = g_ebp;
    if (found[DEPTH] != MEM32(device + 0x4F4)) {
        context = MEM32(device + 0x210);
        g_esp = entry - 0x2C;
        MEM32(g_esp) = context;
        MEM32(g_esp + 4) = found[DEPTH];
        MEM32(g_esp + 8) = MEM32(device + 0x6E4);
        RECOMP_ICALL(MEM32(MEM32(context) + 0x68));
        ++MEM32(device + 0x21C);
        MEM32(device + 0x4F4) = found[DEPTH];
    }
    if (found[BLEND] != MEM32(device + 0x4F8)) {
        context = MEM32(device + 0x210);
        g_esp = entry - 0x30;
        MEM32(g_esp) = context;
        MEM32(g_esp + 4) = found[BLEND];
        MEM32(g_esp + 8) = 0;
        MEM32(g_esp + 12) = 0xFFFFFFFFu;
        RECOMP_ICALL(MEM32(MEM32(context) + 0x64));
        ++MEM32(device + 0x21C);
        MEM32(device + 0x4F8) = found[BLEND];
    }
    if (found[RASTER] != MEM32(device + 0x4FC)) {
        context = MEM32(device + 0x210);
        g_esp = entry - 0x28;
        MEM32(g_esp) = context;
        MEM32(g_esp + 4) = found[RASTER];
        RECOMP_ICALL(MEM32(MEM32(context) + 0x74));
        ++MEM32(device + 0x21C);
        MEM32(device + 0x4FC) = found[RASTER];
    }
    vst1q_u32(GPTR(device + 0x500), vld1q_u32(found + FIRST_SAMPLER));
    vst1q_u32(GPTR(device + 0x510), vld1q_u32(found + FIRST_SAMPLER + 4));
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
    g_eax = 1;
    g_esp = entry + 4;
    return 1;
}

void sub_0040A664(void)
{
    if (!cryo_native_on(VA_STATES) || !impl_00448CA0()) sub_0040A664__lifted();
}

void sub_00406956(void)
{
    uint32_t entry = g_esp, device = g_ecx, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    uint32_t context, instances, mode, vertices, primitives;
    if (!cryo_native_on(VA_DRAW)) { sub_00406956__lifted(); return; }
    g_esp = entry - 0x10;
    if (MEM8(device + 0x17C) | MEM8(device + 0x184) | MEM8(device + 0x190)) RECOMP_CALL(sub_0040AB8C);     /* layout and buffers that changed */
    g_ecx = device;
    RECOMP_CALL(sub_0040A664);
    vertices = MEM32(entry + 4);
    primitives = MEM32(entry + 12);
    instances = MEM32(device + 0x230);
    context = MEM32(device + 0x210);
    if (MEM32(device + 0x180) || MEM32(MEM32(device + 0x178) + 0x30)) {
        mode = MEM32(device + 0x164);                                   /* 0x44C3C0: indices of a primitive */
        mode = primitives * (mode == 0 ? 3u : mode == 1 ? 2u : mode == 3 ? 1u : 0u);
        if (instances) {
            g_esp = entry - 0x28;
            MEM32(g_esp + 8) = instances;
            MEM32(g_esp + 12) = MEM32(entry + 8);
            MEM32(g_esp + 16) = MEM32(entry + 16);
            MEM32(g_esp + 20) = 0;
        } else {
            g_esp = entry - 0x20;
            MEM32(g_esp + 8) = MEM32(entry + 8);
            MEM32(g_esp + 12) = MEM32(entry + 16);
        }
        MEM32(g_esp + 4) = mode;
        mode = instances ? 0x38 : 0x20;
    } else {
        if (instances) {
            g_esp = entry - 0x24;
            MEM32(g_esp + 8) = instances;
            MEM32(g_esp + 12) = MEM32(entry + 16);
            MEM32(g_esp + 16) = 0;
        } else {
            g_esp = entry - 0x1C;
            MEM32(g_esp + 8) = MEM32(entry + 16);
        }
        MEM32(g_esp + 4) = vertices;
        mode = instances ? 0x3C : 0x24;
    }
    MEM32(g_esp) = context;
    RECOMP_ICALL(MEM32(MEM32(context) + mode));
    MEM32(device + 0x168) += primitives;
    MEM32(device + 0x16C) += vertices;
    MEM32(device + 0x170) += 1;
    g_esp = entry + 24;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
}
