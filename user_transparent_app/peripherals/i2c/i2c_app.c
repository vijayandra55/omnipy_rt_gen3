/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/i2c_app <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — I2C Bus Scanner, Register Explorer & Sensor Tool
 *
 * Exposed Hardware I2C Buses on OmniPy STM32F429 Gen3 (wifi_omnipy_v105C):
 *   - I2C1 : PB6 SCL, PB7 SDA   (MOD1 / J10 / J11) — 100 kHz / 400 kHz
 *   - I2C2 : PB10 SCL, PB11 SDA (K4 / J7)          — 100 kHz / 400 kHz
 *
 * Commands (`--cmd`):
 *   scan (default) : Scan I2C1, I2C2, or both; print i2cdetect grid + device IDs
 *   probe          : Check if a single 7-bit or 10-bit address ACKs
 *   dump           : Hex + ASCII register/memory dump (chunked <= 128 B/call)
 *   read           : Read raw bytes or 8-bit/16-bit register from a device
 *   write          : Write raw hex bytes or 8-bit/16-bit register value
 *   imu            : Read MPU-6050 / MPU-9250 IMU (WHO_AM_I, accel, temp, gyro)
 *   lcd            : Write 1-2 text lines to LCD1602 I2C display (@ 0x27)
 *
 * Examples:
 *   ./bin/i2c_app
 *   ./bin/i2c_app --cmd imu --bus 1 --addr 0x68
 *   ./bin/i2c_app --cmd lcd --bus 1 --addr 0x27 --line1 "OmniPy I2C1" --line2 "Hello World!"
 *   ./bin/i2c_app --cmd dump --bus 1 --addr 0x68 --reg 0x3B --len 16
 *   ./bin/i2c_app --cmd write --bus 1 --addr 0x68 --reg 0x6B --val 0x00
 * ============================================================================ */

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <ctype.h>

/* ---- Additional Compile-Time Defaults (override via config.opt or CLI) ---- */
#ifndef I2C_DEFAULT_CMD
  #define I2C_DEFAULT_CMD        "scan"
#endif
#ifndef I2C_DEFAULT_BUS
  #define I2C_DEFAULT_BUS        "both"      /* 1 | 2 | both */
#endif
#ifndef I2C_DEFAULT_CLK_HZ
  #define I2C_DEFAULT_CLK_HZ     400000U     /* 100000 or 400000 */
#endif

static const char *guess_i2c_device(uint8_t addr)
{
    switch (addr) {
    case 0x20: case 0x21: case 0x22: case 0x23:
    case 0x24: case 0x25: case 0x26:
        return "PCF8574 / MCP23017 GPIO Expander";
    case 0x27: case 0x3F:
        return "LCD1602 (PCF8574 I2C Backpack)";
    case 0x29:
        return "VL53L0X/L1X ToF or TSL2591";
    case 0x2A:
        return "FLIR Lepton Thermal CCI";
    case 0x33:
        return "Melexis MLX90640 32x24 IR Thermal";
    case 0x3C: case 0x3D:
        return "SSD1306 / SH1106 OLED Display";
    case 0x40:
        return "INA219/INA226 Current or PCA9685/SHT2x";
    case 0x44: case 0x45:
        return "SHT3x / SHT4x Temp+Humidity";
    case 0x48: case 0x49: case 0x4A: case 0x4B:
        return "ADS1115 ADC / TMP102 / LM75 Temp";
    case 0x50: case 0x51: case 0x52: case 0x53:
    case 0x54: case 0x55: case 0x56: case 0x57:
        return "AT24Cxx I2C EEPROM";
    case 0x68: case 0x69:
        return "MPU-9250 / MPU-6050 IMU or DS3231 RTC";
    case 0x76: case 0x77:
        return "BMP280 / BME280 / MS5611 Barometer";
    default:
        return "Unknown I2C Slave";
    }
}

static size_t parse_hex_bytes(const char *str, uint8_t *out, size_t max_len)
{
    if (!str || !out || max_len == 0U) return 0U;
    size_t count = 0U;
    const char *p = str;
    while (*p && count < max_len) {
        while (*p && (*p == ' ' || *p == ',' || *p == ':' || *p == ';')) p++;
        if (!*p) break;
        char *end = NULL;
        unsigned long v = strtoul(p, &end, 16);
        if (end == p) break;
        out[count++] = (uint8_t)(v & 0xFFU);
        p = end;
    }
    return count;
}

