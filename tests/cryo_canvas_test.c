#include "cryo_canvas.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>

static void near(float actual, float expected, float eps)
{
    assert(isfinite(actual));
    assert(fabsf(actual - expected) <= eps);
}

static void round_trip(float width, float height)
{
    cryo_canvas_transform t;
    assert(cryo_canvas_init(&t, width, height, 1024.f, 768.f));
    const float points[][2] = {{0.f, 0.f}, {512.f, 384.f}, {1024.f, 768.f}, {81.25f, 702.5f}};
    for (unsigned i = 0; i < sizeof points / sizeof points[0]; ++i) {
        float nx, ny, x, y;
        assert(cryo_canvas_canvas_to_screen(&t, points[i][0], points[i][1], &nx, &ny));
        assert(cryo_canvas_screen_to_canvas(&t, nx, ny, &x, &y));
        near(x, points[i][0], 0.002f);
        near(y, points[i][1], 0.002f);
    }
}

int main(void)
{
    cryo_canvas_transform t;
    assert(cryo_canvas_init(&t, 1600.f, 1200.f, 1024.f, 768.f));
    near(t.scale, 1.5625f, 0.f);
    near(t.offset_x, 0.f, 0.f);
    near(t.offset_y, 0.f, 0.f);
    near(cryo_canvas_map_x(&t, 512.f), 800.f, 0.f);
    near(cryo_canvas_map_length(&t, 32.f), 50.f, 0.f);
    near(cryo_canvas_engine_pixel_to_canvas(312.5f, 1600.f, 1024.f), 200.f, 0.f);

    assert(cryo_canvas_init(&t, 1920.f, 1080.f, 1024.f, 768.f));
    near(t.scale, 1.40625f, 0.f);
    near(t.offset_x, 240.f, 0.f);
    near(cryo_canvas_map_x(&t, 0.f), 240.f, 0.f);
    near(cryo_canvas_map_x(&t, 1024.f), 1680.f, 0.f);

    assert(cryo_canvas_init(&t, 2084.f, 948.f, 1024.f, 768.f));
    near(t.scale, 948.f / 768.f, 0.00001f);
    near(t.offset_x, (2084.f - (948.f / 768.f) * 1024.f) * 0.5f, 0.0001f);
    float engine_pixel = 200.f * 2084.f / 1024.f;
    near(cryo_canvas_engine_pixel_to_canvas(engine_pixel, 2084.f, 1024.f), 200.f, 0.0001f);
    float x_coordinate = cryo_canvas_map_engine_output(&t, engine_pixel, 2084.f, 1, CRYO_CANVAS_COORDINATE);
    float x_length = cryo_canvas_map_engine_output(&t, engine_pixel, 2084.f, 1, CRYO_CANVAS_LENGTH);
    near(x_coordinate - x_length, t.offset_x, 0.0001f);
    near(cryo_canvas_map_engine_output(&t, 2084.f, 2084.f, 1, CRYO_CANVAS_FULL_EXTENT), 2084.f, 0.f);
    near(cryo_canvas_map_engine_output(&t, 948.f, 948.f, 0, CRYO_CANVAS_FULL_EXTENT), 948.f, 0.f);
    round_trip(2084.f, 948.f);
    /* Render scale is isotropic: normalized canvas placement must not change. */
    cryo_canvas_transform half;
    assert(cryo_canvas_init(&half, 1042.f, 474.f, 1024.f, 768.f));
    near(half.offset_x / half.width, t.offset_x / t.width, 0.00001f);
    round_trip(1042.f, 474.f);

    float x, y;
    assert(cryo_canvas_screen_to_canvas(&t, 0.f, 0.5f, &x, &y));
    near(x, 0.f, 0.f); /* taps in the left black bar clamp to the canvas edge */
    assert(cryo_canvas_init(&t, 1920.f, 1080.f, 1024.f, 768.f));
    const float pi = 3.14159265358979323846f;
    near(cryo_aspect_widen_world_fov(pi / 2.f, 4.f / 3.f), pi / 2.f, 0.f);
    near(cryo_aspect_widen_world_fov(pi / 2.f, 16.f / 9.f), pi / 2.f, 0.f);
    near(cryo_aspect_widen_world_fov(pi / 2.f, 2.198f),
         2.f * atanf(tanf(pi / 4.f) * 2.198f / (16.f / 9.f)), 0.000001f);
    float wide_fov = cryo_aspect_widen_world_fov(pi / 2.f, 2.198f);
    near(tanf(wide_fov * 0.5f) / 2.198f, 1.f / (16.f / 9.f), 0.00001f);
    near(cryo_aspect_viewmodel_xscale(2.f, 4.f / 3.f), 1.5f, 0.00001f);
    near(cryo_aspect_viewmodel_xscale(2.f, 2084.f / 948.f), 2.f / (2084.f / 948.f), 0.00001f);
    puts("Cryostasis canvas/aspect formulas OK");
    return 0;
}
