/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/rs232_app <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — RS232 Instrument / Modem / NMEA Serial Tool
 *
 * Hardware Mapping on OmniPy STM32F429 Gen3 (wifi_omnipy_v105C, Connector K3):
 *   - Peripheral : STM32 USART1 (firmware `TTL_RS232_PORT`, PA9 TX / PA10 RX)
 *   - IMPORTANT  : Connector K3 operates at 3.3 V TTL levels! When wiring to
 *                  true +/-12 V DB9 RS232 equipment (SCPI instruments, modems,
 *                  CNC/PLCs, GPS), ALWAYS connect via an external 3.3 V
 *                  MAX3232 / SP3232 level-shifter module:
 *                    K3.3 (PA9 TX)  -> MAX3232 T1IN -> DB9 Pin 3 (TXD) / Pin 2
 *                    K3.2 (PA10 RX) <- MAX3232 R1OUT <- DB9 Pin 2 (RXD) / Pin 3
 *                    K3.6 (GND)     -- MAX3232 GND  -- DB9 Pin 5 (GND)
 *   - Emulator   : Works out-of-the-box with OmniPy Android Emulator's virtual
 *                  [RS232] UART1 Loopback / Terminal!
 *
 * Commands (`--cmd`):
 *   probe (default) : Open RS232 port (9600 8N1), send CR/LF probe & verify RX
 *   query           : Send one RS232 ASCII command (`--tx`) and read line reply
 *   script          : Run multi-command RS232 script (`--profile scpi|at|loopback`
 *                     or `--file cmds.txt`) with TX/RX transcript
 *   nmea            : Validate RS232 NMEA-0183 sentences (`$...*XX`), or
 *                     `--selftest` to inject & verify sample GPS sentences
 *   terminal        : Interactive RS232 line console (configurable EOL & XON/XOFF)
 *
 * Examples:
 *   ./bin/rs232_app
 *   ./bin/rs232_app --cmd query --baud 9600 --tx "*IDN?" --eol crlf
 *   ./bin/rs232_app --cmd script --profile scpi --baud 9600
 *   ./bin/rs232_app --cmd nmea --selftest
 *   ./bin/rs232_app --cmd terminal --baud 9600 --eol crlf --xonxoff
 * ============================================================================ */

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>

/* ---- Additional Compile-Time Defaults (override via config.opt or CLI) ---- */
#ifndef RS232_DEFAULT_CMD
  #define RS232_DEFAULT_CMD      "probe"
#endif
#ifndef RS232_DEFAULT_BAUD
  #define RS232_DEFAULT_BAUD     9600U       /* Classic RS232 standard rate */
#endif
#ifndef RS232_DEFAULT_FMT
  #define RS232_DEFAULT_FMT      "8N1"
#endif
#ifndef RS232_DEFAULT_EOL
  #define RS232_DEFAULT_EOL      "crlf"      /* crlf | cr | lf | none */
#endif

static bool parse_fmt(const char *fmt, uint8_t *bits, uint8_t *stop, omni_uart_parity_t *par)
{
    if (!fmt || strlen(fmt) < 3U) return false;
    uint8_t b = (fmt[0] == '9') ? 9U : ((fmt[0] == '8') ? 8U : 0U);
    if (b == 0U) return false;
    omni_uart_parity_t p;
    char pc = (char)toupper((unsigned char)fmt[1]);
    if (pc == 'N')      p = OMNI_UART_PARITY_NONE;
    else if (pc == 'E') p = OMNI_UART_PARITY_EVEN;
    else if (pc == 'O') p = OMNI_UART_PARITY_ODD;
    else return false;
    uint8_t s = (fmt[2] == '2') ? 2U : ((fmt[2] == '1') ? 1U : 0U);
    if (s == 0U) return false;
    *bits = b; *par = p; *stop = s;
    return true;
}

static const char *eol_bytes(const char *eol_name)
{
    if (!eol_name) return "\r\n";
    if (strcmp(eol_name, "cr") == 0)   return "\r";
    if (strcmp(eol_name, "lf") == 0)   return "\n";
    if (strcmp(eol_name, "none") == 0) return "";
    return "\r\n";
}

