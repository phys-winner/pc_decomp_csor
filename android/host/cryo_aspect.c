/* Live viewport aspect and projection adjustments for the wide-canvas fix. */
#include "host.h"
#include "cryo_aspect.h"
#include "cryo_port_options.h"
#include "cryo_canvas.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define VM_WEAPON_LIFT 0.7f   /* of (size - 1); 1 keeps the lower edge of the screen in place */
#define VM_AMMO_SIZE 1.f
#define VM_AMMO_X .37f
#define VM_AMMO_Y 1.48f

int void_cryo_aspect_fix_enabled(void)
{
    static int enabled = -1;
    int value = __atomic_load_n(&enabled, __ATOMIC_RELAXED);
    if (value < 0) {
        const char *setting = getenv("CRYO_ASPECT_FIX");
        int parsed = !setting || strcmp(setting, "0") != 0;
        int expected = -1;
        __atomic_compare_exchange_n(&enabled, &expected, parsed, 0,
                                    __ATOMIC_RELAXED, __ATOMIC_RELAXED);
        value = __atomic_load_n(&enabled, __ATOMIC_RELAXED);
    }
    return value;
}

static int viewport_size(int *width, int *height)
{
    float max_x, max_y;
    if (void_vm_readable(0x006D6A98u, 4) && void_vm_readable(0x006D6A9Cu, 4)) {
        memcpy(&max_x, GPTR(0x006D6A98u), 4);
        memcpy(&max_y, GPTR(0x006D6A9Cu), 4);
        if (isfinite(max_x) && isfinite(max_y) && max_x >= 63.f && max_y >= 63.f &&
            max_x < 8192.f && max_y < 8192.f) {
            *width = (int)(max_x + 1.f);
            *height = (int)(max_y + 1.f);
            if (*width > 0 && *height > 0) return 1;
        }
    }
    uint32_t object = void_vm_readable(0x006DC890u, 4) ? MEM32(0x006DC890u) : 0;
    if (object && void_vm_readable(object + 0x1Cu, 8)) {
        uint32_t w = MEM32(object + 0x1Cu), h = MEM32(object + 0x20u);
        if (w && h && w <= 8192 && h <= 8192) {
            *width = (int)w;
            *height = (int)h;
            return 1;
        }
    }
    const char *w = getenv("UT3_RENDER_WIDTH"), *h = getenv("UT3_RENDER_HEIGHT");
    int iw = w ? atoi(w) : 0, ih = h ? atoi(h) : 0;
    if (iw > 0 && ih > 0 && iw <= 8192 && ih <= 8192) {
        *width = iw;
        *height = ih;
        return 1;
    }
    return 0;
}

static int engine_surface_size(int *width, int *height);

static void default_dimensions(int *width, int *height)
{
    static int unknown_logged;
    int w = 0, h = 0;
    if (!viewport_size(&w, &h)) {
        w = 1024;
        h = 768;
        if (!__atomic_exchange_n(&unknown_logged, 1, __ATOMIC_RELAXED))
            void_log("[aspect] viewport unknown; using 1024x768 fallback");
    }
    if (width) *width = w;
    if (height) *height = h;
}

void void_cryo_canvas_dimensions(int *width, int *height)
{
    default_dimensions(width, height);
}

void void_cryo_input_dimensions(int *width, int *height)
{
    int w, h;
    if (engine_surface_size(&w, &h)) {
        if (width) *width = w;
        if (height) *height = h;
    } else {
        default_dimensions(width, height);
    }
}

static float current_aspect(void)
{
    int width, height;
    void_cryo_canvas_dimensions(&width, &height);
    return height > 0 ? (float)width / (float)height : 4.f / 3.f;
}

static void set_world_aspect(float aspect)
{
    /* The engine's cvar is an input, not the source of the render aspect. */
    uint32_t index = void_vm_readable(0x00877DEC4u, 4) ? MEM32(0x00877DEC4u) : UINT32_MAX;
    uint32_t count = void_vm_readable(0x0087E5998u, 4) ? MEM32(0x0087E5998u) : 0;
    uint32_t slot = index < count && count <= 4096 ? 0x0087E1998u + index * 4u : 0;
    if (slot && void_vm_writable(slot, 4)) memcpy(GPTR(slot), &aspect, 4);
}

/* Player field of view: the option adds degrees to the game's 80. As a ratio of
 * tangents it keeps the strength of the zoom and of camera effects. */
static float player_fov_ratio(void)
{
    static const char *env;
    static int asked;
    static float last, ratio = 1.f; /* guest render thread only */
    if (!asked) { env = getenv("CRYO_FOV"); asked = 1; }
    float add = env && *env ? strtof(env, NULL) : cryo_port_option(CRYO_OPTION_FOV);
    if (!isfinite(add)) add = 0.f;
    if (add < -20.f) add = -20.f;
    if (add > 40.f) add = 40.f;
    if (add != last) {
        const float rad = 3.14159265f / 360.f;
        last = add;
        ratio = add == 0.f ? 1.f : tanf((80.f + add) * rad) / tanf(80.f * rad);
        void_log("[fov] player %+.0f degrees, ratio %.4f", add, ratio);
    }
    return ratio;
}

