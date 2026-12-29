/* QA console bridge. The game's console submit is sub_00403567 (jmp sub_005A7B80):
 * cdecl (char *line, int flag). Callers in the exe pass flag 0 and lines such as
 * "map_loaded=0" and "c.dx 0" (cryostasis.exe VA 0x689294 / 0x689FE4). The guest
 * main-thread PeekMessageA boundary drains the queue between frames. */
#include "host.h"
#include "cryo_aspect.h"
#include "input.h"
#include "cryo_loadstat.h"
#include "cryo_fps_row.h"
#include "cryo_menu_patch.h"
#include "cryo_port_options.h"
#include "cryo_menu_scroll.h"
#include "gyro_camera.h"

#include <jni.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <strings.h>

#define CRYO_QA_SLOTS 24
#define CRYO_QA_LINE 192

static pthread_mutex_t qa_lock = PTHREAD_MUTEX_INITIALIZER;
static char qa_lines[CRYO_QA_SLOTS][CRYO_QA_LINE];
static int qa_head, qa_count;
static int qa_busy;
static int qa_god_on;
static uint64_t qa_god_last;
static char qa_god_procedure[64];
static int qa_script_index = -1, gain_script_index = -1, menu_script_index = -1;
static uint64_t settings_poll_at;
static int qa_menu_enabled, host_settings_ready;
static float host_qa_value, host_gain_value;
static int haze_script_index = -1, host_haze_ready, host_haze_value = 1;
static int light_half_script_index = -1, host_light_half_ready, host_light_half_value = 1;
static uint32_t host_gauge_y_bits = UINT32_C(0x42ad6666);
static int gauge_script_index = -1;
typedef struct { const char *name; int index; uint32_t bits; float min, max; } menu_float_t;
static menu_float_t gyro_options[] = {
    { "port_gyro_enabled", -1, 0, 0.0f, 1.0f },
    { "port_gyro_mode", -1, 0, 0.0f, 2.0f },
    { "port_gyro_sensitivity", -1, UINT32_C(0x3f800000), 0.1f, 5.0f }
};
static int host_gyro_ready, host_gyro_java_seeded, host_gyro_script_seeded, host_gyro_available;
static int gyro_movie_mode_index = -1, gyro_joystick_deadzone_index = -1, gyro_zoom_power_index = -1,
    gyro_mouse_speed_index = -1, gyro_max_mouse_speed_index = -1;
static int host_gyro_cinematic;
static uint32_t host_gyro_yaw_scale_bits = UINT32_C(0x3f800000);
static uint32_t host_gyro_pitch_scale_bits = UINT32_C(0x3f800000);
static menu_float_t touch_options[] = {
    { "port_touch_sensitivity", -1, UINT32_C(0x3e6147ae), 0.04f, 3.0f },
    { "port_touch_invert_y", -1, 0, 0.0f, 1.0f },
    { "port_touch_scale", -1, UINT32_C(0x3f800000), 0.65f, 1.6f },
    { "port_touch_opacity", -1, UINT32_C(0x3f000000), 0.2f, 1.0f },
    { "port_touch_show", -1, UINT32_C(0x3f800000), 0.0f, 1.0f },
    { "port_weapon_gesture", -1, UINT32_C(0x40000000), 0.0f, 2.0f },
    { "port_stick_sprint", -1, 0, 0.0f, 1.0f },
    { "port_idle_fade", -1, UINT32_C(0x3f800000), 0.0f, 1.0f },
    /* From here on in the order of enum cryo_port_option. */
    { "port_fov", -1, 0, -10.0f, 20.0f },
    { "port_weapon_size", -1, UINT32_C(0x43020000), 100.0f, 160.0f },
    { "port_ice", -1, UINT32_C(0x42c80000), 0.0f, 100.0f },
    { "port_ammo_counter", -1, 0, 0.0f, 1.0f },
    { "port_ui_full", -1, UINT32_C(0x3f800000), 0.0f, 1.0f },
    { "port_gamma", -1, UINT32_C(0x3f800000), 0.0f, 1.0f },
    { "port_aim_tap", -1, UINT32_C(0x3f800000), 0.0f, 1.0f },
    { "port_gamepad_speed", -1, UINT32_C(0x42c80000), 25.0f, 250.0f },
    { "port_aim_assist", -1, 0, 0.0f, 1.0f }
};
static const char *touch_preference_names[] = { "touchSensitivity", "touchInvertY", "touchScale", "touchOpacity",
    "touchEnabled", "touchWeaponGesture", "sprintByStick", "touchIdleFade",
    "fov", "weaponSize", "iceOpacity", "ammoCounter", "uiFull", "gameGamma", "touchAimTap", "gamepadSpeed", "aimAssist" };
/* Whole numbers only: switches, choices and the sliders that show degrees or percent. */
#define TOUCH_OPTION_WHOLE(i) ((i) == 1 || (i) >= 4)
static int layout_edit_index = -1;
static int fps_script_index = -1, host_fps_ready;
static float host_fps_value;
static uint64_t fps_poll_at;
static int touch_options_ready;
static uint32_t gyro_float_bits(float value) { uint32_t bits; memcpy(&bits, &value, sizeof bits); return bits; }
static float gyro_bits_float(uint32_t bits) { float value; memcpy(&value, &bits, sizeof value); return value; }
static float menu_setting_clamp(float value, const menu_float_t *setting)
{
    if (value < setting->min) return setting->min;
    if (value > setting->max) return setting->max;
    return value;
}
extern int void_android_port_setting(const char *key, const char *value, char *out, size_t cap);

/* Live value of an option from the game's menu; any thread. */
float cryo_port_option(enum cryo_port_option option)
{
    return gyro_bits_float(__atomic_load_n(&touch_options[8 + option].bits, __ATOMIC_ACQUIRE));
}

float void_cryo_ice_opacity(void)
{
    return cryo_port_option(CRYO_OPTION_ICE) * 0.01f;
}

/* Before the first frame: the picture must not start with another field of view or brightness than the saved one. */
static float touch_option_value(size_t i, float value)
{
    value = menu_setting_clamp(value, &touch_options[i]);
    return TOUCH_OPTION_WHOLE(i) ? floorf(value + 0.5f) : value;
}

