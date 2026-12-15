#include "flir_spi_i2c_driver.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* FLIR Lepton CCI Register & Command IDs (I2C1 @ 0x2A) */
#define CCI_REG_STATUS    0x0002U
#define CCI_REG_CMD_ID    0x0004U
#define CCI_REG_DATA_LEN  0x0006U
#define CCI_REG_DATA_0    0x0008U

#define CID_SYS_PING_RUN  0x0202U
#define CID_SYS_AUX_TEMP  0x0210U
#define CID_SYS_FPA_TEMP  0x0214U
#define CID_SYS_FFC_RUN   0x0242U

static bool cci_wait_ready(omni_device_t *dev)
{
    for (int i = 0; i < 16; i++) {
        uint16_t status = 0;
        if (omni_i2c1_read_reg16_be(dev, FLIR_DRV_I2C_ADDR, CCI_REG_STATUS, &status) != OMNI_OK) {
            return false;
        }
        if ((status & 0x0001U) == 0U) {
            return true;
        }
        omni_sleep_ms(5U);
    }
    return false;
}

static bool cci_get_u16(omni_device_t *dev, uint16_t cmd_id, uint16_t *out_val)
{
    if (!cci_wait_ready(dev)) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_DRV_I2C_ADDR, CCI_REG_DATA_LEN, 1U) != OMNI_OK) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_DRV_I2C_ADDR, CCI_REG_CMD_ID, cmd_id) != OMNI_OK) return false;
    if (!cci_wait_ready(dev)) return false;
    return omni_i2c1_read_reg16_be(dev, FLIR_DRV_I2C_ADDR, CCI_REG_DATA_0, out_val) == OMNI_OK;
}

static bool cci_run_cmd(omni_device_t *dev, uint16_t cmd_id)
{
    if (!cci_wait_ready(dev)) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_DRV_I2C_ADDR, CCI_REG_CMD_ID, cmd_id) != OMNI_OK) return false;
    return cci_wait_ready(dev);
}

