#include "dac_common.h"
#include <string.h>
#include <math.h>

static omni_status_t map_dac_status(int32_t fw_status)
{
    switch (fw_status) {
    case 0:   return OMNI_OK;
    case -1:  return OMNI_ERR_HW;
    case -2:  return OMNI_ERR_INVALID_ARG;
    case -3:  return OMNI_ERR_BUSY;
    case -10: return OMNI_ERR_PYTHON_ACTIVE;
    case -11: return OMNI_ERR_MODE_MISMATCH;
    default:  return OMNI_ERR_HW;
    }
}

static omni_status_t dac_static_cmd(omni_device_t *dev, uint8_t op, uint8_t ch,
                                    uint16_t val1, uint16_t val2,
                                    uint16_t *out1, uint16_t *out2)
{
    if (!dev || ch < 1U || ch > 3U) return OMNI_ERR_INVALID_ARG;
    omni_wire_dac_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = op;
    req.channel = ch;
    req.val1    = (val1 > OMNI_DAC_MAX_RAW) ? OMNI_DAC_MAX_RAW : val1;
    req.val2    = (val2 > OMNI_DAC_MAX_RAW) ? OMNI_DAC_MAX_RAW : val2;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_DAC, &req, sizeof(req),
                                            OMNI_CMD_DAC, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < sizeof(omni_wire_dac_t)) return OMNI_ERR_PROTOCOL;
    st = map_dac_status(resp.status);
    if (st == OMNI_OK) {
        if (out1) *out1 = resp.val1;
        if (out2) *out2 = resp.val2;
    }
    return st;
}

omni_status_t omni_dac_ch_start(omni_device_t *dev, uint8_t ch)
{
    return dac_static_cmd(dev, 2U /* WENP_DAC_OP_START */, ch, 0, 0, NULL, NULL);
}

omni_status_t omni_dac_ch_stop(omni_device_t *dev, uint8_t ch)
{
    return dac_static_cmd(dev, 3U /* WENP_DAC_OP_STOP */, ch, 0, 0, NULL, NULL);
}

omni_status_t omni_dac_ch_write_raw(omni_device_t *dev, uint8_t ch, uint16_t val1, uint16_t val2)
{
    return dac_static_cmd(dev, 0U /* WENP_DAC_OP_WRITE */, ch, val1, val2, NULL, NULL);
}

omni_status_t omni_dac_ch_read_raw(omni_device_t *dev, uint8_t ch, uint16_t *out1, uint16_t *out2)
{
    return dac_static_cmd(dev, 1U /* WENP_DAC_OP_READ */, ch, 0, 0, out1, out2);
}

static omni_status_t wave_transact(omni_device_t *dev, const omni_wire_dac_wave_t *req,
                                   size_t req_len, omni_wire_dac_wave_t *resp)
{
    memset(resp, 0, sizeof(*resp));
    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_DAC_WAVE, req, req_len,
                                            OMNI_CMD_DAC_WAVE, resp, sizeof(*resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_dac_wave_t, samples)) return OMNI_ERR_PROTOCOL;
    return map_dac_status(resp->status);
}

static uint16_t norm_phase_x10(float phase_deg)
{
    float p = fmodf(phase_deg, 360.0f);
    if (p < 0.0f) p += 360.0f;
    uint32_t v = (uint32_t)(p * 10.0f + 0.5f);
    return (uint16_t)(v % 3600U);
}

omni_status_t omni_dac_ch_wave_start(omni_device_t *dev, uint8_t ch, const omni_dac_wave_config_t *cfg)
{
    if (!dev || !cfg || ch < 1U || ch > 3U) return OMNI_ERR_INVALID_ARG;
    if ((unsigned)cfg->shape > (unsigned)OMNI_DAC_WAVE_REV_SAWTOOTH)
        return OMNI_ERR_INVALID_ARG;

    float freq   = (cfg->freq_hz < 0.0f) ? 0.0f : cfg->freq_hz;
    float amp    = (cfg->amp_vpp < 0.0f) ? 0.0f : ((cfg->amp_vpp > 3.3f) ? 3.3f : cfg->amp_vpp);
    float off    = (cfg->offset_v < 0.0f) ? 0.0f : ((cfg->offset_v > 3.3f) ? 3.3f : cfg->offset_v);
    float duty   = (cfg->duty_pct <= 0.0f) ? 50.0f : ((cfg->duty_pct > 99.9f) ? 99.9f : cfg->duty_pct);

    omni_wire_dac_wave_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op            = 0U; /* WENP_DAC_WAVE_OP_START */
    req.channel       = ch;
    req.shape         = (uint8_t)cfg->shape;
    req.freq_mhz      = (uint32_t)(freq * 1000.0f + 0.5f);
    req.amp_mv        = (uint16_t)(amp * 1000.0f + 0.5f);
    req.offset_mv     = (uint16_t)(off * 1000.0f + 0.5f);
    req.duty_x10      = (uint16_t)(duty * 10.0f + 0.5f);
    req.phase_deg_x10 = norm_phase_x10(cfg->phase_deg);
    req.duration_ms   = cfg->duration_ms;

    return wave_transact(dev, &req, offsetof(omni_wire_dac_wave_t, samples), &resp);
}

