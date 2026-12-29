/* Input state: what Android touch controls (or a test script) produce, kept
 * as Win32 virtual keys, DirectInput scan codes, a relative mouse and an
 * absolute cursor. Host threads record events; guest message APIs and
 * DirectInput read them under the machine lock. */
#include "host.h"
#include "cryo_loadstat.h"
#include "input.h"
#include "cryo_input_mode.h"
#include "cryo_weapon_slots.h"
#include "cryo_bindings.h"
#include "cryo_port_options.h"
#include "cryo_aspect.h"
#include "cryo_canvas.h"
#include "gyro_camera.h"
#include "cryo_aim_assist.h"
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#ifdef UT3_ANDROID_APP
#include <jni.h>
#endif

static pthread_mutex_t input_lock = PTHREAD_MUTEX_INITIALIZER;
static int screen_w = 1280, screen_h = 720;
static int cursor_x = 640, cursor_y = 360;
static int cursor_clip_active;
static int32_t cursor_clip[4];
static int pointer_seen;
static uint64_t pointer_moved_ns;
static uint8_t vk_down[256], vk_toggle[256];
static uint8_t dik_down[256];
static uint8_t physical_keys[256], touch_keys[256], touch_key_ledger[256];
static uint8_t physical_buttons[8], touch_buttons[8], touch_button_ledger[8];
/* 2 = FPS look, 3 = mouse-click UI. The script detector runs only at
 * the VM-owned message pump; cursor visibility and draw counts cannot select
 * gameplay (the game hides the Windows cursor even on its main menu).
 * cryo_menu_delay preserves the existing two-poll menu click delivery. */
static int cryo_mode;
static cryo_aim_target_t aim_target; /* last rendered frame, under input_lock */
static uint64_t aim_swipe_at;
static float aim_swipe_distance;
static int cryo_menu_delay;
/* UI intent may be released before its ordered DOWN reaches the guest. */
static uint8_t ui_mouse_buttons[8];
static uint8_t touch_key_latched[256], touch_mouse_latched[8];
static int touch_dispatch;
static float touch_remainder_x, touch_remainder_y;
/* DirectInput records carry MOUSE_SUBCOUNTS raw units per host mouse count. Unlike
 * BioShock, Cryostasis has no lifted 1/16 gain seam; gyro_camera.h calibrates the
 * default hip response, while the game's mouse sensitivity/FOV remain active.
 * Touch look retains fractions and holds the game's dead band; cursor/window
 * messages still move in whole host counts. */
#define MOUSE_SUBCOUNTS 16
#define TOUCH_LOOK_LIMIT (1 << 24)
static int32_t touch_look_x, touch_look_y, touch_whole_x, touch_whole_y;
static float touch_look_deadband;
void void_input_set_mouse_deadband(float raw_units)
{
    if (!isfinite(raw_units) || raw_units < 0.0f) raw_units = 0.0f;
    pthread_mutex_lock(&input_lock);
    touch_look_deadband = raw_units;
    pthread_mutex_unlock(&input_lock);
}
float void_input_mouse_record_unit(void) { return 1.0f / MOUSE_SUBCOUNTS; }
static int32_t touch_mouse_dx, touch_mouse_dy;
static int16_t touch_stick_x, touch_stick_y;
/* Held action bits from Java; bit 27 is BioShock's PC weapon-selection Shift. */
#define TOUCH_ACTION_BITS 32u
#define TOUCH_PICKER (1u << 27)
static uint16_t touch_pad_buttons;
static int16_t touch_right_x, touch_right_y;
/* The stick as Java sent it, before the axis dead-zone compensation, and the
 * left stick the pad last reported (look steering recomputes it per read). */
static float touch_move_x, touch_move_y;
static int16_t touch_pad_x, touch_pad_y;
/* Script details which never reset input: weapon bar slots, vehicle flags. */
static uint32_t touch_weapon_slots, touch_vehicle_flags;
/* Script-backed Cryostasis number-key ownership; packed mask + selected key slot. */
static uint32_t weapon_selection=CRYO_WEAPON_EMPTY;
static int weapon_use_shown; /* the game offers Use for the object looked at */
static uint32_t weapon_aim_state; /* cryo_weapon_aim */
/* The game would take Use now. It goes by the picture alone, so also for a locked object, which shows no hand. */
static int use_wanted(void)
{
    return __atomic_load_n(&weapon_use_shown, __ATOMIC_ACQUIRE) || (__atomic_load_n(&weapon_aim_state, __ATOMIC_ACQUIRE) & (4u | 16u));
}
static uint64_t weapon_types=CRYO_WEAPON_TYPES_EMPTY;
static uint32_t weapon_ammo_state;
static uint64_t weapon_sample_at;
/* Counts map unloads (level change, save load, death); the overlay drops its crouch toggle on a change. */
static uint32_t level_unloads;
static int weapon_select_pending=-1;
static uint64_t weapon_select_context;
static uint8_t weapon_key_release;
static uint64_t weapon_key_release_at;
/* Weapon mailbox request waiting for the VM-owned pump; a preview is shown. */
static uint32_t weapon_pending;
static int weapon_previewing;
extern int void_touch_game_details(uint32_t out[2]) __attribute__((weak));
/* Java defaults are touch on and prompts on. Bit 0 is the touch switch. */
static uint32_t touch_options = 3;

void void_bioshock_touch_options(int enabled, int prompts)
{
    __atomic_store_n(&touch_options, (enabled ? 1u : 0u) | (prompts ? 2u : 0u), __ATOMIC_RELEASE);
}

int void_bioshock_touch_enabled(void)
{
    return (__atomic_load_n(&touch_options, __ATOMIC_ACQUIRE) & 1u) != 0;
}

static int touch_controls_enabled(void)
{
    return void_bioshock_touch_enabled();
}
extern int void_touch_weapon_request(uint32_t request) __attribute__((weak));
extern int void_touch_steer(float out[3], uint32_t *flags) __attribute__((weak));
static uint32_t touch_packet, touch_held;
/* Last touch input (input.c pad section compares it with the physical pad's). */
static uint64_t touch_active_ns;
/* WM_KEYDOWN delivered to the guest queue without a later WM_KEYUP, by the
 * posted wParam. Original WndProc 00A1139C sends InputKey(IE_Released) for
 * every WM_KEYUP, so a release ledger UP for a key the guest already saw
 * released reaches whichever original scene opened in between: the
 * MidGameMenu opened by Escape's own release closes on that second release. */
static uint8_t guest_key_down[256];
static int touch_connected;
static int touch_pad_announced;
static uint32_t touch_epoch = 1;
static int touch_blocked;
static int32_t touch_wheel;
static int32_t touch_wheel_pending;
static uint64_t touch_wheel_ready_ns;
static uint64_t touch_cursor_context;
static int touch_game_active, touch_game_seen, touch_game_logged;
static int touch_vehicle = -1;
static uint32_t touch_game_snapshot[4];
extern int void_touch_game_read(uint32_t out[4]) __attribute__((weak));
extern int void_touch_gamepad_present(void) __attribute__((weak));
extern int void_touch_ui_mouse(uint32_t out[2]) __attribute__((weak));
extern int void_touch_ui_position(int x, int y) __attribute__((weak));
extern int void_touch_ui_button_state(void) __attribute__((weak));
extern void void_bioshock_settings_poll(void) __attribute__((weak));
extern int void_touch_ui_control(void) __attribute__((weak));
extern int void_touch_ui_scroll(int steps) __attribute__((weak));
extern int void_machine_is_owned(void) __attribute__((weak));
static void touch_observe_game(void);
static void weapon_sample_script(void);
/* A real right button, LT, R3 or D-pad up was down since void_input_touch_weapons() was last asked. */
static int physical_aim_seen;
static uint32_t pad_rumble;
static uint64_t pad_rumble_until, pad_fire_until;
static void cryo_observe_input_mode(void);
static void touch_reset_locked(void);
static int touch_releasing;
static int ui_logical_x, ui_logical_y, ui_waiting, ui_wait_x, ui_wait_y;
static uint32_t ui_wait_epoch;
static uint64_t ui_logical_context, ui_wait_context, ui_wait_started;
static int ui_probe_status=-1,ui_scroll_pending;
static uint64_t ui_probe_context;
static uint32_t ui_probe_epoch;
static int ui_target_clear;
static uint32_t ui_ack_x, ui_ack_y;
static uint64_t ui_ack_context;
static int ui_ack_valid;
static int ui_button_waiting, ui_button_expected, ui_button_x, ui_button_y;
static uint32_t ui_button_epoch;
static uint64_t ui_button_context, ui_button_started;
#define UI_PROBE UINT32_C(0x40000000)
#define UI_SCROLL UINT32_C(0x40000001)
#define UI_SCROLL_ACK UINT32_C(0x40000002)
#define UI_END UINT32_C(0x40000003)
/* Pressed since the last snapshot: a tap shorter than a frame (a touch
 * button, a slow map frame) is still seen once by a game that polls with
 * GetDeviceState, as GetAsyncKeyState's "pressed since" bit does on Windows. */
static uint8_t dik_latched[256], mouse_latched[8];
static int32_t mouse_dx, mouse_dy, mouse_dz;
static uint8_t mouse_buttons[8];
static uint32_t sequence;

#define RING 256
typedef struct { void_input_event e[RING]; uint8_t touch[RING]; int head, count, overflow; } ring_t;
static ring_t key_ring, mouse_ring;

typedef struct { uint32_t msg, wparam, lparam; int touch; uint64_t context; } pending_t;
static pending_t pending[512];
static int pending_count;
static int ui_message(uint32_t message)
{ return (message>=UI_PROBE && message<=UI_END) || (message>=0x200u && message<=0x208u); }

static void clip_bounds_locked(int32_t rect[4])
{
    rect[0] = rect[1] = 0; rect[2] = screen_w; rect[3] = screen_h;
    if (!cursor_clip_active) return;
    if (cursor_clip[0] > rect[0]) rect[0] = cursor_clip[0];
    if (cursor_clip[1] > rect[1]) rect[1] = cursor_clip[1];
    if (cursor_clip[2] < rect[2]) rect[2] = cursor_clip[2];
    if (cursor_clip[3] < rect[3]) rect[3] = cursor_clip[3];
    if (rect[0] > rect[2] || rect[1] > rect[3]) {
        rect[0] = rect[1] = 0; rect[2] = screen_w; rect[3] = screen_h;
    }
}

static void clamp_point_locked(int64_t x, int64_t y, int *out_x, int *out_y)
{
    int32_t rect[4]; clip_bounds_locked(rect);
    /* Ordered branches reproduce Win32's zero-width rectangle behavior:
     * below left maps to left; at/above right maps to right-1. */
    if (x < rect[0]) x = rect[0]; else if (x >= rect[2]) x = (int64_t)rect[2] - 1;
    if (y < rect[1]) y = rect[1]; else if (y >= rect[3]) y = (int64_t)rect[3] - 1;
    *out_x = x < 0 ? 0 : x >= screen_w ? screen_w - 1 : (int)x;
    *out_y = y < 0 ? 0 : y >= screen_h ? screen_h - 1 : (int)y;
}

static void clamp_cursor_locked(int64_t x, int64_t y)
{
    clamp_point_locked(x,y,&cursor_x,&cursor_y);
}

/* Private user32/input interface: host pointers, no new shared header. */
int void_input_clip_cursor(const int32_t *rect)
{
    if (rect && (rect[0] > rect[2] || rect[1] > rect[3])) return 0;
    pthread_mutex_lock(&input_lock);
    cursor_clip_active = rect != NULL;
    if (rect) memcpy(cursor_clip, rect, sizeof cursor_clip);
    clamp_cursor_locked(cursor_x, cursor_y);
    pthread_mutex_unlock(&input_lock);
    return 1;
}

void void_input_clip_bounds(int32_t rect[4])
{
    pthread_mutex_lock(&input_lock); clip_bounds_locked(rect); pthread_mutex_unlock(&input_lock);
}

void void_input_screen_size(int *w, int *h)
{
    pthread_mutex_lock(&input_lock);
    *w = screen_w; *h = screen_h;
    pthread_mutex_unlock(&input_lock);
}
void void_input_set_screen_size(int w, int h)
{
    if (w <= 0 || h <= 0) return;
    pthread_mutex_lock(&input_lock);
    /* Reset may follow a guest SetWindowPos, so its old render extent is a
     * stronger full-window clip reference than the already changed window. */
    if (cursor_clip_active && !cursor_clip[0] && !cursor_clip[1] &&
        cursor_clip[2] == screen_w && cursor_clip[3] == screen_h) {
        cursor_clip[2] = w; cursor_clip[3] = h;
    }
    screen_w = w; screen_h = h;
    clamp_cursor_locked(cursor_x, cursor_y);
    pthread_mutex_unlock(&input_lock);
}

void void_input_resize_window_clip(int x, int y, int old_w, int old_h, int w, int h)
{
    pthread_mutex_lock(&input_lock);
    if (cursor_clip_active && cursor_clip[0] == x && cursor_clip[1] == y &&
        cursor_clip[2] == (int64_t)x + old_w && cursor_clip[3] == (int64_t)y + old_h) {
        cursor_clip[0] = cursor_clip[1] = 0;
        cursor_clip[2] = w; cursor_clip[3] = h;
        clamp_cursor_locked(cursor_x, cursor_y);
    }
    pthread_mutex_unlock(&input_lock);
}

void void_input_cursor(uint32_t *x, uint32_t *y)
{
    pthread_mutex_lock(&input_lock);
    *x = (uint32_t)cursor_x; *y = (uint32_t)cursor_y;
    pthread_mutex_unlock(&input_lock);
}

int void_input_pointer(uint32_t *x, uint32_t *y, uint64_t *moved_ns)
{
    pthread_mutex_lock(&input_lock);
    *x = (uint32_t)cursor_x; *y = (uint32_t)cursor_y; *moved_ns = pointer_moved_ns;
    int seen = pointer_seen;
    pthread_mutex_unlock(&input_lock);
    return seen;
}

void void_input_set_cursor(int x, int y)
{
    pthread_mutex_lock(&input_lock);
    clamp_cursor_locked(x, y);
    pthread_mutex_unlock(&input_lock);
}

int16_t void_input_key_state(uint32_t vk)
{
    pthread_mutex_lock(&input_lock);
    int16_t s = (int16_t)((vk_down[vk & 0xFF] ? 0x8000 : 0) | (vk_toggle[vk & 0xFF] & 1));
    pthread_mutex_unlock(&input_lock);
    return s;
}

void void_input_set_keyboard(const uint8_t keys[256])
{
    pthread_mutex_lock(&input_lock);
    memset(dik_down, 0, sizeof dik_down);
    for (int i = 0; i < 256; ++i) {
        vk_down[i] = (uint8_t)(keys[i] >> 7);
        vk_toggle[i] = (uint8_t)(keys[i] & 1);
        uint32_t dik = void_vk_to_dik((uint32_t)i);
        if (dik) dik_down[dik] = keys[i] & 0x80;
    }
    pthread_mutex_unlock(&input_lock);
}

uint32_t void_input_vk_char(uint32_t vk)
{
    int shift = vk_down[0x10] != 0;
    if (vk >= 'A' && vk <= 'Z') return shift ? vk : vk + 32;
    if (vk >= '0' && vk <= '9') return vk;
    switch (vk) {
    case 0x20: return ' ';
    case 0x0D: return '\r';
    case 0x08: return 8;
    case 0x1B: return 27;
    case 0x09: return '\t';
    case 0xBD: return shift ? '_' : '-';
    case 0xBB: return shift ? '+' : '=';
    case 0xBE: return shift ? '>' : '.';
    case 0xBC: return shift ? '<' : ',';
    case 0xBF: return shift ? '?' : '/';
    case 0xBA: return shift ? ':' : ';';
    case 0xDE: return shift ? '"' : '\'';
    case 0xC0: return shift ? '~' : '`';
    default: return 0;
    }
}