/* Transmit one RS232 line and read back response until timeout/idle gap */
static omni_status_t rs232_query_line(omni_device_t *dev,
                                      const char *tx_cmd, const char *eol,
                                      bool filter_xonxoff, uint32_t timeout_ms,
                                      char *rx_out, size_t rx_cap, size_t *out_len)
{
    if (out_len) *out_len = 0U;
    if (rx_out && rx_cap > 0U) rx_out[0] = '\0';

    omni_status_t st = omni_usart1_flush(dev);
    if (st != OMNI_OK) return st;

    char tx_buf[512];
    int n = snprintf(tx_buf, sizeof(tx_buf), "%s%s", tx_cmd, eol);
    if (n < 0 || (size_t)n >= sizeof(tx_buf)) return OMNI_ERR_INVALID_ARG;

    st = omni_usart1_write(dev, (const uint8_t *)tx_buf, (size_t)n, NULL);
    if (st != OMNI_OK) return st;

    uint8_t tmp[256];
    size_t total = 0U;
    uint32_t waited = 0U;
    bool got_any = false;

    while (waited < timeout_ms && total + 1U < rx_cap) {
        uint32_t slice = got_any ? 80U : ((timeout_ms - waited > 150U) ? 150U : (timeout_ms - waited));
        size_t got = 0U;
        st = omni_usart1_read(dev, tmp, sizeof(tmp), slice, &got);
        if (st != OMNI_OK) return st;
        if (got > 0U) {
            got_any = true;
            for (size_t i = 0; i < got && total + 1U < rx_cap; i++) {
                uint8_t c = tmp[i];
                if (filter_xonxoff && (c == 0x11U || c == 0x13U)) continue;
                rx_out[total++] = (char)c;
            }
            rx_out[total] = '\0';
            /* If we received a complete line terminator, give one brief drain check then finish */
            if (total > 0U && (rx_out[total - 1U] == '\n' || rx_out[total - 1U] == '\r')) {
                uint16_t rem = 0U;
                if (omni_usart1_available(dev, &rem) == OMNI_OK && rem == 0U) break;
            }
        } else if (got_any) {
            break; /* Idle gap after reply */
        }
        waited += slice;
    }

    if (out_len) *out_len = total;
    return OMNI_OK;
}

static void print_clean_line(const char *prefix, const char *s, size_t len)
{
    printf("%s", prefix);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\r')      printf("\\r");
        else if (c == '\n') printf("\\n");
        else if (c >= 32U && c <= 126U) putchar((char)c);
        else                printf("\\x%02X", (unsigned)c);
    }
    printf("\n");
}

/* Validate NMEA-0183 sentence: $BODY*HH */
static bool validate_nmea_sentence(const char *line, uint8_t *out_calc, uint8_t *out_recv)
{
    const char *start = strchr(line, '$');
    if (!start) return false;
    const char *star = strchr(start + 1, '*');
    if (!star || !isxdigit((unsigned char)star[1]) || !isxdigit((unsigned char)star[2])) {
        return false;
    }
    uint8_t x = 0U;
    for (const char *p = start + 1; p < star; p++) {
        x ^= (uint8_t)(*p);
    }
    char hx[3] = { star[1], star[2], '\0' };
    uint8_t r = (uint8_t)strtoul(hx, NULL, 16);
    if (out_calc) *out_calc = x;
    if (out_recv) *out_recv = r;
    return (x == r);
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
           "  --cmd <name>         probe | query | script | nmea | terminal\n"
           "  --baud <rate>        RS232 baud rate (default: %u)\n"
           "  --fmt <8N1|8E1|...>  RS232 framing (default: %s)\n"
           "  --eol <crlf|cr|lf|none> Line ending appended to TX (default: %s)\n"
           "  --xonxoff            Strip XON (0x11) / XOFF (0x13) software flow control bytes\n"
           "  --tx <command>       ASCII command for probe/query (default: \"*IDN?\")\n"
           "  --timeout <ms>       Reply timeout ms (default: 400)\n"
           "  --profile <name>     Script profile: scpi | at | loopback (default: scpi)\n"
           "  --file <path>        Script file (one RS232 command per line)\n"
           "  --selftest           For --cmd nmea: transmit & validate sample GPS sentences\n"
           "  --duration <ms>      For --cmd nmea listen window (default: 2000)\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
           OMNI_USE_TCP ? "tcp" : "udp", (unsigned)RS232_DEFAULT_BAUD,
           RS232_DEFAULT_FMT, RS232_DEFAULT_EOL);
}