omni_status_t omni_dac_ch_wave_start_custom(omni_device_t *dev, uint8_t ch,
                                            float freq_hz,
                                            const uint16_t *lut_samples, uint16_t sample_count,
                                            float phase_deg, uint32_t duration_ms)
{
    if (!dev || !lut_samples || ch < 1U || ch > 3U ||
        sample_count < 2U || sample_count > OMNI_DAC_MAX_LUT_POINTS) {
        return OMNI_ERR_INVALID_ARG;
    }

    omni_wire_dac_wave_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op            = 0U; /* WENP_DAC_WAVE_OP_START */
    req.channel       = ch;
    req.shape         = (uint8_t)OMNI_DAC_WAVE_CUSTOM;
    req.freq_mhz      = (uint32_t)(((freq_hz > 0.0f) ? freq_hz : 1.0f) * 1000.0f + 0.5f);
    req.phase_deg_x10 = norm_phase_x10(phase_deg);
    req.duration_ms   = duration_ms;
    req.sample_count  = sample_count;
    for (uint16_t i = 0; i < sample_count; i++) {
        req.samples[i] = (lut_samples[i] > OMNI_DAC_MAX_RAW) ? OMNI_DAC_MAX_RAW : lut_samples[i];
    }

    size_t tx_len = offsetof(omni_wire_dac_wave_t, samples) + (size_t)sample_count * sizeof(uint16_t);
    return wave_transact(dev, &req, tx_len, &resp);
}

omni_status_t omni_dac_ch_wave_stop(omni_device_t *dev, uint8_t ch)
{
    if (!dev || ch < 1U || ch > 3U) return OMNI_ERR_INVALID_ARG;
    omni_wire_dac_wave_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op      = 1U; /* WENP_DAC_WAVE_OP_STOP */
    req.channel = ch;
    return wave_transact(dev, &req, offsetof(omni_wire_dac_wave_t, samples), &resp);
}

omni_status_t omni_dac_ch_wave_status(omni_device_t *dev, uint8_t ch, omni_dac_wave_status_t *out_status)
{
    if (!dev || !out_status || ch < 1U || ch > 3U) return OMNI_ERR_INVALID_ARG;
    omni_wire_dac_wave_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op      = 2U; /* WENP_DAC_WAVE_OP_STATUS */
    req.channel = ch;
    omni_status_t st = wave_transact(dev, &req, offsetof(omni_wire_dac_wave_t, samples), &resp);
    if (st == OMNI_OK) {
        out_status->active             = (resp.flags & 0x01U) != 0U;
        out_status->ch1_running        = (resp.flags & 0x02U) != 0U;
        out_status->ch2_running        = (resp.flags & 0x04U) != 0U;
        out_status->shape              = (omni_dac_wave_shape_t)resp.shape;
        out_status->freq_hz            = (float)resp.freq_mhz / 1000.0f;
        out_status->dds_sample_rate_hz = resp.sample_rate_hz;
        out_status->live_raw_dac1      = resp.live_val1;
        out_status->live_raw_dac2      = resp.live_val2;
        out_status->timestamp_ms       = resp.timestamp;
    }
    return st;
}

omni_status_t omni_dac_dual_write_voltage(omni_device_t *dev, float dac1_volts, float dac2_volts)
{
    return omni_dac_ch_write_raw(dev, 3U, omni_dac_volts_to_raw(dac1_volts),
                                 omni_dac_volts_to_raw(dac2_volts));
}

omni_status_t omni_dac_dual_wave_stop(omni_device_t *dev)
{
    return omni_dac_ch_wave_stop(dev, 3U);
}
