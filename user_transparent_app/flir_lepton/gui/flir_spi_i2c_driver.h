#ifndef OMNI_FLIR_SPI_I2C_DRIVER_H
#define OMNI_FLIR_SPI_I2C_DRIVER_H

/*
 * ============================================================================
 * OmniPy Open-Source FLIR Lepton Driver (STM32 I2C1 CCI + STM32 SPI3 VoSPI)
 *
 * Built strictly on `user_transparent_lib` (`#include "omni_transparent.h"`):
 *   - I2C1 (`omni_i2c1_*`, PB6/PB7 @ 400 kHz, addr 0x2A):
 *       Bus scan, FLIR CCI STATUS, FPA & AUX temperatures, and FFC trigger
 *   - SPI3 (`omni_spi3_*`, PB3/PB4/PB5/PA15, Mode 3 @ 5.25 MHz):
 *       Direct 164-byte VoSPI packet streaming (6 pkts = 984 B <= 1024 B MTU)
 *       with IEEE/FLIR CRC-16/XMODEM verification and 80x60 frame assembly
 * ============================================================================
 */

#include "omni_transparent.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FLIR_DRV_I2C_ADDR        0x2AU
#define FLIR_DRV_VOSPI_PKT_LEN   164U
#define FLIR_DRV_VOSPI_PER_READ  6U    /* 6 * 164 = 984 B <= 1024 B Z-Protocol SPI limit */

typedef enum {
    FLIR_CAPTURE_AUTO      = 0, /* Try direct SPI3 VoSPI first; fallback to omni_flir_pull_frame */
    FLIR_CAPTURE_SPI3_ONLY = 1, /* Strictly pull thermal pixels via STM32 SPI3 VoSPI + I2C1 CCI */
    FLIR_CAPTURE_FW_FRAME  = 2  /* Use firmware 10-chunk frame pull + I2C1 CCI telemetry */
} flir_capture_mode_t;

typedef struct {
    omni_device_t *dev;
    omni_spi3_t    spi3;
    bool           spi3_ready;
    bool           i2c1_ready;
    bool           cci_online;
    uint16_t       cci_status;
    float          fpa_temp_c;
    float          aux_temp_c;
    uint8_t        i2c_addrs[32];
    size_t         i2c_addr_count;
    uint32_t       frame_counter;
    bool           needs_vospi_resync;
    uint16_t       accum_rows[OMNI_FLIR_HEIGHT][OMNI_FLIR_WIDTH];
    bool           accum_seen[OMNI_FLIR_HEIGHT];
    size_t         accum_count;
    uint32_t       fw_pull_backoff;
} flir_drv_t;

typedef struct {
    uint16_t raw_pixels[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT];
    float    temps_c[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT];
    uint32_t frame_seq;
    uint32_t actual_spi_hz;
    size_t   vospi_rows;
    uint32_t vospi_crc_errs;
    uint32_t vospi_discards;
    float    fpa_temp_c;
    float    aux_temp_c;
    bool     cci_online;
    bool     used_spi3_raw;
    bool     radiometric;
    char     source_label[64];
} flir_frame_result_t;

/* Initialize I2C1 (400 kHz), scan I2C1 bus, probe FLIR CCI (0x2A), and open SPI3 Mode 3 */
omni_status_t flir_drv_init(flir_drv_t *drv, omni_device_t *dev, uint32_t spi_clock_hz);

/* Reconfigure STM32 SPI3 Mode 3 clock speed (e.g. 2625000, 5250000, 10500000 Hz) */
omni_status_t flir_drv_set_spi_clock(flir_drv_t *drv, uint32_t spi_clock_hz);

/* Scan STM32 I2C1 bus and refresh drv->i2c_addrs / drv->i2c_addr_count */
omni_status_t flir_drv_scan_i2c1(flir_drv_t *drv);

/* Query FLIR Lepton CCI STATUS, FPA temp, and AUX temp over STM32 I2C1 (0x2A) */
bool          flir_drv_refresh_cci(flir_drv_t *drv);

/* Trigger FLIR Lepton Flat-Field Correction (FFC) via STM32 I2C1 CCI */
bool          flir_drv_run_ffc(flir_drv_t *drv);

/* Capture one 80x60 thermal frame (SPI3 VoSPI + I2C1 CCI telemetry) */
omni_status_t flir_drv_capture_frame(flir_drv_t *drv,
                                     flir_capture_mode_t mode,
                                     flir_frame_result_t *out);

/* Official FLIR VoSPI CRC-16/XMODEM helper (exposed for diagnostics/testing) */
uint16_t      flir_drv_vospi_crc16(const uint8_t pkt[FLIR_DRV_VOSPI_PKT_LEN]);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_FLIR_SPI_I2C_DRIVER_H */
