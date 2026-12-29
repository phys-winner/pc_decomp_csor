/* Drives the shipped first-launch writer and the shipped keyboard, touch and
 * gamepad translation. Expected scan codes are the game's own bindings. */
#include <errno.h>
#include <jni.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef _WIN32
#include <direct.h>
#define setenv(key, value, overwrite) _putenv_s(key, value)
#define mkdir(path, mode) _mkdir(path)
#endif

void cryo_prepare_game_tree(const char *game);
void void_input_key(uint32_t vk, int down);
void void_input_keyboard_snapshot(uint8_t keys[256]);
void void_input_mouse_snapshot(int32_t *dx, int32_t *dy, int32_t *dz, uint8_t buttons[8]);
void void_input_touch(float x, float y, float dx, float dy, uint32_t held);
void void_input_cursor_visible(int shown);
int void_cryo_ui_point(float nx, float ny, float ui_w, float ui_h, float *out_x, float *out_y);
int void_cryo_menu_slot(uint32_t index, uint32_t count, uint32_t *addr);
void void_cryo_note_draws(unsigned draws);
jlong Java_org_cryostasis_port_GameActivity_nativeTouchContext(JNIEnv *env, jclass cls);
int cryo_test_log_has(const char *text);
void cryo_test_mode(int mode);
void cryo_test_advance_ms(unsigned ms);
static int mkdir_p(const char *path);
jboolean Java_org_cryostasis_port_GameActivity_nativeGamepad(JNIEnv *env, jclass cls,
    jboolean present, jint buttons, jint left_trigger, jint right_trigger,
    jint lx, jint ly, jint rx, jint ry);
jboolean Java_org_cryostasis_port_GameActivity_nativePhysicalMouse(JNIEnv *env, jclass cls,
    jint source, jint action, jint buttons, jfloat rel_x, jfloat rel_y, jfloat x, jfloat y,
    jfloat vscroll, jboolean pointer_ui);

/* Android MotionEvent values the activity forwards unchanged. */
enum {
    MOUSE_SOURCE = 0x00002002,
    MOUSE_RELATIVE = 0x00020004,
    ACTION_UP = 1,
    ACTION_MOVE = 2,
    ACTION_SCROLL = 8,
    BUTTON_PRIMARY = 1,
    BUTTON_SECONDARY = 2,
    BUTTON_BACK = 8,
    BUTTON_FORWARD = 16
};

static jboolean mouse_sample(int source, int action, int buttons, float rel_x, float rel_y,
                             float x, float y, float vscroll, int pointer_ui)
{
    return Java_org_cryostasis_port_GameActivity_nativePhysicalMouse(NULL, NULL, source, action, buttons,
        rel_x, rel_y, x, y, vscroll, pointer_ui ? JNI_TRUE : JNI_FALSE);
}

static int failed;

static void expect(int cond, const char *what)
{
    if (cond) {
        printf("PASS %s\n", what);
        return;
    }
    printf("FAIL %s\n", what);
    failed = 1;
}

static char *read_file(const char *path, size_t *size_out)
{
    FILE *f = fopen(path, "rb");
    long n;
    char *data;
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    n = ftell(f);
    if (n < 0) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    data = (char *)malloc((size_t)n + 1u);
    if (!data) { fclose(f); return NULL; }
    if (n && fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); fclose(f); return NULL; }
    fclose(f);
    data[n] = 0;
    if (size_out) *size_out = (size_t)n;
    return data;
}

static int write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    size_t n;
    if (!f) return 0;
    n = strlen(text);
    if (n && fwrite(text, 1, n, f) != n) { fclose(f); return 0; }
    return fclose(f) == 0;
}

