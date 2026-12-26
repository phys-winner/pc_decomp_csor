#ifndef CRYO_MENU_SCROLL_H
#define CRYO_MENU_SCROLL_H

#include <stdint.h>

typedef struct {
    float offset;
    float velocity;
    int dragging;
    uint64_t last_ns;
} cryo_menu_scroll_t;

enum cryo_menu_page {
    CRYO_MENU_PAGE_OTHER = 0,
    CRYO_MENU_PAGE_LOAD = 1,
    CRYO_MENU_PAGE_SAVE = 2
};

int cryo_menu_scroll_page(int map_loaded, int main_mode);
unsigned cryo_menu_scroll_page_routes(int page);
float cryo_menu_scroll_maximum(int page, int route, float autosaves, float manual_max,
                               float total, float load_item);
int *cryo_menu_scroll_route_index(int route, int *auto_index, int *manual_index, int *save_index);

float cryo_menu_scroll_clamp(float offset, float maximum);
float cryo_menu_scroll_drag(float offset, float finger_delta, float maximum);
float cryo_menu_scroll_row_delta(float finger_pixels, float row_height);
float cryo_menu_scroll_max_rows(float total_rows, float visible_rows);
float cryo_menu_scroll_fling(cryo_menu_scroll_t *state, float dt_seconds, float maximum);
int cryo_menu_scroll_map_point(float normalized_x, float normalized_y, int screen_w, int screen_h,
                               float *logical_x, float *logical_y);

enum cryo_menu_gesture {
    CRYO_MENU_GESTURE_WAIT = 0,
    CRYO_MENU_GESTURE_SCROLL = 1,
    CRYO_MENU_GESTURE_PRESS = 2,
    CRYO_MENU_GESTURE_SUPPRESS = 3
};
int cryo_menu_scroll_gesture(int route, float dx, float dy, float slop);
int cryo_menu_scroll_long_press(int route, float dx, float dy, float slop,
                                uint64_t elapsed_ms, uint64_t hold_ms);

#endif
