#ifndef OMNI_SPI_COMMON_H
#define OMNI_SPI_COMMON_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — SPI Common Definitions & Modes
 *
 * Exposed Hardware SPI Peripherals on STM32F429VIT6 (wifi_omnipy_v105C):
 *   - SPI3 (lib/spi/spi3/spi3.h): PB3 SCK, PB4 MISO, PB5 MOSI, PA15 ~CS
 *       Connectors: MOD1, J10, J11 | APB1 PCLK1 = 42 MHz | FW bus = 3
 *   - SPI4 (lib/spi/spi4/spi4.h): PE12 SCK, PE13 MISO, PE14 MOSI, PE11 ~CS
 *       Connector : U3 (2x4 nRF24/SPI) | APB2 PCLK2 = 84 MHz | FW bus = 1
 *
 * SPI Clock Polarity (CPOL) & Phase (CPHA) Modes:
 *   Mode 0 (CPOL=0, CPHA=0): Idle LOW,  sample MISO on RISING  edge (1st), shift MOSI on FALLING
 *   Mode 1 (CPOL=0, CPHA=1): Idle LOW,  sample MISO on FALLING edge (2nd), shift MOSI on RISING
 *   Mode 2 (CPOL=1, CPHA=0): Idle HIGH, sample MISO on FALLING edge (1st), shift MOSI on RISING
 *   Mode 3 (CPOL=1, CPHA=1): Idle HIGH, sample MISO on RISING  edge (2nd), shift MOSI on FALLING
 *
 * Transfer Size Limits (Z-Protocol BIG_PKT = 1280 B / 1264 B max payload):
 *   - Wire struct : 30 B header + 1024 B data = 1054 B total.
 *   - Single-packet max : OMNI_SPI_MAX_PACKET_BYTES (1024 bytes).
 *   - write_read()      : Strictly <= 1024 B TX and <= 1024 B RX so the entire
 *                         command + response executes under ONE continuous ~CS LOW.
 *   - xfer()/write()/read(): Accept arbitrary length and auto-chunk in 1024 B
 *                         Z-Protocol packets. NOTE: STM32 firmware toggles ~CS
 *                         HIGH between packets — keep len <= 1024 B if your SPI
 *                         device requires uninterrupted ~CS LOW across all bytes.
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include "../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Maximum payload bytes per single Z-Protocol SPI packet / continuous ~CS frame */
#define OMNI_SPI_MAX_PACKET_BYTES          OMNI_WIRE_SPI_MAX_DATA /* 1024 bytes */
#define OMNI_SPI_BURST_MAX_BYTES           OMNI_WIRE_SPI_BURST_MAX_BYTES /* 16384 bytes */
#define OMNI_SPI_FLAG_NO_CS                OMNI_WIRE_SPI_FLAG_NO_CS
#define OMNI_SPI_BURST_FLAG_RETRIGGER      OMNI_WIRE_SPI_BURST_FLAG_RETRIGGER
#define OMNI_SPI_BURST_FLAG_SKIP_IDLE_BUS  OMNI_WIRE_SPI_BURST_FLAG_SKIP_IDLE_BUS

typedef omni_wire_spi_burst_cfg_t  omni_spi_burst_cfg_t;
typedef omni_wire_spi_burst_info_t omni_spi_burst_info_t;

typedef enum {
    OMNI_SPI_CPOL_LOW  = 0,  /* SCK idles LOW  */
    OMNI_SPI_CPOL_HIGH = 1   /* SCK idles HIGH */
} omni_spi_cpol_t;

typedef enum {
    OMNI_SPI_CPHA_1EDGE = 0, /* Sample on 1st clock edge */
    OMNI_SPI_CPHA_2EDGE = 1  /* Sample on 2nd clock edge */
} omni_spi_cpha_t;

