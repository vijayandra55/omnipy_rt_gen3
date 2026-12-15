/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/flir_simple_sample <ip>` or `--ip <ip>` / `--host <ip>`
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
 * FLIR Lepton Quick-Start Sample (Minimal Starter with Optional IP Override)
 *
 * Edit OMNI_BOARD_IP above and run `make` -> `./bin/flir_simple_sample`,
 * or override at runtime: `./bin/flir_simple_sample 192.168.0.7`
 * ============================================================================
 */

#include "omni_transparent.h"
#include "thermal_utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef FLIR_OUT_PREFIX
  #define FLIR_OUT_PREFIX    "flir_simple"
#endif
#ifndef FLIR_IMAGE_SCALE
  #define FLIR_IMAGE_SCALE   4          /* 4 -> 320x240 image */
#endif

int main(int argc, char **argv)
{
    const char *host    = OMNI_BOARD_IP;
    uint16_t    port    = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp = (OMNI_USE_TCP != 0);

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)  port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc) use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [IP] [--ip|--host IP] [--port %u] [--proto udp|tcp]\n",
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

    /* 2. Pull one 80x60 thermal frame */
    uint16_t pixels[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT];
    omni_flir_frame_meta_t meta;
    omni_status_t st = omni_flir_pull_frame(dev, pixels, &meta);
    if (st != OMNI_OK) {
        fprintf(stderr, "FLIR frame capture failed: %s\n", omni_status_str(st));
        omni_disconnect(dev);
        return 2;
    }

    /* 3. Convert radiometric centi-Kelvin pixels to Celsius */
    float temps_c[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT];
    for (size_t i = 0; i < OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT; i++) {
        temps_c[i] = (float)pixels[i] * 0.01f - 273.15f;
    }

    /* 4. Print stats and save BMP + CSV */
    thermal_stats_t stats;
    thermal_compute_stats(temps_c, OMNI_FLIR_WIDTH, OMNI_FLIR_HEIGHT, &stats);
    printf("FLIR 80x60 Frame #%u (%s:%u) | Min=%.2f C | Max=%.2f C | Avg=%.2f C | Center=%.2f C\n",
           meta.frame_seq, host, (unsigned)port, stats.min_c, stats.max_c, stats.avg_c, stats.center_c);

    char bmp_path[128], csv_path[128];
    snprintf(bmp_path, sizeof(bmp_path), "%s.bmp", FLIR_OUT_PREFIX);
    snprintf(csv_path, sizeof(csv_path), "%s.csv", FLIR_OUT_PREFIX);
    thermal_save_bmp(bmp_path, temps_c, OMNI_FLIR_WIDTH, OMNI_FLIR_HEIGHT,
                     THERMAL_PALETTE_CALIBRATED, FLIR_IMAGE_SCALE);
    thermal_save_csv(csv_path, temps_c, OMNI_FLIR_WIDTH, OMNI_FLIR_HEIGHT);
    printf("Saved %s and %s\n", bmp_path, csv_path);

    omni_disconnect(dev);
    return 0;
}
