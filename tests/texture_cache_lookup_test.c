#include "../android/texconv/ut3tx.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int void_texture_cache_family(void);
const utx_entry *void_texture_cache_find(uint32_t, uint32_t, uint32_t, uint32_t, const uint8_t *, uint32_t);
const uint8_t *void_texture_cache_raw(const utx_entry *);
const uint8_t *void_texture_cache_data(const utx_entry *);
const char *void_root_dir(void) { return getenv("PORT_TEXTURE_CACHE_ROOT"); }

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
int main(int argc, char **argv)
{
    if (argc != 2 || !getenv("PORT_TEXTURE_CACHE_ROOT")) return 64;
    FILE *f = fopen(argv[1], "rb"); if (!f) return 1;
    if (fseek(f, 0, SEEK_END)) return 2; long n = ftell(f); rewind(f);
    if (n < 128) return 3;
    uint8_t *dds = (uint8_t *)malloc((size_t)n); if (!dds || fread(dds, 1, (size_t)n, f) != (size_t)n) return 4; fclose(f);
    tvtx_dds d;
    if (!tvtx_dds_bytes(dds, (uint64_t)n, &d)) return 5;
    if (!void_texture_cache_family()) return 6;
    uint64_t at = 128; uint32_t hits = 0, levels = 0;
    for (uint32_t face = 0; face < d.faces; ++face) for (uint32_t mip = 0; mip < d.mips; ++mip) {
        uint32_t w = d.width >> mip, h = d.height >> mip; if (!w) w = 1; if (!h) h = 1;
        uint32_t rows = (h + 3) / 4, row = ((w + 3) / 4) * d.block;
        uint32_t bytes = rows * row;
        const utx_entry *entry = void_texture_cache_find(d.fourcc, w, h, 1, dds + at, row);
        if (!entry || entry->dxt != (uint16_t)(d.fourcc >> 24) || entry->raw_bytes != bytes ||
            memcmp(void_texture_cache_raw(entry), dds + at, bytes) || !void_texture_cache_data(entry)) {
            fprintf(stderr, "lookup miss: face %u mip %u %ux%u\n", face, mip, w, h); return 7;
        }
        uint64_t blocks = (uint64_t)((w + 3) / 4) * ((h + 3) / 4);
        uint64_t expected = blocks * (entry->gl_format == TVTX_GL_ETC2_RGB8 ? 8u : 16u);
        if (entry->data_bytes != expected) return 8;
        at += bytes; ++hits; ++levels;
    }
    printf("renderer-key lookup PASS: family=%d levels=%u hits=%u\n", void_texture_cache_family(), levels, hits);
    free(dds); return 0;
}
