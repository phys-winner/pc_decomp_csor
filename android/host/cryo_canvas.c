#include "cryo_canvas.h"
#include <math.h>

int cryo_canvas_init(cryo_canvas_transform *out, float width, float height,
                     float canvas_width, float canvas_height)
{
    if (!out || !isfinite(width) || !isfinite(height) || !isfinite(canvas_width) ||
        !isfinite(canvas_height) || width <= 0.f || height <= 0.f ||
        canvas_width <= 0.f || canvas_height <= 0.f) return 0;
    float sx = width / canvas_width, sy = height / canvas_height;
    out->width = width;
    out->height = height;
    out->canvas_width = canvas_width;
    out->canvas_height = canvas_height;
    out->scale = sx < sy ? sx : sy;
    out->offset_x = (width - canvas_width * out->scale) * 0.5f;
    out->offset_y = (height - canvas_height * out->scale) * 0.5f;
    return isfinite(out->scale) && out->scale > 0.f;
}

float cryo_canvas_map_x(const cryo_canvas_transform *t, float x)
{
    return t ? t->offset_x + t->scale * x : x;
}

float cryo_canvas_map_y(const cryo_canvas_transform *t, float y)
{
    return t ? t->offset_y + t->scale * y : y;
}

float cryo_canvas_map_length(const cryo_canvas_transform *t, float length)
{
    return t ? t->scale * length : length;
}

float cryo_canvas_engine_pixel_to_canvas(float pixel, float pixel_extent, float canvas_extent)
{
    return isfinite(pixel) && isfinite(pixel_extent) && isfinite(canvas_extent) &&
           pixel_extent > 0.f && canvas_extent > 0.f ? pixel * canvas_extent / pixel_extent : pixel;
}

float cryo_canvas_map_engine_output(const cryo_canvas_transform *t, float pixel,
                                    float pixel_extent, int horizontal,
                                    enum cryo_canvas_map_kind kind)
{
    if (!t || !isfinite(pixel)) return pixel;
    if (kind == CRYO_CANVAS_FULL_EXTENT) return pixel;
    float canvas_extent = horizontal ? t->canvas_width : t->canvas_height;
    float coordinate = cryo_canvas_engine_pixel_to_canvas(pixel, pixel_extent, canvas_extent);
    if (kind == CRYO_CANVAS_LENGTH) return cryo_canvas_map_length(t, coordinate);
    return horizontal ? cryo_canvas_map_x(t, coordinate) : cryo_canvas_map_y(t, coordinate);
}

static float clamp(float value, float lo, float hi)
{
    return value < lo ? lo : value > hi ? hi : value;
}

int cryo_canvas_screen_to_canvas(const cryo_canvas_transform *t, float nx, float ny,
                                 float *out_x, float *out_y)
{
    if (!t || !out_x || !out_y || !isfinite(nx) || !isfinite(ny)) return 0;
    nx = clamp(nx, 0.f, 1.f);
    ny = clamp(ny, 0.f, 1.f);
    *out_x = clamp((nx * t->width - t->offset_x) / t->scale, 0.f, t->canvas_width);
    *out_y = clamp((ny * t->height - t->offset_y) / t->scale, 0.f, t->canvas_height);
    return 1;
}

int cryo_canvas_canvas_to_screen(const cryo_canvas_transform *t, float x, float y,
                                 float *out_nx, float *out_ny)
{
    if (!t || !out_nx || !out_ny || !isfinite(x) || !isfinite(y)) return 0;
    x = clamp(x, 0.f, t->canvas_width);
    y = clamp(y, 0.f, t->canvas_height);
    *out_nx = clamp(cryo_canvas_map_x(t, x) / t->width, 0.f, 1.f);
    *out_ny = clamp(cryo_canvas_map_y(t, y) / t->height, 0.f, 1.f);
    return 1;
}

float cryo_aspect_widen_world_fov(float horizontal_radians, float aspect)
{
    if (!isfinite(horizontal_radians) || !isfinite(aspect) || aspect <= 16.f / 9.f ||
        horizontal_radians <= 0.f || horizontal_radians >= 3.14159265358979323846f) return horizontal_radians;
    return 2.f * atanf(tanf(horizontal_radians * 0.5f) * aspect / (16.f / 9.f));
}

float cryo_aspect_viewmodel_xscale(float y_scale, float aspect)
{
    return isfinite(y_scale) && isfinite(aspect) && aspect > 0.f ? y_scale / aspect : y_scale;
}
