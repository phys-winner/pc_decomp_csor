/* First-launch defaults and the PCGamingWiki fixes that are safe to apply
 * as text on the Android copy of the game tree. The Windows install at
 * C:\Games\Cryostasis is never written. Ordinary config writes are preserved. Potato mode uses anonymous
 * file views instead, keeping temporary settings out of the player config. */
#include "host.h"
#include "launch_potato.h"
#include "cryo_aspect.h"
#include "cryo_menu_patch.h"
#include "cryo_config_keys.h"
#include "cryo_bindings.h"
#include <errno.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <stdarg.h>
#include <math.h>

#define CRYO_FILE_CAP (4u * 1024u * 1024u)

static int path_join(char *out, size_t out_n, const char *dir, const char *rel)
{
    int n = snprintf(out, out_n, "%s/%s", dir, rel);
    return n > 0 && (size_t)n < out_n;
}

static int is_windows_install(const char *game)
{
    char lower[512];
    size_t i, n;
    if (!game) return 1;
    n = strlen(game);
    if (n >= sizeof lower) return 1;
    for (i = 0; i < n; ++i) {
        char c = game[i];
        if (c == '\\') c = '/';
        lower[i] = (char)tolower((unsigned char)c);
    }
    lower[n] = 0;
    return strstr(lower, "c:/games/cryostasis") != NULL;
}

static char *read_capped(const char *path, size_t *size_out)
{
    FILE *f = fopen(path, "rb");
    long length;
    char *data;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    length = ftell(f);
    if (length < 0 || (unsigned long)length > CRYO_FILE_CAP) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    data = (char *)malloc((size_t)length + 1u);
    if (!data) { fclose(f); return NULL; }
    if (length && fread(data, 1, (size_t)length, f) != (size_t)length) {
        free(data);
        fclose(f);
        return NULL;
    }
    fclose(f);
    data[length] = 0;
    *size_out = (size_t)length;
    return data;
}

static int write_atomic(const char *path, const char *data, size_t size)
{
    char temporary[1100];
    FILE *f;
    int n = snprintf(temporary, sizeof temporary, "%s.port-tmp", path);
    if (n < 0 || (size_t)n >= sizeof temporary) return 0;
    f = fopen(temporary, "wb");
    if (!f) return 0;
    if (size && fwrite(data, 1, size, f) != size) { fclose(f); remove(temporary); return 0; }
    if (fclose(f) != 0) { remove(temporary); return 0; }
    remove(path);
    if (rename(temporary, path) != 0) { remove(temporary); return 0; }
    return 1;
}

/* Replace the value of a `[@]key = value` line. The key match is the whole token. */
static int replace_assignment(char **text, size_t *size, const char *key, const char *value)
{
    size_t key_n = strlen(key), value_n = strlen(value);
    int changed = 0;
    for (;;) {
        char *data = *text;
        size_t i = 0;
        int replaced = 0;
        while (i < *size) {
            size_t line = i, eq, end, value_at, token;
            while (i < *size && data[i] != '\n') ++i;
            end = i;
            token = line;
            while (token < end && (data[token] == ' ' || data[token] == '\t')) ++token;
            if (token < end && data[token] == '@') ++token;
            if (token + key_n > end || memcmp(data + token, key, key_n) != 0) {
                if (i < *size) ++i;
                continue;
            }
            if (token + key_n < end && data[token + key_n] != ' ' && data[token + key_n] != '\t' &&
                data[token + key_n] != '=') {
                if (i < *size) ++i;
                continue;
            }
            eq = token + key_n;
            while (eq < end && data[eq] != '=') ++eq;
            if (eq >= end) {
                if (i < *size) ++i;
                continue;
            }
            value_at = eq + 1;
            while (value_at < end && (data[value_at] == ' ' || data[value_at] == '\t')) ++value_at;
            {
                size_t old_n = end - value_at;
                size_t tail, next_n;
                char *next;
                if (old_n && data[end - 1] == '\r') old_n -= 1;
                if (old_n == value_n && memcmp(data + value_at, value, value_n) == 0) break;
                tail = *size - (value_at + old_n);
                next_n = value_at + value_n + tail;
                next = (char *)malloc(next_n + 1u);
                if (!next) return changed;
                memcpy(next, data, value_at);
                memcpy(next + value_at, value, value_n);
                memcpy(next + value_at + value_n, data + value_at + old_n, tail);
                next[next_n] = 0;
                free(data);
                *text = next;
                *size = next_n;
                changed = 1;
                replaced = 1;
            }
            break;
        }
        if (!replaced) break;
    }
    return changed;
}

static int replace_token(char **text, size_t *size, const char *from, const char *to)
{
    size_t from_n = strlen(from), to_n = strlen(to), count = 0, i;
    char *data = *text;
    for (i = 0; i + from_n <= *size; ++i)
        if (memcmp(data + i, from, from_n) == 0) { ++count; i += from_n - 1; }
    if (!count) return 0;
    {
        size_t next_n = *size + count * (to_n - from_n);
        char *next = (char *)malloc(next_n + 1u);
        size_t w = 0;
        if (!next) return 0;
        for (i = 0; i < *size;) {
            if (i + from_n <= *size && memcmp(data + i, from, from_n) == 0) {
                memcpy(next + w, to, to_n);
                w += to_n;
                i += from_n;
            } else next[w++] = data[i++];
        }
        next[w] = 0;
        free(data);
        *text = next;
        *size = w;
        return (int)count;
    }
}

static void patch_file(const char *path, int (*edit)(char **text, size_t *size, void *user), void *user)
{
    size_t size = 0;
    char *text = read_capped(path, &size);
    int changed;
    if (!text) return;
    changed = edit(&text, &size, user);
    if (changed && !write_atomic(path, text, size))
        void_log("[cryo] could not write %s", path);
    else if (changed)
        void_log("[cryo] patched %s", path);
    free(text);
}

struct assign {
    const char *key;
    const char *value;
};

static int edit_assignments(char **text, size_t *size, void *user)
{
    struct assign *items = user;
    int changed = 0;
    for (; items->key; ++items)
        changed += replace_assignment(text, size, items->key, items->value);
    return changed;
}

static int edit_scripts(char **text, size_t *size, void *user)
{
    (void)user;
    return replace_token(text, size, "r.showlogos 1", "r.showlogos 0")
        + replace_token(text, size, "gfx_wcirclesmall", "gfx_wcircle_small");
}

static const char *port_gain_migration(void)
{
    static char value[16];
    const char *option = getenv("PORT_OPTION_FMOD_HEADROOM");
    char *end = NULL;
    float parsed = option && *option ? strtof(option, &end) : 0.5f;
    int steps;
    if (!option || !*option || end == option || *end || !(parsed >= 0.25f && parsed <= 1.0f))
        parsed = 0.5f;
    steps = (int)((parsed - 0.25f) / 0.05f + 0.5f);
    snprintf(value, sizeof value, "%.2f", 0.25f + steps * 0.05f);
    return value;
}

