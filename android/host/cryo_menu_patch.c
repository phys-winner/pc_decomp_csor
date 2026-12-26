#include "cryo_menu_patch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

extern void void_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
extern int void_files_russian_text_ready(void);

static int menu_text_russian(void)
{
    static int logged;
    const char *option = getenv("PORT_OPTION_TEXT_LANGUAGE");
    int requested = option && !strcmp(option, "ru");
    int ready = requested && void_files_russian_text_ready();
    if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED)) {
        const char *reason = !requested ? "text_language is not ru" :
            ready ? "RU menu script and Cyrillic NewFont are available" :
            "RU text/font missing; game text falls back to EN";
        void_log("[menu-language] option=%s rows=%s reason=%s", option ? option : "(unset)",
            ready ? "RU" : "EN", reason);
    }
    return ready;
}

static int replace_unique(char **text, size_t *size, const char *old, const char *replacement)
{
    if (strstr(*text, replacement)) return 0;
    size_t old_n = strlen(old), new_n = strlen(replacement), count = 0;
    char *at = *text, *found = NULL;
    while ((at = strstr(at, old)) != NULL) { ++count; found = at; at += old_n; }
    if (!count) return -1;
    if (count != 1) return -1;
    size_t offset = (size_t)(found - *text), next_n = *size - old_n + new_n;
    char *next = (char *)malloc(next_n + 1);
    if (!next) return -1;
    memcpy(next, *text, offset);
    memcpy(next + offset, replacement, new_n);
    memcpy(next + offset + new_n, *text + offset + old_n, *size - offset - old_n);
    next[next_n] = 0;
    free(*text);
    *text = next;
    *size = next_n;
    return 0;
}

static char *to_lf(const char *text, size_t size, size_t *out_size, int *was_crlf)
{
    char *out = (char *)malloc(size + 1);
    if (!out) return NULL;
    size_t r = 0, w = 0;
    *was_crlf = 0;
    while (r < size) {
        if (text[r] == '\r' && r + 1 < size && text[r + 1] == '\n') {
            *was_crlf = 1;
            ++r;
        }
        out[w++] = text[r++];
    }
    out[w] = 0;
    *out_size = w;
    return out;
}

static int restore_lines(char **text, size_t *size, int crlf)
{
    if (!crlf) return 0;
    size_t n = 0;
    for (size_t i = 0; i < *size; ++i) if ((*text)[i] == '\n') ++n;
    if (!n) return 0;
    char *out = (char *)malloc(*size + n + 1);
    if (!out) return -1;
    size_t w = 0;
    for (size_t i = 0; i < *size; ++i) {
        if ((*text)[i] == '\n') out[w++] = '\r';
        out[w++] = (*text)[i];
    }
    out[w] = 0;
    free(*text);
    *text = out;
    *size = w;
    return 0;
}

static int is_path(const char *path, const char *suffix)
{
    size_t n = strlen(path), s = strlen(suffix);
    return n >= s && !strcasecmp(path + n - s, suffix);
}

static int contains_case(const char *text, const char *needle)
{
    size_t n = strlen(needle);
    for (; *text; ++text) if (!strncasecmp(text, needle, n)) return 1;
    return 0;
}

/* These original declarations have no references in the game's Scripts, cfg, maps, or EXE. */
static int remove_unused_declarations(char **text, size_t *size, const char *const *names, size_t count)
{
    for (size_t n = 0; n < count; ++n) {
        size_t name_n = strlen(names[n]), matches = 0;
        char *line = *text;
        while (*line) {
            char *end = strchr(line, '\n');
            if (!end) end = line + strlen(line);
            char *p = line;
            while (p < end && (*p == ' ' || *p == '\t')) ++p;
            char *type = NULL;
            if ((size_t)(end - p) > 5 && !memcmp(p, "float", 5) && (p[5] == ' ' || p[5] == '\t')) type = p + 5;
            if ((size_t)(end - p) > 6 && !memcmp(p, "string", 6) && (p[6] == ' ' || p[6] == '\t')) type = p + 6;
            while (type && type < end && (*type == ' ' || *type == '\t')) ++type;
            if (type && (size_t)(end - type) >= name_n && !memcmp(type, names[n], name_n) &&
                (type[name_n] == ' ' || type[name_n] == '[' || type[name_n] == '=' || type[name_n] == '\r' || type[name_n] == '\n' || type[name_n] == '\0')) {
                ++matches;
                if (matches > 1) return -1;
                size_t remove_n = (size_t)(end - line) + (end < *text + *size ? 1 : 0);
                memmove(line, line + remove_n, *size - (size_t)(line - *text) - remove_n + 1);
                *size -= remove_n;
            } else {
                line = end < *text + *size ? end + 1 : end;
            }
        }
        if (matches > 1) return -1;
    }
    return 0;
}

