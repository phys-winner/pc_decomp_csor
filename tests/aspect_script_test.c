/* PC harness for the production anonymous script-view edits. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#define VOID_HOST_H
void void_log(const char *format, ...) __attribute__((format(printf, 1, 2)));
const char *void_data_dir(void);
#include "../android/host/cryo_config.c"

static int test_width, test_height;

int void_cryo_aspect_fix_enabled(void) { return 1; }
void void_cryo_canvas_dimensions(int *width, int *height)
{
    *width = test_width;
    *height = test_height;
}
void void_log(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vfprintf(stderr, format, args);
    fputc('\n', stderr);
    va_end(args);
}

int main(int argc, char **argv)
{
    FILE *input, *output;
    long length;
    char *text;
    size_t size, original_size;
    int edits;
    if (argc != 7) return 2;
    test_width = atoi(argv[1]);
    test_height = atoi(argv[2]);
    input = fopen(argv[3], "rb");
    if (!input || fseek(input, 0, SEEK_END) != 0 || (length = ftell(input)) < 0 ||
        fseek(input, 0, SEEK_SET) != 0) return 3;
    text = malloc((size_t)length + 1u);
    if (!text) return 4;
    size = fread(text, 1, (size_t)length, input);
    fclose(input);
    if (size != (size_t)length) return 5;
    text[size] = 0;
    original_size = size;
    char *original = malloc(size + 1u);
    if (!original) { free(text); return 4; }
    memcpy(original, text, size + 1u);
    if (!strcmp(argv[6], "init") || !strcmp(argv[6], "gfx"))
        edits = edit_scripts(&text, &size, NULL);
    else edits = 0;
    if (edits < 0) return 6;
    /* CRYO_POTATO's same in-memory script layer runs before aspect edits. */
    potato_script(&text, &size);
    int aspect_edits = aspect_script_edit(&text, &size, argv[4]);
    if (!strcmp(argv[6], "missing")) {
        if (aspect_edits >= 0) { free(original); free(text); return 7; }
        log_gauge_anchor_miss(argv[4]);
        if (!cryo_gauge_custom_setting_disabled()) { free(original); free(text); return 7; }
        free(text);
        text = original;
        size = original_size;
        original = NULL;
    } else if (aspect_edits < 0) { free(original); free(text); return 7; }
    free(original);
    output = fopen(argv[5], "wb");
    if (!output || fwrite(text, 1, size, output) != size || fclose(output) != 0) return 8;
    printf("%d %d\n", edits, aspect_edits);
    free(text);
    return 0;
}
