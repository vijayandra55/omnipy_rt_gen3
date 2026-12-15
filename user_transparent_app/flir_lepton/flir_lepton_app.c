/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/flir_lepton_app <ip>` or `--ip <ip>` / `--host <ip>`
 * ============================================================================ */
#ifndef OMNI_BOARD_IP
  #define OMNI_BOARD_IP          "192.168.0.213" /* OmniPy board or Android emulator IP */
#endif
#ifndef OMNI_BOARD_PORT
  #define OMNI_BOARD_PORT        15555U          /* Z-Protocol UDP/TCP port */
#endif
#ifndef OMNI_USE_TCP
  #define OMNI_USE_TCP           0               /* 0 = Z-UDP (default), 1 = Z-TCP */
#endif

/*
 * ============================================================================
 * OmniPy User Application — FLIR Lepton 80x60 / 160x120 Thermal Camera App
 *
 * Uses ONLY the single master header `omni_transparent.h` from
 * `user_transparent_lib` to talk to a FLIR Lepton camera plugged into MOD1
 * over Wi-Fi Z-Protocol (UDP or TCP Port 15555):
 *   1. MOD1 GPIO (PB8/PB9/PE0/PA15): ~RESET, ~PWDN, VSYNC, ~CS init & cold reset
 *   2. STM32 I2C1 (PB6/PB7 @ 100 kHz, 0x2A): FLIR CCI STATUS, FPA/AUX, TLinear, FFC
 *   3. STM32 SPI3 (PB3-5, PA15 CS, Mode 3 @ 5.25 MHz): hardware-timed 9,840 B
 *      (60 x 164 B) framed VoSPI burst under one unbroken ~CS LOW + CRC-16/XMODEM
 *   4. Full radiometric capture, ANSI preview, and PPM / BMP / CSV export
 * ============================================================================
 */

#include "omni_transparent.h"
#include "../common/thermal_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ============================================================================
 * Additional Compile-Time Sensor Defaults
 * ============================================================================ */
#ifndef FLIR_CAPTURE_FRAMES
  #define FLIR_CAPTURE_FRAMES    1     /* Number of frames to capture */
#endif
#ifndef FLIR_IMAGE_SCALE
  #define FLIR_IMAGE_SCALE       4     /* Image upscale factor (4 -> 320x240) */
#endif
#ifndef FLIR_COLOR_PALETTE
  #define FLIR_COLOR_PALETTE     THERMAL_PALETTE_CALIBRATED
#endif
#ifndef FLIR_OUT_PREFIX
  #define FLIR_OUT_PREFIX        "flir_frame"
#endif
#ifndef FLIR_RAW_SPI_ONLY
  #define FLIR_RAW_SPI_ONLY      0     /* 1 = use raw SPI3 VoSPI burst only */
#endif
#ifndef FLIR_SKIP_SPI_PROBE
  #define FLIR_SKIP_SPI_PROBE    0     /* 1 = pull 10-chunk FW frame directly */
#endif
#ifndef FLIR_RUN_FFC_ON_START
  #define FLIR_RUN_FFC_ON_START  0     /* 1 = trigger Flat-Field Correction */
#endif

/* FLIR Lepton CCI Constants (I2C1 @ 0x2A) */
#define FLIR_I2C_ADDR       0x2AU
#define CCI_REG_STATUS      0x0002U
#define CCI_REG_CMD_ID      0x0004U
#define CCI_REG_DATA_LEN    0x0006U
#define CCI_REG_DATA_0      0x0008U

#define CID_SYS_AUX_TEMP    0x0210U
#define CID_SYS_FPA_TEMP    0x0214U
#define CID_SYS_FFC_RUN     0x0242U
#define CID_OEM_PART_NUM    0x481CU
#define CID_OEM_GPIO_SET    0x4855U
#define CID_RAD_TLINEAR     0x4EC1U

/* FLIR VoSPI Constants */
#define VOSPI_PKT_LEN       164U
#define VOSPI_SEG_PKTS      60U
#define VOSPI_SEG_BYTES     (VOSPI_PKT_LEN * VOSPI_SEG_PKTS) /* 9840 B */
#define VOSPI_PKTS_PER_READ 6U    /* 6 * 164 = 984 B <= 1024 B Z-Protocol SPI limit */
#define FLIR_MAX_WIDTH      160U
#define FLIR_MAX_HEIGHT     120U
#define FLIR_MAX_PIXELS     (FLIR_MAX_WIDTH * FLIR_MAX_HEIGHT)

static bool cci_wait_ready(omni_device_t *dev)
{
    for (int i = 0; i < 16; i++) {
        uint16_t status = 0;
        if (omni_i2c1_read_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_STATUS, &status) != OMNI_OK)
            return false;
        if ((status & 0x0001U) == 0U) return true;
        omni_sleep_ms(5U);
    }
    return false;
}

static bool cci_get_words(omni_device_t *dev, uint16_t cmd_id, uint16_t *out_words, uint16_t num_words)
{
    if (!out_words || num_words == 0U || num_words > 16U) return false;
    if (!cci_wait_ready(dev)) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_DATA_LEN, num_words) != OMNI_OK) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_CMD_ID, cmd_id) != OMNI_OK) return false;
    if (!cci_wait_ready(dev)) return false;

    uint8_t reg_buf[2] = {
        (uint8_t)((CCI_REG_DATA_0 >> 8) & 0xFFU),
        (uint8_t)(CCI_REG_DATA_0 & 0xFFU)
    };
    uint8_t rx_buf[32];
    memset(rx_buf, 0, sizeof(rx_buf));
    if (omni_i2c1_write_read(dev, FLIR_I2C_ADDR, reg_buf, 2U, rx_buf, (size_t)num_words * 2U) != OMNI_OK) {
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
    if (omni_i2c1_write(dev, FLIR_I2C_ADDR, tx_buf, (size_t)(2U + num_words * 2U)) != OMNI_OK) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_DATA_LEN, num_words) != OMNI_OK) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_CMD_ID, cmd_id) != OMNI_OK) return false;
    return cci_wait_ready(dev);
}

static bool cci_run_cmd(omni_device_t *dev, uint16_t cmd_id)
{
    if (!cci_wait_ready(dev)) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_CMD_ID, cmd_id) != OMNI_OK) return false;
    return cci_wait_ready(dev);
}

/* Official FLIR VoSPI CRC-16/XMODEM (masks top 4 bits of byte 0; zeroes CRC bytes 2..3) */
static uint16_t vospi_crc16(const uint8_t pkt[VOSPI_PKT_LEN])
{
    uint16_t crc = 0;
    for (size_t i = 0; i < VOSPI_PKT_LEN; i++) {
        uint8_t b = pkt[i];
        if (i == 0U) b &= 0x0FU;
        else if (i == 2U || i == 3U) b = 0U;
        crc ^= (uint16_t)((uint16_t)b << 8);
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static bool verify_vospi_segment(const uint8_t raw_seg[VOSPI_SEG_BYTES],
                                 uint8_t *out_ttt,
                                 bool *out_non_zero_other_ttt,
                                 uint32_t *out_crc_err)
{
    *out_ttt = 0U;
    *out_non_zero_other_ttt = false;
    for (uint16_t i = 0; i < VOSPI_SEG_PKTS; i++) {
        const uint8_t *pkt = raw_seg + (size_t)i * VOSPI_PKT_LEN;
        bool all_zero = true, all_ff = true;
        for (int b = 0; b < 12; b++) {
            if (pkt[b] != 0x00U) all_zero = false;
            if (pkt[b] != 0xFFU) all_ff   = false;
        }
        if (all_zero || all_ff) return false;
        if ((pkt[0] & 0x0FU) == 0x0FU || pkt[1] != (uint8_t)i) return false;

        uint16_t rx_crc = (uint16_t)(((uint16_t)pkt[2] << 8) | pkt[3]);
        if (vospi_crc16(pkt) != rx_crc) {
            if (out_crc_err) (*out_crc_err)++;
            return false;
        }

        uint8_t pkt_ttt = (uint8_t)((pkt[0] >> 4) & 0x07U);
        if (i == 20U) {
            *out_ttt = pkt_ttt;
        } else if (pkt_ttt != 0U) {
            *out_non_zero_other_ttt = true;
        }
    }
    return true;
}

typedef struct {
    bool     have_last_burst;
    uint64_t last_burst_end_ms;
    bool     burst_unsupported;
    uint8_t  lepton_gen;
    uint32_t last_burst_us;
} vospi_burst_state_t;

static bool capture_vospi_segment(omni_spi3_t *spi3,
                                  vospi_burst_state_t *st_ctx,
                                  uint8_t raw_seg[VOSPI_SEG_BYTES],
                                  uint8_t *out_ttt,
                                  bool *out_non_zero_other_ttt,
                                  uint32_t *out_crc_err,
                                  uint32_t *out_skipped,
                                  bool do_resync)
{
    uint16_t pre_delay_ms = do_resync ? 210U : 0U;
    uint64_t now_ms = omni_monotonic_ms();
    if (!do_resync && st_ctx->have_last_burst && now_ms >= st_ctx->last_burst_end_ms) {
        uint64_t elapsed = now_ms - st_ctx->last_burst_end_ms;
        if (elapsed >= 25ULL && elapsed < 210ULL) {
            pre_delay_ms = (uint16_t)(210ULL - elapsed);
        }
    }

    omni_spi_burst_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.total_bytes    = VOSPI_SEG_BYTES;
    cfg.record_size    = VOSPI_PKT_LEN;
    cfg.pre_cs_high_ms = pre_delay_ms;
    cfg.max_skip       = 1500U;
    cfg.match_offset   = 0U;
    cfg.start_len      = 2U;
    cfg.start_mask[0]  = 0x0FU;
    cfg.start_mask[1]  = 0xFFU;
    cfg.start_val[0]   = 0x00U;
    cfg.start_val[1]   = 0x00U;
    cfg.skip_len       = 1U;
    cfg.skip_mask[0]   = 0x0FU;
    cfg.skip_val[0]    = 0x0FU;
    cfg.flags          = OMNI_SPI_BURST_FLAG_RETRIGGER | OMNI_SPI_BURST_FLAG_SKIP_IDLE_BUS;

    uint16_t saved_to = spi3->cfg.timeout_ms;
    spi3->cfg.timeout_ms = 600U;

    omni_spi_burst_info_t binfo;
    omni_status_t st = omni_spi3_burst_capture(spi3, &cfg, &binfo, 0U, NULL);
    st_ctx->last_burst_end_ms = omni_monotonic_ms();
    st_ctx->have_last_burst   = true;
    st_ctx->last_burst_us     = binfo.duration_us;
    if (out_skipped) *out_skipped += binfo.skipped_records;

    if (st == OMNI_ERR_INVALID_ARG) {
        spi3->cfg.timeout_ms = saved_to;
        st_ctx->burst_unsupported = true;
        return false;
    }
    if (st != OMNI_OK || binfo.captured_bytes < VOSPI_SEG_BYTES) {
        spi3->cfg.timeout_ms = saved_to;
        return false;
    }

    st = omni_spi3_burst_read_all(spi3, VOSPI_SEG_BYTES, raw_seg,
                                  VOSPI_PKTS_PER_READ * VOSPI_PKT_LEN);
    spi3->cfg.timeout_ms = saved_to;
    if (st != OMNI_OK) return false;

    return verify_vospi_segment(raw_seg, out_ttt, out_non_zero_other_ttt, out_crc_err);
}

static bool hard_reset_mod1(omni_device_t *dev)
{
    (void)omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_CS, OMNI_GPIO_HIGH, NULL);
    if (omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_RESET, OMNI_GPIO_LOW, NULL) != OMNI_OK ||
        omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_PWDN, OMNI_GPIO_LOW, NULL) != OMNI_OK) {
        return false;
    }
    omni_sleep_ms(25U);
    (void)omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_PWDN, OMNI_GPIO_HIGH, NULL);
    omni_sleep_ms(20U);
    (void)omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_RESET, OMNI_GPIO_HIGH, NULL);
    omni_sleep_ms(1100U);
    return true;
}

static void unpack_lepton3_segment(const uint8_t raw_seg[VOSPI_SEG_BYTES],
                                   uint8_t seg_num,
                                   uint16_t pixels160[FLIR_MAX_PIXELS],
                                   uint8_t *seg_mask)
{
    if (seg_num < 1U || seg_num > 4U) return;
    size_t base_row = (size_t)(seg_num - 1U) * 30U;
    for (size_t p = 0; p < VOSPI_SEG_PKTS; p++) {
        const uint8_t *pkt = raw_seg + p * VOSPI_PKT_LEN;
        size_t row   = base_row + (p / 2U);
        size_t x_off = (p & 1U) ? 80U : 0U;
        for (size_t x = 0; x < 80U; x++) {
            pixels160[row * 160U + x_off + x] =
                (uint16_t)(((uint16_t)pkt[4U + x * 2U] << 8) | pkt[5U + x * 2U]);
        }
    }
    *seg_mask |= (uint8_t)(1U << (seg_num - 1U));
}

static bool capture_vospi_frame_spi3(omni_device_t *dev,
                                     omni_spi3_t *spi3,
                                     vospi_burst_state_t *st_ctx,
                                     bool mod1_gpio_ready,
                                     bool *tried_cold_reset,
                                     uint16_t pixels_out[FLIR_MAX_PIXELS],
                                     uint16_t *out_w,
                                     uint16_t *out_h,
                                     uint32_t *out_crc_err,
                                     uint32_t *out_skipped)
{
    uint8_t raw_seg[VOSPI_SEG_BYTES];
    uint8_t ttt = 0U;
    bool non_zero_other = false;
    bool seg_ok = false;

    for (int attempt = 0; attempt < 3; attempt++) {
        if (capture_vospi_segment(spi3, st_ctx, raw_seg, &ttt, &non_zero_other,
                                  out_crc_err, out_skipped, attempt > 0)) {
            seg_ok = true;
            break;
        }
        if (st_ctx->burst_unsupported) return false;
    }

    if (!seg_ok && mod1_gpio_ready && !(*tried_cold_reset)) {
        *tried_cold_reset = true;
        printf("      Cold-boot recovery: toggling MOD1 ~PWDN/~RESET and retrying...\n");
        if (hard_reset_mod1(dev)) {
            st_ctx->have_last_burst = false;
            for (int attempt = 0; attempt < 2; attempt++) {
                if (capture_vospi_segment(spi3, st_ctx, raw_seg, &ttt, &non_zero_other,
                                          out_crc_err, out_skipped, attempt > 0)) {
                    seg_ok = true;
                    break;
                }
            }
        }
    }

    if (!seg_ok) return false;

    if (st_ctx->lepton_gen != 3U && (non_zero_other || ttt == 0U || ttt > 4U)) {
        st_ctx->lepton_gen = 2U;
        *out_w = OMNI_FLIR_WIDTH;
        *out_h = OMNI_FLIR_HEIGHT;
        for (size_t y = 0; y < OMNI_FLIR_HEIGHT; y++) {
            const uint8_t *pkt = raw_seg + y * VOSPI_PKT_LEN;
            for (size_t x = 0; x < OMNI_FLIR_WIDTH; x++) {
                pixels_out[y * OMNI_FLIR_WIDTH + x] =
                    (uint16_t)(((uint16_t)pkt[4U + 2U * x] << 8) | pkt[5U + 2U * x]);
            }
        }
        return true;
    }

    st_ctx->lepton_gen = 3U;
    for (size_t i = 0; i < FLIR_MAX_PIXELS; i++) pixels_out[i] = 30000U;
    uint8_t seg_mask = 0U;
    if (ttt >= 1U && ttt <= 4U) {
        unpack_lepton3_segment(raw_seg, ttt, pixels_out, &seg_mask);
    }
    for (int tries = 0; tries < 16 && seg_mask != 0x0FU; tries++) {
        uint8_t next_ttt = 0U;
        bool next_other = false;
        if (capture_vospi_segment(spi3, st_ctx, raw_seg, &next_ttt, &next_other,
                                  out_crc_err, out_skipped, false)) {
            if (next_ttt >= 1U && next_ttt <= 4U) {
                unpack_lepton3_segment(raw_seg, next_ttt, pixels_out, &seg_mask);
            }
        }
    }
    if (seg_mask != 0x0FU) return false;

    *out_w = 160U;
    *out_h = 120U;
    return true;
}

static void convert_raw_to_celsius(const uint16_t *pixels,
                                   size_t count,
                                   float fpa_c,
                                   float *out_c)
{
    uint16_t mn = pixels[0], mx = pixels[0];
    for (size_t i = 1; i < count; i++) {
        if (pixels[i] < mn) mn = pixels[i];
        if (pixels[i] > mx) mx = pixels[i];
    }
    bool radiometric = (mn >= 16384U && mx <= 50000U);
    for (size_t i = 0; i < count; i++) {
        out_c[i] = radiometric
                   ? ((float)pixels[i] * 0.01f - 273.15f)
                   : (fpa_c + ((float)pixels[i] - 8192.0f) * 0.025f);
    }
}

static bool is_ipv4_arg(const char *s)
{
    int dots = 0, digits = 0;
    if (!s || !*s) return false;
    for (const char *p = s; *p; p++) {
        if (*p == '.') dots++;
        else if (*p >= '0' && *p <= '9') digits++;
        else return false;
    }
    return (dots == 3 && digits >= 4);
}

static void print_usage(const char *prog)
{
    printf("Usage: %s [IP] [options]\n"
           "  [IP] | --ip | --host <ip>  OmniPy board IP (default: %s)\n"
           "  --port <port>      Z-Protocol port (default: %u)\n"
           "  --proto <udp|tcp>  Transport protocol (default: %s)\n"
           "  --frames <N>       Number of frames to capture (default: 1)\n"
           "  --palette <name>   calibrated | dynamic | ironbow | grayscale\n"
           "  --scale <N>        Output image upscale factor (default: 4 -> 320x240)\n"
           "  --out <prefix>     Output file prefix (default: flir_frame)\n"
           "  --raw-spi          Use raw SPI3 VoSPI burst only (skip FW chunk pull)\n"
           "  --skip-spi-probe   Skip direct SPI3 burst and pull FW chunked frames directly\n"
           "  --ffc              Trigger Flat-Field Correction (FFC) via CCI before capture\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT, OMNI_USE_TCP ? "tcp" : "udp");
}

int main(int argc, char **argv)
{
    const char *host    = OMNI_BOARD_IP;
    uint16_t    port    = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp = (OMNI_USE_TCP != 0);
    int         frames  = FLIR_CAPTURE_FRAMES;
    uint16_t    scale   = (uint16_t)(FLIR_IMAGE_SCALE);
    const char *out_pfx = FLIR_OUT_PREFIX;
    thermal_palette_t palette = FLIR_COLOR_PALETTE;
    bool raw_spi_only   = (FLIR_RAW_SPI_ONLY != 0);
    bool skip_spi_probe = (FLIR_SKIP_SPI_PROBE != 0);
    bool do_ffc         = (FLIR_RUN_FFC_ON_START != 0);

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)    port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)   use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc)  frames = atoi(argv[++i]);
        else if (strcmp(argv[i], "--palette") == 0 && i + 1 < argc) palette = thermal_parse_palette(argv[++i]);
        else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc)   scale = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)     out_pfx = argv[++i];
        else if (strcmp(argv[i], "--raw-spi") == 0)                 raw_spi_only = true;
        else if (strcmp(argv[i], "--skip-spi-probe") == 0)          skip_spi_probe = true;
        else if (strcmp(argv[i], "--ffc") == 0)                     do_ffc = true;
        else if (is_ipv4_arg(argv[i]))                              host = argv[i];
        else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    printf("===================================================================\n");
    printf("  OmniPy Transparent App — FLIR Lepton Thermal Camera (SPI3 Burst)\n");
    printf("===================================================================\n");
    printf("Target: %s://%s:%u | Frames: %d | Palette: %s\n\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, frames, thermal_palette_name(palette));

    omni_device_t *dev = use_tcp ? omni_connect_tcp(host, port) : omni_connect_udp(host, port);
    if (!dev) {
        fprintf(stderr, "[ERROR] Failed to connect to %s:%u\n", host, (unsigned)port);
        return 1;
    }

    char ver[128] = { 0 };
    if (omni_get_version(dev, ver, sizeof(ver)) != OMNI_OK) {
        fprintf(stderr, "[ERROR] Board did not respond: %s\n", omni_last_error(dev));
        omni_disconnect(dev);
        return 1;
    }
    printf("[1/4] Connected to OmniPy: %s\n", ver);

    /* Step 1: Initialize MOD1 GPIOs (PB8 ~RESET, PB9 ~PWDN, PE0 VSYNC, PA15 ~CS) */
    bool mod1_gpio_ready =
        (omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_CS, OMNI_GPIO_HIGH, NULL) == OMNI_OK) &&
        (omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_PWDN, OMNI_GPIO_HIGH, NULL) == OMNI_OK) &&
        (omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_RESET, OMNI_GPIO_HIGH, NULL) == OMNI_OK);
    (void)omni_mod1_gpio_set_dir(dev, OMNI_MOD1_GPIO_VSYNC, OMNI_GPIO_DIR_INPUT_PULLDOWN);

    /* Step 2: Configure STM32 I2C1 @ 100 kHz and probe FLIR Lepton CCI (0x2A) */
    omni_i2c1_open(dev, 100000U, false);
    uint8_t addrs[32];
    size_t n_devs = 0;
    if (omni_i2c1_scan(dev, addrs, sizeof(addrs), &n_devs) == OMNI_OK) {
        printf("[2/4] STM32 I2C1 scan found %zu device(s):", n_devs);
        for (size_t i = 0; i < n_devs; i++) printf(" 0x%02X", addrs[i]);
        printf("\n");
    }

    float fpa_c = 30.0f;
    uint16_t cci_status = 0;
    if (omni_i2c1_read_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_STATUS, &cci_status) == OMNI_OK) {
        uint16_t fpa_dk = 0, aux_dk = 0;
        if (cci_get_words(dev, CID_SYS_FPA_TEMP, &fpa_dk, 1U) && fpa_dk >= 20000U && fpa_dk <= 45000U)
            fpa_c = (float)fpa_dk * 0.01f - 273.15f;
        float aux_c = (cci_get_words(dev, CID_SYS_AUX_TEMP, &aux_dk, 1U) && aux_dk >= 20000U && aux_dk <= 45000U)
                      ? ((float)aux_dk * 0.01f - 273.15f) : 0.0f;

        char pn[33] = { 0 };
        uint16_t pn_words[16] = { 0 };
        if (cci_get_words(dev, CID_OEM_PART_NUM, pn_words, 16U)) {
            for (int i = 0; i < 16; i++) {
                pn[i * 2]     = (char)(pn_words[i] & 0xFFU);
                pn[i * 2 + 1] = (char)((pn_words[i] >> 8) & 0xFFU);
            }
        }
        const uint16_t vsync_mode[2] = { 5U, 0U };
        (void)cci_set_words(dev, CID_OEM_GPIO_SET, vsync_mode, 2U);
        const uint16_t tlinear_en[2] = { 1U, 0U };
        (void)cci_set_words(dev, CID_RAD_TLINEAR, tlinear_en, 2U);

        printf("      FLIR CCI (0x2A) online: STATUS=0x%04X | FPA=%.2f C | AUX=%.2f C%s%s\n",
               cci_status, fpa_c, aux_c, pn[0] ? " | PN=" : "", pn);
        if (do_ffc) {
            printf("      Triggering Flat-Field Correction (FFC)... %s\n",
                   cci_run_cmd(dev, CID_SYS_FFC_RUN) ? "OK" : "FAILED");
        }
    } else {
        printf("      FLIR CCI (0x2A) not responding (continuing with SPI3 VoSPI burst)\n");
    }

    /* Step 3: Configure STM32 SPI3 (Mode 3: CPOL=1, CPHA=1 @ 5.25 MHz) */
    omni_spi3_t spi3;
    bool spi3_ready = (omni_spi3_open(&spi3, dev, OMNI_SPI_MODE_3, 5250000U) == OMNI_OK);
    if (!spi3_ready) {
        fprintf(stderr, "[WARN] SPI3 open failed: %s\n", omni_last_error(dev));
    } else {
        spi3.cfg.timeout_ms = 600U;
        printf("[3/4] STM32 SPI3 configured: Mode 3 (CPOL=1/CPHA=1), actual SCK=%u Hz\n",
               spi3.actual_clock_hz);
    }

    uint16_t *pixels  = (uint16_t *)calloc(FLIR_MAX_PIXELS, sizeof(uint16_t));
    float    *temps_c = (float *)calloc(FLIR_MAX_PIXELS, sizeof(float));
    if (!pixels || !temps_c) {
        fprintf(stderr, "[ERROR] Out of memory\n");
        free(pixels);
        free(temps_c);
        omni_disconnect(dev);
        return 1;
    }

    vospi_burst_state_t burst_ctx;
    memset(&burst_ctx, 0, sizeof(burst_ctx));
    bool tried_cold_reset = false;

    for (int f = 1; f <= frames; f++) {
        bool have_frame = false;
        uint16_t img_w = OMNI_FLIR_WIDTH;
        uint16_t img_h = OMNI_FLIR_HEIGHT;

        if (!skip_spi_probe && spi3_ready && !burst_ctx.burst_unsupported) {
            uint32_t crc_errs = 0, skipped = 0;
            if (capture_vospi_frame_spi3(dev, &spi3, &burst_ctx, mod1_gpio_ready,
                                         &tried_cold_reset, pixels, &img_w, &img_h,
                                         &crc_errs, &skipped)) {
                printf("      Frame #%d captured via SPI3 Burst VoSPI (%ux%u | %.1f ms | crc_err=%u | skipped=%u)\n",
                       f, img_w, img_h, (double)burst_ctx.last_burst_us / 1000.0, crc_errs, skipped);
                have_frame = true;
            } else if (raw_spi_only) {
                fprintf(stderr, "[ERROR] Frame #%d SPI3 Burst VoSPI capture failed (crc_err=%u, skipped=%u)\n",
                        f, crc_errs, skipped);
                free(pixels);
                free(temps_c);
                omni_disconnect(dev);
                return 2;
            }
        }

        if (!have_frame) {
            omni_flir_frame_meta_t meta;
            memset(&meta, 0, sizeof(meta));
            omni_status_t st = omni_flir_pull_frame(dev, pixels, &meta);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] Frame #%d pull failed: %s\n", f, omni_status_str(st));
                free(pixels);
                free(temps_c);
                omni_disconnect(dev);
                return 2;
            }
            img_w = OMNI_FLIR_WIDTH;
            img_h = OMNI_FLIR_HEIGHT;
            if (!isnan(meta.fpa_temp_c)) fpa_c = meta.fpa_temp_c;
            printf("      Frame #%d (seq=%u) pulled [%s] | %ux%u | FPA=%.2f C\n",
                   f, meta.frame_seq, meta.vospi_live ? "LIVE VoSPI" : "Simulated/Bench",
                   img_w, img_h, fpa_c);
        }

        convert_raw_to_celsius(pixels, (size_t)img_w * (size_t)img_h, fpa_c, temps_c);
        thermal_stats_t stats;
        thermal_compute_stats(temps_c, img_w, img_h, &stats);

        char ppm_path[256], bmp_path[256], csv_path[256];
        if (frames == 1) {
            snprintf(ppm_path, sizeof(ppm_path), "%s.ppm", out_pfx);
            snprintf(bmp_path, sizeof(bmp_path), "%s.bmp", out_pfx);
            snprintf(csv_path, sizeof(csv_path), "%s.csv", out_pfx);
        } else {
            snprintf(ppm_path, sizeof(ppm_path), "%s_%d.ppm", out_pfx, f);
            snprintf(bmp_path, sizeof(bmp_path), "%s_%d.bmp", out_pfx, f);
            snprintf(csv_path, sizeof(csv_path), "%s_%d.csv", out_pfx, f);
        }

        thermal_save_ppm(ppm_path, temps_c, img_w, img_h, palette, scale);
        thermal_save_bmp(bmp_path, temps_c, img_w, img_h, palette, scale);
        thermal_save_csv(csv_path, temps_c, img_w, img_h);

        printf("[4/4] Thermal Stats: Min=%.2f C @(%u,%u) | Max=%.2f C @(%u,%u) | Avg=%.2f C | Center=%.2f C\n",
               stats.min_c, stats.min_x, stats.min_y,
               stats.max_c, stats.max_x, stats.max_y,
               stats.avg_c, stats.center_c);
        printf("      Saved: %s, %s, %s\n\n", ppm_path, bmp_path, csv_path);
        thermal_print_ansi(temps_c, img_w, img_h, palette,
                           (img_w > 80U) ? 4U : 2U, (img_h > 60U) ? 8U : 4U);
    }

    free(pixels);
    free(temps_c);
    omni_disconnect(dev);
    return 0;
}