static int patch_controls_touch(char **text, size_t *size)
{
    static const char controls_old[] =
        "   if (Options_Controls_Mode = 6) call Menu_Options_Controls_Movement\n"
        "   if (Options_Controls_Mode = 7) call Menu_Options_Controls_Weapon\n"
        "   if (Options_Controls_Mode = 8) call Menu_Options_Controls_Misc\n";
    static const char controls_new[] =
        "   if (Options_Controls_Mode = 6) call Menu_Options_Controls_Movement\n"
        "   if (Options_Controls_Mode = 7) call Menu_Options_Controls_Weapon\n"
        "   if (Options_Controls_Mode = 8) call Menu_Options_Controls_Misc\n"
        "   if (Options_Controls_Mode = 9) call Menu_Options_Controls_Touch\n";
    static const char tabs_old[] =
        "   simpletexture \"TEXTURE_TEXT_PATH\\game2.tga\"\n"
        "   call Render_OptionCButton(480, 26+96, 8)\n";
    static const char tabs_en[] =
        "   simpletexture \"TEXTURE_TEXT_PATH\\game2.tga\"\n"
        "   call Render_OptionCButton(480, 26+96, 8)\n"
        "   simpletexture \"TEXTURE_TEXT_PATH\\game2.tga\"\n"
        "   call Render_OptionCButton(660, 26+96, 9)\n"
        "   window.x = 690; window.y = 26+103\n"
        "   textsize 15, 15; text_align 0; color_rgba _def_menu_text\n"
        "   simpletexture \"TEXTURE_TEXT_PATH\\NewFont.tga\"\n"
        "   str_ax = \"Touch\"\n   printtext 0.56\n";
    static const char tabs_ru[] =
        "   simpletexture \"TEXTURE_TEXT_PATH\\game2.tga\"\n"
        "   call Render_OptionCButton(480, 26+96, 8)\n"
        "   simpletexture \"TEXTURE_TEXT_PATH\\game2.tga\"\n"
        "   call Render_OptionCButton(660, 26+96, 9)\n"
        "   window.x = 690; window.y = 26+103\n"
        "   textsize 15, 15; text_align 0; color_rgba _def_menu_text\n"
        "   simpletexture \"TEXTURE_TEXT_PATH\\NewFont.tga\"\n"
        "   str_ax = \"\x91\xA5\xAD\xE1\xAE\xE0\"\n   printtext 0.56\n";
    static const char bg_old[] =
        "      if (Options_Controls_Mode = 8) current_shader \"Background_Action\"\n";
    static const char bg_new[] =
        "      if (Options_Controls_Mode = 8) current_shader \"Background_Action\"\n"
        "      if (Options_Controls_Mode = 9) current_shader \"Background_Controls\"\n";
    static const char proc_old[] = "procedure Menu_Options_Controls_Movement\n";
    static const char proc_en[] =
        "procedure Menu_Options_Controls_Touch\n{\n   push ax\n"
        "   if (port_gyro_mode >= 0)\n   {\n"
        "      menu_state_min = 0; menu_state_max = 1\n      state_cmd = \"@port_gyro_enabled\"\n"
        "      get_value \"@port_gyro_enabled\"\n      call OPTIONMENU_STATE_OFF\n      if (ax) call OPTIONMENU_STATE_ON\n"
        "      str_ax = \"Gyroscope: \"\n      call run_state_line(Option_Controls_dist)\n"
        "      menu_state_min = 0; menu_state_max = 2\n      state_cmd = \"@port_gyro_mode\"\n"
        "      get_value \"@port_gyro_mode\"\n"
        "      case 0; state_text \"While aiming\"\n      case 1; state_text \"Always\"\n      case 2; state_text \"While firing\"\n"
        "      str_ax = \"Gyro mode: \"\n      call run_state_line(Option_Controls_dist)\n"
        "      menu_state_min = 0.1; menu_state_max = 5\n      state_cmd = \"@port_gyro_sensitivity\"\n"
        "      str_ax = \"Gyro sensitivity: \"\n      call run_state_slider_offset(Option_Controls_dist)\n   }\n"
        "   if (port_gyro_mode < 0)\n   {\n      state_cmd = \"\"\n      state_text \"No sensor\"\n"
        "      str_ax = \"Gyroscope: \"\n      call run_state_line(Option_Controls_dist)\n"
        "      str_ax = \"Gyro mode: \"\n      call run_state_line(Option_Controls_dist)\n"
        "      str_ax = \"Gyro sensitivity: \"\n      call run_state_line(Option_Controls_dist)\n   }\n"
        "   menu_state_min = 0.04; menu_state_max = 3\n      state_cmd = \"@port_touch_sensitivity\"\n"
        "   str_ax = \"Look sensitivity: \"\n   call run_state_slider_offset(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n      state_cmd = \"@port_touch_invert_y\"\n"
        "   get_value \"@port_touch_invert_y\"\n      call OPTIONMENU_STATE_OFF\n      if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"Invert Y: \"\n   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0.65; menu_state_max = 1.6\n      state_cmd = \"@port_touch_scale\"\n"
        "   str_ax = \"Button size: \"\n   call run_state_slider_offset(Option_Controls_dist)\n"
        "   menu_state_min = 0.2; menu_state_max = 1\n      state_cmd = \"@port_touch_opacity\"\n"
        "   str_ax = \"Button opacity: \"\n   call run_state_slider_offset(Option_Controls_dist)\n"
        "   pop ax\n}\n\nprocedure Menu_Options_Controls_Movement\n";
    static const char proc_ru[] =
        "procedure Menu_Options_Controls_Touch\n{\n   push ax\n"
        "   if (port_gyro_mode >= 0)\n   {\n      menu_state_min = 0; menu_state_max = 1\n"
        "      state_cmd = \"@port_gyro_enabled\"\n      get_value \"@port_gyro_enabled\"\n"
        "      call OPTIONMENU_STATE_OFF\n      if (ax) call OPTIONMENU_STATE_ON\n"
        "      str_ax = \"\x83\xA8\xE0\xAE\xE1\xAA\xAE\xAF: \"\n      call run_state_line(Option_Controls_dist)\n"
        "      menu_state_min = 0; menu_state_max = 2\n      state_cmd = \"@port_gyro_mode\"\n      get_value \"@port_gyro_mode\"\n"
        "      case 0; state_text \"\xAF\xE0\xA8 \xAF\xE0\xA8\xE6\xA5\xAB\xA8\xA2\xA0\xAD\xA8\xA8\"\n"
        "      case 1; state_text \"\xA2\xE1\xA5\xA3\xA4\xA0\"\n      case 2; state_text \"\xAF\xE0\xA8 \xE1\xE2\xE0\xA5\xAB\xEC\xA1\xA5\"\n"
        "      str_ax = \"\x90\xA5\xA6\xA8\xAC \xA3\xA8\xE0\xAE\xE1\xAA\xAE\xAF\xA0: \"\n      call run_state_line(Option_Controls_dist)\n"
        "      menu_state_min = 0.1; menu_state_max = 5\n      state_cmd = \"@port_gyro_sensitivity\"\n"
        "      str_ax = \"\x97\xE3\xA2\xE1\xE2\xA2\xA8\xE2\xA5\xAB\xEC\xAD\xAE\xE1\xE2\xEC \xA3\xA8\xE0\xAE\xE1\xAA\xAE\xAF\xA0: \"\n"
        "      call run_state_slider_offset(Option_Controls_dist)\n   }\n"
        "   if (port_gyro_mode < 0)\n   {\n      state_cmd = \"\"\n      state_text \"\xAD\xA5\xE2 \xA4\xA0\xE2\xE7\xA8\xAA\xA0\"\n"
        "      str_ax = \"\x83\xA8\xE0\xAE\xE1\xAA\xAE\xAF: \"\n      call run_state_line(Option_Controls_dist)\n"
        "      str_ax = \"\x90\xA5\xA6\xA8\xAC \xA3\xA8\xE0\xAE\xE1\xAA\xAE\xAF\xA0: \"\n      call run_state_line(Option_Controls_dist)\n"
        "      str_ax = \"\x97\xE3\xA2\xE1\xE2\xA2\xA8\xE2\xA5\xAB\xEC\xAD\xAE\xE1\xE2\xEC \xA3\xA8\xE0\xAE\xE1\xAA\xAE\xAF\xA0: \"\n"
        "      call run_state_line(Option_Controls_dist)\n   }\n"
        "   menu_state_min = 0.04; menu_state_max = 3\n   state_cmd = \"@port_touch_sensitivity\"\n"
        "   str_ax = \"\x97\xE3\xA2\xE1\xE2\xA2\xA8\xE2\xA5\xAB\xEC\xAD\xAE\xE1\xE2\xEC \xAE\xA1\xA7\xAE\xE0\xA0: \"\n"
        "   call run_state_slider_offset(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n   state_cmd = \"@port_touch_invert_y\"\n"
        "   get_value \"@port_touch_invert_y\"\n   call OPTIONMENU_STATE_OFF\n   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"\x88\xAD\xA2\xA5\xE0\xE1\xA8\xEF \xAF\xAE \xA2\xA5\xE0\xE2\xA8\xAA\xA0\xAB\xA8: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0.65; menu_state_max = 1.6\n   state_cmd = \"@port_touch_scale\"\n"
        "   str_ax = \"\x90\xA0\xA7\xAC\xA5\xE0 \xAA\xAD\xAE\xAF\xAE\xAA: \"\n"
        "   call run_state_slider_offset(Option_Controls_dist)\n"
        "   menu_state_min = 0.2; menu_state_max = 1\n   state_cmd = \"@port_touch_opacity\"\n"
        "   str_ax = \"\x8D\xA5\xAF\xE0\xAE\xA7\xE0\xA0\xE7\xAD\xAE\xE1\xE2\xEC \xAA\xAD\xAE\xAF\xAE\xAA: \"\n"
        "   call run_state_slider_offset(Option_Controls_dist)\n   pop ax\n}\n\nprocedure Menu_Options_Controls_Movement\n";
    int russian = menu_text_russian();
    if (strstr(*text, "state_cmd = \"@port_touch_opacity\"")) return 0;
    return replace_unique(text, size, controls_old, controls_new) ||
        replace_unique(text, size, tabs_old, russian ? tabs_ru : tabs_en) ||
        replace_unique(text, size, bg_old, bg_new) ||
        replace_unique(text, size, proc_old, russian ? proc_ru : proc_en);
}

