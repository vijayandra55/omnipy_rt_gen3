#include "rs485_usart2.h"
#include <string.h>

static omni_status_t map_rs485_status(int32_t fw_status)
{
    switch (fw_status) {
    case 0:   return OMNI_OK;
    case -1:  return OMNI_ERR_INVALID_ARG;
    case -2:  return OMNI_ERR_TIMEOUT;
    case -3:  return OMNI_ERR_INVALID_ARG;
    case -4:  return OMNI_ERR_BUSY;
    case -10: return OMNI_ERR_PYTHON_ACTIVE;
    case -11: return OMNI_ERR_MODE_MISMATCH;
    default:  return OMNI_ERR_HW;
    }
}

omni_status_t omni_rs485_usart2_configure(omni_device_t *dev, const omni_rs485_config_t *cfg)
{
    if (!dev || !cfg) return OMNI_ERR_INVALID_ARG;
    if (cfg->data_bits != OMNI_UART_BITS_8 && cfg->data_bits != OMNI_UART_BITS_9)
        return OMNI_ERR_INVALID_ARG;
    if (cfg->stop_bits != OMNI_UART_STOP_1 && cfg->stop_bits != OMNI_UART_STOP_2)
        return OMNI_ERR_INVALID_ARG;
    if ((unsigned)cfg->parity > (unsigned)OMNI_UART_PARITY_ODD)
        return OMNI_ERR_INVALID_ARG;

    omni_wire_uart_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op        = 2U; /* WENP_UART_OP_CONFIG */
    req.port      = 2U; /* USART2 RS485 */
    req.baud      = (cfg->baud_rate > 0U) ? cfg->baud_rate : 9600U;
    req.word_len  = (uint8_t)cfg->data_bits;
    req.stop_bits = (uint8_t)cfg->stop_bits;
    req.parity    = (uint8_t)cfg->parity;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_WR_RS485,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_WR_RS485,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    return map_rs485_status(resp.status);
}

omni_status_t omni_rs485_usart2_open(omni_device_t *dev,
                                     uint32_t baud_rate,
                                     uint8_t data_bits,
                                     uint8_t stop_bits,
                                     omni_uart_parity_t parity)
{
    omni_rs485_config_t cfg;
    cfg.baud_rate = baud_rate;
    cfg.data_bits = (data_bits == 9U) ? OMNI_UART_BITS_9 : OMNI_UART_BITS_8;
    cfg.stop_bits = (stop_bits == 2U) ? OMNI_UART_STOP_2 : OMNI_UART_STOP_1;
    cfg.parity    = parity;
    return omni_rs485_usart2_configure(dev, &cfg);
}

omni_status_t omni_rs485_usart2_write(omni_device_t *dev,
                                      const uint8_t *data, size_t len,
                                      size_t *out_written)
{
    if (!dev || (len > 0 && !data)) return OMNI_ERR_INVALID_ARG;
    if (out_written) *out_written = 0;
    if (len == 0) return OMNI_OK;

    size_t sent = 0;
    while (sent < len) {
        uint16_t chunk = (uint16_t)((len - sent > OMNI_WIRE_UART_MAX_DATA)
                                    ? OMNI_WIRE_UART_MAX_DATA : (len - sent));
        omni_wire_uart_t req, resp;
        memset(&req, 0, sizeof(req));
        memset(&resp, 0, sizeof(resp));
        req.op        = 0U; /* WENP_UART_OP_WRITE */
        req.port      = 2U;
        req.write_len = chunk;
        memcpy(req.data, data + sent, chunk);

        uint16_t rlen = 0;
        omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_WR_RS485,
                                                &req, offsetof(omni_wire_uart_t, data) + chunk,
                                                OMNI_CMD_WR_RS485,
                                                &resp, sizeof(resp), &rlen, 0);
        if (st != OMNI_OK) {
            if (out_written) *out_written = sent;
            return st;
        }
        if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
        st = map_rs485_status(resp.status);
        if (st != OMNI_OK) {
            if (out_written) *out_written = sent;
            return st;
        }
        sent += resp.write_len;
        if (resp.write_len < chunk) break;
    }

    if (out_written) *out_written = sent;
    return OMNI_OK;
}

