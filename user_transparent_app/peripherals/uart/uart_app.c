/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/uart_app <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — TTL UART Serial Tool (STM32F429 USART1 on K3)
 *
 * Hardware Mapping on OmniPy STM32F429 Gen3 (wifi_omnipy_v105C, Connector K3):
 *   - Peripheral : STM32 USART1 (DMA2 Stream 7 TX / Stream 5 RX, 8192 B RX ring)
 *   - TX Pin     : PA9  (K3 Pin 3, silkscreen "TX" / "TTL UART 6 MBPS")
 *   - RX Pin     : PA10 (K3 Pin 2, silkscreen "RX")
 *   - GND        : K3 Pin 6
 *   - NOTE       : USART3 (PD8/PD9) carries ESP32 Wi-Fi Z-Protocol and is NOT exposed.
 *
 * Commands (`--cmd`):
 *   loopback (default) : Built-in loopback test + multi-frame ASCII/binary verify
 *   send               : Transmit ASCII (`--text`) or hex (`--hex`) and optional RX wait
 *   listen             : Drain USART1 DMA RX ring buffer and print ASCII / hex
 *   baud-test          : Sweep baud rates (9600..921600) in loopback mode
 *   chat               : Interactive PC <-> USART1 serial console (type /quit to exit)
 *
 * Examples:
 *   ./bin/uart_app
 *   ./bin/uart_app --cmd send --baud 115200 --text "Hello UART1!\r\n" --rx-ms 300
 *   ./bin/uart_app --cmd send --hex "DE,AD,BE,EF,0D,0A" --rx-ms 300
 *   ./bin/uart_app --cmd baud-test
 *   ./bin/uart_app --cmd chat --baud 115200 --fmt 8N1
 * ============================================================================ */

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>

/* ---- Additional Compile-Time Defaults (override via config.opt or CLI) ---- */
#ifndef UART_DEFAULT_CMD
  #define UART_DEFAULT_CMD       "loopback"
#endif
#ifndef UART_DEFAULT_BAUD
  #define UART_DEFAULT_BAUD      115200U
#endif
#ifndef UART_DEFAULT_FMT
  #define UART_DEFAULT_FMT       "8N1"       /* 8N1, 8E1, 8O1, 8N2, 9N1 */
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

    *bits = b;
    *par  = p;
    *stop = s;
    return true;
}

static char parity_char(omni_uart_parity_t p)
{
    if (p == OMNI_UART_PARITY_EVEN) return 'E';
    if (p == OMNI_UART_PARITY_ODD)  return 'O';
    return 'N';
}

static size_t unescape_text(const char *in, uint8_t *out, size_t max_len)
{
    size_t n = 0U;
    for (size_t i = 0; in[i] != '\0' && n < max_len; i++) {
        if (in[i] == '\\' && in[i + 1] != '\0') {
            i++;
            switch (in[i]) {
            case 'r':  out[n++] = '\r'; break;
            case 'n':  out[n++] = '\n'; break;
            case 't':  out[n++] = '\t'; break;
            case '\\': out[n++] = '\\'; break;
            case 'x':
                if (isxdigit((unsigned char)in[i + 1]) && isxdigit((unsigned char)in[i + 2])) {
                    char hx[3] = { in[i + 1], in[i + 2], '\0' };
                    out[n++] = (uint8_t)strtoul(hx, NULL, 16);
                    i += 2;
                }
                break;
            default:
                out[n++] = (uint8_t)in[i];
                break;
            }
        } else {
            out[n++] = (uint8_t)in[i];
        }
    }
    return n;
}

static size_t parse_hex_bytes(const char *str, uint8_t *out, size_t max_len)
{
    size_t n = 0U;
    const char *p = str;
    while (p && *p && n < max_len) {
        while (*p && (*p == ' ' || *p == ',' || *p == ':' || *p == ';')) p++;
        if (!*p) break;
        char *end = NULL;
        unsigned long v = strtoul(p, &end, 16);
        if (end == p) break;
        out[n++] = (uint8_t)(v & 0xFFU);
        p = end;
    }
    return n;
}

