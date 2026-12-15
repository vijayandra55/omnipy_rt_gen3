#include "dac2.h"

omni_status_t omni_dac2_start(omni_device_t *dev)
{
    return omni_dac_ch_start(dev, 2U);
}

omni_status_t omni_dac2_stop(omni_device_t *dev)
{
    return omni_dac_ch_stop(dev, 2U);
}

omni_status_t omni_dac2_write_raw(omni_device_t *dev, uint16_t raw_12bit)
{
    return omni_dac_ch_write_raw(dev, 2U, 0U, raw_12bit);
}

omni_status_t omni_dac2_write_mv(omni_device_t *dev, uint16_t millivolts)
{
    return omni_dac2_write_voltage(dev, (float)millivolts / 1000.0f);
}

omni_status_t omni_dac2_write_voltage(omni_device_t *dev, float volts)
{
    return omni_dac2_write_raw(dev, omni_dac_volts_to_raw(volts));
}

omni_status_t omni_dac2_read_raw(omni_device_t *dev, uint16_t *out_raw)
{
    return omni_dac_ch_read_raw(dev, 2U, NULL, out_raw);
}

omni_status_t omni_dac2_wave_start(omni_device_t *dev, const omni_dac_wave_config_t *cfg)
{
    return omni_dac_ch_wave_start(dev, 2U, cfg);
}

omni_status_t omni_dac2_wave_sine(omni_device_t *dev, float freq_hz, float amp_vpp, float offset_v)
{
    omni_dac_wave_config_t cfg = { OMNI_DAC_WAVE_SINE, freq_hz, amp_vpp, offset_v, 50.0f, 0.0f, 0U };
    return omni_dac_ch_wave_start(dev, 2U, &cfg);
}

omni_status_t omni_dac2_wave_square(omni_device_t *dev, float freq_hz, float amp_vpp, float offset_v, float duty_pct)
{
    omni_dac_wave_config_t cfg = { OMNI_DAC_WAVE_SQUARE, freq_hz, amp_vpp, offset_v, duty_pct, 0.0f, 0U };
    return omni_dac_ch_wave_start(dev, 2U, &cfg);
}

omni_status_t omni_dac2_wave_triangle(omni_device_t *dev, float freq_hz, float amp_vpp, float offset_v)
{
    omni_dac_wave_config_t cfg = { OMNI_DAC_WAVE_TRIANGLE, freq_hz, amp_vpp, offset_v, 50.0f, 0.0f, 0U };
    return omni_dac_ch_wave_start(dev, 2U, &cfg);
}

omni_status_t omni_dac2_wave_sawtooth(omni_device_t *dev, float freq_hz, float amp_vpp, float offset_v, bool reverse)
{
    omni_dac_wave_config_t cfg = {
        reverse ? OMNI_DAC_WAVE_REV_SAWTOOTH : OMNI_DAC_WAVE_SAWTOOTH,
        freq_hz, amp_vpp, offset_v, 50.0f, 0.0f, 0U
    };
    return omni_dac_ch_wave_start(dev, 2U, &cfg);
}

omni_status_t omni_dac2_wave_custom(omni_device_t *dev, float freq_hz,
                                    const uint16_t *lut_samples, uint16_t sample_count,
                                    float phase_deg, uint32_t duration_ms)
{
    return omni_dac_ch_wave_start_custom(dev, 2U, freq_hz, lut_samples, sample_count, phase_deg, duration_ms);
}

omni_status_t omni_dac2_wave_stop(omni_device_t *dev)
{
    return omni_dac_ch_wave_stop(dev, 2U);
}

omni_status_t omni_dac2_wave_status(omni_device_t *dev, omni_dac_wave_status_t *out_status)
{
    return omni_dac_ch_wave_status(dev, 2U, out_status);
}
