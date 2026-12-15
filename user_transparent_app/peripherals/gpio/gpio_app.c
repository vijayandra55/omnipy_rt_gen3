/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/gpio_app <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — Wiegand-Port GPIO Controller & Logic Monitor
 *
 * Exposed Hardware GPIO Pins on OmniPy STM32F429 Gen3 (J4 & J3 ONLY):
 *   All 6 pins are 5 V-tolerant with 50-ohm series protection resistors:
 *     0 : wd0    (PE10 / J4.3)
 *     1 : wd1    (PE9  / J4.4)
 *     2 : red    (PE8  / J3.1)
 *     3 : grn    (PE7  / J3.2)
 *     4 : yel    (PA3  / J3.3)
 *     5 : buzzer (PA2  / J3.4)
 *
 * Commands (`--cmd`):
 *   status (default) : Read all 6 Wiegand-port GPIO pins and print bitmask table
 *   dir              : Configure pin direction (in|out|in_pu|in_pd|out_od)
 *   write            : Drive pin level (0|1|low|high|toggle) and read back
 *   read             : Read one pin (optionally setting input pull mode first)
 *   pulse            : Drive active pulse for --ms milliseconds
 *   chase            : Running-light chase sequence across all 6 pins
 *   monitor          : Poll all 6 pins and highlight rising/falling edges
 *   selftest         : Test output HIGH/LOW/TOGGLE + input pull-up/down on all 6 pins
 *   loopback         : Test jumper wire between --tx-pin and --rx-pin (e.g. wd0 <-> wd1)
 *
 * Examples:
 *   ./bin/gpio_app
 *   ./bin/gpio_app --cmd write --pin wd0 --level high
 *   ./bin/gpio_app --cmd pulse --pin buzzer --level 1 --ms 150
 *   ./bin/gpio_app --cmd chase --cycles 2 --ms 80
 *   ./bin/gpio_app --cmd selftest
 * ============================================================================ */

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>

/* ---- Additional Compile-Time Defaults (override via config.opt or CLI) ---- */
#ifndef GPIO_DEFAULT_CMD
  #define GPIO_DEFAULT_CMD       "status"
#endif
#ifndef GPIO_DEFAULT_PIN
  #define GPIO_DEFAULT_PIN       "wd0"
#endif

static bool str_ieq(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
}

static bool parse_pin(const char *s, omni_gpio_pin_t *out)
{
    if (!s || !out) return false;
    if (strcmp(s, "0") == 0 || str_ieq(s, "wd0") || str_ieq(s, "d0") || str_ieq(s, "pe10")) {
        *out = OMNI_GPIO_WD0; return true;
    }
    if (strcmp(s, "1") == 0 || str_ieq(s, "wd1") || str_ieq(s, "d1") || str_ieq(s, "pe9")) {
        *out = OMNI_GPIO_WD1; return true;
    }
    if (strcmp(s, "2") == 0 || str_ieq(s, "red") || str_ieq(s, "red_led") || str_ieq(s, "pe8")) {
        *out = OMNI_GPIO_RED_LED; return true;
    }
    if (strcmp(s, "3") == 0 || str_ieq(s, "grn") || str_ieq(s, "green") || str_ieq(s, "grn_led") || str_ieq(s, "pe7")) {
        *out = OMNI_GPIO_GRN_LED; return true;
    }
    if (strcmp(s, "4") == 0 || str_ieq(s, "yel") || str_ieq(s, "yellow") || str_ieq(s, "yel_led") || str_ieq(s, "pa3")) {
        *out = OMNI_GPIO_YEL_LED; return true;
    }
    if (strcmp(s, "5") == 0 || str_ieq(s, "buzzer") || str_ieq(s, "buzz") || str_ieq(s, "pa2")) {
        *out = OMNI_GPIO_BUZZER; return true;
    }
    return false;
}