static void widen_world_angle(float aspect)
{
    if (!void_vm_writable(0x006D6A5Cu, 4)) return;
    float angle, ratio = player_fov_ratio();
    memcpy(&angle, GPTR(0x006D6A5Cu), 4);
    if (!isfinite(angle) || angle <= 0.01f || angle >= 3.14159265f) return;
    float adjusted = angle;
    if (ratio != 1.f) adjusted = 2.f * atanf(tanf(adjusted * 0.5f) * ratio);
    if (aspect > 16.f / 9.f && isfinite(aspect))
        adjusted = cryo_aspect_widen_world_fov(adjusted, aspect);
    if (adjusted != angle && isfinite(adjusted) && adjusted < 3.14159265f)
        memcpy(GPTR(0x006D6A5Cu), &adjusted, 4);
}

void void_cryo_aspect_world(void)
{
    if (!void_cryo_aspect_fix_enabled()) return;
    float aspect = current_aspect();
    set_world_aspect(aspect);
    widen_world_angle(aspect);
}

void void_cryo_aspect_world_final(void)
{
    if (void_cryo_aspect_fix_enabled()) widen_world_angle(current_aspect());
}

/* First-person models. The engine calls the script procedure ctype_Weapon.RenderParams
 * before the projection of every such model; it copies the model's row of the WeaponGUI
 * arrays to globals, and vm_type() finds the row again (types from description/characters.cfg).
 * Weapon: scaled by the option and lifted, because scaling about the middle of the screen
 * alone lets it sink out of the picture. Ammo model: moved to the top right corner.
 * The shift is an off-centre term of the projection, exact in screen units (-1..1). */
static float vm_shift[2], vm_scale[2];
static int vm_ammo;
#define VM_HEATER_AMMO_Y .75f

static int vm_is_weapon(int type)
{
    return (type >= 192 && type <= 200) || type == 203 || type == 207 || type == 213 ||
           type == 222 || type == 224 || type == 228 || type == 232;
}

/* Development only: CRYO_VM_TUNE names a file with "size lift ammo_size ammo_x ammo_y", read again every 64 models. */
static float vm_value[5] = { 0.f, VM_WEAPON_LIFT, VM_AMMO_SIZE, VM_AMMO_X, VM_AMMO_Y };

static void vm_tune(void)
{
    static const char *path;
    static unsigned calls;
    if (!calls) path = getenv("CRYO_VM_TUNE");
    if ((calls++ & 63u) || !path || !*path) return;
    FILE *f = fopen(path, "r");
    float v[5];
    if (!f) return;
    if (fscanf(f, "%f %f %f %f %f", v, v + 1, v + 2, v + 3, v + 4) == 5) memcpy(vm_value, v, sizeof v);
    fclose(f);
}

static float weapon_size_option(void)
{
    static const char *env;
    static int asked;
    if (!asked) { env = getenv("CRYO_WEAPON_SIZE"); asked = 1; }
    float size = env && *env ? strtof(env, NULL) : cryo_port_option(CRYO_OPTION_WEAPON_SIZE);
    return !isfinite(size) || size < 50.f || size > 250.f ? 1.3f : size / 100.f;
}

/* 0 = not aiming, 1 = fully zoomed: the sights must return to the middle of the screen. */
static float vm_aiming(void)
{
    static int zoom_index = -1, full_index = -1;
    float zoom, full;
    if (!void_cryo_script_float("zoom_power", &zoom_index, &zoom) || !(zoom > 1.f)) return 0.f;
    if (!void_cryo_script_float("wp_zoom_power", &full_index, &full) || !(full > 1.01f)) return 1.f;
    float t = (zoom - 1.f) / (full - 1.f);
    return t < 1.f ? t : 1.f;
}

/* Character type of the model that is about to be drawn, 0 = unknown. RenderParams' own argument is a
 * local, and locals are not in the engine's table. Models with equal rows (Mosin and its bayonet version,
 * Walther and the flare gun, both PPSh, valve and bare hands of that level) are treated alike. */
#define VM_TYPES 54
#define VM_KEYS 7
static int vm_type(void)
{
    static const char *const now_name[VM_KEYS] = { "wp_movex", "wp_movey", "wp_movez", "r.fovweapon", "wp_alpha", "wp_beta", "wp_gamma" };
    static const char *const row_name[VM_KEYS] = { "weapongui.shift.x0", "weapongui.shift.y0", "weapongui.shift.z0", "weapongui.fov0",
                                                   "weapongui.alpha0", "weapongui.beta0", "weapongui.gamma0" };
    static int now_index[VM_KEYS] = { -1, -1, -1, -1, -1, -1, -1 }, row_index[VM_KEYS] = { -1, -1, -1, -1, -1, -1, -1 };
    unsigned char differs[VM_TYPES] = { 0 };
    for (int k = 0; k < VM_KEYS; ++k) {
        float now, row[VM_TYPES];
        if (!void_cryo_script_float(now_name[k], &now_index[k], &now) ||
            !void_cryo_script_array(row_name[k], &row_index[k], VM_TYPES, row)) return 0;
        for (int i = 0; i < VM_TYPES; ++i) differs[i] |= row[i] != now;
    }
    for (int i = 0; i < VM_TYPES; ++i) if (!differs[i]) return 192 + i;
    return 0;
}

