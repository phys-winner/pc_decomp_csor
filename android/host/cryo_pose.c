#include "host.h"
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

#define POSE_COUNT 0x087E5998u
#define POSE_NAMES 0x087C1998u
#define POSE_VALUES 0x087E1998u

static _Atomic int indices[3] = {-1, -1, -1};
static _Atomic uint64_t rescanned_ns;
static const char *const wanted[3] = {"playerpos.x", "playerpos.y", "playerpos.z"};

int void_cryo_player_pose(float pos[3], float angle[2])
{
    if (!pos || !void_vm_readable(POSE_COUNT, 4)) return 0;
    uint32_t count = MEM32(POSE_COUNT);
    if (!count || count > 4096 || !void_vm_readable(POSE_NAMES, count * 32u) ||
        !void_vm_readable(POSE_VALUES, count * 4u)) return 0;

    int found[3];
    int valid = 1;
    for (int k = 0; k < 3; ++k) {
        found[k] = atomic_load_explicit(&indices[k], memory_order_relaxed);
        if (found[k] < 0 || (uint32_t)found[k] >= count ||
            !void_vm_readable(POSE_NAMES + (uint32_t)found[k] * 32u, 32) ||
            strncmp((const char *)ADDR(POSE_NAMES + (uint32_t)found[k] * 32u), wanted[k], 32)) valid = 0;
    }
    if (!valid) {
        uint64_t now = void_monotonic_ns(), last = atomic_load_explicit(&rescanned_ns, memory_order_relaxed);
        if (now >= last && now - last >= 1000000000u &&
            atomic_compare_exchange_strong_explicit(&rescanned_ns, &last, now, memory_order_relaxed, memory_order_relaxed)) {
            int scan[3] = {-1, -1, -1};
            const char *names = (const char *)ADDR(POSE_NAMES);
            for (uint32_t i = 0; i < count; ++i)
                for (int k = 0; k < 3; ++k)
                    if (!strncmp(names + (size_t)i * 32u, wanted[k], 32)) scan[k] = (int)i;
            for (int k = 0; k < 3; ++k) atomic_store_explicit(&indices[k], scan[k], memory_order_relaxed);
            memcpy(found, scan, sizeof found);
        } else return 0;
    }
    for (int k = 0; k < 3; ++k) {
        if (found[k] < 0 || (uint32_t)found[k] >= count) return 0;
        uint32_t address = POSE_VALUES + (uint32_t)found[k] * 4u;
        memcpy(&pos[k], (const void *)ADDR(address), sizeof pos[k]);
        if (!isfinite(pos[k])) return 0;
    }
    angle[0] = angle[1] = 0.0f; /* No proven script-table angle source. */
    return 1;
}
