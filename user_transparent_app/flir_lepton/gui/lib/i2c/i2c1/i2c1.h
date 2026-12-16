#ifndef OMNI_I2C1_H
#define OMNI_I2C1_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — STM32F429 Hardware I2C1 (MOD1 / J10 / J11)
 *
 * Pins: PB6 (I2C1_SCL), PB7 (I2C1_SDA) — Open-Drain with internal pull-ups.
 * Typical Devices: FLIR Lepton CCI (0x2A), MLX90640 (0x33), MPU-9250 (0x68), LCD1602 (0x27)
 * ============================================================================
 */

#include "../i2c_common.h"

#ifdef __cplusplus
extern "C" {
#endif

omni_status_t omni_i2c1_open(omni_device_t *dev, uint32_t clock_hz, bool addr_10bit);
omni_status_t omni_i2c1_scan(omni_device_t *dev, uint8_t *out_addrs, size_t max_addrs, size_t *out_count);
omni_status_t omni_i2c1_probe(omni_device_t *dev, uint8_t addr7, bool *out_present);
omni_status_t omni_i2c1_write(omni_device_t *dev, uint8_t addr7, const uint8_t *data, size_t len);
omni_status_t omni_i2c1_read(omni_device_t *dev, uint8_t addr7, uint8_t *buf, size_t len);
omni_status_t omni_i2c1_write_read(omni_device_t *dev, uint8_t addr7,
                                   const uint8_t *tx_data, size_t tx_len,
                                   uint8_t *rx_buf, size_t rx_len);
omni_status_t omni_i2c1_read_reg8(omni_device_t *dev, uint8_t addr7, uint8_t reg, uint8_t *out_val);
omni_status_t omni_i2c1_write_reg8(omni_device_t *dev, uint8_t addr7, uint8_t reg, uint8_t val);
omni_status_t omni_i2c1_read_reg16_be(omni_device_t *dev, uint8_t addr7, uint16_t reg, uint16_t *out_val);
omni_status_t omni_i2c1_write_reg16_be(omni_device_t *dev, uint8_t addr7, uint16_t reg, uint16_t val);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_I2C1_H */
