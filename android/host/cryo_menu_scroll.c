#include "cryo_menu_scroll.h"

#include <math.h>

int cryo_menu_scroll_page(int map_loaded, int main_mode)
{
    if (map_loaded == 0) return main_mode == 2 ? CRYO_MENU_PAGE_LOAD : CRYO_MENU_PAGE_OTHER;
    if (map_loaded == 1 && main_mode == 1) return CRYO_MENU_PAGE_LOAD;
    if (map_loaded == 1 && main_mode == 2) return CRYO_MENU_PAGE_SAVE;
    return CRYO_MENU_PAGE_OTHER;
}

unsigned cryo_menu_scroll_page_routes(int page)
{
    if (page == CRYO_MENU_PAGE_LOAD) return (1u << 2) | (1u << 3);
    if (page == CRYO_MENU_PAGE_SAVE) return 1u << 4;
    return 0;
}

float cryo_menu_scroll_maximum(int page, int route, float autosaves, float manual_max,
                               float total, float load_item)
{
    if (page == CRYO_MENU_PAGE_LOAD && route == 2)
        return cryo_menu_scroll_max_rows(autosaves, 7.f);
    if (page == CRYO_MENU_PAGE_LOAD && route == 3) {
        /* The original slider caps at 11.4; the script consumes int(scroll). */
        float row_max = cryo_menu_scroll_max_rows(total - load_item, 7.f);
        float slider_max = isfinite(manual_max) ? fmaxf(0.f, manual_max) : 0.f;
        return fminf(row_max, slider_max);
    }
    if (page == CRYO_MENU_PAGE_SAVE && route == 4)
        return cryo_menu_scroll_max_rows(total - load_item, 20.f);
    return 0.f;
}

int *cryo_menu_scroll_route_index(int route, int *auto_index, int *manual_index, int *save_index)
{
    if (route == 2) return auto_index;
    if (route == 3) return manual_index;
    if (route == 4) return save_index;
    return 0;
}

float cryo_menu_scroll_clamp(float offset, float maximum)
{
    if (!isfinite(maximum) || maximum < 0.f) maximum = 0.f;
    if (!isfinite(offset) || offset < 0.f) return 0.f;
    return offset > maximum ? maximum : offset;
}

float cryo_menu_scroll_drag(float offset, float finger_delta, float maximum)
{
    if (!isfinite(finger_delta)) return cryo_menu_scroll_clamp(offset, maximum);
    return cryo_menu_scroll_clamp(offset - finger_delta, maximum);
}

float cryo_menu_scroll_row_delta(float finger_pixels, float row_height)
{
    if (!isfinite(finger_pixels) || !isfinite(row_height) || row_height <= 0.f) return 0.f;
    return finger_pixels / row_height;
}

int cryo_menu_scroll_map_point(float normalized_x, float normalized_y, int screen_w, int screen_h,
                               float *logical_x, float *logical_y)
{
    if (!logical_x || !logical_y || screen_w <= 0 || screen_h <= 0 ||
        !isfinite(normalized_x) || !isfinite(normalized_y)) return 0;
    float logical_width = 768.f * (float)screen_w / (float)screen_h;
    *logical_x = normalized_x * logical_width - (logical_width - 1024.f) * 0.5f;
    *logical_y = normalized_y * 768.f;
    return isfinite(*logical_x) && isfinite(*logical_y);
}

float cryo_menu_scroll_max_rows(float total_rows, float visible_rows)
{
    if (!isfinite(total_rows) || !isfinite(visible_rows) || total_rows <= visible_rows) return 0.f;
    return total_rows - visible_rows;
}

float cryo_menu_scroll_fling(cryo_menu_scroll_t *state, float dt_seconds, float maximum)
{
    if (!state) return 0.f;
    if (!isfinite(dt_seconds) || dt_seconds <= 0.f) return cryo_menu_scroll_clamp(state->offset, maximum);
    if (dt_seconds > .1f) dt_seconds = .1f;
    state->offset = cryo_menu_scroll_clamp(state->offset + state->velocity * dt_seconds, maximum);
    state->velocity *= powf(.05f, dt_seconds); /* 5% speed after one second. */
    if ((state->offset <= 0.f && state->velocity < 0.f) ||
        (state->offset >= maximum && state->velocity > 0.f)) state->velocity = 0.f;
    if (fabsf(state->velocity) < .5f) state->velocity = 0.f;
    return state->offset;
}

int cryo_menu_scroll_gesture(int route, float dx, float dy, float slop)
{
    if (route < 0) return CRYO_MENU_GESTURE_WAIT;
    int scrollable = (route & 0x100) != 0;
    route &= 0xff;
    if (route <= 0 || !isfinite(dx) || !isfinite(dy) || !isfinite(slop) || slop < 0.f)
        return CRYO_MENU_GESTURE_WAIT;
    float ax = fabsf(dx), ay = fabsf(dy);
    if (ay > slop && ay > ax)
        return scrollable ? CRYO_MENU_GESTURE_SCROLL : CRYO_MENU_GESTURE_SUPPRESS;
    if (ax > slop && ax >= ay) return CRYO_MENU_GESTURE_PRESS;
    return CRYO_MENU_GESTURE_WAIT;
}

int cryo_menu_scroll_long_press(int route, float dx, float dy, float slop,
                                uint64_t elapsed_ms, uint64_t hold_ms)
{
    if (route < 0 || (route & 0xff) == 0 || !isfinite(dx) || !isfinite(dy) || !isfinite(slop) || slop < 0.f)
        return 0;
    return fabsf(dx) <= slop && fabsf(dy) <= slop && elapsed_ms >= hold_ms;
}