static int patch_options(char **text, size_t *size)
{
    static const char video_mode_old[] =
        "   get_value   \"@_sys_vmode\"\n"
        "   ax = _sys_vmode\n";
    static const char video_mode_new[] =
        "   get_value   \"@_sys_vmode\"\n"
        "   ax = _sys_vmode\n"
        "   menu_state_min = ax\n"
        "   menu_state_max = ax\n";
    static const char aspect_old[] =
        "   get_value \"@r.aspectratio\"\n"
        "   call AspectRatioToIndex(ax)\n"
        "   sys_aspectratio = result\n"
        "\n"
        "   menu_state_min = sys_aspectratio\n"
        "   menu_state_max = sys_aspectratio\n"
        "   state_cmd = \"@sys_aspectratio\"\n"
        "   get_value   \"@sys_aspectratio\"\n"
        "   case 0; state_text \"4:3\"\n"
        "   case 1; state_text \"16:10\"\n"
        "   case 2; state_text \"16:9\"\n"
        "   case 3; state_text \"5:4\"\n"
        "   \n"
        "   call OPTIONMENU_TEXT_ASPECTRATIO\n"
        "   call Render_Menu_Text(0)\n"
        "   str_ax = state_text\n"
        "   window.x += 295\n"
        "   call Render_Menu_Text(0)\n"
        "   window.x -= 295\n"
        "   window.y += CONTROLS_LINE_SPACE\n"
        "//   call run_state_line(Option_Video_dist)\n"
        "\n"
        "   ax = sys_aspectratio\n"
        "   call IndexToAspectRatio(ax)\n"
        "   ax = result\n"
        "   set_value \"@r.aspectratio\"";
    static const char aspect_new[] =
        "   get_value \"@r.aspectratio\"\n"
        "   strf \"%3.3f\"\n"
        "   state_text = str_ax\n"
        "   call OPTIONMENU_TEXT_ASPECTRATIO\n"
        "   call Render_Menu_Text(0)\n"
        "   str_ax = state_text\n"
        "   window.x += 295\n"
        "   call Render_Menu_Text(0)\n"
        "   window.x -= 295\n"
        "   window.y += CONTROLS_LINE_SPACE";
    static const char game_old[] =
        "   call OPTIONMENU_TEXT_SUBTITLES\n"
        "   call run_state_line(Option_Game_dist)\n"
        "}";
    static const char game_new[] =
        "   call OPTIONMENU_TEXT_SUBTITLES\n"
        "   call run_state_line(Option_Game_dist)\n"
        "\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_qa_cheats\"\n"
        "   get_value \"@port_qa_cheats\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"QA cheats: \"\n"
        "   call run_state_line(Option_Game_dist)\n"
        "\n"
        "   get_value \"@port_fmod_headroom\"\n"
        "   ax -= 0.25\n"
        "   ax = ax / 0.05\n"
        "   ax += 0.5\n"
        "   ax = int(ax)\n"
        "   set_value \"@temp_view\"\n"
        "   menu_state_min = 0; menu_state_max = 15\n"
        "   state_cmd = \"@temp_view\"\n"
        "   get_value \"@temp_view\"\n"
        "   ax = 0.25 + ax * 0.05\n"
        "   strf \"%3.2f\"\n"
        "   state_text = str_ax\n"
        "   str_ax = \"Sound headroom: \"\n"
        "   call run_state_line(Option_Game_dist)\n"
        "   get_value \"@temp_view\"\n"
        "   ax = 0.25 + ax * 0.05\n"
        "   set_value \"@port_fmod_headroom\"\n"
        "\n"
        "   menu_state_min = 45; menu_state_max = 90\n"
        "   state_cmd = \"@port_gauge_y\"\n"
        "   call OPTIONMENU_TEXT_GAUGEHEIGHT\n"
        "   call run_state_slider_offset(Option_Game_dist)\n"
        "}";
    /* Haze and smoke size (R11): only the GLES renderer draws them smaller, so Vulkan gets no row. A tap goes
     * off, quarter, half, original: the setting itself counts the other way (0 = original, 3 = off). */
    /* The page has room for two more rows of 22.7 units with this gap, the third takes the place of "Shader model". */
    static const char video_gap_old[] =
        "   window.y += 20\n\n"
        "   menu_state_min = 0;  menu_state_max = 2\n"
        "   state_cmd = \"@_sys_vdiffuse\"\n";
    static const char video_gap_new[] =
        "   window.y -= 1\n\n"
        "   menu_state_min = 0;  menu_state_max = 2\n"
        "   state_cmd = \"@_sys_vdiffuse\"\n";
    static const char haze_old[] =
        "   call OPTIONMENU_TEXT_ANTIALIASING\n"
        "   call run_state_line(Option_Video_dist)\n";
    /* FPS row: the page only adds or takes 1, cryo_cheats.c turns that into the next rate of the display. The two
     * limits are wide on purpose, a value outside of them would be put back to the first one while the page is drawn. */
    static const char haze_new[] =
        "   call OPTIONMENU_TEXT_ANTIALIASING\n"
        "   call run_state_line(Option_Video_dist)\n"
        "\n"
        "   menu_state_min = 0;  menu_state_max = 3\n"
        "   state_cmd = \"@port_haze\"\n"
        "   get_value   \"@port_haze\"\n"
        "   case 0;   call OPTIONMENU_STATE_HAZEFULL\n"
        "   case 1;   call OPTIONMENU_STATE_HAZEHALF\n"
        "   case 2;   call OPTIONMENU_STATE_HAZEQUARTER\n"
        "   case 3;   call OPTIONMENU_STATE_OFF\n"
        "   call OPTIONMENU_TEXT_HAZE\n"
        "   call run_state_line(Option_Video_dist)\n"
        "\n"
        "   menu_state_min = 0;  menu_state_max = 1\n"
        "   state_cmd = \"@port_light_half\"\n"
        "   get_value   \"@port_light_half\"\n"
        "   case 0;   call OPTIONMENU_STATE_OFF\n"
        "   case 1;   call OPTIONMENU_STATE_ON\n"
        "   call OPTIONMENU_TEXT_LIGHTHALF\n"
        "   call run_state_line(Option_Video_dist)\n"
        "\n"
        "   menu_state_min = -1;  menu_state_max = 1001\n"
        "   state_cmd = \"@port_fps_limit\"\n"
        "   get_value \"@port_fps_limit\"\n"
        "   strf \"%3.0f\"\n"
        "   state_text = str_ax\n"
        "   if (ax < 0.5) call OPTIONMENU_STATE_OFF\n"
        "   call OPTIONMENU_TEXT_FPSLIMIT\n"
        "   call run_state_line(Option_Video_dist)\n";
    /* No row for the shader model: only 4 runs here, with 2 or 3 the game crashes at start, and the scripts of our
     * data archive offer nothing but 4 anyway. */
    static const char shader_model_old[] =
        "   call OPTIONMENU_TEXT_SHADERMODEL\n"
        "   call run_state_line(Option_Video_dist)\n";
    static const char shader_model_new[] = "   // port: no row for the shader model\n";
    const char *renderer = getenv("BIOSHOCK_RENDERER");
    int haze_row = !renderer || !*renderer || !strcmp(renderer, "gles");
    static const char aspect_funcs_old[] =
        "procedure AspectRatioToIndex(float aspect)\n{\n"
        "   result = 0\n"
        "   if (aspect > 1.0) if (aspect < 1.27) result = 3\n"
        "   if (aspect > 1.27) if (aspect < 1.4) result = 0\n"
        "   if (aspect > 1.4) if (aspect < 1.65) result = 1\n"
        "   if (aspect > 1.65) if (aspect < 1.8) result = 2\n}\n\n"
        "procedure IndexToAspectRatio(float aspectIndex)\n{\n"
        "   if (aspectIndex = 0) result = 4/3\n"
        "   if (aspectIndex = 1) result = 16/10\n"
        "   if (aspectIndex = 2) result = 16/9\n"
        "   if (aspectIndex = 3) result = 5/4\n}";
    static const char aspect_funcs_new[] =
        "procedure AspectRatioToIndex(float aspect)\n{\n   result = aspect\n}\n\n"
        "procedure IndexToAspectRatio(float aspectIndex)\n{\n   result = aspectIndex\n}";
    static const char decl_old[] = "float temp_view\n";
    static const char decl_new[] = "float temp_view\n";
    static const char qa_en[] = "str_ax = \"QA cheats: \"";
    static const char qa_ru[] = "str_ax = \"QA-\x97\x88\x92\x9B: \"";
    static const char gain_en[] = "str_ax = \"Sound headroom: \"";
    static const char gain_ru[] = "str_ax = \"\x87\x80\x8F\x80\x91 \x83\x90\x8E\x8C\x8A\x8E\x91\x92\x88 FMOD: \"";
    int russian = menu_text_russian();
    char *work = (char *)malloc(*size + 1);
    size_t n = *size;
    if (!work) return -1;
    memcpy(work, *text, n + 1);
    static const char page_reset_old[] =
        "procedure Menu_Options\n{\n   menu_subline = -1\n   tmp_line = 0\n";
    static const char page_reset_new[] =
        "procedure Menu_Options\n{\n   menu_subline = -1\n   tmp_line = 0\n"
        "   if (OptionFrameY != 160) OptionFrameY = 160\n";
    int already_patched = strstr(*text, "if (OptionFrameY != 160) OptionFrameY = 160") &&
        strstr(*text, video_mode_new) && strstr(*text, aspect_funcs_new) && strstr(*text, aspect_new) &&
        strstr(*text, "state_cmd = \"@port_gauge_y\"") &&
        ((strstr(*text, qa_en) || strstr(*text, qa_ru)) && (strstr(*text, gain_en) || strstr(*text, gain_ru))) &&
        (haze_row ? strstr(*text, "state_cmd = \"@port_haze_row\"") != NULL :
                    strstr(*text, "state_cmd = \"@port_haze_row\"") == NULL) &&
        (!haze_row || strstr(*text, video_gap_new) != NULL) &&
        (haze_row ? (strstr(*text, "state_cmd = \"@port_light_half\"") != NULL &&
                     strstr(*text, "state_cmd = \"@port_fps_limit\"") != NULL) :
                    (strstr(*text, "state_cmd = \"@port_light_half\"") == NULL &&
                     strstr(*text, "state_cmd = \"@port_fps_limit\"") == NULL));
    if (already_patched) { free(work); return 0; }
    if (replace_unique(&work, &n, decl_old, decl_new) ||
        replace_unique(&work, &n, page_reset_old, page_reset_new) ||
        replace_unique(&work, &n, video_mode_old, video_mode_new) ||
        replace_unique(&work, &n, aspect_funcs_old, aspect_funcs_new) ||
        replace_unique(&work, &n, aspect_old, aspect_new) ||
        replace_unique(&work, &n, game_old, game_new) ||
        (haze_row && replace_unique(&work, &n, shader_model_old, shader_model_new)) ||
        (haze_row && replace_unique(&work, &n, video_gap_old, video_gap_new)) ||
        (haze_row && replace_unique(&work, &n, haze_old, haze_new)) ||
        (russian && (replace_unique(&work, &n, qa_en, qa_ru) || replace_unique(&work, &n, gain_en, gain_ru)))) {
        int complete = strstr(*text, decl_new) && strstr(*text, video_mode_new) && strstr(*text, aspect_funcs_new) &&
            strstr(*text, aspect_new) && strstr(*text, "float Option_Audio_dist = 200") &&
            strstr(*text, "state_cmd = \"@port_qa_cheats\"") &&
            strstr(*text, "state_cmd = \"@port_gauge_y\"") &&
            (!haze_row || strstr(*text, video_gap_new)) &&
            !strstr(*text, "state_cmd = \"@port_haze\"") == !haze_row &&
            !strstr(*text, "state_cmd = \"@port_light_half\"") == !haze_row &&
            (haze_row ? strstr(*text, "state_cmd = \"@port_fps_limit\"") != NULL :
                        strstr(*text, "state_cmd = \"@port_fps_limit\"") == NULL) &&
            (strstr(*text, qa_en) || strstr(*text, qa_ru)) &&
            (strstr(*text, gain_en) || strstr(*text, gain_ru));
        free(work);
        return complete ? 0 : -1;
    }
    free(*text);
    *text = work;
    *size = n;
    return 0;
}