uint16_t flir_drv_vospi_crc16(const uint8_t pkt[FLIR_DRV_VOSPI_PKT_LEN])
{
    uint16_t crc = 0;
    for (size_t i = 0; i < FLIR_DRV_VOSPI_PKT_LEN; i++) {
        uint8_t b = pkt[i];
        if (i == 0U) {
            b &= 0x0FU; /* Mask out top 4 reserved/TTT bits per FLIR VoSPI spec */
        } else if (i == 2U || i == 3U) {
            b = 0U;     /* Zero CRC field itself */
        }
        crc ^= (uint16_t)((uint16_t)b << 8);
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static bool convert_raw_to_celsius(const uint16_t pixels[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT],
                                   float fpa_c,
                                   float out_c[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT])
{
    uint16_t mn = pixels[0];
    uint16_t mx = pixels[0];
    for (size_t i = 1; i < OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT; i++) {
        if (pixels[i] < mn) mn = pixels[i];
        if (pixels[i] > mx) mx = pixels[i];
    }

    bool radiometric = (mn >= 20000U && mx <= 45000U);
    for (size_t i = 0; i < OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT; i++) {
        out_c[i] = radiometric
                   ? ((float)pixels[i] * 0.01f - 273.15f)
                   : (fpa_c + ((float)pixels[i] - 8192.0f) * 0.025f);
    }
    return radiometric;
}

static size_t read_vospi_frame_spi3(flir_drv_t *drv,
                                    uint16_t rows_out[OMNI_FLIR_HEIGHT][OMNI_FLIR_WIDTH],
                                    bool row_seen[OMNI_FLIR_HEIGHT],
                                    int max_reads,
                                    uint32_t *out_crc_errs,
                                    uint32_t *out_discards)
{
    memset(row_seen, 0, sizeof(bool) * OMNI_FLIR_HEIGHT);
    uint32_t crc_errs = 0;
    uint32_t discards = 0;
    size_t   valid_rows = 0;

    if (drv->needs_vospi_resync) {
        /* Official FLIR Lepton VoSPI resync: keep ~CS HIGH for > 185 ms */
        omni_sleep_ms(195U);
        drv->needs_vospi_resync = false;
    }

    uint8_t raw[FLIR_DRV_VOSPI_PER_READ * FLIR_DRV_VOSPI_PKT_LEN];
    for (int r = 0; r < max_reads && valid_rows < OMNI_FLIR_HEIGHT; r++) {
        if (omni_spi3_read(&drv->spi3, raw, sizeof(raw)) != OMNI_OK) {
            drv->needs_vospi_resync = true;
            break;
        }
        for (size_t k = 0; k < FLIR_DRV_VOSPI_PER_READ; k++) {
            const uint8_t *pkt = raw + k * FLIR_DRV_VOSPI_PKT_LEN;
            uint16_t hdr    = (uint16_t)(((uint16_t)pkt[0] << 8) | pkt[1]);
            uint16_t rx_crc = (uint16_t)(((uint16_t)pkt[2] << 8) | pkt[3]);

            /* Discard packet: xFxx */
            if ((hdr & 0x0F00U) == 0x0F00U) {
                discards++;
                continue;
            }

            uint16_t pnum = hdr & 0x0FFFU;
            if (pnum < OMNI_FLIR_HEIGHT) {
                if (flir_drv_vospi_crc16(pkt) != rx_crc) {
                    crc_errs++;
                    continue;
                }
                if (!row_seen[pnum]) {
                    row_seen[pnum] = true;
                    valid_rows++;
                }
                for (size_t x = 0; x < OMNI_FLIR_WIDTH; x++) {
                    rows_out[pnum][x] = (uint16_t)(((uint16_t)pkt[4U + 2U * x] << 8) |
                                                    pkt[5U + 2U * x]);
                }
            }
        }
    }

    if (valid_rows == 0U && crc_errs > 0U) {
        drv->needs_vospi_resync = true;
    }
    if (out_crc_errs) *out_crc_errs = crc_errs;
    if (out_discards) *out_discards = discards;
    return valid_rows;
}

static void fill_frame_from_rows(const uint16_t rows[OMNI_FLIR_HEIGHT][OMNI_FLIR_WIDTH],
                                 const bool seen[OMNI_FLIR_HEIGHT],
                                 uint16_t out_pixels[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT])
{
    for (size_t y = 0; y < OMNI_FLIR_HEIGHT; y++) {
        size_t src_y = y;
        if (!seen[src_y]) {
            /* Nearest captured row so partial SPI3 captures render smoothly */
            size_t best = OMNI_FLIR_HEIGHT;
            size_t best_dist = OMNI_FLIR_HEIGHT + 1U;
            for (size_t ry = 0; ry < OMNI_FLIR_HEIGHT; ry++) {
                if (!seen[ry]) continue;
                size_t d = (ry > y) ? (ry - y) : (y - ry);
                if (d < best_dist) {
                    best_dist = d;
                    best = ry;
                }
            }
            src_y = best;
        }
        for (size_t x = 0; x < OMNI_FLIR_WIDTH; x++) {
            out_pixels[y * OMNI_FLIR_WIDTH + x] =
                (src_y < OMNI_FLIR_HEIGHT) ? rows[src_y][x] : 30000U;
        }
    }
}

omni_status_t flir_drv_scan_i2c1(flir_drv_t *drv)
{
    if (!drv || !drv->dev) return OMNI_ERR_INVALID_ARG;
    drv->i2c_addr_count = 0;
    return omni_i2c1_scan(drv->dev, drv->i2c_addrs, sizeof(drv->i2c_addrs), &drv->i2c_addr_count);
}

bool flir_drv_refresh_cci(flir_drv_t *drv)
{
    if (!drv || !drv->dev || !drv->i2c1_ready) return false;

    uint16_t status = 0;
    if (omni_i2c1_read_reg16_be(drv->dev, FLIR_DRV_I2C_ADDR, CCI_REG_STATUS, &status) != OMNI_OK) {
        drv->cci_online = false;
        return false;
    }

    drv->cci_online = true;
    drv->cci_status = status;

    uint16_t fpa_dk = 0;
    if (cci_get_u16(drv->dev, CID_SYS_FPA_TEMP, &fpa_dk) && fpa_dk >= 20000U) {
        drv->fpa_temp_c = (float)fpa_dk * 0.01f - 273.15f;
    }

    uint16_t aux_dk = 0;
    if (cci_get_u16(drv->dev, CID_SYS_AUX_TEMP, &aux_dk) && aux_dk >= 20000U) {
        drv->aux_temp_c = (float)aux_dk * 0.01f - 273.15f;
    }
    return true;
}

bool flir_drv_run_ffc(flir_drv_t *drv)
{
    if (!drv || !drv->dev || !drv->i2c1_ready) return false;
    bool ok = cci_run_cmd(drv->dev, CID_SYS_FFC_RUN);
    if (ok) {
        drv->needs_vospi_resync = true;
        flir_drv_refresh_cci(drv);
    }
    return ok;
}

omni_status_t flir_drv_set_spi_clock(flir_drv_t *drv, uint32_t spi_clock_hz)
{
    if (!drv || !drv->dev) return OMNI_ERR_INVALID_ARG;
    if (spi_clock_hz == 0U) spi_clock_hz = 5250000U;
    omni_status_t st = omni_spi3_open(&drv->spi3, drv->dev, OMNI_SPI_MODE_3, spi_clock_hz);
    drv->spi3_ready = (st == OMNI_OK);
    drv->needs_vospi_resync = true;
    return st;
}

omni_status_t flir_drv_init(flir_drv_t *drv, omni_device_t *dev, uint32_t spi_clock_hz)
{
    if (!drv || !dev) return OMNI_ERR_INVALID_ARG;
    memset(drv, 0, sizeof(*drv));
    drv->dev = dev;
    drv->fpa_temp_c = 30.0f;
    drv->aux_temp_c = 28.0f;
    drv->needs_vospi_resync = true;

    /* 1. Initialize STM32 I2C1 (PB6/PB7 @ 400 kHz) and probe FLIR CCI (0x2A) */
    omni_status_t st_i2c = omni_i2c1_open(dev, 400000U, false);
    drv->i2c1_ready = (st_i2c == OMNI_OK);
    if (drv->i2c1_ready) {
        (void)flir_drv_scan_i2c1(drv);
        (void)flir_drv_refresh_cci(drv);
    }

    /* 2. Initialize STM32 SPI3 (PB3/PB4/PB5/PA15, Mode 3: CPOL=1, CPHA=1) */
    omni_status_t st_spi = flir_drv_set_spi_clock(drv, spi_clock_hz);

    if (!drv->i2c1_ready && !drv->spi3_ready) {
        return (st_spi != OMNI_OK) ? st_spi : st_i2c;
    }
    return OMNI_OK;
}

omni_status_t flir_drv_capture_frame(flir_drv_t *drv,
                                     flir_capture_mode_t mode,
                                     flir_frame_result_t *out)
{
    if (!drv || !drv->dev || !out) return OMNI_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    out->actual_spi_hz = drv->spi3_ready ? drv->spi3.actual_clock_hz : 0U;

    /* Refresh I2C1 CCI telemetry every 15 frames (or first frame) to keep FPS high */
    if (drv->i2c1_ready && (drv->frame_counter == 0U || (drv->frame_counter % 15U) == 0U)) {
        (void)flir_drv_refresh_cci(drv);
    }
    out->cci_online = drv->cci_online;
    out->fpa_temp_c = drv->fpa_temp_c;
    out->aux_temp_c = drv->aux_temp_c;

    bool have_frame = false;
    size_t spi_got_now = 0U;

    /* Path A: Direct STM32 SPI3 VoSPI packet capture */
    if (drv->spi3_ready && (mode == FLIR_CAPTURE_AUTO || mode == FLIR_CAPTURE_SPI3_ONLY)) {
        uint16_t spi_rows[OMNI_FLIR_HEIGHT][OMNI_FLIR_WIDTH];
        bool     seen[OMNI_FLIR_HEIGHT];
        int      max_reads = (mode == FLIR_CAPTURE_SPI3_ONLY) ? 24 : 16;

        size_t got = read_vospi_frame_spi3(drv, spi_rows, seen, max_reads,
                                           &out->vospi_crc_errs, &out->vospi_discards);
        spi_got_now = got;
        out->vospi_rows = got;

        /* Merge any CRC-verified rows into persistent frame accumulator */
        if (got > 0U) {
            for (size_t y = 0; y < OMNI_FLIR_HEIGHT; y++) {
                if (seen[y]) {
                    memcpy(drv->accum_rows[y], spi_rows[y], sizeof(spi_rows[y]));
                    if (!drv->accum_seen[y]) {
                        drv->accum_seen[y] = true;
                        drv->accum_count++;
                    }
                }
            }
        }

        if (got == OMNI_FLIR_HEIGHT || (mode == FLIR_CAPTURE_SPI3_ONLY && drv->accum_count > 0U)) {
            if (got == OMNI_FLIR_HEIGHT) {
                fill_frame_from_rows(spi_rows, seen, out->raw_pixels);
            } else {
                fill_frame_from_rows(drv->accum_rows, drv->accum_seen, out->raw_pixels);
            }
            drv->frame_counter++;
            out->frame_seq     = drv->frame_counter;
            out->used_spi3_raw = true;
            out->vospi_rows    = (got == OMNI_FLIR_HEIGHT) ? got : drv->accum_count;
            snprintf(out->source_label, sizeof(out->source_label),
                     "SPI3 VoSPI (%zu/%u rows)",
                     out->vospi_rows, (unsigned)OMNI_FLIR_HEIGHT);
            have_frame = true;
        } else if (mode == FLIR_CAPTURE_SPI3_ONLY) {
            return OMNI_ERR_TIMEOUT;
        }
    }

    /* Path B: Firmware 10-chunk frame pull (Auto fallback or explicit FW mode) */
    if (!have_frame) {
        bool try_fw = (mode == FLIR_CAPTURE_FW_FRAME) || (drv->fw_pull_backoff == 0U);
        omni_status_t st = OMNI_ERR_TIMEOUT;

        if (try_fw) {
            omni_flir_frame_meta_t meta;
            memset(&meta, 0, sizeof(meta));
            st = omni_flir_pull_frame(drv->dev, out->raw_pixels, &meta);
            if (st == OMNI_OK) {
                drv->fw_pull_backoff = 0U;
                drv->frame_counter++;
                out->frame_seq = (meta.frame_seq != 0U) ? meta.frame_seq : drv->frame_counter;
                if (!isnan(meta.fpa_temp_c)) {
                    drv->fpa_temp_c = meta.fpa_temp_c;
                    out->fpa_temp_c = meta.fpa_temp_c;
                }
                out->used_spi3_raw = false;
                snprintf(out->source_label, sizeof(out->source_label),
                         "%s", meta.vospi_live ? "FW Live VoSPI" : "FW / Emulator Frame");
                have_frame = true;
            } else if (mode == FLIR_CAPTURE_AUTO) {
                /* Avoid stalling every frame on boards where op=7 is unavailable */
                drv->fw_pull_backoff = 20U;
            }
        } else if (drv->fw_pull_backoff > 0U) {
            drv->fw_pull_backoff--;
        }

        /* If FW chunk pull failed in Auto mode, render accumulated live SPI3 VoSPI rows */
        if (!have_frame && mode == FLIR_CAPTURE_AUTO && drv->accum_count > 0U) {
            fill_frame_from_rows(drv->accum_rows, drv->accum_seen, out->raw_pixels);
            drv->frame_counter++;
            out->frame_seq     = drv->frame_counter;
            out->used_spi3_raw = true;
            out->vospi_rows    = drv->accum_count;
            snprintf(out->source_label, sizeof(out->source_label),
                     "SPI3 VoSPI (live %zu+%zu/%u rows)",
                     spi_got_now, drv->accum_count, (unsigned)OMNI_FLIR_HEIGHT);
            have_frame = true;
        }

        if (!have_frame) {
            return st;
        }
    }

    out->radiometric = convert_raw_to_celsius(out->raw_pixels, out->fpa_temp_c, out->temps_c);
    return OMNI_OK;
}