static void viewmodel_adjust(float *y_scale)
{
    static unsigned seen[8];
    vm_shift[0] = vm_shift[1] = 0.f;
    int type = vm_type();
    vm_ammo = type >= 233;
    vm_tune();
    if (!(__atomic_fetch_or(&seen[type >> 5], 1u << (type & 31), __ATOMIC_RELAXED) & (1u << (type & 31))))
        void_log("[viewmodel] type %d y_scale %.3f", type, *y_scale);
    if (vm_is_weapon(type)) {
        float full = vm_value[0] > 0.f ? vm_value[0] : weapon_size_option();
        float size = 1.f + (full - 1.f) * (1.f - vm_aiming());
        *y_scale *= size;
        vm_shift[1] = (size - 1.f) * vm_value[1];
    } else if (type >= 233) {
        *y_scale *= vm_value[2];
        vm_shift[0] = vm_value[3];
        /* The two counter models of the heater (icicles in the weapon and in the bag) sit near the middle of the
         * screen, the others 0.53 lower: with the common shift they were above the picture. The rest of the shift
         * makes room for the rows of spare icicles above them. */
        vm_shift[1] = vm_value[4] - (type == 244 || type == 245 ? VM_HEATER_AMMO_Y : 0.f);
    }
}

void void_cryo_aspect_viewmodel(void)
{
    int width, height;
    float y_scale;
    if (!void_vm_writable(0x006D6A6Cu, 4) || !void_vm_writable(0x006D6A68u, 4)) return;
    memcpy(&y_scale, GPTR(0x006D6A6Cu), 4);
    viewmodel_adjust(&y_scale);
    if (!isfinite(y_scale)) return;
    void_cryo_canvas_dimensions(&width, &height);
    float aspect = void_cryo_aspect_fix_enabled() && width > 0 && height > 0
        ? (float)width / (float)height : 4.f / 3.f;
    float x_scale = cryo_aspect_viewmodel_xscale(y_scale, aspect);
    memcpy(GPTR(0x006D6A6Cu), &y_scale, 4);
    if (isfinite(x_scale)) memcpy(GPTR(0x006D6A68u), &x_scale, 4);
    memcpy(&vm_scale[0], GPTR(0x006D6A68u), 4);
    vm_scale[1] = y_scale;
}

/* Off-centre term for the projection with the scales now at 0x6D6A68. The world's projection takes the same way as the
 * models' ones and is told apart by its scales. The memo in android/native/matrix_memo.c has the term in its key. */
void void_cryo_viewmodel_shift(float shift[2])
{
    int ours = !memcmp(GPTR(0x006D6A68u), vm_scale, sizeof vm_scale);
    shift[0] = ours ? vm_shift[0] : 0.f;
    shift[1] = ours ? vm_shift[1] : 0.f;
}

/* 1 while the projection now set belongs to a model of the ammo counter. */
int void_cryo_viewmodel_is_ammo(void)
{
    return vm_ammo && !memcmp(GPTR(0x006D6A68u), vm_scale, sizeof vm_scale);
}

/* End of sub_494B90, which every projection goes through. Row vectors, w = z + 1:
 * the same term in the z row and in the last row moves the picture by exactly that much. */
void void_cryo_viewmodel_matrix(void)
{
    float shift[2];
    if (!void_vm_writable(0x00B85D68u, 64)) return;
    void_cryo_viewmodel_shift(shift);
    memcpy(GPTR(0x00B85D88u), shift, sizeof shift);
    memcpy(GPTR(0x00B85D98u), shift, sizeof shift);
}

static int engine_surface_size(int *width, int *height)
{
    uint32_t object = void_vm_readable(0x006DC890u, 4) ? MEM32(0x006DC890u) : 0;
    if (!object || !void_vm_readable(object + 0x1Cu, 8)) return 0;
    uint32_t w = MEM32(object + 0x1Cu), h = MEM32(object + 0x20u);
    if (w < 64 || h < 64 || w > 8192 || h > 8192) return 0;
    *width = (int)w;
    *height = (int)h;
    return 1;
}

float void_cryo_aspect_map_2d_output(float pixel, int horizontal, int kind)
{
    if (!void_cryo_aspect_fix_enabled() || kind == CRYO_CANVAS_FULL_EXTENT) return pixel;
    int width, height, source_width, source_height;
    void_cryo_input_dimensions(&width, &height);
    source_width = width;
    source_height = height;
    cryo_canvas_transform t;
    if (!cryo_canvas_init(&t, (float)width, (float)height, 1024.f, 768.f)) return pixel;
    return cryo_canvas_map_engine_output(&t, pixel,
        (float)(horizontal ? source_width : source_height), horizontal,
        kind == CRYO_CANVAS_LENGTH ? CRYO_CANVAS_LENGTH : CRYO_CANVAS_COORDINATE);
}
