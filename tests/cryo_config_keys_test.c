/* config.cfg without our settings (a fresh install, an old player's file): all of them are added, nothing else changes.
 * zig cc -target x86_64-windows-gnu -std=gnu11 -O1 -Wall -Wextra -Werror -o t.exe tests/cryo_config_keys_test.c && t.exe <config.cfg>... */
#include "../android/host/cryo_config_keys.h"

static const char *const list[][2] = {
    { "port_qa_cheats", "0" }, { "port_fmod_headroom", "0.50" }, { "port_gauge_y", "86.700" }, { "port_haze", "1" },
    { "port_light_half", "1" }, { "port_fps_limit", "60" }, { "port_gyro_enabled", "0" }, { "port_gyro_mode", "0" },
    { "port_gyro_sensitivity", "1" }, { "port_touch_sensitivity", "0.22" }, { "port_touch_invert_y", "0" },
    { "port_touch_scale", "1" }, { "port_touch_opacity", "0.5" }, { "audio_reverb", "1" }
};
enum { COUNT = sizeof list / sizeof list[0] };

static int check(const char *name, const char *original, size_t size)
{
    size_t n = size;
    char *text = malloc(size + 1);
    memcpy(text, original, size);
    const char *nl = config_line_end(text, size);
    for (int round = 0; round < 2; ++round) {
        for (int i = 0; i < COUNT; ++i) if (!append_config_assignment(&text, &n, list[i][0], list[i][1], nl)) return 0;
        if (n < size || memcmp(text, original, size)) { printf("FAIL %s: the player's part changed\n", name); return 0; }
        for (int i = 0; i < COUNT; ++i) {
            char line[80]; int length = sprintf(line, "@%s = %s%s", list[i][0], list[i][1], nl), found = 0;
            for (size_t at = 0; at + (size_t)length <= n; ++at) found += !memcmp(text + at, line, (size_t)length) && (!at || text[at - 1] == '\n');
            int had = config_has_key(original, size, list[i][0]);
            if (had ? !config_has_key(text, n, list[i][0]) : found != 1) { printf("FAIL %s: %s is there %d times\n", name, list[i][0], found); return 0; }
        }
    }
    printf("PASS %s: %zu -> %zu bytes (+%zu)\n", name, size, n, n - size);
    free(text);
    return 1;
}

int main(int argc, char **argv)
{
    static const char stored[] = "@audio_reverb = 0\n@r.view = 40\n@port_fps_limit = 30\n@port_light_half = 0\n";
    int ok = check("empty", "", 0) & check("no line end at the end", "@r.view = 40", 12) &
             check("CRLF", "@r.view = 40\r\n@r.sky = 1\r\n", 26) & check("stored values stay", stored, sizeof stored - 1);
    for (int i = 1; i < argc; ++i) {
        static char text[1 << 20];
        FILE *file = fopen(argv[i], "rb");
        if (!file) { printf("FAIL cannot read %s\n", argv[i]); return 1; }
        size_t size = fread(text, 1, sizeof text, file);
        fclose(file);
        ok &= check(argv[i], text, size);
    }
    return !ok;
}