static int patch_saveload(char **text, size_t *size)
{
    /* The slider of the load list counted the auto-saves by opening every file of them in every frame. FillLoadLists
     * has already counted them, at every opening of the menu, after every save and at every scroll step, and leaves the
     * number in AutosavesCount. */
    static const char slider[] =
        "   menu_state_min = 0\n   menu_state_max = 0.5\n   call GetAutosaveSpace\n";
    static const char slider_counted[] =
        "   menu_state_min = 0\n   menu_state_max = 0.5\n   result = 100 + AutosavesCount\n";
    static const char decl_old[] = "float loc_selected\nstring LastSaveTime\n";
    static const char decl_new[] = "float loc_selected\nfloat port_save_scroll = 0\nfloat port_load_scroll_auto = -1\nfloat port_load_scroll_manual = -1\nstring LastSaveTime\n";
    /* Rows stay on the ruled lines of the page, as in the original: a swipe moves the lists by whole rows. */
    static const char save_rows_old[] =
        "   if (cx > NUM_SAVES) cx = NUM_SAVES\n"
        "   dx = 0\nL1:\n   if (dx > NUM_SAVES) return";
    static const char save_rows_new[] =
        "   if (cx > NUM_SAVES) cx = NUM_SAVES\n"
        "   dx = int(port_save_scroll)\n"
        "   if (dx < 0) dx = 0\n"
        /* NUM_SAVES is "= 19": good for a comparison only, "dx + NUM_SAVES" gives 0 and leaves one row. */
        "L1:\n   if (dx > NUM_SAVES) return";
    static const char load_list_old[] =
        "procedure RenderLoadList\n{\n"
        "   call LoadListDecals";
    static const char load_list_new[] =
        "procedure RenderLoadList\n{\n"
        "   if (port_load_scroll_auto != int(LoadAutoSaveScroll))\n"
        "   { port_load_scroll_auto = int(LoadAutoSaveScroll); call FillLoadLists }\n"
        "   if (port_load_scroll_manual != int(LoadSaveScroll))\n"
        "   { port_load_scroll_manual = int(LoadSaveScroll); call FillLoadLists }\n"
        "   call LoadListDecals";
    char *work = (char *)malloc(*size + 1);
    size_t n = *size;
    if (!work) return -1;
    memcpy(work, *text, n + 1);
    if (replace_unique(&work, &n, slider, slider_counted) ||
        replace_unique(&work, &n, decl_old, decl_new) ||
        replace_unique(&work, &n, save_rows_old, save_rows_new) ||
        replace_unique(&work, &n, load_list_old, load_list_new)) {
        int complete = strstr(*text, slider_counted) && strstr(*text, decl_new) && strstr(*text, save_rows_new) &&
            strstr(*text, load_list_new);
        free(work);
        return complete ? 0 : -1;
    }
    free(*text);
    *text = work;
    *size = n;
    return 0;
}

static int patch_config_vars(char **text, size_t *size)
{
    static const char old[] = "float audio_volume_music\n";
    static const char replacement[] =
        "float audio_volume_music\n"
        "float port_qa_cheats = 0\n"
        "float port_fmod_headroom = 0.50\n"
        "float port_gauge_y = 86.7\n"
        "float port_haze = 1\n"
        "float port_light_half = 1\n"
        "float port_fps_limit = 60\n"
        "float port_gyro_enabled = 0\n"
        "float port_gyro_mode = 0\n"
        "float port_gyro_sensitivity = 1\n"
        "float port_touch_sensitivity = 0.22\n"
        "float port_touch_invert_y = 0\n"
        "float port_touch_scale = 1\n"
        "float port_touch_opacity = 0.5\n"
        "float port_touch_show = 1\n"
        "float port_weapon_gesture = 2\n"
        "float port_stick_sprint = 0\n"
        "float port_idle_fade = 1\n"
        "float port_layout_edit = 0\n"
        "float port_fov = 0\n"
        "float port_weapon_size = 130\n"
        "float port_ice = 100\n"
        "float port_ammo_counter = 0\n"
        "float port_ui_full = 1\n"
        "float port_gamma = 1\n"
        "float port_aim_tap = 1\n"
        "float port_gauge_x\n"
        "float port_gauge_model_y\n"
        "float port_gauge_large_x\n"
        "float port_gauge_large_y\n";
    return replace_unique(text, size, old, replacement);
}

/* The option pages print 14-unit typewriter glyphs 11.48 units apart: about 1.2 mm high on a phone.
 * Larger glyphs with a tighter pitch keep the width of every line, so the columns still fit.
 * CRYO_MENU_TEXT=14 brings the original size back. */
static int patch_menu_text(char **text, size_t *size)
{
    static const char size_old[] = "   textsize 14, 14\n   simpletexture \"TEXTURE_TEXT_PATH\\NewFont.tga\"\n";
    static const char print_old[] =
        "   if (menu_subline = tmp_line) printtext 0.82\n"
        "   if (menu_subline!= tmp_line) printtext 0.82\n";
    const char *env = getenv("CRYO_MENU_TEXT");
    int units = env && *env ? atoi(env) : 17;
    char size_new[160], print_new[160];
    if (units <= 14 || units > 20) return 0;
    snprintf(size_new, sizeof size_new,
             "   textsize %d, %d\n   simpletexture \"TEXTURE_TEXT_PATH\\NewFont.tga\"\n", units, units);
    snprintf(print_new, sizeof print_new, "   printtext %.4f\n", 14.0 * 0.82 / units);
    if (!strstr(*text, size_old) || !strstr(*text, print_old)) return 0; /* another edition: keep its size */
    return replace_unique(text, size, size_old, size_new) || replace_unique(text, size, print_old, print_new) ? -1 : 0;
}

static int patch_cursor(char **text, size_t *size)
{
    if (patch_menu_text(text, size)) return -1;
    static const char declaration_old[] = "procedure Set_Subline(float x, float y, float l)\n{\n";
    static const char declaration_new[] = "float port_hide_cursor = 0\nfloat port_touch_input = 0\n\nprocedure Set_Subline(float x, float y, float l)\n{\n";
    static const char gate_old[] = "procedure Render_Mouse_Pointer\n{\n";
    static const char gate_new[] = "procedure Render_Mouse_Pointer\n{\n   if (port_hide_cursor) exit\n";
    static const char hit_old[] =
        "procedure CheckMouseInRectP(float x0, float y0, float w, float h)\n{\n"
        "   float c\n   result = 0\n   if (slider_active = 1) return\n";
    static const char hit_new[] =
        "procedure CheckMouseInRectP(float x0, float y0, float w, float h)\n{\n"
        "   float c\n   result = 0\n   if (slider_active = 1) return\n"
        "   if (port_touch_input)\n   {\n"
        /* Sliders (128 x 16): a finger that slides past an end still sets the end value, the script clamps it. */
        "      if (h = 16)\n      {\n         if (w = 128) { x0 -= 10; w = 180 }\n      }\n"
        /* Zones are centred on the text (its middle is ~16 units below y0) and
         * stay inside the row spacing: list rows 45, option rows ~22 units. */
        "      if (h <= 20) h = 21\n"
        "      if (h = 30)\n      {\n"
        "         y0 -= 7\n         h = 44\n"
        "         if (w = 104) { x0 -= 12; w = 128; y0 -= 3; h = 54 }\n"
        "         if (w = 182) { x0 -= 13; w = 208; y0 -= 3; h = 50 }\n"
        "         if (w = 256) w = 512\n      }\n"
        "      if (w = 96) { x0 -= 16; w = 128; y0 -= 14; h = 45 }\n   }\n";
    return replace_unique(text, size, declaration_old, declaration_new) ||
        replace_unique(text, size, gate_old, gate_new) ||
        replace_unique(text, size, hit_old, hit_new);
}

