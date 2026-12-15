#ifndef OMNI_SERIAL_PORT_DRIVER_H
#define OMNI_SERIAL_PORT_DRIVER_H

/*
 * ============================================================================
 * OmniPy Open-Source Serial / RS485 HyperTerminal — Reusable C Bus Driver
 *
 * Built strictly on `user_transparent_lib` (`#include "omni_transparent.h"`):
 *   - OMNI_TERM_PORT_TTL_UART1  : STM32 USART1 (K3: PA9 TX, PA10 RX, up to 6.3 Mbps)
 *   - OMNI_TERM_PORT_RS485_UART2: STM32 USART2 (J2: PD5/PD6 SP3481CN half-duplex,
 *                                 automatic DE/~RE switching by STM32 firmware)
 *
 * Users building custom UART/RS485 PC applications can reuse this file directly
 * in their own C/C++ GUI or CLI applications.
 * ============================================================================
 */

#include "omni_transparent.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    OMNI_TERM_PORT_TTL_UART1   = 1, /* STM32 USART1 — Connector K3 (PA9 TX / PA10 RX) */
    OMNI_TERM_PORT_RS485_UART2 = 2  /* STM32 USART2 — Connector J2 (Half-Duplex RS485) */
} omni_term_port_t;

typedef enum {
    OMNI_TERM_EOL_NONE = 0,
    OMNI_TERM_EOL_CR   = 1, /* \r */
    OMNI_TERM_EOL_LF   = 2, /* \n */
    OMNI_TERM_EOL_CRLF = 3  /* \r\n */
} omni_term_eol_t;

typedef enum {
    OMNI_TERM_CRC_NONE       = 0,
    OMNI_TERM_CRC_MODBUS_LE  = 1, /* Standard Modbus RTU CRC-16 (poly 0xA001, init 0xFFFF, LE) */
    OMNI_TERM_CRC_OSDP_LE    = 2, /* Standard SIA OSDP v2 CRC-16 (poly 0x1021, init 0x1D0F, LE) */
    OMNI_TERM_CRC_XOR8       = 3  /* 8-bit XOR checksum byte */
} omni_term_crc_t;

typedef struct {
    omni_term_port_t   port;
    uint32_t           baud_rate;  /* e.g. 9600, 19200, 115200, 921600, up to 6300000 (6.3 Mbps) */
    uint8_t            data_bits;  /* 8 or 9 */
    uint8_t            stop_bits;  /* 1 or 2 */
    omni_uart_parity_t parity;     /* OMNI_UART_PARITY_NONE / EVEN / ODD */
} omni_term_port_cfg_t;

/* Default configuration for the selected port (115200 8N1 for TTL UART1, 9600 8N1 for RS485) */
omni_term_port_cfg_t omni_term_default_cfg(omni_term_port_t port);

/* Human-readable port name and framing label (e.g. "115200 8N1") */
const char   *omni_term_port_name(omni_term_port_t port);
void          omni_term_format_framing(const omni_term_port_cfg_t *cfg, char *out, size_t out_cap);

/* Configure and open the selected STM32 port (sets USART2 to NORMAL mode when RS485 selected) */
omni_status_t omni_term_apply_config(omni_device_t *dev, const omni_term_port_cfg_t *cfg);

/* Transmit raw bytes over TTL UART1 or RS485 USART2 (auto-chunks >1024 B) */
omni_status_t omni_term_write(omni_device_t *dev, omni_term_port_t port,
                              const uint8_t *data, size_t len, size_t *out_written);

/* Read up to max_len bytes from STM32 DMA RX ring (timeout_ms=0 polls immediately) */
omni_status_t omni_term_read(omni_device_t *dev, omni_term_port_t port,
                             uint8_t *buf, size_t max_len, uint32_t timeout_ms,
                             size_t *out_read);

/* Query unread bytes waiting in STM32 DMA RX ring */
omni_status_t omni_term_available(omni_device_t *dev, omni_term_port_t port, uint16_t *out_bytes);

/* Flush STM32 RX and TX ring buffers for the selected port */
omni_status_t omni_term_flush(omni_device_t *dev, omni_term_port_t port);

/* Half-duplex / request-reply helper: flush RX, write tx, wait for reply up to timeout_ms */
omni_status_t omni_term_transact(omni_device_t *dev, omni_term_port_t port,
                                 const uint8_t *tx_data, size_t tx_len,
                                 uint8_t *rx_buf, size_t rx_max,
                                 uint32_t timeout_ms, size_t *out_rx_len);

/* Built-in STM32 USART1 loopback self-test (short K3.2 RX <-> K3.3 TX) */
omni_status_t omni_term_uart1_loopback(omni_device_t *dev, uint32_t baud_rate);

/* Protocol CRC / Checksum & Hex Helpers */
uint16_t      omni_term_crc16_modbus(const uint8_t *data, size_t len);
uint16_t      omni_term_crc16_osdp(const uint8_t *data, size_t len);
uint8_t       omni_term_checksum_xor(const uint8_t *data, size_t len);

/* Append optional EOL and/or CRC bytes to a TX buffer; returns new length (0 on overflow) */
size_t        omni_term_finalize_frame(uint8_t *buf, size_t len, size_t cap,
                                       omni_term_eol_t eol, omni_term_crc_t crc_mode);

/* Parse flexible hex text ("01 03 00 00", "0x53,0x00", "AABBCC") into bytes; returns count (-1 on error) */
int           omni_term_parse_hex(const char *text, uint8_t *out, size_t max_len);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_SERIAL_PORT_DRIVER_H */