/* Virtual key -> DirectInput scan code (DIK_*). */
uint32_t void_vk_to_dik(uint32_t vk)
{
    static const uint8_t letters[26] = {
        0x1E,0x30,0x2E,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,
        0x31,0x18,0x19,0x10,0x13,0x1F,0x14,0x16,0x2F,0x11,0x2D,0x15,0x2C };
    static const uint8_t digits[10] = { 0x0B,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A };
    if (vk >= 'A' && vk <= 'Z') return letters[vk - 'A'];
    if (vk >= '0' && vk <= '9') return digits[vk - '0'];
    if (vk >= 0x70 && vk <= 0x79) return 0x3B + (vk - 0x70);   /* F1..F10 */
    static const uint8_t numpad[10] = {0x52,0x4F,0x50,0x51,0x4B,0x4C,0x4D,0x47,0x48,0x49};
    if (vk >= 0x60 && vk <= 0x69) return numpad[vk - 0x60];
    switch (vk) {
    case 0x90: return 0x45;   /* NUMLOCK */
    case 0x91: return 0x46;   /* SCROLL */
    case 0x14: return 0x3A;   /* CAPSLOCK */
    case 0x2C: return 0xB7;   /* SYSRQ */
    case 0x6A: return 0x37;   /* MULTIPLY */
    case 0x6B: return 0x4E;   /* ADD */
    case 0x6D: return 0x4A;   /* SUBTRACT */
    case 0x6E: return 0x53;   /* DECIMAL */
    case 0x6F: return 0xB5;   /* DIVIDE */
    case 0x0C: return 0x9C;   /* NUM_ENTER (private VK, distinct from RETURN) */
    case 0x7A: return 0x57;   /* F11 */
    case 0x7B: return 0x58;   /* F12 */
    case 0x7C: return 0x64;   /* F13 (mouse Back) */
    case 0x7D: return 0x65;   /* F14 (mouse Forward) */
    case 0x1B: return 0x01;   /* ESCAPE */
    case 0x0D: return 0x1C;   /* RETURN */
    case 0x20: return 0x39;   /* SPACE */
    case 0x09: return 0x0F;   /* TAB */
    case 0x08: return 0x0E;   /* BACK */
    case 0x10: case 0xA0: return 0x2A;   /* LSHIFT */
    case 0xA1: return 0x36;   /* RSHIFT */
    case 0x11: case 0xA2: return 0x1D;   /* LCONTROL */
    case 0xA3: return 0x9D;   /* RCONTROL */
    case 0x12: case 0xA4: return 0x38;   /* LMENU */
    case 0xA5: return 0xB8;   /* RMENU */
    case 0x25: return 0xCB;   /* LEFT */
    case 0x26: return 0xC8;   /* UP */
    case 0x27: return 0xCD;   /* RIGHT */
    case 0x28: return 0xD0;   /* DOWN */
    case 0x21: return 0xC9;   /* PRIOR (Page Up) */
    case 0x22: return 0xD1;   /* NEXT (Page Down) */
    case 0x24: return 0xC7;   /* HOME */
    case 0x23: return 0xCF;   /* END */
    case 0x2D: return 0xD2;   /* INSERT */
    case 0x2E: return 0xD3;   /* DELETE */
    case 0xBD: return 0x0C;   /* MINUS */
    case 0xBB: return 0x0D;   /* EQUALS */
    case 0xC0: return 0x29;   /* GRAVE */
    case 0xBA: return 0x27;   /* SEMICOLON */
    case 0xDE: return 0x28;   /* APOSTROPHE */
    case 0xBC: return 0x33;   /* COMMA */
    case 0xBE: return 0x34;   /* PERIOD */
    case 0xBF: return 0x35;   /* SLASH */
    case 0xDB: return 0x1A;   /* LBRACKET */
    case 0xDD: return 0x1B;   /* RBRACKET */
    case 0xDC: return 0x2B;   /* BACKSLASH */
    case 0x13: return 0xC5;   /* PAUSE */
    default: return 0;
    }
}

static void ring_push(ring_t *r, uint32_t ofs, uint32_t data)
{
    /* Buffered DI history never blocks messages or immediate device state.
     * Preserve the unread prefix and report any omitted newer history. */
    if (r->count == RING) { r->overflow = 1; return; }
    void_input_event *e = &r->e[(r->head + r->count) % RING];
    r->touch[(r->head + r->count) % RING] = (uint8_t)(touch_dispatch != 0);
    e->ofs = ofs; e->data = data; e->time = void_tick_ms(); e->seq = ++sequence;
    ++r->count;
}

static void touch_wheel_flush_locked(void);

static int ring_take(ring_t *r, void_input_event *out, int max, int peek, int *overflow)
{
    pthread_mutex_lock(&input_lock);
    if (r == &mouse_ring) touch_wheel_flush_locked();
    if (r == &mouse_ring && !peek && (touch_look_x || touch_look_y)) {
        int was = touch_dispatch;
        touch_dispatch = (int)touch_epoch;
        if (touch_look_x && r->count < RING) {
            int64_t pending = touch_look_x;
            int32_t emitted = cryo_take_look_delta(&pending, touch_look_deadband);
            if (emitted) { ring_push(r, 0, (uint32_t)emitted); touch_look_x = (int32_t)pending; }
        }
        if (touch_look_y && r->count < RING) {
            int64_t pending = touch_look_y;
            int32_t emitted = cryo_take_look_delta(&pending, touch_look_deadband);
            if (emitted) { ring_push(r, 4, (uint32_t)emitted); touch_look_y = (int32_t)pending; }
        }
        touch_dispatch = was;
    }
    if (max < 0) max = 0;
    int n = r->count < max ? r->count : max;
    if (out) for (int i = 0; i < n; ++i) out[i] = r->e[(r->head + i) % RING];
    if (overflow) *overflow = r->overflow;
    if (!peek) { r->head = (r->head + n) % RING; r->count -= n; r->overflow = 0; }
    pthread_mutex_unlock(&input_lock);
    return n;
}

static void pend(uint32_t msg, uint32_t wparam, uint32_t lparam)
{
    if (pending_count < 512) {
        uint64_t context=0;
        if (touch_dispatch && !touch_releasing && touch_game_active &&
            (touch_cursor_context&3u)==3u && msg>=0x200u && msg<=0x208u)
            context=touch_cursor_context;
        pending[pending_count]=(pending_t){msg,wparam,lparam,touch_dispatch,context};++pending_count;
    }
}

static uint32_t ui_point_locked(void)
{
    if (ui_logical_context!=touch_cursor_context) {
        ui_logical_context=touch_cursor_context;
        ui_logical_x=cursor_x;ui_logical_y=cursor_y;
    }
    return ((uint32_t)(ui_logical_y&0xFFFF)<<16)|(uint32_t)(ui_logical_x&0xFFFF);
}

static int ui_near(int a, int b)
{
    return a >= b - 2 && a <= b + 2;
}

static void ui_feedback_motion_locked(int target_x, int target_y, const uint32_t xy[2])
{
    int dx = target_x - (int)xy[0], dy = target_y - (int)xy[1];
    if (ui_near(dx, 0) && ui_near(dy, 0)) return;
    int old_dispatch = touch_dispatch;
    touch_dispatch = (int)touch_epoch;
    int mx = dx < 0 ? -1 : dx > 0, my = dy < 0 ? -1 : dy > 0;
    mouse_dx += mx; mouse_dy += my;
    touch_mouse_dx += mx; touch_mouse_dy += my;
    if (mx) ring_push(&mouse_ring, 0, (uint32_t)(mx * MOUSE_SUBCOUNTS));
    if (my) ring_push(&mouse_ring, 4, (uint32_t)(my * MOUSE_SUBCOUNTS));
    touch_dispatch = old_dispatch;
}

/* WM_MOUSE* low-word flags describe the state after this event. */
static uint32_t mouse_wparam_locked(void)
{
    return (mouse_buttons[0] ? 0x0001u : 0) | (mouse_buttons[1] ? 0x0002u : 0) |
           (vk_down[0x10] ? 0x0004u : 0) | (vk_down[0x11] ? 0x0008u : 0) |
           (mouse_buttons[2] ? 0x0010u : 0) | (mouse_buttons[3] ? 0x0020u : 0) |
           (mouse_buttons[4] ? 0x0040u : 0);
}

static uint32_t ui_mouse_wparam_locked(void)
{
    uint32_t flags=mouse_wparam_locked()&~(1u|2u|16u|32u|64u);
    static const uint8_t bits[5]={1,2,16,32,64};
    for(unsigned i=0;i<5;++i)
        if(physical_buttons[i] || touch_buttons[i]) flags|=bits[i];
    return flags;
}

/* A modifier arrives as its generic VK (VK_CONTROL from a scan code or a
 * script) or a sided one; a keyboard's key is a sided key. Windows keeps the
 * sided and the generic state (GetAsyncKeyState answers both) and posts the
 * generic VK in WM_KEYDOWN/UP. */
static uint32_t key_message_vk(uint32_t vk)
{
    return vk >= 0xA0 && vk <= 0xA5 ? 0x10 + (vk - 0xA0) / 2 : vk == 0x0C ? 0x0D : vk;
}

/* The scan code alone, which is all that the game's own polling reads. */
static void dik_locked(uint32_t dik, int down)
{
    dik_down[dik] = down ? 0x80 : 0;
    if (down) (touch_dispatch ? touch_key_latched : dik_latched)[dik] = 0x80;
    ring_push(&key_ring, dik, down ? 0x80u : 0u);
}

/* From the top, so that left and right Shift, Ctrl and Alt come before the neutral ones. 0: no such virtual key. */
static uint32_t dik_to_vk(uint32_t dik)
{
    for (uint32_t vk = 255; vk && dik; --vk) if (void_vk_to_dik(vk) == dik) return vk;
    return 0;
}

static void key_locked(uint32_t vk, int down)
{
    int was = vk_down[vk];
    vk_down[vk] = (uint8_t)(down != 0);
    uint32_t message_vk = key_message_vk(vk);
#ifdef RECOMP_TRACE
    if (message_vk == 'M')
        void_log("[help-key] state down=%d was=%d touch=%d epoch=%u pending=%d",
            down, was, touch_dispatch, touch_epoch, pending_count);
#endif
    if (down && !was) vk_toggle[vk] ^= 1;
    uint32_t dik = void_vk_to_dik(vk);
    if (dik) dik_locked(dik, down);
    if (vk == 0xA0 || vk == 0xA1) vk_down[0x10] = vk_down[0xA0] | vk_down[0xA1];
    if (vk == 0xA2 || vk == 0xA3) vk_down[0x11] = vk_down[0xA2] | vk_down[0xA3];
    if (vk == 0xA4 || vk == 0xA5) vk_down[0x12] = vk_down[0xA4] | vk_down[0xA5];
    uint32_t lparam = 1u | (dik << 16) | (down ? 0u : 0xC0000000u) | (was && down ? 0x40000000u : 0u);
    pend(down ? 0x0100u : 0x0101u, message_vk, lparam);
}

void void_input_key(uint32_t vk, int down)
{
    vk &= 0xFF;
    if (vk >= 0x10 && vk <= 0x12) vk = 0xA0 + 2 * (vk - 0x10);
    pthread_mutex_lock(&input_lock);
    physical_keys[vk] = down != 0;
    uint32_t dik = void_vk_to_dik(vk);
    if (down && dik) dik_latched[dik] = 0x80;
    if (!touch_keys[vk]) key_locked(vk, down);
    pthread_mutex_unlock(&input_lock);
}

/* Immediate state, cursor and WM_MOUSEMOVE in whole counts; no DI records. */
static void mouse_cursor_locked(int dx, int dy)
{
    int old_x = cursor_x, old_y = cursor_y;
    mouse_dx += dx; mouse_dy += dy;
    if (touch_dispatch) { touch_mouse_dx += dx; touch_mouse_dy += dy; }
    clamp_cursor_locked((int64_t)cursor_x + dx, (int64_t)cursor_y + dy);
    if (cursor_x != old_x || cursor_y != old_y) pointer_moved_ns = void_monotonic_ns();
    pointer_seen = 1;
    pend(0x0200u, mouse_wparam_locked(), ((uint32_t)(cursor_y & 0xFFFF) << 16) | (uint32_t)(cursor_x & 0xFFFF));
}

static void mouse_move_locked(int dx, int dy)
{
    if (dx) ring_push(&mouse_ring, 0, (uint32_t)(dx * MOUSE_SUBCOUNTS));
    if (dy) ring_push(&mouse_ring, 4, (uint32_t)(dy * MOUSE_SUBCOUNTS));
    mouse_cursor_locked(dx, dy);
}

void void_input_mouse_move(int dx, int dy)
{
    pthread_mutex_lock(&input_lock);
    mouse_move_locked(dx, dy);
    pthread_mutex_unlock(&input_lock);
}

void void_input_mouse_warp(int x, int y)
{
    pthread_mutex_lock(&input_lock);
    int old_x = cursor_x, old_y = cursor_y;
    if (touch_game_active && (touch_cursor_context&3u)==3u) {
        clamp_point_locked(x,y,&ui_logical_x,&ui_logical_y);
        ui_logical_context=touch_cursor_context;
        pending_t event={0x200u,ui_mouse_wparam_locked(),ui_point_locked(),(int)touch_epoch,touch_cursor_context};
        /* Only undelivered adjacent moves may collapse. A DOWN/UP between
         * points must retain both targets, even for a tap shorter than Tick. */
        pending_t *last=pending_count ? &pending[pending_count-1] : NULL;
        if (last && last->msg==event.msg && last->context==event.context &&
            last->touch==event.touch && last->wparam==event.wparam) *last=event;
        else if (pending_count<464) pending[pending_count++]=event;
        else { touch_reset_locked();touch_blocked=1; }
    } else {
        clamp_cursor_locked(x, y);
        if (cursor_x != old_x || cursor_y != old_y) pointer_moved_ns = void_monotonic_ns();
        pointer_seen = 1;
        pend(0x0200u, mouse_wparam_locked(), ((uint32_t)(cursor_y & 0xFFFF) << 16) | (uint32_t)(cursor_x & 0xFFFF));
    }
    int dx = cursor_x - old_x, dy = cursor_y - old_y;
    if (dx || dy) {
        static unsigned warp_trace;
        if (warp_trace++ < 16) void_log("[cursor] warp_target=%d,%d dx=%d dy=%d", x, y, dx, dy);
    }
    mouse_dx += dx; mouse_dy += dy;
    if (touch_dispatch) { touch_mouse_dx += dx; touch_mouse_dy += dy; }
    if (dx) ring_push(&mouse_ring, 0, (uint32_t)(dx * MOUSE_SUBCOUNTS));
    if (dy) ring_push(&mouse_ring, 4, (uint32_t)(dy * MOUSE_SUBCOUNTS));
    pthread_mutex_unlock(&input_lock);
}

static void mouse_button_state_locked(int button, int down)
{
    mouse_buttons[button] = down ? 0x80 : 0;
    if (down) (touch_dispatch ? touch_mouse_latched : mouse_latched)[button] = 0x80;
    static const uint8_t vks[5] = { 0x01, 0x02, 0x04, 0x05, 0x06 };
    if (button < 5) vk_down[vks[button]] = (uint8_t)(down != 0);
    ring_push(&mouse_ring, 12u + (uint32_t)button, down ? 0x80u : 0u);
}

static void mouse_button_locked(int button, int down)
{
    int ordered=button==0 && touch_dispatch && !touch_releasing && touch_game_active && (touch_cursor_context&3u)==3u;
    /* Flash reads DirectInput before Advance. Publishing both JNI edges here
     * would bypass the same queue that holds WM_UP until Flash consumes DOWN. */
    if(!ordered) mouse_button_state_locked(button,down);
    static const uint32_t downs[3] = { 0x0201, 0x0204, 0x0207 }, ups[3] = { 0x0202, 0x0205, 0x0208 };
    uint32_t point=((uint32_t)(cursor_y&0xFFFF)<<16)|(uint32_t)(cursor_x&0xFFFF);
    if (touch_dispatch && !touch_releasing && touch_game_active && (touch_cursor_context&3u)==3u)
        point=ui_point_locked();
    if (button < 3) pend(down ? downs[button] : ups[button],
        ordered ? ui_mouse_wparam_locked() : mouse_wparam_locked(), point);
}

void void_input_mouse_button(int button, int down)
{
    if (button < 0 || button > 7) return;
    pthread_mutex_lock(&input_lock);
    physical_buttons[button] = down != 0;
    if (down && button == 1) __atomic_store_n(&physical_aim_seen, 1, __ATOMIC_RELEASE);
    if (down) mouse_latched[button] = 0x80;
    int touch_owner=button==0 && touch_game_active && (touch_cursor_context&3u)==3u ? ui_mouse_buttons[button] : touch_buttons[button];
    if (!touch_owner) mouse_button_locked(button, down);
    pthread_mutex_unlock(&input_lock);
}

void void_input_mouse_wheel(int delta)
{
    pthread_mutex_lock(&input_lock);
    mouse_dz += delta;
    ring_push(&mouse_ring, 8, (uint32_t)delta);
    pend(0x020Au, ((uint32_t)(delta & 0xFFFF) << 16) | mouse_wparam_locked(), ((uint32_t)(cursor_y & 0xFFFF) << 16) | (uint32_t)(cursor_x & 0xFFFF));
    pthread_mutex_unlock(&input_lock);
}

/* Android MotionEvent values. Kept here so the host test and Java pass the
 * same integers the platform uses. */
#define PHYS_SRC_MOUSE 0x00002002
#define PHYS_SRC_RELATIVE 0x00020004
#define PHYS_ACTION_UP 1
#define PHYS_ACTION_CANCEL 3
#define PHYS_ACTION_SCROLL 8
#define PHYS_ACTION_HOVER_MOVE 7
#define PHYS_ACTION_HOVER_EXIT 10