static bool parse_dir(const char *s, omni_gpio_dir_t *out)
{
    if (!s || !out) return false;
    if (str_ieq(s, "in") || str_ieq(s, "input"))                 { *out = OMNI_GPIO_DIR_INPUT; return true; }
    if (str_ieq(s, "out") || str_ieq(s, "output") || str_ieq(s, "pp")) { *out = OMNI_GPIO_DIR_OUTPUT; return true; }
    if (str_ieq(s, "in_pu") || str_ieq(s, "pullup"))             { *out = OMNI_GPIO_DIR_INPUT_PULLUP; return true; }
    if (str_ieq(s, "in_pd") || str_ieq(s, "pulldown"))           { *out = OMNI_GPIO_DIR_INPUT_PULLDOWN; return true; }
    if (str_ieq(s, "out_od") || str_ieq(s, "od"))                { *out = OMNI_GPIO_DIR_OUTPUT_OD; return true; }
    return false;
}

static bool parse_level(const char *s, omni_gpio_level_t *out)
{
    if (!s || !out) return false;
    if (strcmp(s, "0") == 0 || str_ieq(s, "low") || str_ieq(s, "off"))  { *out = OMNI_GPIO_LOW; return true; }
    if (strcmp(s, "1") == 0 || str_ieq(s, "high") || str_ieq(s, "on"))  { *out = OMNI_GPIO_HIGH; return true; }
    if (strcmp(s, "2") == 0 || str_ieq(s, "toggle"))                    { *out = OMNI_GPIO_TOGGLE; return true; }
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
           "  --cmd <name>         status | dir | write | read | pulse | chase | monitor | selftest | loopback\n"
           "  --pin <id|name>      0..5 or wd0|wd1|red|grn|yel|buzzer (default: %s)\n"
           "  --dir <mode>         in | out | in_pu | in_pd | out_od\n"
           "  --level <val>        0|low | 1|high | toggle (default: 1)\n"
           "  --ms <duration>      Pulse duration or chase delay ms (default: 100)\n"
           "  --cycles <N>         Chase cycles (default: 2)\n"
           "  --count <N>          Monitor samples (default: 10)\n"
           "  --interval <ms>      Monitor poll period ms (default: 200)\n"
           "  --tx-pin <id|name>   Loopback output pin (default: wd0)\n"
           "  --rx-pin <id|name>   Loopback input pin (default: wd1)\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
           OMNI_USE_TCP ? "tcp" : "udp", GPIO_DEFAULT_PIN);
}

static void print_mask_binary(uint8_t mask)
{
    for (int b = OMNI_GPIO_PIN_COUNT - 1; b >= 0; b--) {
        putchar((mask & (1U << b)) ? '1' : '0');
    }
}

static int cmd_status(omni_device_t *dev)
{
    uint8_t mask = 0;
    omni_status_t st = omni_gpio_read_port_mask(dev, &mask);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] GPIO read port mask failed: %s\n", omni_status_str(st));
        return 2;
    }

    printf("  ID | Pin Description         | Level\n");
    printf("  ---+-------------------------+------\n");
    for (int i = 0; i < OMNI_GPIO_PIN_COUNT; i++) {
        uint8_t lvl = (mask >> i) & 1U;
        printf("   %d | %-23s | %s (%u)\n",
               i, omni_gpio_pin_name((omni_gpio_pin_t)i),
               lvl ? "HIGH" : "LOW ", (unsigned)lvl);
    }
    printf("\n  Port Bitmask (bits 5..0): 0x%02X (0b", (unsigned)mask);
    print_mask_binary(mask);
    printf(")\n");
    return 0;
}

