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
#define CID_OEM_PART_NUM  0x481CU
#define CID_OEM_GPIO_SET  0x4855U
#define CID_RAD_TLINEAR   0x4EC1U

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

static bool cci_get_words(omni_device_t *dev, uint16_t cmd_id, uint16_t *out_words, uint16_t num_words)
{
    if (!out_words || num_words == 0U || num_words > 16U) return false;
    if (!cci_wait_ready(dev)) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_DRV_I2C_ADDR, CCI_REG_DATA_LEN, num_words) != OMNI_OK) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_DRV_I2C_ADDR, CCI_REG_CMD_ID, cmd_id) != OMNI_OK) return false;
    if (!cci_wait_ready(dev)) return false;

    uint8_t reg_buf[2] = {
        (uint8_t)((CCI_REG_DATA_0 >> 8) & 0xFFU),
        (uint8_t)(CCI_REG_DATA_0 & 0xFFU)
    };
    uint8_t rx_buf[32];
    memset(rx_buf, 0, sizeof(rx_buf));
    if (omni_i2c1_write_read(dev, FLIR_DRV_I2C_ADDR, reg_buf, 2U, rx_buf, (size_t)num_words * 2U) != OMNI_OK) {
        return false;
    }
    for (uint16_t i = 0; i < num_words; i++) {
        out_words[i] = (uint16_t)(((uint16_t)rx_buf[i * 2U] << 8) | rx_buf[i * 2U + 1U]);
    }
    return true;
}