static void print_hex_dump(uint32_t base_addr, const uint8_t *buf, size_t len)
{
    for (size_t off = 0; off < len; off += 16U) {
        printf("  0x%04X: ", (unsigned)(base_addr + off));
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
           "  --cmd <name>         scan | probe | dump | read | write | imu | lcd\n"
           "  --bus <1|2|both>     STM32 I2C1 (PB6/7), I2C2 (PB10/11), or both (default: %s)\n"
           "  --clk <Hz>           I2C clock: 100000 or 400000 (default: %u)\n"
           "  --10bit              Use 10-bit I2C addressing\n"
           "  --addr <hex>         Target I2C slave address (e.g. 0x68, 0x27, 0x33)\n"
           "  --reg <hex>          Register / memory address (optional for read/write)\n"
           "  --reg16              Use 16-bit big-endian register address\n"
           "  --len <N>            Byte count for dump/read (default: 16)\n"
           "  --val <hex>          Single byte (or 16-bit with --reg16) value for write\n"
           "  --data \"AA,BB,...\"   Raw hex bytes for write\n"
           "  --line1 <text>       LCD1602 row 1 text (default: \"OmniPy I2C1 OK\")\n"
           "  --line2 <text>       LCD1602 row 2 text (default: \"Z-Protocol Live\")\n",
           prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
           OMNI_USE_TCP ? "tcp" : "udp", I2C_DEFAULT_BUS, (unsigned)I2C_DEFAULT_CLK_HZ);
}

static int scan_one_bus(omni_device_t *dev, uint8_t bus, uint32_t clk_hz, bool addr_10bit)
{
    omni_status_t st = (bus == 2U)
                       ? omni_i2c2_open(dev, clk_hz, addr_10bit)
                       : omni_i2c1_open(dev, clk_hz, addr_10bit);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] I2C%u open (%u Hz) failed: %s\n",
                (unsigned)bus, (unsigned)clk_hz, omni_status_str(st));
        return 2;
    }

    uint8_t found[128];
    size_t count = 0;
    st = (bus == 2U)
         ? omni_i2c2_scan(dev, found, sizeof(found), &count)
         : omni_i2c1_scan(dev, found, sizeof(found), &count);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] I2C%u scan failed: %s\n", (unsigned)bus, omni_status_str(st));
        return 2;
    }

    bool present[128];
    memset(present, 0, sizeof(present));
    for (size_t i = 0; i < count; i++) {
        if (found[i] < 128U) present[found[i]] = true;
    }

    printf("  I2C%u (%s, %u kHz) — %zu device(s) detected:\n",
           (unsigned)bus, (bus == 2U) ? "PB10/PB11 K4/J7" : "PB6/PB7 MOD1/J10/J11",
           (unsigned)(clk_hz / 1000U), count);
    printf("       0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f\n");
    for (int row = 0; row < 8; row++) {
        printf("  %02x: ", row * 16);
        for (int col = 0; col < 16; col++) {
            int a = row * 16 + col;
            if (a < 0x03 || a > 0x77) {
                printf("   ");
            } else if (present[a]) {
                printf("%02x ", a);
            } else {
                printf("-- ");
            }
        }
        printf("\n");
    }

    for (size_t i = 0; i < count; i++) {
        printf("    -> 0x%02X : %s\n", (unsigned)found[i], guess_i2c_device(found[i]));
    }
    printf("\n");
    return 0;
}

