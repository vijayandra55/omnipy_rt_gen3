/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/spi_app <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — SPI Multi-Mode Bus Tool (SPI3 & SPI4)
 *
 * Exposed Hardware SPI Buses on OmniPy STM32F429 Gen3 (wifi_omnipy_v105C):
 *   - SPI3 (MOD1/J10/J11): PB3 SCK, PB4 MISO, PB5 MOSI, PA15 ~CS (APB1 42 MHz)
 *   - SPI4 (Connector U3): PE12 SCK, PE13 MISO, PE14 MOSI, PE11 ~CS (APB2 84 MHz)
 *
 * SPI Modes:
 *   Mode 0: CPOL=0, CPHA=0 (Idle LOW,  Sample RISING)
 *   Mode 1: CPOL=0, CPHA=1 (Idle LOW,  Sample FALLING)
 *   Mode 2: CPOL=1, CPHA=0 (Idle HIGH, Sample FALLING)
 *   Mode 3: CPOL=1, CPHA=1 (Idle HIGH, Sample RISING)
 *
 * Commands (`--cmd`):
 *   probe (default) : Probe both SPI3 (JEDEC Flash ID) & SPI4 (nRF24L01+ regs)
 *   flash-id        : Read JEDEC 0x9F ID on selected SPI bus & decode vendor/size
 *   flash-read      : Read bytes from SPI NOR flash (0x03) with hex dump / bin save
 *   nrf24           : Inspect nRF24L01+ 2.4 GHz radio registers on SPI4 (U3)
 *   xfer            : Full-duplex simultaneous MOSI/MISO transfer (`--tx`)
 *   wrrd            : Atomic single-~CS command write then response read
 *   loopback        : Verify MOSI <-> MISO jumper loopback on selected bus/mode
 *   mode-sweep      : Sweep SPI Modes 0..3 at configured clock rate
 *
 * Examples:
 *   ./bin/spi_app
 *   ./bin/spi_app --cmd nrf24 --set-ch 76
 *   ./bin/spi_app --cmd flash-id --bus 3 --mode 0 --clk 5250000
 *   ./bin/spi_app --cmd xfer --bus 3 --mode 3 --clk 5250000 --tx "9F,00,00,00"
 *   ./bin/spi_app --cmd wrrd --bus 4 --mode 0 --clk 4000000 --tx "07" --rx-len 1
 * ============================================================================ */

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

/* ---- Additional Compile-Time Defaults (override via config.opt or CLI) ---- */
#ifndef SPI_DEFAULT_CMD
  #define SPI_DEFAULT_CMD        "probe"
#endif
#ifndef SPI_DEFAULT_BUS
  #define SPI_DEFAULT_BUS        3U          /* 3 = SPI3 (MOD1), 4 = SPI4 (U3) */
#endif
#ifndef SPI_DEFAULT_MODE
  #define SPI_DEFAULT_MODE       0U          /* 0..3 */
#endif
#ifndef SPI_DEFAULT_CLK_HZ
  #define SPI_DEFAULT_CLK_HZ     5250000U
#endif

static const char *spi_mode_desc(omni_spi_mode_t m)
{
    switch (m) {
    case OMNI_SPI_MODE_0: return "Mode 0 (CPOL=0, CPHA=0: Idle LOW,  Sample RISING)";
    case OMNI_SPI_MODE_1: return "Mode 1 (CPOL=0, CPHA=1: Idle LOW,  Sample FALLING)";
    case OMNI_SPI_MODE_2: return "Mode 2 (CPOL=1, CPHA=0: Idle HIGH, Sample FALLING)";
    case OMNI_SPI_MODE_3: return "Mode 3 (CPOL=1, CPHA=1: Idle HIGH, Sample RISING)";
    default:              return "Unknown";
    }
}

static const char *jedec_vendor_name(uint8_t mfg)
{
    switch (mfg) {
    case 0xEF: return "Winbond";
    case 0xC2: return "Macronix";
    case 0xC8: return "GigaDevice";
    case 0x20: return "Micron / ST";
    case 0x01: return "Infineon / Spansion";
    case 0xBF: return "Microchip / SST";
    case 0x9D: return "ISSI";
    case 0x1F: return "Adesto / Atmel";
    default:   return "Unknown Vendor";
    }
}

