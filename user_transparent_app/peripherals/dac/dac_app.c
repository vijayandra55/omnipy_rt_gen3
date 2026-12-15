/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/dac_app <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — DAC Precision Voltage Source & DDS Signal Generator
 *
 * Hardware Mapping on OmniPy STM32F429 Gen3 (wifi_omnipy_v105C, Connector J5):
 *   - DAC1 : PA4 (DAC_OUT1) -> J5 Pins 4 & 7 (22 ohm R25; silkscreen "DAC2")
 *   - DAC2 : PA5 (DAC_OUT2) -> J5 Pin 2      (22 ohm R24; silkscreen "DAC1")
 *   - 12-bit discrete output (0..4095 -> 0.000..3.300 V)
 *   - Hardware TIM6 DDS waveform engine (50 kHz HW / 2 kHz QEMU):
 *     DC, Sine, Square/PWM, Triangle, Sawtooth, Rev-Sawtooth, 256-pt Custom LUT
 *
 * Commands (`--cmd`):
 *   dc (default) : Set static voltage on DAC1/DAC2 and verify register readback
 *   wave         : Start TIM6 DDS waveform (sine|square|triangle|sawtooth|revsaw|dc)
 *   custom       : Load & play 256-pt arbitrary LUT (preset or CSV file)
 *   sweep        : Discrete voltage ramp (0.0 V -> 3.3 V -> 0.0 V)
 *   loopback     : Self-test DAC->ADC loopback (static levels + DDS sine burst)
 *   status       : Query live DAC registers & DDS generator status
 *   stop         : Stop DDS waveform and/or DAC channel output
 *
 * Examples:
 *   ./bin/dac_app
 *   ./bin/dac_app --cmd dc --ch both --volts 1.25 --volts2 2.50
 *   ./bin/dac_app --cmd wave --ch 1 --shape sine --freq 1000 --amp 2.4 --offset 1.65
 *   ./bin/dac_app --cmd custom --ch 1 --preset ecg --freq 250
 *   ./bin/dac_app --cmd loopback
 * ============================================================================ */

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
  #define M_PI 3.14159265358979323846
#endif

/* ---- Additional Compile-Time Defaults (override via config.opt or CLI) ---- */
#ifndef DAC_DEFAULT_CMD
  #define DAC_DEFAULT_CMD        "dc"
#endif
#ifndef DAC_DEFAULT_CH
  #define DAC_DEFAULT_CH         "1"         /* 1 | 2 | both */
#endif
#ifndef DAC_DEFAULT_VOLTS
  #define DAC_DEFAULT_VOLTS      1.65f
#endif
#ifndef DAC_DEFAULT_VOLTS2
  #define DAC_DEFAULT_VOLTS2     2.50f
#endif
#ifndef DAC_DEFAULT_SHAPE
  #define DAC_DEFAULT_SHAPE      "sine"
#endif
#ifndef DAC_DEFAULT_FREQ_HZ
  #define DAC_DEFAULT_FREQ_HZ    500.0f
#endif

static uint8_t parse_channel(const char *s)
{
    if (!s) return 1U;
    if (strcmp(s, "2") == 0) return 2U;
    if (strcmp(s, "both") == 0 || strcmp(s, "3") == 0 || strcmp(s, "dual") == 0) return 3U;
    return 1U;
}

static const char *shape_name(omni_dac_wave_shape_t s)
{
    switch (s) {
    case OMNI_DAC_WAVE_DC:           return "DC";
    case OMNI_DAC_WAVE_SINE:         return "SINE";
    case OMNI_DAC_WAVE_SQUARE:       return "SQUARE";
    case OMNI_DAC_WAVE_TRIANGLE:     return "TRIANGLE";
    case OMNI_DAC_WAVE_SAWTOOTH:     return "SAWTOOTH";
    case OMNI_DAC_WAVE_REV_SAWTOOTH: return "REV_SAWTOOTH";
    case OMNI_DAC_WAVE_CUSTOM:       return "CUSTOM_LUT";
    default:                         return "UNKNOWN";
    }
}