static int cmd_imu(omni_device_t *dev, uint8_t bus, uint8_t addr, uint32_t clk_hz)
{
    omni_status_t st = (bus == 2U)
                       ? omni_i2c2_open(dev, clk_hz, false)
                       : omni_i2c1_open(dev, clk_hz, false);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] I2C%u open failed: %s\n", (unsigned)bus, omni_status_str(st));
        return 2;
    }

    uint8_t whoami = 0;
    st = omni_i2c_bus_read_reg8(dev, bus, addr, 0x75U, &whoami);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] Read WHO_AM_I (0x75) at 0x%02X failed: %s\n",
                (unsigned)addr, omni_status_str(st));
        return 2;
    }

    /* Wake IMU from sleep mode (PWR_MGMT_1 = 0x00) */
    omni_i2c_bus_write_reg8(dev, bus, addr, 0x6BU, 0x00U);

    uint8_t reg_start = 0x3BU;
    uint8_t raw[14];
    memset(raw, 0, sizeof(raw));
    st = omni_i2c_bus_write_read(dev, bus, addr, false, &reg_start, 1U, raw, sizeof(raw), 500U);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] Read IMU burst (0x3B..0x48) failed: %s\n", omni_status_str(st));
        return 2;
    }

    int16_t ax = (int16_t)((raw[0]  << 8) | raw[1]);
    int16_t ay = (int16_t)((raw[2]  << 8) | raw[3]);
    int16_t az = (int16_t)((raw[4]  << 8) | raw[5]);
    int16_t tr = (int16_t)((raw[6]  << 8) | raw[7]);
    int16_t gx = (int16_t)((raw[8]  << 8) | raw[9]);
    int16_t gy = (int16_t)((raw[10] << 8) | raw[11]);
    int16_t gz = (int16_t)((raw[12] << 8) | raw[13]);

    const char *chip = (whoami == 0x71U) ? "MPU-9250"
                     : (whoami == 0x73U) ? "MPU-9255"
                     : (whoami == 0x68U) ? "MPU-6050"
                     : "MPU-compatible";

    printf("  IMU on I2C%u @ 0x%02X : WHO_AM_I=0x%02X (%s)\n",
           (unsigned)bus, (unsigned)addr, (unsigned)whoami, chip);
    printf("  Accelerometer (±2g) : X=%+7.3f g | Y=%+7.3f g | Z=%+7.3f g  (raw: %d, %d, %d)\n",
           (double)ax / 16384.0, (double)ay / 16384.0, (double)az / 16384.0,
           (int)ax, (int)ay, (int)az);
    printf("  Gyroscope (±250dps) : X=%+7.2f | Y=%+7.2f | Z=%+7.2f deg/s (raw: %d, %d, %d)\n",
           (double)gx / 131.0, (double)gy / 131.0, (double)gz / 131.0,
           (int)gx, (int)gy, (int)gz);
    printf("  IMU Die Temperature : %.2f C (raw=%d)\n",
           ((double)tr / 333.87) + 21.0, (int)tr);
    return 0;
}

