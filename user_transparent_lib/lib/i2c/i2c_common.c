#include "i2c_common.h"
#include <string.h>

static omni_status_t map_i2c_status(int32_t fw_status)
{
    switch (fw_status) {
    case 0:   return OMNI_OK;
    case -1:  return OMNI_ERR_HW;
    case -2:  return OMNI_ERR_BUSY;
    case -3:  return OMNI_ERR_TIMEOUT;
    case -4:  return OMNI_ERR_NACK;
    case -5:  return OMNI_ERR_INVALID_ARG;
    case -10: return OMNI_ERR_PYTHON_ACTIVE;
    case -11: return OMNI_ERR_MODE_MISMATCH;
    default:  return OMNI_ERR_HW;
    }
}

static void encode_i2c_addr(uint16_t addr, bool addr_10bit, uint8_t *out_addr, uint8_t *out_flags)
{
    if (addr_10bit) {
        *out_addr  = (uint8_t)(addr & 0xFFU);
        *out_flags = (uint8_t)(OMNI_WIRE_I2C_FLAG_10BIT |
                               (((addr >> 8) & 0x03U) << OMNI_WIRE_I2C_FLAG_ADDR_HI_SH));
    } else {
        *out_addr  = (uint8_t)(addr & 0x7FU);
        *out_flags = 0U;
    }
}

omni_status_t omni_i2c_bus_configure(omni_device_t *dev, uint8_t bus, const omni_i2c_config_t *cfg)
{
    if (!dev || !cfg || (bus != 1U && bus != 2U)) return OMNI_ERR_INVALID_ARG;
    uint32_t clk = (cfg->clock_hz > 0U && cfg->clock_hz <= 400000U) ? cfg->clock_hz : 400000U;
    uint8_t  m10 = cfg->addr_10bit ? 1U : 0U;

    omni_wire_i2c_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op        = 5U; /* WENP_I2C_OP_CONFIG */
    req.bus       = bus;
    req.flags     = m10 ? OMNI_WIRE_I2C_FLAG_10BIT : 0U;
    req.write_len = 5U;
    req.data[0]   = (uint8_t)(clk & 0xFFU);
    req.data[1]   = (uint8_t)((clk >> 8) & 0xFFU);
    req.data[2]   = (uint8_t)((clk >> 16) & 0xFFU);
    req.data[3]   = (uint8_t)((clk >> 24) & 0xFFU);
    req.data[4]   = m10;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_I2C,
                                            &req, offsetof(omni_wire_i2c_t, data) + 5U,
                                            OMNI_CMD_I2C,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_i2c_t, data)) return OMNI_ERR_PROTOCOL;
    return map_i2c_status(resp.status);
}

omni_status_t omni_i2c_bus_scan(omni_device_t *dev, uint8_t bus,
                                uint8_t *out_addrs, size_t max_addrs, size_t *out_count)
{
    if (!dev || !out_count || (bus != 1U && bus != 2U)) return OMNI_ERR_INVALID_ARG;
    *out_count = 0;

    omni_wire_i2c_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op         = 3U; /* WENP_I2C_OP_SCAN */
    req.bus        = bus;
    req.timeout_ms = 1000U;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_I2C,
                                            &req, offsetof(omni_wire_i2c_t, data),
                                            OMNI_CMD_I2C,
                                            &resp, sizeof(resp), &rlen, 4000U);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_i2c_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_i2c_status(resp.status);
    if (st != OMNI_OK) return st;

    uint16_t avail = (uint16_t)(rlen - offsetof(omni_wire_i2c_t, data));
    uint16_t found = (resp.read_len <= avail) ? resp.read_len : avail;
    if (out_addrs && max_addrs > 0 && found > 0) {
        size_t n = (found <= max_addrs) ? found : max_addrs;
        memcpy(out_addrs, resp.data, n);
    }
    *out_count = found;
    return OMNI_OK;
}

omni_status_t omni_i2c_bus_probe(omni_device_t *dev, uint8_t bus, uint16_t addr, bool addr_10bit, bool *out_present)
{
    if (!dev || !out_present || (bus != 1U && bus != 2U)) return OMNI_ERR_INVALID_ARG;
    *out_present = false;

    omni_wire_i2c_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op         = 4U; /* WENP_I2C_OP_PROBE */
    req.bus        = bus;
    req.timeout_ms = 500U;
    encode_i2c_addr(addr, addr_10bit, &req.addr, &req.flags);

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_I2C,
                                            &req, offsetof(omni_wire_i2c_t, data),
                                            OMNI_CMD_I2C,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_i2c_t, data)) return OMNI_ERR_PROTOCOL;
    if (resp.status == 0)  { *out_present = true;  return OMNI_OK; }
    if (resp.status == -4) { *out_present = false; return OMNI_OK; }
    return map_i2c_status(resp.status);
}