omni_status_t omni_rs485_usart2_read(omni_device_t *dev,
                                     uint8_t *buf, size_t max_len,
                                     uint32_t timeout_ms,
                                     size_t *out_read)
{
    if (!dev || !buf || max_len == 0) return OMNI_ERR_INVALID_ARG;
    if (out_read) *out_read = 0;

    uint16_t want = (max_len > OMNI_WIRE_UART_MAX_DATA)
                    ? (uint16_t)OMNI_WIRE_UART_MAX_DATA : (uint16_t)max_len;
    uint16_t fw_to = (timeout_ms > 10000U) ? 10000U : (uint16_t)timeout_ms;

    omni_wire_uart_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op         = 1U; /* WENP_UART_OP_READ */
    req.port       = 2U;
    req.read_len   = want;
    req.timeout_ms = fw_to;

    uint16_t rlen = 0;
    uint32_t xport_to = omni_get_timeout_ms(dev) + fw_to;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_RD_RS485,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_RD_RS485,
                                            &resp, sizeof(resp), &rlen, xport_to);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_rs485_status(resp.status);
    if (st != OMNI_OK) return st;

    uint16_t avail = (uint16_t)(rlen - offsetof(omni_wire_uart_t, data));
    uint16_t got   = (resp.read_len <= avail) ? resp.read_len : avail;
    if (got > want) got = want;
    if (got > 0) memcpy(buf, resp.data, got);
    if (out_read) *out_read = got;
    return OMNI_OK;
}

omni_status_t omni_rs485_usart2_transact(omni_device_t *dev,
                                         const uint8_t *tx_data, size_t tx_len,
                                         uint8_t *rx_buf, size_t rx_max,
                                         uint32_t timeout_ms,
                                         size_t *out_rx_len)
{
    if (!dev || (tx_len > 0 && !tx_data) || (rx_max > 0 && !rx_buf))
        return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_rs485_usart2_flush(dev);
    if (st != OMNI_OK) return st;
    if (tx_len > 0) {
        st = omni_rs485_usart2_write(dev, tx_data, tx_len, NULL);
        if (st != OMNI_OK) return st;
    }
    if (rx_max > 0) {
        return omni_rs485_usart2_read(dev, rx_buf, rx_max, timeout_ms, out_rx_len);
    }
    if (out_rx_len) *out_rx_len = 0;
    return OMNI_OK;
}

omni_status_t omni_rs485_usart2_available(omni_device_t *dev, uint16_t *out_bytes)
{
    if (!dev || !out_bytes) return OMNI_ERR_INVALID_ARG;
    omni_wire_uart_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op   = 3U; /* WENP_UART_OP_AVAILABLE */
    req.port = 2U;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_RD_RS485,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_RD_RS485,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_rs485_status(resp.status);
    if (st == OMNI_OK) *out_bytes = resp.read_len;
    return st;
}

omni_status_t omni_rs485_usart2_flush(omni_device_t *dev)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    omni_wire_uart_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op   = 4U; /* WENP_UART_OP_FLUSH */
    req.port = 2U;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_WR_RS485,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_WR_RS485,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    return map_rs485_status(resp.status);
}

omni_status_t omni_rs485_usart2_set_mode(omni_device_t *dev,
                                         omni_rs485_mode_t mode,
                                         uint8_t pd_addr,
                                         bool use_crc16,
                                         uint32_t baud_rate)
{
    if (!dev || (unsigned)mode > (unsigned)OMNI_RS485_MODE_OSDP_SLAVE)
        return OMNI_ERR_INVALID_ARG;
    omni_wire_uart_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op                  = 5U; /* WENP_UART_OP_SET_MODE */
    req.port                = 2U;
    req.baud                = (baud_rate > 0U) ? baud_rate : 9600U;
    req.ext.osdp.mode       = (uint8_t)mode;
    req.ext.osdp.osdp_addr  = (uint8_t)(pd_addr & 0x7FU);
    req.ext.osdp.osdp_flags = use_crc16 ? 1U : 0U;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_WR_RS485,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_WR_RS485,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    return map_rs485_status(resp.status);
}

omni_status_t omni_rs485_usart2_get_mode(omni_device_t *dev, omni_rs485_mode_t *out_mode)
{
    if (!dev || !out_mode) return OMNI_ERR_INVALID_ARG;
    omni_wire_uart_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op   = 6U; /* WENP_UART_OP_GET_MODE */
    req.port = 2U;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_RD_RS485,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_RD_RS485,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_rs485_status(resp.status);
    if (st == OMNI_OK) *out_mode = (omni_rs485_mode_t)resp.ext.osdp.mode;
    return st;
}

omni_status_t omni_rs485_usart2_osdp_cmd(omni_device_t *dev,
                                         uint8_t osdp_cmd,
                                         const uint8_t *payload, uint16_t payload_len)
{
    if (!dev || (payload_len > 0 && !payload) || payload_len > OMNI_WIRE_UART_MAX_DATA)
        return OMNI_ERR_INVALID_ARG;
    omni_wire_uart_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op                = 7U; /* WENP_UART_OP_OSDP_CMD */
    req.port              = 2U;
    req.ext.osdp.osdp_cmd = osdp_cmd;
    req.write_len         = payload_len;
    if (payload_len > 0) memcpy(req.data, payload, payload_len);

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_WR_RS485,
                                            &req, offsetof(omni_wire_uart_t, data) + payload_len,
                                            OMNI_CMD_WR_RS485,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    return map_rs485_status(resp.status);
}
