/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/rs485_app <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — Half-Duplex RS485, Modbus RTU & OSDP Controller
 *
 * Hardware Mapping on OmniPy STM32F429 Gen3 (wifi_omnipy_v105C, Connector J2):
 *   - Peripheral     : STM32 USART2 (DMA1 Stream 6 TX / Stream 5 RX, 8192 B RX)
 *   - Transceiver IC : SP3481CN (PD5 TX, PD6 RX, PD4 DE, PD3 ~RE — auto-toggled)
 *   - Terminal Block : J2 (Pin 1: +12V, Pin 2: A/F+, Pin 3: B/F-, Pin 4: GND)
 *
 * Commands (`--cmd`):
 *   status (default) : Query USART2 RS485 mode (Normal / OSDP Master / Slave) & RX avail
 *   osdp-probe       : Send raw SIA OSDP v2 ID (0x61) + POLL (0x60) frame with CRC-16
 *   osdp-master      : Enable firmware OSDP Master (CP) mode (+ optional --osdp-cmd)
 *   osdp-slave       : Enable firmware OSDP Slave (PD) mode
 *   normal           : Return USART2 to Normal raw half-duplex RS485 mode
 *   modbus-read      : Modbus RTU Master FC 0x03 (Holding) or FC 0x04 (Input) registers
 *   modbus-write     : Modbus RTU Master FC 0x06 (Write Single Register)
 *   modbus-scan      : Scan Modbus RTU slave IDs (--start .. --end)
 *   transact         : Raw half-duplex RS485 frame TX + RX (--hex or --text)
 *   listen           : Passive RS485 bus sniffer (--duration ms)
 *
 * Examples:
 *   ./bin/rs485_app
 *   ./bin/rs485_app --cmd osdp-probe --pd-addr 0
 *   ./bin/rs485_app --cmd modbus-read --baud 9600 --slave 1 --fc 3 --reg 0 --qty 4
 *   ./bin/rs485_app --cmd transact --hex "53,00,08,00,04,61,00,00" --timeout 300
 *   ./bin/rs485_app --cmd osdp-master --pd-addr 0 --osdp-cmd 0x6A --hex "00,02,01,01,01"
 * ============================================================================ */

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>

/* ---- Additional Compile-Time Defaults (override via config.opt or CLI) ---- */
#ifndef RS485_DEFAULT_CMD
  #define RS485_DEFAULT_CMD      "status"
#endif
#ifndef RS485_DEFAULT_BAUD
  #define RS485_DEFAULT_BAUD     9600U
#endif
#ifndef RS485_DEFAULT_FMT
  #define RS485_DEFAULT_FMT      "8N1"
#endif

static const char *rs485_mode_name(omni_rs485_mode_t m)
{
    switch (m) {
    case OMNI_RS485_MODE_NORMAL:      return "NORMAL (Raw Half-Duplex RS485)";
    case OMNI_RS485_MODE_OSDP_MASTER: return "OSDP MASTER (Control Panel)";
    case OMNI_RS485_MODE_OSDP_SLAVE:  return "OSDP SLAVE (Peripheral Device)";
    default:                          return "UNKNOWN";
    }
}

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

static void print_hex_dump(const uint8_t *buf, size_t len)
{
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

/* Standard Modbus RTU CRC-16 (poly 0xA001, init 0xFFFF, little-endian appended) */
static uint16_t modbus_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i];
        for (int b = 0; b < 8; b++) {
            if (crc & 0x0001U) crc = (uint16_t)((crc >> 1) ^ 0xA001U);
            else               crc >>= 1;
        }
    }
    return crc;
}

/* Standard SIA OSDP v2 CRC-16 (poly 0x1021, init 0x1D0F, little-endian appended) */
static uint16_t osdp_crc16(const uint8_t *data, size_t len)
{
    uint16_t crc = 0x1D0FU;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000U) crc = (uint16_t)(((crc << 1) ^ 0x1021U) & 0xFFFFU);
            else               crc = (uint16_t)((crc << 1) & 0xFFFFU);
        }
    }
    return crc;
}