static int phys_mask;
static int phys_have_last;
static float phys_last_x, phys_last_y, phys_rem_x, phys_rem_y, phys_rem_w;

/* The PC key table only knows three mouse buttons. Also offer the side
 * buttons as assignable keys, including to a binding awaiting its next press. */
static void physical_button_changes(int changed, int mask)
{
    for (int b = 0; b < 5; ++b) {
        if (!(changed & (1 << b))) continue;
        int down = (mask >> b) & 1;
        void_input_mouse_button(b, down);
        if (b >= 3) void_input_key(0x7C + b - 3, down);
    }
}

int void_input_physical_mouse(int source, int action, int buttons, float rel_x, float rel_y,
                              float x, float y, float vscroll, int pointer_ui)
{
    if (source == 0) {
        pthread_mutex_lock(&input_lock);
        int changed = phys_mask;
        phys_mask = 0;
        phys_have_last = 0;
        phys_last_x = phys_last_y = phys_rem_x = phys_rem_y = phys_rem_w = 0;
        pthread_mutex_unlock(&input_lock);
        physical_button_changes(changed, 0);
        return 0;
    }
    if (!isfinite(rel_x) || !isfinite(rel_y) || !isfinite(x) || !isfinite(y) || !isfinite(vscroll)) return 0;
    if (fabsf(rel_x) > 100000.f || fabsf(rel_y) > 100000.f || fabsf(x) > 100000.f || fabsf(y) > 100000.f ||
        fabsf(vscroll) > 64.f) return 0;
    int mouse = (source & PHYS_SRC_MOUSE) == PHYS_SRC_MOUSE;
    int relative_source = (source & PHYS_SRC_RELATIVE) == PHYS_SRC_RELATIVE;
    if (!mouse && !relative_source) return 0;

    int clear = action == PHYS_ACTION_UP || action == PHYS_ACTION_CANCEL || action == PHYS_ACTION_HOVER_EXIT;
    int new_mask = clear ? 0 : (buttons & 31);
    int axes = !relative_source && (rel_x != 0.f || rel_y != 0.f);
    /* A captured relative sample is a few hundred counts. A full-screen
     * coordinate that arrives with the relative bit is not a look delta. */
    int captured = relative_source && fabsf(x) <= 2000.f && fabsf(y) <= 2000.f;
    int motion = action != PHYS_ACTION_SCROLL && action != PHYS_ACTION_HOVER_EXIT && action != PHYS_ACTION_CANCEL;
    int physical_activity = 0;
    float dx = 0.f, dy = 0.f;
    pthread_mutex_lock(&input_lock);
    if (motion) {
        if (captured) {
            dx = x;
            dy = y;
            physical_activity = x != 0.f || y != 0.f;
            phys_have_last = 0;
        } else if (axes) {
            dx = rel_x;
            dy = rel_y;
            physical_activity = rel_x != 0.f || rel_y != 0.f;
            phys_have_last = 0;
        } else if (!relative_source) {
            if (!phys_have_last) {
                phys_last_x = x;
                phys_last_y = y;
                phys_have_last = 1;
                physical_activity = action == PHYS_ACTION_HOVER_MOVE;
            } else {
                dx = x - phys_last_x;
                dy = y - phys_last_y;
                physical_activity = dx != 0.f || dy != 0.f;
                phys_last_x = x;
                phys_last_y = y;
            }
        }
    } else if (action == PHYS_ACTION_SCROLL && !relative_source && !axes) {
        phys_last_x = x;
        phys_last_y = y;
        phys_have_last = 1;
    }
    /* The menu writes the script cursor from the absolute point. Adding that
     * same step again would move the game's pointer away from it, also when
     * the sample carries relative axes, as every real mouse sample does. */
    if (pointer_ui && !captured) dx = dy = 0.f;
    phys_rem_x += dx;
    phys_rem_y += dy;
    int ix = (int)truncf(phys_rem_x);
    int iy = (int)truncf(phys_rem_y);
    if (ix > 2000) ix = 2000;
    if (ix < -2000) ix = -2000;
    if (iy > 2000) iy = 2000;
    if (iy < -2000) iy = -2000;
    phys_rem_x -= (float)ix;
    phys_rem_y -= (float)iy;
    float notches = 0.f;
    if (action == PHYS_ACTION_SCROLL) {
        phys_rem_w += vscroll;
        notches = truncf(phys_rem_w);
        phys_rem_w -= notches;
    }
    int changed = new_mask ^ phys_mask;
    phys_mask = new_mask;
    if (changed || (action == PHYS_ACTION_SCROLL && notches != 0.f)) physical_activity = 1;
    pthread_mutex_unlock(&input_lock);
    if (physical_activity) void_input_cursor_source(0);
    if (ix || iy) void_input_mouse_move(ix, iy);
    physical_button_changes(changed, new_mask);
    if (notches != 0.f) void_input_mouse_wheel((int)notches * 120);
    return 1;
}

/* The keys of the player's config.cfg, sampled in play; the port's own set until then and outside of play. */
static cryo_bindings play_bindings;
static int play_bindings_read;
static const cryo_bindings *bindings_locked(void)
{
    static cryo_bindings stock;
    if (play_bindings_read && (touch_cursor_context & 3u) == 2u) return &play_bindings;
    cryo_bind_stock_set(&stock);
    return &stock;
}

static void pad_apply_keys_locked(uint8_t keys[256]);
static void pad_apply_mouse_locked(int32_t *dx, int32_t *dy, int32_t *dz, uint8_t buttons[8]);

void void_input_keyboard_snapshot(uint8_t keys[256])
{
    touch_observe_game();
    pthread_mutex_lock(&input_lock);
    for (int i = 0; i < 256; ++i) keys[i] = dik_down[i] | dik_latched[i] | touch_key_latched[i];
    pad_apply_keys_locked(keys);
#ifdef RECOMP_TRACE
    if (keys[0x32])
        void_log("[help-key] snapshot dik=%u physical_latch=%u touch_latch=%u epoch=%u",
            dik_down[0x32], dik_latched[0x32], touch_key_latched[0x32], touch_epoch);
#endif
    memset(dik_latched, 0, sizeof dik_latched);
    memset(touch_key_latched, 0, sizeof touch_key_latched);
    pthread_mutex_unlock(&input_lock);
}

void void_input_mouse_snapshot(int32_t *dx, int32_t *dy, int32_t *dz, uint8_t buttons[8])
{
    touch_observe_game();
    pthread_mutex_lock(&input_lock);
    touch_wheel_flush_locked();
    *dx = mouse_dx; *dy = mouse_dy; *dz = mouse_dz;
    mouse_dx = mouse_dy = mouse_dz = 0;
    touch_mouse_dx = touch_mouse_dy = touch_wheel = 0;
    for (int i = 0; i < 8; ++i) buttons[i] = mouse_buttons[i] | mouse_latched[i] | touch_mouse_latched[i];
    pad_apply_mouse_locked(dx, dy, dz, buttons);
    if (cryo_menu_delay > 0) {
        if (mouse_buttons[0] || touch_buttons[0]) {
            buttons[0] = 0;
            cryo_menu_delay--;
        } else cryo_menu_delay = 0;
    }
    memset(mouse_latched, 0, sizeof mouse_latched);
    memset(touch_mouse_latched, 0, sizeof touch_mouse_latched);
    pthread_mutex_unlock(&input_lock);
}

int void_input_keyboard_events(void_input_event *out, int max, int peek) { return ring_take(&key_ring, out, max, peek, NULL); }
int void_input_mouse_events(void_input_event *out, int max, int peek) { return ring_take(&mouse_ring, out, max, peek, NULL); }
/* Private DirectInput reader: count, data and overflow acknowledgement are
 * one transaction. NULL output still obeys DIGDD_PEEK/count-query semantics. */
int void_input_buffered_events(int mouse, void_input_event *out, int max, int peek, int *overflow)
{ return ring_take(mouse ? &mouse_ring : &key_ring, out, max, peek, overflow); }

/* JNI records only intent. Original UI metadata is read by the VM-owned pump. */
static int ui_begin(uint64_t context)
{
    pthread_mutex_lock(&input_lock);
    int valid=context==touch_cursor_context && (context&3u)==3u && touch_game_active &&
        !touch_blocked && !touch_held && !physical_buttons[0] && pending_count<464;
    if (valid) {
        ui_probe_context=context;ui_probe_epoch=touch_epoch;ui_probe_status=0;
        pending[pending_count++]=(pending_t){UI_PROBE,ui_mouse_wparam_locked(),ui_point_locked(),(int)touch_epoch,context};
        touch_active_ns=void_monotonic_ns();
    }
#ifdef RECOMP_TRACE
    void_log("[ui-begin] context=%llX active=%d held=%u blocked=%d valid=%d",
        (unsigned long long)context, touch_game_active, touch_held, touch_blocked, valid);
#endif
    pthread_mutex_unlock(&input_lock);return valid;
}

static int ui_control(uint64_t context)
{
    pthread_mutex_lock(&input_lock);
    int result=context==touch_cursor_context && context==ui_probe_context &&
        ui_probe_epoch==touch_epoch && !touch_blocked ? ui_probe_status : -1;
    static unsigned control_logs;
    if (control_logs++ < 64)
        void_log("[ui-control] context=%llX probe=%d/%u epoch=%u blocked=%d result=%d",
            (unsigned long long)context, ui_probe_status, ui_probe_epoch, touch_epoch, touch_blocked, result);
    pthread_mutex_unlock(&input_lock);return result;
}

/* Probe flags: 1 a tap clicks, 2 rows follow the finger (target claimed),
 * 4 a drag adjusts the widget, 8 a tap changes the option row. Requests for
 * the claimed list: -8..8 rows, 64 highlight the row under the cursor, 65 tap
 * the option row under the cursor; 0 retires the gesture. */
#define UI_HOVER 64
#define UI_OPTION_TAP 65
static int ui_scroll(int steps,uint64_t context)
{
    pthread_mutex_lock(&input_lock);
    int command=steps==UI_HOVER || steps==UI_OPTION_TAP;
    int cost=command ? 1 : abs(steps);
    int allowed=steps==UI_OPTION_TAP ? (ui_probe_status&10)==10 : steps ? (ui_probe_status&2)!=0 : ui_probe_status>0;
    /* One unread highlight request is enough: the script reads the live cursor. */
    if (steps==UI_HOVER)
        for (int i=0;i<pending_count;++i)
            if (pending[i].msg==UI_SCROLL && pending[i].wparam==UI_HOVER && pending[i].context==context)
                allowed=0;
    int valid=(command || (steps>=-8 && steps<=8)) && context==touch_cursor_context &&
        context==ui_probe_context && ui_probe_epoch==touch_epoch && ui_probe_status>0 && allowed &&
        !touch_blocked && !touch_held && !physical_buttons[0] && pending_count<464 &&
        ui_scroll_pending+cost<=64;
    if (valid) {
        pending[pending_count++]=(pending_t){steps ? UI_SCROLL : UI_END,(uint32_t)steps,ui_point_locked(),(int)touch_epoch,context};
        ui_scroll_pending+=cost;
    }
#ifdef RECOMP_TRACE
    static unsigned scroll_logs;
    if (scroll_logs++ < 48)
        void_log("[ui-scroll] steps=%d context=%llX probe=%d/%u held=%u blocked=%d valid=%d", steps,
            (unsigned long long)context, ui_probe_status, ui_probe_epoch, touch_held, touch_blocked, valid);
#endif
    pthread_mutex_unlock(&input_lock);
    /* A highlight request already queued is not a failure of the gesture. */
    return valid || (steps==UI_HOVER && context==touch_cursor_context && ui_probe_status>0 && (ui_probe_status&2));
}

static void touch_weapon_deliver(void);
static void touch_weapon_select_deliver(void);