static bool parse_shape(const char *s, omni_dac_wave_shape_t *out)
{
    if (!s || !out) return false;
    if (strcmp(s, "dc") == 0)                                     { *out = OMNI_DAC_WAVE_DC; return true; }
    if (strcmp(s, "sine") == 0)                                   { *out = OMNI_DAC_WAVE_SINE; return true; }
    if (strcmp(s, "square") == 0 || strcmp(s, "pwm") == 0)        { *out = OMNI_DAC_WAVE_SQUARE; return true; }
    if (strcmp(s, "triangle") == 0 || strcmp(s, "tri") == 0)      { *out = OMNI_DAC_WAVE_TRIANGLE; return true; }
    if (strcmp(s, "sawtooth") == 0 || strcmp(s, "saw") == 0)      { *out = OMNI_DAC_WAVE_SAWTOOTH; return true; }
    if (strcmp(s, "revsaw") == 0 || strcmp(s, "rev_saw") == 0)    { *out = OMNI_DAC_WAVE_REV_SAWTOOTH; return true; }
    return false;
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
           "  [IP] | --ip | --host <ip>  OmniPy board / emulator IP (default: %s)\n"
           "  --port <port>        Z-Protocol port (default: %u)\n"
           "  --proto <udp|tcp>    Transport protocol (default: %s)\n"
           "  --cmd <name>         dc | wave | custom | sweep | loopback | status | stop\n"
           "  --ch <1|2|both>      DAC channel: 1=PA4, 2=PA5, both (default: %s)\n"
           "  --volts <V>          DC voltage for DAC1/selected ch (default: %.2f V)\n"
           "  --volts2 <V>         DC voltage for DAC2 in --ch both (default: %.2f V)\n"
           "  --mv <mV>            DC output in millivolts (0..3300)\n"
           "  --raw <0..4095>      DC output in 12-bit raw counts\n"
           "  --shape <name>       dc | sine | square | triangle | sawtooth | revsaw\n"
           "  --freq <Hz>          Waveform frequency Hz (default: %.1f)\n"
           "  --amp <Vpp>          Waveform peak-to-peak amplitude V (default: 2.2)\n"
           "  --offset <V>         Waveform DC center offset V (default: 1.65)\n"
           "  --duty <%%>           Square wave duty cycle 0.1..99.9 (default: 50.0)\n"
           "  --phase <deg>        Initial phase 0..359.9 deg (default: 0.0)\n"
           "  --duration <ms>      Auto-stop duration ms, 0=continuous (default: 0)\n"
           "  --preset <name>      Custom LUT preset: harmonic | sinc | ecg | exp\n"
           "  --lut <file>         Custom LUT file (one voltage or raw count per line)\n"
           "  --steps <N>          Sweep steps (default: 10)\n"
           "  --dwell <ms>         Sweep dwell per step ms (default: 100)\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
           OMNI_USE_TCP ? "tcp" : "udp", DAC_DEFAULT_CH,
           (double)DAC_DEFAULT_VOLTS, (double)DAC_DEFAULT_VOLTS2,
           (double)DAC_DEFAULT_FREQ_HZ);
}

static void print_wave_status(const omni_dac_wave_status_t *ws)
{
    printf("  DDS Status          : active=%s | CH1=%s | CH2=%s | shape=%s\n",
           ws->active ? "YES" : "NO",
           ws->ch1_running ? "RUN" : "IDLE",
           ws->ch2_running ? "RUN" : "IDLE",
           shape_name(ws->shape));
    printf("  DDS Timing / Live   : freq=%.3f Hz | DDS rate=%u Hz | live DAC1=%u (%.3f V) | DAC2=%u (%.3f V)\n",
           (double)ws->freq_hz, (unsigned)ws->dds_sample_rate_hz,
           (unsigned)ws->live_raw_dac1, (double)omni_dac_raw_to_volts(ws->live_raw_dac1),
           (unsigned)ws->live_raw_dac2, (double)omni_dac_raw_to_volts(ws->live_raw_dac2));
}

