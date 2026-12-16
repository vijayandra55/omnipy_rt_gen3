#ifndef OMNI_FLIR_SPI_I2C_DRIVER_H
#define OMNI_FLIR_SPI_I2C_DRIVER_H

/*
 * ============================================================================
 * OmniPy Open-Source FLIR Lepton Driver (STM32 I2C1 CCI + SPI3 Burst + MOD1 GPIO)
 *
 * Built strictly on `user_transparent_lib` (`#include "omni_transparent.h"`):
 *   - MOD1 GPIO (`omni_mod1_gpio_*`, PB8 ~RESET, PB9 ~PWDN, PE0 VSYNC, PA15 ~CS):
 *       Power/reset pin initialization and cold-boot hard-reset recovery
 *   - I2C1 (`omni_i2c1_*`, PB6/PB7 @ 100 kHz, addr 0x2A):
 *       Bus scan, FLIR CCI STATUS, FPA & AUX temperatures, part number,
 *       VSYNC + TLinear radiometry enable, and FFC trigger
 *   - SPI3 (`omni_spi3_burst_*`, PB3/PB4/PB5/PA15, Mode 3 @ 5.25 MHz):
 *       Hardware-timed continuous 9,840-byte (60 x 164 B) VoSPI segment burst
 *       under one unbroken ~CS LOW, 10 x 984 B readback, strict 0..59 packet
 *       sequence + CRC-16/XMODEM verification, and Lepton 2.x (80x60) /
 *       Lepton 3.x (160x120) auto-detection
 * ============================================================================
 */

#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  /* POSIX / Linux */
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "omni_transparent.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FLIR_DRV_I2C_ADDR         0x2AU
#define FLIR_DRV_VOSPI_PKT_LEN    164U
#define FLIR_DRV_VOSPI_SEG_PKTS   60U
#define FLIR_DRV_VOSPI_SEG_BYTES  (FLIR_DRV_VOSPI_PKT_LEN * FLIR_DRV_VOSPI_SEG_PKTS) /* 9840 B */
#define FLIR_DRV_VOSPI_PER_READ   6U    /* 6 * 164 = 984 B <= 1024 B Z-Protocol SPI limit */
#define FLIR_DRV_MAX_WIDTH        160U
#define FLIR_DRV_MAX_HEIGHT       120U
#define FLIR_DRV_MAX_PIXELS       (FLIR_DRV_MAX_WIDTH * FLIR_DRV_MAX_HEIGHT)

typedef enum {
    FLIR_CAPTURE_AUTO      = 0, /* Try STM32 SPI3 burst VoSPI first; fallback to omni_flir_pull_frame */
    FLIR_CAPTURE_SPI3_ONLY = 1, /* Strictly pull thermal pixels via STM32 SPI3 burst VoSPI + I2C1 CCI */
    FLIR_CAPTURE_FW_FRAME  = 2  /* Use firmware 10-chunk frame pull + I2C1 CCI telemetry */
} flir_capture_mode_t;

typedef struct {
    omni_device_t *dev;
    omni_spi3_t    spi3;
    bool           mod1_gpio_ready;
    bool           spi3_ready;
    bool           i2c1_ready;
    bool           cci_online;
    bool           cci_configured;
    bool           burst_unsupported;
    bool           tried_cold_reset;
    bool           have_last_burst;
    uint64_t       last_burst_end_ms;
    uint8_t        lepton_gen;       /* 0=auto, 2=Lepton 2.x (80x60), 3=Lepton 3.x (160x120) */
    uint16_t       cci_status;
    float          fpa_temp_c;
    float          aux_temp_c;
    char           part_number[33];
    uint8_t        i2c_addrs[32];
    size_t         i2c_addr_count;
    uint32_t       frame_counter;
    uint32_t       last_burst_us;
    uint32_t       last_skipped;
    bool           needs_vospi_resync;
    uint32_t       fw_pull_backoff;
} flir_drv_t;

typedef struct {
    uint16_t width;
    uint16_t height;
    uint8_t  lepton_gen;
    uint16_t raw_pixels[FLIR_DRV_MAX_PIXELS];
    float    temps_c[FLIR_DRV_MAX_PIXELS];
    uint32_t frame_seq;
    uint32_t actual_spi_hz;
    uint32_t last_burst_us;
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

/* Initialize MOD1 GPIOs, I2C1 (100 kHz), FLIR CCI (0x2A), and SPI3 Mode 3 */
omni_status_t flir_drv_init(flir_drv_t *drv, omni_device_t *dev, uint32_t spi_clock_hz);

/* Hard-reset FLIR Lepton via MOD1 GPIO PB9 (~PWDN) & PB8 (~RESET) */
bool          flir_drv_hard_reset(flir_drv_t *drv, uint32_t low_ms, uint32_t boot_wait_ms);

/* Reconfigure STM32 SPI3 Mode 3 clock speed (e.g. 2625000, 5250000, 10500000 Hz) */
omni_status_t flir_drv_set_spi_clock(flir_drv_t *drv, uint32_t spi_clock_hz);

/* Scan STM32 I2C1 bus and refresh drv->i2c_addrs / drv->i2c_addr_count */
omni_status_t flir_drv_scan_i2c1(flir_drv_t *drv);

/* Query FLIR Lepton CCI STATUS, FPA/AUX temp, part number, and enable TLinear/VSYNC */
bool          flir_drv_refresh_cci(flir_drv_t *drv);

/* Trigger FLIR Lepton Flat-Field Correction (FFC) via STM32 I2C1 CCI */
bool          flir_drv_run_ffc(flir_drv_t *drv);

/* Capture one verified thermal frame (SPI3 Burst VoSPI + I2C1 CCI telemetry) */
omni_status_t flir_drv_capture_frame(flir_drv_t *drv,
                                     flir_capture_mode_t mode,
                                     flir_frame_result_t *out);

/* Official FLIR VoSPI CRC-16/XMODEM helper (exposed for diagnostics/testing) */
uint16_t      flir_drv_vospi_crc16(const uint8_t pkt[FLIR_DRV_VOSPI_PKT_LEN]);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_FLIR_SPI_I2C_DRIVER_H */