static size_t build_osdp_frame(uint8_t *out, uint8_t pd_addr, uint8_t seq,
                               uint8_t cmd_code, const uint8_t *payload, size_t plen)
{
    uint16_t total = (uint16_t)(6U + plen + 2U); /* SOM+ADDR+LEN(2)+CTRL+CMD + payload + CRC16 */
    out[0] = 0x53U;                              /* OSDP SOM */
    out[1] = (uint8_t)(pd_addr & 0x7FU);
    out[2] = (uint8_t)(total & 0xFFU);
    out[3] = (uint8_t)((total >> 8) & 0xFFU);
    out[4] = (uint8_t)((seq & 0x03U) | 0x04U);   /* bit2 = CRC-16 enabled */
    out[5] = cmd_code;
    if (plen > 0U && payload) memcpy(out + 6, payload, plen);
    uint16_t crc = osdp_crc16(out, 6U + plen);
    out[6U + plen]     = (uint8_t)(crc & 0xFFU);
    out[6U + plen + 1] = (uint8_t)((crc >> 8) & 0xFFU);
    return (size_t)total;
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
           "  --cmd <name>         status | osdp-probe | osdp-master | osdp-slave | normal |\n"
           "                       modbus-read | modbus-write | modbus-scan | transact | listen\n"
           "  --baud <rate>        RS485 baud rate (default: %u)\n"
           "  --fmt <8N1|8E1|...>  Serial framing (default: %s)\n"
           "  --timeout <ms>       RX reply timeout in ms (default: 400)\n"
           "  --duration <ms>      Listen duration in ms (default: 2000)\n"
           "  --pd-addr <0..126>   OSDP PD address (default: 0)\n"
           "  --osdp-cmd <hex>     OSDP command byte for osdp-master/slave (e.g. 0x69, 0x6A)\n"
           "  --slave <1..247>     Modbus RTU slave address (default: 1)\n"
           "  --fc <3|4>           Modbus read function code: 3=Holding, 4=Input (default: 3)\n"
           "  --reg <addr>         Modbus register address (default: 0)\n"
           "  --qty <1..64>        Modbus register quantity to read (default: 4)\n"
           "  --val <0..65535>     Modbus register value for modbus-write\n"
           "  --start <id>         Modbus scan start slave ID (default: 1)\n"
           "  --end <id>           Modbus scan end slave ID (default: 8)\n"
           "  --hex \"HH,HH,...\"    Raw hex bytes for transact / osdp-cmd payload\n"
           "  --text <string>      Raw ASCII string for transact\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
           OMNI_USE_TCP ? "tcp" : "udp", (unsigned)RS485_DEFAULT_BAUD, RS485_DEFAULT_FMT);
}