int main(int argc, char **argv)
{
    const char *host       = OMNI_BOARD_IP;
    uint16_t    port       = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp    = (OMNI_USE_TCP != 0);
    const char *cmd        = I2C_DEFAULT_CMD;
    const char *bus_str    = I2C_DEFAULT_BUS;
    uint32_t    clk_hz     = (uint32_t)(I2C_DEFAULT_CLK_HZ);
    bool        addr_10bit = false;
    uint16_t    addr       = 0x68U;
    bool        has_addr   = false;
    uint16_t    reg        = 0x00U;
    bool        has_reg    = false;
    bool        reg16      = false;
    size_t      len        = 16U;
    uint16_t    val        = 0U;
    bool        has_val    = false;
    const char *data_hex   = NULL;
    const char *line1      = "OmniPy I2C1 OK";
    const char *line2      = "Z-Protocol Live";

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)   port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)  use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--cmd") == 0 && i + 1 < argc)    cmd = argv[++i];
        else if (strcmp(argv[i], "--bus") == 0 && i + 1 < argc)    bus_str = argv[++i];
        else if (strcmp(argv[i], "--clk") == 0 && i + 1 < argc)    clk_hz = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--10bit") == 0)                  addr_10bit = true;
        else if (strcmp(argv[i], "--addr") == 0 && i + 1 < argc)   { addr = (uint16_t)strtoul(argv[++i], NULL, 0); has_addr = true; }
        else if (strcmp(argv[i], "--reg") == 0 && i + 1 < argc)    { reg = (uint16_t)strtoul(argv[++i], NULL, 0); has_reg = true; }
        else if (strcmp(argv[i], "--reg16") == 0)                  reg16 = true;
        else if (strcmp(argv[i], "--len") == 0 && i + 1 < argc)    len = (size_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--val") == 0 && i + 1 < argc)    { val = (uint16_t)strtoul(argv[++i], NULL, 0); has_val = true; }
        else if (strcmp(argv[i], "--data") == 0 && i + 1 < argc)   data_hex = argv[++i];
        else if (strcmp(argv[i], "--line1") == 0 && i + 1 < argc)  line1 = argv[++i];
        else if (strcmp(argv[i], "--line2") == 0 && i + 1 < argc)  line2 = argv[++i];
        else if (is_ipv4_arg(argv[i]))                             host = argv[i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    uint8_t bus = (strcmp(bus_str, "2") == 0) ? 2U : 1U;

    printf("===================================================================\n");
    printf("  OmniPy I2C Bus Scanner & Explorer (I2C1=PB6/7, I2C2=PB10/11)\n");
    printf("===================================================================\n");
    printf("Target : %s://%s:%u | Cmd: %s | Bus: %s | Clock: %u Hz\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port, cmd, bus_str, (unsigned)clk_hz);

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

    if (strcmp(cmd, "scan") == 0) {
        if (strcmp(bus_str, "both") == 0) {
            int r1 = scan_one_bus(dev, 1U, clk_hz, addr_10bit);
            int r2 = scan_one_bus(dev, 2U, clk_hz, addr_10bit);
            rc = (r1 != 0) ? r1 : r2;
        } else {
            rc = scan_one_bus(dev, bus, clk_hz, addr_10bit);
        }
    } else if (strcmp(cmd, "probe") == 0) {
        omni_i2c_config_t cfg = { clk_hz, addr_10bit, 500U };
        omni_i2c_bus_configure(dev, bus, &cfg);
        bool present = false;
        st = omni_i2c_bus_probe(dev, bus, addr, addr_10bit, &present);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] Probe failed: %s\n", omni_status_str(st));
            rc = 2;
        } else {
            printf("  I2C%u Probe 0x%02X (%s): %s\n",
                   (unsigned)bus, (unsigned)addr, addr_10bit ? "10-bit" : "7-bit",
                   present ? "ACK (Device Present)" : "NACK (No Response)");
        }
    } else if (strcmp(cmd, "dump") == 0) {
        omni_i2c_config_t cfg = { clk_hz, addr_10bit, 500U };
        st = omni_i2c_bus_configure(dev, bus, &cfg);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] I2C%u configure failed: %s\n", (unsigned)bus, omni_status_str(st));
            rc = 2;
        } else {
            if (len == 0U) len = 16U;
            if (len > 2048U) len = 2048U;
            uint8_t *buf = (uint8_t *)malloc(len);
            if (!buf) { rc = 3; }
            else {
                size_t done = 0U;
                while (done < len) {
                    size_t chunk = (len - done > 128U) ? 128U : (len - done);
                    uint16_t cur_reg = (uint16_t)(reg + done);
                    uint8_t rbuf[2];
                    size_t rlen = reg16 ? 2U : 1U;
                    if (reg16) { rbuf[0] = (uint8_t)(cur_reg >> 8); rbuf[1] = (uint8_t)(cur_reg & 0xFFU); }
                    else       { rbuf[0] = (uint8_t)(cur_reg & 0xFFU); }
                    st = omni_i2c_bus_write_read(dev, bus, addr, addr_10bit,
                                                 rbuf, rlen, buf + done, chunk, 500U);
                    if (st != OMNI_OK) {
                        fprintf(stderr, "[ERROR] Dump read at 0x%04X failed: %s\n",
                                (unsigned)cur_reg, omni_status_str(st));
                        rc = 2;
                        break;
                    }
                    done += chunk;
                }
                if (rc == 0) {
                    printf("  I2C%u Dump addr=0x%02X start=0x%04X (%zu bytes):\n",
                           (unsigned)bus, (unsigned)addr, (unsigned)reg, len);
                    print_hex_dump(reg, buf, len);
                }
                free(buf);
            }
        }
    } else if (strcmp(cmd, "read") == 0) {
        if (len == 0U || len > OMNI_I2C_MAX_TRANSFER_BYTES) {
            fprintf(stderr, "[ERROR] --len must be 1..%u bytes\n", (unsigned)OMNI_I2C_MAX_TRANSFER_BYTES);
            rc = 1;
        } else {
            omni_i2c_config_t cfg = { clk_hz, addr_10bit, 500U };
            omni_i2c_bus_configure(dev, bus, &cfg);
            uint8_t buf[OMNI_I2C_MAX_TRANSFER_BYTES];
            if (has_reg) {
                uint8_t rbuf[2];
                size_t rlen = reg16 ? 2U : 1U;
                if (reg16) { rbuf[0] = (uint8_t)(reg >> 8); rbuf[1] = (uint8_t)(reg & 0xFFU); }
                else       { rbuf[0] = (uint8_t)(reg & 0xFFU); }
                st = omni_i2c_bus_write_read(dev, bus, addr, addr_10bit, rbuf, rlen, buf, len, 500U);
            } else {
                st = omni_i2c_bus_read(dev, bus, addr, addr_10bit, buf, len, 500U);
            }
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] I2C read failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  I2C%u Read addr=0x%02X (%zu bytes):\n", (unsigned)bus, (unsigned)addr, len);
                print_hex_dump(has_reg ? reg : 0U, buf, len);
            }
        }
    } else if (strcmp(cmd, "write") == 0) {
        omni_i2c_config_t cfg = { clk_hz, addr_10bit, 500U };
        omni_i2c_bus_configure(dev, bus, &cfg);
        if (data_hex) {
            uint8_t tx[OMNI_I2C_MAX_TRANSFER_BYTES];
            size_t n = parse_hex_bytes(data_hex, tx, sizeof(tx));
            if (n == 0U) { fprintf(stderr, "[ERROR] Invalid --data hex string\n"); rc = 1; }
            else {
                st = omni_i2c_bus_write(dev, bus, addr, addr_10bit, tx, n, 500U);
                if (st != OMNI_OK) {
                    fprintf(stderr, "[ERROR] I2C write failed: %s\n", omni_status_str(st));
                    rc = 2;
                } else {
                    printf("  I2C%u Wrote %zu byte(s) to 0x%02X [OK]\n", (unsigned)bus, n, (unsigned)addr);
                }
            }
        } else if (has_reg && has_val) {
            st = reg16 ? omni_i2c_bus_write_reg16_be(dev, bus, (uint8_t)addr, reg, val)
                       : omni_i2c_bus_write_reg8(dev, bus, (uint8_t)addr, (uint8_t)reg, (uint8_t)val);
            if (st != OMNI_OK) {
                fprintf(stderr, "[ERROR] I2C register write failed: %s\n", omni_status_str(st));
                rc = 2;
            } else {
                printf("  I2C%u Wrote addr=0x%02X reg=0x%04X val=0x%04X [OK]\n",
                       (unsigned)bus, (unsigned)addr, (unsigned)reg, (unsigned)val);
            }
        } else {
            fprintf(stderr, "[ERROR] Provide --data \"HH,HH\" or --reg <hex> --val <hex>\n");
            rc = 1;
        }
    } else if (strcmp(cmd, "imu") == 0) {
        rc = cmd_imu(dev, bus, (uint8_t)(has_addr ? addr : 0x68U), clk_hz);
    } else if (strcmp(cmd, "lcd") == 0) {
        uint8_t lcd_addr = (uint8_t)(has_addr ? addr : 0x27U);
        omni_i2c_config_t cfg = { clk_hz, false, 500U };
        omni_i2c_bus_configure(dev, bus, &cfg);
        char msg[64];
        int n = snprintf(msg, sizeof(msg), "%.16s\n%.16s", line1, line2);
        st = omni_i2c_bus_write(dev, bus, lcd_addr, false, (const uint8_t *)msg, (size_t)n, 500U);
        if (st != OMNI_OK) {
            fprintf(stderr, "[ERROR] LCD1602 write at 0x%02X failed: %s\n",
                    (unsigned)lcd_addr, omni_status_str(st));
            rc = 2;
        } else {
            printf("  LCD1602 (I2C%u @ 0x%02X) Updated:\n", (unsigned)bus, (unsigned)lcd_addr);
            printf("    +----------------+\n");
            printf("    |%-16.16s|\n", line1);
            printf("    |%-16.16s|\n", line2);
            printf("    +----------------+\n");
        }
    } else {
        fprintf(stderr, "[ERROR] Unknown --cmd '%s'\n", cmd);
        print_usage(argv[0]);
        rc = 1;
    }

    omni_disconnect(dev);
    return rc;
}