void void_input_pump(void)
{
    void_cryo_loadstat_poll(0);
    cryo_observe_input_mode();
    weapon_sample_script();
    touch_observe_game();
    if (void_bioshock_settings_poll) void_bioshock_settings_poll();
    touch_weapon_deliver();
    touch_weapon_select_deliver();
    pending_t local[512];
    int n=0,ui_present=0;
    pthread_mutex_lock(&input_lock);
#ifdef RECOMP_TRACE
    for (int i = 0; i < pending_count; ++i) {
        if ((pending[i].msg == 0x0100u || pending[i].msg == 0x0101u) && pending[i].wparam == 'M') {
            static unsigned pending_help_logs;
            if (pending_help_logs++ < 32)
                void_log("[help-key] queued msg=%04X touch=%d/%u context=%llX active=%d",
                    pending[i].msg, pending[i].touch, touch_epoch,
                    (unsigned long long)pending[i].context, touch_game_active);
        }
    }
#endif
    if (ui_target_clear && void_touch_ui_scroll && void_machine_is_owned && void_machine_is_owned()) {
        (void)void_touch_ui_scroll(INT32_MIN);ui_target_clear=0;
    }
    if (touch_game_active && (touch_cursor_context&3u)==3u)
        for (int i=0;i<pending_count;++i)
            if (pending[i].touch && (pending[i].context&3u)==3u &&
                ui_message(pending[i].msg)) { ui_present=1;break; }
    if (pending_count) {
        static unsigned pending_logs;
        if (pending_logs++ < 96)
            void_log("[ui-pending] msg=%08X touch=%d/%u context=%llX/%llX active=%d present=%d",
                pending[0].msg, pending[0].touch, touch_epoch,
                (unsigned long long)pending[0].context, (unsigned long long)touch_cursor_context,
                touch_game_active, ui_present);
    }
    if (!ui_present) {
        n=pending_count;
        memcpy(local,pending,sizeof(pending_t)*(size_t)n);
        pending_count=0;
        pthread_mutex_unlock(&input_lock);
        goto post_pending;
    }
    uint64_t feedback_context = touch_cursor_context;
    uint32_t feedback_epoch = touch_epoch;
    int feedback = ui_waiting, target_x = ui_wait_x, target_y = ui_wait_y;
    if (ui_button_waiting && ui_button_context == touch_cursor_context && ui_button_epoch == touch_epoch) {
        feedback = 1; target_x = ui_button_x; target_y = ui_button_y;
    }
    for (int i = 0; !feedback && i < pending_count; ++i) {
        pending_t event = pending[i];
        if (event.touch == (int)touch_epoch && event.context == touch_cursor_context && ui_message(event.msg)) {
            target_x = (uint16_t)event.lparam; target_y = (uint16_t)(event.lparam >> 16); feedback = 1;
        }
    }
    pthread_mutex_unlock(&input_lock);
    /* A render-thread Present can precede the next UI Tick. Read the original
     * SceneClient's consumed point instead of sleeping or counting presents. */
    uint32_t xy[2]={0,0};
    int owned=void_machine_is_owned && void_machine_is_owned();
    int positioned = feedback && owned && void_touch_ui_position ? void_touch_ui_position(target_x, target_y) : 0;
    owned = owned && void_machine_is_owned();
    int ack=ui_present && owned && void_touch_ui_mouse ? void_touch_ui_mouse(xy) : -1;
    int button_ack=ui_present && owned && void_touch_ui_button_state ? void_touch_ui_button_state() : -1;
    uint64_t now=ui_present && owned ? void_monotonic_ns() : 0;
    pthread_mutex_lock(&input_lock);
    if (feedback_context != touch_cursor_context || feedback_epoch != touch_epoch) {
        pthread_mutex_unlock(&input_lock); return;
    }
    if (ui_button_waiting && (ui_button_context != touch_cursor_context || ui_button_epoch != touch_epoch))
        ui_button_waiting = 0;
    if (ui_button_waiting && owned && button_ack == ui_button_expected) ui_button_waiting = 0;
    if (ui_button_waiting && owned && (button_ack < 0 || now - ui_button_started > UINT64_C(2000000000))) {
        touch_reset_locked(); touch_blocked = 1;
    }
    if (ack==1) {
        int progressed=ui_ack_valid && ui_ack_context==touch_cursor_context &&
            (ui_ack_x!=xy[0] || ui_ack_y!=xy[1]);
        if (ui_waiting && progressed) ui_wait_started=now;
        ui_ack_valid=1;ui_ack_context=touch_cursor_context;ui_ack_x=xy[0];ui_ack_y=xy[1];
    } else ui_ack_valid=0;
    if (ui_present && owned && feedback && !positioned && ack==1)
        ui_feedback_motion_locked(target_x, target_y, xy);
    if (ui_present) {
        static unsigned ui_logs;
        if (ui_logs++ < 160)
            void_log("[ui-pump] ack=%d xy=%u,%u wait=%d/%d,%d logical=%d,%d pending=%d button=%d/%d/%d", ack, xy[0], xy[1],
                ui_waiting, ui_wait_x, ui_wait_y, ui_logical_x, ui_logical_y, pending_count,
                ui_button_waiting,ui_button_expected,button_ack);
    }
    if (ui_present && owned && (ack==0 || (ui_waiting && ack==1 &&
        (!ui_near((int)xy[0], ui_wait_x) || !ui_near((int)xy[1], ui_wait_y)) &&
        now-ui_wait_started>UINT64_C(2000000000)))) {
        /* A missing publisher, clipping mismatch or stalled UI must not leave
         * its previous pressed widget held forever. This is a cancel bound,
         * never a timer which permits an unacknowledged click. */
        touch_reset_locked();touch_blocked=1;
    }
    int kept=0,blocked=0,failed=0;
    for (int i=0;i<pending_count;++i) {
        pending_t event=pending[i];
        if (event.touch && (uint32_t)event.touch!=touch_epoch) continue;
        if (event.context && event.context!=touch_cursor_context) continue;
        int ui=event.touch && (event.context&3u)==3u && ui_message(event.msg);
        if (ui && failed)continue;
        if (ui) {
            if (ui_waiting && (ui_wait_epoch!=touch_epoch || ui_wait_context!=touch_cursor_context))
                ui_waiting=0;
            if (!owned || ack<0 || blocked || ui_button_waiting || (ui_waiting && ack==1 &&
                (!ui_near((int)xy[0], ui_wait_x) || !ui_near((int)xy[1], ui_wait_y)))) {
                pending[kept++]=event;blocked=1;continue;
            }
            ui_waiting=0;
            int x=(uint16_t)event.lparam,y=(uint16_t)(event.lparam>>16);
            int moved=cursor_x!=x || cursor_y!=y;
            clamp_cursor_locked(x,y);
            if (moved) pointer_moved_ns=now;
            pointer_seen=1;
            int ready=ack==2 || (ack==1 && ui_near((int)xy[0], x) && ui_near((int)xy[1], y));
            if (!ready) {
                ui_waiting=1;ui_wait_x=x;ui_wait_y=y;
                ui_wait_epoch=touch_epoch;ui_wait_context=touch_cursor_context;ui_wait_started=now;
            }
            {
                static unsigned ui_event_logs;
                if (ui_event_logs++ < 160)
                    void_log("[ui-event] msg=%08X xy=%u,%u target=%d,%d ready=%d moved=%d blocked=%d",
                        event.msg, xy[0], xy[1], x, y, ready, moved, blocked);
            }
            if (event.msg==0x200u) {
                local[n++]=event;
                if (!ready) blocked=1;
                continue;
            }
            if (!ready || moved) {
                /* An edge without a preceding MOVE still exposes its target
                 * before waiting. Keep the edge and every later UI point. */
                pending_t move=event;move.msg=0x200u;
                if (event.msg>=UI_PROBE)move.wparam=ui_mouse_wparam_locked();
                if (event.msg==0x201u) move.wparam&=~1u;
                local[n++]=move;
                pending[kept++]=event;blocked=1;continue;
            }
            if (event.msg==UI_PROBE) {
                int control=ack==2 ? 1 : void_touch_ui_control ? void_touch_ui_control() : 1;
                if (control==0) { pending[kept++]=event;blocked=1;continue; }
                if (ui_probe_context==event.context && ui_probe_epoch==(uint32_t)event.touch)
                    ui_probe_status=control;
                continue;
            }
            if (event.msg==UI_END) {
                if (void_touch_ui_scroll)(void)void_touch_ui_scroll(INT32_MIN);
                continue;
            }
            if (event.msg==UI_SCROLL || event.msg==UI_SCROLL_ACK) {
                /* A mailbox write and its script ACK precede every later UI
                 * point, including a new gesture. No guest widget is retained
                 * by the host. Reflection cannot call back into input here. */
                int steps=event.msg==UI_SCROLL ? (int32_t)event.wparam : 0;
                int result=!physical_buttons[0] && void_touch_ui_scroll ? void_touch_ui_scroll(steps) : -1;
                if (result<0) { failed=1;continue; }
                if (result>0 && event.msg==UI_SCROLL_ACK) {
                    ui_scroll_pending-=event.wparam==UI_HOVER || event.wparam==UI_OPTION_TAP ? 1 : abs((int32_t)event.wparam);continue;
                }
                if (result>0)event.msg=UI_SCROLL_ACK;
                pending[kept++]=event;blocked=1;continue;
            }
            if(event.msg==0x201u || event.msg==0x202u) {
                int down=event.msg==0x201u;
                ui_mouse_buttons[0]=(uint8_t)down;
                if(down)touch_button_ledger[0]=1;
                if(!physical_buttons[0]) {
                    int old_dispatch=touch_dispatch;touch_dispatch=event.touch;
                    mouse_button_state_locked(0,down);
                    touch_dispatch=old_dispatch;
                }
            }
            local[n++]=event;
            if (button_ack >= 0 && (event.msg == 0x201u || event.msg == 0x202u)) {
                ui_button_waiting = 1; ui_button_expected = event.msg == 0x201u;
                ui_button_x = x; ui_button_y = y; ui_button_context = touch_cursor_context;
                ui_button_epoch = touch_epoch; ui_button_started = now;
            }
            /* Keep a later drag point out of the same pump as its DOWN/UP.
             * The normal message loop dispatches this edge before UI Tick. */
            if (ack==1) blocked=1;
        } else local[n++]=event;
    }
    pending_count=kept;
    if (failed) { touch_reset_locked();touch_blocked=1; }
    pthread_mutex_unlock(&input_lock);
post_pending:;
    uint32_t hwnd = void_window_main();
    if (!hwnd) {
        static unsigned no_window_logs;
        if (n && no_window_logs++ < 12) void_log("[input] pump has %u messages but no main window", n);
        return;
    }
    for (int i = 0; i < n; ++i) {
        if (local[i].wparam == 13 && (local[i].msg == 0x0100u || local[i].msg == 0x0101u))
            void_log("[input] pump Enter msg=%04X hwnd=%08X", local[i].msg, hwnd);
        if (local[i].msg>=UI_PROBE && local[i].msg<=UI_END)continue;
        if (local[i].touch && (uint32_t)local[i].touch != __atomic_load_n(&touch_epoch, __ATOMIC_ACQUIRE)) continue;
        if (local[i].context && local[i].context != __atomic_load_n(&touch_cursor_context, __ATOMIC_ACQUIRE)) continue;
        if (local[i].msg == 0x0100u || local[i].msg == 0x0101u) {
            /* Decide and record under the lock a reset holds: a reset either
             * sees this DOWN as delivered or drops it as stale. A touch UP the
             * guest has no DOWN for is a repeated ledger release; drop it. */
            uint32_t vk = local[i].wparam & 0xFFu;
            pthread_mutex_lock(&input_lock);
            int deliver = (!local[i].touch || (uint32_t)local[i].touch == touch_epoch) &&
                          !(local[i].touch && local[i].msg == 0x0101u && !guest_key_down[vk]);
            if (deliver) guest_key_down[vk] = local[i].msg == 0x0100u;
#ifdef RECOMP_TRACE
            if (vk == 'M')
                void_log("[help-key] pump msg=%04X touch=%d epoch=%u deliver=%d",
                    local[i].msg, local[i].touch, touch_epoch, deliver);
#endif
            pthread_mutex_unlock(&input_lock);
            if (!deliver) continue;
        }
        void_post_message(hwnd, local[i].msg, local[i].wparam, local[i].lparam);
    }
}

static int text_queue(const uint16_t *text, int length, uint64_t context)
{
    pthread_mutex_lock(&input_lock);
    uint64_t current=__atomic_load_n(&touch_cursor_context, __ATOMIC_RELAXED);
    if (!touch_game_active || (current&3u)!=3u || context!=current || pending_count>512-length) {
        pthread_mutex_unlock(&input_lock);return 0;
    }
    /* Text belongs to the UI scene, independently of pointer-cancel epochs. */
    for (int i=0;i<length;++i)pending[pending_count++]=(pending_t){0x0102u,text[i],1,0,context};
    pthread_mutex_unlock(&input_lock);return 1;
}

static int text_submit(const uint16_t *text, int length, uint64_t context)
{
    if (length<0 || length>256 || (length&&!text)) return 0;
    for (int i=0;i<length;++i) {
        uint16_t value=text[i];
        if (value<32 || (value>=0x7F && value<=0x9F) || value==0x2028 || value==0x2029) return 0;
        if (value>=0xD800 && value<=0xDBFF) {
            if (++i>=length || text[i]<0xDC00 || text[i]>0xDFFF) return 0;
        } else if (value>=0xDC00 && value<=0xDFFF) return 0;
    }
    return text_queue(text,length,context);
}

static int text_delete(int before, uint64_t context)
{
    if (before<0 || before>256) return 0;
    pthread_mutex_lock(&input_lock);
    uint64_t current=__atomic_load_n(&touch_cursor_context,__ATOMIC_RELAXED);
    if (!touch_game_active || (current&3u)!=3u || context!=current || pending_count>512-before*2) {
        pthread_mutex_unlock(&input_lock);return 0;
    }
    uint32_t parameter=1u|(void_vk_to_dik(8)<<16);
    for (int i=0;i<before;++i) {
        pending[pending_count++]=(pending_t){0x0100u,8,parameter,0,context};
        pending[pending_count++]=(pending_t){0x0101u,8,parameter|0xC0000000u,0,context};
    }
    pthread_mutex_unlock(&input_lock);return 1;
}

static void touch_key_locked(uint32_t vk, int down)
{
    touch_keys[vk] = down != 0;
    if (down) touch_key_ledger[vk] = 1;
    if (!physical_keys[vk]) key_locked(vk, down);
}

static void touch_button_locked(int button, int down)
{
    touch_buttons[button] = down != 0;
    if (button == 0 && cryo_mode == 3 && !touch_game_active)
        cryo_menu_delay = down ? 2 : 0;
    /* Native UI touch packets accept only LMB; other buttons keep their
     * existing immediate path rather than entering the LMB ACK protocol. */
    int ui=button==0 && touch_game_active && (touch_cursor_context&3u)==3u;
    if (down && !ui) touch_button_ledger[button] = 1;
    /* The ledger alone releases published UI ownership during a reset. An
     * intent cancelled before its DOWN was published must not generate UP. */
    if(ui && touch_releasing)return;
    if (ui || !physical_buttons[button]) mouse_button_locked(button, down);
}

/* What each bit of the touch mask (0-31) and each direction of the stick (32-35) holds down. The release has to match
 * the press, although the bindings or the offer of Use may have changed in between. */
static uint8_t touch_codes[36];
static uint32_t touch_aim_presses;
static uint8_t touch_aim_code, touch_aim_offered;

static void touch_code_locked(unsigned source, uint8_t code, int down)
{
    if (!down) code = touch_codes[source];
    touch_codes[source] = 0;
    int shared = 0;
    for (unsigned i = 0; code && i < sizeof touch_codes; ++i) shared |= touch_codes[i] == code;
    if (down) touch_codes[source] = code;
    if (!code || shared) return;
    if (code >= CRYO_KEY_LMB && code <= CRYO_KEY_MMB) touch_button_locked(code - CRYO_KEY_LMB, down);
    else if (code == CRYO_KEY_WHEEL_UP || code == CRYO_KEY_WHEEL_DOWN) {
        if (down) touch_wheel_pending += code == CRYO_KEY_WHEEL_UP ? 120 : -120;
    } else {
        uint32_t dik = cryo_key_dik(code), vk = dik_to_vk(dik);
        if (vk) touch_key_locked(vk, down);
        else if (dik) dik_locked(dik, down);
    }
}

/* Cryostasis walks only from the DirectInput keyboard; it never polls the
 * virtual XInput pad the stick feeds. Mirror the stick as the movement keys
 * (y is up-positive) with hysteresis so a stick near a threshold does not
 * chatter. Bits: 0 forward, 1 backward, 2 left, 3 right. */
static uint8_t touch_move_held;

static void touch_move_keys_locked(float x, float y)
{
    const float axis[4] = {y, -y, -x, x};
    uint8_t want = 0;
    for (int i = 0; i < 4; ++i)
        if (axis[i] > ((touch_move_held >> i & 1u) ? 0.2f : 0.3f)) want |= (uint8_t)(1u << i);
    uint8_t changed = want ^ touch_move_held;
    for (unsigned i = 0; i < 4; ++i)
        if (changed >> i & 1u) touch_code_locked(32 + i, bindings_locked()->code[CRYO_ACT_FORWARD + i], want >> i & 1u);
    touch_move_held = want;
}

static void touch_actions_locked(uint32_t mask)
{
    uint32_t changed = touch_held ^ mask;
    for (unsigned bit = 0; bit < TOUCH_ACTION_BITS; ++bit) {
        if (!(changed & (1u << bit))) continue;
        int down = (mask & (1u << bit)) != 0;
        int action = cryo_bind_touch_action(bit);
        if (action >= 0) {
            const cryo_bindings *bound = bindings_locked();
            uint8_t code = bound->code[action];
            if (bit == 1) {
                int offered = use_wanted();
                code = cryo_bind_aim(bound, offered);
                if (down) { touch_aim_code = code; touch_aim_offered = (uint8_t)offered; ++touch_aim_presses; }
            }
            if (bit == 4 || bit == 23) void_log("[touch-key] bit=%u down=%d code=%u", bit, down, down ? code : touch_codes[bit]);
            touch_code_locked(bit, code, down);
        } else if (bit == 7) touch_key_locked(27, down);
    }
    touch_held = mask;
}

static void touch_wheel_flush_locked(void)
{
    if (!touch_wheel_pending) return;
    /* The original wheel script indexes the old ActiveHoldable while a new weapon unequips. */
    if (__atomic_load_n(&touch_weapon_slots, __ATOMIC_ACQUIRE) & (1u << 22)) return;
    uint64_t now = void_monotonic_ns();
    if (now < touch_wheel_ready_ns) return;
    int delta = touch_wheel_pending > 0 ? 120 : -120;
    touch_wheel_pending -= delta;
    touch_wheel_ready_ns = now + UINT64_C(25000000); /* Separate repeated buffered reads in one engine tick. */
    mouse_dz += delta; touch_wheel += delta;
    int was = touch_dispatch;
    touch_dispatch = (int)touch_epoch;
    ring_push(&mouse_ring, 8, (uint32_t)delta);
    pend(0x020Au, ((uint32_t)(delta & 0xFFFF) << 16) | mouse_wparam_locked(),
         ((uint32_t)(cursor_y & 0xFFFF) << 16) | (uint32_t)(cursor_x & 0xFFFF));
    touch_dispatch = was;
}

static void touch_remove_events_locked(ring_t *ring)
{
    int count = 0;
    for (int i = 0; i < ring->count; ++i) {
        int src = (ring->head + i) % RING, dst = (ring->head + count) % RING;
        if (ring->touch[src]) continue;
        ring->e[dst] = ring->e[src]; ring->touch[dst] = 0; ++count;
    }
    ring->count = count;
}

static void touch_reset_locked(void)
{
    aim_target.stamp = aim_swipe_at = 0;
    aim_swipe_distance = 0.f;
    __atomic_add_fetch(&touch_epoch, 1, __ATOMIC_RELEASE);
    touch_dispatch = (int)touch_epoch;
    ui_waiting=0;ui_logical_context=0;ui_ack_valid=0;ui_button_waiting=0;
    ui_probe_status=-1;ui_probe_context=0;ui_probe_epoch=0;ui_scroll_pending=0;
    ui_target_clear=1;
    touch_releasing=1;
    touch_remove_events_locked(&key_ring); touch_remove_events_locked(&mouse_ring);
    int count = 0;
    for (int i = 0; i < pending_count; ++i) if (!pending[i].touch) pending[count++] = pending[i];
    pending_count = count;
    touch_actions_locked(0);
    touch_move_keys_locked(0, 0);
    /* Re-issue neutral for the release ledger even after repeated cancels:
     * a preceding generation's UP may already be in a consumer's local queue.
     * Window-message keys are re-released only while the guest's queue holds
     * their DOWN without an UP; the pump drops any remaining duplicate. */
    /* shortcut: an original UI widget which already consumed DOWN may treat
     * this UP as OnClicked. Preserve the existing release ledger until the
     * original focus/capture cancellation route is verified; no UI cancel
     * side-effect acceptance is claimed by the host ownership fixtures. */
    for (unsigned i = 0; i < 256; ++i)
        if (touch_key_ledger[i] && guest_key_down[key_message_vk(i)] && !physical_keys[i]) key_locked(i, 0);
    for (unsigned i = 0; i < 8; ++i)
        if (touch_button_ledger[i] && !physical_buttons[i]) mouse_button_locked((int)i, 0);
    memset(ui_mouse_buttons,0,sizeof ui_mouse_buttons);
    memset(touch_key_latched, 0, sizeof touch_key_latched);
    memset(touch_mouse_latched, 0, sizeof touch_mouse_latched);
    mouse_dx -= touch_mouse_dx; mouse_dy -= touch_mouse_dy; mouse_dz -= touch_wheel;
    touch_mouse_dx = touch_mouse_dy = touch_wheel = 0;
    touch_wheel_pending = 0; touch_wheel_ready_ns = 0;
    touch_remainder_x = touch_remainder_y = 0;
    touch_look_x = touch_look_y = touch_whole_x = touch_whole_y = 0;
    if (touch_connected || touch_stick_x || touch_stick_y || touch_pad_buttons || touch_right_x || touch_right_y)
        ++touch_packet;
    touch_connected = 0; touch_stick_x = touch_stick_y = 0;
    touch_move_x = touch_move_y = 0;
    touch_pad_buttons = 0; touch_right_x = touch_right_y = 0;
    /* A cancelled swipe must not leave the original bar showing its preview. */
    if (weapon_previewing) { weapon_pending = 3u << 8; weapon_previewing = 0; }
    weapon_select_pending=-1;
    touch_blocked = 0; touch_dispatch = 0;touch_releasing=0;
}

