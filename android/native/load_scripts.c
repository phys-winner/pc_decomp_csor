/* sub_0040A907 (body 0x004D4B60, LoadScripts): keep the parsed material flags.
 *
 * A save stores two flag words per material (+298h, +29Ch) by name and variant
 * number, and LoadScripts copies them over the live table. Variant numbers follow
 * the enumeration order of description/Materials when the save was written. If
 * that order differs, the record of a variant lands on the base material and
 * clears its static bits. $overwrite (40000000h) is one of them: the model masks
 * were computed from the parsed flags, so the depth pre-pass then skips the
 * first-person hand and weapon, and every later pass (depth EQUAL) draws nothing.
 *
 * Static bits come from the .mtr files and never change at run time. The engine
 * itself changes only the lock bit 10h (+298h) and the usage bits 7 (+29Ch), so
 * only those are taken from the save. CRYO_NATIVE=0040A907 restores the original. */
#include "library_ports.h"

extern void sub_0040A907__lifted(void);
void void_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

enum {
    LS_VA = 0x0040A907, LS_TABLE = 0x0877E148, LS_COUNT = 0x0877E150,
    LS_STRIDE = 716, LS_FLAGS = 0x298, LS_USAGE = 0x29C,
    LS_LIVE_FLAGS = 0x10, LS_LIVE_USAGE = 7
};

void sub_0040A907(void) {
    uint32_t table = MEM32(LS_TABLE), count = MEM32(LS_COUNT);
    uint32_t *parsed = NULL;
    unsigned kept = 0, usage = 0;
    char names[200];
    size_t used = 0;
    if (cryo_native_on(LS_VA) && count && count <= 65536u && port_range(table, count * LS_STRIDE, 1))
        parsed = malloc((size_t)count * 2 * sizeof *parsed);
    if (!parsed) {
        void_log("[h14] material flags not guarded: table=%08x count=%u", table, count);
        sub_0040A907__lifted();
        return;
    }
    for (uint32_t i = 0; i < count; ++i) {
        parsed[2 * i] = MEM32(table + i * LS_STRIDE + LS_FLAGS);
        parsed[2 * i + 1] = MEM32(table + i * LS_STRIDE + LS_USAGE);
    }
    sub_0040A907__lifted();
    if (MEM32(LS_TABLE) != table || MEM32(LS_COUNT) != count) {
        void_log("[h14] material table replaced during LoadScripts: %08x/%u -> %08x/%u",
                 table, count, MEM32(LS_TABLE), MEM32(LS_COUNT));
        free(parsed);
        return;
    }
    names[0] = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t at = table + i * LS_STRIDE;
        uint32_t flags = MEM32(at + LS_FLAGS), use = MEM32(at + LS_USAGE);
        uint32_t want = (parsed[2 * i] & ~(uint32_t)LS_LIVE_FLAGS) | (flags & LS_LIVE_FLAGS);
        uint32_t want_use = (parsed[2 * i + 1] & ~(uint32_t)LS_LIVE_USAGE) | (use & LS_LIVE_USAGE);
        if (want_use != use) { MEM32(at + LS_USAGE) = want_use; ++usage; }
        if (want == flags) continue;
        MEM32(at + LS_FLAGS) = want;
        ++kept;
        if (used < sizeof names - 1) {
            int n = snprintf(names + used, sizeof names - used, " %.40s:%08x->%08x",
                             (const char *)ADDR(at), flags, want);
            if (n > 0) used += (size_t)n;
        }
    }
    free(parsed);
    void_log("[h14] material flags kept: %u, usage words: %u, of %u;%s", kept, usage, count, names);
}
