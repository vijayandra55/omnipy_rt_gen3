#ifndef OMNI_USART1_H
#define OMNI_USART1_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — TTL UART: STM32F429 USART1 (Connector K3)
 *
 * Hardware Instance on wifi_omnipy_v105C (STM32F429VIT6):
 *   - STM32 Peripheral : USART1 (DMA2 Stream 7 TX / Stream 5 RX)
 *   - TX Pin           : PA9  (K3 Pin 3, silkscreen "TX" / "TTL UART 6 MBPS")
 *   - RX Pin           : PA10 (K3 Pin 2, silkscreen "RX")
 *   - GND              : K3 Pin 6
 *   - Z-Protocol       : wenp_wr_ttl_uart1 (45) / wenp_rd_ttl_uart1 (46), port=1
 *
 * IMPORTANT BOARD NOTE:
 *   - USART2 (PD5/PD6) is Half-Duplex RS485 -> see lib/rs485/usart2/rs485_usart2.h
 *   - USART3 (PD8/PD9) is wired to the on-board ESP32 Wi-Fi module that carries
 *     all Z-Protocol traffic and is intentionally NOT exposed to user code.
 *
 * Transfer Size & Buffer Limits (Z-Protocol BIG_PKT = 1280 B / 1264 B payload):
 *   - Wire struct          : 34 B header + 1024 B data = 1058 B total.
 *   - Max per Z-packet     : OMNI_USART1_MAX_PACKET_BYTES (1024 bytes).
 *   - STM32 DMA RX ring    : OMNI_USART1_FW_RX_BUF_BYTES  (8192 bytes).
 *   - omni_usart1_write()  : Accepts arbitrary length (auto-chunks in 1024 B packets).
 *   - omni_usart1_read()   : Returns up to 1024 B per call (clamped to 1024);
 *                            call in a loop or check omni_usart1_available() to
 *                            drain larger messages from the 8192 B RX ring buffer.
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include "../../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OMNI_USART1_MAX_PACKET_BYTES OMNI_WIRE_UART_MAX_DATA /* 1024 bytes per Z-packet */
#define OMNI_USART1_FW_RX_BUF_BYTES  8192U                   /* STM32 MAX_UART_BUFFER */

typedef enum {
    OMNI_UART_PARITY_NONE = 0,
    OMNI_UART_PARITY_EVEN = 1,
    OMNI_UART_PARITY_ODD  = 2
} omni_uart_parity_t;

typedef enum {
    OMNI_UART_BITS_8 = 8,
    OMNI_UART_BITS_9 = 9
} omni_uart_bits_t;

typedef enum {
    OMNI_UART_STOP_1 = 1,
    OMNI_UART_STOP_2 = 2
} omni_uart_stopbits_t;

typedef struct {
    uint32_t             baud_rate;  /* e.g. 9600, 19200, 38400, 57600, 115200, 921600, up to 6300000 (6.3 Mbps) */
    omni_uart_bits_t     data_bits;  /* OMNI_UART_BITS_8 or OMNI_UART_BITS_9 */
    omni_uart_stopbits_t stop_bits;  /* OMNI_UART_STOP_1 or OMNI_UART_STOP_2 */
    omni_uart_parity_t   parity;     /* OMNI_UART_PARITY_NONE / EVEN / ODD */
} omni_usart1_config_t;

/* Return sensible defaults: 115200 8N1 */
static inline omni_usart1_config_t omni_usart1_default_config(void)
{
    omni_usart1_config_t cfg = {
        115200U, OMNI_UART_BITS_8, OMNI_UART_STOP_1, OMNI_UART_PARITY_NONE
    };
    return cfg;
}

/* Configure USART1 using a struct */
omni_status_t omni_usart1_configure(omni_device_t *dev, const omni_usart1_config_t *cfg);

/* Human-intuitive one-line open/configure (e.g. omni_usart1_open(dev, 115200, 8, 1, OMNI_UART_PARITY_NONE)) */
omni_status_t omni_usart1_open(omni_device_t *dev,
                               uint32_t baud_rate,
                               uint8_t data_bits,
                               uint8_t stop_bits,
                               omni_uart_parity_t parity);

/* Transmit bytes on USART1 (automatically chunks >1024 B payloads) */
omni_status_t omni_usart1_write(omni_device_t *dev,
                                const uint8_t *data, size_t len,
                                size_t *out_written);

/* Transmit a NUL-terminated ASCII string on USART1 */
omni_status_t omni_usart1_write_str(omni_device_t *dev, const char *str);

/* Read up to max_len bytes from USART1 RX DMA ring (timeout_ms=0 polls immediately) */
omni_status_t omni_usart1_read(omni_device_t *dev,
                               uint8_t *buf, size_t max_len,
                               uint32_t timeout_ms,
                               size_t *out_read);

/* Query number of unread bytes waiting in USART1 RX DMA buffer */
omni_status_t omni_usart1_available(omni_device_t *dev, uint16_t *out_bytes);

/* Flush USART1 RX and TX buffers */
omni_status_t omni_usart1_flush(omni_device_t *dev);

/* Built-in loopback test (short K3.2 RX <-> K3.3 TX and call to verify link!) */
omni_status_t omni_usart1_loopback_test(omni_device_t *dev, uint32_t baud_rate);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_USART1_H */
