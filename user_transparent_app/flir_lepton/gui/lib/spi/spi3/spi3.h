#ifndef OMNI_SPI3_H
#define OMNI_SPI3_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — STM32F429 Hardware SPI3 (MOD1 / J10 / J11)
 *
 * Hardware Mapping on wifi_omnipy_v105C (STM32F429VIT6):
 *   - STM32 Peripheral : SPI3 (AF6, APB1 PCLK1 = 42 MHz)
 *   - SCK              : PB3  (MOD1.7  / J10.5 / J11.1)
 *   - MISO             : PB4  (MOD1.12 / J10.6 / J11.3)
 *   - MOSI             : PB5  (MOD1.9  / J10.7 / J11.2)
 *   - ~CS (NSS)        : PA15 (MOD1.10 / J10.8 / J11.5)
 *   - Clock Rates      : 21 MHz (/2), 10.5 MHz (/4), 5.25 MHz (/8), 2.625 MHz (/16),
 *                        1.3125 MHz (/32), 656.25 kHz (/64), 328 kHz (/128), 164 kHz (/256)
 *   - Shared Flash Note: Firmware automatically keeps on-board W25Q128 NOR Flash
 *                        deselected (PD2 HIGH, PC9 HIGH) during every SPI3 transfer.
 *   - Typical Devices  : FLIR Lepton VoSPI (Mode 3, 5.25 MHz), external SPI sensors
 * ============================================================================
 */

#include "../spi_common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OMNI_SPI3_PCLK_HZ 42000000U
#define OMNI_SPI3_FW_BUS  3U

typedef struct {
    omni_device_t    *dev;
    omni_spi_config_t cfg;
    uint32_t          actual_clock_hz;
} omni_spi3_t;

/* Initialize and configure STM32F429 SPI3 with mode (0..3) and target frequency in Hz */
omni_status_t omni_spi3_open(omni_spi3_t *spi, omni_device_t *dev,
                             omni_spi_mode_t mode, uint32_t clock_hz);

/* Reconfigure mode / CPOL / CPHA / frequency at runtime */
omni_status_t omni_spi3_set_config(omni_spi3_t *spi, const omni_spi_config_t *cfg);

/* Full-duplex simultaneous MOSI transmit + MISO receive */
omni_status_t omni_spi3_xfer(omni_spi3_t *spi, const uint8_t *tx_buf, uint8_t *rx_buf, size_t len);

/* Half-duplex transmit only (MOSI) */
omni_status_t omni_spi3_write(omni_spi3_t *spi, const uint8_t *tx_buf, size_t len);

/* Half-duplex receive only (MISO) */
omni_status_t omni_spi3_read(omni_spi3_t *spi, uint8_t *rx_buf, size_t len);

/* Write command bytes then read response bytes while holding ~CS (PA15) LOW */
omni_status_t omni_spi3_write_read(omni_spi3_t *spi,
                                   const uint8_t *tx_buf, size_t tx_len,
                                   uint8_t *rx_buf, size_t rx_len);

/* Hardware-timed continuous SPI3 RX burst under one unbroken ~CS (PA15) LOW */
omni_status_t omni_spi3_burst_capture(omni_spi3_t *spi,
                                      const omni_spi_burst_cfg_t *burst_cfg,
                                      omni_spi_burst_info_t *out_info,
                                      uint16_t flags,
                                      uint32_t *out_timestamp);

/* Read back a slice (<= 1024 B) from the STM32 SPI burst buffer */
omni_status_t omni_spi3_burst_read(omni_spi3_t *spi, uint32_t offset,
                                   uint8_t *rx_buf, uint16_t len,
                                   uint32_t *out_timestamp);

/* Read back all bytes from the STM32 SPI burst buffer in chunk_size slices */
omni_status_t omni_spi3_burst_read_all(omni_spi3_t *spi, uint32_t total_bytes,
                                       uint8_t *rx_buf, uint16_t chunk_size);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_SPI3_H */