#define CRYO_MENU_SCROLL_EVENTS 64
struct cryo_menu_scroll_event { int phase; float x, y; uint64_t time_ns; };
static pthread_mutex_t menu_scroll_lock = PTHREAD_MUTEX_INITIALIZER;
static struct cryo_menu_scroll_event menu_scroll_events[CRYO_MENU_SCROLL_EVENTS];
static unsigned menu_scroll_head, menu_scroll_count;
static cryo_menu_scroll_t menu_scroll_state;
static int menu_scroll_context = -1, menu_scroll_route, menu_scroll_active;
static float menu_scroll_last_y;
static int menu_mode_index = -1, menu_map_loaded_index = -1, menu_sett_index = -1;
static int menu_controls_index = -1, menu_scroll_auto_index = -1;
static int menu_scroll_manual_index = -1, menu_scroll_port_index = -1;
static int menu_auto_count_index = -1, menu_total_index = -1, menu_item_index = -1;
static int menu_state_max_index = -1, menu_option_y_index = -1, menu_option_y_logged;
static uint32_t menu_scroll_region_snapshot;

static int script_index(const char *name, int *cached, uint32_t *count_out)
{
    const uint32_t names = 0x087C1998u;
    if (!void_vm_readable(0x087E5998u, 4)) { *cached = -1; return -1; }
    uint32_t count = MEM32(0x087E5998u);
    if (!count || count > 4096 || !void_vm_readable(names, count * 32) ||
        !void_vm_readable(0x087E1998u, count * 4)) { *cached = -1; return -1; }
    size_t n = strlen(name);
    if (*cached < 0 || (uint32_t)*cached >= count ||
        strncasecmp((const char *)ADDR(names + (uint32_t)*cached * 32), name, n) ||
        ((const char *)ADDR(names + (uint32_t)*cached * 32))[n]) {
        *cached = -1;
        for (uint32_t i = 0; i < count; ++i) {
            const char *slot = (const char *)ADDR(names + i * 32);
            if (!strncasecmp(slot, name, n) && !slot[n]) { *cached = (int)i; break; }
        }
    }
    if (count_out) *count_out = count;
    return *cached;
}

static int script_float(const char *name, int *cached, float *value)
{
    int index = script_index(name, cached, NULL);
    if (index < 0) return 0;
    uint32_t bits = MEM32(0x087E1998u + (uint32_t)index * 4);
    memcpy(value, &bits, sizeof bits);
    return 1;
}

static int script_set_float(const char *name, int *cached, float value)
{
    int index = script_index(name, cached, NULL);
    uint32_t address;
    if (index < 0) return 0;
    address = 0x087E1998u + (uint32_t)index * 4;
    if (!void_vm_writable(address, sizeof(uint32_t))) return 0;
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    MEM32(address) = bits;
    return 1;
}


int void_cryo_script_float(const char *name, int *cached, float *value)
{
    return script_float(name, cached, value);
}

/* Elements 0..count-1 of a script array; name0 is the table name of element 0 ("weapongui.fov0"). */
int void_cryo_script_array(const char *name0, int *cached, int count, float *values)
{
    uint32_t total = 0;
    int index = script_index(name0, cached, &total);
    if (index < 0 || (uint32_t)index + (uint32_t)count > total) return 0;
    for (int i = 0; i < count; ++i) {
        uint32_t bits = MEM32(0x087E1998u + (uint32_t)(index + i) * 4);
        memcpy(values + i, &bits, sizeof bits);
    }
    return 1;
}

/* One atomic snapshot carries active list regions and a separate can-scroll mask.
 * The immutable rectangles below are logical UI coordinates. */
typedef struct { int route, page; float x0, y0, x1, y1; } menu_scroll_region_t;
static const menu_scroll_region_t menu_scroll_regions[] = {
    { 2, CRYO_MENU_PAGE_LOAD, 80.f, 255.f, 530.f, 415.f },
    { 3, CRYO_MENU_PAGE_LOAD, 80.f, 440.f, 530.f, 610.f },
    { 4, CRYO_MENU_PAGE_SAVE, 80.f, 200.f, 530.f, 620.f }
};

static int menu_scroll_route_for(uint32_t snapshot, float x, float y)
{
    int page = (int)(snapshot & 7u);
    unsigned present = (unsigned)((snapshot >> 3) & 0x1fu);
    unsigned scrollable = (unsigned)((snapshot >> 8) & 0x1fu);
    for (size_t i = 0; i < sizeof menu_scroll_regions / sizeof menu_scroll_regions[0]; ++i) {
        const menu_scroll_region_t *r = &menu_scroll_regions[i];
        unsigned bit = 1u << r->route;
        if (page == r->page && (present & bit) &&
            x >= r->x0 && x <= r->x1 && y >= r->y0 && y <= r->y1)
            return r->route | ((scrollable & bit) ? 0x100 : 0);
    }
    return 0;
}

static int menu_scroll_route_normalized(uint32_t snapshot, float x, float y)
{
    int screen_w, screen_h;
    float logical_x, logical_y;
    void_input_screen_size(&screen_w, &screen_h);
    if (!cryo_menu_scroll_map_point(x, y, screen_w, screen_h, &logical_x, &logical_y)) return 0;
    return menu_scroll_route_for(snapshot, logical_x, logical_y);
}

static uint32_t menu_scroll_snapshot(int page, float autosaves, float manual_max,
                                     float total, float load_item)
{
    unsigned present = cryo_menu_scroll_page_routes(page), scrollable = 0;
    for (int route = 2; route <= 4; ++route)
        if ((present & (1u << route)) &&
            cryo_menu_scroll_maximum(page, route, autosaves, manual_max, total, load_item) > 0.f)
            scrollable |= 1u << route;
    return ((uint32_t)(page & 7)) | ((uint32_t)(present & 0x1fu) << 3) |
        ((uint32_t)(scrollable & 0x1fu) << 8);
}

static const char *menu_scroll_value_name(int route)
{
    if (route == 2) return "LoadAutoSaveScroll";
    if (route == 3) return "LoadSaveScroll";
    if (route == 4) return "port_save_scroll";
    return NULL;
}

