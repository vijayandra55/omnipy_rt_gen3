#include "adc1.h"
#include <string.h>

omni_status_t omni_adc1_open(omni_adc1_t *adc, omni_device_t *dev,
                             uint32_t sample_rate_hz, float vref_volts)
{
    if (!adc || !dev) return OMNI_ERR_INVALID_ARG;
    memset(adc, 0, sizeof(*adc));
    adc->dev                = dev;
    adc->cfg.sample_rate_hz = sample_rate_hz;
    adc->cfg.vref_volts     = (vref_volts > 0.0f) ? vref_volts : OMNI_ADC_DEFAULT_VREF_V;
    adc->cfg.average_count  = 1U;
    return OMNI_OK;
}

omni_status_t omni_adc1_set_config(omni_adc1_t *adc, const omni_adc_config_t *cfg)
{
    if (!adc || !cfg) return OMNI_ERR_INVALID_ARG;
    adc->cfg = *cfg;
    if (adc->cfg.vref_volts <= 0.0f) adc->cfg.vref_volts = OMNI_ADC_DEFAULT_VREF_V;
    if (adc->cfg.average_count == 0U) adc->cfg.average_count = 1U;
    return OMNI_OK;
}

omni_status_t omni_adc1_set_sample_rate(omni_adc1_t *adc, uint32_t sample_rate_hz)
{
    if (!adc) return OMNI_ERR_INVALID_ARG;
    adc->cfg.sample_rate_hz = sample_rate_hz;
    return OMNI_OK;
}

omni_status_t omni_adc1_read_raw(omni_adc1_t *adc, uint16_t *out_raw)
{
    if (!adc || !adc->dev || !out_raw) return OMNI_ERR_INVALID_ARG;
    return omni_adc_ch_read_raw(adc->dev, 1U, out_raw, NULL);
}

omni_status_t omni_adc1_read_mv(omni_adc1_t *adc, uint16_t *out_mv)
{
    if (!adc || !adc->dev || !out_mv) return OMNI_ERR_INVALID_ARG;
    return omni_adc_ch_read_mv(adc->dev, 1U, out_mv, NULL);
}

omni_status_t omni_adc1_read_voltage(omni_adc1_t *adc, float *out_volts)
{
    if (!adc || !out_volts) return OMNI_ERR_INVALID_ARG;
    uint16_t raw = 0;
    omni_status_t st = omni_adc1_read_raw(adc, &raw);
    if (st == OMNI_OK) *out_volts = omni_adc_raw_to_volts(raw, adc->cfg.vref_volts);
    return st;
}

omni_status_t omni_adc1_read_averaged_voltage(omni_adc1_t *adc, uint16_t num_samples, float *out_volts)
{
    if (!adc || !adc->dev || !out_volts) return OMNI_ERR_INVALID_ARG;
    if (num_samples == 0U) num_samples = adc->cfg.average_count ? adc->cfg.average_count : 16U;
    if (num_samples > OMNI_ADC_MAX_BURST) num_samples = OMNI_ADC_MAX_BURST;

    uint16_t samples[OMNI_ADC_MAX_BURST];
    omni_adc_burst_info_t info;
    omni_status_t st = omni_adc1_capture_burst(adc, samples, num_samples, &info);
    if (st != OMNI_OK || info.count == 0U) return (st != OMNI_OK) ? st : OMNI_ERR_IO;

    uint64_t sum = 0;
    for (uint16_t i = 0; i < info.count; i++) sum += samples[i];
    float avg_raw = (float)sum / (float)info.count;
    *out_volts = (avg_raw * adc->cfg.vref_volts) / (float)OMNI_ADC_MAX_RAW;
    return OMNI_OK;
}

omni_status_t omni_adc1_capture_burst(omni_adc1_t *adc,
                                      uint16_t *out_samples, uint16_t count,
                                      omni_adc_burst_info_t *out_info)
{
    if (!adc || !adc->dev) return OMNI_ERR_INVALID_ARG;
    return omni_adc_ch_read_burst(adc->dev, 1U, out_samples, count,
                                  adc->cfg.sample_rate_hz, out_info);
}

omni_status_t omni_adc1_read_temp_c(omni_adc1_t *adc, float *out_temp_c)
{
    if (!adc || !adc->dev) return OMNI_ERR_INVALID_ARG;
    return omni_adc_read_chip_temp_c(adc->dev, out_temp_c, NULL);
}