void void_input_touch_reset(void)
{
    pthread_mutex_lock(&input_lock); touch_reset_locked(); pthread_mutex_unlock(&input_lock);
}

static void touch_observe_game(void)
{
    if (!void_touch_game_read) return;
    uint32_t snapshot[4], details[2] = {0, 0};
    int result=void_touch_game_read(snapshot);
    if (result < 0) return; /* Android lifecycle snapshots do not own the VM. */
    if (result > 0 && void_touch_game_details) (void)void_touch_game_details(details);
    __atomic_store_n(&touch_weapon_slots, details[0], __ATOMIC_RELEASE);
    __atomic_store_n(&touch_vehicle_flags, details[1], __ATOMIC_RELEASE);
    int log_context=0;
    pthread_mutex_lock(&input_lock);
    static int previously_enabled = 1;
    int enabled = touch_controls_enabled();
    if (enabled != previously_enabled) {
        touch_reset_locked();
        previously_enabled = enabled;
    }
    if (result > 0) {
        if (!touch_game_active || memcmp(snapshot, touch_game_snapshot, sizeof snapshot)) {
            touch_reset_locked();
            memcpy(touch_game_snapshot, snapshot, sizeof snapshot);
            touch_game_active=touch_game_seen=1;
            __atomic_store_n(&touch_vehicle, (int)snapshot[2], __ATOMIC_RELEASE);
            uint64_t before=__atomic_load_n(&touch_cursor_context, __ATOMIC_RELAXED);
            uint64_t flags=snapshot[0]==1 ? 2u : snapshot[0]==2 ? 3u : 1u;
            __atomic_store_n(&touch_cursor_context, (((before>>2)+1)<<2)|flags, __ATOMIC_RELEASE);
        }
        if (!touch_game_logged && snapshot[0]) { touch_game_logged=1;log_context=1; }
    } else if (touch_game_active) {
        touch_reset_locked();touch_game_active=0;
        __atomic_store_n(&touch_vehicle, -1, __ATOMIC_RELEASE);
        uint64_t before=__atomic_load_n(&touch_cursor_context, __ATOMIC_RELAXED);
        __atomic_store_n(&touch_cursor_context, (((before>>2)+1)<<2)|1u, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&input_lock);
    if (log_context)
        void_log("[touch] script context mode=%u epoch=%u vehicle=%u viewport=%08X",
                 snapshot[0], snapshot[1], snapshot[2], snapshot[3]);
}

static void weapon_publish(uint32_t selection,uint64_t types)
{
    __atomic_store_n(&weapon_types,types,__ATOMIC_RELEASE);
    __atomic_store_n(&weapon_selection,selection,__ATOMIC_RELEASE);
}

/* One line with the script variables that decide whether the game takes a press. */
static void script_state_log(const char *what, const char *names, const void *values, uint32_t count)
{
    static const char *const wanted[] = { "lock_controls", "lock_player", "lock_player_use", "extcameramode", "movie_mode", "game_paused",
        "use_picture", "use_locked", "use_zoom_state", "use.show", "weaponshowuse", "allow_use_zone", "allow_keepobj", "keep_obj",
        "zoom_power", "playercurrentweapon" };
    char line[512];
    size_t n = 0;
    line[0] = 0;
    for (unsigned i = 0; i < sizeof wanted / sizeof *wanted && n < sizeof line - 48; ++i) {
        float value;
        int index = cryo_input_variable_index(names, count, wanted[i], -1);
        if (index < 0) continue;
        memcpy(&value, (const char *)values + (uint32_t)index * 4, 4);
        n += (size_t)snprintf(line + n, sizeof line - n, " %s=%g", wanted[i], (double)value);
    }
    void_log("%s%s", what, line);
}

/* For the log of a player whose phone we do not have: does a press of the button or of the stick do anything? */
extern int void_cryo_player_pose(float pos[3], float angle[2]) __attribute__((weak));
static void input_diagnose(const char *names, const void *values, uint32_t count)
{
    static uint32_t presses;
    static unsigned use_samples, use_logs, move_samples, move_logs;
    static float start[3];
    char what[96];
    pthread_mutex_lock(&input_lock);
    uint32_t pressed = touch_aim_presses;
    unsigned code = touch_aim_code, offered = touch_aim_offered, held = touch_held >> 1 & 1u, stick = touch_move_held;
    pthread_mutex_unlock(&input_lock);
    if (pressed != presses) { presses = pressed; use_samples = 0; if (offered && use_logs < 60) ++use_logs, use_samples = 5; }
    if (use_samples && (--use_samples == 4 || !use_samples)) {
        snprintf(what, sizeof what, "[use] press %u code=%u held=%u %s", pressed, code, held, use_samples ? "now" : "after 0.5 s");
        script_state_log(what, names, values, count);
    }
    float pos[3], angle[2];
    if (!stick || !void_cryo_player_pose || !void_cryo_player_pose(pos, angle)) { move_samples = 0; return; }
    if (!move_samples++) memcpy(start, pos, sizeof start);
    if (move_samples != 20 || move_logs >= 20) return;
    float moved = fabsf(pos[0] - start[0]) + fabsf(pos[1] - start[1]) + fabsf(pos[2] - start[2]);
    if (moved >= 4.f && move_logs) return;      /* the first walk is logged in any case: the stick works there */
    ++move_logs;
    snprintf(what, sizeof what, "[move] stick %X held 2 s, moved %.1f, pos=%.0f,%.0f,%.0f", stick, (double)moved,
             (double)pos[0], (double)pos[1], (double)pos[2]);
    script_state_log(what, names, values, count);
}

/* The game polls the keys of config.cfg, so the port has to press those. One without a key gets one here: the game
 * itself fills them only from config.cfg or from the button of its own options page. */
static void bindings_sample(const char *names, const void *values, uint32_t values_at, uint32_t count)
{
    static cryo_bindings_reader reader;
    static cryo_bindings logged;
    static unsigned logs;
    cryo_bindings now;
    /* The options page left while a row waits for its new key: the exe would take the first press in the level for it
     * (sub_46A8F0). A tap does that easily, as the page takes the left mouse button for a key too. */
    const uint32_t waiting = 0x006DC7E8u;
    if (void_vm_writable(waiting, 4) && MEM32(waiting)) {
        uint32_t row = MEM32(waiting);
        float mark = 0;
        if (row >= values_at && row < values_at + count * 4u && void_vm_writable(row, 4)) memcpy(&mark, (const void *)ADDR(row), 4);
        if (mark == CRYO_KEY_WAITING) MEM32(row) = 0;       /* no key, instead of a wait that never ends */
        MEM32(waiting) = 0;
        void_log("[bind] the wait for a new key ended with the menu");
    }
    memset(&now, 0, sizeof now);
    cryo_bind_decode(&reader, names, values, count, &now);
    uint32_t repaired = cryo_bind_repair(&now);
    for (int act = 0; act < CRYO_ACT_COUNT; ++act) {
        if (!(repaired >> act & 1u)) continue;
        uint32_t at = values_at + (uint32_t)reader.index[act] * 4u, bits;
        float value = now.code[act];
        memcpy(&bits, &value, sizeof bits);
        if (reader.index[act] >= 0 && void_vm_writable(at, 4)) MEM32(at) = bits;
        else now.code[act] = 0;
    }
    pthread_mutex_lock(&input_lock);
    play_bindings = now;
    play_bindings_read = 1;
    /* A stick held since before the first sample, or through a repair, goes over to the key that counts now. */
    if ((touch_cursor_context & 3u) == 2u) for (unsigned i = 0; i < 4; ++i) {
        if (!(touch_move_held >> i & 1u) || touch_codes[32 + i] == now.code[CRYO_ACT_FORWARD + i]) continue;
        int dispatch = touch_dispatch;
        touch_dispatch = (int)touch_epoch;
        uint8_t before = touch_codes[32 + i];
        touch_code_locked(32 + i, 0, 0);
        if (cryo_key_dik(before) && !touch_keys[dik_to_vk(cryo_key_dik(before))]) touch_key_latched[cryo_key_dik(before)] = 0;
        touch_code_locked(32 + i, now.code[CRYO_ACT_FORWARD + i], 1);
        touch_dispatch = dispatch;
    }
    pthread_mutex_unlock(&input_lock);
    if (logs >= 32 || (logs && !memcmp(&now, &logged, sizeof now))) return;
    ++logs;
    logged = now;
    char line[640], name[32];
    size_t n = 0;
    line[0] = 0;
    for (int i = 0; i < CRYO_BIND_COUNT && n < sizeof line - 48; ++i)
        n += (size_t)snprintf(line + n, sizeof line - n, " %s=%u%s", cryo_bind_name(i, name) + 9, now.code[i],
                              i < CRYO_ACT_COUNT && repaired >> i & 1u ? "(new)" : "");
    void_log("[bind] %s zoom_as_use=%d%s", now.known ? "from the game" : "not found, own set", now.zoom_as_use, line);
}

/* The PC game issues no XInput vibration. A smaller magazine on the same
 * firearm confirms the pad fired; pulling RT on empty gives no kick. */
static void pad_recoil(uint64_t now, uint32_t selection, uint32_t ammo)
{
    uint32_t before = __atomic_load_n(&weapon_ammo_state, __ATOMIC_RELAXED);
    uint32_t previous = __atomic_load_n(&weapon_selection, __ATOMIC_RELAXED);
    if (!ammo || !before || ((selection ^ previous) & (63u << 10)) ||
        (ammo & 511u) >= (before & 511u)) return;
    pthread_mutex_lock(&input_lock);
    if (now < pad_fire_until && (touch_cursor_context & 3u) == 2u) {
        pad_rumble = UINT32_C(0x38008000);
        pad_rumble_until = now + UINT64_C(80000000);
    }
    pthread_mutex_unlock(&input_lock);
}

/* Called only by the VM-owned pump; the script table is rebuilt with each level. */
static void weapon_sample_script(void)
{
    static cryo_weapon_reader reader;
    static cryo_use_hold use_hold;
    static int use_logged=-2;
    int in_level=0,usable=0;
    unsigned aim=0;
    const uint32_t names=0x087C1998u,values=0x087E1998u;
    uint64_t now=void_monotonic_ns(),types=CRYO_WEAPON_TYPES_EMPTY;
    uint32_t selection=CRYO_WEAPON_EMPTY,ammo_state=0;
    if(now<weapon_sample_at||now-weapon_sample_at<UINT64_C(100000000))return;
    weapon_sample_at=now;
    if(void_machine_is_owned&&void_machine_is_owned()&&cryo_mode==2&&void_vm_readable(0x087E5998u,4)) {
        uint32_t count=MEM32(0x087E5998u);
        if(count&&count<=4096&&void_vm_readable(names,count*32)&&void_vm_readable(values,count*4)&&
           cryo_weapon_decode(&reader,(const char *)ADDR(names),(const void *)ADDR(values),count,&selection,&types)) {
            ammo_state=cryo_weapon_ammo_decode((const char *)ADDR(names),(const void *)ADDR(values),count,selection);
            in_level=1;
            usable=cryo_weapon_usable(&reader,(const char *)ADDR(names),(const void *)ADDR(values),count);
            aim=cryo_weapon_aim(&reader,(const char *)ADDR(names),(const void *)ADDR(values),count);
            if((usable<0)!=use_logged) {
                use_logged=usable<0;
                void_log("[touch] use icon: state variables %s",usable<0?"missing, icon off":"found");
            }
            bindings_sample((const char *)ADDR(names),(const void *)ADDR(values),values,count);
            input_diagnose((const char *)ADDR(names),(const void *)ADDR(values),count);
        }
    }
    __atomic_store_n(&weapon_use_shown,cryo_use_step(&use_hold,in_level,usable),__ATOMIC_RELEASE);
    __atomic_store_n(&weapon_aim_state,aim,__ATOMIC_RELEASE);
    pad_recoil(now, selection, ammo_state);
    __atomic_store_n(&weapon_ammo_state,ammo_state,__ATOMIC_RELEASE);
    weapon_publish(selection,types);
}

uint64_t void_input_touch_weapons(void)
{
    /* Bits 0-9 owned slots, 10-15 current type, 16-19 selected slot, 20-27 map unload count, 28 Use offered,
     * 29 the game aims, 30 script camera, 31 a usable object in view, 32 the physical aim button was pressed,
     * 33 the game holds the weapon down for a bolt or a reload. */
    uint32_t aim=__atomic_load_n(&weapon_aim_state,__ATOMIC_ACQUIRE);
    return (uint64_t)(aim>>3&1u)<<33|(uint64_t)(__atomic_exchange_n(&physical_aim_seen,0,__ATOMIC_ACQ_REL)!=0)<<32|
           (uint32_t)(__atomic_load_n(&weapon_selection,__ATOMIC_ACQUIRE)|(__atomic_load_n(&level_unloads,__ATOMIC_ACQUIRE)&255u)<<20|
                 (uint32_t)(__atomic_load_n(&weapon_use_shown,__ATOMIC_ACQUIRE)!=0)<<28|
                 (aim&7u)<<29);
}

int64_t void_input_touch_weapon_types(void)
{
    return (int64_t)__atomic_load_n(&weapon_types,__ATOMIC_ACQUIRE);
}

uint32_t void_input_touch_ammo(void)
{
    return __atomic_load_n(&weapon_ammo_state,__ATOMIC_ACQUIRE);
}

int void_input_touch_weapon_select(int slot,uint64_t context)
{
    if(slot<=-100&&slot>=-109)slot=-100-slot;
    if(slot<0||slot>9)return 0;
    pthread_mutex_lock(&input_lock);
    uint32_t selection=__atomic_load_n(&weapon_selection,__ATOMIC_ACQUIRE);
    int valid=context==touch_cursor_context&&cryo_mode==2&&(context&3u)==2u&&
        (selection&(1u<<slot));
    if(valid){weapon_select_pending=slot;weapon_select_context=context;}
    pthread_mutex_unlock(&input_lock);
    return valid;
}

static void cryo_publish_mode_locked(int mode)
{
    uint64_t previous = __atomic_load_n(&touch_cursor_context, __ATOMIC_RELAXED);
    cryo_mode = mode;
    if ((int)(previous & 3u) == mode) return;
    pad_fire_until = pad_rumble_until = 0;
    touch_reset_locked();
    __atomic_store_n(&touch_cursor_context, (((previous >> 2) + 1) << 2) | (uint64_t)mode, __ATOMIC_RELEASE);
}

/* A ShowCursor blink is deliberately not a mode signal in this game. */
void void_input_cursor_visible(int shown) { (void)shown; }

static cryo_input_names input_names;    /* used by the owner of the machine only */
static cryo_input_signals cryo_loadstat_signals(void)
{
    cryo_input_signals signals = {-1, -1, -1, -1};
    if (void_vm_readable(0x087E5998u, 4)) {
        uint32_t count = MEM32(0x087E5998u);
        if (count && count <= 4096 && void_vm_readable(0x087C1998u, count * 32)
            && void_vm_readable(0x087E1998u, count * 4))
            signals = cryo_input_decode_cached(&input_names, (const char *)ADDR(0x087C1998u),
                                               (const void *)ADDR(0x087E1998u), count);
        else input_names.count = 0;
    }
    return signals;
}

/* A save load inside a level runs on the game thread: the 50 ms sampler of the input mode never sees it, the poll at
 * every file open does. Both run while they own the machine. */
static void cryo_note_unload(cryo_input_signals s)
{
    static int running;
    if (cryo_input_unload_step(&running, s)) __atomic_add_fetch(&level_unloads, 1, __ATOMIC_RELEASE);
}

/* The main guest backedge also polls: loading need not pump input. */
void void_cryo_loadstat_poll(int force)
{
    static uint64_t next_sample;
    if (!__atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED) ||
        !void_machine_is_owned || !void_machine_is_owned()) return;
    uint64_t now = void_monotonic_ns() / UINT64_C(1000000);
    if (!force && now < next_sample) return;
    next_sample = now + 50;
    cryo_input_signals s = cryo_loadstat_signals();
    cryo_note_unload(s);
    cryo_ls_observe(s.loaded, s.initialized, s.menu, s.pointer);
}

