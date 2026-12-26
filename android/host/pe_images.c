/* Pre-based PE images staged next to the process (generated/input at build time).
 * PhysXCore.dll comes from the APK; GameActivity writes the others there from the
 * player's files (cryo_image.c). Every image is already rebased to its guest address. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void void_log(const char *fmt, ...);

static char image_directory[1024];

void void_pe_image_directory(const char *dir)
{
    if (!dir) dir = "";
    snprintf(image_directory, sizeof image_directory, "%s", dir);
}

uint8_t *void_pe_image(const char *file, uint32_t base, size_t *size)
{
    (void)base;
    if (!file || !*file || strchr(file, '/') || strchr(file, '\\') || !image_directory[0]) {
        void_log("[void] no image directory for %s", file ? file : "(null)");
        errno = EINVAL;
        return NULL;
    }
    char path[1280];
    int n = snprintf(path, sizeof path, "%s/%s", image_directory, file);
    if (n < 0 || n >= (int)sizeof path) { errno = ENAMETOOLONG; return NULL; }
    FILE *stream = fopen(path, "rb");
    if (!stream) {
        int error = errno;
        void_log("[void] cannot read image %s: %s", path, strerror(error));
        errno = error;
        return NULL;
    }
    if (fseek(stream, 0, SEEK_END)) { fclose(stream); return NULL; }
    long length = ftell(stream);
    if (length <= 0 || length > 64 * 1024 * 1024 || fseek(stream, 0, SEEK_SET)) {
        fclose(stream);
        errno = EFBIG;
        return NULL;
    }
    uint8_t *data = (uint8_t *)malloc((size_t)length);
    if (!data) { fclose(stream); errno = ENOMEM; return NULL; }
    size_t got = fread(data, 1, (size_t)length, stream);
    fclose(stream);
    if (got != (size_t)length) { free(data); errno = EIO; return NULL; }
    *size = got;
    return data;
}