static void print_rx_bytes(const uint8_t *buf, size_t len, const char *display_fmt)
{
    if (len == 0U) return;
    if (strcmp(display_fmt, "ascii") == 0) {
        for (size_t i = 0; i < len; i++) {
            uint8_t c = buf[i];
            if (c == '\r') continue;
            putchar((c == '\n' || c == '\t' || (c >= 32U && c <= 126U)) ? (char)c : '.');
        }
        fflush(stdout);
        return;
    }
    for (size_t off = 0; off < len; off += 16U) {
        printf("    %04zX: ", off);
        for (size_t i = 0; i < 16U; i++) {
            if (off + i < len) printf("%02X ", (unsigned)buf[off + i]);
            else printf("   ");
            if (i == 7U) putchar(' ');
        }
        printf(" |");
        for (size_t i = 0; i < 16U && off + i < len; i++) {
            uint8_t c = buf[off + i];
            putchar((c >= 32U && c <= 126U) ? (char)c : '.');
        }
        printf("|\n");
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
           "  [IP] | --ip | --host <ip>  OmniPy board / emulator IP (default: %s)\n"
           "  --port <port>        Z-Protocol port (default: %u)\n"
           "  --proto <udp|tcp>    Transport protocol (default: %s)\n"
           "  --cmd <name>         loopback | send | listen | baud-test | chat\n"
           "  --baud <rate>        Baud rate up to 6000000 (default: %u)\n"
           "  --fmt <8N1|8E1|...>  Serial framing: 8N1, 8E1, 8O1, 8N2, 9N1 (default: %s)\n"
           "  --text <string>      ASCII string to send (supports \\r \\n \\t \\xNN)\n"
           "  --hex \"HH,HH,...\"    Raw hex bytes to send\n"
           "  --rx-ms <ms>         Wait for RX response after send (default: 300 ms)\n"
           "  --duration <ms>      Listen window duration in ms (default: 2000 ms)\n"
           "  --display <both|ascii> RX output formatting (default: both)\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
           OMNI_USE_TCP ? "tcp" : "udp", (unsigned)UART_DEFAULT_BAUD, UART_DEFAULT_FMT);
}

static int cmd_loopback(omni_device_t *dev, uint32_t baud, uint8_t bits,
                        uint8_t stop, omni_uart_parity_t parity)
{
    printf("  [1/2] Built-in omni_usart1_loopback_test(%u bps)...\n", (unsigned)baud);
    omni_status_t st = omni_usart1_loopback_test(dev, baud);
    if (st != OMNI_OK) {
        fprintf(stderr, "    [FAIL] Built-in loopback failed: %s\n", omni_status_str(st));
        fprintf(stderr, "    Hint: Short K3.3 (TX/PA9) <-> K3.2 (RX/PA10) on board, or enable RS232 Loopback in emulator.\n");
        return 2;
    }
    printf("    [PASS] Built-in 38-byte ASCII loopback verified!\n\n");

    printf("  [2/2] Custom binary framing check (%u bps %u%c%u, 64 bytes)...\n",
           (unsigned)baud, (unsigned)bits, parity_char(parity), (unsigned)stop);
    st = omni_usart1_open(dev, baud, bits, stop, parity);
    if (st == OMNI_OK) st = omni_usart1_flush(dev);
    if (st != OMNI_OK) {
        fprintf(stderr, "    [FAIL] Reconfigure/flush failed: %s\n", omni_status_str(st));
        return 2;
    }

    uint8_t tx[64], rx[64];
    for (size_t i = 0; i < sizeof(tx); i++) tx[i] = (uint8_t)((i * 3U) ^ 0x5AU);
    memset(rx, 0, sizeof(rx));

    size_t written = 0, got = 0;
    uint16_t avail = 0;
    st = omni_usart1_write(dev, tx, sizeof(tx), &written);
    if (st != OMNI_OK || written != sizeof(tx)) {
        fprintf(stderr, "    [FAIL] Write failed (sent=%zu, status=%s)\n", written, omni_status_str(st));
        return 2;
    }
    omni_sleep_ms(30U);
    omni_usart1_available(dev, &avail);
    st = omni_usart1_read(dev, rx, sizeof(rx), 500U, &got);
    if (st != OMNI_OK || got != sizeof(tx) || memcmp(tx, rx, sizeof(tx)) != 0) {
        fprintf(stderr, "    [FAIL] Binary verify mismatch (avail=%u, got=%zu, status=%s)\n",
                (unsigned)avail, got, omni_status_str(st));
        return 2;
    }
    printf("    [PASS] Binary 64-byte loopback matched 100%% (DMA avail=%u B)!\n", (unsigned)avail);
    return 0;
}