static size_t parse_hex_bytes(const char *str, uint8_t *out, size_t max_len)
{
    if (!str || !out || max_len == 0U) return 0U;
    size_t n = 0U;
    const char *p = str;
    while (*p && n < max_len) {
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

static void print_hex_dump(uint32_t base, const uint8_t *buf, size_t len)
{
    for (size_t off = 0; off < len; off += 16U) {
        printf("  0x%06X: ", (unsigned)(base + off));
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

typedef struct {
    bool        use_spi4;
    omni_spi3_t spi3;
    omni_spi4_t spi4;
    uint32_t    actual_hz;
} spi_ctx_t;

static omni_status_t spi_ctx_open(spi_ctx_t *ctx, omni_device_t *dev,
                                  uint8_t bus, omni_spi_mode_t mode, uint32_t clk_hz)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->use_spi4 = (bus == 4U);
    omni_status_t st;
    if (ctx->use_spi4) {
        st = omni_spi4_open(&ctx->spi4, dev, mode, clk_hz);
        ctx->actual_hz = ctx->spi4.actual_clock_hz;
    } else {
        st = omni_spi3_open(&ctx->spi3, dev, mode, clk_hz);
        ctx->actual_hz = ctx->spi3.actual_clock_hz;
    }
    return st;
}

static omni_status_t spi_ctx_xfer(spi_ctx_t *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
    return ctx->use_spi4
           ? omni_spi4_xfer(&ctx->spi4, tx, rx, len)
           : omni_spi3_xfer(&ctx->spi3, tx, rx, len);
}

static omni_status_t spi_ctx_wrrd(spi_ctx_t *ctx, const uint8_t *tx, size_t tx_len,
                                  uint8_t *rx, size_t rx_len)
{
    return ctx->use_spi4
           ? omni_spi4_write_read(&ctx->spi4, tx, tx_len, rx, rx_len)
           : omni_spi3_write_read(&ctx->spi3, tx, tx_len, rx, rx_len);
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
           "  --cmd <name>         probe | flash-id | flash-read | nrf24 | xfer | wrrd | loopback | mode-sweep\n"
           "  --bus <3|4>          STM32 SPI3 (MOD1/PB3-5) or SPI4 (U3/PE11-14) (default: %u)\n"
           "  --mode <0..3>        SPI CPOL/CPHA mode 0..3 (default: %u)\n"
           "  --clk <Hz>           Target SCK frequency Hz (default: %u)\n"
           "  --tx \"HH,HH,...\"     Hex bytes to transmit (xfer / wrrd)\n"
           "  --rx-len <N>         Bytes to read in wrrd (1..1024)\n"
           "  --addr <hex>         24-bit start address for flash-read (default: 0x000000)\n"
           "  --len <N>            Byte count for flash-read (default: 64)\n"
           "  --out <file.bin>     Save flash-read binary to file\n"
           "  --set-ch <0..125>    Test writing & verifying nRF24L01+ RF_CH register\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
           OMNI_USE_TCP ? "tcp" : "udp", (unsigned)SPI_DEFAULT_BUS,
           (unsigned)SPI_DEFAULT_MODE, (unsigned)SPI_DEFAULT_CLK_HZ);
}

static int do_flash_id(spi_ctx_t *ctx)
{
    uint8_t tx[4] = { 0x9FU, 0x00U, 0x00U, 0x00U };
    uint8_t rx[4] = { 0 };
    omni_status_t st = spi_ctx_xfer(ctx, tx, rx, sizeof(tx));
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] SPI JEDEC RDID failed: %s\n", omni_status_str(st));
        return 2;
    }

    uint8_t mfg  = rx[1];
    uint8_t type = rx[2];
    uint8_t cap  = rx[3];
    printf("  SPI%u JEDEC RDID (0x9F) : raw=[%02X %02X %02X %02X] | Actual SCK=%u Hz\n",
           ctx->use_spi4 ? 4U : 3U,
           (unsigned)rx[0], (unsigned)rx[1], (unsigned)rx[2], (unsigned)rx[3],
           (unsigned)ctx->actual_hz);
    printf("    Manufacturer         : 0x%02X (%s)\n", (unsigned)mfg, jedec_vendor_name(mfg));
    printf("    Memory Type / Cap    : 0x%02X / 0x%02X", (unsigned)type, (unsigned)cap);
    if (cap >= 0x10U && cap <= 0x20U) {
        uint32_t bytes = 1UL << cap;
        printf(" (%u KB / %u Mbit)", (unsigned)(bytes / 1024U), (unsigned)((bytes * 8U) / (1024U * 1024U)));
    }
    printf("\n");
    return 0;
}