/* The removed launcher choices are imported only while the game config has no
 * corresponding key. Once SaveConfig writes the menu value, it is authoritative. */
static const char *port_gauge_migration(void)
{
    static char value[32];
    const char *option = getenv("PORT_OPTION_GAUGE_Y");
    char *end = NULL;
    double parsed = option && *option && strcmp(option, "default") ? strtod(option, &end) : 86.7;
    if (option && *option && strcmp(option, "default") &&
        (end == option || *end || !isfinite(parsed) || parsed < 10.0 || parsed > 90.0)) parsed = 86.7;
    snprintf(value, sizeof value, "%.3f", parsed);
    return value;
}

/* The settings that this port adds to config.cfg, with the values for a config that does not know them. */
enum { MENU_DEFAULTS = 15 };
static void menu_defaults(struct assign out[MENU_DEFAULTS])
{
    const char *qa_option = getenv("PORT_OPTION_QA_CHEATS");
    const struct assign list[MENU_DEFAULTS] = {
        { "port_qa_cheats", qa_option && !strcmp(qa_option, "1") ? "1" : "0" },
        { "port_fmod_headroom", port_gain_migration() },
        { "port_gauge_y", port_gauge_migration() },
        { "port_haze", "1" },
        { "port_light_half", "1" },
        { "port_fps_limit", "60" },
        { "port_gyro_enabled", "0" },
        { "port_gyro_mode", "0" },
        { "port_gyro_sensitivity", "1" },
        { "port_touch_sensitivity", "0.22" },
        { "port_touch_invert_y", "0" },
        { "port_touch_scale", "1" },
        { "port_touch_opacity", "0.5" },
        { "audio_reverb", "1" }, /* Legacy profiles without the key keep the original sound. */
        { NULL, NULL }
    };
    memcpy(out, list, sizeof list);
}

/* journal.cfg holds only "@name = value" and "//" lines. Any other line comes from a damaged write, and the first word of the
 * header ("Journal") makes the game run this very file again, for ever: such lines become comments. */
static int comment_damaged_lines(char **text, size_t *size, void *user)
{
    (void)user;
    int changed = 0;
    for (size_t at = 0; at < *size;) {
        size_t first = at;
        while (first < *size && ((*text)[first] == ' ' || (*text)[first] == '\t')) ++first;
        char c = first < *size ? (*text)[first] : '\n';
        if (c != '@' && c != '/' && c != '\r' && c != '\n') {
            char *grown = realloc(*text, *size + 3);
            if (!grown) return changed;
            *text = grown;
            memmove(grown + at + 2, grown + at, *size - at);
            grown[at] = grown[at + 1] = '/';
            grown[*size += 2] = 0;
            ++changed;
        }
        while (at < *size && (*text)[at] != '\n') ++at;
        ++at;
    }
    return changed;
}
static void ensure_menu_settings(const char *path)
{
    size_t size = 0, before;
    char *text = read_capped(path, &size);
    if (!text) return;
    before = size;
    const char *nl = config_line_end(text, size);
    struct assign defaults[MENU_DEFAULTS];
    menu_defaults(defaults);
    int ok = 1;
    for (struct assign *a = defaults; a->key; ++a) ok &= append_config_assignment(&text, &size, a->key, a->value, nl);
    if (size != before) {
        if (!ok || !write_atomic(path, text, size)) void_log("[cryo] could not migrate menu settings in %s", path);
        else void_log("[cryo] initialized missing in-game settings in config.cfg (%zu bytes)", size - before);
    }
    free(text);
}

/* The game folder may come without config.cfg, and the game has no values of its own for what is in it: no key is bound,
 * the picture is 1024x768. The rest of the file (sound, brightness...) follows when the player leaves the options. */
static int create_config(const char *path)
{
    static const char *const video[] = { "p.hardware = 0", "p.fluids = 0", "p.cloth = 0", "v.sx = 1024", "v.sy = 768",
        "r.motionblur = 0", "r.cameramotionblur = 0", "r.shadermodel = 4", "r.antialiasing = 0", "c.mousespeed = 1.500000" };
    char text[2048], name[32];
    size_t n = 0;
    for (size_t i = 0; i < sizeof video / sizeof *video; ++i) n += (size_t)snprintf(text + n, sizeof text - n, "@%s\r\n", video[i]);
    for (int i = 0; i < CRYO_BIND_COUNT; ++i)
        n += (size_t)snprintf(text + n, sizeof text - n, "@%s = %u\r\n", cryo_bind_name(i, name), cryo_bind_stock(i));
    n += (size_t)snprintf(text + n, sizeof text - n, "@controls.zoom_as_use = 1\r\n");
    return n < sizeof text && write_atomic(path, text, n);
}

static char *match_line_endings(const char *pattern, int crlf)
{
    size_t length = strlen(pattern), i, extra = 0, out = 0;
    char *copy;
    if (!crlf || !strchr(pattern, '\n')) return NULL;
    for (i = 0; i < length; ++i)
        if (pattern[i] == '\n' && (i == 0 || pattern[i - 1] != '\r')) ++extra;
    copy = malloc(length + extra + 1u);
    if (!copy) return NULL;
    for (i = 0; i < length; ++i) {
        if (pattern[i] == '\n' && (i == 0 || pattern[i - 1] != '\r')) copy[out++] = '\r';
        copy[out++] = pattern[i];
    }
    copy[out] = 0;
    return copy;
}

static int replace_once(char **text, size_t *size, const char *from, const char *to)
{
    int crlf = memmem(*text, *size, "\r\n", 2) != NULL;
    char *from_copy = match_line_endings(from, crlf), *to_copy = match_line_endings(to, crlf);
    const char *search = from_copy ? from_copy : from;
    const char *replacement = to_copy ? to_copy : to;
    size_t from_n = strlen(search), at = 0, found = 0;
    while (at + from_n <= *size) {
        char *match = memmem(*text + at, *size - at, search, from_n);
        if (!match) break;
        at = (size_t)(match - *text) + from_n;
        ++found;
    }
    int result = found == 1 ? replace_token(text, size, search, replacement) : -1;
    free(from_copy);
    free(to_copy);
    return result;
}