static int cmd_script(omni_device_t *dev, const char *profile, const char *file_path,
                      const char *eol, bool xonxoff, uint32_t timeout_ms)
{
    static const char *const scpi_cmds[] = { "*IDN?", "*OPC?", "SYST:ERR?", "MEAS:VOLT:DC?" };
    static const char *const at_cmds[]   = { "AT", "ATI", "AT+CGMI", "AT+CSQ" };
    static const char *const lb_cmds[]   = { "RS232_ECHO_01", "RS232_ECHO_02", "RS232_ECHO_03" };

    char rx[1024];
    size_t rx_len = 0U;

    if (file_path) {
        FILE *fp = fopen(file_path, "r");
        if (!fp) {
            fprintf(stderr, "[ERROR] Cannot open script file '%s'\n", file_path);
            return 1;
        }
        printf("  Executing RS232 script file '%s':\n", file_path);
        char line[256];
        int step = 0;
        while (fgets(line, sizeof(line), fp)) {
            size_t l = strlen(line);
            while (l > 0U && (line[l - 1U] == '\r' || line[l - 1U] == '\n')) line[--l] = '\0';
            if (l == 0U || line[0] == '#') continue;
            step++;
            printf("  [%d] TX >> %s\n", step, line);
            omni_status_t st = rs232_query_line(dev, line, eol, xonxoff, timeout_ms, rx, sizeof(rx), &rx_len);
            if (st != OMNI_OK) {
                fprintf(stderr, "      [ERROR] %s\n", omni_status_str(st));
                fclose(fp);
                return 2;
            }
            if (rx_len > 0U) print_clean_line("      RX << ", rx, rx_len);
            else             printf("      RX << (timeout / no reply)\n");
        }
        fclose(fp);
        return 0;
    }

    const char *const *list = scpi_cmds;
    size_t count = sizeof(scpi_cmds) / sizeof(scpi_cmds[0]);
    if (strcmp(profile, "at") == 0) {
        list  = at_cmds;
        count = sizeof(at_cmds) / sizeof(at_cmds[0]);
    } else if (strcmp(profile, "loopback") == 0) {
        list  = lb_cmds;
        count = sizeof(lb_cmds) / sizeof(lb_cmds[0]);
    }

    printf("  Running built-in RS232 '%s' command sequence (%zu commands):\n", profile, count);
    int replies = 0;
    for (size_t i = 0; i < count; i++) {
        printf("  [%zu/%zu] TX >> %s\n", i + 1U, count, list[i]);
        omni_status_t st = rs232_query_line(dev, list[i], eol, xonxoff, timeout_ms, rx, sizeof(rx), &rx_len);
        if (st != OMNI_OK) {
            fprintf(stderr, "        [ERROR] %s\n", omni_status_str(st));
            return 2;
        }
        if (rx_len > 0U) {
            print_clean_line("        RX << ", rx, rx_len);
            replies++;
        } else {
            printf("        RX << (no response)\n");
        }
    }
    printf("\n  Script finished: %d/%zu commands received replies.\n", replies, count);
    return 0;
}

