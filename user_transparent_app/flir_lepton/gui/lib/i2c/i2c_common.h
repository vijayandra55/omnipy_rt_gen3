#ifndef OMNI_I2C_COMMON_H
#define OMNI_I2C_COMMON_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — I2C Common Definitions
 *
 * Exposed Hardware I2C Buses on STM32F429VIT6 (wifi_omnipy_v105C):
 *   - I2C1 (lib/i2c/i2c1/i2c1.h): PB6 SCL, PB7 SDA (MOD1 / J10 / J11)
 *       Typical devices: FLIR Lepton CCI (0x2A), MLX90640 (0x33), MPU-9250 (0x68), LCD1602 (0x27)
 *   - I2C2 (lib/i2c/i2c2/i2c2.h): PB10 SCL, PB11 SDA (K4 / J7)
 *       Note: Firmware forces shorted PCB pads PB12/PB13 high-Z automatically.
 *
 * Transfer Size Limits (Z-Protocol BIG_PKT = 1280 B / 1264 B max payload):
 *   - Wire struct : 24 B header + 1024 B data = 1048 B total.
 *   - Maximum per call: OMNI_I2C_MAX_TRANSFER_BYTES (1024 bytes) for write,
 *     read, and write_read (tx_len <= 1024 and rx_len <= 1024).
 *   - Transfers > 1024 B return OMNI_ERR_INVALID_ARG rather than auto-chunking,
 *     because splitting an I2C transfer injects extra STOP/START conditions.
 *     For larger memories/sensors (e.g., EEPROM or MLX90640), issue multiple
 *     register-addressed calls of <= 1024 B (typically 64..256 B per chunk).
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Maximum bytes in a single atomic I2C write, read, or write_read transaction */
#define OMNI_I2C_MAX_TRANSFER_BYTES OMNI_WIRE_I2C_MAX_DATA /* 1024 bytes */

typedef struct {
    uint32_t clock_hz;    /* 100000 (Standard) or 400000 (Fast Mode) */
    bool     addr_10bit;  /* false = 7-bit addressing (default), true = 10-bit */
    uint16_t timeout_ms;  /* Operation timeout in ms (default 500 ms) */
} omni_i2c_config_t;

/* Shared Z-Protocol I2C bus engine (bus = 1 for I2C1, 2 for I2C2) */
omni_status_t omni_i2c_bus_configure(omni_device_t *dev, uint8_t bus, const omni_i2c_config_t *cfg);
omni_status_t omni_i2c_bus_scan(omni_device_t *dev, uint8_t bus,
                                uint8_t *out_addrs, size_t max_addrs, size_t *out_count);
omni_status_t omni_i2c_bus_probe(omni_device_t *dev, uint8_t bus, uint16_t addr, bool addr_10bit, bool *out_present);
omni_status_t omni_i2c_bus_write(omni_device_t *dev, uint8_t bus, uint16_t addr, bool addr_10bit,
                                 const uint8_t *data, size_t len, uint16_t timeout_ms);
omni_status_t omni_i2c_bus_read(omni_device_t *dev, uint8_t bus, uint16_t addr, bool addr_10bit,
                                uint8_t *buf, size_t len, uint16_t timeout_ms);
omni_status_t omni_i2c_bus_write_read(omni_device_t *dev, uint8_t bus, uint16_t addr, bool addr_10bit,
                                      const uint8_t *tx_data, size_t tx_len,
                                      uint8_t *rx_buf, size_t rx_len, uint16_t timeout_ms);

/* Register convenience helpers (8-bit and 16-bit big-endian register addresses) */
omni_status_t omni_i2c_bus_read_reg8(omni_device_t *dev, uint8_t bus, uint8_t addr, uint8_t reg, uint8_t *out_val);
omni_status_t omni_i2c_bus_write_reg8(omni_device_t *dev, uint8_t bus, uint8_t addr, uint8_t reg, uint8_t val);
omni_status_t omni_i2c_bus_read_reg16_be(omni_device_t *dev, uint8_t bus, uint8_t addr, uint16_t reg, uint16_t *out_val);
omni_status_t omni_i2c_bus_write_reg16_be(omni_device_t *dev, uint8_t bus, uint8_t addr, uint16_t reg, uint16_t val);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_I2C_COMMON_H */
