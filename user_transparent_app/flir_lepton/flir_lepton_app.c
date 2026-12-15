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
 * OmniPy User Application — FLIR Lepton 80x60 Thermal Camera App
 *
 * Uses ONLY the single master header `omni_transparent.h` from
 * `user_transparent_lib` to talk to a FLIR Lepton camera plugged into MOD1
 * over Wi-Fi Z-Protocol (UDP or TCP Port 15555):
 *   1. STM32 I2C1 (PB6/PB7 @ 0x2A) : FLIR CCI telemetry (STATUS, FPA, AUX, FFC)
 *   2. STM32 SPI3 (PB3-5, PA15 CS) : Mode 3 (5.25 MHz) live 164-byte VoSPI + CRC-16
 *   3. Full 80x60 radiometric capture, ANSI preview, and PPM / BMP / CSV export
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
  #define FLIR_RAW_SPI_ONLY      0     /* 1 = use raw SPI3 VoSPI read only */
#endif
#ifndef FLIR_SKIP_SPI_PROBE
  #define FLIR_SKIP_SPI_PROBE    0     /* 1 = pull 10-chunk frame directly */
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

#define CID_SYS_PING_RUN    0x0202U
#define CID_SYS_AUX_TEMP    0x0210U
#define CID_SYS_FPA_TEMP    0x0214U
#define CID_SYS_FFC_RUN     0x0242U

/* FLIR VoSPI Constants */
#define VOSPI_PKT_LEN       164U
#define VOSPI_PKTS_PER_READ 6U    /* 6 * 164 = 984 B <= 1024 B Z-Protocol SPI limit */

static bool cci_wait_ready(omni_device_t *dev)
{
    for (int i = 0; i < 12; i++) {
        uint16_t status = 0;
        if (omni_i2c1_read_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_STATUS, &status) != OMNI_OK)
            return false;
        if ((status & 0x0001U) == 0U) return true;
        omni_sleep_ms(5U);
    }
    return false;
}

static bool cci_get_u16(omni_device_t *dev, uint16_t cmd_id, uint16_t *out_val)
{
    if (!cci_wait_ready(dev)) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_DATA_LEN, 1U) != OMNI_OK) return false;
    if (omni_i2c1_write_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_CMD_ID, cmd_id) != OMNI_OK) return false;
    if (!cci_wait_ready(dev)) return false;
    return omni_i2c1_read_reg16_be(dev, FLIR_I2C_ADDR, CCI_REG_DATA_0, out_val) == OMNI_OK;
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
        if (i == 0) b &= 0x0FU;
        else if (i == 2 || i == 3) b = 0U;
        crc ^= (uint16_t)((uint16_t)b << 8);
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x8000U) ? (uint16_t)((crc << 1) ^ 0x1021U) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static size_t probe_vospi_spi3(omni_spi3_t *spi3,
                               uint16_t rows_out[OMNI_FLIR_HEIGHT][OMNI_FLIR_WIDTH],
                               bool row_seen[OMNI_FLIR_HEIGHT],
                               int max_reads,
                               uint32_t *out_crc_err,
                               uint32_t *out_discards)
{
    memset(row_seen, 0, sizeof(bool) * OMNI_FLIR_HEIGHT);
    uint32_t crc_errs = 0, discards = 0;
    size_t valid_rows = 0;

    /* Official FLIR Lepton VoSPI resync: CS HIGH > 185 ms */
    omni_sleep_ms(200U);

    uint8_t raw[VOSPI_PKTS_PER_READ * VOSPI_PKT_LEN];
    for (int r = 0; r < max_reads && valid_rows < OMNI_FLIR_HEIGHT; r++) {
        if (omni_spi3_read(spi3, raw, sizeof(raw)) != OMNI_OK) break;
        for (size_t k = 0; k < VOSPI_PKTS_PER_READ; k++) {
            const uint8_t *pkt = raw + k * VOSPI_PKT_LEN;
            uint16_t hdr    = (uint16_t)(((uint16_t)pkt[0] << 8) | pkt[1]);
            uint16_t rx_crc = (uint16_t)(((uint16_t)pkt[2] << 8) | pkt[3]);
            if ((hdr & 0x0F00U) == 0x0F00U) {
                discards++;
                continue;
            }
            uint16_t pnum = hdr & 0x0FFFU;
            if (pnum < OMNI_FLIR_HEIGHT) {
                if (vospi_crc16(pkt) != rx_crc) {
                    crc_errs++;
                    continue;
                }
                if (!row_seen[pnum]) {
                    row_seen[pnum] = true;
                    valid_rows++;
                }
                for (size_t x = 0; x < OMNI_FLIR_WIDTH; x++) {
                    rows_out[pnum][x] = (uint16_t)(((uint16_t)pkt[4 + 2 * x] << 8) | pkt[5 + 2 * x]);
                }
            }
        }
    }
    if (out_crc_err)  *out_crc_err  = crc_errs;
    if (out_discards) *out_discards = discards;
    return valid_rows;
}

