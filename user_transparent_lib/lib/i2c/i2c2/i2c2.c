#include "i2c2.h"

omni_status_t omni_i2c2_open(omni_device_t *dev, uint32_t clock_hz, bool addr_10bit)
{
    omni_i2c_config_t cfg = { clock_hz ? clock_hz : 400000U, addr_10bit, 500U };
    return omni_i2c_bus_configure(dev, 2U, &cfg);
}

omni_status_t omni_i2c2_scan(omni_device_t *dev, uint8_t *out_addrs, size_t max_addrs, size_t *out_count)
{
    return omni_i2c_bus_scan(dev, 2U, out_addrs, max_addrs, out_count);
}

omni_status_t omni_i2c2_probe(omni_device_t *dev, uint8_t addr7, bool *out_present)
{
    return omni_i2c_bus_probe(dev, 2U, addr7, false, out_present);
}

omni_status_t omni_i2c2_write(omni_device_t *dev, uint8_t addr7, const uint8_t *data, size_t len)
{
    return omni_i2c_bus_write(dev, 2U, addr7, false, data, len, 500U);
}

omni_status_t omni_i2c2_read(omni_device_t *dev, uint8_t addr7, uint8_t *buf, size_t len)
{
    return omni_i2c_bus_read(dev, 2U, addr7, false, buf, len, 500U);
}

omni_status_t omni_i2c2_write_read(omni_device_t *dev, uint8_t addr7,
                                   const uint8_t *tx_data, size_t tx_len,
                                   uint8_t *rx_buf, size_t rx_len)
{
    return omni_i2c_bus_write_read(dev, 2U, addr7, false, tx_data, tx_len, rx_buf, rx_len, 500U);
}

omni_status_t omni_i2c2_read_reg8(omni_device_t *dev, uint8_t addr7, uint8_t reg, uint8_t *out_val)
{
    return omni_i2c_bus_read_reg8(dev, 2U, addr7, reg, out_val);
}

omni_status_t omni_i2c2_write_reg8(omni_device_t *dev, uint8_t addr7, uint8_t reg, uint8_t val)
{
    return omni_i2c_bus_write_reg8(dev, 2U, addr7, reg, val);
}

omni_status_t omni_i2c2_read_reg16_be(omni_device_t *dev, uint8_t addr7, uint16_t reg, uint16_t *out_val)
{
    return omni_i2c_bus_read_reg16_be(dev, 2U, addr7, reg, out_val);
}

omni_status_t omni_i2c2_write_reg16_be(omni_device_t *dev, uint8_t addr7, uint16_t reg, uint16_t val)
{
    return omni_i2c_bus_write_reg16_be(dev, 2U, addr7, reg, val);
}
