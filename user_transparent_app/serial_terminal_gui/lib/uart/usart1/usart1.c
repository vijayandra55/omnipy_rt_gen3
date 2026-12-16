#include "usart1.h"
#include <string.h>

static omni_status_t map_uart_status(int32_t fw_status)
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

omni_status_t omni_usart1_configure(omni_device_t *dev, const omni_usart1_config_t *cfg)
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
    req.port      = 1U; /* USART1 (PA9/PA10 TTL) */
    req.baud      = (cfg->baud_rate > 0U) ? cfg->baud_rate : 115200U;
    req.word_len  = (uint8_t)cfg->data_bits;
    req.stop_bits = (uint8_t)cfg->stop_bits;
    req.parity    = (uint8_t)cfg->parity;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_WR_TTL_UART1,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_WR_TTL_UART1,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    return map_uart_status(resp.status);
}

omni_status_t omni_usart1_open(omni_device_t *dev,
                               uint32_t baud_rate,
                               uint8_t data_bits,
                               uint8_t stop_bits,
                               omni_uart_parity_t parity)
{
    omni_usart1_config_t cfg;
    cfg.baud_rate = baud_rate;
    cfg.data_bits = (data_bits == 9U) ? OMNI_UART_BITS_9 : OMNI_UART_BITS_8;
    cfg.stop_bits = (stop_bits == 2U) ? OMNI_UART_STOP_2 : OMNI_UART_STOP_1;
    cfg.parity    = parity;
    return omni_usart1_configure(dev, &cfg);
}

omni_status_t omni_usart1_write(omni_device_t *dev,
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
        req.port      = 1U;
        req.write_len = chunk;
        memcpy(req.data, data + sent, chunk);

        uint16_t rlen = 0;
        omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_WR_TTL_UART1,
                                                &req, offsetof(omni_wire_uart_t, data) + chunk,
                                                OMNI_CMD_WR_TTL_UART1,
                                                &resp, sizeof(resp), &rlen, 0);
        if (st != OMNI_OK) {
            if (out_written) *out_written = sent;
            return st;
        }
        if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
        st = map_uart_status(resp.status);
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

omni_status_t omni_usart1_write_str(omni_device_t *dev, const char *str)
{
    if (!str) return OMNI_ERR_INVALID_ARG;
    return omni_usart1_write(dev, (const uint8_t *)str, strlen(str), NULL);
}

omni_status_t omni_usart1_read(omni_device_t *dev,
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
    req.port       = 1U;
    req.read_len   = want;
    req.timeout_ms = fw_to;

    uint16_t rlen = 0;
    uint32_t xport_to = omni_get_timeout_ms(dev) + fw_to;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_RD_TTL_UART1,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_RD_TTL_UART1,
                                            &resp, sizeof(resp), &rlen, xport_to);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_uart_status(resp.status);
    if (st != OMNI_OK) return st;

    uint16_t avail = (uint16_t)(rlen - offsetof(omni_wire_uart_t, data));
    uint16_t got   = (resp.read_len <= avail) ? resp.read_len : avail;
    if (got > want) got = want;
    if (got > 0) memcpy(buf, resp.data, got);
    if (out_read) *out_read = got;
    return OMNI_OK;
}

omni_status_t omni_usart1_available(omni_device_t *dev, uint16_t *out_bytes)
{
    if (!dev || !out_bytes) return OMNI_ERR_INVALID_ARG;
    omni_wire_uart_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op   = 3U; /* WENP_UART_OP_AVAILABLE */
    req.port = 1U;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_RD_TTL_UART1,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_RD_TTL_UART1,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    st = map_uart_status(resp.status);
    if (st == OMNI_OK) *out_bytes = resp.read_len;
    return st;
}

omni_status_t omni_usart1_flush(omni_device_t *dev)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    omni_wire_uart_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op   = 4U; /* WENP_UART_OP_FLUSH */
    req.port = 1U;

    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_WR_TTL_UART1,
                                            &req, offsetof(omni_wire_uart_t, data),
                                            OMNI_CMD_WR_TTL_UART1,
                                            &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (rlen < offsetof(omni_wire_uart_t, data)) return OMNI_ERR_PROTOCOL;
    return map_uart_status(resp.status);
}

omni_status_t omni_usart1_loopback_test(omni_device_t *dev, uint32_t baud_rate)
{
    static const uint8_t pattern[] = "OMNIPY_USART1_LOOPBACK_TEST_0123456789";
    const size_t plen = sizeof(pattern) - 1U;

    omni_status_t st = omni_usart1_open(dev, baud_rate ? baud_rate : 115200U,
                                        8, 1, OMNI_UART_PARITY_NONE);
    if (st != OMNI_OK) return st;
    st = omni_usart1_flush(dev);
    if (st != OMNI_OK) return st;

    size_t written = 0;
    st = omni_usart1_write(dev, pattern, plen, &written);
    if (st != OMNI_OK || written != plen) return OMNI_ERR_IO;

    uint8_t rx[64];
    memset(rx, 0, sizeof(rx));
    size_t got = 0;
    st = omni_usart1_read(dev, rx, plen, 500U, &got);
    if (st != OMNI_OK) return st;
    if (got != plen || memcmp(rx, pattern, plen) != 0) return OMNI_ERR_PROTOCOL;
    return OMNI_OK;
}
