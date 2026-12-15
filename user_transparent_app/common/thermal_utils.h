#ifndef OMNI_APP_THERMAL_UTILS_H
#define OMNI_APP_THERMAL_UTILS_H

/*
 * Shared Thermal Colormap, Statistics & Image Export Utilities
 * (Zero external dependencies: PPM, 24-bit BMP, CSV, and ANSI 24-bit terminal preview)
 * Palettes match the Android Omnipy RT / OpenApp thermal viewer bit-for-bit.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    THERMAL_PALETTE_CALIBRATED = 0, /* OpenApp default: fixed 0.0 C .. 102.3 C Jet LUT */
    THERMAL_PALETTE_DYNAMIC    = 1, /* Auto-ranged [Tmin .. Tmax] Jet LUT */
    THERMAL_PALETTE_IRONBOW    = 2, /* Classic industrial Ironbow */
    THERMAL_PALETTE_GRAYSCALE  = 3  /* High-contrast monochrome grayscale */
} thermal_palette_t;

typedef struct {
    float    min_c;
    float    max_c;
    float    avg_c;
    float    center_c;
    uint16_t min_x, min_y;
    uint16_t max_x, max_y;
} thermal_stats_t;

thermal_palette_t thermal_parse_palette(const char *name);
const char       *thermal_palette_name(thermal_palette_t p);

void thermal_compute_stats(const float *temps_c, uint16_t w, uint16_t h, thermal_stats_t *out);
void thermal_temp_to_rgb(float temp_c, float t_min, float t_max,
                         thermal_palette_t palette,
                         uint8_t *r, uint8_t *g, uint8_t *b);

bool thermal_save_csv(const char *path, const float *temps_c, uint16_t w, uint16_t h);
bool thermal_save_ppm(const char *path, const float *temps_c, uint16_t w, uint16_t h,
                      thermal_palette_t palette, uint16_t scale);
bool thermal_save_bmp(const char *path, const float *temps_c, uint16_t w, uint16_t h,
                      thermal_palette_t palette, uint16_t scale);
void thermal_print_ansi(const float *temps_c, uint16_t w, uint16_t h,
                        thermal_palette_t palette, uint16_t step_x, uint16_t step_y);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_APP_THERMAL_UTILS_H */
