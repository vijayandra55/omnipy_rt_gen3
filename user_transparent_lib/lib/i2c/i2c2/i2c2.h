#ifndef OMNI_I2C2_H
#define OMNI_I2C2_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — STM32F429 Hardware I2C2 (Connectors K4 / J7)
 *
 * Pins: PB10 (I2C2_SCL), PB11 (I2C2_SDA) — Open-Drain with internal pull-ups.
 * Note: Firmware automatically keeps shorted PCB pins PB12/PB13 in analog high-Z.
 * ============================================================================
 */

#include "../i2c_common.h"

#ifdef __cplusplus
extern "C" {
#endif

omni_status_t omni_i2c2_open(omni_device_t *dev, uint32_t clock_hz, bool addr_10bit);
omni_status_t omni_i2c2_scan(omni_device_t *dev, uint8_t *out_addrs, size_t max_addrs, size_t *out_count);
omni_status_t omni_i2c2_probe(omni_device_t *dev, uint8_t addr7, bool *out_present);
omni_status_t omni_i2c2_write(omni_device_t *dev, uint8_t addr7, const uint8_t *data, size_t len);
omni_status_t omni_i2c2_read(omni_device_t *dev, uint8_t addr7, uint8_t *buf, size_t len);
omni_status_t omni_i2c2_write_read(omni_device_t *dev, uint8_t addr7,
                                   const uint8_t *tx_data, size_t tx_len,
                                   uint8_t *rx_buf, size_t rx_len);
omni_status_t omni_i2c2_read_reg8(omni_device_t *dev, uint8_t addr7, uint8_t reg, uint8_t *out_val);
omni_status_t omni_i2c2_write_reg8(omni_device_t *dev, uint8_t addr7, uint8_t reg, uint8_t val);
omni_status_t omni_i2c2_read_reg16_be(omni_device_t *dev, uint8_t addr7, uint16_t reg, uint16_t *out_val);
omni_status_t omni_i2c2_write_reg16_be(omni_device_t *dev, uint8_t addr7, uint16_t reg, uint16_t val);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_I2C2_H */