/* Value of `@key = value` or `key = value` in the shipped writer's output. */
static int assignment(const char *text, const char *key, char *out, size_t out_n)
{
    size_t key_n = strlen(key);
    const char *p = text;
    while (*p) {
        const char *line = p, *end, *token;
        end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        token = line;
        while (token < end && (*token == ' ' || *token == '\t')) token++;
        if (token < end && *token == '@') token++;
        if ((size_t)(end - token) >= key_n && memcmp(token, key, key_n) == 0) {
            const char *after = token + key_n;
            const char *eq, *value, *value_end;
            if (after < end && *after != ' ' && *after != '\t' && *after != '=') {
                p = *end ? end + 1 : end;
                continue;
            }
            eq = after;
            while (eq < end && *eq != '=') eq++;
            if (eq >= end) { p = *end ? end + 1 : end; continue; }
            value = eq + 1;
            while (value < end && (*value == ' ' || *value == '\t')) value++;
            value_end = end;
            if (value_end > value && value_end[-1] == '\r') value_end--;
            if ((size_t)(value_end - value) >= out_n) return 0;
            memcpy(out, value, (size_t)(value_end - value));
            out[value_end - value] = 0;
            return 1;
        }
        p = *end ? end + 1 : end;
    }
    return 0;
}

static void expect_value(const char *text, const char *key, const char *want, const char *what)
{
    char got[64];
    int ok = assignment(text, key, got, sizeof got) && strcmp(got, want) == 0;
    if (!ok) printf("  %s is '%s', wanted '%s'\n", key, assignment(text, key, got, sizeof got) ? got : "(missing)", want);
    expect(ok, what);
}

static int replace_value(const char *path, const char *key, const char *value)
{
    size_t size = 0;
    char *text = read_file(path, &size);
    char *hit, *line_end, *eq, *value_at;
    size_t key_n, old_n, tail, next_n;
    char *next;
    FILE *f;
    if (!text) return 0;
    hit = strstr(text, key);
    if (!hit) { free(text); return 0; }
    line_end = strchr(hit, '\n');
    if (!line_end) line_end = text + size;
    eq = memchr(hit, '=', (size_t)(line_end - hit));
    if (!eq) { free(text); return 0; }
    value_at = eq + 1;
    while (value_at < line_end && (*value_at == ' ' || *value_at == '\t')) value_at++;
    old_n = (size_t)(line_end - value_at);
    if (old_n && line_end[-1] == '\r') old_n--;
    key_n = strlen(value);
    tail = size - (size_t)(value_at - text) - old_n;
    next_n = (size_t)(value_at - text) + key_n + tail;
    next = (char *)malloc(next_n + 1u);
    if (!next) { free(text); return 0; }
    memcpy(next, text, (size_t)(value_at - text));
    memcpy(next + (value_at - text), value, key_n);
    memcpy(next + (value_at - text) + key_n, value_at + old_n, tail);
    next[next_n] = 0;
    free(text);
    f = fopen(path, "wb");
    if (!f) { free(next); return 0; }
    if (fwrite(next, 1, next_n, f) != next_n) { fclose(f); free(next); return 0; }
    free(next);
    return fclose(f) == 0;
}

static const char *CONFIG =
    "@p.hardware = 1\n"
    "@p.fluids = 1\n"
    "@p.cloth = 1\n"
    "@v.sx = 1024\n"
    "@v.sy = 768\n"
    "@r.motionblur = 0\n"
    "@r.cameramotionblur = 1\n"
    "@r.shadermodel = 3\n"
    "@r.antialiasing = 1\n"
    "@r.aspectratio = 1.600000\n";

static int down_key(const uint8_t keys[256], uint8_t dik)
{
    return (keys[dik] & 0x80) != 0;
}

