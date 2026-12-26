#ifndef CRYO_ASPECT_H
#define CRYO_ASPECT_H

int void_cryo_aspect_fix_enabled(void);
void void_cryo_aspect_world(void);
void void_cryo_aspect_world_final(void);
void void_cryo_aspect_viewmodel(void);
void void_cryo_viewmodel_matrix(void);
int void_cryo_viewmodel_is_ammo(void);
int void_cryo_script_float(const char *name, int *cached, float *value);
int void_cryo_script_array(const char *name0, int *cached, int count, float *values);
float void_cryo_aspect_map_2d_output(float pixel, int horizontal, int kind);
void void_cryo_canvas_dimensions(int *width, int *height);
void void_cryo_input_dimensions(int *width, int *height);

#endif
