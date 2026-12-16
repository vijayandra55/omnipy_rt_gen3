#include "wiegand_gpio.h"
#include <string.h>

static const char *const s_pin_names[OMNI_GPIO_PIN_COUNT] = {
    "PE10/WGN_D0 (J4.3)",
    "PE9/WGN_D1 (J4.4)",
    "PE8/WGN_RED_LED (J3.1)",
    "PE7/WGN_GRN_LED (J3.2)",
    "PA3/WGN_YEL_LED (J3.3)",
    "PA2/WGN_BUZZER (J3.4)"
};

static omni_status_t map_gpio_status(int32_t fw_status)
{
    switch (fw_status) {
    case 0:   return OMNI_OK;
    case -1:  return OMNI_ERR_INVALID_ARG;
    case -2:  return OMNI_ERR_INVALID_ARG;
    case -3:  return OMNI_ERR_INVALID_ARG;
    case -4:  return OMNI_ERR_TIMEOUT;
    case -10: return OMNI_ERR_PYTHON_ACTIVE;
    case -11: return OMNI_ERR_MODE_MISMATCH;
    default:  return OMNI_ERR_HW;
    }
}

const char *omni_gpio_pin_name(omni_gpio_pin_t pin)
{
    if ((unsigned)pin >= (unsigned)OMNI_GPIO_PIN_COUNT) {
        return "INVALID_PIN";
    }
    return s_pin_names[pin];
}

omni_status_t omni_gpio_set_dir(omni_device_t *dev, omni_gpio_pin_t pin, omni_gpio_dir_t dir)
{
    if (!dev || (unsigned)pin >= (unsigned)OMNI_GPIO_PIN_COUNT ||
        (unsigned)dir > (unsigned)OMNI_GPIO_DIR_OUTPUT_OD) {
        return OMNI_ERR_INVALID_ARG;
    }

    omni_wire_gpio_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = 0U; /* WENP_GPIO_OP_SET_DIR */
    req.gpio_id = (uint8_t)pin;
    req.dir     = (uint8_t)dir;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GPIO_DIR, &req, sizeof(req),
                                            OMNI_CMD_GPIO_DIR, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < sizeof(omni_wire_gpio_t)) return OMNI_ERR_PROTOCOL;
    return map_gpio_status(resp.status);
}

omni_status_t omni_gpio_write(omni_device_t *dev, omni_gpio_pin_t pin,
                              omni_gpio_level_t level, uint8_t *out_level)
{
    if (!dev || (unsigned)pin >= (unsigned)OMNI_GPIO_PIN_COUNT ||
        (unsigned)level > (unsigned)OMNI_GPIO_TOGGLE) {
        return OMNI_ERR_INVALID_ARG;
    }

    omni_wire_gpio_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = 2U; /* WENP_GPIO_OP_WRITE */
    req.gpio_id = (uint8_t)pin;
    req.val     = (uint8_t)level;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GPIO_WRITE, &req, sizeof(req),
                                            OMNI_CMD_GPIO_WRITE, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < sizeof(omni_wire_gpio_t)) return OMNI_ERR_PROTOCOL;
    st = map_gpio_status(resp.status);
    if (st == OMNI_OK && out_level) {
        *out_level = resp.val ? 1U : 0U;
    }
    return st;
}

omni_status_t omni_gpio_read(omni_device_t *dev, omni_gpio_pin_t pin, uint8_t *out_level)
{
    if (!dev || !out_level || (unsigned)pin >= (unsigned)OMNI_GPIO_PIN_COUNT) {
        return OMNI_ERR_INVALID_ARG;
    }

    omni_wire_gpio_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = 1U; /* WENP_GPIO_OP_READ */
    req.gpio_id = (uint8_t)pin;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GPIO_READ, &req, sizeof(req),
                                            OMNI_CMD_GPIO_READ, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < sizeof(omni_wire_gpio_t)) return OMNI_ERR_PROTOCOL;
    st = map_gpio_status(resp.status);
    if (st == OMNI_OK) {
        *out_level = resp.val ? 1U : 0U;
    }
    return st;
}

omni_status_t omni_gpio_toggle(omni_device_t *dev, omni_gpio_pin_t pin, uint8_t *out_level)
{
    return omni_gpio_write(dev, pin, OMNI_GPIO_TOGGLE, out_level);
}

