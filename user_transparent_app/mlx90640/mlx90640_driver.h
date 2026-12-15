#ifndef OMNI_APP_MLX90640_DRIVER_H
#define OMNI_APP_MLX90640_DRIVER_H

/*
 * ============================================================================
 * Melexis MLX90640 (32x24 Far-Infrared Thermal Sensor) Pure-C Host Driver
 * Built on top of OmniPy Transparent Library (`omni_i2c1_*` / `omni_i2c2_*`).
 *
 * Performs raw chunked I2C EEPROM (0x2400..0x273F) & RAM (0x0400..0x073F)
 * transactions over Wi-Fi Z-Protocol and computes full Stefan-Boltzmann
 * calibrated object temperatures (To in C) on the host PC.
 * ============================================================================
 */

#include "omni_transparent.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MLX90640_DEFAULT_ADDR 0x33U
#define MLX90640_WIDTH        32U
#define MLX90640_HEIGHT       24U
#define MLX90640_PIXELS       768U

/* Refresh Rate Codes (Control Register 1 bits 9..7) */
typedef enum {
    MLX90640_RATE_0_5HZ = 0,
    MLX90640_RATE_1HZ   = 1,
    MLX90640_RATE_2HZ   = 2,
    MLX90640_RATE_4HZ   = 3,
    MLX90640_RATE_8HZ   = 4,
    MLX90640_RATE_16HZ  = 5,
    MLX90640_RATE_32HZ  = 6,
    MLX90640_RATE_64HZ  = 7
} mlx90640_rate_t;

typedef struct {
    int16_t  kVdd;
    int16_t  vdd25;
    float    KvPTAT;
    float    KtPTAT;
    uint16_t vPTAT25;
    float    alphaPTAT;
    int16_t  gainEE;
    float    tgc;
    float    cpKv;
    float    cpKta;
    uint8_t  resolutionEE;
    uint8_t  calibrationModeEE;
    float    KsTa;
    float    ksTo[5];
    int16_t  ct[5];
    uint16_t alpha[MLX90640_PIXELS];
    uint8_t  alphaScale;
    int16_t  offset[MLX90640_PIXELS];
    int8_t   kta[MLX90640_PIXELS];
    uint8_t  ktaScale;
    int8_t   kv[MLX90640_PIXELS];
    uint8_t  kvScale;
    float    cpAlpha[2];
    int16_t  cpOffset[2];
    float    ilChessC[3];
    uint16_t brokenPixels[5];
    uint16_t outlierPixels[5];
} mlx90640_params_t;

typedef struct {
    omni_device_t    *dev;
    uint8_t           i2c_bus;  /* 1 = STM32 I2C1 (PB6/PB7), 2 = STM32 I2C2 (PB10/PB11) */
    uint8_t           i2c_addr; /* Default 0x33 */
    bool              initialized;
    mlx90640_params_t params;
    float             vdd;
    float             ta_c;
    float             temps_c[MLX90640_PIXELS];
} mlx90640_ctx_t;

/* Probe, dump 832-word EEPROM, extract calibration parameters, and set refresh rate */
omni_status_t mlx90640_init(mlx90640_ctx_t *ctx, omni_device_t *dev,
                            uint8_t i2c_bus, uint8_t i2c_addr,
                            mlx90640_rate_t refresh_rate);

/* Capture Subpage 0 + Subpage 1 over I2C and compute all 768 calibrated temperatures (C) */
omni_status_t mlx90640_capture_frame(mlx90640_ctx_t *ctx, float emissivity,
                                     float out_temps_c[MLX90640_PIXELS]);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_APP_MLX90640_DRIVER_H */
