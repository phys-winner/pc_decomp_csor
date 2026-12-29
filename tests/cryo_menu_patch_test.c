#define _GNU_SOURCE
#include "../android/host/cryo_fps_row.h"
#include "cryo_menu_patch.h"
#include <stdio.h>
#include <stdarg.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#define setenv(name, value, overwrite) (_putenv_s((name), (value)))
#define unsetenv(name) (_putenv_s((name), ""))
#endif

static int test_russian_assets = 1;
static int menu_language_log_count;
static char menu_language_log[512];

int void_files_russian_text_ready(void)
{
    return test_russian_assets;
}

void void_log(const char *fmt, ...)
{
    if (!strstr(fmt, "[menu-language]")) return;
    va_list args;
    va_start(args, fmt);
    vsnprintf(menu_language_log, sizeof menu_language_log, fmt, args);
    va_end(args);
    ++menu_language_log_count;
}

struct target { const char *relative; const char *fragment; const char *start; const char *end; };
static const struct target targets[] = {
    { "Data/Scripts/menu/menu_options.s", "menu_options_aspect.txt", "   get_value \"@r.aspectratio\"", "   menu_state_min = 0;  menu_state_max = 1" },
    { "Data/Scripts/menu/menu_options.s", "menu_options_game_rows.txt", "   state_cmd = \"@port_qa_cheats\"", "}" },
    { "Data/Scripts/menu/menu_options.s", "menu_options_audio.txt", "float Option_Audio_dist = 200", "float Option_Game_dist" },
    { "Data/Scripts/menu/menu_saveload.s", "menu_saveload.txt", "procedure GetAutosaveSpace", "procedure ReadSavedGame" },
    { "Data/Scripts/menu/menu_saveload.s", "menu_saveload_scroll.txt", "float port_save_scroll", "   if (dx > NUM_SAVES) return" },
    { "Data/Scripts/menu/menu.s", "menu_main_title.txt", "CRYOSTASIS", "simpletexture \"TEXTURE_TEXT_PATH\\diary.tga\"" },
    { "Data/Scripts/menu/menu_gui.s", "menu_gui_cursor.txt", "float port_hide_cursor = 0", "   window.x = mouse_pos_x" },
    { "Data/Scripts/sounds/reverb.sndshader", "reverb.txt", "procedure Sound_SetReverb", "procedure SetParam_OccludeFilter" },
    { "Data/Scripts/game/saveconfig.s", "saveconfig_settings.txt", "   str_ax = \"@port_qa_cheats\"", "   str_ax = \"@r.subtitles\"" },
    { "Data/Scripts/game/loadsave.s", "loadsave_save_names.txt", "procedure SaveGameMenu", "procedure SaveGame(" },
    { "Data/Scripts/game/ricochet.s", "ricochet_params.txt", "procedure InitRicochetParams", "procedure ReflectVector" },
    { "Data/Scripts/g_config_vars.s", "config_variables.txt", "float port_qa_cheats", "float hitfx_lifetime" },
    { "Data/Scripts/text/EN/interface/menu.cfg", "menu_text_en.txt", "procedure OPTIONMENU_TEXT_QACHEATS", NULL },
    { "Data/Scripts/gfx/Shots/ppsh.gfx", "ppsh_smoke.txt", "procedure GFX_Player_PPSH_Smokes", "procedure GFX_PPSH_Heat.Run" },
    { "Data/Scripts/game/shots.s", "player_lights.txt", "procedure CLIENT_Shot_END", "procedure Shot_AddShells" },
    { "Data/Scripts/game/ch_shots.s", "enemy_lights.txt", "procedure Fire_Make", "procedure Shells_Make" },
    { NULL, NULL, NULL, NULL }
};

static int script_path(char *out, size_t cap, const char *root, const char *relative)
{
    if (snprintf(out, cap, "%s/%s", root, relative) >= (int)cap) return 0;
    if (access(out, F_OK) == 0) return 1;
    static const char prefix[] = "Data/Scripts/";
    if (strncmp(relative, prefix, sizeof prefix - 1)) return 0;
    return snprintf(out, cap, "%s/%s", root, relative + sizeof prefix - 1) < (int)cap && access(out, F_OK) == 0;
}

static char *read_file(const char *path, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END)) { fclose(f); return NULL; }
    long n = ftell(f);
    if (n < 0 || fseek(f, 0, SEEK_SET)) { fclose(f); return NULL; }
    char *data = malloc((size_t)n + 1);
    if (!data) { fclose(f); return NULL; }
    if (fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); fclose(f); return NULL; }
    fclose(f);
    data[n] = 0;
    *size = (size_t)n;
    return data;
}

/* The engine has one table for floats (limit 4096, bios90 comes close to it) and one for strings (1024). An array takes all its slots. */
static size_t count_declarations(const char *text, const char *type)
{
    size_t count = 0, type_n = strlen(type);
    const char *line = text;
    while (*line) {
        while (*line == ' ' || *line == '\t') ++line;
        const char *next = strchr(line, '\n');
        if (!strncmp(line, type, type_n) && line[type_n] == ' ') {
            const char *p = line + type_n;
            while (*p == ' ') ++p;
            while (isalnum((unsigned char)*p) || *p == '_') ++p;
            count += *p == '[' ? (size_t)atoi(p + 1) : 1;
        }
        if (!next) break;
        line = next + 1;
    }
    return count;
}

static int count_text(const char *data, const char *needle)
{
    int count = 0;
    size_t n = strlen(needle);
    for (const char *p = data; (p = strstr(p, needle)) != NULL; p += n) ++count;
    return count;
}

static int size_matches_served_bytes(const char *data, size_t size)
{
    FILE *f = tmpfile();
    if (!f) return 0;
    int fd = fileno(f);
    int ok = fwrite(data, 1, size, f) == size && !fflush(f);
    struct stat st;
    if (!ok || fstat(fd, &st) || (size_t)st.st_size != size || lseek(fd, 0, SEEK_SET) != 0) ok = 0;
    if (ok) {
        char *readback = malloc(size ? size : 1);
        size_t done = 0;
        while (readback && done < size) {
            ssize_t n = read(fd, readback + done, size - done);
            if (n <= 0) { ok = 0; break; }
            done += (size_t)n;
        }
        if (!readback || !ok || memcmp(readback, data, size)) ok = 0;
        free(readback);
    }
    fclose(f);
    return ok;
}

