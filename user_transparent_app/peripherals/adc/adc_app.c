/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/adc_app <ip>` or `--ip <ip>` / `--host <ip>`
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

/* ============================================================================
 * OmniPy User Application — ADC Voltmeter, Dual-Channel Oscilloscope & Logger
 *
 * Hardware Mapping on OmniPy STM32F429 Gen3 (wifi_omnipy_v105C, Connector J5):
 *   - ADC1 : PC0 (ADC1_IN10) -> J5 Pins 5 & 6 (12-bit, 0.0 .. 3.3 V, 22 ohm R26)
 *   - ADC2 : PC1 (ADC2_IN11) -> J5 Pin 8      (12-bit, 0.0 .. 3.3 V, 22 ohm R27)
 *   - Temp : STM32F429 internal junction temperature sensor via ADC1
 *
 * Commands (`--cmd`):
 *   snapshot (default) : Read ADC1, ADC2, averaged voltages, dual raw, MCU temp
 *   burst              : High-speed capture (up to 512 smp / 200 kHz) + ASCII scope
 *   monitor            : Repeated live voltmeter readout + optional CSV logging
 *   temp               : STM32F429 internal junction temperature readout
 *
 * Examples:
 *   ./bin/adc_app
 *   ./bin/adc_app --cmd burst --ch 1 --rate 20000 --samples 256 --csv wave.csv
 *   ./bin/adc_app --cmd burst --ch both --rate 10000 --samples 128
 *   ./bin/adc_app --cmd monitor --count 10 --interval 250 --csv log.csv
 * ============================================================================ */

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

/* ---- Additional Compile-Time Defaults (override via config.opt or CLI) ---- */
#ifndef ADC_DEFAULT_CMD
  #define ADC_DEFAULT_CMD        "snapshot"  /* snapshot | burst | monitor | temp */
#endif
#ifndef ADC_DEFAULT_CH
  #define ADC_DEFAULT_CH         "1"         /* 1 | 2 | both */
#endif
#ifndef ADC_DEFAULT_RATE_HZ
  #define ADC_DEFAULT_RATE_HZ    10000U      /* 0 = max speed, or 50..200000 Hz */
#endif
#ifndef ADC_DEFAULT_SAMPLES
  #define ADC_DEFAULT_SAMPLES    256U        /* 1..512 (or 1..256 pairs for both) */
#endif
#ifndef ADC_DEFAULT_VREF_V
  #define ADC_DEFAULT_VREF_V     3.3f
#endif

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
           "  [IP] | --ip | --host <ip>  OmniPy board / emulator IP (default: %s)\n"
           "  --port <port>       Z-Protocol port (default: %u)\n"
           "  --proto <udp|tcp>   Transport protocol (default: %s)\n"
           "  --cmd <name>        snapshot | burst | monitor | temp (default: %s)\n"
           "  --ch <1|2|both>     Channel for burst capture (default: %s)\n"
           "  --rate <Hz>         Burst sample rate Hz, 0=max..200000 (default: %u)\n"
           "  --samples <N>       Burst sample count: 1..512 (both: 1..256 pairs)\n"
           "  --vref <V>          Reference voltage (default: %.2f V)\n"
           "  --count <N>         Iterations for monitor/temp (default: 5)\n"
           "  --interval <ms>     Delay between monitor readings (default: 250 ms)\n"
           "  --csv <file>        Export burst samples or monitor log to CSV\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
           OMNI_USE_TCP ? "tcp" : "udp", ADC_DEFAULT_CMD, ADC_DEFAULT_CH,
           (unsigned)ADC_DEFAULT_RATE_HZ, (double)ADC_DEFAULT_VREF_V);
}

static void print_bar(float volts, float vref)
{
    const int width = 28;
    float frac = (vref > 0.0f) ? (volts / vref) : 0.0f;
    if (frac < 0.0f) frac = 0.0f;
    if (frac > 1.0f) frac = 1.0f;
    int fill = (int)(frac * (float)width + 0.5f);
    putchar('[');
    for (int i = 0; i < width; i++) {
        putchar(i < fill ? '#' : '.');
    }
    putchar(']');
}

typedef struct {
    float min_v;
    float max_v;
    float mean_v;
    float vpp_v;
    float vrms_ac_v;
    float est_freq_hz;
} adc_stats_t;

static void compute_stats(const uint16_t *samples, uint16_t count,
                          float vref, uint32_t actual_rate_hz, adc_stats_t *out)
{
    memset(out, 0, sizeof(*out));
    if (count == 0U) return;

    double sum = 0.0;
    float mn = 1e9f, mx = -1e9f;
    for (uint16_t i = 0; i < count; i++) {
        float v = omni_adc_raw_to_volts(samples[i], vref);
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        sum += (double)v;
    }
    double mean = sum / (double)count;

    double sq = 0.0;
    for (uint16_t i = 0; i < count; i++) {
        double d = (double)omni_adc_raw_to_volts(samples[i], vref) - mean;
        sq += d * d;
    }

    out->min_v     = mn;
    out->max_v     = mx;
    out->mean_v    = (float)mean;
    out->vpp_v     = mx - mn;
    out->vrms_ac_v = (float)sqrt(sq / (double)count);

    /* Estimate fundamental frequency via rising zero-crossings around mean */
    if (actual_rate_hz > 0U && out->vpp_v > 0.05f && count >= 8U) {
        float hyst = out->vpp_v * 0.05f;
        int state = 0; /* -1 = below, +1 = above */
        int first_cross = -1, last_cross = -1, crossings = 0;
        for (uint16_t i = 0; i < count; i++) {
            float v = omni_adc_raw_to_volts(samples[i], vref);
            if (v < out->mean_v - hyst) {
                state = -1;
            } else if (v > out->mean_v + hyst) {
                if (state == -1) {
                    if (first_cross < 0) first_cross = (int)i;
                    last_cross = (int)i;
                    crossings++;
                }
                state = 1;
            }
        }
        if (crossings >= 2 && last_cross > first_cross) {
            double avg_period_smp = (double)(last_cross - first_cross) / (double)(crossings - 1);
            out->est_freq_hz = (float)((double)actual_rate_hz / avg_period_smp);
        }
    }
}

static void render_ascii_scope(const char *label, const uint16_t *samples,
                               uint16_t count, float vref)
{
    if (count == 0U) return;
    const int rows = 10;
    const int cols = 64;
    char grid[10][65];
    for (int r = 0; r < rows; r++) {
        memset(grid[r], ' ', (size_t)cols);
        grid[r][cols] = '\0';
    }

    int draw_cols = (count < (uint16_t)cols) ? (int)count : cols;
    for (int c = 0; c < draw_cols; c++) {
        uint16_t idx = (draw_cols > 1)
                       ? (uint16_t)(((uint32_t)c * (uint32_t)(count - 1U)) / (uint32_t)(draw_cols - 1))
                       : 0U;
        float v = omni_adc_raw_to_volts(samples[idx], vref);
        float norm = (vref > 0.0f) ? (v / vref) : 0.0f;
        if (norm < 0.0f) norm = 0.0f;
        if (norm > 1.0f) norm = 1.0f;
        int r = rows - 1 - (int)(norm * (float)(rows - 1) + 0.5f);
        if (r < 0) r = 0;
        if (r >= rows) r = rows - 1;
        grid[r][c] = '*';
    }

    printf("\n  --- %s ASCII Oscilloscope (0.00 V .. %.2f V, %u samples) ---\n",
           label, (double)vref, (unsigned)count);
    for (int r = 0; r < rows; r++) {
        float lvl = vref * (float)(rows - 1 - r) / (float)(rows - 1);
        printf("  %4.2fV |%s|\n", (double)lvl, grid[r]);
    }
    printf("        +----------------------------------------------------------------+\n");
}

static int cmd_snapshot(omni_device_t *dev, omni_adc1_t *adc1, omni_adc2_t *adc2, float vref)
{
    uint16_t raw1 = 0, raw2 = 0, mv1 = 0, mv2 = 0;
    float v1 = 0.0f, v2 = 0.0f, avg1 = 0.0f, avg2 = 0.0f;
    float temp_c = 0.0f;
    uint16_t temp_raw = 0;

    omni_status_t st = omni_adc1_read_raw(adc1, &raw1);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] ADC1 read_raw: %s\n", omni_status_str(st)); return 2; }
    st = omni_adc1_read_mv(adc1, &mv1);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] ADC1 read_mv: %s\n", omni_status_str(st)); return 2; }
    st = omni_adc1_read_voltage(adc1, &v1);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] ADC1 read_voltage: %s\n", omni_status_str(st)); return 2; }
    st = omni_adc1_read_averaged_voltage(adc1, 16U, &avg1);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] ADC1 read_averaged: %s\n", omni_status_str(st)); return 2; }

    st = omni_adc2_read_raw(adc2, &raw2);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] ADC2 read_raw: %s\n", omni_status_str(st)); return 2; }
    st = omni_adc2_read_mv(adc2, &mv2);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] ADC2 read_mv: %s\n", omni_status_str(st)); return 2; }
    st = omni_adc2_read_voltage(adc2, &v2);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] ADC2 read_voltage: %s\n", omni_status_str(st)); return 2; }
    st = omni_adc2_read_averaged_voltage(adc2, 16U, &avg2);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] ADC2 read_averaged: %s\n", omni_status_str(st)); return 2; }

    uint16_t dual1 = 0, dual2 = 0;
    st = omni_adc_dual_read_raw(dev, &dual1, &dual2);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] Dual ADC read: %s\n", omni_status_str(st)); return 2; }

    st = omni_adc_read_chip_temp_c(dev, &temp_c, &temp_raw);
    if (st != OMNI_OK) { fprintf(stderr, "[ERROR] Chip temp read: %s\n", omni_status_str(st)); return 2; }

    printf("  ADC1 (PC0 / J5.5-6) : raw=%4u | %4u mV | %5.3f V | 16xAvg=%5.3f V  ",
           (unsigned)raw1, (unsigned)mv1, (double)v1, (double)avg1);
    print_bar(v1, vref);
    printf("\n");

    printf("  ADC2 (PC1 / J5.8)   : raw=%4u | %4u mV | %5.3f V | 16xAvg=%5.3f V  ",
           (unsigned)raw2, (unsigned)mv2, (double)v2, (double)avg2);
    print_bar(v2, vref);
    printf("\n");

    printf("  Dual Sync Snapshot  : ADC1=%4u (%.3f V) | ADC2=%4u (%.3f V) | Delta=%+.3f V\n",
           (unsigned)dual1, (double)omni_adc_raw_to_volts(dual1, vref),
           (unsigned)dual2, (double)omni_adc_raw_to_volts(dual2, vref),
           (double)(omni_adc_raw_to_volts(dual1, vref) - omni_adc_raw_to_volts(dual2, vref)));

    printf("  STM32F429 Die Temp  : %.2f C (raw=%u)\n", (double)temp_c, (unsigned)temp_raw);
    return 0;
}

static int cmd_burst(omni_device_t *dev, omni_adc1_t *adc1, omni_adc2_t *adc2,
                     const char *ch_str, uint32_t rate_hz, uint16_t samples,
                     float vref, const char *csv_path)
{
    omni_adc_burst_info_t info;
    memset(&info, 0, sizeof(info));

    if (strcmp(ch_str, "both") == 0) {
        if (samples > OMNI_ADC_MAX_BURST / 2U) samples = OMNI_ADC_MAX_BURST / 2U;
        uint16_t s1[OMNI_ADC_MAX_BURST / 2U];
        uint16_t s2[OMNI_ADC_MAX_BURST / 2U];
        omni_status_t st = omni_adc_dual_read_burst(dev, s1, s2, samples, rate_hz, &info);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] Dual burst capture failed: %s\n", omni_status_str(st));
            return 2;
        }
        adc_stats_t st1, st2;
        compute_stats(s1, info.count, vref, info.actual_rate_hz, &st1);
        compute_stats(s2, info.count, vref, info.actual_rate_hz, &st2);

        printf("  Dual Burst Captured : %u pairs | Actual Rate=%u Hz/ch | Duration=%u us\n",
               (unsigned)info.count, (unsigned)info.actual_rate_hz, (unsigned)info.duration_us);
        printf("  ADC1 Stats          : Min=%.3fV Max=%.3fV Mean=%.3fV Vpp=%.3fV Vrms(AC)=%.3fV Freq~=%.1fHz\n",
               (double)st1.min_v, (double)st1.max_v, (double)st1.mean_v,
               (double)st1.vpp_v, (double)st1.vrms_ac_v, (double)st1.est_freq_hz);
        printf("  ADC2 Stats          : Min=%.3fV Max=%.3fV Mean=%.3fV Vpp=%.3fV Vrms(AC)=%.3fV Freq~=%.1fHz\n",
               (double)st2.min_v, (double)st2.max_v, (double)st2.mean_v,
               (double)st2.vpp_v, (double)st2.vrms_ac_v, (double)st2.est_freq_hz);

        render_ascii_scope("ADC1 (PC0)", s1, info.count, vref);
        render_ascii_scope("ADC2 (PC1)", s2, info.count, vref);

        if (csv_path) {
            FILE *fp = fopen(csv_path, "w");
            if (!fp) { fprintf(stderr, "[ERROR] Cannot open %s\n", csv_path); return 3; }
            fprintf(fp, "index,time_us,adc1_raw,adc1_volts,adc2_raw,adc2_volts\n");
            for (uint16_t i = 0; i < info.count; i++) {
                double t_us = (info.actual_rate_hz > 0U)
                              ? ((double)i * 1000000.0 / (double)info.actual_rate_hz) : (double)i;
                fprintf(fp, "%u,%.2f,%u,%.5f,%u,%.5f\n",
                        (unsigned)i, t_us,
                        (unsigned)s1[i], (double)omni_adc_raw_to_volts(s1[i], vref),
                        (unsigned)s2[i], (double)omni_adc_raw_to_volts(s2[i], vref));
            }
            fclose(fp);
            printf("  Exported CSV        : %s (%u pairs)\n", csv_path, (unsigned)info.count);
        }
        return 0;
    }

    if (samples > OMNI_ADC_MAX_BURST) samples = OMNI_ADC_MAX_BURST;
    uint16_t buf[OMNI_ADC_MAX_BURST];
    bool use_ch2 = (strcmp(ch_str, "2") == 0);
    omni_status_t st;
    if (use_ch2) {
        omni_adc2_set_sample_rate(adc2, rate_hz);
        st = omni_adc2_capture_burst(adc2, buf, samples, &info);
    } else {
        omni_adc1_set_sample_rate(adc1, rate_hz);
        st = omni_adc1_capture_burst(adc1, buf, samples, &info);
    }
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] ADC%d burst capture failed: %s\n",
                use_ch2 ? 2 : 1, omni_status_str(st));
        return 2;
    }

    adc_stats_t stats;
    compute_stats(buf, info.count, vref, info.actual_rate_hz, &stats);
    printf("  ADC%d Burst Captured : %u samples | Actual Rate=%u Hz | Duration=%u us\n",
           use_ch2 ? 2 : 1, (unsigned)info.count,
           (unsigned)info.actual_rate_hz, (unsigned)info.duration_us);
    printf("  Signal Stats        : Min=%.3fV | Max=%.3fV | Mean=%.3fV | Vpp=%.3fV | Vrms(AC)=%.3fV | EstFreq=%.1f Hz\n",
           (double)stats.min_v, (double)stats.max_v, (double)stats.mean_v,
           (double)stats.vpp_v, (double)stats.vrms_ac_v, (double)stats.est_freq_hz);

    render_ascii_scope(use_ch2 ? "ADC2 (PC1 / J5.8)" : "ADC1 (PC0 / J5.5-6)",
                       buf, info.count, vref);

    if (csv_path) {
        FILE *fp = fopen(csv_path, "w");
        if (!fp) { fprintf(stderr, "[ERROR] Cannot open %s\n", csv_path); return 3; }
        fprintf(fp, "index,time_us,raw_12bit,volts\n");
        for (uint16_t i = 0; i < info.count; i++) {
            double t_us = (info.actual_rate_hz > 0U)
                          ? ((double)i * 1000000.0 / (double)info.actual_rate_hz) : (double)i;
            fprintf(fp, "%u,%.2f,%u,%.5f\n",
                    (unsigned)i, t_us, (unsigned)buf[i],
                    (double)omni_adc_raw_to_volts(buf[i], vref));
        }
        fclose(fp);
        printf("  Exported CSV        : %s (%u samples)\n", csv_path, (unsigned)info.count);
    }
    return 0;
}

static int cmd_monitor(omni_device_t *dev, int count, uint32_t interval_ms,
                       float vref, const char *csv_path)
{
    FILE *fp = NULL;
    if (csv_path) {
        fp = fopen(csv_path, "w");
        if (!fp) { fprintf(stderr, "[ERROR] Cannot open %s\n", csv_path); return 3; }
        fprintf(fp, "sample,adc1_raw,adc1_volts,adc2_raw,adc2_volts,diff_volts,chip_temp_c\n");
    }

    printf("  %-5s | %-15s | %-15s | %-9s | %-8s\n",
           "Iter", "ADC1 (PC0)", "ADC2 (PC1)", "Delta", "DieTemp");
    printf("  ------+-----------------+-----------------+-----------+---------\n");

    for (int i = 0; i < count; i++) {
        uint16_t r1 = 0, r2 = 0;
        float temp_c = 0.0f;
        omni_status_t st = omni_adc_dual_read_raw(dev, &r1, &r2);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] Dual read failed at #%d: %s\n", i, omni_status_str(st));
            if (fp) fclose(fp);
            return 2;
        }
        if (omni_adc_read_chip_temp_c(dev, &temp_c, NULL) != OMNI_OK) temp_c = 0.0f;
        float v1 = omni_adc_raw_to_volts(r1, vref);
        float v2 = omni_adc_raw_to_volts(r2, vref);
        printf("  #%-4d | %4u (%6.3f V) | %4u (%6.3f V) | %+7.3f V | %6.2f C\n",
               i + 1, (unsigned)r1, (double)v1, (unsigned)r2, (double)v2,
               (double)(v1 - v2), (double)temp_c);
        if (fp) {
            fprintf(fp, "%d,%u,%.5f,%u,%.5f,%.5f,%.2f\n",
                    i + 1, (unsigned)r1, (double)v1, (unsigned)r2, (double)v2,
                    (double)(v1 - v2), (double)temp_c);
        }
        if (i + 1 < count && interval_ms > 0U) omni_sleep_ms(interval_ms);
    }

    if (fp) {
        fclose(fp);
        printf("  Saved log CSV: %s\n", csv_path);
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *host        = OMNI_BOARD_IP;
    uint16_t    port        = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp     = (OMNI_USE_TCP != 0);
    const char *cmd         = ADC_DEFAULT_CMD;
    const char *ch_str      = ADC_DEFAULT_CH;
    uint32_t    rate_hz     = (uint32_t)(ADC_DEFAULT_RATE_HZ);
    uint16_t    samples     = (uint16_t)(ADC_DEFAULT_SAMPLES);
    float       vref        = (float)(ADC_DEFAULT_VREF_V);
    int         count       = 5;
    uint32_t    interval_ms = 250U;
    const char *csv_path    = NULL;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)     port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)    use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc)      cmd = argv[++i];
        else if (strcmp(argv[i], "--ch") == 0 && i + 1 < argc)       ch_str = argv[++i];
        else if (strcmp(argv[i], "--rate") == 0 && i + 1 < argc)     rate_hz = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--samples") == 0 && i + 1 < argc)  samples = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--vref") == 0 && i + 1 < argc)     vref = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--count") == 0 && i + 1 < argc)    count = atoi(argv[++i]);
        else if (strcmp(argv[i], "--interval") == 0 && i + 1 < argc) interval_ms = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--csv") == 0 && i + 1 < argc)      csv_path = argv[++i];
        else if (is_ipv4_arg(argv[i]))                               host = argv[i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    printf("===================================================================\n");
    printf("  OmniPy ADC Voltmeter & Oscilloscope (ADC1=PC0/J5.5-6, ADC2=PC1/J5.8)\n");
    printf("===================================================================\n");
    printf("Target : %s://%s:%u | Cmd: %s | Vref: %.2f V\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, cmd, (double)vref);

    omni_device_t *dev = use_tcp ? omni_connect_tcp(host, port) : omni_connect_udp(host, port);
    if (!dev) {
        fprintf(stderr, "[ERROR] Failed to connect to %s:%u\n", host, (unsigned)port);
        return 1;
    }

    char ver[128] = {0};
    if (omni_get_version(dev, ver, sizeof(ver)) == OMNI_OK) {
        printf("Board  : %s\n\n", ver);
    }

    omni_adc1_t adc1;
    omni_adc2_t adc2;
    omni_adc1_open(&adc1, dev, rate_hz, vref);
    omni_adc2_open(&adc2, dev, rate_hz, vref);

    int rc = 0;
    if (strcmp(cmd, "snapshot") == 0) {
        rc = cmd_snapshot(dev, &adc1, &adc2, vref);
    } else if (strcmp(cmd, "burst") == 0) {
        rc = cmd_burst(dev, &adc1, &adc2, ch_str, rate_hz, samples, vref, csv_path);
    } else if (strcmp(cmd, "monitor") == 0) {
        rc = cmd_monitor(dev, count > 0 ? count : 1, interval_ms, vref, csv_path);
    } else if (strcmp(cmd, "temp") == 0) {
        for (int i = 0; i < (count > 0 ? count : 1); i++) {
            float tc = 0.0f;
            uint16_t raw = 0;
            omni_status_t st = omni_adc_read_chip_temp_c(dev, &tc, &raw);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] Temp read failed: %s\n", omni_status_str(st));
                rc = 2;
                break;
            }
            printf("  #%d STM32F429 Junction Temp: %.2f C (raw=%u)\n", i + 1, (double)tc, (unsigned)raw);
            if (i + 1 < count && interval_ms > 0U) omni_sleep_ms(interval_ms);
        }
    } else {
        fprintf(stderr, "[ERROR] Unknown --cmd '%s'\n", cmd);
        print_usage(argv[0]);
        rc = 1;
    }

    omni_disconnect(dev);
    return rc;
}