static int cursor_touch_owned = 1;
static cryo_input_edge flashlight_pickup_edge;
static int flashlight_pickup_pending;

void void_input_cursor_source(int touch)
{
    __atomic_store_n(&cursor_touch_owned, touch != 0, __ATOMIC_RELEASE);
}

static void cryo_publish_script_cursor(uint32_t count)
{
    const uint32_t names = 0x087C1998u, values = 0x087E1998u;
    if (!count || count > 4096 || !void_vm_readable(names, count * 32) ||
        !void_vm_writable(values, count * 4)) return;
    if (input_names.count != count) cryo_input_find(&input_names, (const char *)ADDR(names), count);
    int cursor_hide_index = input_names.index[CRYO_NAME_HIDE], cursor_touch_index = input_names.index[CRYO_NAME_TOUCH];
    float touching = __atomic_load_n(&cursor_touch_owned, __ATOMIC_ACQUIRE) ? 1.f : 0.f;
    uint32_t touch_bits;
    memcpy(&touch_bits, &touching, sizeof touch_bits);
    if (cursor_touch_index >= 0)
        MEM32(values + (uint32_t)cursor_touch_index * 4) = touch_bits;
    if (cursor_hide_index < 0) return;
    MEM32(values + (uint32_t)cursor_hide_index * 4) = touch_bits;
}

static void cryo_observe_input_mode(void)
{
    static uint64_t next_sample;
    static cryo_input_detector detector;
    if (!void_machine_is_owned || !void_machine_is_owned()) return;
    uint64_t now = void_monotonic_ns() / UINT64_C(1000000);
    if (now < next_sample) return;
    next_sample = now + 50;
    cryo_input_signals load_signals = cryo_loadstat_signals();
    cryo_ls_input(load_signals.loaded, load_signals.initialized, load_signals.menu, load_signals.pointer);
    cryo_input_signals signals = {-1, -1, -1, -1, -1};
    if (void_vm_readable(0x087E5998u, 4)) {
        uint32_t count = MEM32(0x087E5998u);
        if (count && count <= 4096 && void_vm_readable(0x087C1998u, count * 32)
            && void_vm_readable(0x087E1998u, count * 4)) {
            signals = load_signals;      /* the same table a moment ago */
            cryo_publish_script_cursor(count);
        }
    }
    cryo_note_unload(signals);
    int gameplay_sample = detector.mode == 2 && signals.loaded == 1 && signals.initialized == 1 &&
        signals.menu != 1 && signals.pointer != 1;
    int pickup = cryo_input_edge_step(&flashlight_pickup_edge, gameplay_sample, signals.lighter);
    if (pickup) __atomic_store_n(&flashlight_pickup_pending, 1, __ATOMIC_RELEASE);
    int changed = cryo_input_step(&detector, now, signals);
    if (!changed) return;
    pthread_mutex_lock(&input_lock);
    if (!touch_game_active && !touch_game_seen) {
        cryo_publish_mode_locked(detector.mode);
        void_log("[input] mode=%s reason=%s", detector.mode == 2 ? "gameplay" : "menu", detector.reason);
    }
    pthread_mutex_unlock(&input_lock);
}

/* Called on the VM owner at Present. Never follow guest pointers from a
 * touch callback or pad poll. See draw_lists.c for the body descriptor. */
static cryo_aim_target_t aim_frame(cryo_input_signals s)
{
    cryo_aim_target_t best = {0};
    static int movie = -1, health = -1, scope = -1, reverse = -1;
    if (s.loaded != 1 || s.initialized != 1 || s.menu != 0 || s.pointer != 0 ||
        !void_vm_readable(0x08782c24u, 12) || !void_vm_readable(0x6d69e0u, 184) ||
        !void_vm_readable(0x6de220u, 56)) return best;
    const char *names = (const char *)ADDR(0x087C1998u);
    uint32_t count = MEM32(0x087E5998u);
    movie = cryo_input_variable_index(names, count, "movie_mode", movie);
    health = cryo_input_variable_index(names, count, "health", health);
    if (movie < 0 || health < 0 || MEMF(0x087E1998u+4u*movie) != 0.f ||
        !(MEMF(0x087E1998u+4u*health) > 0.f)) return best;
    uint32_t models = MEM32(0x08782c24u), size = MEM32(0x08782c2cu);
    if (!models || !size || size > 65536) return best;
    uint64_t now = void_monotonic_ns();
    scope = cryo_input_variable_index(names, count, "zoom_power", scope);
    float eye[3], axes[9], zoom = scope < 0 ? 1.f : MEMF(0x087E1998u+4u*scope);
    memcpy(eye, (const void *)ADDR(0x6d69e0u), sizeof eye);
    memcpy(axes, (const void *)ADDR(0x6d6a74u), sizeof axes);
    /* The main scene's opaque and transparent bodies after visibility culling.
     * Ignore the shadow lists, scenery, and invalid or unloaded records. */
    for (uint32_t list=0x6de220u; list<=0x6de23cu; list+=28) {
        uint32_t p = MEM32(list+12), n = MEM32(list+20);
        if (!p || n > 16384 || !void_vm_readable(p, n*264)) continue;
        for (uint32_t i=0; i<n; ++i, p+=264) {
            uint32_t index = MEM32(p+100);
            if (index >= size || index > (UINT32_MAX-models)/0x1f8cu) continue;
            uint32_t actor = models + index*0x1f8cu;
            if (!void_vm_readable(actor, 0xEEC)) continue;
            uint32_t type = MEM32(actor+0x164), state = MEM32(actor+0xc6c);
            if (!cryo_aim_enemy(type, state, MEMF(actor+16))) continue;
            float box[6];
            memcpy(box, (const void *)ADDR(actor+0xed4), sizeof box);
            cryo_aim_consider(&best, now, eye, axes, zoom, box);
        }
    }
    if (best.stamp) {
        /* sub_463470 divides mouse X/Y by the current projections after
         * applying c.mousereverse to Y. Sample these on the guest thread. */
        float px = MEMF(0x6d6a6cu), py = MEMF(0x6d6a68u);
        if (!(px > 0.f && py > 0.f) || !isfinite(px / py)) return (cryo_aim_target_t){0};
        reverse = cryo_input_variable_index(names, count, "c.mousereverse", reverse);
        int inverted = reverse >= 0 && MEMF(0x087E1998u+4u*reverse) != 0.f;
        best.pitch_per_yaw = inverted ? -px / py : px / py;
    }
    return best;
}

static float aim_gain_locked(uint64_t now, float dx, float dy, float effort)
{
    if (!aim_target.stamp || (touch_cursor_context & 3u) != 2u || use_wanted() ||
        (__atomic_load_n(&weapon_aim_state, __ATOMIC_ACQUIRE) & 10u) ||
        !cryo_port_option(CRYO_OPTION_AIM_ASSIST)) return 1.f;
    return cryo_aim_gain(aim_target, now, dx, dy * aim_target.pitch_per_yaw, effort);
}

/* DXGI Present runs synchronously on the guest thread on both backends. */
void void_cryo_loadstat_present(void)
{
    int stats = __atomic_load_n(&cryo_ls_enabled, __ATOMIC_RELAXED);
    int assist = cryo_port_option(CRYO_OPTION_AIM_ASSIST) != 0;
    if ((!stats && !assist) || !void_machine_is_owned || !void_machine_is_owned()) return;
    cryo_input_signals s = cryo_loadstat_signals();
    if (assist) {
        uint64_t context = __atomic_load_n(&touch_cursor_context, __ATOMIC_ACQUIRE);
        cryo_aim_target_t sample = (context & 3u) == 2u ? aim_frame(s) : (cryo_aim_target_t){0};
        pthread_mutex_lock(&input_lock);
        if (context == touch_cursor_context) aim_target = sample;
        pthread_mutex_unlock(&input_lock);
    }
    if (!stats) return;
    cryo_ls_observe(s.loaded, s.initialized, s.menu, s.pointer);
    cryo_ls_present(s.loaded, s.initialized, s.menu, s.pointer);
}

int void_cryo_menu_slot(uint32_t index, uint32_t count, uint32_t *addr)
{
    uint32_t slot;
    if (!addr || count == 0 || count > 0x1000u || index >= count) return 0;
    slot = 0x87E1998u + index * 4u;
    if (slot < 0x87E1998u) return 0;
    *addr = slot;
    return 1;
}

int void_cryo_ui_point(float nx, float ny, float ui_w, float ui_h, float *out_x, float *out_y)
{
    if (!out_x || !out_y || !isfinite(nx) || !isfinite(ny) || !isfinite(ui_w) || !isfinite(ui_h)) return 0;
    if (nx < 0.f || ny < 0.f || nx > 1.f || ny > 1.f) return 0;
    if (ui_w < 64.f || ui_h < 64.f || ui_w > 8192.f || ui_h > 8192.f) return 0;
    if (!void_cryo_aspect_fix_enabled()) {
        *out_x = nx * ui_w;
        *out_y = ny * ui_h;
        return 1;
    }
    int width, height;
    void_cryo_input_dimensions(&width, &height);
    cryo_canvas_transform t;
    return cryo_canvas_init(&t, (float)width, (float)height, ui_w, ui_h) &&
           cryo_canvas_screen_to_canvas(&t, nx, ny, out_x, out_y);
}

/* Retained for the renderer ABI; geometry is not an input context. */
void void_cryo_note_draws(unsigned draws) { (void)draws; }

static int touch_submit(float x, float y, float dx, float dy, uint32_t held, uint64_t expected_context, int gyro)
{
#ifdef RECOMP_TRACE
    if (((touch_held ^ held) & (1u << 25)) != 0)
        void_log("[help-key] submit held=%u previous=%u expected=%llX actual=%llX",
            held, touch_held, (unsigned long long)expected_context,
            (unsigned long long)__atomic_load_n(&touch_cursor_context, __ATOMIC_RELAXED));
    if (((touch_held ^ held) & (1u << 25)) != 0)
        void_log("[help-key] gate blocked=%d pending=%d active=%d epoch=%u",
            touch_blocked, pending_count, touch_game_active, touch_epoch);
#endif
    if (!isfinite(x) || !isfinite(y) || !isfinite(dx) || !isfinite(dy) ||
        fabsf(x) > 1.001f || fabsf(y) > 1.001f || fabsf(dx) > 32767 || fabsf(dy) > 32767
#if TOUCH_ACTION_BITS < 32
        || (held >> TOUCH_ACTION_BITS)
#endif
        ) {
        void_input_touch_reset(); return 0;
    }
    pthread_mutex_lock(&input_lock);
    uint64_t context=__atomic_load_n(&touch_cursor_context, __ATOMIC_RELAXED);
    static unsigned action_submit_logs;
    if ((x != 0 || y != 0 || held) && action_submit_logs++ < 64)
        void_log("[touch-submit] x=%.3f y=%.3f held=%u expected=%llX actual=%llX",
            x, y, held, (unsigned long long)expected_context, (unsigned long long)context);
#ifdef RECOMP_TRACE
    static unsigned submit_logs;
    if (submit_logs++ < 48)
        void_log("[input-submit] held=%u expected=%llX actual=%llX active=%d", held,
            (unsigned long long)expected_context, (unsigned long long)context, touch_game_active);
#endif
    if (expected_context != UINT64_MAX && expected_context != context) {
#ifdef RECOMP_TRACE
        void_log("[input-stale] held=%u expected=%llX actual=%llX", held,
            (unsigned long long)expected_context, (unsigned long long)context);
#endif
        touch_reset_locked(); pthread_mutex_unlock(&input_lock); return 0;
    }
    /* Snapshot mode3 is the original non-Flash photo-grading input context.
     * It hides every overlay control, but still accepts its PC dismiss click.
     * Loading/unknown flags1 remain blocked; neither UI accepts game axes. */
    int photo_ui = touch_game_active && touch_game_snapshot[0] == 3u;
    if (((context&3u)==2u && !touch_controls_enabled()) || ((context&3u)==1u && !photo_ui) || (touch_game_active && ((context&3u)==3u || photo_ui) &&
        (x!=0 || y!=0 || dx!=0 || dy!=0 || (held&~1u)))) {
        touch_reset_locked();pthread_mutex_unlock(&input_lock);return 0;
    }
    if (touch_blocked && held) { pthread_mutex_unlock(&input_lock); return 0; }
    touch_blocked = 0;
    /* DI consumers may poll only immediate state and leave history unread.
     * Only the ordered message queue owns touch packet backpressure. */
    if (pending_count > 464) {
        touch_reset_locked(); touch_blocked = held != 0;
        pthread_mutex_unlock(&input_lock); return 0;
    }
    if (x != 0 || y != 0 || dx != 0 || dy != 0 || held) touch_active_ns = void_monotonic_ns();
    touch_dispatch = (int)touch_epoch;
    float length = hypotf(x, y);
    if (length > 1) { x /= length; y /= length; }
    /* DefaultInput's per-axis 0.2 dead zone follows Java's radial dead zone. */
    float out_x = x == 0 ? 0 : copysignf(0.2f + 0.8f * fabsf(x), x);
    float out_y = y == 0 ? 0 : copysignf(0.2f + 0.8f * fabsf(y), y);
    int16_t sx = (int16_t)lrintf(out_x * 32767), sy = (int16_t)lrintf(out_y * 32767);
    /* A UI mouse click must not create axes. Menus with UseController=0
     * disconnect the virtual pad for original PC pointer input; gameplay
     * keeps it neutral, and legacy unknown starts on movement. */
    int present = void_touch_gamepad_present && void_touch_gamepad_present();
    int connected = touch_controls_enabled() && (present && (context & 3u) != 2u ? touch_connected : present ||
                    (context & 3u) == 2u ||
                    ((context & 3u) == 0u && (touch_connected || sx || sy || (held & TOUCH_PICKER))));
    if (connected != touch_connected || sx != touch_stick_x || sy != touch_stick_y) ++touch_packet;
    touch_connected = connected; touch_stick_x = sx; touch_stick_y = sy;
    touch_move_x = x; touch_move_y = y;
    touch_move_keys_locked(x, y);
    if (!gyro && aim_target.stamp && (dx || dy)) {
        /* Android may split a flick into dozens of tiny motion events.
         * Count recent travel (about 25 ms), not just this callback. */
        uint64_t elapsed = touch_active_ns - aim_swipe_at;
        aim_swipe_at = touch_active_ns;
        float keep = elapsed >= 50000000 ? 0.f : 1.f / (1.f + elapsed / 25000000.f);
        aim_swipe_distance = fminf(60.f, keep * aim_swipe_distance + hypotf(dx, dy));
        float gain = aim_gain_locked(touch_active_ns, dx, dy, aim_swipe_distance / 24.f);
        dx *= gain;
        dy *= gain;
    }
    float rx = dx * MOUSE_SUBCOUNTS + touch_remainder_x, ry = dy * MOUSE_SUBCOUNTS + touch_remainder_y;
    int32_t look_x = (int32_t)rx, look_y = (int32_t)ry;
    touch_remainder_x = rx - (float)look_x; touch_remainder_y = ry - (float)look_y;
    if (touch_look_x + look_x > -TOUCH_LOOK_LIMIT && touch_look_x + look_x < TOUCH_LOOK_LIMIT) touch_look_x += look_x;
    if (touch_look_y + look_y > -TOUCH_LOOK_LIMIT && touch_look_y + look_y < TOUCH_LOOK_LIMIT) touch_look_y += look_y;
    touch_whole_x += look_x; touch_whole_y += look_y;
    int mx = touch_whole_x / MOUSE_SUBCOUNTS, my = touch_whole_y / MOUSE_SUBCOUNTS;
    touch_whole_x -= mx * MOUSE_SUBCOUNTS; touch_whole_y -= my * MOUSE_SUBCOUNTS;
    if (mx || my) mouse_cursor_locked(mx, my);
    touch_actions_locked(held);
    touch_dispatch = 0;
    pthread_mutex_unlock(&input_lock);
    return 1;
}

void void_input_touch(float x, float y, float dx, float dy, uint32_t held)
{
    (void)touch_submit(x, y, dx, dy, held, UINT64_MAX, 0);
}

/* Quick-pick direction, up and right positive. Accepted only while the picker
 * shoulder is held in the same gameplay context: original UTPlayerInput then
 * consumes and zeroes aTurn/aLookup, so a stray stick cannot turn the camera.
 * Original 00A0FECE negates RightY; UTHUD cell 0 is drawn at the top. */