/* printtext adds 2drect.x/y (left at 80/97 by the logo) to window.x/y, and the
 * text colour is doubled: 125,108,78 shows as a light cream on the dark panel. */
static int patch_main_title(char **text, size_t *size)
{
    static const char main_old[] =
        "   simpletexture \"TEXTURE_TEXT_PATH\\main_logo.tga\"\n"
        "   render_pic\n"
        "   simpletexture \"TEXTURE_TEXT_PATH\\diary.tga\"";
    static const char newgame_old[] =
        "   simpletexture \"TEXTURE_TEXT_PATH\\main_logo.tga\"\n"
        "   render_pic\n"
        "   color_rgba _color_black_faded";
    static const char newgame_new[] =
        "   simpletexture \"TEXTURE_TEXT_PATH\\main_logo.tga\"\n"
        "   //render_pic\n"
        "   color_rgba _color_black_faded";
    static const char en[] =
        "   simpletexture \"TEXTURE_TEXT_PATH\\main_logo.tga\"\n"
        "   //render_pic\n"
        "   2drect.x = 0\n   2drect.y = 0\n   window.x = 163\n   window.y = 188\n"
        "   textsize 48, 48\n   text_align 0\n"
        "   color_rgba 125, 108, 78, 255\n"
        "   simpletexture \"TEXTURE_TEXT_PATH\\NewFont.tga\"\n"
        "   str_ax = \"CRYOSTASIS\"\n   printtext 0.56\n"
        "   window.x = 168\n   window.y = 238\n   textsize 24, 24\n"
        "   str_ax = \"SLEEP OF REASON\"\n   printtext 0.7\n"
        "   window.x = 0\n   window.y = 0\n"
        "   2drect.x = 80\n   2drect.y = 97\n   2drect.w = 1024\n   2drect.h = 128\n"
        "   color_rgba 20, 13, 8, 255\n"
        "   simpletexture \"TEXTURE_TEXT_PATH\\diary.tga\"";
    static const char ru[] =
        "   simpletexture \"TEXTURE_TEXT_PATH\\main_logo.tga\"\n"
        "   //render_pic\n"
        "   2drect.x = 0\n   2drect.y = 0\n   window.x = 163\n   window.y = 188\n"
        "   textsize 48, 48\n   text_align 0\n"
        "   color_rgba 125, 108, 78, 255\n"
        "   simpletexture \"TEXTURE_TEXT_PATH\\NewFont.tga\"\n"
        "   str_ax = \"\x80\x8D\x80\x81\x88\x8E\x87\"\n   printtext 0.56\n"
        "   window.x = 168\n   window.y = 238\n   textsize 24, 24\n"
        "   str_ax = \"\x91\x8E\x8D \x90\x80\x87\x93\x8C\x80\"\n   printtext 0.7\n"
        "   window.x = 0\n   window.y = 0\n"
        "   2drect.x = 80\n   2drect.y = 97\n   2drect.w = 1024\n   2drect.h = 128\n"
        "   color_rgba 20, 13, 8, 255\n"
        "   simpletexture \"TEXTURE_TEXT_PATH\\diary.tga\"";
    /* The main menu clears the click when it opens Options, the pause menu forgets to. Opened on the Video page
     * (every visit after the first), the same click also lands on the row under the button, the specular texture
     * quality, and Back then asks to restart the video system. */
    static const char pause_options_old[] =
        "      //_call AudioStop\n"
        "      call Reset_System_Settings\n";
    static const char pause_options_new[] =
        "      //_call AudioStop\n"
        "      mouse_keys = 0\n"
        "      call Reset_System_Settings\n";
    int russian = menu_text_russian();
    char *work = (char *)malloc(*size + 1);
    size_t n = *size;
    if (!work) return -1;
    memcpy(work, *text, n + 1);
    if (replace_unique(&work, &n, main_old, russian ? ru : en) ||
        replace_unique(&work, &n, newgame_old, newgame_new) ||
        replace_unique(&work, &n, pause_options_old, pause_options_new)) {
        free(work);
        return -1;
    }
    free(*text);
    *text = work;
    *size = n;
    return 0;
}

static int patch_loadsave(char **text, size_t *size)
{
    static const char name_old[] =
        "   if (saveitem < 0)\n   {\n"
        "      str_ax = \"quicksave\"\n"
        "      if (saveitem < -2)\n         str_ax = \"autosave\"\n"
        "   }\n"
        "   if (saveitem >= 0)\n   {\n"
        "      if (saveitem > 19) exit\n";
    static const char name_new[] =
        "   if (saveitem < 0)\n   {\n"
        "      str_ax = \"quicksave\"\n"
        "      if (MenuMainMode = 2)\n      {\n"
        "         if (saveitem < -4) str_ax = \"autosave\"\n      }\n"
        "      if (MenuMainMode != 2)\n      {\n"
        "         if (saveitem < -2) str_ax = \"autosave\"\n      }\n"
        "   }\n"
        "   if (saveitem >= 0)\n   {\n"
        "      if (saveitem > 19) exit\n";
    static const char guard[] =
        "   strtmp = str_ax\n"
        "   _call IO_ExistFile\n"
        "   if (result = 0)\n   {\n"
        "      loading_saved = 0\n"
        "      call INFO_TEXT_SAVENOTAVAIL\n"
        "      call ForcedAddMessage\n"
        "      return\n   }\n"
        "   str_ax = strtmp\n"
        "   _call LoadGame\n";
    static const char load_call[] = "   _call LoadGame\n";
    static const char last_old[] = "   call GetLastSave;\n   if (result > -2)\n";
    static const char last_new[] =
        "   call GetLastSave;\n"
        "   if (result <= -2) {call INFO_TEXT_SAVENOTAVAIL; call ForcedAddMessage; return}\n"
        "   if (result > -2)\n";
    static const char load_header[] = "procedure LoadSavedGame\n";
    /* The guard above runs after the level of the save was loaded, and then the loading picture stays for ever.
     * So LoadSavedGame, LoadLastSave and QuickLoad look for the file before they start the level. */
#define CRYO_NO_SAVE "   _call IO_ExistFile\n   if (result = 0)\n   {\n      loading_saved = 0\n" \
        "      call INFO_TEXT_SAVENOTAVAIL\n      call ForcedAddMessage\n      return\n   }\n   str_ax = SavedGameMap\n"
    static const char early_old[] = "   str_ax = SavedGameMap\n   \n   loading_saved = 1;\n";
    static const char early_new[] =
        "   str_ax = \"data\\save\\\"\n   _call strcat(&str_ax, &SavedGameFile)\n" CRYO_NO_SAVE "\n   loading_saved = 1;\n";
    static const char quick_old[] = "   _call strcmp(&SavedGameMap, &voidstr);\n   if (result=0) return\n";
    static const char quick_new[] =
        "   _call strcmp(&SavedGameMap, &voidstr);\n   if (result=0) return\n"
        "   str_ax = \"data\\save\\quicksave.dat\"\n" CRYO_NO_SAVE;
#undef CRYO_NO_SAVE
    char *work = (char *)malloc(*size + 1);
    if (!work) return -1;
    size_t n = *size;
    memcpy(work, *text, n + 1);
    if (!strstr(work, name_new) && replace_unique(&work, &n, name_old, name_new)) {
        free(work); return -1;
    }
    if (!strstr(work, last_new) && replace_unique(&work, &n, last_old, last_new)) {
        free(work); return -1;
    }
    if (!strstr(work, early_new)) {
        /* Once in the original (LoadLastSave calls LoadSavedGame), twice in the scripts with the community fixes. */
        if (!strstr(work, early_old)) { free(work); return -1; }
        for (char *found; (found = strstr(work, early_old)) != NULL; ) {
            size_t old_n = sizeof early_old - 1, new_n = sizeof early_new - 1;
            char *next = (char *)malloc(n + new_n - old_n + 1);
            if (!next) { free(work); return -1; }
            size_t before = (size_t)(found - work);
            memcpy(next, work, before);
            memcpy(next + before, early_new, new_n);
            memcpy(next + before + new_n, found + old_n, n - before - old_n + 1);
            free(work); work = next; n += new_n - old_n;
        }
    }
    if (!strstr(work, quick_new) && replace_unique(&work, &n, quick_old, quick_new)) {
        free(work); return -1;
    }
    int calls = 0, guards = 0;
    for (char *at = work; (at = strstr(at, load_call)) != NULL; ) {
        ++calls;
        at += sizeof load_call - 1;
    }
    for (char *at = work; (at = strstr(at, "strtmp = str_ax\n   _call IO_ExistFile")) != NULL; ++at) ++guards;
    if ((calls != 3 && calls != 4) || (strstr(work, load_header) == NULL) || (guards && guards != calls)) {
        free(work); return -1;
    }
    if (!guards) {
        size_t guard_n = sizeof guard - 1;
        char *next = (char *)malloc(n + (size_t)calls * guard_n + 1);
        if (!next) { free(work); return -1; }
        size_t used = 0;
        char *at = work, *found;
        while ((found = strstr(at, load_call)) != NULL) {
            size_t before = (size_t)(found - at);
            memcpy(next + used, at, before); used += before;
            memcpy(next + used, guard, guard_n); used += guard_n;
            at = found + sizeof load_call - 1;
        }
        size_t tail = strlen(at);
        memcpy(next + used, at, tail); used += tail;
        next[used] = 0;
        free(work); work = next; n = used;
    }
    free(*text); *text = work; *size = n;
    return 0;
}

