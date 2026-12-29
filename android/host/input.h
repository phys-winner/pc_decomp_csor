/* Host input state shared by user32, DirectInput and the Android layer. */
#ifndef VOID_INPUT_H
#define VOID_INPUT_H
#include <stdint.h>

/* Screen ("desktop") size the guest sees. */
void void_input_screen_size(int *w, int *h);
void void_input_set_screen_size(int w, int h);
/* Cursor in screen coordinates. */
void void_input_cursor(uint32_t *x, uint32_t *y);
void void_input_set_cursor(int x, int y);
/* GetKeyState: bit 15 down, bit 0 toggled. */
int16_t void_input_key_state(uint32_t vk);
void void_input_set_keyboard(const uint8_t keys[256]);
/* Character a WM_KEYDOWN of vk produces (TranslateMessage), 0 if none. */
uint32_t void_input_vk_char(uint32_t vk);
/* Called from message APIs: moves queued host events into guest queues. */
void void_input_pump(void);
uint64_t void_input_touch_weapons(void);
int64_t void_input_touch_weapon_types(void);
uint32_t void_input_touch_ammo(void);
int void_input_touch_weapon_select(int slot, uint64_t context);

/* Host side (any thread): record events from Android. */
void void_input_key(uint32_t vk, int down);
void void_input_mouse_move(int dx, int dy);
/* Runtime c.mouseaccel band used by the game's mouse-look path, in raw DI units. */
void void_input_set_mouse_deadband(float raw_units);
/* QA gyro-count input uses the same touch_submit path as Java gyro look. */
void void_input_touch(float move_x, float move_y, float look_x, float look_y, uint32_t held);
void void_input_mouse_warp(int x, int y);   /* absolute pointer with matching DirectInput motion */
void void_input_mouse_button(int button, int down);
void void_input_mouse_wheel(int delta);
/* One physical-mouse sample. source/action/buttons are the Android MotionEvent
 * values (SOURCE_MOUSE 0x2002, SOURCE_MOUSE_RELATIVE 0x20004, BUTTON_PRIMARY 1,
 * BUTTON_SECONDARY 2, BUTTON_TERTIARY 4, BUTTON_BACK 8, BUTTON_FORWARD 16).
 * rel_x/rel_y are AXIS_RELATIVE_X/Y.
 * x/y are getX/getY: captured relative counts, or an absolute pixel position.
 * vscroll is AXIS_VSCROLL in notches. pointer_ui keeps an absolute menu point
 * from also becoming a look delta (the script cursor is written separately).
 * source 0 releases the buttons and forgets the anchor. Returns 0 when the
 * sample is not a mouse. */
int void_input_physical_mouse(int source, int action, int buttons, float rel_x, float rel_y,
                              float x, float y, float vscroll, int pointer_ui);
void void_input_cursor_source(int touch);
/* Last physical pointer position and age; untouched by guest SetCursorPos. */
int void_input_pointer(uint32_t *x, uint32_t *y, uint64_t *moved_ns);

/* DirectInput snapshots. */
void void_input_keyboard_snapshot(uint8_t keys[256]);
void void_input_mouse_snapshot(int32_t *dx, int32_t *dy, int32_t *dz, uint8_t buttons[8]);
/* Buffered DirectInput events: returns count copied (dwOfs, dwData, dwTimeStamp, dwSequence). */
typedef struct { uint32_t ofs, data, time, seq; } void_input_event;
int void_input_keyboard_events(void_input_event *out, int max, int peek);
int void_input_mouse_events(void_input_event *out, int max, int peek);
uint32_t void_vk_to_dik(uint32_t vk);

/* Scripted input from $VOID_INPUT or <data>/input.txt, if present (script.c). */
void void_input_script_start(void);

/* Cryostasis draws its menus in a fixed UI space (1024x768 in the shipping
 * exe) and integrates relative mouse counts into that cursor. A tap is a
 * point in that space, not a screen-pixel warp. */
int void_cryo_ui_point(float nx, float ny, float ui_w, float ui_h, float *out_x, float *out_y);
/* Script float table at 0x87E1998. sub_0046A8F0 copies mouse_pos over the
 * cursor object every tick, so a tap has to land in that slot. */
int void_cryo_menu_slot(uint32_t index, uint32_t count, uint32_t *addr);
/* Compatibility callback; draw counts no longer select the input mode. */
void void_cryo_note_draws(unsigned draws);

#endif
