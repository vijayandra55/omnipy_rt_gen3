#include "spi_common.h"
#include <string.h>

static omni_status_t map_spi_status(int32_t fw_status)
{
    switch (fw_status) {
    case 0:   return OMNI_OK;
    case -1:  return OMNI_ERR_HW;
    case -2:  return OMNI_ERR_BUSY;
    case -3:  return OMNI_ERR_TIMEOUT;
    case -4:  return OMNI_ERR_INVALID_ARG;
    case -5:  return OMNI_ERR_INVALID_ARG;
    case -10: return OMNI_ERR_PYTHON_ACTIVE;
    case -11: return OMNI_ERR_MODE_MISMATCH;
    default:  return OMNI_ERR_HW;
    }
}

uint8_t omni_spi_calc_prescaler(uint32_t pclk_hz, uint32_t target_hz, uint32_t *out_actual_hz)
{
    if (target_hz == 0U) target_hz = 1000000U;
    for (uint8_t div = 0; div <= 7U; div++) {
        uint32_t actual = pclk_hz >> (div + 1U);
        if (actual <= target_hz) {
            if (out_actual_hz) *out_actual_hz = actual;
            return div;
        }
    }
    if (out_actual_hz) *out_actual_hz = pclk_hz >> 8U;
    return 7U;
}

static uint32_t bus_pclk_hz(uint8_t fw_bus)
{
    /* STM32F429 @ 168 MHz: SPI4 (fw_bus=1) on APB2=84 MHz; SPI3 (fw_bus=2/3) on APB1=42 MHz */
    return (fw_bus == 1U) ? 84000000U : 42000000U;
}

static void fill_spi_hdr(omni_wire_spi_t *req, uint8_t op, uint8_t fw_bus, const omni_spi_config_t *cfg)
{
    memset(req, 0, sizeof(*req));
    uint32_t clk = (cfg && cfg->clock_hz > 0U) ? cfg->clock_hz : 1000000U;
    req->op         = op;
    req->bus        = fw_bus;
    req->mode       = (uint8_t)((cfg ? (unsigned)cfg->mode : 0U) & 0x03U);
    req->baud_div   = omni_spi_calc_prescaler(bus_pclk_hz(fw_bus), clk, NULL);
    req->clock_hz   = clk;
    req->timeout_ms = (cfg && cfg->timeout_ms > 0U) ? cfg->timeout_ms : 500U;
}

omni_status_t omni_spi_bus_configure(omni_device_t *dev, uint8_t fw_bus,
                                     const omni_spi_config_t *cfg,
                                     uint8_t *out_baud_div)
{
    if (!dev || !cfg) return OMNI_ERR_INVALID_ARG;
    omni_wire_spi_t req, resp;
    fill_spi_hdr(&req, 4U /* WENP_SPI_OP_CONFIG */, fw_bus, cfg);
    memset(&resp, 0, sizeof(resp));

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_SPI,
                                            &req, offsetof(omni_wire_spi_t, data),
                                            OMNI_CMD_SPI,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_spi_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_spi_status(resp.status);
    if (st == OMNI_OK && out_baud_div) *out_baud_div = resp.baud_div;
    return st;
}

omni_status_t omni_spi_bus_xfer(omni_device_t *dev, uint8_t fw_bus,
                                const omni_spi_config_t *cfg,
                                const uint8_t *tx_buf, uint8_t *rx_buf, size_t len)
{
    if (!dev || !tx_buf || !rx_buf) return OMNI_ERR_INVALID_ARG;
    if (len == 0) return OMNI_OK;

    size_t done = 0;
    while (done < len) {
        uint16_t chunk = (uint16_t)((len - done > OMNI_WIRE_SPI_MAX_DATA)
                                    ? OMNI_WIRE_SPI_MAX_DATA : (len - done));
        omni_wire_spi_t req, resp;
        fill_spi_hdr(&req, 0U /* WENP_SPI_OP_XFER */, fw_bus, cfg);
        req.write_len = chunk;
        req.read_len  = chunk;
        memcpy(req.data, tx_buf + done, chunk);
        memset(&resp, 0, sizeof(resp));

        uint16_t rlen = 0;
        omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_SPI,
                                                &req, offsetof(omni_wire_spi_t, data) + chunk,
                                                OMNI_CMD_SPI,
                                                &resp, sizeof(resp), &rlen, 0);
        if (st != OMNI_OK) return st;
        if (rlen < offsetof(omni_wire_spi_t, data)) return OMNI_ERR_PROTOCOL;
        st = map_spi_status(resp.status);
        if (st != OMNI_OK) return st;

        uint16_t avail = (uint16_t)(rlen - offsetof(omni_wire_spi_t, data));
        uint16_t got   = (chunk <= avail) ? chunk : avail;
        memcpy(rx_buf + done, resp.data, got);
        done += chunk;
    }
    return OMNI_OK;
}