static int replace_first_after(char **text, size_t *size, const char *anchor,
                               const char *from, const char *to)
{
    int crlf = memmem(*text, *size, "\r\n", 2) != NULL;
    char *anchor_copy = match_line_endings(anchor, crlf);
    char *from_copy = match_line_endings(from, crlf);
    char *to_copy = match_line_endings(to, crlf);
    const char *search_anchor = anchor_copy ? anchor_copy : anchor;
    const char *search_from = from_copy ? from_copy : from;
    const char *replacement = to_copy ? to_copy : to;
    size_t anchor_n = strlen(search_anchor), from_n = strlen(search_from), to_n = strlen(replacement);
    char *start = memmem(*text, *size, search_anchor, anchor_n);
    if (!start) goto missing;
    size_t at = (size_t)(start - *text) + anchor_n;
    char *match = memmem(*text + at, *size - at, search_from, from_n);
    if (!match) goto missing;
    size_t pos = (size_t)(match - *text), next_n = *size - from_n + to_n;
    char *next = malloc(next_n + 1u);
    if (!next) goto missing;
    memcpy(next, *text, pos);
    memcpy(next + pos, replacement, to_n);
    memcpy(next + pos + to_n, *text + pos + from_n, *size - pos - from_n);
    next[next_n] = 0;
    free(*text);
    *text = next;
    *size = next_n;
    free(anchor_copy);
    free(from_copy);
    free(to_copy);
    return 1;
missing:
    free(anchor_copy);
    free(from_copy);
    free(to_copy);
    return -1;
}

static int checked_format(char *out, size_t out_size, const char *format, ...)
{
    va_list args;
    int length;
    va_start(args, format);
    length = vsnprintf(out, out_size, format, args);
    va_end(args);
    return length >= 0 && (size_t)length < out_size;
}

/* Script units of the gauge model: z = -40, fov 45 degrees at 4:3, Hor+. */
#define GAUGE_HALF_HEIGHT 12.4264

struct gauge_place { double x, y, large_dx, large_dy, percent; int custom; };

/* The visible dial is not at the model's origin: the option is mapped so that
 * the DIAL's centre stands at the chosen percentage of the screen height. */
static void gauge_position(double aspect, struct gauge_place *g)
{
    static const double edge_margin = 2.40;      /* origin to screen edge, dial flush left */
    static const double dial_below_origin = -0.28; /* measured on 2400x1080: y -9.4 = 86.7 % */
    const char *override = getenv("CRYO_GAUGE_POS");
    double edge = -(GAUGE_HALF_HEIGHT * aspect - edge_margin);
    g->x = edge < -13.9 ? edge : -13.9;
    g->y = -9.4;
    g->percent = 86.7;
    g->custom = 1; /* Gauge position is now a live in-game setting, including 4:3. */
    if (override && *override) {
        char *end_x = NULL, *end_y = NULL;
        double value_x = strtod(override, &end_x);
        if (end_x != override && *end_x == ',') {
            double value_y = strtod(end_x + 1, &end_y);
            if (end_y != end_x + 1 && !*end_y && isfinite(value_x) && isfinite(value_y)) {
                g->x = value_x;
                g->y = value_y;
                g->percent = 50.0 * (1.0 - (value_y - dial_below_origin) / GAUGE_HALF_HEIGHT);
                g->custom = 1;
            }
        }
    }
    /* The enlarged dial (warming up) moves away from the edges it stands at. */
    g->large_dx = 1.0;
    g->large_dy = -0.4 * g->y / 9.4;
}

/* Menu pages select their background with current_shader, which lasts for ONE
 * render_pic: the side bands would leave the book itself white. simpletexture
 * with the same bitmap stays bound for all three quads. */
static int menu_background_textures(char **text, size_t *size)
{
    static const char *const pages[][2] = {
        { "Main", "mainmenu" }, { "NewGame", "mainmenu" }, { "QuitGame", "quitgame" },
        { "QuitLevel", "quitlevel" }, { "Diary", "diary" }, { "Controls", "controls" },
        { "Weapon", "weapon" }, { "Action", "action" }, { "Video", "video" }, { "Audio", "audio" },
        { "Game", "game" }, { "Save", "save" }, { "Load", "load" }, { "Credits", "credits" }
    };
    char from[96], to[128];
    int edits = 0;
    for (size_t i = 0; i < sizeof pages / sizeof *pages; ++i) {
        if (!checked_format(from, sizeof from, "current_shader \"Background_%s\"", pages[i][0]) ||
            !checked_format(to, sizeof to, "simpletexture \"interface\\menu\\%s_background.bmp\"", pages[i][1])) return -1;
        edits += replace_token(text, size, from, to);
    }
    return edits;
}

static int menu_side_bands(double aspect)
{
    const char *mode = getenv("CRYO_MENU_BG");
    return aspect > 4.0 / 3.0 + 0.0001 && (!mode || strcmp(mode, "stretch"));
}

static int append_text(char **text, size_t *size, const char *addition)
{
    int crlf = memmem(*text, *size, "\r\n", 2) != NULL;
    char *copy = match_line_endings(addition, crlf);
    const char *tail = copy ? copy : addition;
    size_t n = strlen(tail);
    char *next = realloc(*text, *size + n + 1u);
    if (next) {
        memcpy(next + *size, tail, n + 1u);
        *text = next;
        *size += n;
    }
    free(copy);
    return next ? 0 : -1;
}

static int gauge_setting_disabled;

int cryo_gauge_custom_setting_disabled(void)
{
    return __atomic_load_n(&gauge_setting_disabled, __ATOMIC_ACQUIRE);
}

static void log_gauge_anchor_miss(const char *relative)
{
    static unsigned warned;
    static const char *const targets[] = {
        "Data/Scripts/game/thermodynamic.s", "Data/Scripts/game/indicator.s",
        "Data/Scripts/description/weapon.cfg"
    };
    size_t n = strlen(relative);
    for (unsigned i = 0; i < sizeof targets / sizeof targets[0]; ++i) {
        size_t m = strlen(targets[i]);
        if (n < m || strcasecmp(relative + n - m, targets[i])) continue;
        __atomic_store_n(&gauge_setting_disabled, 1, __ATOMIC_RELEASE);
        if (!(__atomic_fetch_or(&warned, 1u << i, __ATOMIC_RELAXED) & (1u << i)))
            void_log("[gauge] script anchor missing; original served: %s", relative);
        return;
    }
}