static int cmd_nmea(omni_device_t *dev, bool selftest, uint32_t duration_ms)
{
    if (selftest) {
        static const char *const samples[] = {
            "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n",
            "$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n"
        };
        printf("  NMEA-0183 RS232 Loopback Self-Test:\n");
        omni_usart1_flush(dev);
        int valid = 0;
        for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); i++) {
            omni_status_t st = omni_usart1_write_str(dev, samples[i]);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] TX failed: %s\n", omni_status_str(st));
                return 2;
            }
            char rx[256];
            size_t got = 0U;
            st = omni_usart1_read(dev, (uint8_t *)rx, sizeof(rx) - 1U, 400U, &got);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] RX failed: %s\n", omni_status_str(st));
                return 2;
            }
            rx[got] = '\0';
            uint8_t calc = 0, recv = 0;
            bool ok = validate_nmea_sentence(rx, &calc, &recv);
            if (ok) valid++;
            printf("    [%s] calc=0x%02X recv=0x%02X : ", ok ? "VALID" : "FAIL ", (unsigned)calc, (unsigned)recv);
            print_clean_line("", rx, got);
        }
        printf("  NMEA self-test: %d/2 valid sentences.\n", valid);
        return (valid == 2) ? 0 : 2;
    }

    printf("  Listening for NMEA-0183 RS232 sentences for %u ms...\n", (unsigned)duration_ms);
    char line_buf[512];
    size_t line_len = 0U;
    uint32_t elapsed = 0U;
    int valid_cnt = 0, invalid_cnt = 0;

    while (elapsed < duration_ms) {
        uint32_t step = (duration_ms - elapsed > 200U) ? 200U : (duration_ms - elapsed);
        uint8_t chunk[256];
        size_t got = 0U;
        omni_status_t st = omni_usart1_read(dev, chunk, sizeof(chunk), step, &got);
        if (st != OMNI_OK) { fprintf(stderr, "[ERROR] Read failed: %s\n", omni_status_str(st)); return 2; }
        for (size_t i = 0; i < got; i++) {
            char c = (char)chunk[i];
            if (c == '\n') {
                line_buf[line_len] = '\0';
                if (strchr(line_buf, '$')) {
                    uint8_t calc = 0, recv = 0;
                    bool ok = validate_nmea_sentence(line_buf, &calc, &recv);
                    if (ok) valid_cnt++; else invalid_cnt++;
                    printf("    [%s] %s\n", ok ? "OK " : "BAD", line_buf);
                }
                line_len = 0U;
            } else if (c != '\r' && line_len + 1U < sizeof(line_buf)) {
                line_buf[line_len++] = c;
            }
        }
        elapsed += step;
    }
    printf("  NMEA listen complete: %d valid, %d invalid sentences.\n", valid_cnt, invalid_cnt);
    return 0;
}

