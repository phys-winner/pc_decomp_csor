#include "native_rt.h"

#include <ctype.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern void void_log(const char *fmt, ...);

/* Launch options are immutable after perf-flags.env. Publish complete tables
 * together: wrappers may first enter concurrently on different guest threads. */
static pthread_once_t native_once = PTHREAD_ONCE_INIT;
static int all_off;
static int verify_all;
/* The old parser truncated each string to 511 bytes. At most 256 one-digit
 * tokens separated by one byte fit; retain strtoul's exact base-16 semantics. */
typedef struct { uint32_t values[256]; size_t count; } native_list;
static native_list off_list, verify_list;
int cryo_native_plain;
uint64_t cryo_native_one_off = UINT64_MAX;

static int compare_va(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}
static void parse_list(native_list *out, const char *input) {
    char list[512];
    strncpy(list, input, sizeof list - 1);
    list[sizeof list - 1] = 0;
    const char *cursor = list;
    while (*cursor) {
        char *end = NULL;
        while (*cursor && !isxdigit((unsigned char)*cursor)) cursor++;
        if (!*cursor) break;
        unsigned long value = strtoul(cursor, &end, 16);
        if (end == cursor) { cursor++; continue; }
        out->values[out->count++] = (uint32_t)value;
        cursor = end;
    }
    qsort(out->values, out->count, sizeof out->values[0], compare_va);
}
static int list_has(const native_list *list, uint32_t va) {
    size_t lo = 0, hi = list->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        uint32_t value = list->values[mid];
        if (value == va) return 1;
        if (value < va) lo = mid + 1;
        else hi = mid;
    }
    return 0;
}
static void init_once(void) {
    const char *native = getenv("CRYO_NATIVE");
    const char *verify = getenv("CRYO_NATIVE_VERIFY");
    /* Preserve the default exclusion of impl_004013C5 (gen34 n3 B1 crash).
     * An explicit list, including an empty string, replaces that default. */
    if (!native) native = "004013C5";
    if (strcmp(native, "0") == 0) all_off = 1;
    else parse_list(&off_list, native);
    if (verify && strcmp(verify, "1") == 0) verify_all = 1;
    else if (verify) parse_list(&verify_list, verify);
    if (!all_off && !verify_all && !verify_list.count && off_list.count <= 1) {
        if (off_list.count) cryo_native_one_off = off_list.values[0];
        __atomic_store_n(&cryo_native_plain, 1, __ATOMIC_RELEASE);
    }
}
int cryo_native_on_slow(uint32_t va) {
    pthread_once(&native_once, init_once);
    return !all_off && !list_has(&off_list, va);
}
int cryo_native_verify_slow(uint32_t va) {
    pthread_once(&native_once, init_once);
    return verify_all || list_has(&verify_list, va);
}

void cryo_native_report(uint32_t va, unsigned calls, unsigned mismatches, const char *detail) {
    enum { SLOTS = 32 };
    static uint32_t seen_va[SLOTS];
    static time_t seen_at[SLOTS];
    static int filled;
    time_t now = time(NULL);
    int slot;
    for (slot = 0; slot < filled; slot++) {
        if (seen_va[slot] == va) break;
    }
    if (slot == filled) {
        if (filled == SLOTS) slot = 0;
        else filled++;
        seen_va[slot] = va;
        seen_at[slot] = 0;
    }
    if (seen_at[slot] != 0 && now - seen_at[slot] < 2) return;
    seen_at[slot] = now;
    void_log("[native] va=0x%08x calls=%u mismatch=%u %s", va, calls, mismatches, detail ? detail : "");
}

void cryo_native_state_save(CryoNativeState *state) {
    memset(state, 0, sizeof *state);
    state->eax = g_eax; state->ecx = g_ecx; state->edx = g_edx; state->ebx = g_ebx;
    state->esp = g_esp; state->esi = g_esi; state->edi = g_edi; state->ebp = g_ebp;
    state->flag_k = g_flag_k; state->flag_a = g_flag_a; state->flag_b = g_flag_b; state->flag_cf = g_flag_cf;
    state->backedges = g_backedges;
    memcpy(state->mm, g_mm, sizeof state->mm);
    state->fp_sp = g_fp_sp;
    state->fp_top = g_fp_top;
    state->fpu_cmp = void_fpu_cmp >= 0x10000 ? (void_fpu_cmp & ~0x200u) | ((unsigned)g_fpu_c1<<9) : void_fpu_cmp;
    state->cw = g_fpu_cw;
    state->sw = lift32_status();
    state->raw_sw = g_fpu_sw; state->tw = lift32_tw(); state->raw_tw = g_fpu_tw;
    state->irregular = g_fpu_irregular; state->top_bias = g_fpu_top_bias;
    memcpy(state->st, &g_st[0], sizeof state->st);
    memcpy(state->sti, &g_st_i64[0], sizeof state->sti);
    if (g_esp >= 48) memcpy(state->below, (void *)ADDR(g_esp - 48), 48);
}

void cryo_native_state_restore(const CryoNativeState *state) {
    g_eax = state->eax; g_ecx = state->ecx; g_edx = state->edx; g_ebx = state->ebx;
    g_esp = state->esp; g_esi = state->esi; g_edi = state->edi; g_ebp = state->ebp;
    g_flag_k = state->flag_k; g_flag_a = state->flag_a; g_flag_b = state->flag_b; g_flag_cf = state->flag_cf;
    g_backedges = state->backedges;
    memcpy(g_mm, state->mm, sizeof g_mm);
    g_fp_sp = state->fp_sp;
    g_fp_top = state->fp_top;
    void_fpu_cmp = state->fpu_cmp;
    g_fpu_cw = state->cw;
    g_fpu_sw = state->raw_sw; g_fpu_c1 = (state->sw>>9)&1;
    g_fpu_tw = state->raw_tw; g_fpu_top_bias = state->top_bias;
    g_fpu_irregular = state->irregular;
    g_fpu_fast_limit = g_fpu_irregular ? 0 : 8;
    memcpy(&g_st[0], state->st, sizeof state->st);
    memcpy(&g_st_i64[0], state->sti, sizeof state->sti);
    if (state->esp >= 48) memcpy((void *)ADDR(state->esp - 48), state->below, 48);
}

const char *cryo_native_state_diff(const CryoNativeState *a, const CryoNativeState *b) {
    if (a->eax != b->eax || a->ecx != b->ecx || a->edx != b->edx || a->ebx != b->ebx) return "gpr";
    if (a->esp != b->esp || a->esi != b->esi || a->edi != b->edi || a->ebp != b->ebp) return "gpr";
    if (a->flag_k != b->flag_k || a->flag_a != b->flag_a || a->flag_b != b->flag_b || a->flag_cf != b->flag_cf) return "flags";
    /* g_backedges is the host yield poll, not guest-visible state. A native
     * loop and the lifted RECOMP_BACKEDGE sites bump it a different number of
     * times (cisqrt's in-game mismatches were this counter alone). */
    if (memcmp(a->mm, b->mm, sizeof a->mm) != 0) return "mm";
    if (a->fp_sp != b->fp_sp || a->fp_top != b->fp_top || a->cw != b->cw || a->fpu_cmp != b->fpu_cmp || a->sw != b->sw || a->tw != b->tw || a->top_bias != b->top_bias) return "x87";
    if (memcmp(a->st, b->st, sizeof a->st) != 0 || memcmp(a->sti, b->sti, sizeof a->sti) != 0) return "x87";
    if (memcmp(a->below, b->below, sizeof a->below) != 0) return "stack";
    return NULL;
}