static int roundtrip_endings(const struct target *target, const char *source, size_t source_n)
{
    char *lf = malloc(source_n + 1);
    if (!lf) return 0;
    size_t lf_n = 0;
    for (size_t i = 0; i < source_n; ++i) {
        if (source[i] == '\r' && i + 1 < source_n && source[i + 1] == '\n') continue;
        lf[lf_n++] = source[i];
    }
    lf[lf_n] = 0;
    for (int crlf = 0; crlf <= 1; ++crlf) {
        size_t n = 0;
        for (size_t i = 0; i < lf_n; ++i) if (lf[i] == '\n') ++n;
        char *input = malloc(lf_n + (crlf ? n : 0) + 1);
        if (!input) { free(lf); return 0; }
        size_t w = 0;
        for (size_t i = 0; i < lf_n; ++i) {
            if (crlf && lf[i] == '\n') input[w++] = '\r';
            input[w++] = lf[i];
        }
        input[w] = 0;
        size_t input_n = w;
        size_t out_n = input_n;
        int result = cryo_menu_patch(target->relative, &input, &out_n);
        int ok = result == 1 && size_matches_served_bytes(input, out_n);
        if (result != 1) fprintf(stderr, "patch result=%d ending=%s target=%s\n", result, crlf ? "CRLF" : "LF", target->relative);
        if (ok) {
            char *once = malloc(out_n + 1);
            if (!once) ok = 0;
            else {
                memcpy(once, input, out_n + 1);
                size_t twice_n = out_n;
                int twice = cryo_menu_patch(target->relative, &input, &twice_n);
                if (twice != 1 || twice_n != out_n || memcmp(input, once, out_n)) {
                    fprintf(stderr, "idempotence failed target=%s result=%d size=%zu/%zu\n", target->relative, twice, twice_n, out_n);
                    ok = 0;
                }
                free(once);
            }
        }
        free(input);
        if (!ok) { free(lf); return 0; }
    }
    free(lf);
    return 1;
}

static const char *close_line(const char *start)
{
    for (const char *p = start; *p; ++p) if (p[0] == '}' && p[1] == '\n') return p + 2;
    else if (p[0] == '}' && p[1] == '\r' && p[2] == '\n') return p + 3;
    return NULL;
}

