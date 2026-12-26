/* cryo_image_test <original> <base hex> <damaged copies> <output>: writes the prepared image, then feeds damaged copies. Each copy
 * ends at a page that cannot be read, so a read past its end crashes. */
#include "../android/host/cryo_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static uint32_t seed = 1;
static uint32_t next(void) { seed = seed * 1664525u + 1013904223u; return seed >> 8; }

int main(int argc, char **argv)
{
    if (argc != 5) return 9;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 9;
    fseek(f, 0, SEEK_END);
    size_t n = (size_t)ftell(f), m;
    rewind(f);
    uint8_t *file = malloc(n);
    if (!file || fread(file, 1, n, f) != n) return 9;
    fclose(f);
    const char *why;
    uint32_t base = (uint32_t)strtoul(argv[2], NULL, 16);
    uint8_t *out = cryo_image_prepare(file, n, base, &m, &why);
    if (!out) { printf("refused: %s\n", why); return 2; }
    f = fopen(argv[4], "wb");
    if (!f || fwrite(out, 1, m, f) != m || fclose(f)) return 9;
    free(out);

    size_t span = (n + 4095) & ~(size_t)4095;
    uint8_t *area = VirtualAlloc(NULL, span + 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD old;
    if (!area || !VirtualProtect(area + span, 4096, PAGE_NOACCESS, &old)) return 9;
    int count = atoi(argv[3]), usable = 0;
    for (int i = 0; i < count; ++i) {
        size_t size = i % 4 ? n : next() % n;
        uint8_t *copy = area + span - size;
        memcpy(copy, file, size);
        for (uint32_t k = 1 + next() % 6; size && k; --k) {
            size_t at = i & 1 ? next() % 0x600 : next();
            copy[at % size] = (uint8_t)next();
        }
        out = cryo_image_prepare(copy, size, base, &m, &why);
        usable += out != NULL;
        free(out);
    }
    printf("%d damaged copies without a crash, %d of them still usable", count, usable);
    return 0;
}