static int patch_saveconfig(char **text, size_t *size)
{
    static const char old[] = "   str_ax = \"@r.subtitles\"\n   call save_int\n";
    static const char replacement[] =
        "   str_ax = \"@port_qa_cheats\"\n"
        "   call save_int\n"
        "   str_ax = \"@port_fmod_headroom\"\n"
        "   call save_float\n"
        "   str_ax = \"@port_gauge_y\"\n"
        "   call save_float\n"
        "   str_ax = \"@port_haze\"\n"
        "   call save_int\n"
        "   str_ax = \"@port_light_half\"\n"
        "   call save_int\n"
        "   str_ax = \"@port_fps_limit\"\n"
        "   call save_float\n"
        "   str_ax = \"@port_gyro_enabled\"\n"
        "   call save_int\n"
        "   str_ax = \"@port_gyro_mode\"\n"
        "   call save_int\n"
        "   str_ax = \"@port_gyro_sensitivity\"\n"
        "   call save_float\n"
        "   str_ax = \"@port_touch_sensitivity\"\n"
        "   call save_float\n"
        "   str_ax = \"@port_touch_invert_y\"\n"
        "   call save_int\n"
        "   str_ax = \"@port_touch_scale\"\n"
        "   call save_float\n"
        "   str_ax = \"@port_touch_opacity\"\n"
        "   call save_float\n"
        "   str_ax = \"@r.subtitles\"\n"
        "   call save_int\n";
    return replace_unique(text, size, old, replacement);
}

static int insert_after_named_procedure(char **text, size_t *size, const char *name, const char *addition)
{
    size_t name_n = strlen(name), occurrences = 0;
    char *header = *text, *at = *text;
    while ((at = strstr(at, name)) != NULL) { ++occurrences; header = at; at += name_n; }
    if (occurrences != 1) return -1;
    char *open = strchr(header, '{');
    char *close = open ? strchr(open + 1, '}') : NULL;
    if (!open || !close) return -1;
    size_t offset = (size_t)(close + 1 - *text), addition_n = strlen(addition);
    char *next = (char *)malloc(*size + addition_n + 1);
    if (!next) return -1;
    memcpy(next, *text, offset);
    memcpy(next + offset, addition, addition_n);
    memcpy(next + offset + addition_n, *text + offset, *size - offset);
    *size += addition_n;
    next[*size] = 0;
    free(*text);
    *text = next;
    return 0;
}

static int patch_language_text(char **text, size_t *size, int russian)
{
    static const char qa_name[] = "procedure OPTIONMENU_TEXT_QACHEATS";
    static const char gain_name[] = "procedure OPTIONMENU_TEXT_FMODHEADROOM";
    static const char fps_name[] = "procedure OPTIONMENU_TEXT_FPSLIMIT";
    static const char qa_en[] = "\nprocedure OPTIONMENU_TEXT_QACHEATS\n{\n   str_ax = \"QA cheats: \"\n}\n";
    static const char gain_en[] = "\nprocedure OPTIONMENU_TEXT_FMODHEADROOM\n{\n   str_ax = \"Sound headroom: \"\n}\n";
    static const char qa_ru[] = "\nprocedure OPTIONMENU_TEXT_QACHEATS\n{\n   str_ax = \"QA-\x97\x88\x92\x9B: \"\n}\n";
    static const char gain_ru[] = "\nprocedure OPTIONMENU_TEXT_FMODHEADROOM\n{\n   str_ax = \"\x87\x80\x8F\x80\x91 \x83\x90\x8E\x8C\x8A\x8E\x91\x92\x88 FMOD: \"\n}\n";
    static const char gauge_en[] = "\nprocedure OPTIONMENU_TEXT_GAUGEHEIGHT\n{\n   str_ax = \"Temperature gauge height: \"\n}\n";
    static const char gauge_ru[] = "\nprocedure OPTIONMENU_TEXT_GAUGEHEIGHT\n{\n   str_ax = \"\x82\xEB\xE1\xAE\xE2\xA0 \xA4\xA0\xE2\xE7\xA8\xAA\xA0 \xE2\xA5\xAC\xAF\xA5\xE0\xA0\xE2\xE3\xE0\xEB: \"\n}\n";
    static const char fps_en[] = "\nprocedure OPTIONMENU_TEXT_FPSLIMIT\n{\n   str_ax = \"FPS limit: \"\n}\n";
    static const char fps_ru[] = "\nprocedure OPTIONMENU_TEXT_FPSLIMIT\n{\n   str_ax = \"\x8B\xA8\xAC\xA8\xE2 FPS: \"\n}\n";
    /* RU menu.cfg and NewFont use CP866 for Cyrillic; preserve their byte glyph mapping. */
    static const char gauge_name[] = "procedure OPTIONMENU_TEXT_GAUGEHEIGHT";
    static const char haze_name[] = "procedure OPTIONMENU_TEXT_HAZE";
    static const char light_name[] = "procedure OPTIONMENU_TEXT_LIGHTHALF";
    static const char haze_en[] =
        "\nprocedure OPTIONMENU_TEXT_HAZE\n{\n   str_ax = \"Haze: \"\n}\n"
        "\nprocedure OPTIONMENU_STATE_HAZEFULL\n{\n   state_text \"Original\"\n}\n"
        "\nprocedure OPTIONMENU_STATE_HAZEHALF\n{\n   state_text \"Half\"\n}\n"
        "\nprocedure OPTIONMENU_STATE_HAZEQUARTER\n{\n   state_text \"Quarter\"\n}\n";
    static const char haze_ru[] =
        "\nprocedure OPTIONMENU_TEXT_HAZE\n{\n   str_ax = \"\x84\xEB\xAC\xAA\xA0: \"\n}\n"
        "\nprocedure OPTIONMENU_STATE_HAZEFULL\n{\n   state_text \"\x8E\xE0\xA8\xA3\xA8\xAD\xA0\xAB\xEC\xAD\xA0\xEF\"\n}\n"
        "\nprocedure OPTIONMENU_STATE_HAZEHALF\n{\n   state_text \"\x8F\xAE\xAB\xAE\xA2\xA8\xAD\xAD\xA0\xEF\"\n}\n"
        "\nprocedure OPTIONMENU_STATE_HAZEQUARTER\n{\n   state_text \"\x97\xA5\xE2\xA2\xA5\xE0\xE2\xAD\xA0\xEF\"\n}\n";
    static const char light_en[] =
        "\nprocedure OPTIONMENU_TEXT_LIGHTHALF\n{\n   str_ax = \"Half-size light: \"\n}\n";
    static const char light_ru[] =
        "\nprocedure OPTIONMENU_TEXT_LIGHTHALF\n{\n   str_ax = \"\x91\xA2\xA5\xE2 \xA2 \xAF\xAE\xAB\xE0\xA0\xA7\xAC\xA5\xE0\xA0: \"\n}\n";
    int has_qa = strstr(*text, qa_name) != NULL, has_gain = strstr(*text, gain_name) != NULL;
    int has_gauge = strstr(*text, gauge_name) != NULL;
    int has_haze = strstr(*text, haze_name) != NULL;
    int has_fps = strstr(*text, fps_name) != NULL;
    int has_light = strstr(*text, light_name) != NULL;
    if (has_qa || has_gain || has_gauge || has_haze || has_fps || has_light)
        return has_qa && has_gain && has_gauge && has_haze && has_fps && has_light ? 0 : -1;
    const char *qa = russian ? qa_ru : qa_en;
    const char *gain = russian ? gain_ru : gain_en;
    const char *gauge = russian ? gauge_ru : gauge_en;
    if (insert_after_named_procedure(text, size, "procedure OPTIONMENU_TEXT_SUBTITLES", qa)) return -1;
    if (insert_after_named_procedure(text, size, "procedure OPTIONMENU_TEXT_QACHEATS", gain)) return -1;
    if (insert_after_named_procedure(text, size, "procedure OPTIONMENU_TEXT_FMODHEADROOM", gauge)) return -1;
    if (insert_after_named_procedure(text, size, "procedure OPTIONMENU_TEXT_GAUGEHEIGHT", russian ? haze_ru : haze_en)) return -1;
    if (insert_after_named_procedure(text, size, haze_name, russian ? light_ru : light_en)) return -1;
    if (insert_after_named_procedure(text, size, "procedure OPTIONMENU_TEXT_LIGHTHALF", russian ? fps_ru : fps_en)) return -1;
    return 0;
}