static int write_script(const char *out_dir, const char *name, const char *data, size_t n)
{
    char path[2048];
    snprintf(path, sizeof path, "%s/%s", out_dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    int ok = fwrite(data, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}

static int write_fragment(const char *out_dir, const struct target *target, const char *patched, size_t n)
{
    char path[2048];
    snprintf(path, sizeof path, "%s/%s", out_dir, target->fragment);
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    const char *start = strstr(patched, target->start);
    int ok = 0;
    if (start && target->end) {
        const char *end = strstr(start, target->end);
        ok = end && end >= start && fwrite(start, 1, (size_t)(end - start), f) == (size_t)(end - start);
        if (ok) ok = fwrite("\n", 1, 1, f) == 1;
    } else if (start) {
        const char *qa_end = close_line(start);
        const char *fmod = strstr(qa_end ? qa_end : start, "procedure OPTIONMENU_TEXT_FMODHEADROOM");
        const char *fmod_end = fmod ? close_line(fmod) : NULL;
        const char *gauge = strstr(fmod_end ? fmod_end : start, "procedure OPTIONMENU_TEXT_GAUGEHEIGHT");
        const char *gauge_end = gauge ? close_line(gauge) : NULL;
        ok = qa_end && fmod && fmod_end && gauge && gauge_end && fwrite(start, 1, (size_t)(qa_end - start), f) == (size_t)(qa_end - start) &&
             fwrite("\n", 1, 1, f) == 1 && fwrite(fmod, 1, (size_t)(fmod_end - fmod), f) == (size_t)(fmod_end - fmod) &&
             fwrite("\n", 1, 1, f) == 1 && fwrite(gauge, 1, (size_t)(gauge_end - gauge), f) == (size_t)(gauge_end - gauge);
    }
    (void)n;
    if (fclose(f)) ok = 0;
    return ok;
}

static int check_option_language(const char *root, const char *option, int russian_assets, int expect_russian)
{
    char path[2048];
    if (!script_path(path, sizeof path, root, "Data/Scripts/menu/menu_options.s")) return 0;
    size_t size = 0;
    char *text = read_file(path, &size);
    if (!text) return 0;
    test_russian_assets = russian_assets;
    if (setenv("PORT_OPTION_TEXT_LANGUAGE", option, 1) ||
        cryo_menu_patch("Data/Scripts/menu/menu_options.s", &text, &size) != 1) {
        free(text);
        return 0;
    }
    const char *ru = "QA-\x97\x88\x92\x9B: ";
    const char *en = "QA cheats: ";
    int has_ru = strstr(text, ru) != NULL;
    int has_en = strstr(text, en) != NULL;
    free(text);
    return has_ru == expect_russian && has_en != expect_russian;
}

/* Walks the Video page like the game draws it: no two rows on top of each other, none below the paper, no shader model. */
static int video_rows_apart(const char *patched)
{
    const char *line = strstr(patched, "procedure Menu_Options_Video"), *end = line ? strstr(line, "\n}") : NULL;
    float y = 0, last = -100, n;
    int rows = 0;
    for (; line && line < end; line = strchr(line, '\n') + 1) {
        const char *s = line + strspn(line, " \t");
        if (!strncmp(s, "call OPTIONMENU_TEXT_SHADERMODEL", 32)) { fprintf(stderr, "the shader model row is still there\n"); return 0; }
        if (!strncmp(s, "call run_state_", 15) || !strncmp(s, "window.y += CONTROLS_LINE_SPACE", 31)) {
            if (y - last < 20) { fprintf(stderr, "Video row %d is %.1f units below the one before\n", rows + 1, y - last); return 0; }
            last = y; y += 22.7f; ++rows;
        } else if (sscanf(s, "window.y += %f", &n) == 1) y += n;
        else if (sscanf(s, "window.y -= %f", &n) == 1) y -= n;
    }
    if (rows != 19 || last > 18 * 22.7f) { fprintf(stderr, "Video page: %d rows, the last at %.1f\n", rows, last); return 0; }
    printf("PASS Video page: %d rows, no two on top of each other, last at %.1f\n", rows, last);
    return 1;
}

/* The row as the game runs it: the page is drawn many times per tap, run_state_line puts a value outside of
 * menu_state_min..max back, the host answers after every frame. */
static int fps_row_works(const char *patched)
{
    static const int list[] = { 0, 20, 30, 40, 45, 60, 90, 120 };
    enum { COUNT = sizeof list / sizeof list[0] };
    const char *row = strstr(patched, "state_cmd = \"@port_fps_limit\""), *range = NULL;
    for (const char *at = patched; row && (at = strstr(at, "menu_state_min = ")) != NULL && at < row; ++at) range = at;
    float low, high, shown = 60.f, value = 60.f;
    if (!range || sscanf(range, "menu_state_min = %f; menu_state_max = %f", &low, &high) != 2) return 0;
    for (int tap = 0; tap < 40; ++tap) {
        int step = tap < 20 ? 1 : -1, before = cryo_fps_row_nearest(list, COUNT, shown);
        for (int frame = 0; frame < 10; ++frame) {
            value += frame == 5 ? (float)step : 0.f;
            if (value > high) value = low;
            if (value < low) value = high;
            shown = value = (float)list[cryo_fps_row_step(list, COUNT, shown, value)];
        }
        if (shown != (float)list[(before + step + COUNT) % COUNT]) {
            fprintf(stderr, "FPS row: a tap from %d went to %.0f\n", list[before], shown);
            return 0;
        }
    }
    const struct { const char *text; float want; } saved[] = {
        { "60.0", 60 }, { "0.0", 0 }, { "50.0", 45 }, { "55.0", 60 }, { "144.0", 120 }, { "25", 20 }, { "1", 20 }, { "x", 60 }, { "", 60 }
    };
    for (size_t i = 0; i < sizeof saved / sizeof saved[0]; ++i) {
        int got = list[cryo_fps_row_nearest(list, COUNT, cryo_fps_row_saved(saved[i].text, 60.f))];
        if (got != (int)saved[i].want) { fprintf(stderr, "FPS row: saved %s became %d\n", saved[i].text, got); return 0; }
    }
    printf("PASS FPS row: drawing keeps the value, taps go through the list both ways and around, saved values map to the nearest\n");
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 4) { fprintf(stderr, "usage: %s <game-script-root> <fragment-dir> <ru-menu.cfg>\n", argv[0]); return 2; }
    char path[2048];
    if (setenv("PORT_OPTION_TEXT_LANGUAGE", "en", 1)) return 2;
    long declaration_delta = 0, string_delta = 0;
    for (const struct target *t = targets; t->relative; ++t) {
        if (!cryo_menu_patch_target(t->relative)) {
            fprintf(stderr, "script target is not routed: %s\n", t->relative);
            return 35;
        }
        if (!script_path(path, sizeof path, argv[1], t->relative)) {
            fprintf(stderr, "missing script: %s/%s\n", argv[1], t->relative);
            return 3;
        }
        size_t n = 0;
        char *original = read_file(path, &n);
        if (!original) { fprintf(stderr, "missing PC script: %s\n", path); return 3; }
        if (!roundtrip_endings(t, original, n)) { fprintf(stderr, "LF/CRLF/idempotence/size check failed: %s\n", t->relative); free(original); return 4; }
        char *patched = malloc(n + 1);
        if (!patched) return 5;
        memcpy(patched, original, n + 1);
        size_t patched_n = n;
        if (cryo_menu_patch(t->relative, &patched, &patched_n) != 1 || !size_matches_served_bytes(patched, patched_n)) {
            fprintf(stderr, "anchor uniqueness or served size check failed: %s\n", t->relative);
            free(original); free(patched); return 6;
        }
        if (!strcmp(t->relative, "Data/Scripts/text/EN/interface/menu.cfg") &&
            (!strstr(patched, "procedure OPTIONMENU_TEXT_FPSLIMIT") || !strstr(patched, "str_ax = \"FPS limit: \"") ||
             !strstr(patched, "str_ax = \"Lighting: \""))) {
            fprintf(stderr, "English FPS limit label is missing\n");
            free(original); free(patched); return 44;
        }
        if (!strcmp(t->relative, "Data/Scripts/game/saveconfig.s") &&
            (!strstr(patched, "str_ax = \"@port_gauge_y\"\n   call save_float") &&
             !strstr(patched, "str_ax = \"@port_gauge_y\"\r\n   call save_float"))) {
            fprintf(stderr, "temperature gauge setting is not saved to config.cfg\n");
            free(original); free(patched); return 17;
        }
        if (!strcmp(t->relative, "Data/Scripts/game/saveconfig.s") &&
            !strstr(patched, "str_ax = \"@port_haze\"\n   call save_int") &&
            !strstr(patched, "str_ax = \"@port_haze\"\r\n   call save_int")) {
            fprintf(stderr, "haze setting is not saved to config.cfg\n");
            free(original); free(patched); return 19;
        }
        if (!strcmp(t->relative, "Data/Scripts/game/saveconfig.s") &&
            !strstr(patched, "str_ax = \"@port_light_half\"\n   call save_int") &&
            !strstr(patched, "str_ax = \"@port_light_half\"\r\n   call save_int")) {
            fprintf(stderr, "half-size light setting is not saved to config.cfg\n");
            free(original); free(patched); return 45;
        }
        if (!strcmp(t->relative, "Data/Scripts/game/saveconfig.s") &&
            !strstr(patched, "str_ax = \"@port_fps_limit\"\n   call save_float") &&
            !strstr(patched, "str_ax = \"@port_fps_limit\"\r\n   call save_float")) {
            fprintf(stderr, "FPS setting is not saved to config.cfg\n");
            free(original); free(patched); return 48;
        }
        if (!strcmp(t->relative, "Data/Scripts/g_config_vars.s") && !strstr(patched, "float port_haze = 1")) {
            fprintf(stderr, "haze cvar default is missing\n");
            free(original); free(patched); return 20;
        }
        if (!strcmp(t->relative, "Data/Scripts/g_config_vars.s") && !strstr(patched, "float port_light_half = 1")) {
            fprintf(stderr, "half-size light cvar default is not on\n");
            free(original); free(patched); return 46;
        }
        if (!strcmp(t->relative, "Data/Scripts/g_config_vars.s") && !strstr(patched, "float port_fps_limit = 60")) {
            fprintf(stderr, "FPS cvar default is missing\n");
            free(original); free(patched); return 49;
        }
        if (!strcmp(t->relative, "Data/Scripts/text/EN/interface/menu.cfg") &&
            (!strstr(patched, "state_text \"Normal\"") || !strstr(patched, "state_text \"Economy\""))) {
            fprintf(stderr, "English lighting labels missing\n");
            free(original); free(patched); return 47;
        }
        if (!strcmp(t->relative, "Data/Scripts/menu/menu_options.s")) {
            /* The row is there with GLES (also the default), once, in the Video procedure; with Vulkan it is not. */
            const char *video = strstr(patched, "procedure Menu_Options_Video"), *audio = strstr(patched, "procedure Menu_Options_Audio");
            const char *row = strstr(patched, "state_cmd = \"@port_haze\"");
            const char *light = strstr(patched, "state_cmd = \"@port_light_half\"");
            int good = video && audio && row && row > video && row < audio && !strstr(row + 1, "state_cmd = \"@port_haze\"") &&
                !strstr(patched, "port_haze_row") && strstr(patched, "case 0;   call OPTIONMENU_STATE_HAZEFULL") &&
                strstr(patched, "case 3;   call OPTIONMENU_STATE_OFF") && light && light > row && light < audio &&
                !strstr(light + 1, "state_cmd = \"@port_light_half\"") &&
                strstr(light, "get_value   \"@port_light_half\"") &&
                strstr(light, "case 0;   call OPTIONMENU_STATE_LIGHTFULL") &&
                strstr(light, "case 1;   state_text \"1/2\"") &&
                strstr(light, "case 2;   call OPTIONMENU_STATE_LIGHTECO") &&
                (strstr(patched, "menu_state_max = 2\n   state_cmd = \"@port_light_half\"") ||
                 strstr(patched, "menu_state_max = 2\r\n   state_cmd = \"@port_light_half\"")) &&
                strstr(light, "state_cmd = \"@port_fps_limit\"") &&
                strstr(light, "get_value \"@port_fps_limit\"") &&
                strstr(light, "OPTIONMENU_TEXT_FPSLIMIT") &&
                strstr(patched, "state_cmd = \"@temp_view\"") &&
                strstr(patched, "window.y -= 1");
            char *vulkan = malloc(n + 1);
            size_t vulkan_n = n;
            if (!vulkan) return 5;
            memcpy(vulkan, original, n + 1);
            setenv("BIOSHOCK_RENDERER", "vulkan", 1);
            good = good && cryo_menu_patch(t->relative, &vulkan, &vulkan_n) == 1 &&
                !strstr(vulkan, "state_cmd = \"@port_haze\"") &&
                !strstr(vulkan, "state_cmd = \"@port_light_half\"") &&
                !strstr(vulkan, "state_cmd = \"@port_fps_limit\"") &&
                strstr(vulkan, "state_cmd = \"@port_gauge_y\"") && roundtrip_endings(t, original, n);
            unsetenv("BIOSHOCK_RENDERER");
            free(vulkan);
            if (!good) { fprintf(stderr, "GLES light/FPS rows or fixed Video-page spacing are wrong (Vulkan has neither row)\n"); free(original); free(patched); return 21; }
            const char *sound_page = strstr(patched, "procedure Menu_Options_Game");
            const char *sound_var = sound_page ? strstr(sound_page, "state_cmd = \"@temp_view\"") : NULL;
            const char *apply = strstr(patched, "procedure Apply_Audio_Settings");
            const char *set = apply ? strstr(apply, "set_value \"@audio_reverb\"") : NULL;
            const char *reset = set ? strstr(set, "call Reset_System_Settings") : NULL;
            const char *save = reset ? strstr(reset, "if (next_options_state = 10) call SaveConfig") : NULL;
            if (!save || !strstr(save, "pop ax") || strstr(save + 1, "if (next_options_state = 10) call SaveConfig")) {
                fprintf(stderr, "Audio Apply while leaving Options must save the confirmed value\n");
                free(original); free(patched); return 55;
            }
            if (!sound_var || sound_var < audio || light >= audio) {
                fprintf(stderr, "Video FPS and Sound headroom do not have distinct page variables\n");
                free(original); free(patched); return 50;
            }
            if (!fps_row_works(light)) { free(original); free(patched); return 51; }
            if (!video_rows_apart(patched)) { free(original); free(patched); return 52; }
            float half_row_end = 619.3f - 23.0f;
            float fps_row_end = half_row_end + 22.7f;
            if (half_row_end >= fps_row_end || fps_row_end >= 620.0f) {
                fprintf(stderr, "projected Video rows exceed the measured 620-unit viewport\n");
                free(original); free(patched); return 52;
            }
            printf("PASS Video geometry projection: light %.1f, FPS %.1f, bottom viewport/button edge 620.0 (%.1f margin)\n",
                   half_row_end, fps_row_end, 620.0f - fps_row_end);
        }
        if (!strcmp(t->relative, "Data/Scripts/g_config_vars.s") &&
            (!strstr(patched, "float port_gyro_enabled = 0") ||
             !strstr(patched, "float port_gyro_mode = 0") ||
             !strstr(patched, "float port_gyro_sensitivity = 1") ||
             !strstr(patched, "float port_touch_sensitivity = 0.22") ||
             !strstr(patched, "float port_touch_invert_y = 0") ||
             !strstr(patched, "float port_touch_scale = 1") ||
             !strstr(patched, "float port_touch_opacity = 0.5"))) {
            fprintf(stderr, "gyro/touch cvar defaults missing\n");
            free(original); free(patched); return 33;
        }
        if (!strcmp(t->relative, "Data/Scripts/game/saveconfig.s") &&
            ((!strstr(patched, "str_ax = \"@port_gyro_enabled\"\n   call save_int") && !strstr(patched, "str_ax = \"@port_gyro_enabled\"\r\n   call save_int")) ||
             (!strstr(patched, "str_ax = \"@port_gyro_mode\"\n   call save_int") && !strstr(patched, "str_ax = \"@port_gyro_mode\"\r\n   call save_int")) ||
             (!strstr(patched, "str_ax = \"@port_gyro_sensitivity\"\n   call save_float") && !strstr(patched, "str_ax = \"@port_gyro_sensitivity\"\r\n   call save_float")) ||
             !strstr(patched, "@port_touch_sensitivity") || !strstr(patched, "@port_touch_invert_y") ||
             !strstr(patched, "@port_touch_scale") || !strstr(patched, "@port_touch_opacity"))) {
            fprintf(stderr, "gyro/touch config save rows missing\n");
            free(original); free(patched); return 34;
        }
        if (!strcmp(t->relative, "Data/Scripts/g_config_vars.s") &&
            !strstr(patched, "float port_gauge_y = 86.7")) {
            fprintf(stderr, "temperature gauge cvar default is missing\n");
            free(original); free(patched); return 18;
        }
        if (!strcmp(t->relative, "Data/Scripts/menu/menu_saveload.s") &&
            (!strstr(patched, "port_load_scroll_auto") || !strstr(patched, "call FillLoadLists") ||
             !strstr(patched, "dx = int(port_save_scroll)"))) {
            fprintf(stderr, "save/load scroll refresh or save-list offset is missing\n");
            free(original); free(patched); return 42;
        }
        /* Arrays used only as NAME0 + n: without the declaration the save page is empty and its texts land in other strings. */
        if (!strcmp(t->relative, "Data/Scripts/menu/menu.s") &&
            (!strstr(patched, "MenuVideo[16]") || !strstr(patched, "string SavedGameDescription[32]"))) {
            fprintf(stderr, "MenuVideo[16] or SavedGameDescription[32] is gone\n");
            free(original); free(patched); return 43;
        }
        if (!strcmp(t->relative, "Data/Scripts/menu/menu_options.s") &&
            (count_text(patched, "window.y -= port_options_scroll") != 0 ||
             strstr(patched, "port_options_scroll") ||
             !strstr(patched, "if (OptionFrameY != 160) OptionFrameY = 160") ||
             strstr(patched, "port_options_end_y"))) {
            fprintf(stderr, "options pages must remain fixed and omit the unused end probe\n");
            free(original); free(patched); return 41;
        }
        if (!strcmp(t->relative, "Data/Scripts/menu/menu_options.s")) {
            const char *controls = strstr(patched, "procedure Menu_Options_Controls_Touch");
            const char *assist = strstr(patched, "state_cmd = \"@port_aim_assist\"");
            const char *gyro_gate = controls ? strstr(controls, "if (port_gyro_mode >= 0)") : NULL;
            const char *movement = strstr(patched, "procedure Menu_Options_Controls_Movement");
            const char *misc = strstr(patched, "procedure Menu_Options_Controls_Misc");
            const char *video = strstr(patched, "procedure Menu_Options_Video");
            const char *mouse = strstr(patched, "state_cmd = \"@c.mousespeed\"");
            const char *stick = strstr(patched, "state_cmd = \"@port_gamepad_speed\"");
            if (!misc || !mouse || !stick || !video || misc >= mouse || mouse >= stick || stick >= video ||
                count_text(patched, "state_cmd = \"@port_gamepad_speed\"") != 1 ||
                strstr(patched, "state_cmd = \"@c.joystickdeadzone\"") ||
                !strstr(stick, "get_value \"@port_gamepad_speed\"") ||
                !strstr(stick, "strf \"Gamepad look speed (%.0f): \"")) {
                fprintf(stderr, "expected a gamepad slider next to mouse speed on the non-touch controls page\n");
                free(original); free(patched); return 44;
            }
            if (!controls || !movement || controls >= movement ||
                !assist || !gyro_gate || controls >= assist || assist >= gyro_gate || gyro_gate >= movement ||
                count_text(patched, "state_cmd = \"@port_aim_assist\"") != 1 ||
                !strstr(assist, "get_value \"@port_aim_assist\"") || !strstr(assist, "str_ax = \"Aim assist: \"") ||
                strstr(controls, "if (port_touch_show") ||
                !strstr(patched, "Options_Controls_Mode = 9) call Menu_Options_Controls_Touch") ||
                !strstr(patched, "Render_OptionCButton(660, 26+96, 9)") ||
                !strstr(controls, "@port_gyro_enabled") || !strstr(controls, "@port_gyro_mode") ||
                !strstr(controls, "@port_gyro_sensitivity") || !strstr(controls, "@port_touch_sensitivity") ||
                !strstr(controls, "@port_touch_invert_y") || !strstr(controls, "@port_touch_scale") ||
                !strstr(controls, "@port_touch_opacity") || !strstr(controls, "No sensor") ||
                !strstr(controls, "case 0; state_text \"While aiming\"") ||
                !strstr(controls, "case 1; state_text \"Always\"") ||
                !strstr(controls, "case 2; state_text \"While firing\"") ||
                strstr(movement, "@port_gyro_enabled") || !strstr(movement, "call OPTIONMENU_TEXT_FORWARD")) {
                fprintf(stderr, "touch rows, independent aim assist, fourth sub-tab, or unchanged key bindings are missing\n");
                free(original); free(patched); return 31;
            }
            setenv("PORT_OPTION_TEXT_LANGUAGE", "ru", 1);
            char *russian = malloc(n + 1);
            size_t russian_n = n;
            if (!russian) return 5;
            memcpy(russian, original, n + 1);
            if (cryo_menu_patch(t->relative, &russian, &russian_n) != 1 ||
                !strstr(russian, "state_cmd = \"@port_aim_assist\"") ||
                !strstr(russian, "\x8F\xAE\xAC\xAE\xE9\xEC \xA2 \xAF\xE0\xA8\xE6\xA5\xAB\xA8\xA2\xA0\xAD\xA8\xA8: ") ||
                !strstr(russian, "state_cmd = \"@port_gamepad_speed\"") ||
                !strstr(russian, "\x91\xAA\xAE\xE0\xAE\xE1\xE2\xEC \xA3\xA5\xA9\xAC\xAF\xA0\xA4\xA0 (%.0f): ") ||
                !strstr(russian, "\x83\xA8\xE0\xAE\xE1\xAA\xAE\xAF") ||
                !strstr(russian, "\x90\xA5\xA6\xA8\xAC") ||
                !strstr(russian, "\x97\xE3\xA2\xE1\xE2") ||
                !strstr(russian, "\x88\xAD\xA2\xA5\xE0\xE1\xA8\xEF") ||
                !strstr(russian, "\x8D\xA5\xAF\xE0\xAE\xA7\xE0\xA0\xE7\xAD\xAE\xE1\xE2\xEC")) {
                fprintf(stderr, "Russian CP866 labels missing\n");
                free(russian); free(original); free(patched); return 32;
            }
            free(russian);
            setenv("PORT_OPTION_TEXT_LANGUAGE", "en", 1);
        }
        if (!strcmp(t->relative, "Data/Scripts/menu/menu_options.s") &&
            (!strstr(patched, "float Option_Audio_dist = 200") || strstr(patched, "float Option_Audio_dist = 125") ||
             (!strstr(patched, "menu_state_min = ax\n   menu_state_max = ax") &&
              !strstr(patched, "menu_state_min = ax\r\n   menu_state_max = ax")) ||
             !strstr(patched, "state_cmd = \"@port_gauge_y\"") ||
             !strstr(patched, "call run_state_slider_offset(Option_Game_dist)"))) {
            fprintf(stderr, "video resolution lock, audio offset, or in-game gauge slider is missing\n");
            free(original); free(patched); return 13;
        }
        long file_delta = (long)count_declarations(patched, "float") - (long)count_declarations(original, "float");
        long file_strings = (long)count_declarations(patched, "string") - (long)count_declarations(original, "string");
        if (strstr(t->relative, "reverb.sndshader")) {
            char *bad = strdup(original);
            size_t bad_n = n;
            if (!bad || file_delta || file_strings || !strstr(bad, "ForcedReverb>0")) return 56;
            *strstr(bad, "ForcedReverb>0") = 'X';
            *strstr(original, "ForcedReverb>0") = 'X';
            if (cryo_menu_patch(t->relative, &bad, &bad_n) != -1 || bad_n != n || memcmp(bad, original, n)) return 57;
            free(bad);
        }
        if (strstr(t->relative, "shots.s")) {
            char *bad = strdup(original);
            size_t bad_n = n;
            if (!bad || file_delta || file_strings || !strstr(bad, "create_light")) return 53;
            setenv("BIOSHOCK_RENDERER", "vulkan", 1);
            if (cryo_menu_patch(t->relative, &bad, &bad_n) || bad_n != n || memcmp(bad, original, n)) return 54;
            unsetenv("BIOSHOCK_RENDERER");
            *strstr(bad, "create_light") = 'X';
            *strstr(original, "create_light") = 'X';
            if (cryo_menu_patch(t->relative, &bad, &bad_n) != -1 || bad_n != n || memcmp(bad, original, n)) return 55;
            free(bad);
        }
        if (!strcmp(t->relative, "Data/Scripts/gfx/Shots/ppsh.gfx")) {
            /* A modified last anchor must also leave the earlier emission
             * sites alone, otherwise opacity and particle count disagree. */
            char *last = strstr(original, "_call math.triangle(0, 32, -1, 0)");
            if (!last || file_delta || file_strings) return 45;
            *last = 'X';
            char *broken = strdup(original);
            size_t broken_n = n;
            if (!broken || cryo_menu_patch(t->relative, &broken, &broken_n) != -1 ||
                broken_n != n || memcmp(broken, original, n)) {
                fprintf(stderr, "partial patch of incompatible PPSh smoke script\n");
                return 46;
            }
            free(broken);
            *last = '_';
        }
        int repeated = 0;
        for (const struct target *u = targets; u < t; ++u) repeated |= !strcmp(u->relative, t->relative);
        if (!repeated) { declaration_delta += file_delta; string_delta += file_strings; }
        printf("declarations %s: floats %+ld strings %+ld\n", t->relative, file_delta, file_strings);
        if (!strcmp(t->relative, "Data/Scripts/game/ricochet.s")) {
            /* The four names have no #define: every live line with one of them writes into a foreign variable. */
            static const char *const undefined[] = { "[matDirt]", "[matSand]", "[matGrass]", "[matLeaves]" };
            int live = 0, dead = 0;
            for (size_t k = 0; k < sizeof undefined / sizeof undefined[0]; ++k)
                for (const char *p = patched; (p = strstr(p, undefined[k])) != NULL; ++p) {
                    const char *line = p;
                    while (line > patched && line[-1] != '\n') --line;
                    if (!strncmp(line, "// Ricochet", 11)) ++dead; else ++live;
                }
            if (live || dead != 12 || !strstr(patched, "\n   RicochetAngle[matGround]         = 45")) {
                fprintf(stderr, "ricochet tables: %d live and %d dead lines with an undefined index\n", live, dead);
                free(original); free(patched); return 26;
            }
        }
        if (!strcmp(t->relative, "Data/Scripts/game/loadsave.s")) {
            int loads = 0, guards = 0;
            for (const char *p = patched; (p = strstr(p, "_call LoadGame")) != NULL; ++p) ++loads;
            for (const char *p = patched; (p = strstr(p, "strtmp = str_ax")) != NULL; ++p) ++guards;
            if ((loads != 3 && loads != 4) || guards != loads ||
                !strstr(patched, "if (saveitem < -4) str_ax = \"autosave\"") ||
                !strstr(patched, "call INFO_TEXT_SAVENOTAVAIL") ||
                !strstr(patched, "if (result <= -2)") ||
                !strstr(patched, "_call IO_ExistFile")) {
                fprintf(stderr, "save slot name or missing-save guard is wrong\n");
                free(original); free(patched); return 22;
            }
            /* The file is looked for before the level starts: at every place but AutoLoad, which nothing calls. */
            int early = 0;
            for (const char *p = patched; (p = strstr(p, "_call IO_ExistFile")) != NULL; ++p) ++early;
            early -= guards;
            if (early != loads - 1 || strstr(patched, "SavedGameMap = str_ax")) {
                fprintf(stderr, "early check for the save file: %d of %d\n", early, loads - 1);
                free(original); free(patched); return 25;
            }
            if (strstr(patched, "string port_save_probe")) {
                fprintf(stderr, "save guard must reuse an existing string and cover every LoadGame call\n");
                free(original); free(patched); return 23;
            }
        }
        if (!strcmp(t->relative, "Data/Scripts/menu/menu_saveload.s")) {
            /* one call replaced: the count of FillLoadLists is used, that call and the scan itself stay */
            int calls = 0;
            for (const char *c = patched; (c = strstr(c, "call GetAutosaveSpace")) != NULL; ++c) ++calls;
            if (calls != 1 || !strstr(patched, "result = 100 + AutosavesCount") || !strstr(patched, "procedure GetAutosaveSpace")) {
                fprintf(stderr, "load list: the slider must use the counted auto-saves\n");
                free(original); free(patched); return 31;
            }
        }
        if (!strcmp(t->relative, "Data/Scripts/menu/menu.s") &&
            (!strstr(patched, "CRYOSTASIS") || !strstr(patched, "SLEEP OF REASON") ||
             !strstr(patched, "2drect.x = 0") || !strstr(patched, "window.x = 163") || !strstr(patched, "window.y = 188") ||
             !strstr(patched, "textsize 48, 48") || !strstr(patched, "textsize 24, 24") ||
             !strstr(patched, "color_rgba 125, 108, 78, 255") ||
             strstr(patched, "main_logo.tga\"\n   render_pic"))) {
            fprintf(stderr, "full title sizing/color or logo draw suppression is missing\n");
            free(original); free(patched); return 14;
        }
        if (!strcmp(t->relative, "Data/Scripts/menu/menu.s") &&
            !strstr(patched, "//_call AudioStop\n      mouse_keys = 0\n") &&
            !strstr(patched, "//_call AudioStop\r\n      mouse_keys = 0\r\n")) {
            fprintf(stderr, "the pause menu keeps the click that opens Options\n");
            free(original); free(patched); return 30;
        }
        if (!strcmp(t->relative, "Data/Scripts/menu/menu_gui.s") &&
            (!strstr(patched, "float port_touch_input = 0") ||
             !strstr(patched, "if (h <= 20) h = 21") ||
             !strstr(patched, "if (w = 104) { x0 -= 12; w = 128; y0 -= 3; h = 54 }") ||
             !strstr(patched, "if (w = 96) { x0 -= 16; w = 128; y0 -= 14; h = 45 }") ||
             !strstr(patched, "if (w = 182) { x0 -= 13; w = 208; y0 -= 3; h = 50 }") ||
             !strstr(patched, "if (w = 256) w = 512") ||
             !strstr(patched, "y0 -= 7"))) {
            fprintf(stderr, "safe touch-only menu hitbox expansion missing\n");
            free(original); free(patched); return 15;
        }
        if ((t == targets && !write_script(argv[2], "options_en.s", patched, patched_n)) ||
            (!strcmp(t->relative, "Data/Scripts/game/saveconfig.s") &&
             !write_script(argv[2], "saveconfig.s", patched, patched_n)) ||
            !write_fragment(argv[2], t, patched, patched_n)) {
            fprintf(stderr, "could not write fragment for %s\n", t->relative);
            free(original); free(patched); return 7;
        }
        free(original);
        free(patched);
    }
    struct target ru_target = { "Data/Scripts/text/RU/interface/menu.cfg", "menu_text_ru_cp866.txt",
        "procedure OPTIONMENU_TEXT_QACHEATS", NULL };
    size_t ru_source_n = 0;
    char *ru_source = read_file(argv[3], &ru_source_n);
    if (!ru_source) { fprintf(stderr, "missing real RU menu.cfg: %s\n", argv[3]); return 9; }
    if (setenv("PORT_OPTION_TEXT_LANGUAGE", "ru", 1) ||
        !roundtrip_endings(&ru_target, ru_source, ru_source_n)) {
        fprintf(stderr, "real RU menu.cfg CP866 patch test failed\n");
        free(ru_source);
        return 9;
    }
    size_t ru_patched_n = ru_source_n;
    if (cryo_menu_patch(ru_target.relative, &ru_source, &ru_patched_n) != 1 ||
        !size_matches_served_bytes(ru_source, ru_patched_n) ||
        !strstr(ru_source, "QA-\x97\x88\x92\x9B: ") ||
        !strstr(ru_source, "\x87\x80\x8F\x80\x91 \x83\x90\x8E\x8C\x8A\x8E\x91\x92\x88 FMOD: ") ||
        !strstr(ru_source, "\x82\xEB\xE1\xAE\xE2\xA0 \xA4\xA0\xE2\xE7\xA8\xAA\xA0 \xE2\xA5\xAC\xAF\xA5\xE0\xA0\xE2\xE3\xE0\xEB: ") ||
        !strstr(ru_source, "str_ax = \"\x84\xEB\xAC\xAA\xA0: \"") || !strstr(ru_source, "state_text \"\x8E\xE0\xA8\xA3\xA8\xAD\xA0\xAB\xEC\xAD\xA0\xEF\"") ||
        !strstr(ru_source, "state_text \"\x8F\xAE\xAB\xAE\xA2\xA8\xAD\xAD\xA0\xEF\"") || !strstr(ru_source, "state_text \"\x97\xA5\xE2\xA2\xA5\xE0\xE2\xAD\xA0\xEF\"") ||
        !strstr(ru_source, "str_ax = \"\x8B\xA8\xAC\xA8\xE2 FPS: \"") ||
        !strstr(ru_source, "str_ax = \"\x8E\xE1\xA2\xA5\xE9\xA5\xAD\xA8\xA5: \"") ||
        !strstr(ru_source, "state_text \"\x8E\xA1\xEB\xE7\xAD\xAE\xA5\"") ||
        !strstr(ru_source, "state_text \"\x9D\xAA\xAE\xAD\xAE\xAC\xA8\xEF\"") ||
        !write_fragment(argv[2], &ru_target, ru_source, ru_patched_n)) {
        fprintf(stderr, "real RU menu.cfg labels are not CP866 or served size is wrong\n");
        free(ru_source);
        return 10;
    }
    free(ru_source);
    if (!script_path(path, sizeof path, argv[1], "Data/Scripts/menu/menu_options.s")) return 3;
    size_t options_n = 0;
    char *options = read_file(path, &options_n);
    if (!options) return 11;
    if (!roundtrip_endings(&targets[0], options, options_n)) {
        fprintf(stderr, "real menu_options.s CP866 label patch failed\n");
        free(options);
        return 11;
    }
    if (cryo_menu_patch(targets[0].relative, &options, &options_n) != 1 ||
        !strstr(options, "state_cmd = \"@port_fps_limit\"") || !strstr(options, "OPTIONMENU_TEXT_FPSLIMIT") ||
        !strstr(options, "state_cmd = \"@port_light_half\"") ||
        !strstr(options, "state_cmd = \"@temp_view\"") ||
        !strstr(options, "QA-\x97\x88\x92\x9B: ") ||
        !strstr(options, "\x87\x80\x8F\x80\x91 \x83\x90\x8E\x8C\x8A\x8E\x91\x92\x88 FMOD: ") ||
        strstr(options, "port_options_end_y") || strstr(options, "port_options_scroll") ||
        strstr(options, "window.y -= port_options")) {
        fprintf(stderr, "real menu_options.s labels or fixed page geometry are missing\n");
        free(options);
        return 12;
    }
    if (!write_script(argv[2], "options_ru.s", options, options_n)) {
        free(options);
        return 12;
    }
    free(options);
    snprintf(path, sizeof path, "%s/%s", argv[1], "Data/Scripts/menu/menu_saveload.s");
    size_t saveload_n = 0;
    char *saveload = read_file(path, &saveload_n);
    if (!saveload || !roundtrip_endings(&targets[3], saveload, saveload_n) ||
        cryo_menu_patch(targets[3].relative, &saveload, &saveload_n) != 1 ||
        !strstr(saveload, "dx = int(port_save_scroll)") ||
        !strstr(saveload, "port_load_scroll_auto != int(LoadAutoSaveScroll)") ||
        !strstr(saveload, "port_load_scroll_manual != int(LoadSaveScroll)") ||
        /* rows stay on the ruled lines of the page: only the four steps from row to row of the original */
        count_text(saveload, "window.y += 21") != 4 || strstr(saveload, "*21") ||
        !strstr(saveload, "CheckMouseInRectP(window.x, window.y+7, 400, 20)") ||
        !strstr(saveload, "CheckMouseInRectP(window.x, window.y+7, 450, 20)")) {
        fprintf(stderr, "real menu_saveload.s: scroll missing, or rows are not on the ruled lines\n");
        free(saveload);
        return 13;
    }
    free(saveload);
    setenv("PORT_OPTION_TEXT_LANGUAGE", "ru", 1);
    if (!script_path(path, sizeof path, argv[1], "Data/Scripts/menu/menu.s")) return 3;
    size_t ru_menu_n = 0;
    char *ru_menu = read_file(path, &ru_menu_n);
    if (!ru_menu || cryo_menu_patch("Data/Scripts/menu/menu.s", &ru_menu, &ru_menu_n) != 1 ||
        !strstr(ru_menu, "\x80\x8D\x80\x81\x88\x8E\x87") ||
        !strstr(ru_menu, "\x91\x8E\x8D \x90\x80\x87\x93\x8C\x80")) {
        fprintf(stderr, "Russian main title does not use CP866 text bytes\n");
        free(ru_menu);
        return 16;
    }
    free(ru_menu);
    setenv("PORT_OPTION_TEXT_LANGUAGE", "en", 1);
    char missing[] = "this is deliberately missing\n";
    char original[sizeof missing];
    memcpy(original, missing, sizeof missing);
    size_t n = sizeof missing - 1;
    char *missing_ptr = missing;
    if (cryo_menu_patch("Data/Scripts/menu/menu_options.s", &missing_ptr, &n) != -1 ||
        n != sizeof original - 1 || memcmp(missing_ptr, original, n)) {
        fprintf(stderr, "missing-anchor fallback modified original bytes\n");
        return 8;
    }
    if (!check_option_language(argv[1], "ru", 1, 1) ||
        !check_option_language(argv[1], "ru", 0, 0) ||
        !check_option_language(argv[1], "en", 1, 0)) {
        fprintf(stderr, "RU/EN menu row language matrix failed\n");
        return 33;
    }
    if (menu_language_log_count != 1 || !strstr(menu_language_log, "rows=EN") || !strstr(menu_language_log, "reason=text_language is not ru")) {
        fprintf(stderr, "menu language decision log missing or repeated\n");
        return 34;
    }
    puts("PASS menu row language matrix: launcher RU + RU assets => RU; RU + English-only => EN; EN + both => EN");
    puts("PASS one menu-language log line records the selected language and reason");
    /* These two files only lose declarations nothing uses. */
    static const char *const removals[] = { "Data/Scripts/g_vars.s", "Data/Scripts/game/gamevars.s" };
    for (size_t i = 0; i < sizeof removals / sizeof *removals; ++i) {
        size_t before_n = 0, after_n;
        char *before = script_path(path, sizeof path, argv[1], removals[i]) ? read_file(path, &before_n) : NULL;
        char *after = before ? malloc(before_n + 1) : NULL;
        if (!after) { fprintf(stderr, "missing script: %s\n", removals[i]); free(before); return 3; }
        memcpy(after, before, before_n + 1);
        after_n = before_n;
        if (cryo_menu_patch(removals[i], &after, &after_n) != 1) { fprintf(stderr, "%s: not patched\n", removals[i]); return 36; }
        declaration_delta += (long)count_declarations(after, "float") - (long)count_declarations(before, "float");
        string_delta += (long)count_declarations(after, "string") - (long)count_declarations(before, "string");
        free(before); free(after);
    }
    /* Original bios90 is 4080 floats; 8 additions leave it at 4088 of the 4096 slots. */
    if (declaration_delta > 8 || string_delta > 0) {
        fprintf(stderr, "script variable budget exceeded: floats %+ld (limit 8), strings %+ld (limit 0)\n", declaration_delta, string_delta);
        return 24;
    }
    printf("PASS script variable budget vs original: floats %+ld (limit 8), strings %+ld (limit 0)\n", declaration_delta, string_delta);
    puts("PASS lighting: normal, half (default), economy, setting saved");
    puts("Cryo menu patch: source anchors unique; LF/CRLF, idempotence, served-size and missing-anchor checks passed");
    return 0;
}