static omni_status_t nrf24_read_reg(omni_spi4_t *spi4, uint8_t reg, uint8_t *out_status, uint8_t *out_val)
{
    uint8_t tx[2] = { (uint8_t)(reg & 0x1FU), 0xFFU };
    uint8_t rx[2] = { 0, 0 };
    omni_status_t st = omni_spi4_xfer(spi4, tx, rx, 2U);
    if (st == OMNI_OK) {
        if (out_status) *out_status = rx[0];
        if (out_val)    *out_val    = rx[1];
    }
    return st;
}

static int do_nrf24_inspect(omni_device_t *dev, uint32_t clk_hz, int set_ch)
{
    omni_spi4_t spi4;
    omni_status_t st = omni_spi4_open(&spi4, dev, OMNI_SPI_MODE_0, clk_hz);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] SPI4 open failed: %s\n", omni_status_str(st));
        return 2;
    }

    if (set_ch >= 0 && set_ch <= 125) {
        uint8_t wtx[2] = { (uint8_t)(0x20U | 0x05U), (uint8_t)set_ch };
        uint8_t wrx[2] = { 0, 0 };
        st = omni_spi4_xfer(&spi4, wtx, wrx, 2U);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] nRF24 W_REGISTER RF_CH failed: %s\n", omni_status_str(st));
            return 2;
        }
        printf("  Wrote nRF24L01+ RF_CH = %d (%u MHz)\n", set_ch, (unsigned)(2400 + set_ch));
    }

    uint8_t status = 0, cfg = 0, en_aa = 0, en_rx = 0, aw = 0, rf_ch = 0, rf_setup = 0, fifo = 0;
    st = nrf24_read_reg(&spi4, 0x00U, &status, &cfg);
    if (st == OMNI_OK) st = nrf24_read_reg(&spi4, 0x01U, NULL, &en_aa);
    if (st == OMNI_OK) st = nrf24_read_reg(&spi4, 0x02U, NULL, &en_rx);
    if (st == OMNI_OK) st = nrf24_read_reg(&spi4, 0x03U, NULL, &aw);
    if (st == OMNI_OK) st = nrf24_read_reg(&spi4, 0x05U, NULL, &rf_ch);
    if (st == OMNI_OK) st = nrf24_read_reg(&spi4, 0x06U, NULL, &rf_setup);
    if (st == OMNI_OK) st = nrf24_read_reg(&spi4, 0x17U, NULL, &fifo);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] nRF24 register read failed: %s\n", omni_status_str(st));
        return 2;
    }

    uint8_t addr_tx[6] = { 0x0AU, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    uint8_t addr_rx[6] = { 0 };
    omni_spi4_xfer(&spi4, addr_tx, addr_rx, 6U);

    printf("  SPI4 (U3 PE11-14) nRF24L01+ Probe (Mode 0, Actual SCK=%u Hz):\n",
           (unsigned)spi4.actual_clock_hz);
    printf("    STATUS=0x%02X | CONFIG=0x%02X | EN_AA=0x%02X | EN_RXADDR=0x%02X | SETUP_AW=0x%02X\n",
           (unsigned)status, (unsigned)cfg, (unsigned)en_aa, (unsigned)en_rx, (unsigned)aw);
    printf("    RF_CH=%u (%u MHz) | RF_SETUP=0x%02X | FIFO_STATUS=0x%02X\n",
           (unsigned)(rf_ch & 0x7FU), (unsigned)(2400U + (rf_ch & 0x7FU)),
           (unsigned)rf_setup, (unsigned)fifo);
    printf("    RX_ADDR_P0 : %02X:%02X:%02X:%02X:%02X\n",
           (unsigned)addr_rx[1], (unsigned)addr_rx[2], (unsigned)addr_rx[3],
           (unsigned)addr_rx[4], (unsigned)addr_rx[5]);
    return 0;
}