static int aspect_script_edit(char **text, size_t *size, const char *relative)
{
    static int gauge_logged;
    int width, height, edits = 0, aspect_fix = void_cryo_aspect_fix_enabled();
    char x[64], y[64], w[64], h[64], rect[256], menu_background[2048], from[1024], to[4096];
    void_cryo_canvas_dimensions(&width, &height);
    double aspect = height > 0 ? (double)width / height : 4.0 / 3.0;
    if (aspect < 0.01) aspect = 4.0 / 3.0;
    int is_thermo = !strcasecmp(relative, "Data/Scripts/game/thermodynamic.s");
    int is_weapon = !strcasecmp(relative, "Data/Scripts/description/weapon.cfg");
    int is_indicator = !strcasecmp(relative, "Data/Scripts/game/indicator.s");
    struct gauge_place gauge;
    if (!aspect_fix && !is_thermo && !is_weapon && !is_indicator) return 0;
    gauge_position(aspect, &gauge);
    if (!gauge_logged) {
        void_log("[gauge] x=%.4f y=%.4f percent=%.1f", gauge.x, gauge.y, gauge.percent);
        gauge_logged = 1;
    }
    if (fabs(aspect - 4.0 / 3.0) < 0.0001 && !gauge.custom) return 0;
    if (!checked_format(x, sizeof x, "%.4f", (1024.0 - 768.0 * aspect) * 0.5) ||
        !checked_format(y, sizeof y, "%.4f", (768.0 - 1024.0 / aspect) * 0.5) ||
        !checked_format(w, sizeof w, "%.4f", 768.0 * aspect) ||
        !checked_format(h, sizeof h, "%.4f", 1024.0 / aspect)) {
        void_log("[aspect] script geometry formatting overflow; original served");
        return -1;
    }
    if (is_indicator) {
        /* Saved WeaponGUI.Shift values are restored by a level load. Reapply the
         * live cvar each frame and interpolate only the original normal/large delta. */
        const char *override = getenv("CRYO_GAUGE_POS");
        char gauge_setup[512];
        int setup_ok;
        if (override && *override) {
            setup_ok = checked_format(gauge_setup, sizeof gauge_setup,
                "   port_gauge_model_y = %.6f\n   port_gauge_large_y = %.6f\n",
                gauge.y, gauge.y + gauge.large_dy);
        } else {
            setup_ok = checked_format(gauge_setup, sizeof gauge_setup,
                "   if (port_gauge_y < 45) port_gauge_y = 45\n" /* below Pause and the menu button */
                "   if (port_gauge_y > 90) port_gauge_y = 90\n"
                "   port_gauge_model_y = port_gauge_y / 50\n"
                "   port_gauge_model_y = 1 - port_gauge_model_y\n"
                "   port_gauge_model_y *= %.6f\n"
                "   port_gauge_model_y -= 0.28\n"
                "   port_gauge_large_y = port_gauge_model_y / 9.4\n"
                "   port_gauge_large_y *= -0.4\n"
                "   port_gauge_large_y += port_gauge_model_y\n",
                GAUGE_HALF_HEIGHT);
        }
        if (!setup_ok || !checked_format(to, sizeof to,
                "\n\nprocedure port_gauge_place\n{\n"
                "   float weapon_index\n"
                "   port_gauge_x = %.6f\n"
                "   port_gauge_large_x = %.6f\n"
                "%s"
                "   weapon_index = ctype_Indicator - ctype___WEAPON__ - 1\n"
                "   if (weapon_index < 0) return\n"
                "   push index\n"
                "   call GetCharWeaponIndexbyType(ctype_Indicator)\n"
                "   get_objectdata \"character\"\n"
                "   bx = ch.scale\n"
                "   bx -= 0.6\n"
                "   if (bx < 0) bx = 0\n"
                "   if (bx > 0.2) bx = 0.2\n"
                "   ax = (port_gauge_large_x - port_gauge_x) * 5\n"
                "   result1 = port_gauge_x\n"
                "   result1 += ax*bx\n"
                "   ax = (port_gauge_large_y - port_gauge_model_y) * 5\n"
                "   result2 = port_gauge_model_y\n"
                "   result2 += ax*bx\n"
                "   WeaponGUI.Shift.x[weapon_index] = result1\n"
                "   WeaponGUI.Shift.y[weapon_index] = result2\n"
                "   pop index\n}\n",
                gauge.x, gauge.x + gauge.large_dx, gauge_setup)) return -1;
        int result = replace_once(text, size, "  call indicator_size\n",
                                  "  call indicator_size\n  call port_gauge_place\n");
        if (result < 0) return -1;
        if (append_text(text, size, to) < 0) return -1;
        return result + 1;
    }
    if (is_thermo) {
        static const char *const anchors[][2] = {
            { "call ctype_Weapon.SetRenderParams(gui_name,-12.9,-9,-40,",
              "call ctype_Weapon.SetRenderParams(gui_name,port_gauge_large_x,port_gauge_large_y,-40," },
            { "call ctype_Weapon.SetRenderParams(gui_name,-13.9,-9.4,-40,",
              "call ctype_Weapon.SetRenderParams(gui_name,port_gauge_x,port_gauge_model_y,-40," },
            { "call indicator_transform(-13.9,-9.4,", "call indicator_transform(port_gauge_x,port_gauge_model_y," },
            { "call indicator_transform(-12.9,-9,", "call indicator_transform(port_gauge_large_x,port_gauge_large_y," }
        };
        for (int i = 0; i < 4; ++i) {
            if (strlen(anchors[i][1]) >= sizeof to) return -1;
            strcpy(to, anchors[i][1]);
            int result = replace_once(text, size, anchors[i][0], to);
            if (result < 0) return -1;
            edits += result;
        }
        return edits;
    }
    if (is_weapon) {
        if (!checked_format(to, sizeof to, "wp_movex = %.6f", gauge.x)) return -1;
        int result = replace_once(text, size, "wp_movex = -13.9", to);
        if (result < 0) return -1;
        edits += result;
        if (!checked_format(to, sizeof to, "wp_movey = %.6f", gauge.y)) return -1;
        result = replace_once(text, size, "wp_movey = -9.4", to);
        if (result < 0) return -1;
        return edits + result;
    }
    if (fabs(aspect - 4.0 / 3.0) < 0.0001) return 0;
    double left = 0.0, top = 0.0, canvas_width = 1024.0, canvas_height = 768.0;
    if (aspect > 4.0 / 3.0) {
        canvas_width = 768.0 * aspect;
        left = (1024.0 - canvas_width) * 0.5;
    } else {
        canvas_height = 1024.0 / aspect;
        top = (768.0 - canvas_height) * 0.5;
    }
    if (!checked_format(x, sizeof x, "%.4f", left) ||
        !checked_format(y, sizeof y, "%.4f", top) ||
        !checked_format(w, sizeof w, "%.4f", canvas_width) ||
        !checked_format(h, sizeof h, "%.4f", canvas_height) ||
        !checked_format(rect, sizeof rect, "2drect %s, %s, %s, %s", x, y, w, h)) {
        void_log("[aspect] script rectangle formatting overflow; original served");
        return -1;
    }
    if (!strcasecmp(relative, "Data/Scripts/gui/gui.cfg")) {
        const char *full[] = {
            "procedure FadeOut", "procedure FadeScreen", "procedure GUI_Render_BW",
            "procedure GUI_Render_Vignette", "procedure GUI_Render_FrozenMask",
            "procedure GUI_Render_Broken_TV", "procedure GUI_Render_StartActionMovie"
        };
        const char *rects[] = {
            "2drect 0,0,1024,768", "2drect 0, 0, 1024, 768",
            "2drect 0, 0, 1024, 768", "2drect 0, 0, 1024, 768",
            "2drect 0, 0, 1024, 768", "2drect 0, 0, 1024, 768",
            "2drect 0, 0, 1024, 768"
        };
        for (int i = 0; i < 7; ++i) {
            int result = replace_first_after(text, size, full[i], rects[i], rect);
            if (result < 0) {
                void_log("[aspect] gui.cfg full-bleed anchor %d missing; original served", i + 1);
                return -1;
            }
            edits += result;
        }
        /* Paint only the bars after the fitted picture, preserving its color. */
        const char *next[] = {
            "current_shader \"prologue\"",
            "window.x = 505;"
        };
        char bars[1024];
        for (int i = 0; i < 2; ++i) {
            int formatted;
            if (aspect > 4.0 / 3.0)
                formatted = checked_format(bars, sizeof bars,
                    "color_rgba 0, 0, 0, 255\n   simpletexture \"gfx\\white.bmp\"\n"
                    "   window.x = 0\n   window.y = 0\n   2drect %s, 0, %.4f, 768\n   render_pic\n"
                    "   2drect 1024, 0, %.4f, 768\n   render_pic\n\n   ", x, -((1024.0 - canvas_width) * 0.5), -((1024.0 - canvas_width) * 0.5));
            else
                formatted = checked_format(bars, sizeof bars,
                    "color_rgba 0, 0, 0, 255\n   simpletexture \"gfx\\white.bmp\"\n"
                    "   window.x = 0\n   window.y = 0\n   2drect 0, %s, 1024, %.4f\n   render_pic\n"
                    "   2drect 0, 768, 1024, %.4f\n   render_pic\n\n   ", y, -top, -top);
            if (!formatted || !checked_format(from, sizeof from, "render_pic\n\n   %s", next[i]) ||
                !checked_format(to, sizeof to, "render_pic\n\n   %s%s", bars, next[i])) {
                void_log("[aspect] gui.cfg side-bar formatting overflow; original served");
                return -1;
            }
            int result = replace_first_after(text, size,
                i ? "procedure GUI_Render_EvgaDemoEnd" : "procedure GUI_Render_TextureOnScreen", from, to);
            if (result < 0) {
                void_log("[aspect] gui.cfg fitted-background anchor %d missing; original served", i + 1);
                return -1;
            }
            edits += result;
        }
        return edits;
    }
    if (menu_side_bands(aspect) && !strncasecmp(relative, "Data/Scripts/menu/", 18)) {
        edits = menu_background_textures(text, size);
        if (edits < 0) return -1;
    }
    if (!strcasecmp(relative, "Data/Scripts/menu/menu.s")) {
        if (!checked_format(menu_background, sizeof menu_background, "%s", rect)) return -1;
        const char *book = "2drect 0, 0, 1024, 768";
        /* simpletexture doubles the colour (128 = unchanged), the page shaders
         * did not: draw with 128 and leave the original colour behind. */
        if (menu_side_bands(aspect) && !checked_format(menu_background, sizeof menu_background,
                "color_rgba 128, 128, 128, 255\n"
                "   tx_mapping.x1 = 0.984375\n   tx_mapping.y1 = 0\n   tx_mapping.x2 = 1\n   tx_mapping.y2 = 1\n"
                "   2drect %.4f, 0, %.4f, 768\n   render_pic\n"
                "   tx_mapping.x1 = 1\n   tx_mapping.y1 = 0\n   tx_mapping.x2 = 0.984375\n   tx_mapping.y2 = 1\n"
                "   2drect 1024, 0, %.4f, 768\n   render_pic\n"
                "   tx_mapping.x1 = 0\n   tx_mapping.y1 = 0\n   tx_mapping.x2 = 1\n   tx_mapping.y2 = 1\n"
                "   2drect 0, 0, 1024, 768\n   render_pic\n"
                "   color_rgba _gui_color",
                left, -left, -left)) {
            void_log("[aspect] menu side-band formatting overflow; original served");
            return -1;
        }
        if (menu_side_bands(aspect)) book = "2drect 0, 0, 1024, 768\n   render_pic";
        int background = replace_first_after(text, size, "procedure RenderMenu_Background",
            book, menu_background);
        if (background < 0) {
            void_log("[aspect] RenderMenu_Background anchor missing; original served");
            return -1;
        }
        edits += background;
        if (!checked_format(from, sizeof from, "color 128,128,128") ||
            !checked_format(to, sizeof to,
                "color_rgba 0, 0, 0, 255\n   simpletexture \"gfx\\white.bmp\"\n   %s\n   render_pic\n   color 128,128,128", rect)) {
            void_log("[aspect] ShowMenuVideo clear formatting overflow; original served");
            return -1;
        }
        int result = replace_first_after(text, size, "procedure ShowMenuVideo", from, to);
        if (result < 0) {
            void_log("[aspect] ShowMenuVideo clear anchor missing; original served");
            return -1;
        }
        edits += result;
        const char *old_geometry =
            "kx = video.cx/320\n      videoheigth = 120*kx*768/video.cy\n\n"
            "      2drect.x = 0\n      2drect.y = 0\n//(768 - videoheigth)/2\n"
            "      2drect.w = 1024\n      2drect.h = 768\n//videoheigth";
        /* The game's script compiler has no `else` (no keyword in the exe, no
         * use in any shipped script): default to the 16:9 band, override when
         * the display is at least 16:9. kx/videoheigth are declared above. */
        const char *new_geometry =
            "kx = video.cx*9 - video.cy*16\n"
            "      videoheigth = 576\n"
            "      2drect.x = 0\n      2drect.y = 96\n"
            "      2drect.w = 1024\n      2drect.h = 576\n"
            "      if (kx>=0)\n      {\n"
            "         videoheigth = 768\n"
            "         2drect.x = (1024-768*16/9)/2\n         2drect.y = 0\n"
            "         2drect.w = 768*16/9\n         2drect.h = 768\n      }";
        if (!checked_format(from, sizeof from, "%s", old_geometry) ||
            !checked_format(to, sizeof to, "%s", new_geometry)) {
            void_log("[aspect] ShowMenuVideo geometry formatting overflow; original served");
            return -1;
        }
        result = replace_first_after(text, size, "procedure ShowMenuVideo", from, to);
        if (result < 0) {
            void_log("[aspect] ShowMenuVideo geometry anchor missing; original served");
            return -1;
        }
        edits += result;
        const char *original_clear =
            "color_rgba 0, 0, 0, 255\n   texture \"gfx\\white.bmp\"\n"
            "   2drect 0, 0, 1024, 768\n   render_pic";
        if (!checked_format(from, sizeof from, "%s", original_clear) ||
            !checked_format(to, sizeof to,
                "color_rgba 0, 0, 0, 255\n   simpletexture \"gfx\\white.bmp\"\n   %s\n   render_pic\n\n   %s",
                rect, original_clear)) {
            void_log("[aspect] ProcessInGameMenu clear formatting overflow; original served");
            return -1;
        }
        result = replace_first_after(text, size, "procedure ProcessInGameMenu", from, to);
        if (result < 0) {
            void_log("[aspect] ProcessInGameMenu clear anchor missing; original served");
            return -1;
        }
        edits += result;
        /* ProcessMainMenu never clears: beyond the 1024 canvas the snow of every
         * frame added up to solid white side bands. */
        const char *main_state =
            "call SetGUITextureMode\n\n   window.x = 0\n   window.y = 0\n";
        if (!checked_format(from, sizeof from, "%s", main_state) ||
            !checked_format(to, sizeof to,
                "%s\n   color_rgba 0, 0, 0, 255\n   simpletexture \"gfx\\white.bmp\"\n   %s\n   render_pic\n",
                main_state, rect)) {
            void_log("[aspect] ProcessMainMenu clear formatting overflow; original served");
            return -1;
        }
        result = replace_first_after(text, size, "procedure ProcessMainMenu", from, to);
        if (result < 0) {
            void_log("[aspect] ProcessMainMenu clear anchor missing; original served");
            return -1;
        }
        edits += result;
        return edits;
    }
    if (!strcasecmp(relative, "Data/Scripts/menu/menu_saveload.s")) {
        const char *original_clear =
            "color_rgba 0, 0, 0, 255\n   texture \"gfx\\white.bmp\"\n"
            "   2drect 0, 0, 1024, 768\n   render_pic";
        if (!checked_format(from, sizeof from, "%s", original_clear) ||
            !checked_format(to, sizeof to,
                "color_rgba 0, 0, 0, 255\n   simpletexture \"gfx\\white.bmp\"\n   %s\n   render_pic\n\n   %s",
                rect, original_clear)) {
            void_log("[aspect] menu_saveload.s clear formatting overflow; original served");
            return -1;
        }
        int result = replace_first_after(text, size, "procedure Menu_LoadingScreen", from, to);
        if (result < 0) {
            void_log("[aspect] menu_saveload.s black-clear anchor missing; original served");
            return -1;
        }
        return edits + result;
    }
    if (!strcasecmp(relative, "Data/Scripts/gui/video.cfg")) {
        if (!checked_format(from, sizeof from, "color 128,128,128") ||
            !checked_format(to, sizeof to,
                "color_rgba 0, 0, 0, 255\n   simpletexture \"gfx\\white.bmp\"\n   %s\n   render_pic\n\n   color 128,128,128", rect)) {
            void_log("[aspect] ShowMovie clear formatting overflow; original served");
            return -1;
        }
        edits = replace_first_after(text, size, "procedure ShowMovie", from, to);
        if (edits < 0) {
            void_log("[aspect] ShowMovie clear anchor missing; original served");
            return -1;
        }
        const char *old_geometry =
            "float kx = video.cx*2/640\n   float videoheigth = 360*kx*768/(video.cy*2)\n\n"
            "   2drect.x = 0\n   2drect.y = (768 - videoheigth)/2\n"
            "   2drect.w = 1024\n   2drect.h = videoheigth";
        /* No `else` in the script language: default band, then override. */
        const char *new_geometry =
            "float kx = video.cx*9 - video.cy*16\n"
            "   float videoheigth = 576\n"
            "   2drect.x = 0\n   2drect.y = 96\n"
            "   2drect.w = 1024\n   2drect.h = videoheigth\n"
            "   if (kx>=0)\n   {\n"
            "      videoheigth = 768\n      2drect.x = (1024-videoheigth*16/9)/2\n"
            "      2drect.y = 0\n      2drect.w = videoheigth*16/9\n      2drect.h = videoheigth\n   }";
        if (!checked_format(from, sizeof from, "%s", old_geometry) ||
            !checked_format(to, sizeof to, "%s", new_geometry)) {
            void_log("[aspect] ShowMovie geometry formatting overflow; original served");
            return -1;
        }
        int result = replace_first_after(text, size, "procedure ShowMovie", from, to);
        if (result < 0) {
            void_log("[aspect] ShowMovie geometry anchor missing; original served");
            return -1;
        }
        return edits + result;
    }
    return edits;
}

