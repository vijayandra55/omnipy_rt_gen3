/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/mlx90640_app <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — Melexis MLX90640 (32x24) IR Thermal Camera App
 *
 * Uses ONLY `omni_transparent.h` (I2C1 on PB6/PB7 or I2C2 on PB10/PB11) over
 * Wi-Fi Z-Protocol (UDP or TCP Port 15555) to dump MLX90640 EEPROM, capture
 * dual-subpage RAM frames, reconstruct calibrated 32x24 object temperatures on
 * the host PC, render an ANSI terminal heatmap, and export PPM / BMP / CSV.
 * ============================================================================
 */

#include "omni_transparent.h"
#include "mlx90640_driver.h"
#include "../common/thermal_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Additional Compile-Time Sensor Defaults
 * ============================================================================ */
#ifndef MLX_I2C_BUS
  #define MLX_I2C_BUS            1U    /* 1 = STM32 I2C1 (PB6/PB7), 2 = I2C2 (PB10/PB11) */
#endif
#ifndef MLX_I2C_ADDR
  #define MLX_I2C_ADDR           MLX90640_DEFAULT_ADDR  /* 0x33 */
#endif
#ifndef MLX_REFRESH_RATE
  #define MLX_REFRESH_RATE       MLX90640_RATE_2HZ
#endif
#ifndef MLX_EMISSIVITY
  #define MLX_EMISSIVITY         0.95f
#endif
#ifndef MLX_CAPTURE_FRAMES
  #define MLX_CAPTURE_FRAMES     1
#endif
#ifndef MLX_IMAGE_SCALE
  #define MLX_IMAGE_SCALE        16    /* 16 -> 512x384 output image */
#endif
#ifndef MLX_COLOR_PALETTE
  #define MLX_COLOR_PALETTE      THERMAL_PALETTE_CALIBRATED
#endif
#ifndef MLX_OUT_PREFIX
  #define MLX_OUT_PREFIX         "mlx90640_frame"
#endif

static mlx90640_rate_t parse_rate(const char *s)
{
    if (!s) return MLX90640_RATE_2HZ;
    if (strcmp(s, "0.5") == 0) return MLX90640_RATE_0_5HZ;
    int r = atoi(s);
    switch (r) {
    case 1:  return MLX90640_RATE_1HZ;
    case 2:  return MLX90640_RATE_2HZ;
    case 4:  return MLX90640_RATE_4HZ;
    case 8:  return MLX90640_RATE_8HZ;
    case 16: return MLX90640_RATE_16HZ;
    default: return MLX90640_RATE_2HZ;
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
           "  --bus <1|2>        STM32 I2C bus: 1=I2C1 (PB6/PB7), 2=I2C2 (PB10/PB11)\n"
           "  --addr <hex>       MLX90640 7-bit I2C address (default: 0x33)\n"
           "  --rate <Hz>        Refresh rate: 0.5, 1, 2, 4, 8, 16 (default: 2)\n"
           "  --emissivity <e>   Target surface emissivity 0.1..1.0 (default: 0.95)\n"
           "  --frames <N>       Number of frames to capture (default: 1)\n"
           "  --palette <name>   calibrated | dynamic | ironbow | grayscale\n"
           "  --scale <N>        Image upscale factor (default: 16 -> 512x384)\n"
           "  --out <prefix>     Output file prefix (default: mlx90640_frame)\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT, OMNI_USE_TCP ? "tcp" : "udp");
}

int main(int argc, char **argv)
{
    const char     *host       = OMNI_BOARD_IP;
    uint16_t        port       = (uint16_t)(OMNI_BOARD_PORT);
    bool            use_tcp    = (OMNI_USE_TCP != 0);
    uint8_t         bus        = (uint8_t)(MLX_I2C_BUS);
    uint8_t         addr       = (uint8_t)(MLX_I2C_ADDR);
    mlx90640_rate_t rate       = MLX_REFRESH_RATE;
    float           emissivity = (float)(MLX_EMISSIVITY);
    int             frames     = MLX_CAPTURE_FRAMES;
    uint16_t        scale      = (uint16_t)(MLX_IMAGE_SCALE);
    const char     *out_pfx    = MLX_OUT_PREFIX;
    thermal_palette_t palette  = MLX_COLOR_PALETTE;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)       port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)      use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--bus") == 0 && i + 1 < argc)        bus = (uint8_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--addr") == 0 && i + 1 < argc)       addr = (uint8_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--rate") == 0 && i + 1 < argc)       rate = parse_rate(argv[++i]);
        else if (strcmp(argv[i], "--emissivity") == 0 && i + 1 < argc) emissivity = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--frames") == 0 && i + 1 < argc)     frames = atoi(argv[++i]);
        else if (strcmp(argv[i], "--palette") == 0 && i + 1 < argc)    palette = thermal_parse_palette(argv[++i]);
        else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc)      scale = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)        out_pfx = argv[++i];
        else if (is_ipv4_arg(argv[i]))                                 host = argv[i];
        else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    printf("===================================================================\n");
    printf("  OmniPy Transparent App — Melexis MLX90640 (32x24) IR Camera\n");
    printf("===================================================================\n");
    printf("Target: %s://%s:%u | Bus: STM32 I2C%u @ 0x%02X | Emissivity: %.2f\n\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, bus, addr, emissivity);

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
    printf("[1/3] Connected to OmniPy: %s\n", ver);

    mlx90640_ctx_t mlx;
    printf("[2/3] Initializing MLX90640 on I2C%u (dumping 832-word EEPROM)... ", bus);
    fflush(stdout);
    omni_status_t st = mlx90640_init(&mlx, dev, bus, addr, rate);
    if (st != OMNI_OK) {
        printf("FAILED (%s)\n", omni_status_str(st));
        omni_disconnect(dev);
        return 2;
    }
    printf("OK!\n");

    float temps_c[MLX90640_PIXELS];
    for (int f = 1; f <= frames; f++) {
        printf("[3/3] Capturing Frame #%d (Subpage 0 + Subpage 1)... ", f);
        fflush(stdout);
        st = mlx90640_capture_frame(&mlx, emissivity, temps_c);
        if (st != OMNI_OK) {
            printf("FAILED (%s)\n", omni_status_str(st));
            omni_disconnect(dev);
            return 3;
        }
        printf("OK!\n");

        thermal_stats_t stats;
        thermal_compute_stats(temps_c, MLX90640_WIDTH, MLX90640_HEIGHT, &stats);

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

        thermal_save_ppm(ppm_path, temps_c, MLX90640_WIDTH, MLX90640_HEIGHT, palette, scale);
        thermal_save_bmp(bmp_path, temps_c, MLX90640_WIDTH, MLX90640_HEIGHT, palette, scale);
        thermal_save_csv(csv_path, temps_c, MLX90640_WIDTH, MLX90640_HEIGHT);

        printf("      Vdd=%.2f V | Ta=%.2f C | Min=%.2f C @(%u,%u) | Max=%.2f C @(%u,%u) | Avg=%.2f C | Center=%.2f C\n",
               mlx.vdd, mlx.ta_c,
               stats.min_c, stats.min_x, stats.min_y,
               stats.max_c, stats.max_x, stats.max_y,
               stats.avg_c, stats.center_c);
        printf("      Saved: %s, %s, %s\n\n", ppm_path, bmp_path, csv_path);
        thermal_print_ansi(temps_c, MLX90640_WIDTH, MLX90640_HEIGHT, palette, 1, 1);
    }

    omni_disconnect(dev);
    return 0;
}