static int touch_stick(float x, float y, uint64_t expected_context)
{
    if (!touch_controls_enabled()) { void_input_touch_reset(); return 0; }
    if (!isfinite(x) || !isfinite(y) || fabsf(x) > 1.001f || fabsf(y) > 1.001f) {
        void_input_touch_reset(); return 0;
    }
    pthread_mutex_lock(&input_lock);
    uint64_t context=__atomic_load_n(&touch_cursor_context, __ATOMIC_RELAXED);
    if (expected_context != context) { touch_reset_locked(); pthread_mutex_unlock(&input_lock); return 0; }
    if ((context&3u)==1u || (context&3u)==3u || !(touch_held & TOUCH_PICKER)) {
        pthread_mutex_unlock(&input_lock); return x == 0 && y == 0;
    }
    float length = hypotf(x, y);
    if (length > 1) { x /= length; y /= length; }
    /* The same per-axis 0.2 dead zone compensation as the left stick. */
    float out_x = x == 0 ? 0 : copysignf(0.2f + 0.8f * fabsf(x), x);
    float out_y = y == 0 ? 0 : copysignf(0.2f + 0.8f * fabsf(y), y);
    int16_t sx = (int16_t)lrintf(out_x * 32767), sy = (int16_t)lrintf(out_y * 32767);
    if (sx != touch_right_x || sy != touch_right_y) ++touch_packet;
    touch_right_x = sx; touch_right_y = sy;
    pthread_mutex_unlock(&input_lock);
    return 1;
}

/* One axis for DefaultInput's per-axis 0.2 dead zone, as the left stick sends it. */
static int16_t touch_axis(float value)
{
    if (!(fabsf(value) > 0)) return 0;
    value = fminf(1.0f, fabsf(value)) * (value < 0 ? -1.0f : 1.0f);
    return (int16_t)lrintf(copysignf(0.2f + 0.8f * fabsf(value), value) * 32767);
}

/* The console branch of UTVehicle.SetInputs for look-steered vehicles, which
 * the PC driving path skips: the stick's deflection is the throttle (pulled
 * into the reverse region it reverses) and the view steers. PlayerDriving's
 * ProcessDrive passes -aStrafe as steering, so the pad's X carries -steering.
 * Steering stays neutral while the stick rests: looking around never drives. */
static void touch_look_steer(float x, float y, const float steer[3], uint32_t flags,
                             int16_t *out_x, int16_t *out_y)
{
    float strafe = fmaxf(-1.0f, fminf(1.0f, -x * steer[2])), throttle = y;
    if (flags & 16u) {
        int reverse = y < steer[1] || (y < 0 && fabsf(strafe) < -y);
        throttle = fminf(1.0f, sqrtf(y * y + strafe * strafe));
        if (reverse) throttle = -throttle;
    }
    float steering = throttle < 0 && (flags & 32u) ? -steer[0] : steer[0];
    *out_x = touch_axis(-steering); *out_y = touch_axis(throttle);
}

/* GameActivity.nativeGamepad sends the physical controls in XInput units. */
static int pad_present;
static uint16_t pad_buttons, pad_pressed;
static uint8_t pad_left_trigger, pad_right_trigger, pad_left_peak, pad_right_peak;
static int16_t pad_lx, pad_ly, pad_rx, pad_ry;
/* Last use of the pad; the PC mouse and PC prompts follow the later of it and touch_active_ns. */
static uint64_t pad_active_ns;
static unsigned pad_state_logs, pad_shown_logs;
static uint64_t pad_look_ns;
static float pad_fraction_x, pad_fraction_y;
static uint64_t pad_load_since, pad_load_context;
static uint16_t pad_wheel_buttons;

/* Cryostasis never opens a DirectInput joystick, and it does not import
 * XInput. The pad is delivered as the keyboard and mouse it already polls. */
static void pad_press(uint8_t keys[256], uint8_t dik)
{
    keys[dik] |= 0x80;
}

/* The menus know a mouse pointer only. There the left stick, the right stick and the D-pad move it, A clicks and
 * B is Escape. A button held while play and menu change places (A on "Return", B that closes the menu) counts for
 * nothing until it is let go, so it neither jumps in play nor closes a menu that has just opened. */
static int pad_in_menu;
static uint16_t pad_stale;

static uint16_t pad_context_locked(void)
{
    int menu = (touch_cursor_context & 3u) == 3u;
    if (menu != pad_in_menu) {
        pad_in_menu = menu;
        pad_stale = pad_buttons & 0x3000;
        pad_look_ns = 0;
        pad_fraction_x = pad_fraction_y = 0.f;
        pad_load_since = 0;
    }
    pad_stale &= pad_buttons;
    return (uint16_t)(pad_buttons & ~pad_stale);
}

/* Holding D-pad Down alone for a second loads once. A menu transition,
 * disconnect or another button cancels it. Only the matching device poll
 * consumes it: the player may bind quick load to a key, button or wheel. */
static uint8_t pad_take_load_locked(int mouse)
{
    if (!pad_load_since || pad_load_context != touch_cursor_context) return 0;
    uint8_t code = bindings_locked()->code[CRYO_ACT_QLOAD];
    if ((code >= CRYO_KEY_LMB) != mouse || void_monotonic_ns() - pad_load_since < UINT64_C(1000000000)) return 0;
    pad_load_since = 0;
    return code;
}

/* What the gamepad holds down, in the player's own keys; 0 for a control at rest. */
enum { PAD_CODES = 16 };
static uint8_t pad_aim_code;
static void pad_codes_locked(uint16_t live, uint8_t codes[PAD_CODES])
{
    const int dead = 9000;
    const cryo_bindings *bound = bindings_locked();
    /* The weapon sampler runs every 100 ms. Remember a shot even if RT
     * was released between its two observations. */
    if (pad_right_trigger > 90 && (touch_cursor_context & 3u) == 2u)
        pad_fire_until = void_monotonic_ns() + UINT64_C(250000000);
    const struct { int on, action; } map[PAD_CODES - 1] = {
        {pad_ly > dead, CRYO_ACT_FORWARD}, {pad_ly < -dead, CRYO_ACT_BACKWARD},
        {pad_lx < -dead, CRYO_ACT_LEFT}, {pad_lx > dead, CRYO_ACT_RIGHT},
        {live & 0x0020, CRYO_ACT_QSAVE}, {live & 0x0040, CRYO_ACT_RUN}, {live & 0x1000, CRYO_ACT_JUMP},
        {live & 0x2000, CRYO_ACT_CROUCH}, {live & 0x4000, CRYO_ACT_RELOAD}, {live & 0x8000, CRYO_ACT_LIGHT},
        {pad_right_trigger > 90, CRYO_ACT_FIRE},
        /* D-pad up and R3 are Use, as LT. */
        {(touch_cursor_context & 3u) == 2u && live & 0x0001, CRYO_ACT_USE},
        {(touch_cursor_context & 3u) == 2u && live & 0x0080, CRYO_ACT_USE},
        {live & 0x0200, CRYO_ACT_PREVIOUS}, {live & 0x0100, CRYO_ACT_NEXT},     /* a wheel step is made in pad_apply_mouse_locked */
    };
    for (int i = 0; i < PAD_CODES - 1; ++i) codes[i] = map[i].on ? bound->code[map[i].action] : 0;
    /* One press stays one key, also when the offer of Use comes or goes meanwhile. */
    if (pad_left_trigger <= 90) pad_aim_code = 0;
    else if (!pad_aim_code) pad_aim_code = cryo_bind_aim(bound, use_wanted());
    codes[PAD_CODES - 1] = pad_aim_code;
}

static void pad_apply_keys_locked(uint8_t keys[256])
{
    if (!pad_present) return;
    const uint16_t pad_buttons = pad_context_locked();
    if (pad_in_menu) {
        if (pad_buttons & 0x2010) pad_press(keys, 0x01);
        if (pad_buttons & 0x0001) pad_press(keys, 0xC8);
        if (pad_buttons & 0x0002) pad_press(keys, 0xD0);
        if (pad_buttons & 0x0004) pad_press(keys, 0xCB);
        if (pad_buttons & 0x0008) pad_press(keys, 0xCD);
        return;
    }
    /* The arrows have no use in play, unless the player walks with them. */
    static const uint8_t arrows[4] = {121, 126, 123, 124};
    for (int i = 0; i < 4; ++i)
        if (pad_buttons >> i & 1u && !cryo_bind_taken(bindings_locked(), arrows[i])) pad_press(keys, cryo_key_dik(arrows[i]));
    if (pad_buttons & 0x0010) pad_press(keys, 0x01);
    uint8_t codes[PAD_CODES];
    pad_codes_locked(pad_buttons, codes);
    for (int i = 0; i < PAD_CODES; ++i)
        if (cryo_key_dik(codes[i])) pad_press(keys, cryo_key_dik(codes[i]));
    uint8_t load = cryo_key_dik(pad_take_load_locked(0));
    if (load) pad_press(keys, load);
}

/* Keep fine motion near the dead zone and accumulate sub-count steps across
 * polls. The game applies its own mouse speed and zoom to the result. */
static float pad_look_rate(float axis, float maximum)
{
    return axis * (0.4f + 0.6f * fabsf(axis)) * maximum;
}

static int32_t pad_look_step(float rate, float scale, float *fraction)
{
    if (!rate) { *fraction = 0.f; return 0; }
    float step = rate * scale + *fraction;
    int32_t delta = (int32_t)lrintf(step);
    /* sub_45E420 adds the immediate mouse state after sub_45E220 has
     * filtered joystick axes. No joystick dead band on these counts. */
    *fraction = step - (float)delta;
    return delta;
}

static void pad_apply_mouse_locked(int32_t *dx, int32_t *dy, int32_t *dz, uint8_t buttons[8])
{
    uint64_t now;
    float seconds, rx, ry;
    uint16_t wheel, rose;
    if (!pad_present) {
        pad_look_ns = 0;
        pad_wheel_buttons = 0;
        return;
    }
    now = void_monotonic_ns();
    const uint16_t live = pad_context_locked();
    const int menu = pad_in_menu;
    if (menu && live & 0x1000) buttons[0] |= 0x80;
    uint8_t codes[PAD_CODES];
    pad_codes_locked(live, codes);
    for (int i = 0; i < PAD_CODES; ++i)
        if (codes[i] >= CRYO_KEY_LMB && codes[i] <= CRYO_KEY_MMB) buttons[codes[i] - CRYO_KEY_LMB] |= 0x80;
    uint8_t load = pad_take_load_locked(1);
    if (load == CRYO_KEY_WHEEL_UP) *dz += 120;
    else if (load == CRYO_KEY_WHEEL_DOWN) *dz -= 120;
    else if (load >= CRYO_KEY_LMB && load <= CRYO_KEY_MMB) buttons[load - CRYO_KEY_LMB] |= 0x80;
    if (((touch_cursor_context & 3u) == 2u && live & 0x0081) || pad_left_trigger > 90)
        __atomic_store_n(&physical_aim_seen, 1, __ATOMIC_RELEASE);
    if (pad_look_ns != 0) {
        uint64_t dt = now - pad_look_ns;
        /* Permit slow frames in play, but never replay time lost to a long stall. */
        uint64_t max_dt = menu ? UINT64_C(50000000) : UINT64_C(125000000);
        if (dt > max_dt) dt = max_dt;
        seconds = (float)dt / 1000000000.0f;
        rx = (float)pad_rx / 32767.0f;
        ry = (float)pad_ry / 32767.0f;
        if (fabsf(rx) < 0.18f) rx = 0; else rx = copysignf((fabsf(rx) - 0.18f) / 0.82f, rx);
        if (fabsf(ry) < 0.18f) ry = 0; else ry = copysignf((fabsf(ry) - 0.18f) / 0.82f, ry);
        if (menu) {
            *dx += (int32_t)lrintf(rx * 520.0f * seconds);
            *dy += (int32_t)lrintf(-ry * 400.0f * seconds);
            float lx = (float)pad_lx / 32767.0f, ly = (float)pad_ly / 32767.0f;
            if (fabsf(lx) < 0.25f) lx = 0;
            if (fabsf(ly) < 0.25f) ly = 0;
            lx = lx * fabsf(lx) * 520.0f + ((pad_buttons & 0x0008) ? 180.0f : 0.0f) - ((pad_buttons & 0x0004) ? 180.0f : 0.0f);
            ly = -ly * fabsf(ly) * 520.0f + ((pad_buttons & 0x0002) ? 180.0f : 0.0f) - ((pad_buttons & 0x0001) ? 180.0f : 0.0f);
            *dx += (int32_t)lrintf(lx * seconds);
            *dy += (int32_t)lrintf(ly * seconds);
        } else {
            /* About 189/165 degrees per second at the reference hip projection
             * and c.mousespeed 1.2 (gyro_camera.h), before the stick slider. */
            float scale = seconds * (cryo_port_option(CRYO_OPTION_GAMEPAD_SPEED) * 0.01f);
            float vx = pad_look_rate(rx, 1440.f), vy = pad_look_rate(-ry, 560.f);
            if (aim_target.stamp && (rx || ry))
                scale *= aim_gain_locked(now, vx, vy, hypotf(rx, ry) / .85f);
            *dx += pad_look_step(vx, scale, &pad_fraction_x);
            *dy += pad_look_step(vy, scale, &pad_fraction_y);
        }
    }
    pad_look_ns = now;
    if (*dx || *dy || *dz || pad_right_trigger > 90 || pad_left_trigger > 90)
        void_input_cursor_source(0);
    wheel = (uint16_t)(pad_buttons & 0x0300);
    rose = (uint16_t)(wheel & ~pad_wheel_buttons);
    for (int i = 0; i < 2; ++i) {
        if (!(rose & (i ? 0x0100 : 0x0200))) continue;
        uint8_t code = bindings_locked()->code[i ? CRYO_ACT_NEXT : CRYO_ACT_PREVIOUS];
        if (code == CRYO_KEY_WHEEL_UP) *dz += 120;
        else if (code == CRYO_KEY_WHEEL_DOWN) *dz -= 120;
    }
    pad_wheel_buttons = wheel;
}

int void_input_pad_present(void)
{
    return __atomic_load_n(&pad_present, __ATOMIC_ACQUIRE);
}

/* Called by the JNI entry below; host fixtures build this file without UT3_ANDROID_APP. */
static __attribute__((unused)) int pad_set(int present, uint32_t buttons, uint32_t left_trigger, uint32_t right_trigger,
                   int lx, int ly, int rx, int ry)
{
    if (buttons > 0xFFFFu || left_trigger > 255 || right_trigger > 255 || lx < -32768 || lx > 32767 ||
        ly < -32768 || ly > 32767 || rx < -32768 || rx > 32767 || ry < -32768 || ry > 32767) return 0;
    if (!present) buttons = left_trigger = right_trigger = 0, lx = ly = rx = ry = 0;
    pthread_mutex_lock(&input_lock);
    int mark_r3 = present && (buttons & 0x0080u) && !(pad_buttons & 0x0080u);
    int arrived = present && !pad_present, removed = !present && pad_present;
    /* Log edges the original consumer sees: buttons and the trigger threshold 90. */
    int edge = buttons != pad_buttons || (left_trigger > 90) != (pad_left_trigger > 90) ||
        (right_trigger > 90) != (pad_right_trigger > 90);
    if (arrived || removed || buttons != pad_buttons || left_trigger != pad_left_trigger ||
        right_trigger != pad_right_trigger || lx != pad_lx || ly != pad_ly || rx != pad_rx || ry != pad_ry)
        ++touch_packet;
    if (present) {
        pad_pressed |= (uint16_t)(buttons & ~(uint32_t)pad_buttons);
        if (left_trigger > pad_left_peak) pad_left_peak = (uint8_t)left_trigger;
        if (right_trigger > pad_right_peak) pad_right_peak = (uint8_t)right_trigger;
        /* Activity beyond the original thresholds: 0.225 stick dead zone, 8689, trigger 90. */
        if (buttons || left_trigger > 90 || right_trigger > 90 || abs(lx) > 7373 || abs(ly) > 7373 ||
            abs(rx) > 8689 || abs(ry) > 8689) pad_active_ns = void_monotonic_ns();
    } else {
        pad_pressed = 0; pad_left_peak = pad_right_peak = 0; pad_active_ns = 0; pad_aim_code = 0;
        pad_fire_until = pad_rumble_until = 0;
        pad_look_ns = 0;
        pad_fraction_x = pad_fraction_y = 0.f;
        pad_wheel_buttons = 0;
    }
    if (buttons != 0x0002 || left_trigger > 90 || right_trigger > 90) pad_load_since = 0;
    else if (!(pad_buttons & 0x0002) && (touch_cursor_context & 3u) == 2u) {
        pad_load_since = void_monotonic_ns();
        pad_load_context = touch_cursor_context;
    }
    /* A failed poll clears the gate 111299F0 (10DA333B); only WndProc case
     * WM_DEVICECHANGE (10DA290F) sets it again, as Windows does on arrival. */
    if (arrived && pending_count < 512) pend(0x0219u, 0x8000u, 0);
    __atomic_store_n(&pad_present, present != 0, __ATOMIC_RELEASE);
    pad_buttons = (uint16_t)buttons;
    pad_left_trigger = (uint8_t)left_trigger; pad_right_trigger = (uint8_t)right_trigger;
    pad_lx = (int16_t)lx; pad_ly = (int16_t)ly; pad_rx = (int16_t)rx; pad_ry = (int16_t)ry;
    unsigned context = (unsigned)(__atomic_load_n(&touch_cursor_context, __ATOMIC_RELAXED) & 3u);
    int log_state = present && edge && pad_state_logs < 64;
    if (log_state) ++pad_state_logs;
    pthread_mutex_unlock(&input_lock);
    if (present && (buttons || left_trigger > 90 || right_trigger > 90 || abs(lx) > 7373 || abs(ly) > 7373 ||
        abs(rx) > 8689 || abs(ry) > 8689)) void_input_cursor_source(0);
    if (arrived) void_log("[pad] physical gamepad connected; WM_DEVICECHANGE arrival queued");
    if (removed) void_log("[pad] physical gamepad disconnected");
    extern void cryo_pl_mark(const char *) __attribute__((weak));
    if (mark_r3 && cryo_pl_mark) cryo_pl_mark("gamepad R3");
    if (log_state)
        void_log("[pad] state buttons=%04X lt=%u rt=%u lx=%d ly=%d rx=%d ry=%d context=%u",
                 buttons, left_trigger, right_trigger, lx, ly, rx, ry, context);
    return 1;
}

