#ifndef OMNI_DAC_COMMON_H
#define OMNI_DAC_COMMON_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — DAC Common Definitions (12-bit + DDS)
 *
 * Exposed Hardware DAC Channels on STM32F429VIT6 (wifi_omnipy_v105C, J5):
 *   - DAC1 (lib/dac/dac1/dac1.h): PA4 (DAC_OUT1) -> J5 Pins 4 & 7 (22 ohm R25)
 *   - DAC2 (lib/dac/dac2/dac2.h): PA5 (DAC_OUT2) -> J5 Pin 2      (22 ohm R24)
 *   Note on v105C PCB silkscreen: J5 Pin 2 is silkscreened "DAC1" (PA5=DAC2),
 *   and J5 Pin 4/7 is silkscreened "DAC2" (PA4=DAC1). Library names follow
 *   actual STM32F429 hardware peripherals (DAC1 = PA4, DAC2 = PA5).
 *
 * Capabilities:
 *   1) Static Discrete Value Output (wenp_dac = 38):
 *      12-bit raw (0..4095), millivolts (0..3300 mV), or Volts (0.0..3.3 V)
 *   2) Hardware-Timed TIM6 DDS Waveform Generator (WENP_CMD_DAC_WAVE = 168):
 *      50 kHz HW DDS update rate on STM32F429 (2 kHz in QEMU) supporting
 *      independent or dual-channel DC, Sine, Square/PWM, Triangle, Sawtooth,
 *      Reverse Sawtooth, and 256-point Custom Arbitrary LUT waveforms!
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OMNI_DAC_MAX_RAW         4095U
#define OMNI_DAC_VREF_V          3.3f
#define OMNI_DAC_MAX_LUT_POINTS  OMNI_WIRE_DAC_WAVE_MAX_SAMPLES /* 256 x uint16_t = 512 bytes (560 B wire pkt) */
#define OMNI_DAC_MAX_LUT_BYTES   (OMNI_DAC_MAX_LUT_POINTS * sizeof(uint16_t)) /* 512 bytes */

typedef enum {
    OMNI_DAC_WAVE_DC           = 0,  /* Constant DC level (offset_v) */
    OMNI_DAC_WAVE_SINE         = 1,  /* Sinusoid */
    OMNI_DAC_WAVE_SQUARE       = 2,  /* Square / PWM (configurable duty_pct) */
    OMNI_DAC_WAVE_TRIANGLE     = 3,  /* Symmetric triangle wave */
    OMNI_DAC_WAVE_SAWTOOTH     = 4,  /* Rising sawtooth ramp */
    OMNI_DAC_WAVE_REV_SAWTOOTH = 5,  /* Falling sawtooth ramp */
    OMNI_DAC_WAVE_CUSTOM       = 6   /* User arbitrary 12-bit LUT (2..256 points) */
} omni_dac_wave_shape_t;

typedef struct {
    omni_dac_wave_shape_t shape;
    float                 freq_hz;     /* Output frequency in Hz (e.g. 1000.0f) */
    float                 amp_vpp;     /* Peak-to-peak amplitude in Volts (0.0 .. 3.3) */
    float                 offset_v;    /* Center DC offset in Volts (0.0 .. 3.3) */
    float                 duty_pct;    /* Square duty cycle % (0.1 .. 99.9; 0 -> 50%) */
    float                 phase_deg;   /* Initial phase offset in degrees (0 .. 359.9) */
    uint32_t              duration_ms; /* 0 = continuous; >0 = auto-stop after N ms */
} omni_dac_wave_config_t;

typedef struct {
    bool                  active;
    bool                  ch1_running;
    bool                  ch2_running;
    omni_dac_wave_shape_t shape;
    float                 freq_hz;
    uint32_t              dds_sample_rate_hz;
    uint16_t              live_raw_dac1;
    uint16_t              live_raw_dac2;
    uint32_t              timestamp_ms;
} omni_dac_wave_status_t;

static inline uint16_t omni_dac_volts_to_raw(float volts)
{
    if (volts <= 0.0f) return 0U;
    if (volts >= OMNI_DAC_VREF_V) return OMNI_DAC_MAX_RAW;
    return (uint16_t)((volts / OMNI_DAC_VREF_V) * (float)OMNI_DAC_MAX_RAW + 0.5f);
}

static inline float omni_dac_raw_to_volts(uint16_t raw)
{
    if (raw > OMNI_DAC_MAX_RAW) raw = OMNI_DAC_MAX_RAW;
    return ((float)raw * OMNI_DAC_VREF_V) / (float)OMNI_DAC_MAX_RAW;
}

/* Shared low-level channel ops (ch: 1 = DAC1, 2 = DAC2, 3 = Dual Both) */
omni_status_t omni_dac_ch_start(omni_device_t *dev, uint8_t ch);
omni_status_t omni_dac_ch_stop(omni_device_t *dev, uint8_t ch);
omni_status_t omni_dac_ch_write_raw(omni_device_t *dev, uint8_t ch, uint16_t val1, uint16_t val2);
omni_status_t omni_dac_ch_read_raw(omni_device_t *dev, uint8_t ch, uint16_t *out1, uint16_t *out2);

omni_status_t omni_dac_ch_wave_start(omni_device_t *dev, uint8_t ch, const omni_dac_wave_config_t *cfg);
omni_status_t omni_dac_ch_wave_start_custom(omni_device_t *dev, uint8_t ch,
                                            float freq_hz,
                                            const uint16_t *lut_samples, uint16_t sample_count,
                                            float phase_deg, uint32_t duration_ms);
omni_status_t omni_dac_ch_wave_stop(omni_device_t *dev, uint8_t ch);
omni_status_t omni_dac_ch_wave_status(omni_device_t *dev, uint8_t ch, omni_dac_wave_status_t *out_status);

/* Dual-channel convenience */
omni_status_t omni_dac_dual_write_voltage(omni_device_t *dev, float dac1_volts, float dac2_volts);
omni_status_t omni_dac_dual_wave_stop(omni_device_t *dev);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_DAC_COMMON_H */