static const char *aspect_of(int width, int height, char *buf, size_t buf_n)
{
    double ratio, known[] = { 16.0 / 9.0, 16.0 / 10.0, 4.0 / 3.0, 21.0 / 9.0, 18.0 / 9.0 };
    const char *text[] = { "1.777778", "1.600000", "1.333333", "2.333333", "2.000000" };
    int i;
    if (width < 1 || height < 1) return NULL;
    ratio = (double)width / (double)height;
    for (i = 0; i < 5; ++i)
        if (ratio > known[i] - 0.02 && ratio < known[i] + 0.02) return text[i];
    snprintf(buf, buf_n, "%.6f", ratio);
    return buf;
}

static int marker_present(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}

void cryo_prepare_game_tree(const char *game)
{
    char path[1024], marker[1024], width_text[16], height_text[16], aspect_buf[32];
    const char *width = getenv("UT3_RENDER_WIDTH");
    const char *height = getenv("UT3_RENDER_HEIGHT");
    const char *aspect;
    int w = width ? atoi(width) : 0;
    int h = height ? atoi(height) : 0;
    if (is_windows_install(game)) {
        void_log("[cryo] not patching the Windows install");
        return;
    }
    const char *configuration_root = game;
    char profile_game[1100];
    const char *redirect = getenv("CRYO_USERDATA_REDIRECT");
    if (redirect && !strcmp(redirect, "1")) {
        snprintf(profile_game, sizeof profile_game, "%s/Game", void_data_dir());
        mkdir(profile_game, 0775);
        configuration_root = profile_game;
    }
    if (path_join(path, sizeof path, configuration_root, "journal.cfg")) patch_file(path, comment_damaged_lines, NULL);
    if (!path_join(marker, sizeof marker, configuration_root, ".cryostasis-port")) return;
    if (!path_join(path, sizeof path, configuration_root, "config.cfg")) return;
    int stock = 0;
    if (!marker_present(path)) {
        /* A game played from its archive: the player's config.cfg starts as a copy of the archive's (a folder's is copied by the launcher). */
        extern uint8_t *void_files_read_game(const char *, size_t *);
        size_t size = 0;
        errno = 0;
        char *text = (char *)void_files_read_game("config.cfg", &size);
        int error = text ? 0 : errno;       /* a file that is there but cannot be read is not replaced */
        stock = text && write_atomic(path, text, size);
        free(text);
        if (stock) void_log("[cryo] config.cfg taken from the game archive");
        else if (error == ENOENT && (stock = create_config(path)) != 0) void_log("[cryo] the game has no config.cfg: made one with the stock keys");
    }
    const char *potato = getenv("CRYO_POTATO");
    if (potato && !strcmp(potato, "1")) goto scripts;
    if (stock || !marker_present(marker)) {
        FILE *config = fopen(path, "rb");
        if (!config) {
            void_log("[cryo] config.cfg is not in the game tree yet");
        } else {
            struct assign defaults[] = {
                { "p.hardware", "0" },
                { "p.fluids", "0" },
                { "p.cloth", "0" },
                { "r.antialiasing", "0" },
                { "r.cameramotionblur", "0" },
                { "r.motionblur", "0" },
                { "r.shadermodel", "4" },
                { NULL, NULL }
            };
            fclose(config);
            patch_file(path, edit_assignments, defaults);
            config = fopen(marker, "wb");
            if (config) { fputs("1\n", config); fclose(config); }
            void_log("[cryo] first launch: PhysX hardware/fluids/cloth off, AA and motion blur off, shader model 4");
        }
    }
    ensure_menu_settings(path);
    aspect = aspect_of(w, h, aspect_buf, sizeof aspect_buf);
    if (aspect && path_join(path, sizeof path, configuration_root, "config.cfg")) {
        snprintf(width_text, sizeof width_text, "%d", w);
        snprintf(height_text, sizeof height_text, "%d", h);
        {
            /* AA, both blurs and shader model 4 are forced every start. Shader
             * model 4 breaks AA, with 2 or 3 the game crashes at start,
             * and a level can leave camera blur on after a mental echo.
             * PhysX stays at whatever the player last chose. */
            struct assign resolution[] = {
                { "v.sx", width_text },
                { "v.sy", height_text },
                { "r.antialiasing", "0" },
                { "r.cameramotionblur", "0" },
                { "r.motionblur", "0" },
                { "r.shadermodel", "4" },
                { NULL, NULL }
            };
            patch_file(path, edit_assignments, resolution);
            size_t config_size = 0;
            char *config_text = read_capped(path, &config_size);
            if (config_text) {
                append_config_assignment(&config_text, &config_size, "r.aspectratio", aspect, config_line_end(config_text, config_size));
                write_atomic(path, config_text, config_size);
                free(config_text);
            }
        }
        void_log("[cryo] presentation %dx%d aspect %s", w, h, aspect);
    }
scripts:
    if (path_join(path, sizeof path, game, "Data/Scripts/init.cfg"))
        patch_file(path, edit_scripts, NULL);
    if (path_join(path, sizeof path, game, "Data/Scripts/gfx/shells.gfx"))
        patch_file(path, edit_scripts, NULL);
}

