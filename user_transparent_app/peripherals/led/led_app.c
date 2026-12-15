/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/led_app <ip>` or `--ip <ip>` / `--host <ip>`
 * ============================================================================ */
#ifndef OMNI_BOARD_IP
  #define OMNI_BOARD_IP      "192.168.0.7" /* OmniPy board or Android emulator IP */
#endif
#ifndef OMNI_BOARD_PORT
  #define OMNI_BOARD_PORT    15555U          /* Z-Protocol UDP/TCP port */
#endif
#ifndef OMNI_USE_TCP
  #define OMNI_USE_TCP       0               /* 0 = Z-UDP (default), 1 = Z-TCP */
#endif

/* ============================================================================
 * OmniPy User Application — On-Board 6-LED Controller & Pattern Animator
 *
 * Hardware Mapping on OmniPy STM32F429 Gen3 (wifi_omnipy_v105C, Port D):
 *   Index  PCB Label  STM32 Pin   Z-Protocol Command
 *     0    L2         PD15        wenp_led (40)
 *     1    L3         PD14        wenp_led (40)
 *     2    L4         PD13        wenp_led (40)
 *     3    L5         PD12        wenp_led (40)
 *     4    L6         PD11        wenp_led (40)
 *     5    L7         PD10        wenp_led (40)
 *
 * Commands (`--cmd`):
 *   chase (default) : Running-light chase across all 6 LEDs (L2 -> L7)
 *   status          : Query ON/OFF state of all 6 LEDs (read-only) & print mask
 *   set             : Set one LED (0..5 | l2..l7 | all) to on|off|toggle
 *   mask            : Write 6-bit mask across L2..L7 (e.g. 0x2A, 42, 101010)
 *   blink           : Blink one LED (or all) for --cycles iterations
 *   knight          : Back-and-forth Larson scanner (L2 <-> L7)
 *   binary          : 6-bit binary counter (0..63) across L2..L7
 *   all_on          : Turn all 6 LEDs ON
 *   all_off         : Turn all 6 LEDs OFF
 *   selftest        : Verify ON / OFF / TOGGLE readback on all 6 LEDs
 *
 * Examples:
 *   ./bin/led_app
 *   ./bin/led_app 192.168.0.50 --cmd knight --cycles 3 --ms 100
 *   ./bin/led_app --cmd set --led 0 --state on
 *   ./bin/led_app --cmd set --led l4 --state toggle
 *   ./bin/led_app --cmd mask --mask 0x2A
 *   ./bin/led_app --cmd blink --led all --cycles 5 --ms 150
 *   ./bin/led_app --cmd binary --ms 80
 *   ./bin/led_app --cmd selftest
 *   ./bin/led_app --cmd status
 * ============================================================================ */

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>

/* ---- Additional Compile-Time Defaults (override via config.opt or CLI) ---- */
#ifndef LED_DEFAULT_CMD
  #define LED_DEFAULT_CMD        "chase"
#endif
#ifndef LED_DEFAULT_INDEX
  #define LED_DEFAULT_INDEX      "0"
#endif
#ifndef LED_DEFAULT_STATE
  #define LED_DEFAULT_STATE      "on"
#endif
#ifndef LED_DEFAULT_MS
  #define LED_DEFAULT_MS         120U
#endif
#ifndef LED_DEFAULT_CYCLES
  #define LED_DEFAULT_CYCLES     2
#endif

#define OMNI_NUM_LEDS            6U
#define LED_OP_OFF               0U
#define LED_OP_ON                1U
#define LED_OP_TOGGLE            2U
#define LED_OP_QUERY             3U

static const struct {
    uint8_t     idx;
    const char *pcb;
    const char *pin;
} k_led_info[OMNI_NUM_LEDS] = {
    { 0U, "L2", "PD15" },
    { 1U, "L3", "PD14" },
    { 2U, "L4", "PD13" },
    { 3U, "L5", "PD12" },
    { 4U, "L6", "PD11" },
    { 5U, "L7", "PD10" }
};

static bool str_ieq(const char *a, const char *b)
{
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        a++; b++;
    }
    return (*a == '\0' && *b == '\0');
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

/* Returns 0..5 for single LED, 6 for "all", or -1 if invalid */
static int parse_led_selector(const char *s)
{
    if (!s || !*s) return -1;
    if (str_ieq(s, "all") || strcmp(s, "*") == 0) return 6;
    if (strcmp(s, "0") == 0 || str_ieq(s, "l2") || str_ieq(s, "led0") || str_ieq(s, "pd15")) return 0;
    if (strcmp(s, "1") == 0 || str_ieq(s, "l3") || str_ieq(s, "led1") || str_ieq(s, "pd14")) return 1;
    if (strcmp(s, "2") == 0 || str_ieq(s, "l4") || str_ieq(s, "led2") || str_ieq(s, "pd13")) return 2;
    if (strcmp(s, "3") == 0 || str_ieq(s, "l5") || str_ieq(s, "led3") || str_ieq(s, "pd12")) return 3;
    if (strcmp(s, "4") == 0 || str_ieq(s, "l6") || str_ieq(s, "led4") || str_ieq(s, "pd11")) return 4;
    if (strcmp(s, "5") == 0 || str_ieq(s, "l7") || str_ieq(s, "led5") || str_ieq(s, "pd10")) return 5;
    return -1;
}

static int parse_state(const char *s)
{
    if (!s || !*s) return -1;
    if (strcmp(s, "0") == 0 || str_ieq(s, "off") || str_ieq(s, "low"))      return (int)LED_OP_OFF;
    if (strcmp(s, "1") == 0 || str_ieq(s, "on")  || str_ieq(s, "high"))     return (int)LED_OP_ON;
    if (strcmp(s, "2") == 0 || str_ieq(s, "toggle") || str_ieq(s, "tgl"))   return (int)LED_OP_TOGGLE;
    if (strcmp(s, "3") == 0 || str_ieq(s, "read") || str_ieq(s, "query"))   return (int)LED_OP_QUERY;
    return -1;
}

static bool parse_mask(const char *s, uint8_t *out_mask)
{
    if (!s || !*s || !out_mask) return false;
    /* Support 6-char binary strings like "101010" or "0b101010" */
    if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
        s += 2;
        if (!*s) return false;
        uint32_t v = 0U;
        for (; *s; s++) {
            if (*s != '0' && *s != '1') return false;
            v = (v << 1) | (uint32_t)(*s - '0');
        }
        *out_mask = (uint8_t)(v & 0x3FU);
        return true;
    }
    if (strlen(s) == 6U) {
        bool all_bin = true;
        for (size_t i = 0; i < 6U; i++) {
            if (s[i] != '0' && s[i] != '1') { all_bin = false; break; }
        }
        if (all_bin) {
            uint8_t m = 0U;
            for (size_t i = 0; i < 6U; i++) {
                if (s[i] == '1') m |= (uint8_t)(1U << i);
            }
            *out_mask = m;
            return true;
        }
    }
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 0);
    if (!end || *end != '\0' || v > 0x3FUL) return false;
    *out_mask = (uint8_t)(v & 0x3FU);
    return true;
}

static void print_usage(const char *prog)
{
    printf("Usage: %s [IP|/dev/ttyACM*] [options]\n"
           "  [IP] | --ip | --host <ip>  OmniPy board / emulator IP (default: %s)\n"
           "  --port <port>       Z-Protocol port (default: %u)\n"
           "  --proto <udp|tcp>   Transport protocol (default: %s)\n"
           "  --cmd <name>        chase | status | set | mask | blink | knight | binary | all_on | all_off | selftest\n"
           "                      (default: %s)\n"
           "  --led <sel>         LED index: 0..5, l2..l7, pd15..pd10, or all (default: %s)\n"
           "  --state <val>       off | on | toggle | read (default: %s)\n"
           "  --mask <val>        6-bit mask: 0x00..0x3F, decimal 0..63, or 6-bit binary e.g. 101010\n"
           "  --cycles <N>        Loop cycles for chase/blink/knight (default: %d)\n"
           "  --ms <ms>           Step delay in milliseconds (default: %u ms)\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
           OMNI_USE_TCP ? "tcp" : "udp", LED_DEFAULT_CMD,
           LED_DEFAULT_INDEX, LED_DEFAULT_STATE,
           LED_DEFAULT_CYCLES, (unsigned)LED_DEFAULT_MS);
}

static void print_led_bar(uint8_t mask)
{
    putchar('[');
    for (uint8_t i = 0; i < OMNI_NUM_LEDS; i++) {
        printf("%s%c", (i > 0U) ? " " : "", (mask & (1U << i)) ? 'O' : '.');
    }
    printf("] (0x%02X)", (unsigned)mask);
}

static omni_status_t apply_mask(omni_device_t *dev, uint8_t mask, uint8_t *out_readback_mask)
{
    uint8_t rb_mask = 0U;
    for (uint8_t i = 0; i < OMNI_NUM_LEDS; i++) {
        uint8_t want = (mask & (1U << i)) ? LED_OP_ON : LED_OP_OFF;
        uint8_t got  = 0U;
        omni_status_t st = omni_led_set(dev, i, want, &got);
        if (st != OMNI_OK) return st;
        if (got) rb_mask |= (uint8_t)(1U << i);
    }
    if (out_readback_mask) *out_readback_mask = rb_mask;
    return OMNI_OK;
}

static omni_status_t query_all_leds(omni_device_t *dev, uint8_t *out_mask)
{
    uint8_t mask = 0U;
    for (uint8_t i = 0; i < OMNI_NUM_LEDS; i++) {
        uint8_t val = 0U;
        omni_status_t st = omni_led_set(dev, i, LED_OP_QUERY, &val);
        if (st != OMNI_OK) return st;
        if (val) mask |= (uint8_t)(1U << i);
    }
    if (out_mask) *out_mask = mask;
    return OMNI_OK;
}

static int cmd_status(omni_device_t *dev)
{
    uint8_t mask = 0U;
    omni_status_t st = query_all_leds(dev, &mask);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] Failed to query LEDs: %s\n", omni_status_str(st));
        return 2;
    }

    printf("  Idx | PCB | STM32 Pin | State\n");
    printf("  ----+-----+-----------+------\n");
    for (uint8_t i = 0; i < OMNI_NUM_LEDS; i++) {
        bool on = ((mask & (1U << i)) != 0U);
        printf("   %u  | %s  | %-9s | %s (%u)\n",
               (unsigned)k_led_info[i].idx, k_led_info[i].pcb,
               k_led_info[i].pin, on ? "ON " : "OFF", on ? 1U : 0U);
    }
    printf("\n  LED Bar (L2..L7): ");
    print_led_bar(mask);
    printf("\n");
    return 0;
}

static int cmd_set(omni_device_t *dev, int sel, uint8_t op)
{
    if (sel == 6) {
        uint8_t rb_mask = 0U;
        for (uint8_t i = 0; i < OMNI_NUM_LEDS; i++) {
            uint8_t rb = 0U;
            omni_status_t st = omni_led_set(dev, i, op, &rb);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] LED %u (%s) failed: %s\n",
                        (unsigned)i, k_led_info[i].pcb, omni_status_str(st));
                return 2;
            }
            if (rb) rb_mask |= (uint8_t)(1U << i);
        }
        printf("  Set ALL LEDs (L2..L7) -> ");
        print_led_bar(rb_mask);
        printf("\n");
        return 0;
    }

    uint8_t rb = 0U;
    omni_status_t st = omni_led_set(dev, (uint8_t)sel, op, &rb);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] LED %d (%s / %s) failed: %s\n",
                sel, k_led_info[sel].pcb, k_led_info[sel].pin, omni_status_str(st));
        return 2;
    }
    printf("  LED %d (%s / %s) -> %s (%u)\n",
           sel, k_led_info[sel].pcb, k_led_info[sel].pin, rb ? "ON" : "OFF", (unsigned)rb);
    return 0;
}

static int cmd_chase(omni_device_t *dev, int cycles, uint32_t delay_ms)
{
    printf("  Running 6-LED chase across L2..L7 (%d cycle(s), %u ms/step)...\n",
           cycles, (unsigned)delay_ms);
    omni_status_t st = apply_mask(dev, 0x00U, NULL);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] LED clear failed: %s\n", omni_status_str(st));
        return 2;
    }

    for (int c = 0; c < cycles; c++) {
        for (uint8_t i = 0; i < OMNI_NUM_LEDS; i++) {
            uint8_t mask = (uint8_t)(1U << i);
            uint8_t rb   = 0U;
            st = apply_mask(dev, mask, &rb);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] Chase step failed: %s\n", omni_status_str(st));
                return 2;
            }
            printf("    cycle %d/%d  %s (%s)  ", c + 1, cycles, k_led_info[i].pcb, k_led_info[i].pin);
            print_led_bar(rb);
            printf("\n");
            omni_sleep_ms(delay_ms);
        }
    }
    (void)apply_mask(dev, 0x00U, NULL);
    printf("  Chase complete (all LEDs restored OFF).\n");
    return 0;
}

static int cmd_knight(omni_device_t *dev, int cycles, uint32_t delay_ms)
{
    printf("  Running Knight-Rider scanner across L2..L7 (%d cycle(s), %u ms/step)...\n",
           cycles, (unsigned)delay_ms);
    static const uint8_t seq[10] = { 0, 1, 2, 3, 4, 5, 4, 3, 2, 1 };
    for (int c = 0; c < cycles; c++) {
        for (size_t k = 0; k < sizeof(seq); k++) {
            uint8_t mask = (uint8_t)(1U << seq[k]);
            uint8_t rb = 0U;
            omni_status_t st = apply_mask(dev, mask, &rb);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] Scanner step failed: %s\n", omni_status_str(st));
                return 2;
            }
            printf("    cycle %d/%d  ", c + 1, cycles);
            print_led_bar(rb);
            printf("\n");
            omni_sleep_ms(delay_ms);
        }
    }
    (void)apply_mask(dev, 0x00U, NULL);
    printf("  Scanner complete (all LEDs restored OFF).\n");
    return 0;
}

static int cmd_blink(omni_device_t *dev, int sel, int cycles, uint32_t delay_ms)
{
    printf("  Blinking %s (%d cycle(s), %u ms half-period)...\n",
           (sel == 6) ? "ALL LEDs (L2..L7)" : k_led_info[sel].pcb,
           cycles, (unsigned)delay_ms);
    for (int c = 0; c < cycles; c++) {
        int rc = cmd_set(dev, sel, LED_OP_ON);
        if (rc != 0) return rc;
        omni_sleep_ms(delay_ms);
        rc = cmd_set(dev, sel, LED_OP_OFF);
        if (rc != 0) return rc;
        omni_sleep_ms(delay_ms);
    }
    return 0;
}

static int cmd_binary(omni_device_t *dev, uint32_t delay_ms)
{
    printf("  Running 6-bit binary counter (0..63) on L2..L7 (%u ms/step)...\n",
           (unsigned)delay_ms);
    for (uint8_t v = 0U; v < 64U; v++) {
        uint8_t rb = 0U;
        omni_status_t st = apply_mask(dev, v, &rb);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] Binary step %u failed: %s\n", (unsigned)v, omni_status_str(st));
            return 2;
        }
        printf("    %2u / 63  ", (unsigned)v);
        print_led_bar(rb);
        printf("\n");
        omni_sleep_ms(delay_ms);
    }
    (void)apply_mask(dev, 0x00U, NULL);
    printf("  Binary counter complete (all LEDs restored OFF).\n");
    return 0;
}

static int cmd_selftest(omni_device_t *dev)
{
    printf("  Running 6-LED self-test (ON -> Query -> OFF -> Query -> TOGGLE -> OFF)...\n");
    int passed = 0;
    for (uint8_t i = 0; i < OMNI_NUM_LEDS; i++) {
        uint8_t r_on = 0, r_q1 = 0, r_off = 1, r_q2 = 1, r_tgl = 0;
        omni_status_t s1 = omni_led_set(dev, i, LED_OP_ON,     &r_on);
        omni_status_t s2 = omni_led_set(dev, i, LED_OP_QUERY,  &r_q1);
        omni_status_t s3 = omni_led_set(dev, i, LED_OP_OFF,    &r_off);
        omni_status_t s4 = omni_led_set(dev, i, LED_OP_QUERY,  &r_q2);
        omni_status_t s5 = omni_led_set(dev, i, LED_OP_TOGGLE, &r_tgl);
        omni_status_t s6 = omni_led_set(dev, i, LED_OP_OFF,    NULL);

        bool ok = (s1 == OMNI_OK && s2 == OMNI_OK && s3 == OMNI_OK &&
                   s4 == OMNI_OK && s5 == OMNI_OK && s6 == OMNI_OK &&
                   r_on == 1U && r_q1 == 1U && r_off == 0U && r_q2 == 0U && r_tgl == 1U);
        if (ok) passed++;
        printf("    LED %u (%s / %s): ON=%u Q=%u OFF=%u Q=%u TGL=%u -> [%s]\n",
               (unsigned)i, k_led_info[i].pcb, k_led_info[i].pin,
               (unsigned)r_on, (unsigned)r_q1, (unsigned)r_off, (unsigned)r_q2,
               (unsigned)r_tgl, ok ? "PASS" : "FAIL");
    }
    printf("\n  Self-test summary: %d / %u LEDs passed.\n", passed, (unsigned)OMNI_NUM_LEDS);
    return (passed == (int)OMNI_NUM_LEDS) ? 0 : 2;
}

int main(int argc, char **argv)
{
    const char *host      = OMNI_BOARD_IP;
    uint16_t    port      = OMNI_BOARD_PORT;
    bool        use_tcp   = (OMNI_USE_TCP != 0);
    const char *cmd       = LED_DEFAULT_CMD;
    const char *led_str   = LED_DEFAULT_INDEX;
    const char *state_str = LED_DEFAULT_STATE;
    const char *mask_str  = "0x2A";
    int         cycles    = LED_DEFAULT_CYCLES;
    uint32_t    delay_ms  = LED_DEFAULT_MS;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) {
            host = argv[++i];
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc) {
            use_tcp = (strcmp(argv[++i], "tcp") == 0);
        } else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc) {
            cmd = argv[++i];
        } else if (strcmp(argv[i], "--led") == 0 && i + 1 < argc) {
            led_str = argv[++i];
        } else if (strcmp(argv[i], "--state") == 0 && i + 1 < argc) {
            state_str = argv[++i];
        } else if (strcmp(argv[i], "--mask") == 0 && i + 1 < argc) {
            mask_str = argv[++i];
        } else if (strcmp(argv[i], "--cycles") == 0 && i + 1 < argc) {
            cycles = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--ms") == 0 && i + 1 < argc) {
            delay_ms = (uint32_t)strtoul(argv[++i], NULL, 0);
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (i == 1 && argv[i][0] != '-' &&
                   (is_ipv4_arg(argv[i]) || strncmp(argv[i], "/dev/", 5) == 0 ||
                    strstr(argv[i], "://") != NULL)) {
            host = argv[i];
        } else {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    char uri[160];
    if (strstr(host, "://") != NULL || strncmp(host, "/dev/", 5) == 0) {
        snprintf(uri, sizeof(uri), "%s", host);
    } else {
        snprintf(uri, sizeof(uri), "%s://%s:%u", use_tcp ? "ztcp" : "zudp", host, (unsigned)port);
    }

    printf("=== OmniPy On-Board 6-LED Controller (L2..L7 / PD15..PD10) ===\n");
    printf("Target : %s\n", uri);

    omni_device_t *dev = omni_connect(uri);
    if (!dev) {
        fprintf(stderr, "[ERROR] Failed to connect to %s\n", uri);
        return 1;
    }

    char ver[128] = {0};
    if (omni_get_version(dev, ver, sizeof(ver)) == OMNI_OK) {
        printf("Board  : %s\n\n", ver);
    }

    int rc = 0;
    if (str_ieq(cmd, "chase")) {
        rc = cmd_chase(dev, cycles > 0 ? cycles : 1, delay_ms);
    } else if (str_ieq(cmd, "status")) {
        rc = cmd_status(dev);
    } else if (str_ieq(cmd, "set")) {
        int sel = parse_led_selector(led_str);
        int op  = parse_state(state_str);
        if (sel < 0 || op < 0) {
            fprintf(stderr, "[ERROR] Invalid --led '%s' or --state '%s'\n", led_str, state_str);
            rc = 1;
        } else {
            rc = cmd_set(dev, sel, (uint8_t)op);
        }
    } else if (str_ieq(cmd, "mask")) {
        uint8_t mask = 0U;
        if (!parse_mask(mask_str, &mask)) {
            fprintf(stderr, "[ERROR] Invalid --mask '%s' (expected 0x00..0x3F, 0..63, or 6-bit binary)\n", mask_str);
            rc = 1;
        } else {
            uint8_t rb = 0U;
            omni_status_t st = apply_mask(dev, mask, &rb);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] Mask write failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  Applied LED mask -> ");
                print_led_bar(rb);
                printf("\n");
            }
        }
    } else if (str_ieq(cmd, "blink")) {
        int sel = parse_led_selector(led_str);
        if (sel < 0) {
            fprintf(stderr, "[ERROR] Invalid --led '%s'\n", led_str);
            rc = 1;
        } else {
            rc = cmd_blink(dev, sel, cycles > 0 ? cycles : 1, delay_ms);
        }
    } else if (str_ieq(cmd, "knight")) {
        rc = cmd_knight(dev, cycles > 0 ? cycles : 1, delay_ms);
    } else if (str_ieq(cmd, "binary")) {
        rc = cmd_binary(dev, delay_ms);
    } else if (str_ieq(cmd, "all_on")) {
        rc = cmd_set(dev, 6, LED_OP_ON);
    } else if (str_ieq(cmd, "all_off")) {
        rc = cmd_set(dev, 6, LED_OP_OFF);
    } else if (str_ieq(cmd, "selftest")) {
        rc = cmd_selftest(dev);
    } else {
        fprintf(stderr, "[ERROR] Unknown --cmd '%s'\n", cmd);
        print_usage(argv[0]);
        rc = 1;
    }

    omni_disconnect(dev);
    return rc;
}
