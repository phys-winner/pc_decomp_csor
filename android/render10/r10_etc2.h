#ifndef R10_ETC2_H
#define R10_ETC2_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { R10_ETC2_RGB8 = 0, R10_ETC2_RGB8A1 = 1, R10_ETC2_RGBA8_EAC = 2 };
/* No allocation, globals, alignment requirements or colour-space conversion.
 * Output must hold r10_etc2_size bytes and must not overlap input. Positive
 * dimensions, stride >= w*4; invalid arguments cause size=0 / encode=no-op.
 * RGB8 ignores alpha. RGB8A1 thresholds alpha at 128; BC1 alpha is exact.
 * All edge texels are replicated. Formats correspond to GL 0x9274/76/78;
 * the matching sRGB enums consume exactly the same bytes. Thread-safe. */
size_t r10_etc2_size(int w, int h, int fmt);
void r10_etc2_encode(const uint8_t *rgba, int w, int h, int stride, int fmt, uint8_t *out);
/* Returns 0 for invalid arguments. Includes intermediate alpha (1..254). */
int r10_etc2_level_has_alpha(const uint8_t *rgba, int w, int h, int stride);
#ifdef __cplusplus
}
#endif
#endif
