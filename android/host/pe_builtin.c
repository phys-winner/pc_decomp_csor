/* Prepared VC80 CRT images linked into the AArch64 runtime; pe_images.c verifies their CRC. */
#include <stddef.h>
#include <stdint.h>

const uint8_t *void_pe_builtin(const char *file, size_t *size)
{
    (void)file;
    (void)size;
    /* Cryostasis links msvcrt through the host. There is no VC80 CRT image. */
    return NULL;
}
