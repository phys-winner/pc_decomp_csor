/* Shared 2D fit transform for Cryostasis's 1024x768 canvas and pointer input. */
#ifndef CRYO_CANVAS_H
#define CRYO_CANVAS_H

typedef struct cryo_canvas_transform {
    float width, height, canvas_width, canvas_height;
    float scale, offset_x, offset_y;
} cryo_canvas_transform;

enum cryo_canvas_map_kind {
    CRYO_CANVAS_COORDINATE = 0,
    CRYO_CANVAS_LENGTH = 1,
    CRYO_CANVAS_FULL_EXTENT = 2
};

int cryo_canvas_init(cryo_canvas_transform *out, float width, float height,
                     float canvas_width, float canvas_height);
float cryo_canvas_map_x(const cryo_canvas_transform *t, float x);
float cryo_canvas_map_y(const cryo_canvas_transform *t, float y);
float cryo_canvas_map_length(const cryo_canvas_transform *t, float length);
float cryo_canvas_engine_pixel_to_canvas(float pixel, float pixel_extent, float canvas_extent);
float cryo_canvas_map_engine_output(const cryo_canvas_transform *t, float pixel,
                                    float pixel_extent, int horizontal,
                                    enum cryo_canvas_map_kind kind);
int cryo_canvas_screen_to_canvas(const cryo_canvas_transform *t, float nx, float ny,
                                 float *out_x, float *out_y);
int cryo_canvas_canvas_to_screen(const cryo_canvas_transform *t, float x, float y,
                                 float *out_nx, float *out_ny);
float cryo_aspect_widen_world_fov(float horizontal_radians, float aspect);
float cryo_aspect_viewmodel_xscale(float y_scale, float aspect);

#endif
