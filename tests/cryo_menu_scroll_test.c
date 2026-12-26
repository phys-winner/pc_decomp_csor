#include "cryo_menu_scroll.h"
#include <math.h>
#include <stdio.h>

static int near(float a, float b) { return fabsf(a - b) < .01f; }
int main(void)
{
    cryo_menu_scroll_t s = {0.f, 300.f, 0, 1};
    int title_load = cryo_menu_scroll_page(0, 2);
    int title_page1 = cryo_menu_scroll_page(0, 1);
    int pause_load = cryo_menu_scroll_page(1, 1);
    int pause_save = cryo_menu_scroll_page(1, 2);
    if (title_load != CRYO_MENU_PAGE_LOAD || title_page1 != CRYO_MENU_PAGE_OTHER ||
        pause_load != CRYO_MENU_PAGE_LOAD || pause_save != CRYO_MENU_PAGE_SAVE) return 15;
    if (cryo_menu_scroll_page_routes(title_load) != ((1u << 2) | (1u << 3)) ||
        cryo_menu_scroll_page_routes(title_page1) != 0 ||
        cryo_menu_scroll_page_routes(pause_load) != ((1u << 2) | (1u << 3)) ||
        cryo_menu_scroll_page_routes(pause_save) != (1u << 4)) return 16;
    if (!near(cryo_menu_scroll_maximum(title_load, 2, 18.f, 11.4f, 19.f, 0.f), 11.f) ||
        !near(cryo_menu_scroll_maximum(title_load, 3, 18.f, 11.4f, 19.f, 0.f), 11.4f) ||
        (int)cryo_menu_scroll_maximum(title_load, 3, 18.f, 11.4f, 19.f, 0.f) != 11 ||
        !near(cryo_menu_scroll_maximum(title_page1, 3, 18.f, 11.4f, 19.f, 0.f), 0.f) ||
        !near(cryo_menu_scroll_maximum(pause_load, 3, 18.f, 11.4f, 19.f, 0.f), 11.4f) ||
        !near(cryo_menu_scroll_maximum(pause_save, 4, 18.f, 11.4f, 25.f, 0.f), 5.f) ||
        !near(cryo_menu_scroll_maximum(pause_load, 4, 18.f, 11.4f, 25.f, 0.f), 0.f)) return 17;
    int auto_index = -1, manual_index = -1, save_index = -1;
    int *auto_slot = cryo_menu_scroll_route_index(2, &auto_index, &manual_index, &save_index);
    int *manual_slot = cryo_menu_scroll_route_index(3, &auto_index, &manual_index, &save_index);
    int *save_slot = cryo_menu_scroll_route_index(4, &auto_index, &manual_index, &save_index);
    if (!auto_slot || !manual_slot || !save_slot || auto_slot == manual_slot ||
        auto_slot == save_slot || manual_slot == save_slot ||
        cryo_menu_scroll_route_index(1, &auto_index, &manual_index, &save_index)) return 18;
    *auto_slot = 12; *manual_slot = 13; *save_slot = 14;
    if (auto_index != 12 || manual_index != 13 || save_index != 14) return 19;
    if (!near(cryo_menu_scroll_drag(0.f, -42.f, 120.f), 42.f)) return 1;
    if (!near(cryo_menu_scroll_drag(110.f, -42.f, 120.f), 120.f)) return 2;
    if (!near(cryo_menu_scroll_drag(10.f, 42.f, 120.f), 0.f)) return 3;
    if (!near(cryo_menu_scroll_row_delta(10.5f, 21.f), 0.5f) ||
        !near(cryo_menu_scroll_max_rows(24.f, 7.f), 17.f) ||
        !near(cryo_menu_scroll_max_rows(19.f, 20.f), 0.f)) return 9;
    float lx, ly;
    if (!cryo_menu_scroll_map_point(.5f, .25f, 2400, 1080, &lx, &ly) ||
        !near(lx, 512.f) || !near(ly, 192.f)) return 11; /* 20:9 */
    if (!cryo_menu_scroll_map_point(.5f, 1.f, 2944, 1840, &lx, &ly) ||
        !near(lx, 512.f) || !near(ly, 768.f) ||
        !cryo_menu_scroll_map_point(0.f, .5f, 2944, 1840, &lx, &ly) ||
        !near(lx, -102.4f)) return 12; /* 16:10 */
    if (!cryo_menu_scroll_map_point(0.f, .5f, 1024, 768, &lx, &ly) ||
        !near(lx, 0.f) || !near(ly, 384.f) ||
        !cryo_menu_scroll_map_point(1.f, .5f, 1024, 768, &lx, &ly) ||
        !near(lx, 1024.f)) return 13; /* 4:3 */
    if (cryo_menu_scroll_map_point(.5f, .5f, 0, 768, &lx, &ly) ||
        cryo_menu_scroll_map_point(NAN, .5f, 1024, 768, &lx, &ly)) return 14;
    if (cryo_menu_scroll_gesture(-1, 30.f, 0.f, 8.f) != CRYO_MENU_GESTURE_WAIT ||
        cryo_menu_scroll_gesture(0, 30.f, 0.f, 8.f) != CRYO_MENU_GESTURE_WAIT ||
        cryo_menu_scroll_gesture(0x101, 0.f, 9.f, 8.f) != CRYO_MENU_GESTURE_SCROLL ||
        cryo_menu_scroll_gesture(1, 0.f, 9.f, 8.f) != CRYO_MENU_GESTURE_SUPPRESS ||
        cryo_menu_scroll_gesture(1, 9.f, 0.f, 8.f) != CRYO_MENU_GESTURE_PRESS ||
        cryo_menu_scroll_gesture(0x101, 9.f, 9.f, 8.f) != CRYO_MENU_GESTURE_PRESS ||
        cryo_menu_scroll_gesture(1, 8.f, 0.f, 8.f) != CRYO_MENU_GESTURE_WAIT ||
        cryo_menu_scroll_gesture(0x101, 0.f, 0.f, 8.f) != CRYO_MENU_GESTURE_WAIT) return 4;
    if (!cryo_menu_scroll_long_press(1, 0.f, 0.f, 8.f, 250, 250) ||
        cryo_menu_scroll_long_press(1, 0.f, 0.f, 8.f, 249, 250) ||
        cryo_menu_scroll_long_press(-1, 0.f, 0.f, 8.f, 500, 250) ||
        cryo_menu_scroll_long_press(0, 0.f, 0.f, 8.f, 500, 250) ||
        cryo_menu_scroll_long_press(1, 9.f, 0.f, 8.f, 500, 250)) return 10;
    float after = cryo_menu_scroll_fling(&s, .1f, 120.f);
    if (!near(after, 30.f) || s.velocity <= 0.f || s.velocity >= 300.f) return 5;
    s.offset = 115.f; s.velocity = 300.f;
    if (!near(cryo_menu_scroll_fling(&s, .1f, 120.f), 120.f) || s.velocity != 0.f) return 6;
    s.offset = 50.f; s.velocity = 100.f;
    (void)cryo_menu_scroll_fling(&s, .25f, 120.f);
    if (s.offset <= 50.f || s.offset >= 75.f || s.velocity <= 0.f || s.velocity >= 100.f) return 7;
    s.offset = 2.f; s.velocity = -100.f;
    if (!near(cryo_menu_scroll_fling(&s, .1f, 120.f), 0.f) || s.velocity != 0.f) return 8;
    puts("PASS menu page routing, per-route caches, maxima, clamp, drag, fling and tap threshold");
    return 0;
}
