#ifndef OMNI_RS485_USART2_H
#define OMNI_RS485_USART2_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — Half-Duplex RS485: STM32F429 USART2 (J2)
 *
 * Hardware Instance on wifi_omnipy_v105C (STM32F429VIT6):
 *   - STM32 Peripheral : USART2 (DMA1 Stream 6 TX / Stream 5 RX)
 *   - Transceiver IC   : U5 (SP3481CN)
 *   - TX / RX          : PD5 (USART2_TX), PD6 (USART2_RX)
 *   - Direction Ctrl   : PD4 (RTS2 / DE), PD3 (CTS2 / ~RE) — auto-switched by FW
 *   - Terminal Block   : J2 (Pin 1: +12V, Pin 2: F+ / A, Pin 3: F- / B, Pin 4: GND)
 *   - Z-Protocol       : wenp_wr_rs485 (49) / wenp_rd_rs485 (50), port=2
 *
 * Supports both:
 *   1) Raw Half-Duplex RS485 serial communication (Modbus RTU, DMX, custom)
 *   2) Built-in OSDP Master (CP) / OSDP Slave (PD) access-control mode
 *
 * Transfer Size & Buffer Limits (Z-Protocol BIG_PKT = 1280 B / 1264 B payload):
 *   - Wire struct              : 34 B header + 1024 B data = 1058 B total.
 *   - Max per Z-packet         : OMNI_RS485_MAX_PACKET_BYTES (1024 bytes).
 *   - STM32 DMA RX ring        : OMNI_RS485_FW_RX_BUF_BYTES  (8192 bytes).
 *   - omni_rs485_usart2_write(): Accepts arbitrary length (auto-chunks in 1024 B
 *                                packets; firmware auto-toggles DE/~RE per packet).
 *   - omni_rs485_usart2_read() / transact(): Returns up to 1024 B per call; loop
 *                                to drain larger bursts from the 8192 B RX buffer.
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include "../../transport/ztransport.h"
#include "../../uart/usart1/usart1.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OMNI_RS485_MAX_PACKET_BYTES OMNI_WIRE_UART_MAX_DATA /* 1024 bytes per Z-packet */
#define OMNI_RS485_FW_RX_BUF_BYTES  8192U                   /* STM32 MAX_UART_BUFFER */

typedef enum {
    OMNI_RS485_MODE_NORMAL      = 0,  /* Raw half-duplex RS485 serial port (default) */
    OMNI_RS485_MODE_OSDP_MASTER = 1,  /* OSDP Control Panel (Master) mode */
    OMNI_RS485_MODE_OSDP_SLAVE  = 2   /* OSDP Peripheral Device (Slave) mode */
} omni_rs485_mode_t;

typedef struct {
    uint32_t             baud_rate;  /* Typical: 9600, 19200, 38400, 57600, 115200 */
    omni_uart_bits_t     data_bits;  /* OMNI_UART_BITS_8 or OMNI_UART_BITS_9 */
    omni_uart_stopbits_t stop_bits;  /* OMNI_UART_STOP_1 or OMNI_UART_STOP_2 */
    omni_uart_parity_t   parity;     /* OMNI_UART_PARITY_NONE / EVEN / ODD */
} omni_rs485_config_t;

static inline omni_rs485_config_t omni_rs485_default_config(void)
{
    omni_rs485_config_t cfg = {
        9600U, OMNI_UART_BITS_8, OMNI_UART_STOP_1, OMNI_UART_PARITY_NONE
    };
    return cfg;
}

/* Raw RS485 serial configuration */
omni_status_t omni_rs485_usart2_configure(omni_device_t *dev, const omni_rs485_config_t *cfg);
omni_status_t omni_rs485_usart2_open(omni_device_t *dev,
                                     uint32_t baud_rate,
                                     uint8_t data_bits,
                                     uint8_t stop_bits,
                                     omni_uart_parity_t parity);

/* Raw RS485 half-duplex I/O (DE/~RE toggled automatically by firmware) */
omni_status_t omni_rs485_usart2_write(omni_device_t *dev,
                                      const uint8_t *data, size_t len,
                                      size_t *out_written);
omni_status_t omni_rs485_usart2_read(omni_device_t *dev,
                                     uint8_t *buf, size_t max_len,
                                     uint32_t timeout_ms,
                                     size_t *out_read);

/* Half-duplex request/reply helper: flush RX, transmit frame, wait for reply */
omni_status_t omni_rs485_usart2_transact(omni_device_t *dev,
                                         const uint8_t *tx_data, size_t tx_len,
                                         uint8_t *rx_buf, size_t rx_max,
                                         uint32_t timeout_ms,
                                         size_t *out_rx_len);

omni_status_t omni_rs485_usart2_available(omni_device_t *dev, uint16_t *out_bytes);
omni_status_t omni_rs485_usart2_flush(omni_device_t *dev);

/* OSDP Mode Selection (Normal / OSDP Master / OSDP Slave) */
omni_status_t omni_rs485_usart2_set_mode(omni_device_t *dev,
                                         omni_rs485_mode_t mode,
                                         uint8_t pd_addr,
                                         bool use_crc16,
                                         uint32_t baud_rate);
omni_status_t omni_rs485_usart2_get_mode(omni_device_t *dev, omni_rs485_mode_t *out_mode);

/* Send an OSDP command (in OSDP Master mode) or queue card data (in OSDP Slave mode) */
omni_status_t omni_rs485_usart2_osdp_cmd(omni_device_t *dev,
                                         uint8_t osdp_cmd,
                                         const uint8_t *payload, uint16_t payload_len);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_RS485_USART2_H */
