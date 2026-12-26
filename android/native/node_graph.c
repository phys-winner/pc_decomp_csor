/* The per-frame update of the animation graphs and of the physics poses:
 *   0x52C800 thiscall ()  before the update: every node with a source is asked again (virtual +4), the others count as done
 *   0x52D8A0 thiscall ()  the links in their stored order: find both ends, copy (virtual +8), mark
 *   0x572230 thiscall ()  position and rotation of every body from its physics actor (virtual +0x28, +0x2C; with the usual classes of PhysXCore
 *                         done here, see physx_actor.h)
 *
 * graph: links {array +0xC, count +0x14}, groups {array of pointers +0x1C, count +0x24}, order {array of ids +0x2C, count +0x34}.
 * group: nodes {array of pointers +0, count +8}, ready +0x18, always ready +0x19, id +0x28. node: source +0x4C, done +0x60, id +0x68.
 * link (0x30 bytes): done +0, id +4, from {group +0xC, node +0x10}, to {group +0x18, node +0x1C}.
 *
 * Most of the time of the first loop is one cache miss per node, so it looks ahead. The groups are small (phone profile b40: with a look ahead
 * inside the group only, two thirds of the time was still that miss), so it looks into the next groups too. The virtual calls stay guest calls, with the
 * guest stack pointer of the original. What they may change is read again after them, as in the original. */
#include "physx_actor.h"
#include <string.h>

void sub_0052C800__lifted(void);
void sub_0052D8A0__lifted(void);
void sub_00572230__lifted(void);

/* RECOMP_ICALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { LINK = 0x30, BODY = 0xAC, AHEAD = 12 };

static inline void ask_again(uint32_t group, uint32_t sp)
{
    uint8_t *of = GPTR(group);
    const uint32_t *nodes = GPTR(*(uint32_t *)of);
    int32_t i = *(int32_t *)(of + 8);
    of[0x18] = of[0x19];
    while (--i >= 0) {
        uint32_t node = nodes[i];
        uint8_t *at = GPTR(node);
        if (i >= AHEAD) __builtin_prefetch((uint8_t *)GPTR(nodes[i - AHEAD]) + 0x48, 1);
        if (__builtin_expect(*(uint32_t *)(at + 0x4C) == 0, 1)) {
            at[0x60] = 1;
            continue;
        }
        g_esp = sp;
        g_ecx = node;
        RECOMP_ICALL(MEM32(*(uint32_t *)at + 4));
        at[0x60] = 0;
        nodes = GPTR(*(uint32_t *)of);
    }
}

void sub_0052C800(void)
{
    uint32_t entry = g_esp, graph = g_ecx, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    int32_t i;
    if (!cryo_native_on(0x0052C800u)) { sub_0052C800__lifted(); return; }
    for (i = (int32_t)MEM32(graph + 0x24) - 1; i >= 0; --i) {
        const uint32_t *group = GPTR(MEM32(graph + 0x1C) + 4 * (uint32_t)i);
        if (i >= 6) __builtin_prefetch(GPTR(group[-6]), 1);
        if (i >= 4) __builtin_prefetch(GPTR(MEM32(group[-4]) + 4 * MEM32(group[-4] + 8) - 4));       /* its last nodes: the walk goes backwards */
        if (i >= 2) {
            int32_t last = (int32_t)MEM32(group[-2] + 8), first = last > AHEAD ? last - AHEAD : 0;
            const uint32_t *nodes = GPTR(MEM32(group[-2]));
            while (--last >= first) __builtin_prefetch((uint8_t *)GPTR(nodes[last]) + 0x48, 1);
        }
        ask_again(group[0], entry - 0x18);
    }
    i = (int32_t)MEM32(graph + 0x14);
    if (i > 0) {
        uint8_t *links = GPTR(MEM32(graph + 0x0C));
        while (--i >= 0) links[(uint32_t)i * LINK] = 0;
    } else {
        --i;
    }
    g_eax = (uint32_t)i;
    g_esp = entry + 4;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
}

/* 0x52CB90: the link with an id, by halving; -1 for none and for ids below 1. */
static inline uint32_t find_link(uint32_t graph, int32_t id)
{
    const int32_t *links = GPTR(MEM32(graph + 0x0C));
    int32_t low = 0, high = (int32_t)MEM32(graph + 0x14) - 1;
    if (id <= 0) return ~0u;
    while (low <= high) {
        int32_t middle = (high + low) >> 1, at = links[middle * (LINK / 4) + 1];
        if (id == at) return (uint32_t)middle;
        if (id > at) low = middle + 1;
        else high = middle - 1;
    }
    return ~0u;
}