static int cmd_baud_test(omni_device_t *dev)
{
    static const uint32_t rates[] = { 9600U, 19200U, 38400U, 57600U, 115200U, 230400U, 460800U, 921600U };
    const size_t n = sizeof(rates) / sizeof(rates[0]);
    int passed = 0;

    printf("  Sweeping %zu standard USART1 baud rates (loopback):\n", n);
    for (size_t i = 0; i < n; i++) {
        omni_status_t st = omni_usart1_loopback_test(dev, rates[i]);
        printf("    %7u bps : [%s] (%s)\n",
               (unsigned)rates[i], (st == OMNI_OK) ? "PASS" : "FAIL", omni_status_str(st));
        if (st == OMNI_OK) passed++;
    }
    printf("\n  Baud sweep result: %d/%zu rates passed.\n", passed, n);
    return (passed == (int)n) ? 0 : 2;
}

static int cmd_chat(omni_device_t *dev)
{
    printf("  Interactive USART1 Console — type text + Enter to send.\n");
    printf("  Meta-commands: /hex AA,BB  |  /avail  |  /flush  |  /quit\n\n");

    char line[512];
    uint8_t rx[OMNI_USART1_MAX_PACKET_BYTES];

    while (true) {
        printf("usart1> ");
        fflush(stdout);
        if (!fgets(line, sizeof(line), stdin)) break;

        size_t len = strlen(line);
        while (len > 0U && (line[len - 1U] == '\n' || line[len - 1U] == '\r')) {
            line[--len] = '\0';
        }
        if (strcmp(line, "/quit") == 0 || strcmp(line, "/exit") == 0) break;
        if (strcmp(line, "/flush") == 0) {
            omni_usart1_flush(dev);
            printf("  [flushed]\n");
            continue;
        }
        if (strcmp(line, "/avail") == 0) {
            uint16_t av = 0;
            omni_usart1_available(dev, &av);
            printf("  [DMA RX available: %u bytes]\n", (unsigned)av);
            continue;
        }
        if (strncmp(line, "/hex ", 5) == 0) {
            uint8_t tx[256];
            size_t n = parse_hex_bytes(line + 5, tx, sizeof(tx));
            if (n > 0U) omni_usart1_write(dev, tx, n, NULL);
        } else if (len > 0U) {
            char tx_line[520];
            snprintf(tx_line, sizeof(tx_line), "%s\r\n", line);
            omni_usart1_write_str(dev, tx_line);
        }

        size_t got = 0U;
        if (omni_usart1_read(dev, rx, sizeof(rx), 250U, &got) == OMNI_OK && got > 0U) {
            printf("  RX (%zu B):\n", got);
            print_rx_bytes(rx, got, "both");
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *host        = OMNI_BOARD_IP;
    uint16_t    port        = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp     = (OMNI_USE_TCP != 0);
    const char *cmd         = UART_DEFAULT_CMD;
    uint32_t    baud        = (uint32_t)(UART_DEFAULT_BAUD);
    const char *fmt_str     = UART_DEFAULT_FMT;
    const char *text_str    = "Hello OmniPy USART1!\\r\\n";
    const char *hex_str     = NULL;
    uint32_t    rx_ms       = 300U;
    uint32_t    duration_ms = 2000U;
    const char *display     = "both";

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)     port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)    use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc)      cmd = argv[++i];
        else if (strcmp(argv[i], "--baud") == 0 && i + 1 < argc)     baud = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--fmt") == 0 && i + 1 < argc)      fmt_str = argv[++i];
        else if (strcmp(argv[i], "--text") == 0 && i + 1 < argc)     text_str = argv[++i];
        else if (strcmp(argv[i], "--hex") == 0 && i + 1 < argc)      hex_str = argv[++i];
        else if (strcmp(argv[i], "--rx-ms") == 0 && i + 1 < argc)    rx_ms = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--duration") == 0 && i + 1 < argc) duration_ms = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--display") == 0 && i + 1 < argc)  display = argv[++i];
        else if (is_ipv4_arg(argv[i]))                               host = argv[i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    uint8_t bits = 8U, stop = 1U;
    omni_uart_parity_t parity = OMNI_UART_PARITY_NONE;
    if (!parse_fmt(fmt_str, &bits, &stop, &parity)) {
        fprintf(stderr, "[ERROR] Invalid --fmt '%s' (expected e.g. 8N1, 8E1, 8O1, 8N2)\n", fmt_str);
        return 1;
    }

    printf("===================================================================\n");
    printf("  OmniPy TTL UART Tool — STM32 USART1 (K3: PA9 TX / PA10 RX)\n");
    printf("===================================================================\n");
    printf("Target : %s://%s:%u | Cmd: %s | Port: %u bps %u%c%u\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, cmd,
           (unsigned)baud, (unsigned)bits, parity_char(parity), (unsigned)stop);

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
    if (strcmp(cmd, "loopback") == 0) {
        rc = cmd_loopback(dev, baud, bits, stop, parity);
    } else if (strcmp(cmd, "baud-test") == 0) {
        rc = cmd_baud_test(dev);
    } else if (strcmp(cmd, "send") == 0) {
        omni_status_t st = omni_usart1_open(dev, baud, bits, stop, parity);
        if (st == OMNI_OK) st = omni_usart1_flush(dev);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] USART1 open/flush failed: %s\n", omni_status_str(st));
            rc = 2;
        } else {
            uint8_t tx[2048];
            size_t tx_len = hex_str ? parse_hex_bytes(hex_str, tx, sizeof(tx))
                                    : unescape_text(text_str, tx, sizeof(tx));
            size_t written = 0U;
            st = omni_usart1_write(dev, tx, tx_len, &written);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] USART1 write failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  TX (%zu B):\n", written);
                print_rx_bytes(tx, written, "both");
                if (rx_ms > 0U) {
                    uint8_t rx[OMNI_USART1_MAX_PACKET_BYTES];
                    size_t got = 0U;
                    st = omni_usart1_read(dev, rx, sizeof(rx), rx_ms, &got);
                    if (st == OMNI_OK && got > 0U) {
                        printf("  RX (%zu B):\n", got);
                        print_rx_bytes(rx, got, display);
                    } else {
                        printf("  RX: (0 bytes received within %u ms)\n", (unsigned)rx_ms);
                    }
                }
            }
        }
    } else if (strcmp(cmd, "listen") == 0) {
        omni_status_t st = omni_usart1_open(dev, baud, bits, stop, parity);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] USART1 open failed: %s\n", omni_status_str(st));
            rc = 2;
        } else {
            printf("  Listening on USART1 for %u ms...\n", (unsigned)duration_ms);
            uint8_t rx[OMNI_USART1_MAX_PACKET_BYTES];
            uint32_t elapsed = 0U;
            size_t total = 0U;
            while (elapsed < duration_ms) {
                uint32_t step = (duration_ms - elapsed > 200U) ? 200U : (duration_ms - elapsed);
                size_t got = 0U;
                st = omni_usart1_read(dev, rx, sizeof(rx), step, &got);
                if (st != OMNI_OK) {
                    fprintf(stderr, "[ERROR] Read error: %s\n", omni_status_str(st));
                    rc = 2;
                    break;
                }
                if (got > 0U) {
                    total += got;
                    print_rx_bytes(rx, got, display);
                }
                elapsed += step;
            }
            printf("\n  Listen complete: %zu total byte(s) received.\n", total);
        }
    } else if (strcmp(cmd, "chat") == 0) {
        if (omni_usart1_open(dev, baud, bits, stop, parity) != OMNI_OK) {
            fprintf(stderr, "[ERROR] USART1 open failed\n");
            rc = 2;
        } else {
            omni_usart1_flush(dev);
            rc = cmd_chat(dev);
        }
    } else {
        fprintf(stderr, "[ERROR] Unknown --cmd '%s'\n", cmd);
        print_usage(argv[0]);
        rc = 1;
    }

    omni_disconnect(dev);
    return rc;
}