int main(int argc, char **argv)
{
    const char *host        = OMNI_BOARD_IP;
    uint16_t    port        = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp     = (OMNI_USE_TCP != 0);
    const char *cmd         = RS232_DEFAULT_CMD;
    uint32_t    baud        = (uint32_t)(RS232_DEFAULT_BAUD);
    const char *fmt_str     = RS232_DEFAULT_FMT;
    const char *eol_str     = RS232_DEFAULT_EOL;
    bool        xonxoff     = false;
    const char *tx_cmd      = "*IDN?";
    uint32_t    timeout_ms  = 400U;
    const char *profile     = "scpi";
    const char *file_path   = NULL;
    bool        selftest    = false;
    uint32_t    duration_ms = 2000U;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)     port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)    use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc)      cmd = argv[++i];
        else if (strcmp(argv[i], "--baud") == 0 && i + 1 < argc)     baud = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--fmt") == 0 && i + 1 < argc)      fmt_str = argv[++i];
        else if (strcmp(argv[i], "--eol") == 0 && i + 1 < argc)      eol_str = argv[++i];
        else if (strcmp(argv[i], "--xonxoff") == 0)                  xonxoff = true;
        else if (strcmp(argv[i], "--tx") == 0 && i + 1 < argc)       tx_cmd = argv[++i];
        else if (strcmp(argv[i], "--timeout") == 0 && i + 1 < argc)  timeout_ms = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--profile") == 0 && i + 1 < argc)  profile = argv[++i];
        else if (strcmp(argv[i], "--file") == 0 && i + 1 < argc)     file_path = argv[++i];
        else if (strcmp(argv[i], "--selftest") == 0)                 selftest = true;
        else if (strcmp(argv[i], "--duration") == 0 && i + 1 < argc) duration_ms = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (is_ipv4_arg(argv[i]))                               host = argv[i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    uint8_t bits = 8U, stop = 1U;
    omni_uart_parity_t parity = OMNI_UART_PARITY_NONE;
    if (!parse_fmt(fmt_str, &bits, &stop, &parity)) {
        fprintf(stderr, "[ERROR] Invalid --fmt '%s'\n", fmt_str);
        return 1;
    }
    const char *eol = eol_bytes(eol_str);

    printf("===================================================================\n");
    printf("  OmniPy RS232 Instrument / Serial Tool (USART1 K3 + MAX3232)\n");
    printf("===================================================================\n");
    printf("Target : %s://%s:%u | Cmd: %s | RS232: %u bps %s | EOL: %s%s\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, cmd,
           (unsigned)baud, fmt_str, eol_str, xonxoff ? " | XON/XOFF" : "");
    printf("Note   : K3 (PA9/PA10) is 3.3V TTL — use external MAX3232 for +/-12V DB9 RS232.\n");

    omni_device_t *dev = use_tcp ? omni_connect_tcp(host, port) : omni_connect_udp(host, port);
    if (!dev) {
        fprintf(stderr, "[ERROR] Failed to connect to %s:%u\n", host, (unsigned)port);
        return 1;
    }

    char ver[128] = {0};
    if (omni_get_version(dev, ver, sizeof(ver)) == OMNI_OK) {
        printf("Board  : %s\n\n", ver);
    }

    omni_status_t st = omni_usart1_open(dev, baud, bits, stop, parity);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] RS232 (USART1) open failed: %s\n", omni_status_str(st));
        omni_disconnect(dev);
        return 2;
    }

    int rc = 0;
    if (strcmp(cmd, "probe") == 0 || strcmp(cmd, "query") == 0) {
        char rx[1024];
        size_t rx_len = 0U;
        printf("  TX >> %s (EOL=%s)\n", tx_cmd, eol_str);
        st = rs232_query_line(dev, tx_cmd, eol, xonxoff, timeout_ms, rx, sizeof(rx), &rx_len);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] RS232 query failed: %s\n", omni_status_str(st));
            rc = 2;
        } else if (rx_len > 0U) {
            print_clean_line("  RX << ", rx, rx_len);
            if (strncmp(rx, tx_cmd, strlen(tx_cmd)) == 0) {
                printf("  Link Status : ECHO / LOOPBACK VERIFIED (%zu bytes)\n", rx_len);
            } else {
                printf("  Link Status : DEVICE REPLIED (%zu bytes)\n", rx_len);
            }
        } else {
            printf("  RX << (no reply within %u ms)\n", (unsigned)timeout_ms);
        }
    } else if (strcmp(cmd, "script") == 0) {
        rc = cmd_script(dev, profile, file_path, eol, xonxoff, timeout_ms);
    } else if (strcmp(cmd, "nmea") == 0) {
        rc = cmd_nmea(dev, selftest, duration_ms);
    } else if (strcmp(cmd, "terminal") == 0) {
        printf("  Interactive RS232 Line Terminal (type /quit to exit):\n\n");
        char line[512], rx[1024];
        while (true) {
            printf("rs232> ");
            fflush(stdout);
            if (!fgets(line, sizeof(line), stdin)) break;
            size_t l = strlen(line);
            while (l > 0U && (line[l - 1U] == '\r' || line[l - 1U] == '\n')) line[--l] = '\0';
            if (strcmp(line, "/quit") == 0 || strcmp(line, "/exit") == 0) break;
            size_t rx_len = 0U;
            st = rs232_query_line(dev, line, eol, xonxoff, timeout_ms, rx, sizeof(rx), &rx_len);
            if (st != OMNI_OK) { fprintf(stderr, "  [ERR] %s\n", omni_status_str(st)); continue; }
            if (rx_len > 0U) print_clean_line("  RX << ", rx, rx_len);
            else             printf("  RX << (no reply)\n");
        }
    } else {
        fprintf(stderr, "[ERROR] Unknown --cmd '%s'\n", cmd);
        print_usage(argv[0]);
        rc = 1;
    }

    omni_disconnect(dev);
    return rc;
}