static void test_config(const char *root)
{
    char config[512], init[512], shells[512], marker[512], text_path[512];
    char *text;
    if (snprintf(config, sizeof config, "%s/config.cfg", root) >= (int)sizeof config) expect(0, "config path");
    if (snprintf(init, sizeof init, "%s/Data/Scripts/init.cfg", root) >= (int)sizeof init) expect(0, "init path");
    if (snprintf(shells, sizeof shells, "%s/Data/Scripts/gfx/shells.gfx", root) >= (int)sizeof shells) expect(0, "shells path");
    if (snprintf(marker, sizeof marker, "%s/.cryostasis-port", root) >= (int)sizeof marker) expect(0, "marker path");
    snprintf(text_path, sizeof text_path, "%s/Data/Scripts/gfx", root);
    expect(mkdir_p(text_path), "fixture directories");
    expect(write_file(config, CONFIG), "write config fixture");
    expect(write_file(init, "r.showlogos 1\nd.physics=1\n"), "write init fixture");
    expect(write_file(shells, "call gfx_wcirclesmall\n"), "write shells fixture");
    remove(marker);
    setenv("UT3_RENDER_WIDTH", "2340", 1);
    setenv("UT3_RENDER_HEIGHT", "1080", 1);
    cryo_prepare_game_tree(root);
    text = read_file(config, NULL);
    expect(text != NULL, "read config after first launch");
    if (text) {
        expect_value(text, "p.hardware", "0", "first launch PhysX hardware off");
        expect_value(text, "p.fluids", "0", "first launch PhysX fluids off");
        expect_value(text, "p.cloth", "0", "first launch PhysX cloth off");
        expect_value(text, "r.shadermodel", "4", "first launch shader model 4");
        expect_value(text, "r.antialiasing", "0", "first launch antialiasing off");
        expect_value(text, "r.cameramotionblur", "0", "first launch camera blur off");
        expect_value(text, "r.motionblur", "0", "first launch motion blur off");
        expect_value(text, "v.sx", "2340", "presentation width");
        expect_value(text, "v.sy", "1080", "presentation height");
        /* cryo_aspect.c applies the viewport ratio live. Since the wide-canvas
         * fix, startup only seeds this value when it is absent on disk. */
        expect_value(text, "r.aspectratio", "1.600000", "player's stored aspect kept on first launch");
        free(text);
    }
    text = read_file(init, NULL);
    expect(text && strstr(text, "r.showlogos 0") && !strstr(text, "r.showlogos 1"), "logos skipped");
    expect(text && strstr(text, "d.physics=1"), "engine physics left on");
    free(text);
    text = read_file(shells, NULL);
    expect(text && strstr(text, "gfx_wcircle_small") && !strstr(text, "gfx_wcirclesmall"), "shell gfx token");
    free(text);
    expect(read_file(marker, NULL) != NULL, "first-launch marker");

    expect(replace_value(config, "p.hardware", "1"), "player enables hardware");
    expect(replace_value(config, "p.fluids", "1"), "player enables fluids");
    expect(replace_value(config, "p.cloth", "1"), "player enables cloth");
    expect(replace_value(config, "r.antialiasing", "1"), "level tries to enable AA");
    expect(replace_value(config, "r.cameramotionblur", "8"), "level tries to enable camera blur");
    setenv("UT3_RENDER_WIDTH", "1920", 1);
    setenv("UT3_RENDER_HEIGHT", "1080", 1);
    cryo_prepare_game_tree(root);
    text = read_file(config, NULL);
    expect(text != NULL, "read config after second launch");
    if (text) {
        expect_value(text, "p.hardware", "1", "player PhysX hardware kept");
        expect_value(text, "p.fluids", "1", "player PhysX fluids kept");
        expect_value(text, "p.cloth", "1", "player PhysX cloth kept");
        expect_value(text, "r.shadermodel", "4", "shader model stays 4");
        expect_value(text, "r.antialiasing", "0", "antialiasing forced off again");
        expect_value(text, "r.cameramotionblur", "0", "camera blur forced off again");
        expect_value(text, "r.motionblur", "0", "motion blur stays off");
        expect_value(text, "v.sx", "1920", "presentation width follows the screen");
        expect_value(text, "v.sy", "1080", "presentation height follows the screen");
        expect_value(text, "r.aspectratio", "1.600000", "player's stored aspect kept on resolution change");
        free(text);
    }
    expect(write_file(config, "@v.sx = 0\n@v.sy = 0\n"), "config without aspect");
    cryo_prepare_game_tree(root);
    text = read_file(config, NULL);
    expect(text != NULL, "read newly seeded aspect");
    if (text) {
        expect_value(text, "r.aspectratio", "1.777778", "seed missing aspect for 16:9");
        free(text);
    }
    cryo_prepare_game_tree("C:\\Games\\Cryostasis-port-test");
    expect(cryo_test_log_has("not patching the Windows install"), "windows install path refused");
}