/* The last of count objects whose id at an offset is the wanted one. Without one the original reads the pointer in front of the array. */
static inline uint32_t find_last(uint32_t array, uint32_t count, uint32_t offset, uint32_t id)
{
    const uint32_t *objects = GPTR(array);
    int32_t i = (int32_t)count;
    while (--i >= 0) if (*(const uint32_t *)((const uint8_t *)GPTR(objects[i]) + offset) == id) return objects[i];
    return MEM32(array - 4);
}

/* 0x5306B0: a group is ready when all its nodes are done. */
static inline uint8_t all_done(uint32_t group)
{
    const uint32_t *nodes = GPTR(MEM32(group));
    int32_t i = (int32_t)MEM32(group + 8);
    uint8_t done = 1;
    while (--i >= 0 && done) done &= *((const uint8_t *)GPTR(nodes[i]) + 0x60);
    return done;
}

#define GROUP_OF(id) find_last(MEM32(graph + 0x1C), MEM32(graph + 0x24), 0x28, id)
#define NODE_OF(group, id) find_last(MEM32(group), MEM32((group) + 8), 0x68, id)

void sub_0052D8A0(void)
{
    uint32_t entry = g_esp, graph = g_ecx, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp;
    if (!cryo_native_on(0x0052D8A0u)) { sub_0052D8A0__lifted(); return; }
    for (int32_t i = 0; i < (int32_t)MEM32(graph + 0x34); ++i) {
        uint32_t link = MEM32(graph + 0x0C) + LINK * find_link(graph, (int32_t)MEM32(MEM32(graph + 0x2C) + 4 * (uint32_t)i));
        uint32_t group = GROUP_OF(MEM32(link + 0x0C)), from = NODE_OF(group, MEM32(link + 0x10)), to;
        group = GROUP_OF(MEM32(link + 0x18));
        to = NODE_OF(group, MEM32(link + 0x1C));
        g_esp = entry - 0x20;
        MEM32(g_esp + 4) = link;
        MEM32(g_esp) = from;
        g_ecx = to;
        RECOMP_ICALL(MEM32(MEM32(to) + 8));
        MEM8(to + 0x60) = 1;
        MEM8(link) = 1;
        MEM8(group + 0x18) = all_done(group);
    }
    g_esp = entry + 4;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
}

void sub_00572230(void)
{
    uint32_t entry = g_esp, owner = g_ecx, ebx0 = g_ebx, esi0 = g_esi, edi0 = g_edi, ebp0 = g_ebp, list = MEM32(owner + 4);
    if (!cryo_native_on(0x00572230u)) { sub_00572230__lifted(); return; }
    for (uint32_t i = 0; i < MEM32(list + 0x1C); ++i, list = MEM32(owner + 4)) {
        uint32_t body = MEM32(list + 0x14) + BODY * i, actor = MEM32(body + 8);
        uint32_t *pose = GPTR(body + 0x7C);
        ask_for_bodies(body, MEM32(list + 0x1C) - i);
        if (actor && own_pose(actor, (float *)pose)) continue;
        if (actor) {
            const uint32_t *position = GPTR(entry - 0x58);
            g_esp = entry - 0x5C;
            MEM32(g_esp) = entry - 0x58;
            g_ecx = actor;
            RECOMP_ICALL(MEM32(MEM32(actor) + 0x28));
            pose[0] = position[0]; pose[1] = position[1]; pose[2] = position[2];
            actor = MEM32(body + 8);
        } else {
            pose[0] = pose[1] = pose[2] = 0;
        }
        if (actor) {
            const uint32_t *m = GPTR(entry - 0x70);
            g_esp = entry - 0x9C;
            MEM32(g_esp) = entry - 0x70;
            g_ecx = actor;
            RECOMP_ICALL(MEM32(MEM32(actor) + 0x2C));
            for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) pose[3 + 3 * r + c] = m[3 * c + r];
        } else {
            for (int k = 0; k < 9; ++k) pose[3 + k] = k % 4 ? 0 : 0x3F800000u;
        }
    }
    g_eax = list;
    g_esp = entry + 4;
    g_ebx = ebx0; g_esi = esi0; g_edi = edi0; g_ebp = ebp0;
}