static bool cci_set_words(omni_device_t *dev, uint16_t cmd_id, const uint16_t *words, uint16_t num_words)
{
    if (!words || num_words == 0U || num_words > 16U) return false;
    if (!cci_wait_ready(dev)) return false;

    uint8_t tx_buf[2 + 32];
    tx_buf[0] = (uint8_t)((CCI_REG_DATA_0 >> 8) & 0xFFU);
    tx_buf[1] = (uint8_t)(CCI_REG_DATA_0 & 0xFFU);
    for (uint16_t i = 0; i < num_words; i++) {
        tx_buf[2U + i * 2U]      = (uint8_t)((words[i] >> 8) & 0xFFU);
        tx_buf[2U + i * 2U + 1U] = (uint8_t)(words[i] & 0xFFU);
    }
    if (omni_i2c1_write(dev, FLIR_DRV_I2C_ADDR, tx_buf, (size_t)(2U + num_words * 2U)) != OMNI_OK) {
        return false;
    }
    if (omni_i2c1_write_reg16_be(dev, FLIR_DRV_I2C_ADDR, CCI_REG_DATA_LEN, num_words) != OMNI_OK) {
        return false;
    }
    if (omni_i2c1_write_reg16_be(dev, FLIR_DRV_I2C_ADDR, CCI_REG_CMD_ID, cmd_id) != OMNI_OK) {
        return false;
    }
    return cci_wait_ready(dev);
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

static bool convert_raw_to_celsius(const uint16_t *pixels,
                                   size_t count,
                                   float fpa_c,
                                   float *out_c)
{
    if (!pixels || !out_c || count == 0U) return false;

    uint16_t mn = pixels[0];
    uint16_t mx = pixels[0];
    for (size_t i = 1; i < count; i++) {
        if (pixels[i] < mn) mn = pixels[i];
        if (pixels[i] > mx) mx = pixels[i];
    }

    /* Matches openlib/FlirLepton radiometric centi-Kelvin detection */
    bool radiometric = (mn >= 16384U && mx <= 50000U);
    for (size_t i = 0; i < count; i++) {
        out_c[i] = radiometric
                   ? ((float)pixels[i] * 0.01f - 273.15f)
                   : (fpa_c + ((float)pixels[i] - 8192.0f) * 0.025f);
    }
    return radiometric;
}

static bool verify_vospi_segment(const uint8_t raw_seg[FLIR_DRV_VOSPI_SEG_BYTES],
                                 uint8_t *out_ttt,
                                 bool *out_non_zero_other_ttt,
                                 uint32_t *out_crc_errs,
                                 uint32_t *out_seq_errs)
{
    *out_ttt = 0U;
    *out_non_zero_other_ttt = false;
    uint32_t crc_errs = 0U;
    uint32_t seq_errs = 0U;

    for (uint16_t i = 0; i < FLIR_DRV_VOSPI_SEG_PKTS; i++) {
        const uint8_t *pkt = raw_seg + (size_t)i * FLIR_DRV_VOSPI_PKT_LEN;

        /* Reject all-0x00 or all-0xFF floating/unconnected bus packets */
        bool all_zero = true;
        bool all_ff   = true;
        for (int b = 0; b < 12; b++) {
            if (pkt[b] != 0x00U) all_zero = false;
            if (pkt[b] != 0xFFU) all_ff   = false;
        }
        if (all_zero || all_ff) {
            seq_errs++;
            if (out_crc_errs) *out_crc_errs += crc_errs;
            if (out_seq_errs) *out_seq_errs += seq_errs;
            return false;
        }

        if ((pkt[0] & 0x0FU) == 0x0FU || pkt[1] != (uint8_t)i) {
            seq_errs++;
            if (out_crc_errs) *out_crc_errs += crc_errs;
            if (out_seq_errs) *out_seq_errs += seq_errs;
            return false;
        }

        uint16_t rx_crc   = (uint16_t)(((uint16_t)pkt[2] << 8) | pkt[3]);
        uint16_t calc_crc = flir_drv_vospi_crc16(pkt);
        if (rx_crc != calc_crc) {
            crc_errs++;
            if (out_crc_errs) *out_crc_errs += crc_errs;
            if (out_seq_errs) *out_seq_errs += seq_errs;
            return false;
        }

        uint8_t pkt_ttt = (uint8_t)((pkt[0] >> 4) & 0x07U);
        if (i == 20U) {
            *out_ttt = pkt_ttt;
        } else if (pkt_ttt != 0U) {
            /* Lepton 3.x only sets TTT != 0 on packet 20 */
            *out_non_zero_other_ttt = true;
        }
    }
    return true;
}

static bool capture_vospi_segment_burst(flir_drv_t *drv,
                                        uint8_t raw_seg[FLIR_DRV_VOSPI_SEG_BYTES],
                                        uint8_t *out_ttt,
                                        bool *out_non_zero_other_ttt,
                                        uint32_t *out_crc_errs,
                                        uint32_t *out_discards,
                                        bool do_resync,
                                        omni_status_t *out_status)
{
    uint16_t pre_delay_ms = do_resync ? 210U : 0U;
    uint64_t now_ms = omni_monotonic_ms();
    if (!do_resync && drv->have_last_burst && now_ms >= drv->last_burst_end_ms) {
        uint64_t elapsed = now_ms - drv->last_burst_end_ms;
        /* Avoid FLIR VoSPI ~CS-HIGH dead-zone (25..205 ms) */
        if (elapsed >= 25ULL && elapsed < 210ULL) {
            pre_delay_ms = (uint16_t)(210ULL - elapsed);
        }
    }

    omni_spi_burst_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.total_bytes    = FLIR_DRV_VOSPI_SEG_BYTES; /* 60 * 164 = 9,840 B */
    cfg.record_size    = FLIR_DRV_VOSPI_PKT_LEN;   /* 164 B framed VoSPI packets */
    cfg.pre_cs_high_ms = pre_delay_ms;
    cfg.max_skip       = 1500U;
    cfg.match_offset   = 0U;
    /* Start-of-frame trigger: (rec[0] & 0x0F) == 0x00 && rec[1] == 0x00 (Packet #0) */
    cfg.start_len      = 2U;
    cfg.start_mask[0]  = 0x0FU;
    cfg.start_mask[1]  = 0xFFU;
    cfg.start_val[0]   = 0x00U;
    cfg.start_val[1]   = 0x00U;
    /* Discard-packet filter: skip records where (rec[0] & 0x0F) == 0x0F */
    cfg.skip_len       = 1U;
    cfg.skip_mask[0]   = 0x0FU;
    cfg.skip_val[0]    = 0x0FU;
    cfg.flags          = OMNI_SPI_BURST_FLAG_RETRIGGER | OMNI_SPI_BURST_FLAG_SKIP_IDLE_BUS;

    uint16_t saved_to = drv->spi3.cfg.timeout_ms;
    drv->spi3.cfg.timeout_ms = 600U;

    omni_spi_burst_info_t binfo;
    uint32_t ts = 0U;
    omni_status_t st = omni_spi3_burst_capture(&drv->spi3, &cfg, &binfo, 0U, &ts);
    drv->last_burst_end_ms = omni_monotonic_ms();
    drv->have_last_burst   = true;
    drv->last_burst_us     = binfo.duration_us;
    drv->last_skipped      = binfo.skipped_records;
    if (out_discards) *out_discards += binfo.skipped_records;
    if (out_status)   *out_status    = st;

    if (st == OMNI_ERR_INVALID_ARG) {
        /* Target firmware / emulator does not support WENP_SPI_OP_BURST_CAPTURE (op=5) */
        drv->spi3.cfg.timeout_ms = saved_to;
        drv->burst_unsupported = true;
        return false;
    }

    if (st != OMNI_OK || binfo.captured_bytes < FLIR_DRV_VOSPI_SEG_BYTES) {
        drv->spi3.cfg.timeout_ms = saved_to;
        if (out_status && st == OMNI_OK) *out_status = OMNI_ERR_TIMEOUT;
        return false;
    }

    /* Read captured 9,840 B segment from STM32 generic burst buffer in 10 x 984 B chunks */
    st = omni_spi3_burst_read_all(&drv->spi3, FLIR_DRV_VOSPI_SEG_BYTES,
                                  raw_seg, FLIR_DRV_VOSPI_PER_READ * FLIR_DRV_VOSPI_PKT_LEN);
    drv->spi3.cfg.timeout_ms = saved_to;
    if (st != OMNI_OK) {
        if (out_status) *out_status = st;
        return false;
    }

    uint32_t seq_errs = 0U;
    if (!verify_vospi_segment(raw_seg, out_ttt, out_non_zero_other_ttt, out_crc_errs, &seq_errs)) {
        if (out_status) *out_status = OMNI_ERR_PROTOCOL;
        return false;
    }

    drv->needs_vospi_resync = false;
    if (out_status) *out_status = OMNI_OK;
    return true;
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
    if (cci_get_words(drv->dev, CID_SYS_FPA_TEMP, &fpa_dk, 1U) && fpa_dk >= 20000U && fpa_dk <= 45000U) {
        drv->fpa_temp_c = (float)fpa_dk * 0.01f - 273.15f;
    }

    uint16_t aux_dk = 0;
    if (cci_get_words(drv->dev, CID_SYS_AUX_TEMP, &aux_dk, 1U) && aux_dk >= 20000U && aux_dk <= 45000U) {
        drv->aux_temp_c = (float)aux_dk * 0.01f - 273.15f;
    }

    if (!drv->cci_configured) {
        uint16_t pn_words[16];
        memset(pn_words, 0, sizeof(pn_words));
        if (cci_get_words(drv->dev, CID_OEM_PART_NUM, pn_words, 16U)) {
            for (int i = 0; i < 16; i++) {
                drv->part_number[i * 2]     = (char)(pn_words[i] & 0xFFU);
                drv->part_number[i * 2 + 1] = (char)((pn_words[i] >> 8) & 0xFFU);
            }
            drv->part_number[32] = '\0';
        }

        /* Enable VSYNC on GPIO3 and TLinear radiometry when CCI is online */
        const uint16_t vsync_mode[2] = { 5U, 0U };
        (void)cci_set_words(drv->dev, CID_OEM_GPIO_SET, vsync_mode, 2U);
        const uint16_t tlinear_en[2] = { 1U, 0U };
        (void)cci_set_words(drv->dev, CID_RAD_TLINEAR, tlinear_en, 2U);
        drv->cci_configured = true;
    }
    return true;
}

bool flir_drv_hard_reset(flir_drv_t *drv, uint32_t low_ms, uint32_t boot_wait_ms)
{
    if (!drv || !drv->dev) return false;
    /* Official FLIR Lepton power-up/reset sequence via MOD1 GPIO pins:
     * ~CS=HIGH, ~RESET=LOW, ~PWDN=LOW -> wait -> ~PWDN=HIGH -> 20ms -> ~RESET=HIGH -> boot wait */
    (void)omni_mod1_gpio_write(drv->dev, OMNI_MOD1_GPIO_CS, OMNI_GPIO_HIGH, NULL);
    if (omni_mod1_gpio_write(drv->dev, OMNI_MOD1_GPIO_RESET, OMNI_GPIO_LOW, NULL) != OMNI_OK ||
        omni_mod1_gpio_write(drv->dev, OMNI_MOD1_GPIO_PWDN, OMNI_GPIO_LOW, NULL) != OMNI_OK) {
        return false;
    }
    omni_sleep_ms(low_ms ? low_ms : 25U);
    (void)omni_mod1_gpio_write(drv->dev, OMNI_MOD1_GPIO_PWDN, OMNI_GPIO_HIGH, NULL);
    omni_sleep_ms(20U);
    (void)omni_mod1_gpio_write(drv->dev, OMNI_MOD1_GPIO_RESET, OMNI_GPIO_HIGH, NULL);
    omni_sleep_ms(boot_wait_ms ? boot_wait_ms : 1100U);

    drv->cci_configured     = false;
    drv->have_last_burst    = false;
    drv->needs_vospi_resync = true;
    (void)flir_drv_refresh_cci(drv);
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
    if (drv->spi3_ready) {
        drv->spi3.cfg.timeout_ms = 600U;
    }
    drv->needs_vospi_resync = true;
    drv->have_last_burst    = false;
    return st;
}

omni_status_t flir_drv_init(flir_drv_t *drv, omni_device_t *dev, uint32_t spi_clock_hz)
{
    if (!drv || !dev) return OMNI_ERR_INVALID_ARG;
    memset(drv, 0, sizeof(*drv));
    drv->dev = dev;
    drv->fpa_temp_c = 30.0f;
    drv->aux_temp_c = 28.5f;
    drv->needs_vospi_resync = false;

    /* 1. Initialize MOD1 expansion header GPIOs (best-effort; skipped on emulators without MOD1 GPIO):
     *    PA15 (~CS) HIGH, PE0 (VSYNC) INPUT_PULLDOWN, PB9 (~PWDN) HIGH, PB8 (~RESET) HIGH */
    omni_status_t st_cs   = omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_CS, OMNI_GPIO_HIGH, NULL);
    (void)omni_mod1_gpio_set_dir(dev, OMNI_MOD1_GPIO_VSYNC, OMNI_GPIO_DIR_INPUT_PULLDOWN);
    omni_status_t st_pwdn = omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_PWDN, OMNI_GPIO_HIGH, NULL);
    omni_status_t st_rst  = omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_RESET, OMNI_GPIO_HIGH, NULL);
    drv->mod1_gpio_ready  = (st_cs == OMNI_OK && st_pwdn == OMNI_OK && st_rst == OMNI_OK);

    /* 2. Initialize STM32 SPI3 (PB3/PB4/PB5/PA15, Mode 3: CPOL=1, CPHA=1) */
    omni_status_t st_spi = flir_drv_set_spi_clock(drv, spi_clock_hz);
    drv->needs_vospi_resync = false;

    /* 3. Initialize STM32 I2C1 (PB6/PB7 @ 100 kHz, matching openlib/FlirLepton) and probe CCI (0x2A) */
    omni_status_t st_i2c = omni_i2c1_open(dev, 100000U, false);
    drv->i2c1_ready = (st_i2c == OMNI_OK);
    if (drv->i2c1_ready) {
        (void)flir_drv_scan_i2c1(drv);
        (void)flir_drv_refresh_cci(drv);
    }

    if (!drv->i2c1_ready && !drv->spi3_ready) {
        return (st_spi != OMNI_OK) ? st_spi : st_i2c;
    }
    return OMNI_OK;
}

