#ifndef OMNI_ADC2_H
#define OMNI_ADC2_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — STM32F429 Hardware ADC2 (PC1 / J5.8)
 *
 * Pin: PC1 (ADC2_IN11, 12-bit, 0..3.3V) on J5 Pin 8 (labeled "ADC2")
 * ============================================================================
 */

#include "../adc_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    omni_device_t    *dev;
    omni_adc_config_t cfg;
} omni_adc2_t;

omni_status_t omni_adc2_open(omni_adc2_t *adc, omni_device_t *dev,
                             uint32_t sample_rate_hz, float vref_volts);
omni_status_t omni_adc2_set_config(omni_adc2_t *adc, const omni_adc_config_t *cfg);
omni_status_t omni_adc2_set_sample_rate(omni_adc2_t *adc, uint32_t sample_rate_hz);

omni_status_t omni_adc2_read_raw(omni_adc2_t *adc, uint16_t *out_raw);
omni_status_t omni_adc2_read_mv(omni_adc2_t *adc, uint16_t *out_mv);
omni_status_t omni_adc2_read_voltage(omni_adc2_t *adc, float *out_volts);
omni_status_t omni_adc2_read_averaged_voltage(omni_adc2_t *adc, uint16_t num_samples, float *out_volts);

omni_status_t omni_adc2_capture_burst(omni_adc2_t *adc,
                                      uint16_t *out_samples, uint16_t count,
                                      omni_adc_burst_info_t *out_info);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_ADC2_H */