/* Only known visual controls (including executable-registered post FX): do not guess HDR variables,
 * disable world/items, or change FOV, gamma, shader backend or render dimensions.
 * Texture selectors are mip reductions: 0=high, 1=medium, 2=low. */
/* Menu ranges: menu_options.s:350..480,1044..1106; radial blur and
 * PhysX off are existing port defaults (edit_config), retained for compatibility. */
static struct assign potato_settings[] = {
    { "p.hardware", "0" },
    { "p.fluids", "0" },
    { "p.cloth", "0" },
    { "r.diffusemap", "2" },
    { "r.normalmap", "2" },
    { "r.specularmap", "2" },
    { "r.realshadows", "0" },
    { "r.softshadows", "0" },
    { "r.projectives", "0" },
    { "r.motionblur", "0" },
    { "r.cameramotionblur", "0" },
    { "r.radialblur", "0" },
    { "r.waterenvreflection", "0" },
    { "r.caustic", "0" },
    { "r.anisotropy", "0" },
    { "r.antialiasing", "0" },
    { "r.vsync", "0" },
    { "render_vfx", "0" },
    { NULL, NULL }
};

/* Rewrite whole script command tokens, including command "@r.dof game_dof".
 * Preserve statement tails, comments and quoted command delimiters. This also
 * prevents level/aiming/weather scripts from re-enabling an effect after boot. */
