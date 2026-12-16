#ifndef OMNI_ADC_COMMON_H
#define OMNI_ADC_COMMON_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — ADC Common Definitions (12-bit, 0..3.3V)
 *
 * Exposed Hardware ADC Channels on STM32F429VIT6 (wifi_omnipy_v105C, J5):
 *   - ADC1 (lib/adc/adc1/adc1.h): PC0 (ADC1_IN10) -> J5 Pins 5 & 6 (22 ohm R26)
 *   - ADC2 (lib/adc/adc2/adc2.h): PC1 (ADC2_IN11) -> J5 Pin 8      (22 ohm R27)
 *   - Internal Junction Temp    : ADC1 Internal Temp Sensor (factory calibrated)
 *
 * Burst Sampling Options:
 *   - Configurable sample rate: 0 (maximum speed) or 50 Hz .. 200,000 Hz
 *     (DWT cycle-counter paced on STM32F429 @ 168 MHz)
 *   - Up to 512 x 12-bit samples per burst transaction
 *   - Returns exact measured sample rate (Hz) and capture duration (us)
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include "../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OMNI_ADC_MAX_RAW        4095U
#define OMNI_ADC_DEFAULT_VREF_V 3.3f
#define OMNI_ADC_MAX_BURST      OMNI_WIRE_ADC_MAX_SAMPLES /* 512 x uint16_t = 1024 bytes (1056 B wire pkt) */
#define OMNI_ADC_MAX_BURST_BYTES (OMNI_ADC_MAX_BURST * sizeof(uint16_t)) /* 1024 bytes */

typedef struct {
    uint32_t sample_rate_hz;  /* Target sampling rate in Hz (0 = max speed, up to 200000 Hz) */
    float    vref_volts;      /* Reference voltage (default 3.3f V) */
    uint16_t average_count;   /* Software averaging count for read_averaged (default 1) */
} omni_adc_config_t;

typedef struct {
    uint16_t count;           /* Number of valid 12-bit samples captured */
    uint32_t actual_rate_hz;  /* Actual measured hardware sampling rate (Hz) */
    uint32_t duration_us;     /* Total hardware capture duration (us) */
    uint32_t timestamp_ms;    /* Board FreeRTOS tick timestamp (ms) */
} omni_adc_burst_info_t;

static inline omni_adc_config_t omni_adc_default_config(void)
{
    omni_adc_config_t cfg = { 10000U, OMNI_ADC_DEFAULT_VREF_V, 1U };
    return cfg;
}

static inline float omni_adc_raw_to_volts(uint16_t raw, float vref_volts)
{
    float vref = (vref_volts > 0.0f) ? vref_volts : OMNI_ADC_DEFAULT_VREF_V;
    return ((float)raw * vref) / (float)OMNI_ADC_MAX_RAW;
}

/* Shared channel helpers (ch: 1 = ADC1, 2 = ADC2, 3 = Both) */
omni_status_t omni_adc_ch_read_raw(omni_device_t *dev, uint8_t ch, uint16_t *val1, uint16_t *val2);
omni_status_t omni_adc_ch_read_mv(omni_device_t *dev, uint8_t ch, uint16_t *mv1, uint16_t *mv2);
omni_status_t omni_adc_ch_read_burst(omni_device_t *dev, uint8_t ch,
                                     uint16_t *out_samples, uint16_t req_count,
                                     uint32_t sample_rate_hz,
                                     omni_adc_burst_info_t *out_info);

/* Dual-channel synchronized capture (reads alternating ADC1, ADC2 into separate arrays) */
omni_status_t omni_adc_dual_read_raw(omni_device_t *dev, uint16_t *out_adc1, uint16_t *out_adc2);
omni_status_t omni_adc_dual_read_burst(omni_device_t *dev,
                                       uint16_t *out_adc1, uint16_t *out_adc2,
                                       uint16_t pairs_count, uint32_t sample_rate_hz,
                                       omni_adc_burst_info_t *out_info);

/* Read STM32F429 internal die/junction temperature in degrees Celsius */
omni_status_t omni_adc_read_chip_temp_c(omni_device_t *dev, float *out_temp_c, uint16_t *out_raw);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_ADC_COMMON_H */