/* mkdir -p for the two fixture directories. */
static int mkdir_p(const char *path)
{
    char tmp[512];
    size_t i, n;
    if (snprintf(tmp, sizeof tmp, "%s", path) >= (int)sizeof tmp) return 0;
    n = strlen(tmp);
    for (i = 1; i < n; ++i) {
        if (tmp[i] != '/') continue;
        tmp[i] = 0;
        if (mkdir(tmp, 0775) != 0 && errno != EEXIST) { tmp[i] = '/'; return 0; }
        tmp[i] = '/';
    }
    return mkdir(tmp, 0775) == 0 || errno == EEXIST;
}

static void test_keyboard(void)
{
    uint8_t keys[256];
    int32_t dx, dy, dz;
    uint8_t buttons[8];
    void_input_key('W', 1);
    void_input_key('A', 1);
    void_input_key('S', 1);
    void_input_key('D', 1);
    void_input_key(0x20, 1);
    void_input_key(0xA2, 1);
    void_input_key(0xA0, 1);
    void_input_key('R', 1);
    void_input_key('F', 1);
    void_input_key(0x1B, 1);
    void_input_key(0x74, 1);
    void_input_key('1', 1);
    expect(mouse_sample(MOUSE_RELATIVE, ACTION_MOVE, BUTTON_PRIMARY | BUTTON_SECONDARY, 0, 0, 0, 0, 0, 0) == JNI_TRUE,
           "mouse sample reaches the mapper");
    void_input_keyboard_snapshot(keys);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(down_key(keys, 0x11) && down_key(keys, 0x1E) && down_key(keys, 0x1F) && down_key(keys, 0x20),
           "keyboard WASD");
    expect(down_key(keys, 0x39), "keyboard jump");
    expect(down_key(keys, 0x1D), "keyboard crouch");
    expect(down_key(keys, 0x2A), "keyboard sprint");
    expect(down_key(keys, 0x13), "keyboard reload");
    expect(down_key(keys, 0x21), "keyboard flashlight");
    expect(down_key(keys, 0x01), "keyboard pause");
    expect(down_key(keys, 0x3F), "keyboard quicksave");
    expect(down_key(keys, 0x02), "keyboard weapon 1");
    expect((buttons[0] & 0x80) && (buttons[1] & 0x80), "mouse fire and aim");
    void_input_key('W', 0);
    void_input_key('A', 0);
    void_input_key('S', 0);
    void_input_key('D', 0);
    void_input_key(0x20, 0);
    void_input_key(0xA2, 0);
    void_input_key(0xA0, 0);
    void_input_key('R', 0);
    void_input_key('F', 0);
    void_input_key(0x1B, 0);
    void_input_key(0x74, 0);
    void_input_key('1', 0);
    expect(mouse_sample(MOUSE_RELATIVE, ACTION_UP, 0, 0, 0, 0, 0, 0, 0) == JNI_TRUE,
           "mouse release reaches the mapper");
    void_input_keyboard_snapshot(keys);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(!down_key(keys, 0x11) && !(buttons[0] & 0x80) && !(buttons[1] & 0x80), "keyboard and mouse release");
}

