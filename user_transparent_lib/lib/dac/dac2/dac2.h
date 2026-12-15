#ifndef OMNI_DAC2_H
#define OMNI_DAC2_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — STM32F429 Hardware DAC2 (PA5 / J5.2)
 *
 * Supports both:
 *   - Discrete static values (raw 0..4095, mV, or Volts 0.0..3.3V)
 *   - Hardware-timed TIM6 DDS waveforms (Sine, Square/PWM, Triangle, Sawtooth,
 *     Reverse Sawtooth, DC, and Custom 256-point Arbitrary LUT)
 * ============================================================================
 */

#include "../dac_common.h"

#ifdef __cplusplus
extern "C" {
#endif

omni_status_t omni_dac2_start(omni_device_t *dev);
omni_status_t omni_dac2_stop(omni_device_t *dev);
omni_status_t omni_dac2_write_raw(omni_device_t *dev, uint16_t raw_12bit);
omni_status_t omni_dac2_write_mv(omni_device_t *dev, uint16_t millivolts);
omni_status_t omni_dac2_write_voltage(omni_device_t *dev, float volts);
omni_status_t omni_dac2_read_raw(omni_device_t *dev, uint16_t *out_raw);

omni_status_t omni_dac2_wave_start(omni_device_t *dev, const omni_dac_wave_config_t *cfg);
omni_status_t omni_dac2_wave_sine(omni_device_t *dev, float freq_hz, float amp_vpp, float offset_v);
omni_status_t omni_dac2_wave_square(omni_device_t *dev, float freq_hz, float amp_vpp, float offset_v, float duty_pct);
omni_status_t omni_dac2_wave_triangle(omni_device_t *dev, float freq_hz, float amp_vpp, float offset_v);
omni_status_t omni_dac2_wave_sawtooth(omni_device_t *dev, float freq_hz, float amp_vpp, float offset_v, bool reverse);
omni_status_t omni_dac2_wave_custom(omni_device_t *dev, float freq_hz,
                                    const uint16_t *lut_samples, uint16_t sample_count,
                                    float phase_deg, uint32_t duration_ms);
omni_status_t omni_dac2_wave_stop(omni_device_t *dev);
omni_status_t omni_dac2_wave_status(omni_device_t *dev, omni_dac_wave_status_t *out_status);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_DAC2_H */
