#include "adc_common.h"
#include <string.h>

static omni_status_t map_adc_status(int32_t fw_status)
{
    switch (fw_status) {
    case 0:   return OMNI_OK;
    case -1:  return OMNI_ERR_HW;
    case -2:  return OMNI_ERR_TIMEOUT;
    case -3:  return OMNI_ERR_INVALID_ARG;
    case -4:  return OMNI_ERR_BUSY;
    case -10: return OMNI_ERR_PYTHON_ACTIVE;
    case -11: return OMNI_ERR_MODE_MISMATCH;
    default:  return OMNI_ERR_HW;
    }
}

omni_status_t omni_adc_ch_read_raw(omni_device_t *dev, uint8_t ch, uint16_t *val1, uint16_t *val2)
{
    if (!dev || ch < 1U || ch > 3U) return OMNI_ERR_INVALID_ARG;
    omni_wire_adc_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = 0U; /* WENP_ADC_OP_READ_RAW */
    req.channel = ch;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GET_ADC,
                                            &req, offsetof(omni_wire_adc_t, data),
                                            OMNI_CMD_GET_ADC,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_adc_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_adc_status(resp.status);
    if (st == OMNI_OK) {
        if (val1) *val1 = resp.val1;
        if (val2) *val2 = resp.val2;
    }
    return st;
}

omni_status_t omni_adc_ch_read_mv(omni_device_t *dev, uint8_t ch, uint16_t *mv1, uint16_t *mv2)
{
    if (!dev || ch < 1U || ch > 3U) return OMNI_ERR_INVALID_ARG;
    omni_wire_adc_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = 1U; /* WENP_ADC_OP_READ_VOLTAGE */
    req.channel = ch;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GET_ADC,
                                            &req, offsetof(omni_wire_adc_t, data),
                                            OMNI_CMD_GET_ADC,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_adc_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_adc_status(resp.status);
    if (st == OMNI_OK) {
        if (mv1) *mv1 = resp.val1;
        if (mv2) *mv2 = resp.val2;
    }
    return st;
}

omni_status_t omni_adc_ch_read_burst(omni_device_t *dev, uint8_t ch,
                                     uint16_t *out_samples, uint16_t req_count,
                                     uint32_t sample_rate_hz,
                                     omni_adc_burst_info_t *out_info)
{
    if (!dev || !out_samples || ch < 1U || ch > 3U || req_count == 0U)
        return OMNI_ERR_INVALID_ARG;
    if (req_count > OMNI_ADC_MAX_BURST) req_count = OMNI_ADC_MAX_BURST;

    omni_wire_adc_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op             = 2U; /* WENP_ADC_OP_BURST_READ */
    req.channel        = ch;
    req.sample_count   = req_count;
    req.sample_rate_hz = sample_rate_hz;

    uint32_t extra_ms = 0U;
    if (sample_rate_hz > 0U) {
        extra_ms = (uint32_t)(((uint64_t)req_count * 1000ULL) / sample_rate_hz) + 1000U;
        if (extra_ms > 4000U) extra_ms = 4000U;
    }

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GET_ADC,
                                            &req, offsetof(omni_wire_adc_t, data),
                                            OMNI_CMD_GET_ADC,
                                            &resp, sizeof(resp), &rlen,
                                            omni_get_timeout_ms(dev) + extra_ms);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_adc_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_adc_status(resp.status);
    if (st != OMNI_OK) return st;

    uint16_t max_pkt = (uint16_t)((rlen - offsetof(omni_wire_adc_t, data)) / sizeof(uint16_t));
    uint16_t got = (resp.sample_count <= max_pkt) ? resp.sample_count : max_pkt;
    if (got > req_count) got = req_count;
    if (got > 0U) memcpy(out_samples, resp.data, got * sizeof(uint16_t));

    if (out_info) {
        out_info->count          = got;
        out_info->actual_rate_hz = resp.sample_rate_hz;
        out_info->duration_us    = resp.duration_us;
        out_info->timestamp_ms   = resp.timestamp;
    }
    return OMNI_OK;
}

omni_status_t omni_adc_dual_read_raw(omni_device_t *dev, uint16_t *out_adc1, uint16_t *out_adc2)
{
    return omni_adc_ch_read_raw(dev, 3U, out_adc1, out_adc2);
}

omni_status_t omni_adc_dual_read_burst(omni_device_t *dev,
                                       uint16_t *out_adc1, uint16_t *out_adc2,
                                       uint16_t pairs_count, uint32_t sample_rate_hz,
                                       omni_adc_burst_info_t *out_info)
{
    if (!dev || !out_adc1 || !out_adc2 || pairs_count == 0U)
        return OMNI_ERR_INVALID_ARG;
    if (pairs_count > (OMNI_ADC_MAX_BURST / 2U)) pairs_count = (OMNI_ADC_MAX_BURST / 2U);

    uint16_t interleaved[OMNI_ADC_MAX_BURST];
    omni_adc_burst_info_t info;
    memset(&info, 0, sizeof(info));

    omni_status_t st = omni_adc_ch_read_burst(dev, 3U, interleaved,
                                              (uint16_t)(pairs_count * 2U),
                                              sample_rate_hz * 2U, &info);
    if (st != OMNI_OK) return st;

    uint16_t got_pairs = info.count / 2U;
    for (uint16_t i = 0; i < got_pairs; i++) {
        out_adc1[i] = interleaved[2U * i];
        out_adc2[i] = interleaved[2U * i + 1U];
    }
    if (out_info) {
        out_info->count          = got_pairs;
        out_info->actual_rate_hz = info.actual_rate_hz / 2U;
        out_info->duration_us    = info.duration_us;
        out_info->timestamp_ms   = info.timestamp_ms;
    }
    return OMNI_OK;
}

omni_status_t omni_adc_read_chip_temp_c(omni_device_t *dev, float *out_temp_c, uint16_t *out_raw)
{
    if (!dev || !out_temp_c) return OMNI_ERR_INVALID_ARG;
    omni_wire_adc_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = 3U; /* WENP_ADC_OP_READ_TEMP */
    req.channel = 1U;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GET_ADC,
                                            &req, offsetof(omni_wire_adc_t, data),
                                            OMNI_CMD_GET_ADC,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_adc_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_adc_status(resp.status);
    if (st == OMNI_OK) {
        int16_t tc100 = (int16_t)resp.val1;
        *out_temp_c = (float)tc100 / 100.0f;
        if (out_raw) *out_raw = resp.val2;
    }
    return st;
}