/* g_materials.s has no matDirt, matSand, matGrass and matLeaves, so these twelve lines write through an
 * undefined index into an unrelated script variable: OptionFrameY or Options_Controls_Mode = 0.9 are the
 * empty options pages. The slots 20-23 stay 0 as in the original game: slot 20 is read (matEnt_WoodBoard),
 * the ones above it never are (AddToRicochet). */
static int patch_ricochet(char **text, size_t *size)
{
    static const char *const lines[] = {
        "   RicochetAngle[matDirt]", "   RicochetAngle[matSand]", "   RicochetAngle[matGrass]",
        "   RicochetAngle[matLeaves]", "   RicochetProbability[matDirt]", "   RicochetProbability[matSand]",
        "   RicochetProbability[matGrass]", "   RicochetProbability[matLeaves]", "   RicochetDistortion[matDirt]",
        "   RicochetDistortion[matSand]", "   RicochetDistortion[matGrass]", "   RicochetDistortion[matLeaves]"
    };
    for (size_t i = 0; i < sizeof lines / sizeof lines[0]; ++i) {
        char comment[64];
        size_t n = strlen(lines[i]);
        memcpy(comment, "// ", 3);
        memcpy(comment + 3, lines[i] + 3, n - 2);
        if (replace_unique(text, size, lines[i], comment)) return -1;
    }
    return 0;
}

/* g188: the options that used to be in the launcher or only on the page of the radial menu. */
static int patch_port_rows(char **text, size_t *size)
{
    static const char game_en[] =
        "\n"
        "   menu_state_min = -10; menu_state_max = 20\n"
        "   state_cmd = \"@port_fov\"\n"
        "   get_value \"@port_fov\"\n"
        "   strf \"Field of view (%.0f): \"\n"
        "   call run_state_slider_offset(Option_Game_dist)\n"
        "   menu_state_min = 100; menu_state_max = 160\n"
        "   state_cmd = \"@port_weapon_size\"\n"
        "   get_value \"@port_weapon_size\"\n"
        "   strf \"Weapon size (%.0f): \"\n"
        "   call run_state_slider_offset(Option_Game_dist)\n"
        "   menu_state_min = 0; menu_state_max = 100\n"
        "   state_cmd = \"@port_ice\"\n"
        "   get_value \"@port_ice\"\n"
        "   strf \"Ice opacity (%.0f): \"\n"
        "   call run_state_slider_offset(Option_Game_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_ammo_counter\"\n"
        "   get_value \"@port_ammo_counter\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"Ammo in digits: \"\n"
        "   call run_state_line(Option_Game_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_ui_full\"\n"
        "   get_value \"@port_ui_full\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"Sharp interface: \"\n"
        "   call run_state_line(Option_Game_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_gamma\"\n"
        "   get_value \"@port_gamma\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"PC brightness curve: \"\n"
        "   call run_state_line(Option_Game_dist)\n";
    static const char game_ru[] =
        "\n"
        "   menu_state_min = -10; menu_state_max = 20\n"
        "   state_cmd = \"@port_fov\"\n"
        "   get_value \"@port_fov\"\n"
        "   strf \"\x93\xA3\xAE\xAB \xAE\xA1\xA7\xAE\xE0\xA0 (%.0f): \"\n"
        "   call run_state_slider_offset(Option_Game_dist)\n"
        "   menu_state_min = 100; menu_state_max = 160\n"
        "   state_cmd = \"@port_weapon_size\"\n"
        "   get_value \"@port_weapon_size\"\n"
        "   strf \"\x90\xA0\xA7\xAC\xA5\xE0 \xAE\xE0\xE3\xA6\xA8\xEF (%.0f): \"\n"
        "   call run_state_slider_offset(Option_Game_dist)\n"
        "   menu_state_min = 0; menu_state_max = 100\n"
        "   state_cmd = \"@port_ice\"\n"
        "   get_value \"@port_ice\"\n"
        "   strf \"\x8D\xA5\xAF\xE0\xAE\xA7\xE0\xA0\xE7\xAD\xAE\xE1\xE2\xEC \xAB\xEC\xA4\xA0 (%.0f): \"\n"
        "   call run_state_slider_offset(Option_Game_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_ammo_counter\"\n"
        "   get_value \"@port_ammo_counter\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"\x8F\xA0\xE2\xE0\xAE\xAD\xEB \xE6\xA8\xE4\xE0\xA0\xAC\xA8: \"\n"
        "   call run_state_line(Option_Game_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_ui_full\"\n"
        "   get_value \"@port_ui_full\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"\x90\xA5\xA7\xAA\xA8\xA9 \xA8\xAD\xE2\xA5\xE0\xE4\xA5\xA9\xE1: \"\n"
        "   call run_state_line(Option_Game_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_gamma\"\n"
        "   get_value \"@port_gamma\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"\x9F\xE0\xAA\xAE\xE1\xE2\xEC \xAA\xA0\xAA \xAD\xA0 \x8F\x8A: \"\n"
        "   call run_state_line(Option_Game_dist)\n";
    static const char show_en[] =
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_touch_show\"\n"
        "   get_value \"@port_touch_show\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"On-screen buttons: \"\n"
        "   call run_state_line(Option_Controls_dist)\n";
    static const char show_ru[] =
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_touch_show\"\n"
        "   get_value \"@port_touch_show\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"\x9D\xAA\xE0\xA0\xAD\xAD\xEB\xA5 \xAA\xAD\xAE\xAF\xAA\xA8: \"\n"
        "   call run_state_line(Option_Controls_dist)\n";
    static const char touch_en[] =
        "   menu_state_min = 0; menu_state_max = 2\n"
        "   state_cmd = \"@port_weapon_gesture\"\n"
        "   get_value \"@port_weapon_gesture\"\n"
        "   case 0; call OPTIONMENU_STATE_OFF\n"
        "   case 1; state_text \"Swipe\"\n"
        "   case 2; state_text \"Radial menu\"\n"
        "   str_ax = \"Hold reload: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_aim_tap\"\n"
        "   get_value \"@port_aim_tap\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"Tap to aim: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_stick_sprint\"\n"
        "   get_value \"@port_stick_sprint\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"Sprint by stick: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_idle_fade\"\n"
        "   get_value \"@port_idle_fade\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"Fade when idle: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_layout_edit\"\n"
        "   state_text \"Edit\"\n"
        "   if (map_loaded = 0) state_text \"Only in a level\"\n"
        "   str_ax = \"Button layout: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   if (port_layout_edit)\n"
        "   {\n"
        "      if (map_loaded = 0) port_layout_edit = 0\n"
        "      if (map_loaded)\n"
        "      {\n"
        "         MenuMainMode = 0\n"
        "         menu_switch = 1\n"
        "      }\n"
        "   }\n";
    static const char touch_ru[] =
        "   menu_state_min = 0; menu_state_max = 2\n"
        "   state_cmd = \"@port_weapon_gesture\"\n"
        "   get_value \"@port_weapon_gesture\"\n"
        "   case 0; call OPTIONMENU_STATE_OFF\n"
        "   case 1; state_text \"\x91\xA2\xA0\xA9\xAF\"\n"
        "   case 2; state_text \"\x90\xA0\xA4\xA8\xA0\xAB\xEC\xAD\xAE\xA5 \xAC\xA5\xAD\xEE\"\n"
        "   str_ax = \"\x93\xA4\xA5\xE0\xA6\xA0\xAD\xA8\xA5 R: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_aim_tap\"\n"
        "   get_value \"@port_aim_tap\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"\x8F\xE0\xA8\xE6\xA5\xAB \xAF\xAE \xE2\xA0\xAF\xE3: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_stick_sprint\"\n"
        "   get_value \"@port_stick_sprint\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"\x81\xA5\xA3 \xE1\xE2\xA8\xAA\xAE\xAC: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_idle_fade\"\n"
        "   get_value \"@port_idle_fade\"\n"
        "   call OPTIONMENU_STATE_OFF\n"
        "   if (ax) call OPTIONMENU_STATE_ON\n"
        "   str_ax = \"\x83\xA0\xE1\xAD\xE3\xE2 \xA1\xA5\xA7 \xAA\xA0\xE1\xA0\xAD\xA8\xA9: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   menu_state_min = 0; menu_state_max = 1\n"
        "   state_cmd = \"@port_layout_edit\"\n"
        "   state_text \"\x88\xA7\xAC\xA5\xAD\xA8\xE2\xEC\"\n"
        "   if (map_loaded = 0) state_text \"\x92\xAE\xAB\xEC\xAA\xAE \xAD\xA0 \xE3\xE0\xAE\xA2\xAD\xA5\"\n"
        "   str_ax = \"\x90\xA0\xE1\xAA\xAB\xA0\xA4\xAA\xA0 \xAA\xAD\xAE\xAF\xAE\xAA: \"\n"
        "   call run_state_line(Option_Controls_dist)\n"
        "   if (port_layout_edit)\n"
        "   {\n"
        "      if (map_loaded = 0) port_layout_edit = 0\n"
        "      if (map_loaded)\n"
        "      {\n"
        "         MenuMainMode = 0\n"
        "         menu_switch = 1\n"
        "      }\n"
        "   }\n";
    static const char game_anchor[] =
        "   call OPTIONMENU_TEXT_GAUGEHEIGHT\n   call run_state_slider_offset(Option_Game_dist)\n";
    static const char show_anchor[] = "procedure Menu_Options_Controls_Touch\n{\n   push ax\n";
    static const char touch_anchor[] = "   pop ax\n}\n\nprocedure Menu_Options_Controls_Movement\n";
    int russian = menu_text_russian();
    char game[4096], show[1024], touch[4096];
    if (strstr(*text, "state_cmd = \"@port_fov\"")) return 0;
    snprintf(game, sizeof game, "%s%s", game_anchor, russian ? game_ru : game_en);
    snprintf(show, sizeof show, "%s%s", show_anchor, russian ? show_ru : show_en);
    snprintf(touch, sizeof touch, "%s%s", russian ? touch_ru : touch_en, touch_anchor);
    return replace_unique(text, size, game_anchor, game) || replace_unique(text, size, show_anchor, show) ||
        replace_unique(text, size, touch_anchor, touch) ? -1 : 0;
}