int main(int argc, char **argv)
{
    const char *host       = OMNI_BOARD_IP;
    uint16_t    port       = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp    = (OMNI_USE_TCP != 0);
    const char *cmd        = SPI_DEFAULT_CMD;
    uint8_t     bus        = (uint8_t)(SPI_DEFAULT_BUS);
    uint8_t     mode_num   = (uint8_t)(SPI_DEFAULT_MODE);
    uint32_t    clk_hz     = (uint32_t)(SPI_DEFAULT_CLK_HZ);
    const char *tx_hex     = "9F,00,00,00";
    size_t      rx_len     = 3U;
    uint32_t    flash_addr = 0U;
    size_t      read_len   = 64U;
    const char *out_file   = NULL;
    int         set_ch     = -1;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)   port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)  use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc)    cmd = argv[++i];
        else if (strcmp(argv[i], "--bus") == 0 && i + 1 < argc)    bus = (uint8_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc)   mode_num = (uint8_t)(atoi(argv[++i]) & 3);
        else if (strcmp(argv[i], "--clk") == 0 && i + 1 < argc)    clk_hz = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--tx") == 0 && i + 1 < argc)     tx_hex = argv[++i];
        else if (strcmp(argv[i], "--rx-len") == 0 && i + 1 < argc) rx_len = (size_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--addr") == 0 && i + 1 < argc)   flash_addr = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--len") == 0 && i + 1 < argc)    read_len = (size_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)    out_file = argv[++i];
        else if (strcmp(argv[i], "--set-ch") == 0 && i + 1 < argc) set_ch = atoi(argv[++i]);
        else if (is_ipv4_arg(argv[i]))                             host = argv[i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    omni_spi_mode_t mode = (omni_spi_mode_t)(mode_num & 3U);

    const char *bus_label = (strcmp(cmd, "probe") == 0) ? "SPI3 & SPI4"
                          : (strcmp(cmd, "nrf24") == 0 || bus == 4U) ? "SPI4" : "SPI3";
    printf("===================================================================\n");
    printf("  OmniPy SPI Multi-Mode Bus Tool (SPI3=MOD1/42MHz, SPI4=U3/84MHz)\n");
    printf("===================================================================\n");
    printf("Target : %s://%s:%u | Cmd: %s | Bus: %s | %s\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, cmd,
           bus_label, spi_mode_desc(mode));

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
    spi_ctx_t ctx;

    if (strcmp(cmd, "probe") == 0) {
        omni_status_t st = spi_ctx_open(&ctx, dev, 3U, mode, clk_hz);
        if (st == OMNI_OK) rc = do_flash_id(&ctx);
        else { fprintf(stderr, "[ERROR] SPI3 open failed: %s\n", omni_status_str(st)); rc = 2; }
        printf("\n");
        int r4 = do_nrf24_inspect(dev, clk_hz, set_ch);
        if (rc == 0) rc = r4;
    } else if (strcmp(cmd, "flash-id") == 0) {
        omni_status_t st = spi_ctx_open(&ctx, dev, bus, mode, clk_hz);
        if (st != OMNI_OK) { fprintf(stderr, "[ERROR] SPI open failed: %s\n", omni_status_str(st)); rc = 2; }
        else rc = do_flash_id(&ctx);
    } else if (strcmp(cmd, "nrf24") == 0) {
        rc = do_nrf24_inspect(dev, clk_hz, set_ch);
    } else if (strcmp(cmd, "flash-read") == 0) {
        omni_status_t st = spi_ctx_open(&ctx, dev, bus, mode, clk_hz);
        if (st != OMNI_OK) { fprintf(stderr, "[ERROR] SPI open failed: %s\n", omni_status_str(st)); rc = 2; }
        else {
            if (read_len == 0U) read_len = 64U;
            uint8_t *buf = (uint8_t *)malloc(read_len);
            if (!buf) { rc = 3; }
            else {
                size_t done = 0U;
                while (done < read_len) {
                    size_t chunk = (read_len - done > 256U) ? 256U : (read_len - done);
                    uint32_t a = flash_addr + (uint32_t)done;
                    uint8_t cmd_hdr[4] = { 0x03U, (uint8_t)(a >> 16), (uint8_t)(a >> 8), (uint8_t)a };
                    st = spi_ctx_wrrd(&ctx, cmd_hdr, 4U, buf + done, chunk);
                    if (st != OMNI_OK) {
                        fprintf(stderr, "[ERROR] Flash read at 0x%06X failed: %s\n",
                                (unsigned)a, omni_status_str(st));
                        rc = 2;
                        break;
                    }
                    done += chunk;
                }
                if (rc == 0) {
                    printf("  SPI%u Flash Read @ 0x%06X (%zu bytes, SCK=%u Hz):\n",
                           ctx.use_spi4 ? 4U : 3U, (unsigned)flash_addr, read_len, (unsigned)ctx.actual_hz);
                    print_hex_dump(flash_addr, buf, read_len);
                    if (out_file) {
                        FILE *fp = fopen(out_file, "wb");
                        if (fp) {
                            fwrite(buf, 1, read_len, fp);
                            fclose(fp);
                            printf("  Saved %zu bytes to %s\n", read_len, out_file);
                        }
                    }
                }
                free(buf);
            }
        }
    } else if (strcmp(cmd, "xfer") == 0) {
        uint8_t tx[OMNI_SPI_MAX_PACKET_BYTES], rx[OMNI_SPI_MAX_PACKET_BYTES];
        size_t n = parse_hex_bytes(tx_hex, tx, sizeof(tx));
        if (n == 0U) { fprintf(stderr, "[ERROR] Invalid --tx hex bytes\n"); rc = 1; }
        else if (spi_ctx_open(&ctx, dev, bus, mode, clk_hz) != OMNI_OK) {
            fprintf(stderr, "[ERROR] SPI open failed\n"); rc = 2;
        } else {
            memset(rx, 0, n);
            omni_status_t st = spi_ctx_xfer(&ctx, tx, rx, n);
            if (st != OMNI_OK) { fprintf(stderr, "[ERROR] SPI xfer failed: %s\n", omni_status_str(st)); rc = 2; }
            else {
                printf("  SPI%u Full-Duplex XFER (%zu B, Actual SCK=%u Hz):\n",
                       ctx.use_spi4 ? 4U : 3U, n, (unsigned)ctx.actual_hz);
                printf("    TX:\n"); print_hex_dump(0U, tx, n);
                printf("    RX:\n"); print_hex_dump(0U, rx, n);
            }
        }
    } else if (strcmp(cmd, "wrrd") == 0) {
        uint8_t tx[OMNI_SPI_MAX_PACKET_BYTES], rx[OMNI_SPI_MAX_PACKET_BYTES];
        size_t n = parse_hex_bytes(tx_hex, tx, sizeof(tx));
        if (n == 0U || rx_len == 0U || rx_len > OMNI_SPI_MAX_PACKET_BYTES) {
            fprintf(stderr, "[ERROR] Need valid --tx and --rx-len 1..%u\n", (unsigned)OMNI_SPI_MAX_PACKET_BYTES);
            rc = 1;
        } else if (spi_ctx_open(&ctx, dev, bus, mode, clk_hz) != OMNI_OK) {
            fprintf(stderr, "[ERROR] SPI open failed\n"); rc = 2;
        } else {
            memset(rx, 0, rx_len);
            omni_status_t st = spi_ctx_wrrd(&ctx, tx, n, rx, rx_len);
            if (st != OMNI_OK) { fprintf(stderr, "[ERROR] SPI write_read failed: %s\n", omni_status_str(st)); rc = 2; }
            else {
                printf("  SPI%u Atomic Write-Read (TX=%zu B -> RX=%zu B, Actual SCK=%u Hz):\n",
                       ctx.use_spi4 ? 4U : 3U, n, rx_len, (unsigned)ctx.actual_hz);
                printf("    TX:\n"); print_hex_dump(0U, tx, n);
                printf("    RX:\n"); print_hex_dump(0U, rx, rx_len);
            }
        }
    } else if (strcmp(cmd, "loopback") == 0) {
        if (spi_ctx_open(&ctx, dev, bus, mode, clk_hz) != OMNI_OK) {
            fprintf(stderr, "[ERROR] SPI open failed\n"); rc = 2;
        } else {
            uint8_t tx[32], rx[32];
            const uint8_t hdr[8] = { 0x00, 0xFF, 0xAA, 0x55, 0xA5, 0x5A, 0x12, 0x34 };
            memcpy(tx, hdr, 8U);
            for (size_t i = 8; i < sizeof(tx); i++) tx[i] = (uint8_t)(i * 7U);
            memset(rx, 0, sizeof(rx));
            omni_status_t st = spi_ctx_xfer(&ctx, tx, rx, sizeof(tx));
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] SPI xfer failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                size_t mismatches = 0U;
                for (size_t i = 0; i < sizeof(tx); i++) {
                    if (tx[i] != rx[i]) mismatches++;
                }
                printf("  SPI%u Loopback (32 bytes, Actual SCK=%u Hz): %s (%zu mismatches)\n",
                       ctx.use_spi4 ? 4U : 3U, (unsigned)ctx.actual_hz,
                       (mismatches == 0U) ? "PASS" : "NO LOOPBACK JUMPER / SLAVE PRESENT",
                       mismatches);
                printf("    TX:\n"); print_hex_dump(0U, tx, sizeof(tx));
                printf("    RX:\n"); print_hex_dump(0U, rx, sizeof(rx));
                if (mismatches > 0U) {
                    printf("    Hint: Jumper %s for physical MOSI<->MISO loopback.\n",
                           ctx.use_spi4 ? "PE14 MOSI <-> PE13 MISO (U3.6 <-> U3.7)"
                                        : "PB5 MOSI <-> PB4 MISO (J11.2 <-> J11.3)");
                }
            }
        }
    } else if (strcmp(cmd, "mode-sweep") == 0) {
        uint8_t tx[4] = { 0x9FU, 0x00U, 0x00U, 0x00U };
        size_t tx_n = parse_hex_bytes(tx_hex, tx, sizeof(tx));
        if (tx_n == 0U) tx_n = 4U;
        printf("  Sweeping all 4 SPI modes on SPI%u (target %u Hz):\n",
               (bus == 4U) ? 4U : 3U, (unsigned)clk_hz);
        for (int m = 0; m < 4; m++) {
            omni_status_t st = spi_ctx_open(&ctx, dev, bus, (omni_spi_mode_t)m, clk_hz);
            uint8_t rx[4] = { 0 };
            if (st == OMNI_OK) st = spi_ctx_xfer(&ctx, tx, rx, tx_n);
            printf("    Mode %d (%u Hz): status=%-7s | RX=[", m, (unsigned)ctx.actual_hz, omni_status_str(st));
            for (size_t k = 0; k < tx_n; k++) printf("%s%02X", k ? " " : "", (unsigned)rx[k]);
            printf("]\n");
            if (st != OMNI_OK) rc = 2;
        }
    } else {
        fprintf(stderr, "[ERROR] Unknown --cmd '%s'\n", cmd);
        print_usage(argv[0]);
        rc = 1;
    }

    omni_disconnect(dev);
    return rc;
}
