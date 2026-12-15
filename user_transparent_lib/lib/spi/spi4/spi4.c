#include "spi4.h"
#include <string.h>

omni_status_t omni_spi4_open(omni_spi4_t *spi, omni_device_t *dev,
                             omni_spi_mode_t mode, uint32_t clock_hz)
{
    if (!spi || !dev) return OMNI_ERR_INVALID_ARG;
    memset(spi, 0, sizeof(*spi));
    spi->dev            = dev;
    spi->cfg.mode       = mode;
    spi->cfg.clock_hz   = (clock_hz > 0U) ? clock_hz : 1000000U;
    spi->cfg.timeout_ms = 500U;
    return omni_spi4_set_config(spi, &spi->cfg);
}

omni_status_t omni_spi4_set_config(omni_spi4_t *spi, const omni_spi_config_t *cfg)
{
    if (!spi || !spi->dev || !cfg) return OMNI_ERR_INVALID_ARG;
    uint8_t div = 0;
    omni_status_t st = omni_spi_bus_configure(spi->dev, OMNI_SPI4_FW_BUS, cfg, &div);
    if (st == OMNI_OK) {
        spi->cfg = *cfg;
        spi->actual_clock_hz = OMNI_SPI4_PCLK_HZ >> (div + 1U);
    }
    return st;
}

omni_status_t omni_spi4_xfer(omni_spi4_t *spi, const uint8_t *tx_buf, uint8_t *rx_buf, size_t len)
{
    if (!spi || !spi->dev) return OMNI_ERR_INVALID_ARG;
    return omni_spi_bus_xfer(spi->dev, OMNI_SPI4_FW_BUS, &spi->cfg, tx_buf, rx_buf, len);
}

omni_status_t omni_spi4_write(omni_spi4_t *spi, const uint8_t *tx_buf, size_t len)
{
    if (!spi || !spi->dev) return OMNI_ERR_INVALID_ARG;
    return omni_spi_bus_write(spi->dev, OMNI_SPI4_FW_BUS, &spi->cfg, tx_buf, len);
}

omni_status_t omni_spi4_read(omni_spi4_t *spi, uint8_t *rx_buf, size_t len)
{
    if (!spi || !spi->dev) return OMNI_ERR_INVALID_ARG;
    return omni_spi_bus_read(spi->dev, OMNI_SPI4_FW_BUS, &spi->cfg, rx_buf, len);
}

omni_status_t omni_spi4_write_read(omni_spi4_t *spi,
                                   const uint8_t *tx_buf, size_t tx_len,
                                   uint8_t *rx_buf, size_t rx_len)
{
    if (!spi || !spi->dev) return OMNI_ERR_INVALID_ARG;
    return omni_spi_bus_write_read(spi->dev, OMNI_SPI4_FW_BUS, &spi->cfg,
                                   tx_buf, tx_len, rx_buf, rx_len);
}

omni_status_t omni_spi4_burst_capture(omni_spi4_t *spi,
                                      const omni_spi_burst_cfg_t *burst_cfg,
                                      omni_spi_burst_info_t *out_info,
                                      uint16_t flags,
                                      uint32_t *out_timestamp)
{
    if (!spi || !spi->dev) return OMNI_ERR_INVALID_ARG;
    return omni_spi_bus_burst_capture(spi->dev, OMNI_SPI4_FW_BUS, &spi->cfg,
                                      burst_cfg, out_info, flags, out_timestamp);
}

omni_status_t omni_spi4_burst_read(omni_spi4_t *spi, uint32_t offset,
                                   uint8_t *rx_buf, uint16_t len,
                                   uint32_t *out_timestamp)
{
    if (!spi || !spi->dev) return OMNI_ERR_INVALID_ARG;
    return omni_spi_bus_burst_read(spi->dev, OMNI_SPI4_FW_BUS, &spi->cfg,
                                   offset, rx_buf, len, out_timestamp);
}

omni_status_t omni_spi4_burst_read_all(omni_spi4_t *spi, uint32_t total_bytes,
                                       uint8_t *rx_buf, uint16_t chunk_size)
{
    if (!spi || !spi->dev) return OMNI_ERR_INVALID_ARG;
    return omni_spi_bus_burst_read_all(spi->dev, OMNI_SPI4_FW_BUS, &spi->cfg,
                                       total_bytes, rx_buf, chunk_size);
}