static void poll_gyro_runtime_state(void)
{
    float movie_mode;
    if (script_float("movie_mode", &gyro_movie_mode_index, &movie_mode) && isfinite(movie_mode))
        __atomic_store_n(&host_gyro_cinematic, movie_mode >= 0.5f, __ATOMIC_RELEASE);

    float deadband;
    if (script_float("c.joystickdeadzone", &gyro_joystick_deadzone_index, &deadband) && isfinite(deadband))
        void_input_set_mouse_deadband(deadband);
    if (!void_vm_readable(0x006D6A68u, 8)) return;

    float projection_y = MEMF(0x006D6A68u), projection_x = MEMF(0x006D6A6Cu);
    if (!(projection_x > 0.0f) || !(projection_y > 0.0f)) return;
    float zoom_power = 1.0f;
    if (!script_float("zoom_power", &gyro_zoom_power_index, &zoom_power) ||
        !isfinite(zoom_power) || zoom_power <= 0.0f) zoom_power = 1.0f;
    /* camera.s divides FOV by zoom_power. Calibrate at the recovered hip
     * projection; the live game then applies FOVScale. Its mouse speed is taken out. */
    float hip_projection_y = cryo_mouse_hip_projection(projection_y, zoom_power);
    float projection_ratio = hip_projection_y / projection_y;
    float hip_projection_x = projection_x * projection_ratio;
    /* sub_45E220 applies the c.joystickdeadzone band to each frame's look;
     * no +/-1000 clamp is present in the lifted conversion. */
    float speed = 0.0f, max_speed = 0.0f;
    if (!script_float("c.mousespeed", &gyro_mouse_speed_index, &speed) ||
        !script_float("c.maxmousespeed", &gyro_max_mouse_speed_index, &max_speed)) speed = 0.0f;
    float yaw_scale = cryo_gyro_camera_scale(hip_projection_x, speed, max_speed);
    float pitch_scale = cryo_gyro_camera_scale(hip_projection_y, speed, max_speed);
    if (!isfinite(yaw_scale) || !isfinite(pitch_scale)) return;
    __atomic_store_n(&host_gyro_yaw_scale_bits, gyro_float_bits(yaw_scale), __ATOMIC_RELEASE);
    __atomic_store_n(&host_gyro_pitch_scale_bits, gyro_float_bits(pitch_scale), __ATOMIC_RELEASE);
}

static int menu_scroll_script_value(int route, float *value)
{
    int *index = cryo_menu_scroll_route_index(route, &menu_scroll_auto_index,
        &menu_scroll_manual_index, &menu_scroll_port_index);
    const char *name = menu_scroll_value_name(route);
    return index && name ? script_float(name, index, value) : 0;
}

static void menu_scroll_write(int route, float value)
{
    int *index = cryo_menu_scroll_route_index(route, &menu_scroll_auto_index,
        &menu_scroll_manual_index, &menu_scroll_port_index);
    const char *name = menu_scroll_value_name(route);
    if (index && name && isfinite(value)) (void)script_set_float(name, index, value);
}

/* The UI thread only queues normalized pointer samples. The frame message pump is
 * the sole writer of script globals, so a swipe cannot race script rendering. */
JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativeMenuScrollRegion(
    JNIEnv *env, jclass cls, jfloat x, jfloat y)
{
    (void)env; (void)cls;
    if (!isfinite(x) || !isfinite(y) || x < 0.f || x > 1.f || y < 0.f || y > 1.f) return 0;
    uint32_t snapshot = __atomic_load_n(&menu_scroll_region_snapshot, __ATOMIC_ACQUIRE);
    return menu_scroll_route_normalized(snapshot, x, y);
}

JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativeMenuScrollGesture(
    JNIEnv *env, jclass cls, jint route, jfloat dx, jfloat dy, jfloat slop)
{
    (void)env; (void)cls;
    return cryo_menu_scroll_gesture(route, dx, dy, slop);
}

JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeMenuScrollLongPress(
    JNIEnv *env, jclass cls, jint route, jfloat dx, jfloat dy, jfloat slop,
    jlong elapsed_ms, jlong hold_ms)
{
    (void)env; (void)cls;
    if (elapsed_ms < 0 || hold_ms < 0) return JNI_FALSE;
    return cryo_menu_scroll_long_press(route, dx, dy, slop,
        (uint64_t)elapsed_ms, (uint64_t)hold_ms) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeMenuScrollEvent(
    JNIEnv *env, jclass cls, jint phase, jfloat x, jfloat y, jlong time_ns)
{
    (void)env; (void)cls;
    if (phase < 0 || phase > 2 || !isfinite(x) || !isfinite(y) || x < 0.f || x > 1.f || y < 0.f || y > 1.f) return;
    pthread_mutex_lock(&menu_scroll_lock);
    if (menu_scroll_count == CRYO_MENU_SCROLL_EVENTS) {
        menu_scroll_head = (menu_scroll_head + 1) % CRYO_MENU_SCROLL_EVENTS;
        --menu_scroll_count;
    }
    unsigned at = (menu_scroll_head + menu_scroll_count++) % CRYO_MENU_SCROLL_EVENTS;
    menu_scroll_events[at] = (struct cryo_menu_scroll_event){phase, x, y, (uint64_t)time_ns};
    pthread_mutex_unlock(&menu_scroll_lock);
}

static void menu_scroll_poll(uint64_t now)
{
    float main_mode, map_loaded = -1.f, sett = 0.f, controls = 0.f, offset = 0.f;
    float autosaves = 0.f, total = 0.f, load_item = 0.f, manual_max = 0.f;
    int have_mode = script_float("MenuMainMode", &menu_mode_index, &main_mode);
    int have_map = script_float("map_loaded", &menu_map_loaded_index, &map_loaded);
    int page = have_mode && have_map ? cryo_menu_scroll_page((int)map_loaded, (int)main_mode) : CRYO_MENU_PAGE_OTHER;
    int have_sett = script_float("MenuSettMode", &menu_sett_index, &sett);
    int have_controls = script_float("Options_Controls_Mode", &menu_controls_index, &controls);
    (void)script_float("AutosavesCount", &menu_auto_count_index, &autosaves);
    (void)script_float("loadgametotal", &menu_total_index, &total);
    (void)script_float("loadgameitem", &menu_item_index, &load_item);
    (void)script_float("menu_state_max", &menu_state_max_index, &manual_max);
    if (have_mode && (int)main_mode == 3) {
        float option_y;
        if (script_float("OptionFrameY", &menu_option_y_index, &option_y) &&
            (!isfinite(option_y) || fabsf(option_y - 160.f) > 0.01f)) {
            if (!menu_option_y_logged) {
                void_log("[cryo-menu] repairing OptionFrameY %.6f -> 160; last writer unobserved guest script VM", option_y);
                menu_option_y_logged = 1;
            }
            (void)script_set_float("OptionFrameY", &menu_option_y_index, 160.f);
        }
    }
    uint32_t regions = menu_scroll_snapshot(page, autosaves, manual_max, total, load_item);
    __atomic_store_n(&menu_scroll_region_snapshot, regions, __ATOMIC_RELEASE);
    if (have_mode) {
        int context = page;
        if (page == CRYO_MENU_PAGE_OTHER && (int)main_mode == 3)
            context = 300 + (int)sett * 10 + (int)controls;
        if (context != menu_scroll_context) {
            menu_scroll_context = context;
            menu_scroll_active = 0; menu_scroll_route = 0;
            menu_scroll_state.velocity = 0.f;
            menu_scroll_state.offset = 0.f;
            if (page == CRYO_MENU_PAGE_SAVE) menu_scroll_write(4, 0.f);
        }
    }
    struct cryo_menu_scroll_event events[CRYO_MENU_SCROLL_EVENTS];
    unsigned count;
    pthread_mutex_lock(&menu_scroll_lock);
    count = menu_scroll_count;
    if (count > CRYO_MENU_SCROLL_EVENTS) count = CRYO_MENU_SCROLL_EVENTS;
    for (unsigned i = 0; i < count; ++i)
        events[i] = menu_scroll_events[(menu_scroll_head + i) % CRYO_MENU_SCROLL_EVENTS];
    menu_scroll_head = (menu_scroll_head + count) % CRYO_MENU_SCROLL_EVENTS;
    menu_scroll_count -= count;
    pthread_mutex_unlock(&menu_scroll_lock);

    uint64_t tick = now;
    for (unsigned i = 0; i < count; ++i) {
        struct cryo_menu_scroll_event e = events[i];
        if (e.phase == 0) {
            menu_scroll_active = 0; menu_scroll_route = 0;
            if (!have_mode) continue;
            int route_info = menu_scroll_route_normalized(regions, e.x, e.y);
            menu_scroll_route = route_info & 0xff;
            if (menu_scroll_route && menu_scroll_script_value(menu_scroll_route, &offset)) {
                int screen_w, screen_h;
                float logical_x, logical_y;
                void_input_screen_size(&screen_w, &screen_h);
                if (!cryo_menu_scroll_map_point(e.x, e.y, screen_w, screen_h, &logical_x, &logical_y)) continue;
                menu_scroll_active = 1;
                menu_scroll_last_y = logical_y;
                float maximum = cryo_menu_scroll_maximum(page, menu_scroll_route, autosaves, manual_max, total, load_item);
                menu_scroll_state.offset = cryo_menu_scroll_clamp(offset, maximum);
                if (menu_scroll_state.offset != offset) menu_scroll_write(menu_scroll_route, menu_scroll_state.offset);
                menu_scroll_state.velocity = 0.f;
                menu_scroll_state.last_ns = e.time_ns ? e.time_ns : tick;
            }
        } else if (e.phase == 1 && menu_scroll_active) {
            int screen_w, screen_h;
            float logical_x, logical_y;
            void_input_screen_size(&screen_w, &screen_h);
            if (!cryo_menu_scroll_map_point(e.x, e.y, screen_w, screen_h, &logical_x, &logical_y)) continue;
            (void)logical_x;
            float maximum = cryo_menu_scroll_maximum(page, menu_scroll_route, autosaves, manual_max, total, load_item);
            float delta = cryo_menu_scroll_row_delta(logical_y - menu_scroll_last_y, 21.f);
            float before = menu_scroll_state.offset;
            menu_scroll_state.offset = cryo_menu_scroll_drag(before, delta, maximum);
            uint64_t t = e.time_ns ? e.time_ns : tick;
            if (t > menu_scroll_state.last_ns) {
                float dt = (float)(t - menu_scroll_state.last_ns) * 1.e-9f;
                if (dt > .001f) menu_scroll_state.velocity = (menu_scroll_state.offset - before) / dt;
            }
            menu_scroll_state.last_ns = t;
            menu_scroll_last_y = logical_y;
            menu_scroll_write(menu_scroll_route, menu_scroll_state.offset);
        } else if (e.phase == 2) {
            menu_scroll_active = 0;
        }
    }
    if (!menu_scroll_active && menu_scroll_route && fabsf(menu_scroll_state.velocity) > 0.f) {
        float maximum = cryo_menu_scroll_maximum(page, menu_scroll_route, autosaves, manual_max, total, load_item);
        if (!menu_scroll_state.last_ns) menu_scroll_state.last_ns = tick;
        float dt = tick > menu_scroll_state.last_ns ? (float)(tick - menu_scroll_state.last_ns) * 1.e-9f : 0.f;
        menu_scroll_state.last_ns = tick;
        menu_scroll_state.offset = cryo_menu_scroll_fling(&menu_scroll_state, dt, maximum);
        menu_scroll_write(menu_scroll_route, menu_scroll_state.offset);
        if (menu_scroll_state.velocity == 0.f) menu_scroll_route = 0;
    }
}

static float menu_gain_value(float gain)
{
    if (gain < 0.25f) gain = 0.25f;
    if (gain > 1.0f) gain = 1.0f;
    return 0.25f + roundf((gain - 0.25f) / 0.05f) * 0.05f;
}

/* The FPS row has its own script variable so Sound headroom can never interpret a cap as gain. */
static int fps_choices(int *values, int capacity)
{
    char text[1024], *at, *end;
    if (void_android_port_setting("fpschoices", NULL, text, sizeof text)) return 0;
    int count = 0;
    at = text;
    while (*at && count < capacity) {
        long value = strtol(at, &end, 10);
        if (end == at || value < 0 || value > 1000 || (*end && *end != ',')) return 0;
        values[count++] = (int)value;
        if (!*end) break;
        at = end + 1;
    }
    return count;
}

static void poll_fps_setting(int editing_fps)
{
    static int values[128], count;
    uint64_t now = void_monotonic_ns();
    int slow = now >= fps_poll_at;
    /* On the page itself every frame counts: the script shows its own +1 until the host has answered. */
    if (!slow && !editing_fps) return;
    if (slow) {
        fps_poll_at = now + UINT64_C(250000000);
        count = fps_choices(values, 128);
    }
    if (!count) return;
    float current = 0.f;
    if (!script_float("port_fps_limit", &fps_script_index, &current) || !isfinite(current)) return;
    if (!host_fps_ready) {
        char text[32];
        float saved = 60.f;
        if (!void_android_port_setting("fpslimit", NULL, text, sizeof text)) saved = cryo_fps_row_saved(text, saved);
        host_fps_value = (float)values[cryo_fps_row_nearest(values, count, saved)];
        host_fps_ready = 1;
        void_log("[cryo] fps limit %.0f (saved %.0f)", host_fps_value, saved);
    } else if (editing_fps && current != host_fps_value) {
        /* Only the page changes the value: a loaded save or config.cfg must not. */
        int selected = cryo_fps_row_step(values, count, host_fps_value, current);
        char input[16], output[32];
        snprintf(input, sizeof input, "%d", values[selected]);
        if (!void_android_port_setting("fpslimit", input, output, sizeof output)) {
            host_fps_value = (float)values[selected];
            void_log("[cryo] fps limit %.0f", host_fps_value);
        }
    }
    if (current != host_fps_value) script_set_float("port_fps_limit", &fps_script_index, host_fps_value);
}

/* Size of haze and smoke (Options, Video): 0 = original, 1 = half, 2 = quarter, 3 = no haze. Any thread, once per frame. */
int cryo_haze_quality(void)
{
    return __atomic_load_n(&host_haze_value, __ATOMIC_ACQUIRE);
}

/* 500 render-target lines makes the half-size light pass available at both supported scales. */
int cryo_light_half_lines(void)
{
    return __atomic_load_n(&host_light_half_value, __ATOMIC_ACQUIRE) ? 500 : 0;
}

/* Keep the applied audio preference across old save loads. The guest
 * initializes audio_reverb to 0 before reading config.cfg, so wait for the
 * first menu. The draft _sys_audio_reverb does not count until Apply. */
static void poll_audio_reverb(int editing_options)
{
    static int index = -1, saved = -1;
    if (!editing_options && saved < 0) return;
    float current;
    if (!script_float("audio_reverb", &index, &current) || !isfinite(current)) return;
    if (editing_options) {
        if (current == 0.f || current == 1.f) saved = (int)current;
    } else if (current != (float)saved) {
        script_set_float("audio_reverb", &index, (float)saved);
    }
}

static void poll_menu_settings(void)
{
    poll_gyro_runtime_state();
    uint64_t now = void_monotonic_ns();
    float enabled_value, gain, menu_active;
    int have_qa = script_float("port_qa_cheats", &qa_script_index, &enabled_value);
    int have_gain = script_float("port_fmod_headroom", &gain_script_index, &gain) && isfinite(gain);
    float gauge_y;
    int have_gauge = script_float("port_gauge_y", &gauge_script_index, &gauge_y);
    extern int cryo_gauge_custom_setting_disabled(void);
    if (have_gauge && cryo_gauge_custom_setting_disabled()) {
        gauge_y = 86.7f;
        script_set_float("port_gauge_y", &gauge_script_index, gauge_y);
    }
    if (have_gauge && isfinite(gauge_y)) {
        uint32_t bits;
        memcpy(&bits, &gauge_y, sizeof bits);
        __atomic_store_n(&host_gauge_y_bits, bits, __ATOMIC_RELEASE);
    }
    int editing_options = script_float("menu_active", &menu_script_index, &menu_active) && menu_active >= 0.5f;
    poll_audio_reverb(editing_options);
    /* A mode of -1 tells the options page that this device has no gyroscope ("No sensor"). */
    int no_gyro = !__atomic_load_n(&host_gyro_available, __ATOMIC_ACQUIRE);
    if (__atomic_load_n(&host_gyro_java_seeded, __ATOMIC_ACQUIRE)) {
        if (!__atomic_load_n(&host_gyro_script_seeded, __ATOMIC_ACQUIRE)) {
            for (size_t i = 0; i < sizeof gyro_options / sizeof gyro_options[0]; ++i) {
                menu_float_t *setting = &gyro_options[i];
                script_set_float(setting->name, &setting->index,
                    i == 1 && no_gyro ? -1.0f : gyro_bits_float(__atomic_load_n(&setting->bits, __ATOMIC_ACQUIRE)));
            }
            __atomic_store_n(&host_gyro_script_seeded, 1, __ATOMIC_RELEASE);
        } else {
            for (size_t i = 0; i < sizeof gyro_options / sizeof gyro_options[0]; ++i) {
                float value;
                menu_float_t *setting = &gyro_options[i];
                if (i == 1 && no_gyro) { script_set_float(setting->name, &setting->index, -1.0f); continue; }
                if (!script_float(setting->name, &setting->index, &value) || !isfinite(value)) continue;
                value = menu_setting_clamp(value, setting);
                if (i == 1) value = floorf(value + 0.5f);
                if (editing_options) {
                    uint32_t bits = gyro_float_bits(value);
                    if (bits != __atomic_load_n(&setting->bits, __ATOMIC_ACQUIRE))
                        __atomic_store_n(&setting->bits, bits, __ATOMIC_RELEASE);
                } else {
                    script_set_float(setting->name, &setting->index,
                        gyro_bits_float(__atomic_load_n(&setting->bits, __ATOMIC_ACQUIRE)));
                }
            }
        }
        __atomic_store_n(&host_gyro_ready, 1, __ATOMIC_RELEASE);
    }
    /* Each preference read is a JNI round trip: twice a second is enough outside the menu. */
    static uint64_t touch_read_at;
    int read_touch = now >= touch_read_at;
    if (read_touch) touch_read_at = now + UINT64_C(500000000);
    for (size_t i = 0; i < sizeof touch_options / sizeof touch_options[0]; ++i) {
        float value;
        menu_float_t *setting = &touch_options[i];
        if (!script_float(setting->name, &setting->index, &value) || !isfinite(value)) continue;
        if (!touch_options_ready) {
            char result[32];
            if (!void_android_port_setting(touch_preference_names[i], NULL, result, sizeof result)) {
                char *end = NULL;
                float saved = strtof(result, &end);
                if (end != result && !*end && isfinite(saved)) value = saved;
            }
            value = touch_option_value(i, value);
            if (i >= 4) void_log("[port-option] %s = %g", touch_preference_names[i], (double)value);
            __atomic_store_n(&setting->bits, gyro_float_bits(value), __ATOMIC_RELEASE);
            script_set_float(setting->name, &setting->index, value);
        } else if (editing_options) {
            float entered = value;
            value = touch_option_value(i, value);
            if (value != entered) script_set_float(setting->name, &setting->index, value);
            uint32_t bits = gyro_float_bits(value);
            if (bits != __atomic_load_n(&setting->bits, __ATOMIC_ACQUIRE)) {
                char number[32], result[32];
                snprintf(number, sizeof number, "%.7g", (double)value);
                if (i >= 4) void_log("[port-option] %s = %s", touch_preference_names[i], number);
                if (!void_android_port_setting(touch_preference_names[i], number, result, sizeof result))
                    __atomic_store_n(&setting->bits, bits, __ATOMIC_RELEASE);
            }
        } else {
            char result[32];
            if (read_touch && !void_android_port_setting(touch_preference_names[i], NULL, result, sizeof result)) {
                char *end = NULL;
                float saved = strtof(result, &end);
                if (end != result && !*end && isfinite(saved)) {
                    saved = touch_option_value(i, saved);
                    __atomic_store_n(&setting->bits, gyro_float_bits(saved), __ATOMIC_RELEASE);
                }
            }
            script_set_float(setting->name, &setting->index,
                gyro_bits_float(__atomic_load_n(&setting->bits, __ATOMIC_ACQUIRE)));
        }
        if (i + 1 == sizeof touch_options / sizeof touch_options[0]) touch_options_ready = 1;
    }
    /* The row "Button layout": the script closes the menu itself, the editor opens as soon as the game is back. */
    float layout_edit;
    if (script_float("port_layout_edit", &layout_edit_index, &layout_edit) && layout_edit >= 0.5f) {
        char result[32];
        script_set_float("port_layout_edit", &layout_edit_index, 0.f);
        void_log("[port-option] layout editor asked for");
        (void)void_android_port_setting("editlayout", "1", result, sizeof result);
    }
    float setting_page = -1.f;
    poll_fps_setting(editing_options && script_float("MenuSettMode", &menu_sett_index, &setting_page) && (int)setting_page == 1);
    /* As the values below: the menu changes it, a loaded save must not. */
    float haze;
    float light_half;
    if (script_float("port_light_half", &light_half_script_index, &light_half) && isfinite(light_half)) {
        int value = light_half < 0.5f ? 0 : light_half < 1.5f ? 1 : 2;
        if (!host_light_half_ready || editing_options) {
            if (!host_light_half_ready || value != __atomic_load_n(&host_light_half_value, __ATOMIC_ACQUIRE))
                void_log("[cryo] half-size light %s", value == 2 ? "on (economy)" : value ? "on" : "off");
            __atomic_store_n(&host_light_half_value, value, __ATOMIC_RELEASE);
            host_light_half_ready = 1;
        } else if (light_half != (float)__atomic_load_n(&host_light_half_value, __ATOMIC_ACQUIRE)) {
            script_set_float("port_light_half", &light_half_script_index, (float)__atomic_load_n(&host_light_half_value, __ATOMIC_ACQUIRE));
        }
    }
    if (script_float("port_haze", &haze_script_index, &haze) && isfinite(haze)) {
        if (!host_haze_ready || editing_options) {
            int value = haze < 0.5f ? 0 : haze < 1.5f ? 1 : haze < 2.5f ? 2 : 3;
            if (!host_haze_ready || value != host_haze_value) void_log("[cryo] haze %d (0 original, 1 half, 2 quarter, 3 off)", value);
            __atomic_store_n(&host_haze_value, value, __ATOMIC_RELEASE);
            host_haze_ready = 1;
        } else if (haze != (float)host_haze_value) {
            script_set_float("port_haze", &haze_script_index, (float)host_haze_value);
        }
    }
    if (!host_settings_ready && have_qa && have_gain) {
        host_qa_value = enabled_value >= 0.5f ? 1.f : 0.f;
        host_gain_value = menu_gain_value(gain);
        host_settings_ready = 1;
    }
    menu_scroll_poll(now);
    if (host_settings_ready) {
        if (editing_options) {
            if (have_qa) host_qa_value = enabled_value >= 0.5f ? 1.f : 0.f;
            if (have_gain) host_gain_value = menu_gain_value(gain);
        } else {
            script_set_float("port_qa_cheats", &qa_script_index, host_qa_value);
            script_set_float("port_fmod_headroom", &gain_script_index, host_gain_value);
        }
        if (now >= settings_poll_at) {
            settings_poll_at = now + UINT64_C(500000000);
            __atomic_store_n(&qa_menu_enabled, host_qa_value >= 0.5f, __ATOMIC_RELEASE);
        }
        /* The mixer reads an atomic gain; updates take effect on the guest thread. */
        extern void void_cryo_fmod_set_gain(float);
        void_cryo_fmod_set_gain(host_gain_value);
    }
}

JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeQaCheatsEnabled(
    JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return __atomic_load_n(&qa_menu_enabled, __ATOMIC_ACQUIRE) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeGyroOptions(
    JNIEnv *env, jclass cls, jfloatArray out)
{
    (void)cls;
    if (!out || !__atomic_load_n(&host_gyro_ready, __ATOMIC_ACQUIRE)) return JNI_FALSE;
    jfloat values[4];
    for (size_t i = 0; i < sizeof gyro_options / sizeof gyro_options[0]; ++i)
        values[i] = gyro_bits_float(__atomic_load_n(&gyro_options[i].bits, __ATOMIC_ACQUIRE));
    values[3] = __atomic_load_n(&host_gyro_available, __ATOMIC_ACQUIRE);
    (*env)->SetFloatArrayRegion(env, out, 0, 4, values);
    return (*env)->ExceptionCheck(env) ? JNI_FALSE : JNI_TRUE;
}

JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeGyroState(
    JNIEnv *env, jclass cls, jfloatArray out)
{
    (void)cls;
    if (!out || (*env)->GetArrayLength(env, out) < 3) return JNI_FALSE;
    jfloat values[3];
    values[0] = __atomic_load_n(&host_gyro_cinematic, __ATOMIC_ACQUIRE) ? 1.0f : 0.0f;
    uint32_t yaw_bits = __atomic_load_n(&host_gyro_yaw_scale_bits, __ATOMIC_ACQUIRE);
    uint32_t pitch_bits = __atomic_load_n(&host_gyro_pitch_scale_bits, __ATOMIC_ACQUIRE);
    memcpy(&values[1], &yaw_bits, sizeof yaw_bits);
    memcpy(&values[2], &pitch_bits, sizeof pitch_bits);
    (*env)->SetFloatArrayRegion(env, out, 0, 3, values);
    return (*env)->ExceptionCheck(env) ? JNI_FALSE : JNI_TRUE;
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeSetGyroAvailability(
    JNIEnv *env, jclass cls, jboolean available)
{
    (void)env; (void)cls;
    __atomic_store_n(&host_gyro_available, available != JNI_FALSE, __ATOMIC_RELEASE);
}

JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeSetGyroOptions(
    JNIEnv *env, jclass cls, jboolean enabled, jint mode, jfloat sensitivity)
{
    (void)env; (void)cls;
    if (mode < 0 || mode > 2 || !isfinite(sensitivity)) return;
    if (sensitivity < 0.1f) sensitivity = 0.1f;
    if (sensitivity > 5.0f) sensitivity = 5.0f;
    __atomic_store_n(&gyro_options[0].bits, gyro_float_bits(enabled != JNI_FALSE ? 1.0f : 0.0f), __ATOMIC_RELEASE);
    __atomic_store_n(&gyro_options[1].bits, gyro_float_bits((float)mode), __ATOMIC_RELEASE);
    __atomic_store_n(&gyro_options[2].bits, gyro_float_bits(sensitivity), __ATOMIC_RELEASE);
    __atomic_store_n(&host_gyro_ready, 1, __ATOMIC_RELEASE);
    __atomic_store_n(&host_gyro_java_seeded, 1, __ATOMIC_RELEASE);
}

JNIEXPORT jfloat JNICALL Java_org_cryostasis_port_GaugeZone_nativeCenterYPercent(
    JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    const char *override = getenv("CRYO_GAUGE_POS");
    if (override && *override) {
        char *end_x = NULL, *end_y = NULL;
        (void)strtod(override, &end_x);
        if (end_x != override && *end_x == ',') {
            double y = strtod(end_x + 1, &end_y);
            if (end_y != end_x + 1 && !*end_y && isfinite(y))
                return (jfloat)(50.0 * (1.0 - (y + 0.28) / 12.4264));
        }
    }
    uint32_t bits = __atomic_load_n(&host_gauge_y_bits, __ATOMIC_ACQUIRE);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

/* The script float table is rebuilt with each level; resolve by name instead
 * of assuming the indices observed in one save remain valid. */
static int qa_god_level_ready(void)
{
    const uint32_t names = 0x087C1998u, values = 0x087E1998u;
    if (!void_vm_readable(0x087E5998u, 4)) return 0;
    uint32_t count = MEM32(0x087E5998u);
    if (!count || count > 4096 || !void_vm_readable(names, count * 32)
        || !void_vm_readable(values, count * 4)) return 0;
    int loaded = 0, initialized = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const char *name = (const char *)ADDR(names + i * 32);
        uint32_t value = MEM32(values + i * 4);
        if (!memcmp(name, "map_loaded", sizeof "map_loaded")) loaded = value == 0x3F800000u;
        if (!memcmp(name, "weapon_initialized", sizeof "weapon_initialized")) initialized = value == 0x3F800000u;
    }
    return loaded && initialized;
}

/* CRYO_PERF_BENCH=1 (perf-flags.env only): once a second, read CRYO_PERF_CMD,
 * run each line through the existing QA queue, and hold mouse button 0 while
 * a "fire 1" line is in effect. Absent flag: no file is opened. */
static int qa_submit(const char *text);
static int bench_on = -1;
static uint64_t bench_next;
static int bench_fire = -1;
static int bench_aim = -1;

static void bench_poll(void)
{
    if (bench_on < 0) {
        const char *flag = getenv("CRYO_PERF_BENCH");
        bench_on = flag && flag[0] == '1';
    }
    if (!bench_on) return;
    uint64_t now = void_monotonic_ns();
    if (now < bench_next) return;
    bench_next = now + UINT64_C(1000000000);
    const char *path = getenv("CRYO_PERF_CMD");
    if (!path || !path[0]) return;
    FILE *file = fopen(path, "r");
    if (!file) return;
    char buf[2048];
    size_t n = fread(buf, 1, sizeof buf - 1, file);
    fclose(file);
    FILE *trunc = fopen(path, "w");
    if (trunc) fclose(trunc);
    buf[n] = 0;
    for (char *p = buf; *p; ) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        size_t len = strlen(p);
        if (len && p[len - 1] == '\r') p[len - 1] = 0;
        if (p[0] && p[0] != '#') {
            if (!strcmp(p, "fire 1") || !strcmp(p, "fire 0")) {
                int down = p[5] == '1';
                if (bench_fire != down) {
                    bench_fire = down;
                    void_input_mouse_button(0, down);
                    void_log("[perf-bench] fire %d", down);
                }
            } else if (!strncmp(p, "gyrocounts ", 11)) {
                int dx, dy; char extra;
                if (sscanf(p + 11, "%d %d %c", &dx, &dy, &extra) == 2 &&
                    abs(dx) <= 20000 && abs(dy) <= 20000) {
                    void_input_touch(0, 0, (float)dx, (float)dy, 0);
                    void_log("[perf-bench] gyrocounts dx=%d dy=%d", dx, dy);
                }
            } else if (!strcmp(p, "aim 1") || !strcmp(p, "aim 0")) {
                int down = p[4] == '1';
                if (bench_aim != down) { bench_aim = down; void_input_mouse_button(1, down); }
                void_log("[perf-bench] aim %d", down);
            } else if (!strcmp(p, "pose") && void_vm_readable(0x8781080u, 20)) {
                float pose[5];
                for (int i = 0; i < 5; ++i) { uint32_t bits = MEM32(0x8781080u + (uint32_t)i * 4u); memcpy(&pose[i], &bits, 4); }
                void_log("[perf-bench] pose %.3f %.3f %.3f yaw=%.6f pitch=%.6f", pose[0], pose[1], pose[2], pose[3], pose[4]);
            } else if (!strncmp(p, "setting ", 8)) {
                /* setting <key> <value>: the same call as the option rows make */
                char key[65], value[129] = "", result[129] = "";
                int fields = sscanf(p + 8, "%64s %128[^\n]", key, value);
                int error = fields < 1 || void_android_port_setting(key, fields == 2 ? value : NULL, result, sizeof result);
                if (!error && fields == 2 && !strcmp(key, "fpslimit")) host_fps_ready = 0;
                void_log("[perf-bench] setting %s = %s%s", key, result, error ? " (refused)" : "");
            } else if (qa_submit(p)) {
                void_log("[perf-bench] queued %s", p);
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
}

static int qa_submit(const char *text)
{
    size_t n;
    if (!text || !text[0]) return 0;
    n = strlen(text);
    if (n >= CRYO_QA_LINE) return 0;
    for (size_t i = 0; i < n; ++i)
        if ((unsigned char)text[i] < 0x20) return 0;
    pthread_mutex_lock(&qa_lock);
    int ok = 0;
    if (qa_count < CRYO_QA_SLOTS) {
        int at = (qa_head + qa_count) % CRYO_QA_SLOTS;
        memcpy(qa_lines[at], text, n + 1);
        ++qa_count;
        ok = 1;
    }
    pthread_mutex_unlock(&qa_lock);
    return ok;
}

void cryo_cheats_poll(void)
{
    /* A yield can interrupt the menu interpreter or a screen-effect batch.
     * map synchronously unloads those resources, so dispatch only from the
     * frame message pump (004077F7 -> 00451790), after rendering unwinds.
     * PeekMessageA also polls here so an empty OS queue does not starve QA.
     * A yield inside this same pump is safe; all other yield polls return.
     * qa_busy protects nested pumps during a synchronous map load. */
    if (void_thread_id() != 260 || g_cur_func != 0x004077F7u) return;
    if (!qa_busy) {
        poll_menu_settings();
        bench_poll();
    }
    char line[CRYO_QA_LINE];
    int god_tick = 0;
    if (qa_busy) return;
    pthread_mutex_lock(&qa_lock);
    if (qa_count) {
        memcpy(line, qa_lines[qa_head], CRYO_QA_LINE);
        qa_head = (qa_head + 1) % CRYO_QA_SLOTS;
        --qa_count;
        pthread_mutex_unlock(&qa_lock);
    } else {
        pthread_mutex_unlock(&qa_lock);
        uint64_t now = void_monotonic_ns();
        if (!qa_god_on || now - qa_god_last < UINT64_C(500000000)
            || !qa_god_level_ready()) return;
        qa_god_last = now;
        god_tick = 1;
        if (qa_god_procedure[0])
            snprintf(line, sizeof line, "call %s", qa_god_procedure);
        else
            snprintf(line, sizeof line, "@script call SetPlayerHealth(100)");
    }
    if (!strcmp(line, "@god 1") || !strcmp(line, "@god 0")) {
        qa_god_on = line[5] == '1';
        qa_god_last = 0;
        void_log("[qa] god %s", qa_god_on ? "on" : "off");
        snprintf(line, sizeof line, "godmode %d", qa_god_on);
    } else if (!strncmp(line, "map ", 4)) {
        // A map rebuilds the guest procedure table. Explicitly require enabling
        // god mode again in the new level, avoiding heals during world teardown.
        if (qa_god_on) {
            void_log("[qa] god off (map change)");
            qa_submit("godmode 0");
        }
        qa_god_on = 0;
        qa_god_procedure[0] = 0;
    }

    qa_busy = 1;
    void_regs saved;
    void_regs_save(&saved);
    /* exec compiles argument-bearing calls; console call only accepts a name.
     * mkstemps reserves a NEW port-owned file, never truncating installed data.
     * Unique names also avoid the guest script cache reusing an older body.
     * userdata is live-resolved: installation directory listings are immutable. */
    if (!strncmp(line, "@script ", 8)) {
        char body[CRYO_QA_LINE];
        snprintf(body, sizeof body, "%s", line + 8);
        for (char *p = body; *p; ++p) if (*p == ';') *p = '\n';
        char *path = void_path_to_host("userdata\\qa_run_XXXXXX.s");
        int fd = path ? mkstemps(path, 2) : -1;
        if (fd < 0) {
            void_log("[qa] script create failed errno=%d body=%s", errno, line + 8);
            free(path);
            void_regs_load(&saved);
            qa_busy = 0;
            return;
        }
        const char *name = strrchr(path, '/');
        name = name ? name + 1 : path;
        char procedure[64], script[CRYO_QA_LINE + 192];
        snprintf(procedure, sizeof procedure, "%.*s", (int)strlen(name) - 2, name);
        // exec dispatches top-level lines as console commands. Compile the body
        // inside a no-argument procedure, then call that procedure by name.
        int length = snprintf(script, sizeof script,
            "procedure %s\n{\n%s\n}\ncall %s\n", procedure, body, procedure);
        ssize_t written = write(fd, script, (size_t)length);
        int write_ok = written == length;
        int close_ok = close(fd) == 0;
        if (!write_ok || !close_ok) {
            void_log("[qa] script write failed body=%s", line + 8);
            free(path);
            void_regs_load(&saved);
            qa_busy = 0;
            return;
        }
        if (god_tick) snprintf(qa_god_procedure, sizeof qa_god_procedure, "%s", procedure);
        void_log("[qa] script body=%s file=%s", line + 8, path);
        snprintf(line, sizeof line, "exec userdata\\%s", name);
        free(path);
    }
    uint32_t text = void_gstrdup(line);
    uint32_t ready = void_vm_readable(0x6BA120u, 1) ? MEM8(0x6BA120) : 0xFFu;
    if (!text) {
        void_log("[qa] console alloc failed: %s", line);
    } else {
        uint32_t args[2] = { text, 0 };
        void_log("[qa] console %s script_ready=%u origin=%08X esp=%08X batch=%u effect=%08X screen=%08X", line, ready, saved.cur, saved.esp, MEM8(0xB8E6A4), MEM32(0x6DCB4C), MEM32(0x1BB2128));
        void_call_guest(0x00403567u, 2, args, 0);
        void_gfree(text);
    }
    void_regs_load(&saved);
    qa_busy = 0;
}

JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeConsoleCommand(
    JNIEnv *env, jclass cls, jstring command)
{
    (void)cls;
    if (!command) return JNI_FALSE;
    const char *text = (*env)->GetStringUTFChars(env, command, NULL);
    if (!text) return JNI_FALSE;
    int ok = qa_submit(text);
    (*env)->ReleaseStringUTFChars(env, command, text);
    return ok ? JNI_TRUE : JNI_FALSE;
}