static void test_physical_mouse(void)
{
    int32_t dx = 0, dy = 0, dz = 0;
    uint8_t buttons[8];
    mouse_sample(0, 0, 0, 0, 0, 0, 0, 0, 0);
    expect(mouse_sample(0x00001002, ACTION_MOVE, BUTTON_PRIMARY, 0, 0, 12, -4, 0, 0) == JNI_FALSE,
           "a finger is not a mouse");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(!(buttons[0] & 0x80) && dx == 0 && dy == 0, "a finger leaves the mouse alone");

    expect(mouse_sample(MOUSE_RELATIVE, ACTION_MOVE, BUTTON_PRIMARY | BUTTON_SECONDARY, 0, 0, 18, -7, 0, 0) == JNI_TRUE,
           "relative mouse sample");
    expect(mouse_sample(MOUSE_RELATIVE, ACTION_SCROLL, BUTTON_PRIMARY | BUTTON_SECONDARY, 0, 0, 0, 0, 1, 0) == JNI_TRUE,
           "mouse wheel sample");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dx == 18 && dy == -7, "relative mouse look");
    expect((buttons[0] & 0x80) && (buttons[1] & 0x80), "mouse fire and aim from the mapper");
    expect(dz == 120, "mouse wheel next");

    expect(mouse_sample(MOUSE_SOURCE, ACTION_MOVE, BUTTON_PRIMARY, 4.5f, -2.f, 800, 400, 0, 0) == JNI_TRUE,
           "relative-axis sample");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dx == 4 && dy == -2, "relative axes become look");
    mouse_sample(0, 0, 0, 0, 0, 0, 0, 0, 0);
    expect(mouse_sample(MOUSE_SOURCE, ACTION_MOVE, BUTTON_PRIMARY, 0.6f, 0, 800, 400, 0, 0) == JNI_TRUE,
           "fractional axis");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dx == 0, "a fraction of a count waits");
    expect(mouse_sample(MOUSE_SOURCE, ACTION_MOVE, BUTTON_PRIMARY, 0.6f, 0, 800, 400, 0, 0) == JNI_TRUE,
           "second fractional axis");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dx == 1, "fractions add to one look count");

    expect(mouse_sample(MOUSE_SOURCE, ACTION_MOVE, BUTTON_SECONDARY, 0, 0, 100, 50, 0, 0) == JNI_TRUE,
           "absolute mouse anchors");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dx == 0 && dy == 0 && (buttons[1] & 0x80) && !(buttons[0] & 0x80), "absolute anchor is not a look jump");
    expect(mouse_sample(MOUSE_SOURCE, ACTION_MOVE, BUTTON_SECONDARY, 0, 0, 130, 40, 0, 0) == JNI_TRUE,
           "absolute mouse moves");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dx == 30 && dy == -10, "absolute mouse deltas look");

    expect(mouse_sample(MOUSE_SOURCE, ACTION_MOVE, BUTTON_PRIMARY, 0, 0, 900, 700, 0, 1) == JNI_TRUE,
           "menu mouse sample");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dx == 0 && dy == 0 && (buttons[0] & 0x80), "menu mouse clicks without a look jump");
    expect(mouse_sample(MOUSE_SOURCE, ACTION_MOVE, BUTTON_PRIMARY, 25, -10, 925, 690, 0, 1) == JNI_TRUE,
           "menu mouse sample with axes");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dx == 0 && dy == 0, "menu mouse axes do not add to the absolute point");

    expect(mouse_sample(MOUSE_RELATIVE, ACTION_SCROLL, 0, 0, 0, 0, 0, -1, 0) == JNI_TRUE,
           "mouse wheel back");
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dz == -120 && !(buttons[0] & 0x80) && !(buttons[1] & 0x80), "mouse wheel previous and release");
    uint8_t keys[256];
    mouse_sample(MOUSE_SOURCE, ACTION_MOVE, BUTTON_BACK | BUTTON_FORWARD, 0, 0, 0, 0, 0, 1);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    void_input_keyboard_snapshot(keys);
    expect(buttons[3] && buttons[4] && down_key(keys, 0x64) && down_key(keys, 0x65),
           "mouse side buttons reach DI and F13/F14 on the binding page");
    mouse_sample(MOUSE_RELATIVE, ACTION_MOVE, BUTTON_FORWARD, 0, 0, 0, 0, 0, 0);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    void_input_keyboard_snapshot(keys);
    expect(!buttons[3] && buttons[4] && !down_key(keys, 0x64) && down_key(keys, 0x65),
           "side buttons release independently");
    mouse_sample(0, 0, 0, 0, 0, 0, 0, 0, 0);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    void_input_keyboard_snapshot(keys);
    expect(!buttons[4] && !down_key(keys, 0x65), "mouse disconnect releases side button and binding");
}