static int cmd_selftest(omni_device_t *dev)
{
    printf("  Running 6-pin Wiegand GPIO self-test (OUT HIGH/LOW/TOGGLE + IN_PU/IN_PD):\n\n");
    int failures = 0;

    for (int i = 0; i < OMNI_GPIO_PIN_COUNT; i++) {
        omni_gpio_pin_t pin = (omni_gpio_pin_t)i;
        uint8_t rb = 0;
        omni_status_t st;
        bool ok = true;

        st = omni_gpio_set_dir(dev, pin, OMNI_GPIO_DIR_OUTPUT);
        if (st != OMNI_OK) ok = false;

        if (ok) st = omni_gpio_write(dev, pin, OMNI_GPIO_HIGH, &rb);
        if (st != OMNI_OK || rb != 1U) ok = false;

        if (ok) st = omni_gpio_write(dev, pin, OMNI_GPIO_LOW, &rb);
        if (st != OMNI_OK || rb != 0U) ok = false;

        if (ok) st = omni_gpio_toggle(dev, pin, &rb);
        if (st != OMNI_OK || rb != 1U) ok = false;

        if (ok) st = omni_gpio_set_dir(dev, pin, OMNI_GPIO_DIR_INPUT_PULLUP);
        if (st == OMNI_OK) st = omni_gpio_read(dev, pin, &rb);
        uint8_t pu_lvl = rb;

        if (ok && st == OMNI_OK) st = omni_gpio_set_dir(dev, pin, OMNI_GPIO_DIR_INPUT_PULLDOWN);
        if (st == OMNI_OK) st = omni_gpio_read(dev, pin, &rb);
        uint8_t pd_lvl = rb;

        if (st != OMNI_OK) ok = false;
        if (!ok) failures++;

        printf("    [%s] Pin %d %-23s : OUT(H/L/TGL)=%s | IN_PU=%u | IN_PD=%u\n",
               ok ? "PASS" : "FAIL", i, omni_gpio_pin_name(pin),
               ok ? "OK" : "ERR", (unsigned)pu_lvl, (unsigned)pd_lvl);
    }

    printf("\n  Self-test summary: %d/%d pins passed.\n",
           OMNI_GPIO_PIN_COUNT - failures, OMNI_GPIO_PIN_COUNT);
    return (failures == 0) ? 0 : 2;
}

static int cmd_chase(omni_device_t *dev, int cycles, uint32_t delay_ms)
{
    printf("  Starting 6-pin LED chase (%d cycle(s), step=%u ms)...\n",
           cycles, (unsigned)delay_ms);
    for (int i = 0; i < OMNI_GPIO_PIN_COUNT; i++) {
        omni_status_t st = omni_gpio_set_dir(dev, (omni_gpio_pin_t)i, OMNI_GPIO_DIR_OUTPUT);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] set_dir pin %d failed: %s\n", i, omni_status_str(st));
            return 2;
        }
        omni_gpio_write(dev, (omni_gpio_pin_t)i, OMNI_GPIO_LOW, NULL);
    }

    for (int c = 0; c < cycles; c++) {
        for (int i = 0; i < OMNI_GPIO_PIN_COUNT; i++) {
            omni_gpio_write(dev, (omni_gpio_pin_t)i, OMNI_GPIO_HIGH, NULL);
            printf("    Cycle %d | Active: [%d] %s\n", c + 1, i, omni_gpio_pin_name((omni_gpio_pin_t)i));
            if (delay_ms > 0U) omni_sleep_ms(delay_ms);
            omni_gpio_write(dev, (omni_gpio_pin_t)i, OMNI_GPIO_LOW, NULL);
        }
    }
    return 0;
}

