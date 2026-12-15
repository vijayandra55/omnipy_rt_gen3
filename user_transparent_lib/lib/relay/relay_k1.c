#include "relay_k1.h"
#include <string.h>

static omni_status_t relay_cmd(omni_device_t *dev, uint8_t val, omni_relay_state_t *out_state)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    omni_wire_iwled_t req  = { 0, val, 0, 0 };
    omni_wire_iwled_t resp = { 0, 0, 0, 0 };
    uint16_t rlen = 0;

    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_RELAY, &req, sizeof(req),
                                            OMNI_CMD_RELAY, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < sizeof(omni_wire_iwled_t)) return OMNI_ERR_PROTOCOL;
    if (resp.ledCtrl == OMNI_IWLED_ERR_MODE_TAG) return OMNI_ERR_MODE_MISMATCH;
    if (out_state) {
        *out_state = resp.ledVal ? OMNI_RELAY_CLOSED : OMNI_RELAY_OPEN;
    }
    return OMNI_OK;
}

omni_status_t omni_relay_k1_on(omni_device_t *dev)
{
    return relay_cmd(dev, 1U, NULL);
}

omni_status_t omni_relay_k1_off(omni_device_t *dev)
{
    return relay_cmd(dev, 0U, NULL);
}

omni_status_t omni_relay_k1_set(omni_device_t *dev, omni_relay_state_t state)
{
    return relay_cmd(dev, (state == OMNI_RELAY_CLOSED) ? 1U : 0U, NULL);
}

omni_status_t omni_relay_k1_toggle(omni_device_t *dev, omni_relay_state_t *out_state)
{
    return relay_cmd(dev, 2U, out_state);
}

omni_status_t omni_relay_k1_get_state(omni_device_t *dev, omni_relay_state_t *out_state)
{
    if (!out_state) return OMNI_ERR_INVALID_ARG;
    return relay_cmd(dev, 3U, out_state);
}

omni_status_t omni_relay_k1_pulse_ms(omni_device_t *dev, uint32_t duration_ms)
{
    omni_status_t st = omni_relay_k1_on(dev);
    if (st != OMNI_OK) return st;
    if (duration_ms > 0U) omni_sleep_ms(duration_ms);
    return omni_relay_k1_off(dev);
}