/* The lowered weapon of the idle pose: the original raises it only after about 0.6 s of aiming, so a short press of
 * aim or block leaves it down, and nothing is seen with weapons that do not zoom. Here the key itself wakes it. */
static int patch_idle_pose(char **text, size_t *size)
{
    static const char wake_old[] =
        "      weapon_sleeptime += delta_t\n"
        "   if (weapon_aiming_mode=0)\n";
    static const char wake_new[] =
        "      weapon_sleeptime += delta_t\n"
        "   if (pl.keyflags & kfZoom) weapon_sleeptime = 0\n"
        "   if (weapon_aiming_mode=0)\n";
    static const char raise_old[] = "      weapon_movedown2 -= delta_t*weapon_movedown2*2\n";
    static const char raise_new[] = "      weapon_movedown2 -= delta_t*(weapon_movedown2*5+0.5)\n";
    return replace_unique(text, size, wake_old, wake_new) || replace_unique(text, size, raise_old, raise_new);
}

static int patch_nothing(char **text, size_t *size) { (void)text; (void)size; return 0; }

int cryo_menu_patch_target(const char *relative)
{
    if (!relative) return 0;
    return is_path(relative, "Data/Scripts/menu/menu_options.s") ||
        is_path(relative, "Data/Scripts/menu/menu_saveload.s") ||
        is_path(relative, "Data/Scripts/menu/menu.s") ||
        is_path(relative, "Data/Scripts/menu/menu_gui.s") ||
        is_path(relative, "Data/Scripts/game/saveconfig.s") ||
        is_path(relative, "Data/Scripts/game/loadsave.s") ||
        is_path(relative, "Data/Scripts/game/ricochet.s") ||
        is_path(relative, "Data/Scripts/g_config_vars.s") ||
        is_path(relative, "Data/Scripts/g_vars.s") ||
        is_path(relative, "Data/Scripts/game/gamevars.s") ||
        is_path(relative, "Data/Scripts/gui/showweapon.cfg") ||
        (contains_case(relative, "Data/Scripts/text/") && is_path(relative, "/interface/menu.cfg"));
}

int cryo_menu_patch(const char *relative, char **text, size_t *size)
{
    if (!relative || !text || !*text || !size) return 0;
    int (*patch)(char **, size_t *) = NULL;
    if (is_path(relative, "Data/Scripts/menu/menu_options.s")) patch = patch_options;
    else if (is_path(relative, "Data/Scripts/menu/menu_saveload.s")) patch = patch_saveload;
    else if (is_path(relative, "Data/Scripts/menu/menu.s")) patch = patch_main_title;
    else if (is_path(relative, "Data/Scripts/menu/menu_gui.s")) patch = patch_cursor;
    else if (is_path(relative, "Data/Scripts/game/saveconfig.s")) patch = patch_saveconfig;
    else if (is_path(relative, "Data/Scripts/game/loadsave.s")) patch = patch_loadsave;
    else if (is_path(relative, "Data/Scripts/game/ricochet.s")) patch = patch_ricochet;
    else if (is_path(relative, "Data/Scripts/g_config_vars.s")) patch = patch_config_vars;
    else if (is_path(relative, "Data/Scripts/gui/showweapon.cfg")) patch = patch_idle_pose;
    else if (is_path(relative, "Data/Scripts/g_vars.s") || is_path(relative, "Data/Scripts/game/gamevars.s")) patch = patch_nothing;
    else if (contains_case(relative, "Data/Scripts/text/") && is_path(relative, "/interface/menu.cfg")) {
        int russian = menu_text_russian();
        int crlf = 0;
        size_t n = 0;
        char *work = to_lf(*text, *size, &n, &crlf);
        if (!work) return -1;
        int result = patch_language_text(&work, &n, russian);
        if (!result) result = restore_lines(&work, &n, crlf);
        if (result) { free(work); return -1; }
        free(*text);
        *text = work;
        *size = n;
        return 1;
    } else return 0;

    int crlf = 0;
    size_t n = 0;
    char *work = to_lf(*text, *size, &n, &crlf);
    if (!work) return -1;
    if (patch(&work, &n) ||
        (is_path(relative, "Data/Scripts/menu/menu_options.s") && (patch_controls_touch(&work, &n) || patch_port_rows(&work, &n)))) {
        free(work); return -1;
    }
    static const char *const unused_config[] = { "movies_seen" };
    static const char *const unused_options[] = { "apply_result" };
    /* One declaration and no other use in the scripts, the EXE or the maps (cryo_relay/g188/px/dead_vars.py, deadgrep.py). */
    static const char *const unused_vars[] = {
        "tutorial_72", "journal_blend_alpha", "inertion_saved", "mousespeed_saved", "fov_saved", "player_screendamage",
        "voice_length", "ind.colibrate", "ind.start_transf", "debug_wpnsz"
    };
    static const char *const unused_gamevars[] = { "wp_wavetime", "waypoint_alpha", "pl_wind_freq" };
    /* Not MenuVideo[16] and SavedGameDescription[32]: the scripts use them as MenuVideo0 + n and SavedGameDescription0 + n
     * (rows of the save page). Strings have a table of their own, they do not count for the 4096 floats. */
    static const char *const unused_menu[] = {
        "snow_pos_x", "snow_pos_y", "snow_tex_primary_num", "snow_tex_secondary_num", "snow_shadow_alpha",
        "InGameMenuMode", "tmp_state", "_sys_vdevice", "_sys_antialiasing", "_sys_aspectratio",
        "sys_vdevice", "sys_antialiasing", "snow_tex_1", "snow_tex_2", "snow_tex_3",
        "snow_tex_4", "snow_tex_primary", "snow_tex_secondary"
    };
    if ((is_path(relative, "Data/Scripts/g_config_vars.s") &&
         remove_unused_declarations(&work, &n, unused_config, sizeof unused_config / sizeof unused_config[0])) ||
        (is_path(relative, "Data/Scripts/g_vars.s") &&
         remove_unused_declarations(&work, &n, unused_vars, sizeof unused_vars / sizeof unused_vars[0])) ||
        (is_path(relative, "Data/Scripts/game/gamevars.s") &&
         remove_unused_declarations(&work, &n, unused_gamevars, sizeof unused_gamevars / sizeof unused_gamevars[0])) ||
        (is_path(relative, "Data/Scripts/menu/menu_options.s") &&
         remove_unused_declarations(&work, &n, unused_options, sizeof unused_options / sizeof unused_options[0])) ||
        (is_path(relative, "Data/Scripts/menu/menu.s") &&
         remove_unused_declarations(&work, &n, unused_menu, sizeof unused_menu / sizeof unused_menu[0]))) {
        free(work); return -1;
    }
    extern int cryo_menu_back_patch(const char *, char **, size_t *); if (cryo_menu_back_patch(relative, &work, &n) < 0) { free(work); return -1; }
    if (restore_lines(&work, &n, crlf)) { free(work); return -1; }
    free(*text);
    *text = work;
    *size = n;
    return 1;
}