omni_status_t omni_i2c_bus_write(omni_device_t *dev, uint8_t bus, uint16_t addr, bool addr_10bit,
                                 const uint8_t *data, size_t len, uint16_t timeout_ms)
{
    if (!dev || (bus != 1U && bus != 2U) || (len > 0 && !data) || len > OMNI_WIRE_I2C_MAX_DATA)
        return OMNI_ERR_INVALID_ARG;

    omni_wire_i2c_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op         = 0U; /* WENP_I2C_OP_WRITE */
    req.bus        = bus;
    req.write_len  = (uint16_t)len;
    req.timeout_ms = timeout_ms ? timeout_ms : 500U;
    encode_i2c_addr(addr, addr_10bit, &req.addr, &req.flags);
    if (len > 0) memcpy(req.data, data, len);

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_I2C,
                                            &req, offsetof(omni_wire_i2c_t, data) + len,
                                            OMNI_CMD_I2C,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_i2c_t, data)) return OMNI_ERR_PROTOCOL;
    return map_i2c_status(resp.status);
}

omni_status_t omni_i2c_bus_read(omni_device_t *dev, uint8_t bus, uint16_t addr, bool addr_10bit,
                                uint8_t *buf, size_t len, uint16_t timeout_ms)
{
    if (!dev || (bus != 1U && bus != 2U) || (len > 0 && !buf) || len > OMNI_WIRE_I2C_MAX_DATA)
        return OMNI_ERR_INVALID_ARG;

    omni_wire_i2c_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op         = 1U; /* WENP_I2C_OP_READ */
    req.bus        = bus;
    req.read_len   = (uint16_t)len;
    req.timeout_ms = timeout_ms ? timeout_ms : 500U;
    encode_i2c_addr(addr, addr_10bit, &req.addr, &req.flags);

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_I2C,
                                            &req, offsetof(omni_wire_i2c_t, data),
                                            OMNI_CMD_I2C,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_i2c_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_i2c_status(resp.status);
    if (st != OMNI_OK) return st;

    uint16_t avail = (uint16_t)(rlen - offsetof(omni_wire_i2c_t, data));
    if (avail < len) return OMNI_ERR_PROTOCOL;
    if (len > 0) memcpy(buf, resp.data, len);
    return OMNI_OK;
}

omni_status_t omni_i2c_bus_write_read(omni_device_t *dev, uint8_t bus, uint16_t addr, bool addr_10bit,
                                      const uint8_t *tx_data, size_t tx_len,
                                      uint8_t *rx_buf, size_t rx_len, uint16_t timeout_ms)
{
    if (!dev || (bus != 1U && bus != 2U) ||
        (tx_len > 0 && !tx_data) || (rx_len > 0 && !rx_buf) ||
        tx_len > OMNI_WIRE_I2C_MAX_DATA || rx_len > OMNI_WIRE_I2C_MAX_DATA)
        return OMNI_ERR_INVALID_ARG;

    omni_wire_i2c_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op         = 2U; /* WENP_I2C_OP_WRITE_READ */
    req.bus        = bus;
    req.write_len  = (uint16_t)tx_len;
    req.read_len   = (uint16_t)rx_len;
    req.timeout_ms = timeout_ms ? timeout_ms : 500U;
    encode_i2c_addr(addr, addr_10bit, &req.addr, &req.flags);
    if (tx_len > 0) memcpy(req.data, tx_data, tx_len);

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_I2C,
                                            &req, offsetof(omni_wire_i2c_t, data) + tx_len,
                                            OMNI_CMD_I2C,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_i2c_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_i2c_status(resp.status);
    if (st != OMNI_OK) return st;

    uint16_t avail = (uint16_t)(rlen - offsetof(omni_wire_i2c_t, data));
    if (avail < rx_len) return OMNI_ERR_PROTOCOL;
    if (rx_len > 0) memcpy(rx_buf, resp.data, rx_len);
    return OMNI_OK;
}

omni_status_t omni_i2c_bus_read_reg8(omni_device_t *dev, uint8_t bus, uint8_t addr, uint8_t reg, uint8_t *out_val)
{
    if (!out_val) return OMNI_ERR_INVALID_ARG;
    return omni_i2c_bus_write_read(dev, bus, addr, false, &reg, 1, out_val, 1, 500U);
}

omni_status_t omni_i2c_bus_write_reg8(omni_device_t *dev, uint8_t bus, uint8_t addr, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return omni_i2c_bus_write(dev, bus, addr, false, buf, 2, 500U);
}

omni_status_t omni_i2c_bus_read_reg16_be(omni_device_t *dev, uint8_t bus, uint8_t addr, uint16_t reg, uint16_t *out_val)
{
    if (!out_val) return OMNI_ERR_INVALID_ARG;
    uint8_t tx[2] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFFU) };
    uint8_t rx[2] = { 0, 0 };
    omni_status_t st = omni_i2c_bus_write_read(dev, bus, addr, false, tx, 2, rx, 2, 500U);
    if (st == OMNI_OK) {
        *out_val = (uint16_t)(((uint16_t)rx[0] << 8) | rx[1]);
    }
    return st;
}

omni_status_t omni_i2c_bus_write_reg16_be(omni_device_t *dev, uint8_t bus, uint8_t addr, uint16_t reg, uint16_t val)
{
    uint8_t tx[4] = {
        (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFFU),
        (uint8_t)(val >> 8), (uint8_t)(val & 0xFFU)
    };
    return omni_i2c_bus_write(dev, bus, addr, false, tx, 4, 500U);
}