typedef enum {
    OMNI_SPI_MODE_0 = 0, /* CPOL=0, CPHA=0: Idle LOW,  Sample RISING,  Shift FALLING */
    OMNI_SPI_MODE_1 = 1, /* CPOL=0, CPHA=1: Idle LOW,  Sample FALLING, Shift RISING  */
    OMNI_SPI_MODE_2 = 2, /* CPOL=1, CPHA=0: Idle HIGH, Sample FALLING, Shift RISING  */
    OMNI_SPI_MODE_3 = 3  /* CPOL=1, CPHA=1: Idle HIGH, Sample RISING,  Shift FALLING */
} omni_spi_mode_t;

#define OMNI_SPI_MAKE_MODE(cpol, cpha) \
    ((omni_spi_mode_t)((((unsigned)(cpol) & 1U) << 1) | ((unsigned)(cpha) & 1U)))

typedef enum {
    OMNI_SPI_DIV_2   = 0,
    OMNI_SPI_DIV_4   = 1,
    OMNI_SPI_DIV_8   = 2,
    OMNI_SPI_DIV_16  = 3,
    OMNI_SPI_DIV_32  = 4,
    OMNI_SPI_DIV_64  = 5,
    OMNI_SPI_DIV_128 = 6,
    OMNI_SPI_DIV_256 = 7
} omni_spi_prescaler_t;

typedef struct {
    omni_spi_mode_t mode;        /* OMNI_SPI_MODE_0 .. OMNI_SPI_MODE_3 */
    uint32_t        clock_hz;    /* Target SCK frequency in Hz (e.g. 1000000, 5250000) */
    uint16_t        timeout_ms;  /* Per-transfer timeout ms (0 -> default 500 ms) */
} omni_spi_config_t;

/* Compute STM32F429 prescaler code (0..7 => /2../256) not exceeding target_hz */
uint8_t  omni_spi_calc_prescaler(uint32_t pclk_hz, uint32_t target_hz, uint32_t *out_actual_hz);

/* Internal shared Z-Protocol SPI transaction engine (used by spi3 & spi4) */
omni_status_t omni_spi_bus_configure(omni_device_t *dev, uint8_t fw_bus,
                                     const omni_spi_config_t *cfg,
                                     uint8_t *out_baud_div);

omni_status_t omni_spi_bus_xfer(omni_device_t *dev, uint8_t fw_bus,
                                const omni_spi_config_t *cfg,
                                const uint8_t *tx_buf, uint8_t *rx_buf, size_t len);

omni_status_t omni_spi_bus_write(omni_device_t *dev, uint8_t fw_bus,
                                 const omni_spi_config_t *cfg,
                                 const uint8_t *tx_buf, size_t len);

omni_status_t omni_spi_bus_read(omni_device_t *dev, uint8_t fw_bus,
                                const omni_spi_config_t *cfg,
                                uint8_t *rx_buf, size_t len);

omni_status_t omni_spi_bus_write_read(omni_device_t *dev, uint8_t fw_bus,
                                      const omni_spi_config_t *cfg,
                                      const uint8_t *tx_buf, size_t tx_len,
                                      uint8_t *rx_buf, size_t rx_len);

/* Hardware-timed continuous SPI RX burst into STM32 buffer (<= 16 KB) & chunked readback */
omni_status_t omni_spi_bus_burst_capture(omni_device_t *dev, uint8_t fw_bus,
                                         const omni_spi_config_t *cfg,
                                         const omni_spi_burst_cfg_t *burst_cfg,
                                         omni_spi_burst_info_t *out_info,
                                         uint16_t flags,
                                         uint32_t *out_timestamp);

omni_status_t omni_spi_bus_burst_read(omni_device_t *dev, uint8_t fw_bus,
                                      const omni_spi_config_t *cfg,
                                      uint32_t offset, uint8_t *rx_buf, uint16_t len,
                                      uint32_t *out_timestamp);

omni_status_t omni_spi_bus_burst_read_all(omni_device_t *dev, uint8_t fw_bus,
                                          const omni_spi_config_t *cfg,
                                          uint32_t total_bytes, uint8_t *rx_buf,
                                          uint16_t chunk_size);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_SPI_COMMON_H */