omni_status_t omni_gpio_pulse_ms(omni_device_t *dev, omni_gpio_pin_t pin,
                                 uint8_t active_level, uint32_t duration_ms)
{
    omni_gpio_level_t on  = active_level ? OMNI_GPIO_HIGH : OMNI_GPIO_LOW;
    omni_gpio_level_t off = active_level ? OMNI_GPIO_LOW  : OMNI_GPIO_HIGH;
    omni_status_t st = omni_gpio_write(dev, pin, on, NULL);
    if (st != OMNI_OK) return st;
    if (duration_ms > 0U) omni_sleep_ms(duration_ms);
    return omni_gpio_write(dev, pin, off, NULL);
}

omni_status_t omni_gpio_read_port_mask(omni_device_t *dev, uint8_t *out_mask)
{
    if (!dev || !out_mask) return OMNI_ERR_INVALID_ARG;
    uint8_t mask = 0U;
    for (int i = 0; i < OMNI_GPIO_PIN_COUNT; i++) {
        uint8_t lvl = 0;
        omni_status_t st = omni_gpio_read(dev, (omni_gpio_pin_t)i, &lvl);
        if (st != OMNI_OK) return st;
        if (lvl) mask |= (uint8_t)(1U << i);
    }
    *out_mask = mask;
    return OMNI_OK;
}

static bool is_valid_mod1_pin(omni_mod1_gpio_pin_t pin)
{
    return (pin >= OMNI_MOD1_GPIO_RESET && pin <= OMNI_MOD1_GPIO_CS);
}

omni_status_t omni_mod1_gpio_set_dir(omni_device_t *dev, omni_mod1_gpio_pin_t pin, omni_gpio_dir_t dir)
{
    if (!dev || !is_valid_mod1_pin(pin) || (unsigned)dir > (unsigned)OMNI_GPIO_DIR_OUTPUT_OD) {
        return OMNI_ERR_INVALID_ARG;
    }

    omni_wire_gpio_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = 0U; /* WENP_GPIO_OP_SET_DIR */
    req.gpio_id = (uint8_t)pin;
    req.dir     = (uint8_t)dir;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GPIO_DIR, &req, sizeof(req),
                                            OMNI_CMD_GPIO_DIR, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < sizeof(omni_wire_gpio_t)) return OMNI_ERR_PROTOCOL;
    return map_gpio_status(resp.status);
}

omni_status_t omni_mod1_gpio_write(omni_device_t *dev, omni_mod1_gpio_pin_t pin,
                                   omni_gpio_level_t level, uint8_t *out_level)
{
    if (!dev || !is_valid_mod1_pin(pin) || (unsigned)level > (unsigned)OMNI_GPIO_TOGGLE) {
        return OMNI_ERR_INVALID_ARG;
    }

    omni_wire_gpio_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = 2U; /* WENP_GPIO_OP_WRITE */
    req.gpio_id = (uint8_t)pin;
    req.val     = (uint8_t)level;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GPIO_WRITE, &req, sizeof(req),
                                            OMNI_CMD_GPIO_WRITE, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < sizeof(omni_wire_gpio_t)) return OMNI_ERR_PROTOCOL;
    st = map_gpio_status(resp.status);
    if (st == OMNI_OK && out_level) {
        *out_level = resp.val ? 1U : 0U;
    }
    return st;
}

omni_status_t omni_mod1_gpio_read(omni_device_t *dev, omni_mod1_gpio_pin_t pin, uint8_t *out_level)
{
    if (!dev || !out_level || !is_valid_mod1_pin(pin)) {
        return OMNI_ERR_INVALID_ARG;
    }

    omni_wire_gpio_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op      = 1U; /* WENP_GPIO_OP_READ */
    req.gpio_id = (uint8_t)pin;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_GPIO_READ, &req, sizeof(req),
                                            OMNI_CMD_GPIO_READ, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < sizeof(omni_wire_gpio_t)) return OMNI_ERR_PROTOCOL;
    st = map_gpio_status(resp.status);
    if (st == OMNI_OK) {
        *out_level = resp.val ? 1U : 0U;
    }
    return st;
}
