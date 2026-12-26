/* D3DX9 zlib 1.1.4 API bridge. See the accompanying relay REPORT.md.
 * Init/Reset/End retain the lifted guest allocation and lifetime operations;
 * the decompression engine and its pointer-rich state are entirely native.
 * No guest z_stream is ever cast to a host z_stream.
 * Guest execution is serialized by the runtime machine lock. */
#include "zlib114/namespace.h"
#include "zlib114/zlib.h"
#include "library_ports.h"
#include "../host/cryo_loadstat.h"

#ifdef CRYO_NATIVE_INFLATE_TEST
/* The standalone differential harness does not link the Android load monitor. */
cryo_ls_counter cryo_ls_counters[CLS_COUNT];
int cryo_ls_enabled;
int cryo_ls_cpu_enabled;
pthread_t cryo_ls_main_thread;
#endif

extern void sub_302F438A__lifted(void);
extern void sub_302F42A6__lifted(void);
extern void sub_302F43A8__lifted(void);
extern void sub_302F4260__lifted(void);
extern void sub_302F4217__lifted(void);

typedef struct NativeInflate {
    uint32_t guest, token;
    int verify;
    z_stream host;
    struct NativeInflate *next;
} NativeInflate;
static NativeInflate *streams;
static unsigned lifted_lifetime_depth;
static unsigned verify_calls, verify_bad;
#ifdef CRYO_NATIVE_INFLATE_TEST
unsigned cryo_inflate_native_count;
unsigned cryo_inflate_active(void) {
    unsigned n = 0;
    for (NativeInflate *s = streams; s; s = s->next) ++n;
    return n;
}
#endif

static NativeInflate *lookup(uint32_t p) {
    for (NativeInflate *s = streams; s; s = s->next)
        if (s->guest == p) return s;
    return NULL;
}
static void discard(NativeInflate *s) {
    NativeInflate **link = &streams;
    while (*link && *link != s) link = &(*link)->next;
    if (*link) *link = s->next;
    inflateEnd(&s->host);
    free(s);
}
static int enabled(void) {
    /* A partial per-address disable must select one coherent implementation. */
    return cryo_native_on(0x302F438A) && cryo_native_on(0x302F42A6) &&
           cryo_native_on(0x302F43A8) && cryo_native_on(0x302F4260) &&
           cryo_native_on(0x302F4217);
}

/* These are the original image's immutable, NUL-terminated guest strings.
 * Return the exact original VA, including the distance string's interior VA. */
static uint32_t guest_message(const char *msg) {
    static const uint32_t addresses[] = {
        0x3001B1A4, 0x3001B1B4, 0x3001B1CC, 0x3001B1E4, 0x3001B1F8,
        0x3001B31C, 0x3001B338, 0x3001B35C, 0x3001B37C, 0x3001BE9C,
        0x3001BEB4, 0x3001D1F0, 0x3001D214, 0x3001D23C, 0x3001D25C,
        0x3001D280, 0x3001D2A4, 0x3001D2C0
    };
    if (!msg) return 0;
    for (size_t i = 0; i < sizeof addresses / sizeof *addresses; ++i)
        if (!strcmp(msg, (const char *)ADDR(addresses[i]))) return addresses[i];
    /* All 1.1.4 inflate messages are enumerated above. */
    abort();
}
static void import_fields(NativeInflate *s) {
    uint32_t p = s->guest;
    s->host.next_in = MEM32(p) ? (Bytef *)ADDR(MEM32(p)) : NULL;
    s->host.avail_in = MEM32(p + 4);
    s->host.total_in = MEM32(p + 8);
    s->host.next_out = MEM32(p + 12) ? (Bytef *)ADDR(MEM32(p + 12)) : NULL;
    s->host.avail_out = MEM32(p + 16);
    s->host.total_out = MEM32(p + 20);
    s->host.data_type = (int)MEM32(p + 44);
    s->host.adler = MEM32(p + 48);
    s->host.reserved = MEM32(p + 52);
}
static void export_fields(NativeInflate *s) {
    uint32_t p = s->guest;
    MEM32(p) = s->host.next_in ? (uint32_t)((uintptr_t)s->host.next_in - VOID_GUEST_BASE) : 0;
    MEM32(p + 4) = s->host.avail_in;
    MEM32(p + 8) = (uint32_t)s->host.total_in;
    MEM32(p + 12) = s->host.next_out ? (uint32_t)((uintptr_t)s->host.next_out - VOID_GUEST_BASE) : 0;
    MEM32(p + 16) = s->host.avail_out;
    MEM32(p + 20) = (uint32_t)s->host.total_out;
    MEM32(p + 24) = guest_message(s->host.msg);
    MEM32(p + 44) = (uint32_t)s->host.data_type;
    MEM32(p + 48) = (uint32_t)s->host.adler;
}
static void initialize(int init2) {
    uint32_t sp = g_esp, p = MEM32(sp + 4);
    int w = init2 ? (int)MEM32(sp + 8) : 15;
    int use = !lifted_lifetime_depth && enabled() && p && port_range(p, 56, 1) &&
        (!MEM32(p + 32) || MEM32(p + 32) == 0x302F60F4) &&
        (!MEM32(p + 36) || MEM32(p + 36) == 0x302F6119);
    NativeInflate *old = lookup(p);
    /* Nested lifted Init_/Init2_/Reset calls must never see old native state. */
    if (old) discard(old);
    ++lifted_lifetime_depth;
    if (init2) sub_302F42A6__lifted(); else sub_302F438A__lifted();
    --lifted_lifetime_depth;
    if (!use || (int32_t)g_eax != Z_OK) return;
    NativeInflate *s = calloc(1, sizeof *s);
    if (!s) return; /* guest allocation already succeeded: remain lifted */
    s->guest = p;
    s->token = MEM32(p + 28);
    s->verify = cryo_native_verify(0x302F438A) || cryo_native_verify(0x302F42A6) ||
        cryo_native_verify(0x302F43A8) || cryo_native_verify(0x302F4260) ||
        cryo_native_verify(0x302F4217);
    import_fields(s);
    if (inflateInit2_(&s->host, w, ZLIB_VERSION, sizeof(z_stream)) != Z_OK) {
        free(s); return;
    }
    /* Init does not change application-owned next pointers, avail counts,
     * data_type or reserved. Raw streams also preserve the caller's adler. */
    import_fields(s);
    s->next = streams; streams = s;
}