static int cmd_osdp_probe(omni_device_t *dev, uint32_t baud, uint8_t bits,
                          uint8_t stop, omni_uart_parity_t parity,
                          uint8_t pd_addr, uint32_t timeout_ms)
{
    /* Ensure raw Normal mode on USART2 */
    omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_NORMAL, pd_addr, true, baud);
    omni_status_t st = omni_rs485_usart2_open(dev, baud, bits, stop, parity);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] USART2 open failed: %s\n", omni_status_str(st));
        return 2;
    }

    /* 1. Send raw OSDP osdp_ID (0x61) request with 1-byte payload 0x00 */
    uint8_t id_payload[1] = { 0x00U };
    uint8_t tx[32], rx[256];
    size_t tx_len = build_osdp_frame(tx, pd_addr, 1U, 0x61U, id_payload, sizeof(id_payload));
    size_t rx_len = 0U;

    printf("  [1/2] Sending raw SIA OSDP v2 osdp_ID (0x61) to PD=0x%02X (%zu B):\n",
           (unsigned)pd_addr, tx_len);
    print_hex_dump(tx, tx_len);

    st = omni_rs485_usart2_transact(dev, tx, tx_len, rx, sizeof(rx), timeout_ms, &rx_len);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] RS485 transact failed: %s\n", omni_status_str(st));
        return 2;
    }
    if (rx_len == 0U) {
        printf("  No reply received within %u ms (connect an OSDP PD on J2 or enable virtual OSDP Slave).\n",
               (unsigned)timeout_ms);
        return 0;
    }

    printf("  Received %zu byte(s):\n", rx_len);
    print_hex_dump(rx, rx_len);

    /* Find SOM 0x53 and validate CRC-16 */
    size_t som = 0U;
    while (som < rx_len && rx[som] != 0x53U) som++;
    if (som + 8U <= rx_len) {
        const uint8_t *f = rx + som;
        uint16_t flen = (uint16_t)(f[2] | ((uint16_t)f[3] << 8));
        if (flen >= 8U && som + flen <= rx_len) {
            uint16_t got_crc = (uint16_t)(f[flen - 2U] | ((uint16_t)f[flen - 1U] << 8));
            uint16_t exp_crc = osdp_crc16(f, flen - 2U);
            uint8_t reply_code = f[5];
            printf("  Decoded OSDP Reply : Addr=0x%02X | Code=0x%02X (%s) | CRC16=%s (0x%04X)\n",
                   (unsigned)(f[1] & 0x7FU), (unsigned)reply_code,
                   (reply_code == 0x45U) ? "osdp_PDID" : (reply_code == 0x40U ? "osdp_ACK" : "OTHER"),
                   (got_crc == exp_crc) ? "VALID" : "MISMATCH", (unsigned)got_crc);
            if (reply_code == 0x45U && flen >= 20U) {
                const uint8_t *p = f + 6;
                uint32_t serial = (uint32_t)p[5] | ((uint32_t)p[6] << 8) |
                                  ((uint32_t)p[7] << 16) | ((uint32_t)p[8] << 24);
                printf("    Vendor OUI=%02X:%02X:%02X | Model=%u | Ver=%u | Serial=0x%08X | FW=%u.%u.%u\n",
                       (unsigned)p[0], (unsigned)p[1], (unsigned)p[2],
                       (unsigned)p[3], (unsigned)p[4], (unsigned)serial,
                       (unsigned)p[9], (unsigned)p[10], (unsigned)p[11]);
            }
        }
    }

    /* 2. Send raw OSDP osdp_POLL (0x60) */
    tx_len = build_osdp_frame(tx, pd_addr, 2U, 0x60U, NULL, 0U);
    rx_len = 0U;
    printf("\n  [2/2] Sending raw SIA OSDP v2 osdp_POLL (0x60) to PD=0x%02X:\n", (unsigned)pd_addr);
    st = omni_rs485_usart2_transact(dev, tx, tx_len, rx, sizeof(rx), timeout_ms, &rx_len);
    if (st == OMNI_OK && rx_len > 0U) {
        printf("  Received %zu byte(s):\n", rx_len);
        print_hex_dump(rx, rx_len);
    } else {
        printf("  Poll reply: %zu byte(s) (%s)\n", rx_len, omni_status_str(st));
    }
    return 0;
}

