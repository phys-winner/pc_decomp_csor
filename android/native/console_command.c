/* 0x5A7B80 cdecl (line, typed): one line of a script or of the console, "name = value" or "command arguments". Handled here is a line that sets
 * a script variable while the game runs: its name is looked for in up to some thousand names of 32 bytes, and 0x59E3D0 sets it. The line is
 * examined before anything is written. A line with a macro in it, a command, and a line while a script file is read run in the lifted body.
 *
 * 0x4CD4B0 (thunk 0x40BD34) cdecl (a, b): are two strings equal. The lifted body of a line calls it for every name of a variable before it comes to
 * the commands. When the search here has found no such variable, the first of these calls goes on to the last name, with the registers of the loop
 * as they are there. */
#include "engine_math.h"
#include "find_bytes.h"

void sub_005A7B80__lifted(void);
void sub_00408BFC(void);
void sub_0040BD34__lifted(void);

/* RECOMP_CALL publishes these. */
static uint32_t _cf, _flag_k, _flag_a, _flag_b;

enum { NAMES = 0x87C1998, NAME_COUNT = 0x87E5998, VALUES = 0x87E1998, MACROS = 0x87E59A4, MACRO_COUNT = 0x87E59A0, SAID = 0x87BAAE4, READING = 0x87BAAE8,
       DEPTH = 0x87BAAEC, LAST_LINE = 0x87BD488, LOCALE_CHANGED = 0x8861754, FRAME = 0x167C, LINE = 0x210 };

/* the line without spaces around it; 0 when it is empty or too long */
static uint32_t trimmed(const char *from, char *to)
{
    size_t size = strnlen(from, 256);
    if (size > 255) return 0;
    while (*from == ' ') { ++from; --size; }
    while (size && from[size - 1] == ' ') --size;
    memcpy(to, from, size);
    to[size] = 0;
    return (uint32_t)size;
}

static int has_macro(const char *line, size_t size)
{
    int32_t count = (int32_t)MEM32(MACRO_COUNT);
    uint64_t letters[4] = {0};
    if (count <= 0) return 0;
    for (size_t i = 0; i < size; ++i) letters[(uint8_t)line[i] >> 6] |= 1ull << (line[i] & 63);
#define THERE(c) (letters[(uint8_t)(c) >> 6] >> ((c) & 63) & 1)
    if (THERE('#') && find_bytes(line, size, "#define", 7)) return 0;       /* such a line is left as it is */
    for (int32_t i = 0; i < count; ++i) {
        const char *name = GPTR(MACROS + 32 * (uint32_t)i);
        if (!name[0]) return 1;
        if (!THERE(name[0]) || (name[1] && !THERE(name[1]))) continue;
        if (find_bytes(line, size, name, strlen(name))) return 1;
    }
#undef THERE
    return 0;
}

static int32_t variable(const char *name, size_t size)
{
    int32_t count = (int32_t)MEM32(NAME_COUNT);
    const char *names = GPTR(NAMES);
    uint64_t want = 0, mask = size < 7 ? (1ull << (8 * size + 8)) - 1 : ~0ull;
    memcpy(&want, name, size < 8 ? size : 8);
    for (int32_t i = 0; i < count; ++i, names += 32) {
        uint64_t have;
        memcpy(&have, names, 8);
        if (!((have ^ want) & mask) && !memcmp(names, name, size + 1)) return i;
    }
    return -1;
}

static _Thread_local struct { uint32_t count, text; } nameless;      /* the line in hand names none of so many variables */

void sub_0040BD34(void)
{
    if (!cryo_native_on(0x0040BD34u)) { sub_0040BD34__lifted(); return; }
    uint32_t a = MEM32(g_esp + 4), b = MEM32(g_esp + 8), i = 0;
    if (b == NAMES && nameless.count) {
        uint32_t last = nameless.count - 1;
        if (a == nameless.text && !g_esi && g_edi == NAMES && g_ebx == nameless.count) {
            g_esi = last;
            b = g_edi = NAMES + 32 * last;
        }
        nameless.count = 0;
    }
    const uint8_t *one = GPTR(a), *other = GPTR(b);
    while (one[i] == other[i] && one[i]) ++i;
    g_eax = (g_eax & ~0xFFu) | (one[i] == other[i]);
    g_ecx = (g_ecx & ~0xFFu) | other[i];
    g_edx = a + i;
    g_esp += 4;
}

void sub_005A7B80(void)
{
    uint32_t start = g_esp, line = MEM32(start + 4), value = 0;
    char text[256 + 8], *name = text, *end;
    if (!cryo_native_on(0x005A7B80u) || MEM32(start + 8) || MEM32(READING) || (int32_t)MEM32(DEPTH) < 0 || MEM32(LOCALE_CHANGED)) goto lifted;
    uint32_t size = trimmed(GPTR(line), text);
    if (!size) goto lifted;
    if (*name == '@') {
        ++name;
        --size;
        if (!size) goto lifted;
    } else if (*(const float *)GPTR(VALUES + 4 * MEM32(0x877DE80)) != 0.0f || has_macro(name, size)) goto lifted;     /* the first: every line is shown */
    for (end = name; *end && *end != ' ' && *end != '='; ++end) {
        if (*end >= 'A' && *end <= 'Z') *end += 32;
    }
    size_t length = (size_t)(end - name);
    if (*end) {
        *end = 0;
        char *from = end + 1;
        while (*from == '=' || *from == ' ') ++from;
        if (*from) value = start - LINE + (uint32_t)(from - name);
    }
    if (length > 31 || !strcmp(name, "sound") || !strcmp(name, "call") || !strcmp(name, "_call")) goto lifted;
    int32_t index = variable(name, length);
    if (index < 0) {
        nameless.count = (int32_t)MEM32(NAME_COUNT) > 0 ? MEM32(NAME_COUNT) : 0;
        nameless.text = start - LINE;
        sub_005A7B80__lifted();
        nameless.count = 0;
        return;
    }
    MEM32(SAID) = name == text;
    strcpy(GPTR(LAST_LINE), GPTR(line));
    memcpy(GPTR(start - LINE), name, size + 1);
    g_esp = start - FRAME;
    PUSH32(g_esp, value);
    PUSH32(g_esp, start - LINE);
    PUSH32(g_esp, VALUES + 4 * (uint32_t)index);
    RECOMP_CALL(sub_00408BFC);
    g_esp = start + 4;
    return;
lifted:
    sub_005A7B80__lifted();
}