static uint16_t generate_preset_lut(const char *preset, uint16_t *lut, uint16_t n)
{
    for (uint16_t i = 0; i < n; i++) {
        double t = (double)i / (double)n; /* 0.0 .. 1.0 */
        double v = 1.65;
        if (strcmp(preset, "sinc") == 0) {
            double x = (t - 0.5) * 6.0 * M_PI;
            double s = (fabs(x) < 1e-6) ? 1.0 : sin(x) / x;
            v = 1.65 + 1.35 * s;
        } else if (strcmp(preset, "ecg") == 0) {
            /* Synthetic P-QRS-T cardiac waveform */
            double p  =  0.20 * exp(-pow((t - 0.18) / 0.035, 2.0));
            double q  = -0.25 * exp(-pow((t - 0.34) / 0.012, 2.0));
            double r  =  1.45 * exp(-pow((t - 0.38) / 0.014, 2.0));
            double s  = -0.40 * exp(-pow((t - 0.42) / 0.014, 2.0));
            double tw =  0.40 * exp(-pow((t - 0.62) / 0.055, 2.0));
            v = 1.15 + p + q + r + s + tw;
        } else if (strcmp(preset, "exp") == 0) {
            v = 0.25 + 2.80 * exp(-4.5 * t);
        } else {
            /* "harmonic": fundamental + 3rd + 5th harmonic */
            v = 1.65 + 0.90 * sin(2.0 * M_PI * t)
                     + 0.35 * sin(6.0 * M_PI * t)
                     + 0.15 * sin(10.0 * M_PI * t);
        }
        lut[i] = omni_dac_volts_to_raw((float)v);
    }
    return n;
}

static uint16_t load_lut_file(const char *path, uint16_t *lut, uint16_t max_n)
{
    FILE *fp = fopen(path, "r");
    if (!fp) return 0U;
    uint16_t n = 0U;
    char line[128];
    while (n < max_n && fgets(line, sizeof(line), fp)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '#' || *p == '\r' || *p == '\n') continue;
        double val = strtod(p, NULL);
        if (val <= 3.35 && strchr(p, '.') != NULL) {
            lut[n++] = omni_dac_volts_to_raw((float)val);
        } else {
            if (val < 0.0) val = 0.0;
            if (val > 4095.0) val = 4095.0;
            lut[n++] = (uint16_t)(val + 0.5);
        }
    }
    fclose(fp);
    return n;
}

static int cmd_loopback(omni_device_t *dev)
{
    static const float test_v[5] = { 0.30f, 0.95f, 1.65f, 2.40f, 3.00f };
    printf("  [1/2] Static DC DAC1/DAC2 -> ADC1/ADC2 verification:\n");
    printf("        (On real board, jumper J5.4 DAC1 <-> J5.5 ADC1 and J5.2 DAC2 <-> J5.8 ADC2)\n\n");

    omni_status_t st = omni_dac_ch_start(dev, 3U);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] DAC start failed: %s\n", omni_status_str(st));
        return 2;
    }

    omni_adc1_t adc1;
    omni_adc2_t adc2;
    omni_adc1_open(&adc1, dev, 20000U, 3.3f);
    omni_adc2_open(&adc2, dev, 20000U, 3.3f);

    float max_err_mv = 0.0f;
    for (int i = 0; i < 5; i++) {
        float v1_set = test_v[i];
        float v2_set = test_v[4 - i];
        st = omni_dac_dual_write_voltage(dev, v1_set, v2_set);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] DAC write failed: %s\n", omni_status_str(st));
            return 2;
        }
        omni_sleep_ms(20U);

        float v1_meas = 0.0f, v2_meas = 0.0f;
        st = omni_adc1_read_voltage(&adc1, &v1_meas);
        if (st == OMNI_OK) st = omni_adc2_read_voltage(&adc2, &v2_meas);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] ADC read failed: %s\n", omni_status_str(st));
            return 2;
        }
        float e1 = fabsf(v1_meas - v1_set) * 1000.0f;
        float e2 = fabsf(v2_meas - v2_set) * 1000.0f;
        if (e1 > max_err_mv) max_err_mv = e1;
        if (e2 > max_err_mv) max_err_mv = e2;
        printf("    Step %d: DAC1=%.2fV -> ADC1=%.3fV (err=%5.1f mV) | DAC2=%.2fV -> ADC2=%.3fV (err=%5.1f mV)\n",
               i + 1, (double)v1_set, (double)v1_meas, (double)e1,
               (double)v2_set, (double)v2_meas, (double)e2);
    }

    printf("\n  [2/2] TIM6 DDS Sine Wave (500 Hz, 2.2 Vpp @ 1.65 V) -> ADC1 20 kHz Burst:\n");
    st = omni_dac1_wave_sine(dev, 500.0f, 2.2f, 1.65f);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] DAC1 wave_sine failed: %s\n", omni_status_str(st));
        return 2;
    }
    omni_sleep_ms(30U);

    uint16_t buf[256];
    omni_adc_burst_info_t binfo;
    memset(&binfo, 0, sizeof(binfo));
    st = omni_adc1_capture_burst(&adc1, buf, 256U, &binfo);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] ADC1 burst failed: %s\n", omni_status_str(st));
        omni_dac_dual_wave_stop(dev);
        return 2;
    }

    float mn = 3.3f, mx = 0.0f;
    for (uint16_t i = 0; i < binfo.count; i++) {
        float v = omni_adc_raw_to_volts(buf[i], 3.3f);
        if (v < mn) mn = v;
        if (v > mx) mx = v;
    }
    printf("    Captured %u samples @ %u Hz: Min=%.3f V | Max=%.3f V | Measured Vpp=%.3f V (expected ~2.200 V)\n",
           (unsigned)binfo.count, (unsigned)binfo.actual_rate_hz,
           (double)mn, (double)mx, (double)(mx - mn));

    omni_dac_dual_wave_stop(dev);
    omni_dac_dual_write_voltage(dev, 1.65f, 1.65f);

    printf("    Max DC loopback error: %.1f mV\n", (double)max_err_mv);
    return 0;
}

