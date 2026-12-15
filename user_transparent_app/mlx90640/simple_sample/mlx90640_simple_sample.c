/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/mlx90640_simple_sample <ip>` or `--ip <ip>` / `--host <ip>`
 * ============================================================================ */
#ifndef OMNI_BOARD_IP
  #define OMNI_BOARD_IP      "192.168.0.213" /* OmniPy board or Android emulator IP */
#endif
#ifndef OMNI_BOARD_PORT
  #define OMNI_BOARD_PORT    15555U          /* Z-Protocol UDP/TCP port */
#endif
#ifndef OMNI_USE_TCP
  #define OMNI_USE_TCP       0               /* 0 = Z-UDP (default), 1 = Z-TCP */
#endif

/*
 * ============================================================================
 * Melexis MLX90640 (32x24) Quick-Start Sample (Minimal Starter with IP Override)
 *
 * Edit OMNI_BOARD_IP above and run `make` -> `./bin/mlx90640_simple_sample`,
 * or override at runtime: `./bin/mlx90640_simple_sample 192.168.0.7`
 * ============================================================================
 */

#include "omni_transparent.h"
#include "mlx90640_driver.h"
#include "thermal_utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef MLX_I2C_BUS
  #define MLX_I2C_BUS        1U         /* 1 = STM32 I2C1 (PB6/PB7), 2 = I2C2 (PB10/PB11) */
#endif
#ifndef MLX_EMISSIVITY
  #define MLX_EMISSIVITY     0.95f
#endif
#ifndef MLX_OUT_PREFIX
  #define MLX_OUT_PREFIX     "mlx90640_simple"
#endif

int main(int argc, char **argv)
{
    const char *host    = OMNI_BOARD_IP;
    uint16_t    port    = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp = (OMNI_USE_TCP != 0);
    uint8_t     bus     = (uint8_t)(MLX_I2C_BUS);

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)  port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc) use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--bus") == 0 && i + 1 < argc)   bus = (uint8_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [IP] [--ip|--host IP] [--port %u] [--proto udp|tcp] [--bus 1|2]\n",
                   argv[0], (unsigned)OMNI_BOARD_PORT);
            return 0;
        } else if (argv[i][0] != '-') {
            host = argv[i];
        }
    }

    /* 1. Connect to OmniPy board over Wi-Fi Z-Protocol */
    omni_device_t *dev = use_tcp
                         ? omni_connect_tcp(host, port)
                         : omni_connect_udp(host, port);
    if (!dev) {
        fprintf(stderr, "Failed to connect to %s:%u\n", host, (unsigned)port);
        return 1;
    }

    /* 2. Initialize MLX90640 (reads 832-word calibration EEPROM over I2C) */
    mlx90640_ctx_t mlx;
    omni_status_t st = mlx90640_init(&mlx, dev, bus, MLX90640_DEFAULT_ADDR, MLX90640_RATE_2HZ);
    if (st != OMNI_OK) {
        fprintf(stderr, "MLX90640 init failed: %s\n", omni_status_str(st));
        omni_disconnect(dev);
        return 2;
    }

    /* 3. Capture one calibrated 32x24 thermal frame */
    float temps_c[MLX90640_PIXELS];
    st = mlx90640_capture_frame(&mlx, MLX_EMISSIVITY, temps_c);
    if (st != OMNI_OK) {
        fprintf(stderr, "MLX90640 capture failed: %s\n", omni_status_str(st));
        omni_disconnect(dev);
        return 3;
    }

    /* 4. Print stats and save BMP + CSV */
    thermal_stats_t stats;
    thermal_compute_stats(temps_c, MLX90640_WIDTH, MLX90640_HEIGHT, &stats);
    printf("MLX90640 32x24 (%s:%u, I2C%u) | Vdd=%.2f V | Ta=%.2f C | Min=%.2f C | Max=%.2f C | Center=%.2f C\n",
           host, (unsigned)port, (unsigned)bus, mlx.vdd, mlx.ta_c, stats.min_c, stats.max_c, stats.center_c);

    char bmp_path[128], csv_path[128];
    snprintf(bmp_path, sizeof(bmp_path), "%s.bmp", MLX_OUT_PREFIX);
    snprintf(csv_path, sizeof(csv_path), "%s.csv", MLX_OUT_PREFIX);
    thermal_save_bmp(bmp_path, temps_c, MLX90640_WIDTH, MLX90640_HEIGHT,
                     THERMAL_PALETTE_CALIBRATED, 16);
    thermal_save_csv(csv_path, temps_c, MLX90640_WIDTH, MLX90640_HEIGHT);
    printf("Saved %s and %s\n", bmp_path, csv_path);

    omni_disconnect(dev);
    return 0;
}