static int cmd_modbus_read(omni_device_t *dev, uint32_t baud, uint8_t bits,
                           uint8_t stop, omni_uart_parity_t parity,
                           uint8_t slave, uint8_t fc, uint16_t reg, uint16_t qty,
                           uint32_t timeout_ms)
{
    if (fc != 3U && fc != 4U) fc = 3U;
    if (qty == 0U || qty > 64U) qty = 4U;

    omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_NORMAL, 0U, true, baud);
    omni_status_t st = omni_rs485_usart2_open(dev, baud, bits, stop, parity);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] USART2 open failed: %s\n", omni_status_str(st));
        return 2;
    }

    uint8_t req[8];
    req[0] = slave;
    req[1] = fc;
    req[2] = (uint8_t)(reg >> 8);
    req[3] = (uint8_t)(reg & 0xFFU);
    req[4] = (uint8_t)(qty >> 8);
    req[5] = (uint8_t)(qty & 0xFFU);
    uint16_t crc = modbus_crc16(req, 6U);
    req[6] = (uint8_t)(crc & 0xFFU);
    req[7] = (uint8_t)(crc >> 8);

    printf("  Modbus RTU TX (Slave=%u, FC=0x%02X, Reg=%u, Qty=%u):\n",
           (unsigned)slave, (unsigned)fc, (unsigned)reg, (unsigned)qty);
    print_hex_dump(req, sizeof(req));

    uint8_t rx[256];
    size_t rx_len = 0U;
    st = omni_rs485_usart2_transact(dev, req, sizeof(req), rx, sizeof(rx), timeout_ms, &rx_len);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] RS485 transact failed: %s\n", omni_status_str(st));
        return 2;
    }
    if (rx_len == 0U) {
        printf("  Modbus RX: No response within %u ms (no Modbus slave at ID %u).\n",
               (unsigned)timeout_ms, (unsigned)slave);
        return 0;
    }

    printf("  Modbus RX (%zu bytes):\n", rx_len);
    print_hex_dump(rx, rx_len);

    if (rx_len < 5U) {
        fprintf(stderr, "  [WARN] Short Modbus frame (%zu bytes)\n", rx_len);
        return 2;
    }
    uint16_t got_crc = (uint16_t)(rx[rx_len - 2U] | ((uint16_t)rx[rx_len - 1U] << 8));
    uint16_t exp_crc = modbus_crc16(rx, rx_len - 2U);
    if (got_crc != exp_crc) {
        fprintf(stderr, "  [FAIL] Modbus CRC-16 mismatch: got=0x%04X expected=0x%04X\n",
                (unsigned)got_crc, (unsigned)exp_crc);
        return 2;
    }
    if (rx[1] == (uint8_t)(fc | 0x80U)) {
        printf("  Modbus Exception: Slave=%u FC=0x%02X ExceptionCode=0x%02X\n",
               (unsigned)rx[0], (unsigned)rx[1], (unsigned)rx[2]);
        return 2;
    }
    uint8_t bcnt = rx[2];
    if (rx[0] != slave || rx[1] != fc || (size_t)(3U + bcnt + 2U) > rx_len) {
        fprintf(stderr, "  [WARN] Unexpected Modbus header/length\n");
        return 2;
    }
    printf("  Decoded Registers (CRC-16 VALID):\n");
    for (uint16_t i = 0; i < (uint16_t)(bcnt / 2U); i++) {
        uint16_t v = (uint16_t)(((uint16_t)rx[3U + 2U * i] << 8) | rx[4U + 2U * i]);
        printf("    Reg[%u] = 0x%04X  (%5u unsigned | %6d signed)\n",
               (unsigned)(reg + i), (unsigned)v, (unsigned)v, (int)(int16_t)v);
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *host        = OMNI_BOARD_IP;
    uint16_t    port        = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp     = (OMNI_USE_TCP != 0);
    const char *cmd         = RS485_DEFAULT_CMD;
    uint32_t    baud        = (uint32_t)(RS485_DEFAULT_BAUD);
    const char *fmt_str     = RS485_DEFAULT_FMT;
    uint32_t    timeout_ms  = 400U;
    uint32_t    duration_ms = 2000U;
    uint8_t     pd_addr     = 0U;
    int         osdp_cmd    = -1;
    uint8_t     slave       = 1U;
    uint8_t     fc          = 3U;
    uint16_t    reg         = 0U;
    uint16_t    qty         = 4U;
    uint16_t    val         = 0U;
    uint8_t     scan_start  = 1U;
    uint8_t     scan_end    = 8U;
    const char *hex_str     = NULL;
    const char *text_str    = NULL;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)     port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)    use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc)      cmd = argv[++i];
        else if (strcmp(argv[i], "--baud") == 0 && i + 1 < argc)     baud = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--fmt") == 0 && i + 1 < argc)      fmt_str = argv[++i];
        else if (strcmp(argv[i], "--timeout") == 0 && i + 1 < argc)  timeout_ms = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--duration") == 0 && i + 1 < argc) duration_ms = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--pd-addr") == 0 && i + 1 < argc)  pd_addr = (uint8_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--osdp-cmd") == 0 && i + 1 < argc) osdp_cmd = (int)strtol(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--slave") == 0 && i + 1 < argc)    slave = (uint8_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--fc") == 0 && i + 1 < argc)       fc = (uint8_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--reg") == 0 && i + 1 < argc)      reg = (uint16_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--qty") == 0 && i + 1 < argc)      qty = (uint16_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--val") == 0 && i + 1 < argc)      val = (uint16_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--start") == 0 && i + 1 < argc)    scan_start = (uint8_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--end") == 0 && i + 1 < argc)      scan_end = (uint8_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--hex") == 0 && i + 1 < argc)      hex_str = argv[++i];
        else if (strcmp(argv[i], "--text") == 0 && i + 1 < argc)     text_str = argv[++i];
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

    printf("===================================================================\n");
    printf("  OmniPy RS485 / Modbus RTU / OSDP Tool — STM32 USART2 (J2 SP3481)\n");
    printf("===================================================================\n");
    printf("Target : %s://%s:%u | Cmd: %s | RS485: %u bps %s\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, cmd, (unsigned)baud, fmt_str);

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

    if (strcmp(cmd, "status") == 0) {
        omni_rs485_mode_t cur_mode = OMNI_RS485_MODE_NORMAL;
        st = omni_rs485_usart2_get_mode(dev, &cur_mode);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] get_mode failed: %s\n", omni_status_str(st));
            rc = 2;
        } else {
            printf("  USART2 RS485 Mode   : %d — %s\n", (int)cur_mode, rs485_mode_name(cur_mode));
            if (cur_mode == OMNI_RS485_MODE_NORMAL) {
                uint16_t avail = 0;
                st = omni_rs485_usart2_open(dev, baud, bits, stop, parity);
                if (st == OMNI_OK) st = omni_rs485_usart2_available(dev, &avail);
                if (st == OMNI_OK) {
                    printf("  USART2 Config       : %u bps %s | DMA RX Unread: %u bytes\n",
                           (unsigned)baud, fmt_str, (unsigned)avail);
                } else {
                    fprintf(stderr, "[ERROR] USART2 config/avail failed: %s\n", omni_status_str(st));
                    rc = 2;
                }
            }
        }
    } else if (strcmp(cmd, "osdp-probe") == 0) {
        rc = cmd_osdp_probe(dev, baud, bits, stop, parity, pd_addr, timeout_ms);
    } else if (strcmp(cmd, "osdp-master") == 0 || strcmp(cmd, "osdp-slave") == 0 || strcmp(cmd, "normal") == 0) {
        omni_rs485_mode_t m = (strcmp(cmd, "osdp-master") == 0) ? OMNI_RS485_MODE_OSDP_MASTER
                            : (strcmp(cmd, "osdp-slave")  == 0) ? OMNI_RS485_MODE_OSDP_SLAVE
                                                                : OMNI_RS485_MODE_NORMAL;
        st = omni_rs485_usart2_set_mode(dev, m, pd_addr, true, baud);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] set_mode failed: %s\n", omni_status_str(st));
            rc = 2;
        } else {
            omni_rs485_mode_t rb = OMNI_RS485_MODE_NORMAL;
            omni_rs485_usart2_get_mode(dev, &rb);
            printf("  USART2 Mode Set     : %s (PD=0x%02X, %u bps, CRC-16)\n",
                   rs485_mode_name(rb), (unsigned)pd_addr, (unsigned)baud);
            if (osdp_cmd >= 0 && m != OMNI_RS485_MODE_NORMAL) {
                uint8_t payload[256];
                size_t plen = hex_str ? parse_hex_bytes(hex_str, payload, sizeof(payload)) : 0U;
                st = omni_rs485_usart2_osdp_cmd(dev, (uint8_t)osdp_cmd, payload, (uint16_t)plen);
                if (st != OMNI_OK) {
                    fprintf(stderr, "[ERROR] osdp_cmd 0x%02X failed: %s\n", osdp_cmd, omni_status_str(st));
                    rc = 2;
                } else {
                    printf("  Dispatched OSDP Cmd : 0x%02X (%zu payload bytes) [OK]\n", osdp_cmd, plen);
                }
            }
        }
    } else if (strcmp(cmd, "modbus-read") == 0) {
        rc = cmd_modbus_read(dev, baud, bits, stop, parity, slave, fc, reg, qty, timeout_ms);
    } else if (strcmp(cmd, "modbus-write") == 0) {
        omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_NORMAL, 0U, true, baud);
        st = omni_rs485_usart2_open(dev, baud, bits, stop, parity);
        if (st != OMNI_OK) { fprintf(stderr, "[ERROR] USART2 open failed: %s\n", omni_status_str(st)); rc = 2; }
        else {
            uint8_t req[8] = {
                slave, 0x06U,
                (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFFU),
                (uint8_t)(val >> 8), (uint8_t)(val & 0xFFU), 0, 0
            };
            uint16_t crc = modbus_crc16(req, 6U);
            req[6] = (uint8_t)(crc & 0xFFU);
            req[7] = (uint8_t)(crc >> 8);
            printf("  Modbus RTU FC 0x06 Write (Slave=%u, Reg=%u, Val=0x%04X):\n",
                   (unsigned)slave, (unsigned)reg, (unsigned)val);
            print_hex_dump(req, sizeof(req));
            uint8_t rx[64];
            size_t rx_len = 0U;
            st = omni_rs485_usart2_transact(dev, req, sizeof(req), rx, sizeof(rx), timeout_ms, &rx_len);
            if (st != OMNI_OK) { fprintf(stderr, "[ERROR] Transact failed: %s\n", omni_status_str(st)); rc = 2; }
            else if (rx_len > 0U) {
                printf("  Reply (%zu B):\n", rx_len);
                print_hex_dump(rx, rx_len);
            } else {
                printf("  No reply within %u ms.\n", (unsigned)timeout_ms);
            }
        }
    } else if (strcmp(cmd, "modbus-scan") == 0) {
        omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_NORMAL, 0U, true, baud);
        omni_rs485_usart2_open(dev, baud, bits, stop, parity);
        if (scan_end < scan_start) scan_end = scan_start;
        printf("  Scanning Modbus RTU Slaves %u..%u (FC 0x03 Reg 0, timeout=%u ms):\n",
               (unsigned)scan_start, (unsigned)scan_end, (unsigned)timeout_ms);
        int found = 0;
        for (uint8_t id = scan_start; id <= scan_end; id++) {
            uint8_t req[8] = { id, 0x03U, 0x00U, 0x00U, 0x00U, 0x01U, 0, 0 };
            uint16_t crc = modbus_crc16(req, 6U);
            req[6] = (uint8_t)(crc & 0xFFU);
            req[7] = (uint8_t)(crc >> 8);
            uint8_t rx[64];
            size_t rx_len = 0U;
            if (omni_rs485_usart2_transact(dev, req, sizeof(req), rx, sizeof(rx), timeout_ms, &rx_len) == OMNI_OK && rx_len >= 5U) {
                printf("    Slave %3u : RESPONDED (%zu bytes)\n", (unsigned)id, rx_len);
                found++;
            }
        }
        printf("  Modbus scan complete: %d slave(s) found.\n", found);
    } else if (strcmp(cmd, "transact") == 0) {
        omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_NORMAL, 0U, true, baud);
        st = omni_rs485_usart2_open(dev, baud, bits, stop, parity);
        if (st != OMNI_OK) { fprintf(stderr, "[ERROR] USART2 open failed: %s\n", omni_status_str(st)); rc = 2; }
        else {
            uint8_t tx[OMNI_RS485_MAX_PACKET_BYTES];
            size_t tx_len = 0U;
            if (hex_str) tx_len = parse_hex_bytes(hex_str, tx, sizeof(tx));
            else if (text_str) { tx_len = strlen(text_str); if (tx_len > sizeof(tx)) tx_len = sizeof(tx); memcpy(tx, text_str, tx_len); }
            else {
                const char *def = "OMNIPY_RS485_PING\r\n";
                tx_len = strlen(def);
                memcpy(tx, def, tx_len);
            }
            printf("  RS485 TX (%zu B):\n", tx_len);
            print_hex_dump(tx, tx_len);
            uint8_t rx[OMNI_RS485_MAX_PACKET_BYTES];
            size_t rx_len = 0U;
            st = omni_rs485_usart2_transact(dev, tx, tx_len, rx, sizeof(rx), timeout_ms, &rx_len);
            if (st != OMNI_OK) { fprintf(stderr, "[ERROR] RS485 transact failed: %s\n", omni_status_str(st)); rc = 2; }
            else if (rx_len > 0U) {
                printf("  RS485 RX (%zu B):\n", rx_len);
                print_hex_dump(rx, rx_len);
            } else {
                printf("  RS485 RX: 0 bytes received within %u ms.\n", (unsigned)timeout_ms);
            }
        }
    } else if (strcmp(cmd, "listen") == 0) {
        omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_NORMAL, 0U, true, baud);
        omni_rs485_usart2_open(dev, baud, bits, stop, parity);
        printf("  Sniffing RS485 bus (USART2 @ %u bps %s) for %u ms...\n",
               (unsigned)baud, fmt_str, (unsigned)duration_ms);
        uint8_t rx[OMNI_RS485_MAX_PACKET_BYTES];
        uint32_t elapsed = 0U;
        size_t total = 0U;
        while (elapsed < duration_ms) {
            uint32_t step = (duration_ms - elapsed > 200U) ? 200U : (duration_ms - elapsed);
            size_t got = 0U;
            st = omni_rs485_usart2_read(dev, rx, sizeof(rx), step, &got);
            if (st != OMNI_OK) { fprintf(stderr, "[ERROR] Read error: %s\n", omni_status_str(st)); rc = 2; break; }
            if (got > 0U) {
                total += got;
                printf("  [+%u ms] RX %zu B:\n", (unsigned)elapsed, got);
                print_hex_dump(rx, got);
            }
            elapsed += step;
        }
        printf("  Listen complete: %zu total byte(s) captured.\n", total);
    } else {
        fprintf(stderr, "[ERROR] Unknown --cmd '%s'\n", cmd);
        print_usage(argv[0]);
        rc = 1;
    }

    omni_disconnect(dev);
    return rc;
}
