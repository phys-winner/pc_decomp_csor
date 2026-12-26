#ifndef CRYO_TEXCONV_H
#define CRYO_TEXCONV_H
#include <stdint.h>
enum { TEXCONV_IDLE = 0, TEXCONV_SCANNING, TEXCONV_CONVERTING, TEXCONV_FINISHING,
       TEXCONV_DONE, TEXCONV_FAILED, TEXCONV_CANCELLED };
#ifdef __cplusplus
extern "C" {
#endif
int cryo_tex_scan(const char *game, const char *cache, int64_t out[5]);
int cryo_tex_convert(const char *game, const char *cache, int family);
int cryo_tex_undo(const char *game, const char *cache);
void cryo_tex_cancel(void);
void cryo_tex_progress(int64_t out[4]);
int cryo_tex_state(void);
const char *cryo_tex_message(void);
int texconv_convert_dds(const uint8_t *dds, uint64_t size, int family, uint8_t **out, uint64_t *out_size,
                        uint32_t *gl_format, uint32_t *flags);
void texconv_free(void *pointer);
int texconv_decode_dxt(const uint8_t *dds, uint64_t size, uint32_t face, uint32_t level, uint8_t *rgba);
int texconv_decode_converted(uint32_t gl_format, const uint8_t *blocks, uint32_t width, uint32_t height, uint8_t *rgba);
uint64_t texconv_key(const uint8_t *data, uint64_t size);
#ifdef __cplusplus
}
#endif
#endif
