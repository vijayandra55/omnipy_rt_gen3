#ifndef OMNI_SPI4_H
#define OMNI_SPI4_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — STM32F429 Hardware SPI4 (Connector U3)
 *
 * Hardware Mapping on wifi_omnipy_v105C (STM32F429VIT6):
 *   - STM32 Peripheral : SPI4 (AF5, APB2 PCLK2 = 84 MHz)
 *   - SCK              : PE12 (U3 Pin 5, N_SPI_CLK)
 *   - MISO             : PE13 (U3 Pin 7, N_SPI_MISO)
 *   - MOSI             : PE14 (U3 Pin 6, N_SPI_MOSI)
 *   - ~CS (NSS)        : PE11 (U3 Pin 4, N_SPI_NSS)
 *   - Power / GND      : U3 Pin 2 (+3.3V), U3 Pin 1 (GND)
 *   - Clock Rates      : 42 MHz (/2), 21 MHz (/4), 10.5 MHz (/8), 5.25 MHz (/16),
 *                        2.625 MHz (/32), 1.3125 MHz (/64), 656 kHz (/128), 328 kHz (/256)
 *   - Typical Devices  : nRF24L01+ 2.4 GHz radio, SPI ADC/DAC/Flash/Display modules
 * ============================================================================
 */

#include "../spi_common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OMNI_SPI4_PCLK_HZ 84000000U
#define OMNI_SPI4_FW_BUS  1U

typedef struct {
    omni_device_t    *dev;
    omni_spi_config_t cfg;
    uint32_t          actual_clock_hz;
} omni_spi4_t;

/* Initialize and configure STM32F429 SPI4 with mode (0..3) and target frequency in Hz */
omni_status_t omni_spi4_open(omni_spi4_t *spi, omni_device_t *dev,
                             omni_spi_mode_t mode, uint32_t clock_hz);

/* Reconfigure mode / CPOL / CPHA / frequency at runtime */
omni_status_t omni_spi4_set_config(omni_spi4_t *spi, const omni_spi_config_t *cfg);

/* Full-duplex simultaneous MOSI transmit + MISO receive */
omni_status_t omni_spi4_xfer(omni_spi4_t *spi, const uint8_t *tx_buf, uint8_t *rx_buf, size_t len);

/* Half-duplex transmit only (MOSI) */
omni_status_t omni_spi4_write(omni_spi4_t *spi, const uint8_t *tx_buf, size_t len);

/* Half-duplex receive only (MISO) */
omni_status_t omni_spi4_read(omni_spi4_t *spi, uint8_t *rx_buf, size_t len);

/* Write command bytes then read response bytes while holding ~CS (PE11) LOW */
omni_status_t omni_spi4_write_read(omni_spi4_t *spi,
                                   const uint8_t *tx_buf, size_t tx_len,
                                   uint8_t *rx_buf, size_t rx_len);

/* Hardware-timed continuous SPI4 RX burst under one unbroken ~CS (PE11) LOW */
omni_status_t omni_spi4_burst_capture(omni_spi4_t *spi,
                                      const omni_spi_burst_cfg_t *burst_cfg,
                                      omni_spi_burst_info_t *out_info,
                                      uint16_t flags,
                                      uint32_t *out_timestamp);

/* Read back a slice (<= 1024 B) from the STM32 SPI burst buffer */
omni_status_t omni_spi4_burst_read(omni_spi4_t *spi, uint32_t offset,
                                   uint8_t *rx_buf, uint16_t len,
                                   uint32_t *out_timestamp);

/* Read back all bytes from the STM32 SPI burst buffer in chunk_size slices */
omni_status_t omni_spi4_burst_read_all(omni_spi4_t *spi, uint32_t total_bytes,
                                       uint8_t *rx_buf, uint16_t chunk_size);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_SPI4_H */