static void convert_raw_to_celsius(const uint16_t pixels[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT],
                                   float fpa_c,
                                   float out_c[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT])
{
    uint16_t mn = pixels[0], mx = pixels[0];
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
           "  --raw-spi          Use raw SPI3 VoSPI read only (skip chunked pull)\n"
           "  --skip-spi-probe   Skip direct SPI3 probe and pull full frames directly\n"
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
    printf("  OmniPy Transparent App — FLIR Lepton 80x60 Thermal Camera\n");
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

    /* Step 1: Probe FLIR Lepton CCI on STM32 I2C1 (PB6/PB7 @ 0x2A) */
    omni_i2c1_open(dev, 400000U, false);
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
        if (cci_get_u16(dev, CID_SYS_FPA_TEMP, &fpa_dk) && fpa_dk >= 20000U)
            fpa_c = (float)fpa_dk * 0.01f - 273.15f;
        float aux_c = (cci_get_u16(dev, CID_SYS_AUX_TEMP, &aux_dk) && aux_dk >= 20000U)
                      ? ((float)aux_dk * 0.01f - 273.15f) : 0.0f;
        printf("      FLIR CCI (0x2A) online: STATUS=0x%04X | FPA=%.2f C | AUX=%.2f C\n",
               cci_status, fpa_c, aux_c);
        if (do_ffc) {
            printf("      Triggering Flat-Field Correction (FFC)... %s\n",
                   cci_run_cmd(dev, CID_SYS_FFC_RUN) ? "OK" : "FAILED");
        }
    } else {
        printf("      FLIR CCI (0x2A) not responding (continuing with SPI3 VoSPI)\n");
    }

    /* Step 2: Configure STM32 SPI3 (Mode 3: CPOL=1, CPHA=1 @ 5.25 MHz) */
    omni_spi3_t spi3;
    if (omni_spi3_open(&spi3, dev, OMNI_SPI_MODE_3, 5250000U) != OMNI_OK) {
        fprintf(stderr, "[WARN] SPI3 open failed: %s\n", omni_last_error(dev));
    } else {
        printf("[3/4] STM32 SPI3 configured: Mode 3 (CPOL=1/CPHA=1), actual SCK=%u Hz\n",
               spi3.actual_clock_hz);
    }

    uint16_t pixels[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT];
    float    temps_c[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT];

    for (int f = 1; f <= frames; f++) {
        bool have_frame = false;

        if (!skip_spi_probe) {
            uint16_t spi_rows[OMNI_FLIR_HEIGHT][OMNI_FLIR_WIDTH];
            bool     seen[OMNI_FLIR_HEIGHT];
            uint32_t crc_errs = 0, discards = 0;
            size_t got = probe_vospi_spi3(&spi3, spi_rows, seen, 12, &crc_errs, &discards);
            printf("      SPI3 VoSPI direct probe: %zu/%u rows verified (crc_err=%u, discards=%u)\n",
                   got, OMNI_FLIR_HEIGHT, crc_errs, discards);
            if (got == OMNI_FLIR_HEIGHT || raw_spi_only) {
                uint16_t fill = 30000U;
                for (size_t y = 0; y < OMNI_FLIR_HEIGHT; y++) {
                    if (seen[y]) { fill = spi_rows[y][0]; break; }
                }
                for (size_t y = 0; y < OMNI_FLIR_HEIGHT; y++) {
                    for (size_t x = 0; x < OMNI_FLIR_WIDTH; x++) {
                        pixels[y * OMNI_FLIR_WIDTH + x] = seen[y] ? spi_rows[y][x] : fill;
                    }
                }
                have_frame = true;
            }
        }

        if (!have_frame) {
            omni_flir_frame_meta_t meta;
            memset(&meta, 0, sizeof(meta));
            omni_status_t st = omni_flir_pull_frame(dev, pixels, &meta);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] Frame #%d pull failed: %s\n", f, omni_status_str(st));
                omni_disconnect(dev);
                return 2;
            }
            if (!isnan(meta.fpa_temp_c)) fpa_c = meta.fpa_temp_c;
            printf("      Frame #%d (seq=%u) pulled [%s] | %ux%u | FPA=%.2f C\n",
                   f, meta.frame_seq, meta.vospi_live ? "LIVE VoSPI" : "Simulated/Bench",
                   meta.width, meta.height, fpa_c);
        }

        convert_raw_to_celsius(pixels, fpa_c, temps_c);
        thermal_stats_t stats;
        thermal_compute_stats(temps_c, OMNI_FLIR_WIDTH, OMNI_FLIR_HEIGHT, &stats);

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

        thermal_save_ppm(ppm_path, temps_c, OMNI_FLIR_WIDTH, OMNI_FLIR_HEIGHT, palette, scale);
        thermal_save_bmp(bmp_path, temps_c, OMNI_FLIR_WIDTH, OMNI_FLIR_HEIGHT, palette, scale);
        thermal_save_csv(csv_path, temps_c, OMNI_FLIR_WIDTH, OMNI_FLIR_HEIGHT);

        printf("[4/4] Thermal Stats: Min=%.2f C @(%u,%u) | Max=%.2f C @(%u,%u) | Avg=%.2f C | Center=%.2f C\n",
               stats.min_c, stats.min_x, stats.min_y,
               stats.max_c, stats.max_x, stats.max_y,
               stats.avg_c, stats.center_c);
        printf("      Saved: %s, %s, %s\n\n", ppm_path, bmp_path, csv_path);
        thermal_print_ansi(temps_c, OMNI_FLIR_WIDTH, OMNI_FLIR_HEIGHT, palette, 2, 4);
    }

    omni_disconnect(dev);
    return 0;
}