static void test_touch(void)
{
    uint8_t keys[256];
    int32_t dx, dy, dz;
    uint8_t buttons[8];
    uint32_t held = 1u | 2u | 4u | 8u | 16u | 128u | 256u | (1u << 13) | (1u << 23) | (1u << 24);
    void_input_touch(0, 0, 0, 0, held);
    void_input_keyboard_snapshot(keys);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect((buttons[0] & 0x80) && (buttons[1] & 0x80), "touch fire and aim/use");
    expect(down_key(keys, 0x39), "touch jump");
    expect(down_key(keys, 0x1D), "touch crouch");
    expect(down_key(keys, 0x2A), "touch sprint");
    expect(down_key(keys, 0x01), "touch pause");
    expect(down_key(keys, 0x3F), "touch quicksave");
    expect(down_key(keys, 0x02), "touch weapon 1");
    expect(down_key(keys, 0x13), "touch reload");
    expect(down_key(keys, 0x21), "touch flashlight");
    void_input_touch(0, 0, 0, 0, 0);
    void_input_keyboard_snapshot(keys);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(!down_key(keys, 0x39) && !(buttons[0] & 0x80), "touch buttons release");
}

static void test_gamepad(void)
{
    uint8_t keys[256];
    int32_t dx = 0, dy = 0, dz = 0;
    uint8_t buttons[8] = {0};
    uint32_t pad = 0x0001u | 0x0002u | 0x0004u | 0x0008u | 0x0010u | 0x0020u | 0x0040u
        | 0x0200u | 0x1000u | 0x2000u | 0x4000u | 0x8000u;
    expect(Java_org_cryostasis_port_GameActivity_nativeGamepad(NULL, NULL, 1, (jint)pad, 200, 200,
        -20000, 20000, 32767, 32767) == JNI_TRUE, "gamepad present");
    void_input_keyboard_snapshot(keys);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(down_key(keys, 0x11), "gamepad forward");
    expect(down_key(keys, 0x1E), "gamepad left");
    expect(down_key(keys, 0xC8) && down_key(keys, 0xD0) && down_key(keys, 0xCB) && down_key(keys, 0xCD),
           "gamepad d-pad");
    expect(down_key(keys, 0x01), "gamepad pause");
    expect(down_key(keys, 0x3F), "gamepad quicksave");
    expect(down_key(keys, 0x2A), "gamepad sprint");
    expect(down_key(keys, 0x39), "gamepad jump");
    expect(down_key(keys, 0x1D), "gamepad crouch");
    expect(down_key(keys, 0x13), "gamepad reload");
    expect(down_key(keys, 0x21), "gamepad flashlight");
    expect((buttons[0] & 0x80) && (buttons[1] & 0x80), "gamepad fire and aim");
    expect(dz == 120, "gamepad next weapon");
    cryo_test_advance_ms(40);
    void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
    expect(dx == 58, "gamepad look yaw");
    expect(dy == -22, "gamepad look pitch");
    expect(Java_org_cryostasis_port_GameActivity_nativeGamepad(NULL, NULL, 0, 0, 0, 0, 0, 0, 0, 0) == JNI_TRUE,
           "gamepad disconnect");
    void_input_keyboard_snapshot(keys);
    expect(!down_key(keys, 0x11) && !down_key(keys, 0x39), "gamepad release");
}

