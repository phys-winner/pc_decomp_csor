#ifndef CRYO_IMAGE_H
#define CRYO_IMAGE_H
#include <stddef.h>
#include <stdint.h>
/* A game executable or library as the player has it -> the PE32 file pe.c maps at `base`: unpacked if UPX packed it, then
 * relocated. The input is untrusted and is not changed. NULL and *why on a file that cannot be used; free() the result. */
uint8_t *cryo_image_prepare(const uint8_t *file, size_t size, uint32_t base, size_t *out_size, const char **why);
#endif
