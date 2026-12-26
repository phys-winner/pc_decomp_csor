/* Cryostasis's lifted mouse-to-camera conversion, shared with host tests.
 * Android uses 16 raw DirectInput units per host mouse count. */
#ifndef CRYO_GYRO_CAMERA_H
#define CRYO_GYRO_CAMERA_H
#include <math.h>
#include <stdint.h>

/* Measured, not read from the code: the lifted path says raw / 1000 * 30, but on the realme RMX3851 one host count turned
 * the view by 0.13106 / 0.28812 degrees (yaw / pitch, c.mousespeed 1.2, projection 1.7777 / 0.8087), 2.0833 times that, at
 * the speeds 1.2, 2.4, 3.48 and 4 alike; the shift of the picture agrees. Where the factor arises is not known. */
#define CRYO_MOUSE_DELTA_TO_CAMERA_UNITS (1.0f / 16.0f)
#define CRYO_ENGINE_UNITS_PER_HOST_COUNT 16.0f
#define CRYO_GYRO_TARGET_DEGREES_PER_COUNT 0.34f
#define CRYO_GYRO_REFERENCE_MOUSE_SPEED 1.2f
#define CRYO_GYRO_REFERENCE_MAX_MOUSE_SPEED 4.0f

static inline float cryo_mouse_degrees_per_count(float speed, float max_speed, float projection)
{
    if (!isfinite(speed) || !isfinite(max_speed) || !isfinite(projection) || projection <= 0.0f)
        return NAN;
    float gain = fminf(speed, max_speed) + 0.02f;
    float camera_units_per_count = CRYO_MOUSE_DELTA_TO_CAMERA_UNITS;
    return gain * camera_units_per_count * (180.0f / 3.14159265358979323846f) /
           (300.0f * projection);
}

/* Undo camera.s's FOV division so the calibration remains at the hip FOV. */
static inline float cryo_mouse_hip_projection(float current_projection, float zoom_power)
{
    if (!isfinite(current_projection) || current_projection <= 0.0f ||
        !isfinite(zoom_power) || zoom_power <= 0.0f) return current_projection;
    float hip_half_fov = atanf(1.0f / current_projection) * zoom_power;
    float hip_tangent = tanf(hip_half_fov);
    return isfinite(hip_tangent) && hip_tangent > 0.0f ? 1.0f / hip_tangent : current_projection;
}

/* BioShock's documented 0.34 degrees/count at every value of the game's mouse
 * speed option: the gyro has a sensitivity row of its own. The current
 * projection (zoom) still scales the look. Unknown speeds count as default. */
static inline float cryo_gyro_camera_scale(float hip_projection, float speed, float max_speed)
{
    if (!isfinite(speed) || !isfinite(max_speed) || speed <= 0.0f || max_speed <= 0.0f) {
        speed = CRYO_GYRO_REFERENCE_MOUSE_SPEED;
        max_speed = CRYO_GYRO_REFERENCE_MAX_MOUSE_SPEED;
    }
    float degrees_per_raw_unit = cryo_mouse_degrees_per_count(speed, max_speed, hip_projection);
    float degrees_per_host_count = degrees_per_raw_unit * CRYO_ENGINE_UNITS_PER_HOST_COUNT;
    return isfinite(degrees_per_host_count) && degrees_per_host_count > 0.000001f ?
           CRYO_GYRO_TARGET_DEGREES_PER_COUNT / degrees_per_host_count : 1.0f;
}

/* Hold input until it clears the game's dead band; do not lose accumulated angle. */
static inline int32_t cryo_take_look_delta(int64_t *pending, float deadband)
{
    if (!pending || !isfinite(deadband) || deadband < 0.0f || fabs((double)*pending) <= deadband)
        return 0;
    int32_t emitted = (int32_t)*pending;
    *pending = 0;
    return emitted;
}
#endif