static void test_menu_cursor(void)
{
    float x = -1.f, y = -1.f;
    expect(void_cryo_ui_point(0.25f, 0.5f, 1024.f, 768.f, &x, &y), "ui point accepts a menu tap");
    expect(x == 256.f && y == 384.f, "ui point maps into 1024x768");
    expect(!void_cryo_ui_point(-0.01f, 0.5f, 1024.f, 768.f, &x, &y), "ui point rejects outside");
    expect(x == 256.f && y == 384.f, "rejected tap leaves the point");
    expect(!void_cryo_ui_point(0.5f, 0.5f, 8.f, 768.f, &x, &y), "ui point rejects a tiny space");
    uint32_t slot = 0;
    expect(void_cryo_menu_slot(3, 16, &slot) && slot == 0x87E1998u + 12u, "menu slot address");
    expect(!void_cryo_menu_slot(16, 16, &slot), "menu slot rejects past the count");
    expect(slot == 0x87E1998u + 12u, "rejected slot leaves the address");
    expect(!void_cryo_menu_slot(0, 0x1001u, &slot), "menu slot rejects a huge table");
    cryo_test_mode(3);
    void_input_cursor_visible(0);
    expect((Java_org_cryostasis_port_GameActivity_nativeTouchContext(NULL, NULL) & 3) == 3,
           "hidden cursor stays pointer UI");
    void_input_touch(0, 0, 0, 0, 1);
    {
        int32_t dx = 0, dy = 0, dz = 0;
        uint8_t buttons[8];
        void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
        expect(!(buttons[0] & 0x80), "menu click waits for mouse_pos");
        void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
        expect(!(buttons[0] & 0x80), "menu click waits a second poll");
        void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
        expect(buttons[0] & 0x80, "menu click edges after the point is published");
    }
    void_input_touch(0, 0, 0, 0, 0);
    {
        int32_t dx = 0, dy = 0, dz = 0;
        uint8_t buttons[8];
        void_input_mouse_snapshot(&dx, &dy, &dz, buttons);
        expect(!(buttons[0] & 0x80), "menu click release");
    }
    for (int i = 0; i < 30; ++i) void_cryo_note_draws(200);
    expect((Java_org_cryostasis_port_GameActivity_nativeTouchContext(NULL, NULL) & 3) == 3,
           "draw count cannot enter play");
    cryo_test_mode(2);
    expect((Java_org_cryostasis_port_GameActivity_nativeTouchContext(NULL, NULL) & 3) == 2,
           "level-ready publishes gameplay");
    void_input_cursor_visible(0);
    expect((Java_org_cryostasis_port_GameActivity_nativeTouchContext(NULL, NULL) & 3) == 2,
           "ShowCursor does not leave a level");
    for (int i = 0; i < 24; ++i) void_cryo_note_draws(46);
    expect((Java_org_cryostasis_port_GameActivity_nativeTouchContext(NULL, NULL) & 3) == 2,
           "draw count cannot leave play");
    cryo_test_mode(3);
    expect((Java_org_cryostasis_port_GameActivity_nativeTouchContext(NULL, NULL) & 3) == 3,
           "the menu publishes pointer UI again");
}

int main(int argc, char **argv)
{
    const char *root = argc > 1 ? argv[1] : "/data/local/tmp/cryo-host-fixture";
    printf("host input config test\n");
    test_config(root);
    cryo_test_mode(2);
    test_keyboard();
    test_physical_mouse();
    test_touch();
    test_gamepad();
    test_menu_cursor();
    printf(failed ? "FAILED\n" : "OK\n");
    return failed ? 1 : 0;
}