static void potato_script(char **text, size_t *size)
{
    size_t at = 0;
    while (at < *size) {
        char *data = *text;
        size_t end = at;
        while (end < *size && data[end] != '\n' && data[end] != '\r') ++end;
        size_t token = at;
        while (token < end && (data[token] == ' ' || data[token] == '\t')) ++token;
        int quoted = token + 9 <= end && !memcmp(data + token, "command \"", 9);
        if (quoted) token += 9;
        if (token < end && data[token] == '@') ++token;
        for (struct assign *a = potato_settings; a->key; ++a) {
            size_t key_n = strlen(a->key);
            if (token + key_n >= end || memcmp(data + token, a->key, key_n)) continue;
            size_t value = token + key_n;
            if (data[value] != ' ' && data[value] != '\t' && data[value] != '=') continue;
            while (value < end && (data[value] == ' ' || data[value] == '\t' || data[value] == '=')) ++value;
            size_t tail = value;
            while (tail < end && data[tail] != ';' && data[tail] != '"' &&
                   !(data[tail] == '/' && tail + 1 < end && data[tail + 1] == '/')) ++tail;
            size_t n = strlen(a->value), next_n = value + n + (*size - tail);
            char *next = malloc(next_n + 1);
            if (!next) break;
            memcpy(next, data, value);
            memcpy(next + value, a->value, n);
            memcpy(next + value + n, data + tail, *size - tail);
            next[next_n] = 0;
            end = value + n + (end - tail);
            free(*text); *text = next; *size = next_n;
            break;
        }
        at = end;
        while (at < *size && ((*text)[at] == '\r' || (*text)[at] == '\n')) ++at;
    }
}

static void log_menu_anchor_miss(const char *relative)
{
    static const char *const targets[] = {
        "Data/Scripts/menu/menu_options.s", "Data/Scripts/menu/menu_gui.s",
        "Data/Scripts/sounds/reverb.sndshader",
        "Data/Scripts/game/saveconfig.s", "Data/Scripts/g_config_vars.s",
        "Data/Scripts/g_vars.s", "interface/menu.cfg", "Data/Scripts/gfx/shots/ppsh.gfx",
        "Data/Scripts/game/shots.s", "Data/Scripts/game/ch_shots.s"
    };
    static unsigned warned;
    size_t n = strlen(relative);
    for (unsigned i = 0; i < sizeof targets / sizeof targets[0]; ++i) {
        size_t m = strlen(targets[i]);
        if (n < m || strcasecmp(relative + n - m, targets[i])) continue;
        unsigned bit = 1u << i;
        if (!(__atomic_fetch_or(&warned, bit, __ATOMIC_RELAXED) & bit))
            void_log("[cryo-menu] patch anchor missing or ambiguous: %s", relative);
        return;
    }
}