omni_status_t omni_spi_bus_write(omni_device_t *dev, uint8_t fw_bus,
                                 const omni_spi_config_t *cfg,
                                 const uint8_t *tx_buf, size_t len)
{
    if (!dev || (len > 0 && !tx_buf)) return OMNI_ERR_INVALID_ARG;
    if (len == 0) return OMNI_OK;

    size_t done = 0;
    while (done < len) {
        uint16_t chunk = (uint16_t)((len - done > OMNI_WIRE_SPI_MAX_DATA)
                                    ? OMNI_WIRE_SPI_MAX_DATA : (len - done));
        omni_wire_spi_t req, resp;
        fill_spi_hdr(&req, 1U /* WENP_SPI_OP_WRITE */, fw_bus, cfg);
        req.write_len = chunk;
        memcpy(req.data, tx_buf + done, chunk);
        memset(&resp, 0, sizeof(resp));

        uint16_t rlen = 0;
        omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_SPI,
                                                &req, offsetof(omni_wire_spi_t, data) + chunk,
                                                OMNI_CMD_SPI,
                                                &resp, sizeof(resp), &rlen, 0);
        if (st != OMNI_OK) return st;
        if (rlen < offsetof(omni_wire_spi_t, data)) return OMNI_ERR_PROTOCOL;
        st = map_spi_status(resp.status);
        if (st != OMNI_OK) return st;
        done += chunk;
    }
    return OMNI_OK;
}

omni_status_t omni_spi_bus_read(omni_device_t *dev, uint8_t fw_bus,
                                const omni_spi_config_t *cfg,
                                uint8_t *rx_buf, size_t len)
{
    if (!dev || (len > 0 && !rx_buf)) return OMNI_ERR_INVALID_ARG;
    if (len == 0) return OMNI_OK;

    size_t done = 0;
    while (done < len) {
        uint16_t chunk = (uint16_t)((len - done > OMNI_WIRE_SPI_MAX_DATA)
                                    ? OMNI_WIRE_SPI_MAX_DATA : (len - done));
        omni_wire_spi_t req, resp;
        fill_spi_hdr(&req, 2U /* WENP_SPI_OP_READ */, fw_bus, cfg);
        req.read_len = chunk;
        memset(&resp, 0, sizeof(resp));

        uint16_t rlen = 0;
        omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_SPI,
                                                &req, offsetof(omni_wire_spi_t, data),
                                                OMNI_CMD_SPI,
                                                &resp, sizeof(resp), &rlen, 0);
        if (st != OMNI_OK) return st;
        if (rlen < offsetof(omni_wire_spi_t, data)) return OMNI_ERR_PROTOCOL;
        st = map_spi_status(resp.status);
        if (st != OMNI_OK) return st;

        uint16_t avail = (uint16_t)(rlen - offsetof(omni_wire_spi_t, data));
        uint16_t got   = (chunk <= avail) ? chunk : avail;
        memcpy(rx_buf + done, resp.data, got);
        done += chunk;
    }
    return OMNI_OK;
}

omni_status_t omni_spi_bus_write_read(omni_device_t *dev, uint8_t fw_bus,
                                      const omni_spi_config_t *cfg,
                                      const uint8_t *tx_buf, size_t tx_len,
                                      uint8_t *rx_buf, size_t rx_len)
{
    if (!dev || (tx_len > 0 && !tx_buf) || (rx_len > 0 && !rx_buf))
        return OMNI_ERR_INVALID_ARG;
    if (tx_len > OMNI_WIRE_SPI_MAX_DATA || rx_len > OMNI_WIRE_SPI_MAX_DATA)
        return OMNI_ERR_INVALID_ARG;

    omni_wire_spi_t req, resp;
    fill_spi_hdr(&req, 3U /* WENP_SPI_OP_WRITE_READ */, fw_bus, cfg);
    req.write_len = (uint16_t)tx_len;
    req.read_len  = (uint16_t)rx_len;
    if (tx_len > 0) memcpy(req.data, tx_buf, tx_len);
    memset(&resp, 0, sizeof(resp));

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_SPI,
                                            &req, offsetof(omni_wire_spi_t, data) + tx_len,
                                            OMNI_CMD_SPI,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_spi_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_spi_status(resp.status);
    if (st != OMNI_OK) return st;

    if (rx_len > 0) {
        uint16_t avail = (uint16_t)(rlen - offsetof(omni_wire_spi_t, data));
        uint16_t got   = (rx_len <= avail) ? (uint16_t)rx_len : avail;
        memcpy(rx_buf, resp.data, got);
    }
    return OMNI_OK;
}