int main(int argc, char **argv)
{
    const char *host       = OMNI_BOARD_IP;
    uint16_t    port       = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp    = (OMNI_USE_TCP != 0);
    const char *cmd        = DAC_DEFAULT_CMD;
    const char *ch_str     = DAC_DEFAULT_CH;
    float       volts      = (float)(DAC_DEFAULT_VOLTS);
    float       volts2     = (float)(DAC_DEFAULT_VOLTS2);
    int         explicit_mv  = -1;
    int         explicit_raw = -1;
    const char *shape_str  = DAC_DEFAULT_SHAPE;
    float       freq_hz    = (float)(DAC_DEFAULT_FREQ_HZ);
    float       amp_vpp    = 2.2f;
    float       offset_v   = 1.65f;
    float       duty_pct   = 50.0f;
    float       phase_deg  = 0.0f;
    uint32_t    duration_ms = 0U;
    const char *preset     = "harmonic";
    const char *lut_file   = NULL;
    int         steps      = 10;
    uint32_t    dwell_ms   = 100U;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)     port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)    use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc)      cmd = argv[++i];
        else if (strcmp(argv[i], "--ch") == 0 && i + 1 < argc)       ch_str = argv[++i];
        else if (strcmp(argv[i], "--volts") == 0 && i + 1 < argc)    volts = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--volts2") == 0 && i + 1 < argc)   volts2 = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--mv") == 0 && i + 1 < argc)       explicit_mv = atoi(argv[++i]);
        else if (strcmp(argv[i], "--raw") == 0 && i + 1 < argc)      explicit_raw = atoi(argv[++i]);
        else if (strcmp(argv[i], "--shape") == 0 && i + 1 < argc)    shape_str = argv[++i];
        else if (strcmp(argv[i], "--freq") == 0 && i + 1 < argc)     freq_hz = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--amp") == 0 && i + 1 < argc)      amp_vpp = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--offset") == 0 && i + 1 < argc)   offset_v = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--duty") == 0 && i + 1 < argc)     duty_pct = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--phase") == 0 && i + 1 < argc)    phase_deg = (float)atof(argv[++i]);
        else if (strcmp(argv[i], "--duration") == 0 && i + 1 < argc) duration_ms = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--preset") == 0 && i + 1 < argc)   preset = argv[++i];
        else if (strcmp(argv[i], "--lut") == 0 && i + 1 < argc)      lut_file = argv[++i];
        else if (strcmp(argv[i], "--steps") == 0 && i + 1 < argc)    steps = atoi(argv[++i]);
        else if (strcmp(argv[i], "--dwell") == 0 && i + 1 < argc)    dwell_ms = (uint32_t)atoi(argv[++i]);
        else if (is_ipv4_arg(argv[i]))                               host = argv[i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    uint8_t ch = parse_channel(ch_str);

    printf("===================================================================\n");
    printf("  OmniPy DAC Voltage Source & TIM6 DDS Generator (PA4=DAC1, PA5=DAC2)\n");
    printf("===================================================================\n");
    printf("Target : %s://%s:%u | Cmd: %s | Channel: %s\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, cmd, ch_str);

    omni_device_t *dev = use_tcp ? omni_connect_tcp(host, port) : omni_connect_udp(host, port);
    if (!dev) {
        fprintf(stderr, "[ERROR] Failed to connect to %s:%u\n", host, (unsigned)port);
        return 1;
    }

    char ver[128] = {0};
    if (omni_get_version(dev, ver, sizeof(ver)) == OMNI_OK) {
        printf("Board  : %s\n\n", ver);
    }

    int rc = 0;
    omni_status_t st = OMNI_OK;

    if (strcmp(cmd, "dc") == 0) {
        st = omni_dac_ch_start(dev, ch);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] DAC start failed: %s\n", omni_status_str(st));
            rc = 2;
        } else {
            if (ch == 3U) {
                uint16_t r1 = (explicit_raw >= 0) ? (uint16_t)explicit_raw :
                              (explicit_mv  >= 0) ? omni_dac_volts_to_raw((float)explicit_mv / 1000.0f) :
                                                    omni_dac_volts_to_raw(volts);
                uint16_t r2 = omni_dac_volts_to_raw(volts2);
                st = omni_dac_ch_write_raw(dev, 3U, r1, r2);
            } else if (ch == 2U) {
                if (explicit_raw >= 0)      st = omni_dac2_write_raw(dev, (uint16_t)explicit_raw);
                else if (explicit_mv >= 0)  st = omni_dac2_write_mv(dev, (uint16_t)explicit_mv);
                else                        st = omni_dac2_write_voltage(dev, volts);
            } else {
                if (explicit_raw >= 0)      st = omni_dac1_write_raw(dev, (uint16_t)explicit_raw);
                else if (explicit_mv >= 0)  st = omni_dac1_write_mv(dev, (uint16_t)explicit_mv);
                else                        st = omni_dac1_write_voltage(dev, volts);
            }
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] DAC write failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                uint16_t rb1 = 0, rb2 = 0;
                st = omni_dac_ch_read_raw(dev, 3U, &rb1, &rb2);
                if (st == OMNI_OK) {
                    printf("  DAC1 (PA4 / J5.4,7) : raw=%4u -> %.3f V\n",
                           (unsigned)rb1, (double)omni_dac_raw_to_volts(rb1));
                    printf("  DAC2 (PA5 / J5.2)   : raw=%4u -> %.3f V\n",
                           (unsigned)rb2, (double)omni_dac_raw_to_volts(rb2));
                } else {
                    fprintf(stderr, "[ERROR] DAC readback failed: %s\n", omni_status_str(st));
                    rc = 2;
                }
            }
        }
    } else if (strcmp(cmd, "wave") == 0) {
        omni_dac_wave_shape_t shape = OMNI_DAC_WAVE_SINE;
        if (!parse_shape(shape_str, &shape)) {
            fprintf(stderr, "[ERROR] Unknown --shape '%s'\n", shape_str);
            rc = 1;
        } else {
            omni_dac_wave_config_t cfg;
            memset(&cfg, 0, sizeof(cfg));
            cfg.shape       = shape;
            cfg.freq_hz     = freq_hz;
            cfg.amp_vpp     = amp_vpp;
            cfg.offset_v    = offset_v;
            cfg.duty_pct    = duty_pct;
            cfg.phase_deg   = phase_deg;
            cfg.duration_ms = duration_ms;

            st = omni_dac_ch_wave_start(dev, ch, &cfg);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] DAC wave start failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  Started %s wave on ch=%u: %.2f Hz | %.2f Vpp | offset=%.2f V | duty=%.1f%% | phase=%.1f deg\n",
                       shape_name(shape), (unsigned)ch, (double)freq_hz, (double)amp_vpp,
                       (double)offset_v, (double)duty_pct, (double)phase_deg);
                omni_dac_wave_status_t ws;
                if (omni_dac_ch_wave_status(dev, ch, &ws) == OMNI_OK) {
                    print_wave_status(&ws);
                }
            }
        }
    } else if (strcmp(cmd, "custom") == 0) {
        uint16_t lut[OMNI_DAC_MAX_LUT_POINTS];
        uint16_t n = 0U;
        if (lut_file) {
            n = load_lut_file(lut_file, lut, OMNI_DAC_MAX_LUT_POINTS);
            if (n < 2U) {
                fprintf(stderr, "[ERROR] Failed to load >=2 LUT samples from '%s'\n", lut_file);
                rc = 1;
            }
        } else {
            n = generate_preset_lut(preset, lut, OMNI_DAC_MAX_LUT_POINTS);
        }
        if (rc == 0) {
            st = omni_dac_ch_wave_start_custom(dev, ch, freq_hz, lut, n, phase_deg, duration_ms);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] Custom LUT start failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  Loaded %u-point custom LUT (%s) on ch=%u @ %.2f Hz\n",
                       (unsigned)n, lut_file ? lut_file : preset, (unsigned)ch, (double)freq_hz);
                omni_dac_wave_status_t ws;
                if (omni_dac_ch_wave_status(dev, ch, &ws) == OMNI_OK) {
                    print_wave_status(&ws);
                }
            }
        }
    } else if (strcmp(cmd, "sweep") == 0) {
        if (steps < 2) steps = 2;
        omni_dac_ch_start(dev, ch);
        printf("  Running %d-step voltage sweep (0.00 V -> 3.30 V, dwell=%u ms) on ch=%u:\n",
               steps, (unsigned)dwell_ms, (unsigned)ch);
        for (int i = 0; i <= steps; i++) {
            float v = 3.3f * (float)i / (float)steps;
            uint16_t raw = omni_dac_volts_to_raw(v);
            st = omni_dac_ch_write_raw(dev, ch, raw, (uint16_t)(OMNI_DAC_MAX_RAW - raw));
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] Sweep write failed: %s\n", omni_status_str(st));
                rc = 2;
                break;
            }
            printf("    [%2d/%2d] DAC1=%.3f V (raw=%4u) | DAC2=%.3f V\n",
                   i, steps, (double)v, (unsigned)raw, (double)(3.3f - v));
            if (dwell_ms > 0U) omni_sleep_ms(dwell_ms);
        }
    } else if (strcmp(cmd, "loopback") == 0) {
        rc = cmd_loopback(dev);
    } else if (strcmp(cmd, "status") == 0) {
        uint16_t rb1 = 0, rb2 = 0;
        omni_dac_wave_status_t ws;
        memset(&ws, 0, sizeof(ws));
        st = omni_dac_ch_read_raw(dev, 3U, &rb1, &rb2);
        if (st == OMNI_OK) {
            printf("  Static Registers    : DAC1=%4u (%.3f V) | DAC2=%4u (%.3f V)\n",
                   (unsigned)rb1, (double)omni_dac_raw_to_volts(rb1),
                   (unsigned)rb2, (double)omni_dac_raw_to_volts(rb2));
        }
        st = omni_dac_ch_wave_status(dev, ch, &ws);
        if (st == OMNI_OK) {
            print_wave_status(&ws);
        } else {
            fprintf(stderr, "[ERROR] Wave status query failed: %s\n", omni_status_str(st));
            rc = 2;
        }
    } else if (strcmp(cmd, "stop") == 0) {
        st = omni_dac_ch_wave_stop(dev, ch);
        if (st == OMNI_OK) st = omni_dac_ch_stop(dev, ch);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] DAC stop failed: %s\n", omni_status_str(st));
            rc = 2;
        } else {
            printf("  Stopped DAC waveform & output on ch=%u\n", (unsigned)ch);
        }
    } else {
        fprintf(stderr, "[ERROR] Unknown --cmd '%s'\n", cmd);
        print_usage(argv[0]);
        rc = 1;
    }

    omni_disconnect(dev);
    return rc;
}