static void unpack_lepton3_segment(const uint8_t raw_seg[FLIR_DRV_VOSPI_SEG_BYTES],
                                   uint8_t seg_num,
                                   uint16_t pixels160[FLIR_DRV_MAX_PIXELS],
                                   uint8_t *seg_mask)
{
    if (seg_num < 1U || seg_num > 4U) return;
    size_t base_row = (size_t)(seg_num - 1U) * 30U;
    for (size_t p = 0; p < FLIR_DRV_VOSPI_SEG_PKTS; p++) {
        const uint8_t *pkt = raw_seg + p * FLIR_DRV_VOSPI_PKT_LEN;
        size_t row   = base_row + (p / 2U);
        size_t x_off = (p & 1U) ? 80U : 0U;
        for (size_t x = 0; x < 80U; x++) {
            pixels160[row * 160U + x_off + x] =
                (uint16_t)(((uint16_t)pkt[4U + x * 2U] << 8) | pkt[5U + x * 2U]);
        }
    }
    *seg_mask |= (uint8_t)(1U << (seg_num - 1U));
}

omni_status_t flir_drv_capture_frame(flir_drv_t *drv,
                                     flir_capture_mode_t mode,
                                     flir_frame_result_t *out)
{
    if (!drv || !drv->dev || !out) return OMNI_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    out->actual_spi_hz = drv->spi3_ready ? drv->spi3.actual_clock_hz : 0U;

    /* Refresh I2C1 CCI telemetry periodically to track FPA/AUX die temperatures */
    if (drv->i2c1_ready && (drv->frame_counter == 0U || (drv->frame_counter % 15U) == 0U)) {
        (void)flir_drv_refresh_cci(drv);
    }
    out->cci_online = drv->cci_online;
    out->fpa_temp_c = drv->fpa_temp_c;
    out->aux_temp_c = drv->aux_temp_c;

    bool have_frame = false;
    omni_status_t spi_status = OMNI_ERR_TIMEOUT;

    /* Path A: Direct STM32 SPI3 hardware-timed framed VoSPI burst capture (op=5 + op=6) */
    if (drv->spi3_ready && !drv->burst_unsupported &&
        (mode == FLIR_CAPTURE_AUTO || mode == FLIR_CAPTURE_SPI3_ONLY)) {
        uint8_t raw_seg[FLIR_DRV_VOSPI_SEG_BYTES];
        uint8_t ttt = 0U;
        bool    non_zero_other_ttt = false;
        bool    seg_ok = false;

        for (int attempt = 0; attempt < 3; attempt++) {
            bool resync = (attempt > 0) || drv->needs_vospi_resync;
            if (capture_vospi_segment_burst(drv, raw_seg, &ttt, &non_zero_other_ttt,
                                            &out->vospi_crc_errs, &out->vospi_discards,
                                            resync, &spi_status)) {
                seg_ok = true;
                break;
            }
            if (drv->burst_unsupported) break;
        }

        /* Cold-boot recovery: if first VoSPI capture got no packets, run GPIO hard-reset once */
        if (!seg_ok && !drv->tried_cold_reset && !drv->burst_unsupported && drv->mod1_gpio_ready) {
            drv->tried_cold_reset = true;
            if (flir_drv_hard_reset(drv, 25U, 1100U)) {
                for (int attempt = 0; attempt < 2; attempt++) {
                    if (capture_vospi_segment_burst(drv, raw_seg, &ttt, &non_zero_other_ttt,
                                                    &out->vospi_crc_errs, &out->vospi_discards,
                                                    attempt > 0, &spi_status)) {
                        seg_ok = true;
                        break;
                    }
                }
            }
        }

        if (seg_ok) {
            /* Auto-detect Lepton 2.x (80x60) vs Lepton 3.x (160x120, 4 segments TTT=1..4) */
            if (drv->lepton_gen != 3U && (non_zero_other_ttt || ttt == 0U || ttt > 4U)) {
                drv->lepton_gen = 2U;
                out->width      = OMNI_FLIR_WIDTH;
                out->height     = OMNI_FLIR_HEIGHT;
                out->lepton_gen = 2U;
                for (size_t y = 0; y < OMNI_FLIR_HEIGHT; y++) {
                    const uint8_t *pkt = raw_seg + y * FLIR_DRV_VOSPI_PKT_LEN;
                    for (size_t x = 0; x < OMNI_FLIR_WIDTH; x++) {
                        out->raw_pixels[y * OMNI_FLIR_WIDTH + x] =
                            (uint16_t)(((uint16_t)pkt[4U + x * 2U] << 8) | pkt[5U + x * 2U]);
                    }
                }
                drv->frame_counter++;
                out->frame_seq     = drv->frame_counter;
                out->last_burst_us = drv->last_burst_us;
                out->used_spi3_raw = true;
                out->vospi_rows    = OMNI_FLIR_HEIGHT;
                snprintf(out->source_label, sizeof(out->source_label),
                         "SPI3 Burst VoSPI (Lepton 2.x, %.1f ms)",
                         (double)drv->last_burst_us / 1000.0);
                have_frame = true;
            } else {
                drv->lepton_gen = 3U;
                uint8_t seg_mask = 0U;
                for (size_t i = 0; i < FLIR_DRV_MAX_PIXELS; i++) out->raw_pixels[i] = 30000U;
                if (ttt >= 1U && ttt <= 4U) {
                    unpack_lepton3_segment(raw_seg, ttt, out->raw_pixels, &seg_mask);
                }
                for (int tries = 0; tries < 16 && seg_mask != 0x0FU; tries++) {
                    uint8_t next_ttt = 0U;
                    bool    next_other = false;
                    if (capture_vospi_segment_burst(drv, raw_seg, &next_ttt, &next_other,
                                                    &out->vospi_crc_errs, &out->vospi_discards,
                                                    false, &spi_status)) {
                        if (next_ttt >= 1U && next_ttt <= 4U) {
                            unpack_lepton3_segment(raw_seg, next_ttt, out->raw_pixels, &seg_mask);
                        }
                    }
                }
                if (seg_mask == 0x0FU) {
                    drv->frame_counter++;
                    out->width         = 160U;
                    out->height        = 120U;
                    out->lepton_gen    = 3U;
                    out->frame_seq     = drv->frame_counter;
                    out->last_burst_us = drv->last_burst_us;
                    out->used_spi3_raw = true;
                    out->vospi_rows    = 120U;
                    snprintf(out->source_label, sizeof(out->source_label),
                             "SPI3 Burst VoSPI (Lepton 3.x 160x120)");
                    have_frame = true;
                } else {
                    spi_status = OMNI_ERR_TIMEOUT;
                }
            }
        } else if (mode == FLIR_CAPTURE_SPI3_ONLY) {
            return (spi_status != OMNI_OK) ? spi_status : OMNI_ERR_TIMEOUT;
        }
    } else if (mode == FLIR_CAPTURE_SPI3_ONLY) {
        return drv->burst_unsupported ? OMNI_ERR_UNSUPPORTED : OMNI_ERR_HW;
    }

    /* Path B: Firmware 10-chunk frame pull (Auto fallback for emulators / legacy FW or explicit FW mode) */
    if (!have_frame) {
        bool try_fw = (mode == FLIR_CAPTURE_FW_FRAME) || (drv->fw_pull_backoff == 0U);
        omni_status_t st = (spi_status != OMNI_OK) ? spi_status : OMNI_ERR_TIMEOUT;

        if (try_fw) {
            omni_flir_frame_meta_t meta;
            memset(&meta, 0, sizeof(meta));
            st = omni_flir_pull_frame(drv->dev, out->raw_pixels, &meta);
            if (st == OMNI_OK) {
                drv->fw_pull_backoff = 0U;
                drv->frame_counter++;
                out->width      = OMNI_FLIR_WIDTH;
                out->height     = OMNI_FLIR_HEIGHT;
                out->lepton_gen = meta.lepton_gen ? meta.lepton_gen : 2U;
                out->frame_seq  = (meta.frame_seq != 0U) ? meta.frame_seq : drv->frame_counter;
                out->vospi_rows = OMNI_FLIR_HEIGHT;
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

        if (!have_frame) {
            return st;
        }
    }

    size_t pixel_count = (size_t)out->width * (size_t)out->height;
    out->radiometric = convert_raw_to_celsius(out->raw_pixels, pixel_count, out->fpa_temp_c, out->temps_c);
    return OMNI_OK;
}