/* Called before CreateFile opens/truncates the real file. An anonymous view
 * accepts game config saves too, so forced values cannot leak into later boots.
 * Read the resolver, not fopen: loose files, mounted ZIP and OBB all work. */
int cryo_potato_file(const char *relative, int truncate, int append)
{
    int potato = launch_potato_on();
    int gauge_script = !strcasecmp(relative, "Data/Scripts/game/thermodynamic.s") ||
        !strcasecmp(relative, "Data/Scripts/description/weapon.cfg") ||
        !strcasecmp(relative, "Data/Scripts/game/indicator.s");
    int aspect_script = gauge_script || (void_cryo_aspect_fix_enabled() &&
        (!strcasecmp(relative, "Data/Scripts/gui/gui.cfg") ||
         !strcasecmp(relative, "Data/Scripts/menu/menu.s") ||
         !strcasecmp(relative, "Data/Scripts/menu/menu_saveload.s") ||
         !strcasecmp(relative, "Data/Scripts/menu/menu_options.s") ||
         !strcasecmp(relative, "Data/Scripts/menu/menu_credits.s") ||
         !strcasecmp(relative, "Data/Scripts/gui/video.cfg")));
    int config = !strcasecmp(relative, "config.cfg");
    const char *ext = strrchr(relative, '.');
    int init = !strcasecmp(relative, "Data/Scripts/init.cfg");
    int script = !strncasecmp(relative, "Data/Scripts/", 13) && ext &&
        (!strcasecmp(ext, ".cfg") || !strcasecmp(ext, ".s") || !strcasecmp(ext, ".gfx"));
    if (!config && !script) return -1;
    if (!potato && !aspect_script) return -1;
    if (script && (truncate || append)) return -1;
    size_t size = 0;
    extern uint8_t *void_files_read_game(const char *, size_t *);
    char *text = (char *)void_files_read_game(relative, &size);
    if (!text && config) { text = calloc(1, 1); size = 0; }
    if (!text || size > CRYO_FILE_CAP) { free(text); return -1; }
    char *terminated = realloc(text, size + 1);
    if (!terminated) { free(text); return -1; }
    text = terminated;
    text[size] = 0;
    /* Script aspect fixes are anonymous views; never write the game's file. */
    if (config) edit_assignments(&text, &size, potato_settings);
    else if (potato) potato_script(&text, &size);
    if (cryo_menu_patch(relative, &text, &size) < 0) log_menu_anchor_miss(relative);
    if (config) {
        struct assign migration[MENU_DEFAULTS];
        menu_defaults(migration);
        for (struct assign *a = migration; a->key; ++a)
            append_config_assignment(&text, &size, a->key, a->value, "\n");
    }
    if (aspect_script && aspect_script_edit(&text, &size, relative) < 0) {
        log_gauge_anchor_miss(relative);
        free(text);
        return -1;
    }
    if (config) {
        char ratio[32];
        const char *w = getenv("UT3_RENDER_WIDTH"), *h = getenv("UT3_RENDER_HEIGHT");
        const char *aspect = aspect_of(w ? atoi(w) : 0, h ? atoi(h) : 0, ratio, sizeof ratio);
        if (w && h && aspect) {
            struct assign presentation[] = {
                { "v.sx", w }, { "v.sy", h }, { "r.aspectratio", aspect },
                { "r.shadermodel", "4" }, { NULL, NULL }
            };
            edit_assignments(&text, &size, presentation);
        }
    }
    /* bionic tmpfile may require an unwritable /data/local/tmp. memfd is
     * anonymous, seekable, mmap-compatible and needs no storage permission. */
    int memory_fd = (int)syscall(SYS_memfd_create, "cryo-potato", 1u /* MFD_CLOEXEC */);
    FILE *view = memory_fd >= 0 ? fdopen(memory_fd, "w+b") : NULL;
    if (!view) { if (memory_fd >= 0) close(memory_fd); free(text); return -1; }
    int ok = 1;
    if (!truncate) {
        ok = fwrite(text, 1, size, view) == size;
        /* Also append missing keys and init.cfg's space-separated commands.
         * Last assignment wins in the game's script/config interpreter. */
        if (((config || init) && potato) && fputc('\n', view) == EOF) ok = 0;
        for (struct assign *a = potato_settings; (config || init) && potato && a->key; ++a)
            if (fprintf(view, "%s%s = %s\n", config ? "@" : "", a->key, a->value) < 0) ok = 0;
    }
    free(text);
    if (fflush(view)) ok = 0;
    if (!append && fseek(view, 0, SEEK_SET)) ok = 0;
    int fd = ok ? dup(fileno(view)) : -1;
    fclose(view);
    return fd;
}

/* Always-on script views: unlike potato settings these patches are composed
 * after resolver reads and are served equally for loose, ZIP and OBB scripts. */
int cryo_menu_script_file(const char *relative)
{
    if (!cryo_menu_patch_target(relative)) return -1;
    size_t size = 0;
    extern uint8_t *void_files_read_game(const char *, size_t *);
    char *text = (char *)void_files_read_game(relative, &size);
    if (!text || size > CRYO_FILE_CAP) { free(text); return -1; }
    char *terminated = (char *)realloc(text, size + 1);
    if (!terminated) { free(text); return -1; }
    text = terminated;
    text[size] = 0;
    int patched = cryo_menu_patch(relative, &text, &size);
    if (patched <= 0) {
        if (patched < 0) log_menu_anchor_miss(relative);
        free(text);
        return -1;
    }
    int memory_fd = (int)syscall(SYS_memfd_create, "cryo-menu", 1u /* MFD_CLOEXEC */);
    if (memory_fd < 0) { free(text); return -1; }
    size_t written = 0;
    while (written < size) {
        ssize_t n = write(memory_fd, text + written, size - written);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { close(memory_fd); free(text); return -1; }
        written += (size_t)n;
    }
    free(text);
    if (lseek(memory_fd, 0, SEEK_SET) < 0) { close(memory_fd); return -1; }
    return memory_fd;
}

void cryo_potato_log(void)
{
    const char *on = getenv("CRYO_POTATO");
    if (!on || strcmp(on, "1")) return;
    char keys[2048] = "";
    size_t used = 0, count = 0;
    for (struct assign *a = potato_settings; a->key; ++a, ++count)
        used += snprintf(keys + used, sizeof keys - used, "%s%s=%s", count ? ", " : "", a->key, a->value);
    void_log("POTATO: on (%zu settings forced: %s)", count, keys);
}