static int cmd_monitor(omni_device_t *dev, int count, uint32_t interval_ms)
{
    uint8_t prev = 0;
    omni_status_t st = omni_gpio_read_port_mask(dev, &prev);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] Initial GPIO read failed: %s\n", omni_status_str(st));
        return 2;
    }

    printf("  Monitoring 6 Wiegand GPIO pins (%d samples, %u ms interval):\n",
           count, (unsigned)interval_ms);
    printf("  Iter | Mask   | WD0 WD1 RED GRN YEL BUZ | Edges\n");
    printf("  -----+--------+-------------------------+------\n");

    for (int i = 0; i < count; i++) {
        uint8_t cur = 0;
        st = omni_gpio_read_port_mask(dev, &cur);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] GPIO read failed: %s\n", omni_status_str(st));
            return 2;
        }
        printf("  #%-3d | 0x%02X   |  %u   %u   %u   %u   %u   %u  | ",
               i + 1, (unsigned)cur,
               (unsigned)((cur >> 0) & 1U), (unsigned)((cur >> 1) & 1U),
               (unsigned)((cur >> 2) & 1U), (unsigned)((cur >> 3) & 1U),
               (unsigned)((cur >> 4) & 1U), (unsigned)((cur >> 5) & 1U));
        uint8_t diff = (uint8_t)(cur ^ prev);
        if (i == 0 || diff == 0U) {
            printf("-\n");
        } else {
            for (int b = 0; b < OMNI_GPIO_PIN_COUNT; b++) {
                if (diff & (1U << b)) {
                    printf("P%d%c ", b, (cur & (1U << b)) ? '^' : 'v');
                }
            }
            printf("\n");
        }
        prev = cur;
        if (i + 1 < count && interval_ms > 0U) omni_sleep_ms(interval_ms);
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *host        = OMNI_BOARD_IP;
    uint16_t    port        = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp     = (OMNI_USE_TCP != 0);
    const char *cmd         = GPIO_DEFAULT_CMD;
    const char *pin_str     = GPIO_DEFAULT_PIN;
    const char *dir_str     = NULL;
    const char *level_str   = "1";
    const char *tx_pin_str  = "wd0";
    const char *rx_pin_str  = "wd1";
    uint32_t    ms          = 100U;
    int         cycles      = 2;
    int         count       = 10;
    uint32_t    interval_ms = 200U;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)     port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)    use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc)      cmd = argv[++i];
        else if (strcmp(argv[i], "--pin") == 0 && i + 1 < argc)      pin_str = argv[++i];
        else if (strcmp(argv[i], "--dir") == 0 && i + 1 < argc)      dir_str = argv[++i];
        else if (strcmp(argv[i], "--level") == 0 && i + 1 < argc)    level_str = argv[++i];
        else if (strcmp(argv[i], "--ms") == 0 && i + 1 < argc)       ms = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--cycles") == 0 && i + 1 < argc)   cycles = atoi(argv[++i]);
        else if (strcmp(argv[i], "--count") == 0 && i + 1 < argc)    count = atoi(argv[++i]);
        else if (strcmp(argv[i], "--interval") == 0 && i + 1 < argc) interval_ms = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--tx-pin") == 0 && i + 1 < argc)   tx_pin_str = argv[++i];
        else if (strcmp(argv[i], "--rx-pin") == 0 && i + 1 < argc)   rx_pin_str = argv[++i];
        else if (is_ipv4_arg(argv[i]))                               host = argv[i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    printf("===================================================================\n");
    printf("  OmniPy Wiegand-Port GPIO Controller (J4/J3: 6 Protected Pins)\n");
    printf("===================================================================\n");
    printf("Target : %s://%s:%u | Cmd: %s\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, cmd);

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
    omni_gpio_pin_t pin = OMNI_GPIO_WD0;
    omni_status_t st = OMNI_OK;

    if (strcmp(cmd, "status") == 0) {
        rc = cmd_status(dev);
    } else if (strcmp(cmd, "dir") == 0) {
        omni_gpio_dir_t dir = OMNI_GPIO_DIR_INPUT;
        if (!parse_pin(pin_str, &pin) || !parse_dir(dir_str ? dir_str : "in", &dir)) {
            fprintf(stderr, "[ERROR] Invalid --pin '%s' or --dir '%s'\n", pin_str, dir_str ? dir_str : "");
            rc = 1;
        } else {
            st = omni_gpio_set_dir(dev, pin, dir);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] set_dir failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  Configured [%d] %s -> dir=%s\n", (int)pin, omni_gpio_pin_name(pin), dir_str ? dir_str : "in");
            }
        }
    } else if (strcmp(cmd, "write") == 0) {
        omni_gpio_level_t lvl = OMNI_GPIO_HIGH;
        if (!parse_pin(pin_str, &pin) || !parse_level(level_str, &lvl)) {
            fprintf(stderr, "[ERROR] Invalid --pin '%s' or --level '%s'\n", pin_str, level_str);
            rc = 1;
        } else {
            omni_gpio_set_dir(dev, pin, OMNI_GPIO_DIR_OUTPUT);
            uint8_t rb = 0;
            st = omni_gpio_write(dev, pin, lvl, &rb);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] GPIO write failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  Wrote [%d] %s -> readback=%s (%u)\n",
                       (int)pin, omni_gpio_pin_name(pin), rb ? "HIGH" : "LOW", (unsigned)rb);
            }
        }
    } else if (strcmp(cmd, "read") == 0) {
        if (!parse_pin(pin_str, &pin)) {
            fprintf(stderr, "[ERROR] Invalid --pin '%s'\n", pin_str);
            rc = 1;
        } else {
            if (dir_str) {
                omni_gpio_dir_t dir = OMNI_GPIO_DIR_INPUT;
                if (parse_dir(dir_str, &dir)) omni_gpio_set_dir(dev, pin, dir);
            }
            uint8_t lvl = 0;
            st = omni_gpio_read(dev, pin, &lvl);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] GPIO read failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  Read [%d] %s -> %s (%u)\n",
                       (int)pin, omni_gpio_pin_name(pin), lvl ? "HIGH" : "LOW", (unsigned)lvl);
            }
        }
    } else if (strcmp(cmd, "pulse") == 0) {
        omni_gpio_level_t lvl = OMNI_GPIO_HIGH;
        if (!parse_pin(pin_str, &pin) || !parse_level(level_str, &lvl)) {
            fprintf(stderr, "[ERROR] Invalid --pin or --level\n");
            rc = 1;
        } else {
            omni_gpio_set_dir(dev, pin, OMNI_GPIO_DIR_OUTPUT);
            st = omni_gpio_pulse_ms(dev, pin, (lvl == OMNI_GPIO_LOW) ? 0U : 1U, ms);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] GPIO pulse failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  Pulsed [%d] %s %s for %u ms\n",
                       (int)pin, omni_gpio_pin_name(pin),
                       (lvl == OMNI_GPIO_LOW) ? "LOW" : "HIGH", (unsigned)ms);
            }
        }
    } else if (strcmp(cmd, "chase") == 0) {
        rc = cmd_chase(dev, cycles > 0 ? cycles : 1, ms);
    } else if (strcmp(cmd, "monitor") == 0) {
        rc = cmd_monitor(dev, count > 0 ? count : 1, interval_ms);
    } else if (strcmp(cmd, "selftest") == 0) {
        rc = cmd_selftest(dev);
    } else if (strcmp(cmd, "loopback") == 0) {
        omni_gpio_pin_t txp = OMNI_GPIO_WD0, rxp = OMNI_GPIO_WD1;
        if (!parse_pin(tx_pin_str, &txp) || !parse_pin(rx_pin_str, &rxp)) {
            fprintf(stderr, "[ERROR] Invalid --tx-pin or --rx-pin\n");
            rc = 1;
        } else {
            printf("  Loopback test: TX=%s -> RX=%s (jumper these two pins on J4/J3)\n",
                   omni_gpio_pin_name(txp), omni_gpio_pin_name(rxp));
            omni_gpio_set_dir(dev, txp, OMNI_GPIO_DIR_OUTPUT);
            omni_gpio_set_dir(dev, rxp, OMNI_GPIO_DIR_INPUT);
            int pass = 1;
            const uint8_t seq[4] = { 1U, 0U, 1U, 0U };
            for (int k = 0; k < 4; k++) {
                uint8_t got = 0;
                omni_gpio_write(dev, txp, seq[k] ? OMNI_GPIO_HIGH : OMNI_GPIO_LOW, NULL);
                omni_sleep_ms(10U);
                st = omni_gpio_read(dev, rxp, &got);
                printf("    Drive %u -> Read %u [%s]\n",
                       (unsigned)seq[k], (unsigned)got,
                       (st == OMNI_OK && got == seq[k]) ? "MATCH" : "MISMATCH");
                if (st != OMNI_OK || got != seq[k]) pass = 0;
            }
            if (!pass) {
                printf("  Note: No physical jumper detected between %s and %s.\n",
                       omni_gpio_pin_name(txp), omni_gpio_pin_name(rxp));
                rc = 2;
            }
        }
    } else {
        fprintf(stderr, "[ERROR] Unknown --cmd '%s'\n", cmd);
        print_usage(argv[0]);
        rc = 1;
    }

    omni_disconnect(dev);
    return rc;
}