/* XINPUT_VIBRATION of controller 0. */
void void_input_pad_rumble(uint32_t index, uint16_t left, uint16_t right)
{
    static int logged;
    if (index) return;
    pthread_mutex_lock(&input_lock);
    pad_rumble = (uint32_t)left << 16 | right;
    pad_rumble_until = void_monotonic_ns() + UINT64_C(250000000);
    int first = (left || right) && !logged++;
    pthread_mutex_unlock(&input_lock);
    if (first) void_log("[pad] first rumble: motors %u/%u", left, right);
}

static __attribute__((unused)) uint32_t pad_current_rumble(void)
{
    pthread_mutex_lock(&input_lock);
    uint32_t motors = pad_present && void_monotonic_ns() < pad_rumble_until ? pad_rumble : 0;
    pthread_mutex_unlock(&input_lock);
    return motors;
}

/* Original UpdateInput suppresses its PC mouse when UseController is set.
 * Our gameplay pad supplies movement while the touch surface still supplies
 * original mouse bindings. This pure host query changes only that one gate;
 * it does not poll, consume, reconnect, or inspect guest state. A physical pad
 * keeps UseController set in menus too, so a finger there needs the same
 * exception; while the pad was used last, the original controller behavior
 * (no PC mouse, console prompts through 10A7354E) stays. */
int void_input_touch_pc_mouse(void)
{
    pthread_mutex_lock(&input_lock);
    uint64_t context = __atomic_load_n(&touch_cursor_context, __ATOMIC_RELAXED);
    int touch_owns = !pad_present || touch_active_ns >= pad_active_ns;
    int enabled = touch_game_active && !touch_blocked && touch_owns &&
        ((context & 3u) == 2u ? touch_controls_enabled() && touch_connected : (context & 3u) == 3u && pad_present);
    pthread_mutex_unlock(&input_lock);
    return enabled;
}

/* XINPUT_STATE is exactly 16 little-endian bytes. Movement and the weapon
 * picker use the pad; mouse deltas and original PC action bindings keep the
 * game's own behavior. consume=0 (XInputSetState) leaves latched presses
 * and trigger peaks for the next XInputGetState. */
static int xinput_state(uint32_t index, uint8_t out[16], int consume)
{
    float steer[3];
    uint32_t steer_flags = 0;
    /* Script values are read on this VM-owned XInput poll, before the lock. */
    int steering = index == 0 && void_touch_steer && void_touch_steer(steer, &steer_flags) == 1;
    pthread_mutex_lock(&input_lock);
    uint64_t context=__atomic_load_n(&touch_cursor_context,__ATOMIC_RELAXED);
    /* Menus with UseController=0 disconnect the virtual pad for the original
     * PC pointer; gameplay retains a connected neutral device. */
    int present = index == 0 && void_touch_gamepad_present && void_touch_gamepad_present();
    /* A physical pad stays connected in every context: a menu or a load must
     * neither clear the gate 111299F0 nor raise the original ReconnectController. */
    int physical = index == 0 && pad_present;
    int touch_enabled = touch_controls_enabled();
    int connected = physical || (touch_enabled && index == 0 && (present || (context&3u)==2u ? touch_game_active||touch_connected :
                                  (context&3u)==0u&&touch_connected));
    if (connected) {
        if (!touch_pad_announced && pending_count < 512) {
            pend(0x0219u, 0x8000u, 0);
            touch_pad_announced = 1;
            void_log("[input] virtual XInput arrival queued");
        }
        int16_t x = touch_enabled ? touch_stick_x : 0, y = touch_enabled ? touch_stick_y : 0;
        int16_t rx = touch_enabled ? touch_right_x : 0, ry = touch_enabled ? touch_right_y : 0;
        uint16_t buttons = touch_enabled ? touch_pad_buttons : 0;
        uint8_t left = 0, right = 0;
        if (touch_enabled && steering && (context&3u)==2u && (touch_move_x != 0 || touch_move_y != 0))
            touch_look_steer(touch_move_x, touch_move_y, steer, steer_flags, &x, &y);
        if (physical) {
            /* Raw values: the original bindings apply DeadZone=0.225 and the
             * directional thresholds 23547/8689 themselves. The stick in hand
             * wins over the touch stick once it leaves its rest. */
            if ((!x && !y) || abs(pad_lx) > 7373 || abs(pad_ly) > 7373) { x = pad_lx; y = pad_ly; }
            if (pad_rx || pad_ry) { rx = pad_rx; ry = pad_ry; }
            buttons |= pad_buttons | pad_pressed;
            left = pad_left_trigger > pad_left_peak ? pad_left_trigger : pad_left_peak;
            right = pad_right_trigger > pad_right_peak ? pad_right_trigger : pad_right_peak;
        }
        static unsigned axis_poll_logs;
        if ((x || y) && axis_poll_logs++ < 32)
            void_log("[touch-poll] connected=%d x=%d y=%d packet=%u", connected, x, y, touch_packet);
        if (x != touch_pad_x || y != touch_pad_y) { ++touch_packet; touch_pad_x = x; touch_pad_y = y; }
        memset(out, 0, 16);
        memcpy(out, &touch_packet, 4);
        memcpy(out + 4, &buttons, 2);
        out[6] = left; out[7] = right;
        memcpy(out + 8, &x, 2); memcpy(out + 10, &y, 2);
        memcpy(out + 12, &rx, 2); memcpy(out + 14, &ry, 2);
        if (physical && consume) {
            /* A latched release reaches the next poll as a new packet. */
            if ((pad_pressed & ~pad_buttons) || left != pad_left_trigger || right != pad_right_trigger) ++touch_packet;
            if ((buttons || left > 90 || right > 90) && pad_shown_logs < 64) {
                ++pad_shown_logs;
                void_log("[pad] XInput0 shown packet=%u buttons=%04X lt=%u rt=%u lx=%d ly=%d rx=%d ry=%d context=%u",
                         touch_packet, buttons, left, right, x, y, rx, ry, (unsigned)(context & 3u));
            }
            pad_pressed = 0; pad_left_peak = pad_right_peak = 0;
        }
    } else if (touch_game_seen && touch_game_active) {
        touch_pad_announced = 0;
    }
    pthread_mutex_unlock(&input_lock);
    return connected;
}

int void_input_touch_pad(uint32_t index, uint8_t out[16]) { return xinput_state(index, out, 1); }
int void_input_pad_peek(uint32_t index, uint8_t out[16]) { return xinput_state(index, out, 0); }

/* A weapon bar swipe: 1 preview a slot, 2 switch to it, 3 cancel. Only intent
 * is recorded here; the VM-owned pump writes the script's mailbox. */
static int touch_weapon(int phase, int slot, uint64_t context)
{
    if (phase < 1 || phase > 7 || slot < 0 || slot > (phase < 4 ? 9 : 30)) return 0;
    pthread_mutex_lock(&input_lock);
    int valid = context == touch_cursor_context && touch_game_active &&
        ((phase < 4 && (context&3u) == 2u) || (phase >= 4 && (context&3u) == 3u && (touch_weapon_slots & (1u << 21))));
    if (valid) {
        /* A switch already waiting is never replaced by a later preview. */
        if (!(((weapon_pending>>8) == 2 || (weapon_pending>>8) >= 6) && (phase == 1 || phase == 4 || phase == 5)))
            weapon_pending = phase == 3 ? 3u << 8 : ((uint32_t)phase << 8) | (uint32_t)(slot + 1);
        weapon_previewing = phase == 1;
    }
    pthread_mutex_unlock(&input_lock);
    return valid;
}

static void touch_weapon_deliver(void)
{
    if (!void_touch_weapon_request || !void_machine_is_owned || !void_machine_is_owned()) return;
    pthread_mutex_lock(&input_lock);
    uint32_t request = weapon_pending;
    pthread_mutex_unlock(&input_lock);
    if (!request) return;
    int result = void_touch_weapon_request(request);
    if (result == 0) return; /* The script has not read the previous switch yet. */
    pthread_mutex_lock(&input_lock);
    if (weapon_pending == request) weapon_pending = 0;
    pthread_mutex_unlock(&input_lock);
}

static void code_input(uint8_t code, int down)
{
    uint32_t dik = cryo_key_dik(code), vk = dik_to_vk(dik);
    if (code >= CRYO_KEY_LMB && code <= CRYO_KEY_MMB) void_input_mouse_button(code - CRYO_KEY_LMB, down);
    else if (code == CRYO_KEY_WHEEL_UP || code == CRYO_KEY_WHEEL_DOWN) {
        if (down) void_input_mouse_wheel(code == CRYO_KEY_WHEEL_UP ? 120 : -120);
    } else if (vk) void_input_key(vk, down);
    else if (dik) {
        pthread_mutex_lock(&input_lock);
        dik_locked(dik, down);
        pthread_mutex_unlock(&input_lock);
    }
}

static void touch_weapon_select_deliver(void)
{
    if(!void_machine_is_owned||!void_machine_is_owned())return;
    uint64_t now=void_monotonic_ns();
    if(weapon_key_release&&(now>=weapon_key_release_at)) {
        code_input(weapon_key_release,0);weapon_key_release=0;
    }
    pthread_mutex_lock(&input_lock);
    int slot=weapon_select_pending;uint64_t context=weapon_select_context;
    uint32_t selection=__atomic_load_n(&weapon_selection,__ATOMIC_ACQUIRE);
    if(slot>=0&&(context!=touch_cursor_context||cryo_mode!=2||!(selection&(1u<<slot)))) {
        weapon_select_pending=-1;slot=-1;
    }
    if(slot>=0)weapon_select_pending=-1;
    uint8_t code=slot>=0?bindings_locked()->code[CRYO_ACT_WEAPON0+slot]:0;
    pthread_mutex_unlock(&input_lock);
    if(slot<0)return;
    if(weapon_key_release){code_input(weapon_key_release,0);weapon_key_release=0;}
    /* Hold the key of the slot across an input frame, then release it. */
    code_input(code,1);weapon_key_release=code;weapon_key_release_at=now+UINT64_C(50000000);
}

#ifdef UT3_ANDROID_APP
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeText(JNIEnv *env, jclass cls,
    jstring value, jlong context)
{
    (void)cls;
    if (!value) return JNI_FALSE;
    jsize length=(*env)->GetStringLength(env,value);
    if (length<0 || length>256) return JNI_FALSE;
    uint16_t text[256];
    (*env)->GetStringRegion(env,value,0,length,(jchar *)text);
    if ((*env)->ExceptionCheck(env)) return JNI_FALSE;
    return text_submit(text,length,(uint64_t)context) ? JNI_TRUE : JNI_FALSE;
}
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeDelete(JNIEnv *env, jclass cls,
    jint before, jlong context)
{
    (void)env;(void)cls;
    return text_delete(before,(uint64_t)context) ? JNI_TRUE : JNI_FALSE;
}
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeTouch(JNIEnv *env, jclass cls,
    jfloat x, jfloat y, jfloat dx, jfloat dy, jint held, jlong context)
{
    (void)env; (void)cls;
    return touch_submit(x, y, dx, dy, (uint32_t)held, (uint64_t)context, 0) ? JNI_TRUE : JNI_FALSE;
}
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeGyroTouch(JNIEnv *env, jclass cls,
    jfloat x, jfloat y, jfloat dx, jfloat dy, jint held, jlong context)
{
    (void)env; (void)cls;
    return touch_submit(x, y, dx, dy, (uint32_t)held, (uint64_t)context, 1) ? JNI_TRUE : JNI_FALSE;
}
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchStick(JNIEnv *env, jclass cls,
    jfloat x, jfloat y, jlong context)
{
    (void)env; (void)cls;
    return touch_stick(x, y, (uint64_t)context) ? JNI_TRUE : JNI_FALSE;
}
/* Physical mouse: buttons, relative axes or position deltas, and the wheel.
 * GameActivity calls this from touch, generic motion, and pointer capture. */
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativePhysicalMouse(JNIEnv *env, jclass cls,
    jint source, jint action, jint buttons, jfloat rel_x, jfloat rel_y, jfloat x, jfloat y,
    jfloat vscroll, jboolean pointer_ui)
{
    (void)env;
    (void)cls;
    return void_input_physical_mouse(source, action, buttons, rel_x, rel_y, x, y, vscroll,
                                    pointer_ui != JNI_FALSE) ? JNI_TRUE : JNI_FALSE;
}
/* XINPUT_GAMEPAD of the physical gamepad: wButtons, triggers 0-255, sticks with up positive. */
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeGamepad(JNIEnv *env, jclass cls,
    jboolean present, jint buttons, jint left_trigger, jint right_trigger, jint lx, jint ly, jint rx, jint ry)
{
    (void)env; (void)cls;
    return pad_set(present != JNI_FALSE, (uint32_t)buttons, (uint32_t)left_trigger, (uint32_t)right_trigger,
                   lx, ly, rx, ry) ? JNI_TRUE : JNI_FALSE;
}
/* Left (strong) motor in the high 16 bits, right in the low. */
JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativeRumble(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jint)pad_current_rumble();
}
JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchReset(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls; void_input_touch_reset();
}
JNIEXPORT jlong JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchContext(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jlong)__atomic_load_n(&touch_cursor_context, __ATOMIC_ACQUIRE);
}
JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchVehicle(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return __atomic_load_n(&touch_vehicle, __ATOMIC_ACQUIRE);
}
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchWeapon(JNIEnv *env, jclass cls,
    jint phase, jint slot, jlong context)
{
    (void)env; (void)cls;
    return touch_weapon(phase, slot, (uint64_t)context) ? JNI_TRUE : JNI_FALSE;
}
/* Weapon bar slots in the low word, vehicle flags in the high word. */
JNIEXPORT jlong JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchDetails(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jlong)(((uint64_t)__atomic_load_n(&touch_vehicle_flags, __ATOMIC_ACQUIRE) << 32) |
                   __atomic_load_n(&touch_weapon_slots, __ATOMIC_ACQUIRE));
}
JNIEXPORT jlong JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchAmmo(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return (jlong)void_input_touch_ammo();
}
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchPickupHint(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    return __atomic_exchange_n(&flashlight_pickup_pending, 0, __ATOMIC_ACQ_REL) ? JNI_TRUE : JNI_FALSE;
}
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeUiBegin(JNIEnv *env,jclass cls,jlong context)
{ (void)env;(void)cls;return ui_begin((uint64_t)context) ? JNI_TRUE : JNI_FALSE; }
JNIEXPORT jint JNICALL Java_org_cryostasis_port_GameActivity_nativeUiControl(JNIEnv *env,jclass cls,jlong context)
{ (void)env;(void)cls;return ui_control((uint64_t)context); }
JNIEXPORT jboolean JNICALL Java_org_cryostasis_port_GameActivity_nativeUiScroll(JNIEnv *env,jclass cls,jint steps,jlong context)
{ (void)env;(void)cls;return ui_scroll(steps,(uint64_t)context) ? JNI_TRUE : JNI_FALSE; }
JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeTouchOptions(JNIEnv *env, jclass cls,
    jboolean enabled, jboolean prompts)
{
    (void)env; (void)cls;
    void_bioshock_touch_options(enabled != JNI_FALSE, prompts != JNI_FALSE);
}
/* Cryostasis uses the game's own pause menu. This only has to exist so the
 * settings button does not abort the process. */
JNIEXPORT void JNICALL Java_org_cryostasis_port_GameActivity_nativeSettings(JNIEnv *env, jclass cls)
{
    (void)env; (void)cls;
    void_log("[input] settings requested");
}
#endif
