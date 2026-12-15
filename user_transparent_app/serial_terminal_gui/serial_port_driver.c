#include "serial_port_driver.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

omni_term_port_cfg_t omni_term_default_cfg(omni_term_port_t port)
{
    omni_term_port_cfg_t cfg;
    cfg.port      = port;
    cfg.baud_rate = (port == OMNI_TERM_PORT_RS485_UART2) ? 9600U : 115200U;
    cfg.data_bits = 8U;
    cfg.stop_bits = 1U;
    cfg.parity    = OMNI_UART_PARITY_NONE;
    return cfg;
}

const char *omni_term_port_name(omni_term_port_t port)
{
    return (port == OMNI_TERM_PORT_RS485_UART2)
               ? "RS485 (USART2 / J2)"
               : "TTL UART (USART1 / K3)";
}

void omni_term_format_framing(const omni_term_port_cfg_t *cfg, char *out, size_t out_cap)
{
    if (!cfg || !out || out_cap == 0U) return;
    char p = 'N';
    if (cfg->parity == OMNI_UART_PARITY_EVEN) p = 'E';
    else if (cfg->parity == OMNI_UART_PARITY_ODD) p = 'O';
    snprintf(out, out_cap, "%u %u%c%u",
             (unsigned)cfg->baud_rate,
             (unsigned)cfg->data_bits,
             p,
             (unsigned)cfg->stop_bits);
}

omni_status_t omni_term_apply_config(omni_device_t *dev, const omni_term_port_cfg_t *cfg)
{
    if (!dev || !cfg) return OMNI_ERR_INVALID_ARG;
    if (cfg->port == OMNI_TERM_PORT_RS485_UART2) {
        /* Ensure USART2 is in raw half-duplex Normal mode (not OSDP Master/Slave) */
        (void)omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_NORMAL, 0U, true, cfg->baud_rate);
        return omni_rs485_usart2_open(dev, cfg->baud_rate, cfg->data_bits,
                                      cfg->stop_bits, cfg->parity);
    }
    return omni_usart1_open(dev, cfg->baud_rate, cfg->data_bits,
                            cfg->stop_bits, cfg->parity);
}

omni_status_t omni_term_write(omni_device_t *dev, omni_term_port_t port,
                              const uint8_t *data, size_t len, size_t *out_written)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_write(dev, data, len, out_written);
    }
    return omni_usart1_write(dev, data, len, out_written);
}

omni_status_t omni_term_read(omni_device_t *dev, omni_term_port_t port,
                             uint8_t *buf, size_t max_len, uint32_t timeout_ms,
                             size_t *out_read)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_read(dev, buf, max_len, timeout_ms, out_read);
    }
    return omni_usart1_read(dev, buf, max_len, timeout_ms, out_read);
}

omni_status_t omni_term_available(omni_device_t *dev, omni_term_port_t port, uint16_t *out_bytes)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_available(dev, out_bytes);
    }
    return omni_usart1_available(dev, out_bytes);
}

omni_status_t omni_term_flush(omni_device_t *dev, omni_term_port_t port)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_flush(dev);
    }
    return omni_usart1_flush(dev);
}

omni_status_t omni_term_transact(omni_device_t *dev, omni_term_port_t port,
                                 const uint8_t *tx_data, size_t tx_len,
                                 uint8_t *rx_buf, size_t rx_max,
                                 uint32_t timeout_ms, size_t *out_rx_len)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_transact(dev, tx_data, tx_len, rx_buf, rx_max,
                                          timeout_ms, out_rx_len);
    }
    omni_status_t st = omni_usart1_flush(dev);
    if (st != OMNI_OK) return st;
    if (tx_len > 0U) {
        st = omni_usart1_write(dev, tx_data, tx_len, NULL);
        if (st != OMNI_OK) return st;
    }
    if (rx_max > 0U && rx_buf) {
        return omni_usart1_read(dev, rx_buf, rx_max, timeout_ms, out_rx_len);
    }
    if (out_rx_len) *out_rx_len = 0U;
    return OMNI_OK;
}

omni_status_t omni_term_uart1_loopback(omni_device_t *dev, uint32_t baud_rate)
{
    return omni_usart1_loopback_test(dev, baud_rate);
}

uint16_t omni_term_crc16_modbus(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i];
        for (int b = 0; b < 8; b++) {
            if (crc & 0x0001U) crc = (uint16_t)((crc >> 1) ^ 0xA001U);
            else               crc >>= 1;
        }
    }
    return crc;
}

uint16_t omni_term_crc16_osdp(const uint8_t *data, size_t len)
{
    uint16_t crc = 0x1D0FU;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000U) crc = (uint16_t)(((crc << 1) ^ 0x1021U) & 0xFFFFU);
            else               crc = (uint16_t)((crc << 1) & 0xFFFFU);
        }
    }
    return crc;
}

uint8_t omni_term_checksum_xor(const uint8_t *data, size_t len)
{
    uint8_t x = 0U;
    for (size_t i = 0; i < len; i++) {
        x ^= data[i];
    }
    return x;
}

size_t omni_term_finalize_frame(uint8_t *buf, size_t len, size_t cap,
                                omni_term_eol_t eol, omni_term_crc_t crc_mode)
{
    if (!buf) return 0U;

    if (eol == OMNI_TERM_EOL_CR) {
        if (len + 1U > cap) return 0U;
        buf[len++] = '\r';
    } else if (eol == OMNI_TERM_EOL_LF) {
        if (len + 1U > cap) return 0U;
        buf[len++] = '\n';
    } else if (eol == OMNI_TERM_EOL_CRLF) {
        if (len + 2U > cap) return 0U;
        buf[len++] = '\r';
        buf[len++] = '\n';
    }

    if (crc_mode == OMNI_TERM_CRC_MODBUS_LE) {
        if (len + 2U > cap) return 0U;
        uint16_t crc = omni_term_crc16_modbus(buf, len);
        buf[len++] = (uint8_t)(crc & 0xFFU);
        buf[len++] = (uint8_t)((crc >> 8) & 0xFFU);
    } else if (crc_mode == OMNI_TERM_CRC_OSDP_LE) {
        if (len + 2U > cap) return 0U;
        uint16_t crc = omni_term_crc16_osdp(buf, len);
        buf[len++] = (uint8_t)(crc & 0xFFU);
        buf[len++] = (uint8_t)((crc >> 8) & 0xFFU);
    } else if (crc_mode == OMNI_TERM_CRC_XOR8) {
        if (len + 1U > cap) return 0U;
        uint8_t x = omni_term_checksum_xor(buf, len);
        buf[len++] = x;
    }

    return len;
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

int omni_term_parse_hex(const char *text, uint8_t *out, size_t max_len)
{
    if (!text || !out) return -1;
    size_t n = 0U;
    const char *p = text;

    while (*p) {
        while (*p && (*p == ' ' || *p == '\t' || *p == ',' || *p == ':' ||
                      *p == ';' || *p == '-' || *p == '\r' || *p == '\n')) {
            p++;
        }
        if (!*p) break;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            p += 2;
        }
        int hi = hex_nibble(*p);
        if (hi < 0) return -1;
        p++;

        int lo = hex_nibble(*p);
        uint8_t byte_val = 0U;
        if (lo >= 0) {
            byte_val = (uint8_t)((hi << 4) | lo);
            p++;
        } else {
            /* Single hex digit before delimiter, e.g. "0x5, 0xA" */
            byte_val = (uint8_t)hi;
        }

        if (n >= max_len) return -1;
        out[n++] = byte_val;
    }

    return (int)n;
}
