/* The SM4 translator represents an indirectly indexed cbuffer by the
 * maximum D3D10 array length, even when the effect declares far less.
 * The packaged BSIF reflection contains the original RDEF block sizes. */
#ifndef R10_CB_RANGE_H
#define R10_CB_RANGE_H
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define R10_DYNAMIC_UBO_DECL "vec4 m[4096];"

/* Keep the original declarations on old ES 3.x drivers, including Adreno
 * 308, and on PowerVR. Explicit overrides are used for device A/B tests. */
static inline unsigned r10_cb_default(int minor, const char *vendor, const char *renderer)
{
    if (minor < 2 || !vendor || !renderer || strstr(vendor, "Imagination") ||
        strstr(renderer, "PowerVR")) return 0;
    const char *adreno = strstr(renderer, "Adreno");
    if (adreno && adreno[strcspn(adreno, "0123456789")] < '6') return 0;
    return 2;
}

static inline uint32_t r10_cb_word(const uint8_t *p)
{
    uint32_t x;
    memcpy(&x, p, sizeof x);
    return x;
}

/* Deliberately limited to a single cb0. Reject incomplete or
 * ambiguous reflection so the device limit remains the fallback. */
static uint32_t r10_cb0_bytes(const uint8_t *data, uint32_t size)
{
    if (!data || size < 32 || memcmp(data, "BSIF", 4)) return 0;
    uint32_t chunks = r10_cb_word(data + 28);
    if (chunks > (size - 32) / 4) return 0;
    for (uint32_t i = 0; i < chunks; ++i) {
        uint32_t at = r10_cb_word(data + 32 + 4 * i);
        if (at > size - 8 || memcmp(data + at, "RDEF", 4)) continue;
        uint32_t n = r10_cb_word(data + at + 4);
        if (n < 28 || n > size - at - 8) return 0;
        const uint8_t *r = data + at + 8;
        uint32_t c = r10_cb_word(r + 4);
        if (r10_cb_word(r) != 1 || c > n - 24 || r10_cb_word(r + c + 20) != 0) return 0;
        uint32_t bytes = r10_cb_word(r + c + 12);
        if (!bytes || bytes > 65536 || (bytes & 15)) return 0;
        uint32_t count = r10_cb_word(r + 8), binds = r10_cb_word(r + 12);
        if (binds > n || count > (n - binds) / 32) return 0;
        for (uint32_t j = 0; j < count; ++j) {
            const uint8_t *b = r + binds + j * 32;
            if (r10_cb_word(b + 4) == 0 && r10_cb_word(b + 20) == 0 && r10_cb_word(b + 24) == 1)
                return bytes;
        }
        return 0;
    }
    return 0;
}

static void r10_cb_patch(char *text, uint32_t limit, uint32_t reflected)
{
    /* A reduced extent is always a space-padded three-digit (or shorter)
     * register count. Only this form may be expanded on a compiler retry. */
    uint32_t bytes = reflected && reflected < 16000 && reflected < limit ? reflected : limit;
    if (bytes < 16 || bytes >= 65536) return;
    for (char *at = text; (at = strstr(at, R10_DYNAMIC_UBO_DECL)); at += sizeof R10_DYNAMIC_UBO_DECL - 1) {
        char size[8];
        snprintf(size, sizeof size, "%4u", bytes / 16u);
        memcpy(at + 7, size, 4);
    }
}

/* The translator uses one std140 vec4 array per block. Static indexing
 * often gives a shorter array than RDEF, so verify the GLSL declaration,
 * not the original CPU resource size, against the linked program. */
static uint32_t r10_cb_declared(const char *text)
{
    const char *s = text ? strstr(text, "vec4 m[") : NULL;
    if (!s || strstr(s + 7, "vec4 m[")) return 0;
    s += 7;
    while (*s == ' ') ++s;
    uint32_t rows = 0;
    while (*s >= '0' && *s <= '9') {
        rows = rows * 10 + (uint32_t)(*s++ - '0');
        if (rows > 4096) return 0;
    }
    return s[0] == ']' && s[1] == ';' ? rows * 16 : 0;
}

static int r10_cb_restore(char *text, uint32_t limit)
{
    char *s = text ? strstr(text, "vec4 m[ ") : NULL;
    if (!s || limit < 16384 || limit > 65536 || !r10_cb_declared(s) ||
        strlen(s) < 13 || s[11] != ']' || s[12] != ';') return 0;
    char size[8];
    snprintf(size, sizeof size, "%4u", limit / 16);
    memcpy(s + 7, size, 4);
    return 1;
}

/* An unrecognized or mismatched declaration must bypass trimming. Keep the
 * greater of the linked and declared sizes for the original padded path. */
static inline int r10_cb_verified(uint32_t declared, uint32_t *linked)
{
    if (declared && declared == *linked) return 1;
    if (declared > *linked) *linked = declared;
    return 0;
}

/* Mode 1 keeps the largest prefix needed by any program seen so far.
 * Mode 2 needs exactly the linked extent. A later draw with a larger
 * extent must upload again even when its resource version is unchanged. */
static inline uint32_t r10_cb_range(unsigned mode, uint32_t width, uint32_t block, uint32_t peak)
{
    if (!block) return width;
    if (mode == 2 || block > width) return block;
    return mode == 1 && peak < width ? peak : width;
}
#endif
