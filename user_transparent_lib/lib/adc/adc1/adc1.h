#ifndef OMNI_ADC1_H
#define OMNI_ADC1_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — STM32F429 Hardware ADC1 (PC0 / J5.5-6)
 *
 * Pin: PC0 (ADC1_IN10, 12-bit, 0..3.3V) on J5 Pins 5 & 6 (labeled "ADC1")
 * ============================================================================
 */

#include "../adc_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    omni_device_t    *dev;
    omni_adc_config_t cfg;
} omni_adc1_t;

/* Initialize ADC1 handle with sampling frequency (Hz) and optional vref (0 -> 3.3V) */
omni_status_t omni_adc1_open(omni_adc1_t *adc, omni_device_t *dev,
                             uint32_t sample_rate_hz, float vref_volts);

/* Update sampling rate / averaging / vref options */
omni_status_t omni_adc1_set_config(omni_adc1_t *adc, const omni_adc_config_t *cfg);
omni_status_t omni_adc1_set_sample_rate(omni_adc1_t *adc, uint32_t sample_rate_hz);

/* Single-sample reads */
omni_status_t omni_adc1_read_raw(omni_adc1_t *adc, uint16_t *out_raw);
omni_status_t omni_adc1_read_mv(omni_adc1_t *adc, uint16_t *out_mv);
omni_status_t omni_adc1_read_voltage(omni_adc1_t *adc, float *out_volts);

/* Software-averaged voltage read (uses cfg.average_count burst samples) */
omni_status_t omni_adc1_read_averaged_voltage(omni_adc1_t *adc, uint16_t num_samples, float *out_volts);

/* Timed hardware burst capture (up to 512 samples at configured sample_rate_hz) */
omni_status_t omni_adc1_capture_burst(omni_adc1_t *adc,
                                      uint16_t *out_samples, uint16_t count,
                                      omni_adc_burst_info_t *out_info);

/* Convenience: read internal STM32F429 junction temperature via ADC1 */
omni_status_t omni_adc1_read_temp_c(omni_adc1_t *adc, float *out_temp_c);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_ADC1_H */