void sub_302F438A(void) { initialize(0); }
void sub_302F42A6(void) { initialize(1); }

void sub_302F43A8(void) {
    CRYO_LS_SCOPE(CLS_INFLATE, 0);
    uint32_t sp = g_esp, p = MEM32(sp + 4);
    NativeInflate *s = lookup(p);
    if (!s || MEM32(p + 28) != s->token) {
        if (s) discard(s);
        loadstat.fallbacks = 1;
        uint32_t available = loadstat.start && p && port_range(p, 56, 0) ? MEM32(p + 16) : 0;
        sub_302F43A8__lifted();
        if (loadstat.start && p && port_range(p, 56, 0) && MEM32(p + 16) <= available) loadstat.bytes = available - MEM32(p + 16);
        return;
    }
    uint8_t before[56], after[56];
    uint8_t *saved = NULL, *expected = NULL;
    uint32_t out = MEM32(p + 12), n = MEM32(p + 16);
    uint32_t incoming_eax = g_eax;
    if (s->verify) {
        if (n) { saved = malloc(n); expected = malloc(n); }
        if (n && (!saved || !expected)) {
            free(saved); free(expected); discard(s);
            loadstat.fallbacks = 1;
            uint32_t available = loadstat.start && p && port_range(p, 56, 0) ? MEM32(p + 16) : 0;
            sub_302F43A8__lifted();
            if (loadstat.start && p && port_range(p, 56, 0) && MEM32(p + 16) <= available) loadstat.bytes = available - MEM32(p + 16);
            return;
        }
        memcpy(before, (void *)ADDR(p), sizeof before);
        if (n) memcpy(saved, (void *)ADDR(out), n);
    }
    import_fields(s);
#ifdef CRYO_NATIVE_INFLATE_TEST
    ++cryo_inflate_native_count;
#endif
    int result = inflate(&s->host, (int)MEM32(sp + 8));
    export_fields(s);
    loadstat.bytes = n - s->host.avail_out;
    if (s->verify) {
        memcpy(after, (void *)ADDR(p), sizeof after);
        if (n) memcpy(expected, (void *)ADDR(out), n);
        memcpy((void *)ADDR(p), before, sizeof before);
        if (n) memcpy((void *)ADDR(out), saved, n);
        g_eax = incoming_eax;
        sub_302F43A8__lifted();
        loadstat.bytes = MEM32(p + 16) <= n ? n - MEM32(p + 16) : 0;
        const char *diff = NULL;
        if ((int32_t)g_eax != result) diff = "inflate result";
        else if (memcmp(after, (void *)ADDR(p), sizeof after)) diff = "inflate stream";
        else if (n && memcmp(expected, (void *)ADDR(out), n)) diff = "inflate output";
        ++verify_calls;
        if (diff) { ++verify_bad; discard(s); }
        cryo_native_report(0x302F43A8, verify_calls, verify_bad, diff);
        free(saved); free(expected);
        /* The shadow guest state is current; on mismatch the entire remaining
         * stream safely continues lifted, with the oracle result authoritative. */
        return;
    }
    g_eax = (uint32_t)result;
    /* stdcall ret 8. EBX/ESI/EDI/EBP and the FPU/MMX are untouched.
     * ECX/EDX/EFLAGS and dead below-ESP slots are caller-saved, unspecified. */
    g_esp = sp + 12;
}

void sub_302F4217(void) {
    uint32_t p = MEM32(g_esp + 4);
    NativeInflate *s = lookup(p);
    sub_302F4217__lifted();
    if (s && (int32_t)g_eax == Z_OK) {
        inflateReset(&s->host);
        import_fields(s);
    }
}

void sub_302F4260(void) {
    uint32_t p = MEM32(g_esp + 4);
    NativeInflate *s = lookup(p);
    if (s && p && MEM32(p + 36)) discard(s);
    sub_302F4260__lifted();
}
