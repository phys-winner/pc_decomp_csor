/* sub_005ABAE0: replaces the words of all #define lines read so far in one line of a script.
 *
 * The original looks for every define in every line with strstr: a tenth of the game thread's time while a level loads. Nearly no
 * line has one. Here a table of the letter pairs of the line rules most defines out with one look; the rest is searched as before.
 * Same rules: a word counts when the characters next to it are none of 0-9 A-Z _ ` a-z (signed compare), the text goes on behind the
 * replacement, later defines see the new text. The work is done on a copy: when something does not fit (a line of more than 255
 * characters overruns the original's buffer, an empty define), nothing has been changed and the original runs. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* memmem */
#endif
#include "library_ports.h"

extern void sub_005ABAE0__lifted(void);

enum { SD_VA = 0x005ABAE0, SD_COUNT = 0x087E59A0, SD_NAME = 0x087E59A4, SD_TEXT = 0x087F59A4, SD_STRIDE = 32, SD_MAX = 2048,
       SD_LINE = 256, SD_FRAME = 0x140 };

static int sd_word(uint8_t c) {
    const int s = (int8_t)c;
    return (s >= 0x5F && s <= 0x7A) || (s >= 0x30 && s <= 0x39) || (uint8_t)(c - 0x41) <= 0x19;
}
static uint32_t sd_pair(uint8_t a, uint8_t b) { return ((uint32_t)a * 67u ^ b) & 2047u; }
static void sd_pairs(uint64_t *seen, const char *s, size_t n) {
    memset(seen, 0, 2048 / 8);
    for (size_t i = 0; i < n; ++i) {            /* the last one with the terminator: for defines of one character */
        const uint32_t p = sd_pair((uint8_t)s[i], (uint8_t)s[i + 1]);
        seen[p >> 6] |= UINT64_C(1) << (p & 63);
    }
}

/* 1 done, 0 not for this code (nothing changed) */
static int sd_line(uint32_t str, uint32_t count) {
    char line[SD_LINE], made[SD_LINE];
    uint64_t seen[2048 / 64];
    const char *names = (const char *)ADDR(SD_NAME);
    size_t n = strnlen((const char *)ADDR(str), SD_LINE), high;
    if (n >= SD_LINE) return 0;
    memcpy(line, (const char *)ADDR(str), n + 1);
    if (memmem(line, n, "#define", 7)) return 0;
    sd_pairs(seen, line, n);
    high = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const char *name = names + (size_t)i * SD_STRIDE, *text;
        size_t len, add, from = 0;
        if (!name[0]) return 0;
        if (name[1]) {
            const uint32_t p = sd_pair((uint8_t)name[0], (uint8_t)name[1]);
            if (!(seen[p >> 6] >> (p & 63) & 1)) continue;
        }
        len = strnlen(name, SD_LINE);
        text = (const char *)ADDR(SD_TEXT + i * SD_STRIDE);
        add = strnlen(text, SD_LINE);
        if (len >= SD_LINE || add >= SD_LINE) return 0;
        for (;;) {
            const char *hit = from <= n ? memmem(line + from, n - from, name, len) : NULL;
            size_t at;
            if (!hit) break;
            at = (size_t)(hit - line);
            if ((at && sd_word((uint8_t)line[at - 1])) || sd_word((uint8_t)line[at + len])) { from = at + len; continue; }
            if (n - len + add >= SD_LINE) return 0;
            memcpy(made, line, at);
            memcpy(made + at, text, add);
            memcpy(made + at + add, line + at + len, n - at - len + 1);
            n = n - len + add;
            memcpy(line, made, n + 1);          /* what is behind the end stays, as in the original */
            if (n + 1 > high) high = n + 1;
            from = at + add;
            sd_pairs(seen, line, n);
        }
    }
    if (high) memcpy((void *)ADDR(str), line, high);
    return 1;
}

static void sd_impl(void) {
    const uint32_t sp = g_esp, str = MEM32(sp + 4), count = MEM32(SD_COUNT);
    if ((int32_t)count <= 0 || count > SD_MAX || !str || !port_range(str, SD_LINE, 1) ||
        (str < sp + 8 && str + SD_LINE > sp - SD_FRAME) || (str + SD_LINE > SD_COUNT && str < SD_TEXT + SD_MAX * SD_STRIDE) || !sd_line(str, count)) {
        sub_005ABAE0__lifted();
        return;
    }
    for (uint32_t i = 0; i < count; i += 64) RECOMP_BACKEDGE();
    g_eax = count;
    g_ecx = MEM32(0x006C32A0u);                 /* the stack cookie, from its check */
    g_esp = sp + 4;
}

void sub_005ABAE0(void) {
    static unsigned calls, bad;
    if (!cryo_native_on(SD_VA) || !port_stack_valid()) { sub_005ABAE0__lifted(); return; }
    if (cryo_native_verify(SD_VA)) {            /* eax and the line, not the scratch registers and the dead stack */
        CryoNativeState in, native;
        const uint32_t str = MEM32(g_esp + 4);
        char before[SD_LINE], after[SD_LINE];
        if (!str || !port_range(str, SD_LINE, 1)) { sub_005ABAE0__lifted(); return; }
        memcpy(before, (void *)ADDR(str), SD_LINE);
        cryo_native_state_save(&in);
        sd_impl();
        cryo_native_state_save(&native);
        memcpy(after, (void *)ADDR(str), SD_LINE);
        cryo_native_state_restore(&in);
        memcpy((void *)ADDR(str), before, SD_LINE);
        sub_005ABAE0__lifted();
        const char *why = g_eax != native.eax ? "eax" : memcmp(after, (void *)ADDR(str), SD_LINE) ? "line" : NULL;
        ++calls; if (why) ++bad;
        cryo_native_report(SD_VA, calls, bad, why);
        return;
    }
    sd_impl();
}
