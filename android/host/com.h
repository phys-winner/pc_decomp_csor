/* Guest-visible COM objects implemented by the host.
 *
 * A guest object is 8 bytes of guest memory: the vtable VA (a table of
 * synthetic method VAs) and an index into the host object table. Methods are
 * stdcall with `this` as the first stack argument. */
#ifndef VOID_COM_H
#define VOID_COM_H
#include "host.h"
#include <stdlib.h>

#define VOID_COM_MAX_OBJECTS 65536u
#define VOID_COM_HASH 131072u
extern void *void_com_objects[VOID_COM_MAX_OBJECTS];
extern uint32_t void_com_hash_guest[VOID_COM_HASH];
extern uint32_t void_com_hash_index[VOID_COM_HASH];
extern void *void_com_hash_obj[VOID_COM_HASH];

typedef struct void_com_class {
    const char *name;
    int count;
    const void_fn *methods;
    uint32_t vtable;      /* built on first use */
} void_com_class;

typedef struct void_com_object {
    void_com_class *cls;
    uint32_t guest;       /* the guest object VA */
    int refs;
    void (*destroy)(struct void_com_object *);
} void_com_object;

uint32_t void_com_vtable(void_com_class *cls);
/* Allocate the guest half of host object `object` (which must start with a
 * void_com_object header). extra_guest bytes follow the 8-byte header. */
uint32_t void_com_wrap(void_com_object *object, void_com_class *cls, uint32_t extra_guest);

/* CRYO_HOST_FAST=0 keeps the pre-hc1 COM and publish paths. Default is on.
 * Read once per translation unit (no LTO). */
static inline int cryo_host_fast(void)
{
    static int on = -1;
    if (on < 0) {
        const char *env = getenv("CRYO_HOST_FAST");
        on = (env && env[0] == '1' && env[1] == 0); /* default OFF: neutral in gen35 arms H/GH */
    }
    return on;
}

/* Host-side map filled at wrap time. A live object is recognised without
 * touching guest memory (the guest window is PROT_NONE until committed, so
 * reading guest+4 of a bad pointer would fault). Misses use the old checks. */
static inline void *void_com_cached(uint32_t guest)
{
    if (!guest || !cryo_host_fast()) return NULL;
    uint32_t i = (guest * 0x9E3779B1u) & (VOID_COM_HASH - 1u);
    for (uint32_t n = 0; n < 64u; ++n) {
        uint32_t s = (i + n) & (VOID_COM_HASH - 1u);
        uint32_t g = __atomic_load_n(&void_com_hash_guest[s], __ATOMIC_ACQUIRE);
        if (g == 0) return NULL;
        if (g != guest) continue;
        void *o = void_com_hash_obj[s];
        uint32_t index = void_com_hash_index[s];
        if (o && index < VOID_COM_MAX_OBJECTS && void_com_objects[index] == o &&
            ((void_com_object *)o)->guest == guest)
            return o;
        return NULL;
    }
    return NULL;
}

/* The common case of the checks in void_com_try_slow, inline: the guest header lies in one
 * readable page and names a live object that points back at it. NULL only means "ask the
 * slow path", which also owns the traps. */
static inline void *void_com_live(uint32_t guest)
{
    if (!guest || (guest & 0xFFFu) > 0xFF8u || !(void_page_access[guest >> 12] & VOID_PAGE_READ)) return NULL;
    uint32_t index = MEM32(guest + 4);
    if (!index || index >= VOID_COM_MAX_OBJECTS) return NULL;
    void_com_object *object = (void_com_object *)void_com_objects[index];
    return object && object->guest == guest ? object : NULL;
}

void *void_com_try_slow(uint32_t guest);
void *void_com_host_slow(uint32_t guest);

/* Callers include this header. The out-of-line copies in com.c stay for any
 * reference that is not compiled against the inline (nothing takes their address). */
#ifdef CRYO_COM_EXTERNAL
void *void_com_host(uint32_t guest_this);
/* NULL when `guest` is not one of our objects. Does not trap. */
void *void_com_try(uint32_t guest);
#else
static inline void *void_com_try(uint32_t guest)
{
    void *hit = void_com_live(guest);
    if (hit) return hit;
    hit = void_com_cached(guest);
    return hit ? hit : void_com_try_slow(guest);
}
static inline void *void_com_host(uint32_t guest_this)
{
    void *hit = void_com_live(guest_this);
    if (hit) return hit;
    hit = void_com_cached(guest_this);
    return hit ? hit : void_com_host_slow(guest_this);
}
#endif
uint32_t void_com_addref(void_com_object *object);
uint32_t void_com_release(void_com_object *object);
int void_guid_equal(uint32_t guid_va, const uint8_t guid[16]);
void void_guid_format(uint32_t guid_va, char out[40]);

#define THIS_ ARG(0)

/* A COM method popping `nargs` dwords including `this`. */
#define COM_METHOD(prefix, name, nargs) \
    static uint32_t prefix##_##name##_impl(void); \
    static void prefix##_##name(void) { VOID_HOST_CALL_BEGIN(); uint32_t _r = prefix##_##name##_impl(); VOID_HOST_CALL_END(); g_eax = _r; g_esp += 4u + 4u * (nargs); } \
    static uint32_t prefix##_##name##_impl(void)

/* An unimplemented slot: traps with the interface and slot name. */
#define COM_TODO(prefix, name) \
    static void prefix##_##name(void) { \
        void_log("[com] %s::%s is not implemented (caller %08X)", #prefix, #name, g_cur_func); \
        void_lift_trap(g_cur_func, "unimplemented COM method"); }

#endif
