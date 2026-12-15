/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/stm32f4_programmer <ip>` or `--ip <ip>` / `--host <ip>`
 * ============================================================================ */
#ifndef OMNI_BOARD_IP
  #define OMNI_BOARD_IP          "192.168.0.213" /* OmniPy board or Android emulator IP */
#endif
#ifndef OMNI_BOARD_PORT
  #define OMNI_BOARD_PORT        0U              /* 0 -> auto (15555 SWD, 15554 JLayer) */
#endif
#ifndef OMNI_USE_TCP
  #define OMNI_USE_TCP           0               /* 0 = Z-UDP (default), 1 = Z-TCP */
#endif

/*
 * ============================================================================
 * OmniPy User Application — STM32F4xx (ARM Cortex-M4) External Target Programmer
 *
 * Demonstrates writing a custom ARM STM32F4 flash programmer using ONLY
 * `omni_transparent.h` from `user_transparent_lib`:
 *   - Mode 1 (`--mode swd`): Programs an external STM32F4 board wired to
 *     OmniPy's 50-ohm protected Wiegand Port (J4.3=SWCLK, J4.4=SWDIO, J3.3=nSRST)
 *     over standard Wi-Fi Z-Protocol (UDP or TCP :15555) — zero FW changes!
 *   - Mode 2 (`--mode jlayer`): High-speed flash programming & debugging over
 *     JLayer v1 (TCP :15554).
 *
 * Examples:
 *   ./bin/stm32f4_programmer 192.168.0.7 probe
 *   ./bin/stm32f4_programmer --mode swd --ip 192.168.0.7 flash app.bin --addr 0x08000000
 *   ./bin/stm32f4_programmer --mode jlayer --host 127.0.0.1 --port 15554 flash app.bin
 * ============================================================================
 */

#include "omni_transparent.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Additional Compile-Time Defaults */
#ifndef STM32_PROG_MODE
  #define STM32_PROG_MODE        "swd" /* "swd" (Wiegand J4/J3) or "jlayer" */
#endif
#ifndef STM32_DEFAULT_CMD
  #define STM32_DEFAULT_CMD      "probe" /* "probe", "flash", or "reset" */
#endif
#ifndef STM32_DEFAULT_BIN
  #define STM32_DEFAULT_BIN      NULL  /* e.g. "firmware.bin" when flashing */
#endif
#ifndef STM32_FLASH_ADDR
  #define STM32_FLASH_ADDR       0x08000000UL
#endif

/* STM32F4xx Hardware Register Addresses */
#define STM32F4_DBGMCU_IDCODE  0xE0042000UL
#define STM32F4_FLASH_BASE     0x40023C00UL
#define STM32F4_FLASH_KEYR     (STM32F4_FLASH_BASE + 0x04UL)
#define STM32F4_FLASH_SR       (STM32F4_FLASH_BASE + 0x0CUL)
#define STM32F4_FLASH_CR       (STM32F4_FLASH_BASE + 0x10UL)

#define STM32F4_FLASH_KEY1     0x45670123UL
#define STM32F4_FLASH_KEY2     0xCDEF89ABUL

#define STM32F4_FLASH_SR_BSY   (1UL << 16)
#define STM32F4_FLASH_CR_PG    (1UL << 0)
#define STM32F4_FLASH_CR_SER   (1UL << 1)
#define STM32F4_FLASH_CR_STRT  (1UL << 16)
#define STM32F4_FLASH_CR_LOCK  (1UL << 31)
#define STM32F4_FLASH_CR_PSIZE32 (2UL << 8) /* 32-bit word parallelism (2.7V..3.6V) */

static uint8_t *load_file(const char *path, size_t *out_len)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz <= 0) { fclose(fp); return NULL; }
    size_t padded = (((size_t)sz + 3U) & ~3U);
    uint8_t *buf = (uint8_t *)malloc(padded);
    if (!buf) { fclose(fp); return NULL; }
    memset(buf, 0xFF, padded);
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) {
        free(buf); fclose(fp); return NULL;
    }
    fclose(fp);
    *out_len = (size_t)sz;
    return buf;
}

static const char *stm32f4_dev_name(uint16_t dev_id)
{
    switch (dev_id) {
    case 0x413U: return "STM32F405/407/415/417";
    case 0x419U: return "STM32F427/429/437/439";
    case 0x423U: return "STM32F401xB/C";
    case 0x431U: return "STM32F411xC/E";
    case 0x433U: return "STM32F401xD/E";
    case 0x421U: return "STM32F446xx";
    default:     return "Unknown STM32F4";
    }
}

/* Map STM32F4 address to Bank-1 sector index (0..11) */
static int stm32f4_addr_to_sector(uint32_t addr)
{
    if (addr < 0x08000000UL) return -1;
    uint32_t off = addr - 0x08000000UL;
    if (off < 0x04000UL) return 0; /* 16 KB */
    if (off < 0x08000UL) return 1; /* 16 KB */
    if (off < 0x0C000UL) return 2; /* 16 KB */
    if (off < 0x10000UL) return 3; /* 16 KB */
    if (off < 0x20000UL) return 4; /* 64 KB */
    return 5 + (int)((off - 0x20000UL) / 0x20000UL); /* 128 KB sectors */
}

static omni_status_t stm32f4_swd_wait_flash(omni_swd_t *swd)
{
    for (int i = 0; i < 200; i++) {
        uint32_t sr = 0;
        omni_status_t st = omni_swd_mem_read32(swd, STM32F4_FLASH_SR, &sr);
        if (st != OMNI_OK) return st;
        if ((sr & STM32F4_FLASH_SR_BSY) == 0U) return OMNI_OK;
        omni_sleep_ms(10U);
    }
    return OMNI_ERR_TIMEOUT;
}

static int run_swd_mode(const char *host, uint16_t port, bool use_tcp,
                        const char *cmd, const char *bin_path, uint32_t addr)
{
    omni_device_t *dev = use_tcp ? omni_connect_tcp(host, port) : omni_connect_udp(host, port);
    if (!dev) {
        fprintf(stderr, "[ERROR] Cannot connect to OmniPy at %s:%u\n", host, (unsigned)port);
        return 1;
    }

    omni_swd_t swd;
    omni_status_t st = omni_swd_init(&swd, dev, NULL);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] SWD GPIO init failed: %s\n", omni_status_str(st));
        omni_disconnect(dev);
        return 1;
    }

    uint32_t dpidr = 0, ap_idr = 0;
    printf("[1/3] Connecting to external STM32F4 over Wiegand SWD (J4.3=SWCLK, J4.4=SWDIO)...\n");
    st = omni_swd_connect_target(&swd, &dpidr, &ap_idr);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] SWD target connect failed: %s (last ACK=0x%X)\n",
                omni_status_str(st), swd.last_ack);
        omni_swd_deinit(&swd);
        omni_disconnect(dev);
        return 2;
    }

    uint32_t cpuid = 0, dbgmcu = 0;
    omni_swd_cortexm_read_cpuid(&swd, &cpuid);
    omni_swd_mem_read32(&swd, STM32F4_DBGMCU_IDCODE, &dbgmcu);
    uint16_t dev_id = (uint16_t)(dbgmcu & 0x0FFFU);
    printf("      DPIDR  = 0x%08X | AHB-AP IDR = 0x%08X\n", dpidr, ap_idr);
    printf("      CPUID  = 0x%08X | DBGMCU     = 0x%08X (%s, DEV_ID=0x%03X)\n",
           cpuid, dbgmcu, stm32f4_dev_name(dev_id), dev_id);

    int rc = 0;
    if (strcmp(cmd, "probe") == 0) {
        printf("[OK] STM32F4 target probed successfully!\n");
    } else if (strcmp(cmd, "reset") == 0) {
        st = omni_swd_cortexm_reset_run(&swd);
        printf("[RESET] %s\n", omni_status_str(st));
        rc = (st == OMNI_OK) ? 0 : 3;
    } else if (strcmp(cmd, "flash") == 0) {
        if (!bin_path) {
            fprintf(stderr, "[ERROR] Missing binary file path for flash command\n");
            rc = 1;
        } else {
            size_t file_len = 0;
            uint8_t *fw = load_file(bin_path, &file_len);
            if (!fw) {
                fprintf(stderr, "[ERROR] Cannot read '%s'\n", bin_path);
                rc = 1;
            } else {
                size_t word_cnt = (file_len + 3U) / 4U;
                printf("[2/3] Halting core, unlocking STM32F4 Flash & erasing sectors for %zu bytes @ 0x%08X...\n",
                       file_len, addr);

                st = omni_swd_cortexm_reset_halt(&swd);
                if (st == OMNI_OK) st = omni_swd_mem_write32(&swd, STM32F4_FLASH_KEYR, STM32F4_FLASH_KEY1);
                if (st == OMNI_OK) st = omni_swd_mem_write32(&swd, STM32F4_FLASH_KEYR, STM32F4_FLASH_KEY2);

                int s_first = stm32f4_addr_to_sector(addr);
                int s_last  = stm32f4_addr_to_sector(addr + (uint32_t)file_len - 1U);
                for (int s = s_first; st == OMNI_OK && s >= 0 && s <= s_last; s++) {
                    printf("      Erasing Sector %d...\n", s);
                    uint32_t cr = STM32F4_FLASH_CR_SER | STM32F4_FLASH_CR_PSIZE32 |
                                  (((uint32_t)s & 0x1FU) << 3) | STM32F4_FLASH_CR_STRT;
                    st = omni_swd_mem_write32(&swd, STM32F4_FLASH_CR, cr);
                    if (st == OMNI_OK) st = stm32f4_swd_wait_flash(&swd);
                }

                if (st == OMNI_OK) {
                    printf("[3/3] Programming %zu words (32-bit parallelism) & verifying CRC32...\n", word_cnt);
                    st = omni_swd_mem_write32(&swd, STM32F4_FLASH_CR,
                                              STM32F4_FLASH_CR_PG | STM32F4_FLASH_CR_PSIZE32);
                    for (size_t i = 0; st == OMNI_OK && i < word_cnt; i++) {
                        uint32_t w = (uint32_t)fw[4 * i] | ((uint32_t)fw[4 * i + 1] << 8) |
                                     ((uint32_t)fw[4 * i + 2] << 16) | ((uint32_t)fw[4 * i + 3] << 24);
                        st = omni_swd_mem_write32(&swd, addr + (uint32_t)(4 * i), w);
                        if (st == OMNI_OK) st = stm32f4_swd_wait_flash(&swd);
                    }
                    omni_swd_mem_write32(&swd, STM32F4_FLASH_CR, STM32F4_FLASH_CR_LOCK);
                }

                if (st == OMNI_OK) {
                    uint8_t *rb = (uint8_t *)malloc(word_cnt * 4U);
                    if (rb) {
                        for (size_t i = 0; st == OMNI_OK && i < word_cnt; i++) {
                            uint32_t w = 0;
                            st = omni_swd_mem_read32(&swd, addr + (uint32_t)(4 * i), &w);
                            rb[4 * i + 0] = (uint8_t)(w & 0xFFU);
                            rb[4 * i + 1] = (uint8_t)((w >> 8) & 0xFFU);
                            rb[4 * i + 2] = (uint8_t)((w >> 16) & 0xFFU);
                            rb[4 * i + 3] = (uint8_t)((w >> 24) & 0xFFU);
                        }
                        if (st == OMNI_OK) {
                            uint32_t exp_crc = omni_crc32_ieee(fw, file_len);
                            uint32_t got_crc = omni_crc32_ieee(rb, file_len);
                            printf("      Verify CRC32: expected=0x%08X got=0x%08X -> %s\n",
                                   exp_crc, got_crc, (exp_crc == got_crc) ? "MATCH!" : "MISMATCH!");
                            if (exp_crc != got_crc) rc = 4;
                            else omni_swd_cortexm_reset_run(&swd);
                        }
                        free(rb);
                    }
                }
                if (st != OMNI_OK) {
                    fprintf(stderr, "[ERROR] STM32F4 SWD flash failed: %s\n", omni_status_str(st));
                    rc = 3;
                }
                free(fw);
            }
        }
    }

    omni_swd_deinit(&swd);
    omni_disconnect(dev);
    return rc;
}

static int run_jlayer_mode(const char *host, uint16_t port,
                           const char *cmd, const char *bin_path, uint32_t addr)
{
    omni_jlayer_t *jl = omni_jlayer_connect(host, port ? port : OMNI_JLAYER_DEFAULT_PORT, 10000U);
    if (!jl) {
        fprintf(stderr, "[ERROR] Cannot connect to JLayer server at %s:%u\n", host, (unsigned)port);
        return 1;
    }

    char reply[512] = { 0 };
    if (omni_jlayer_info(jl, reply, sizeof(reply)) == OMNI_OK) {
        printf("[1/3] Connected JLayer Target Info:\n%s\n", reply);
    }

    int rc = 0;
    if (strcmp(cmd, "probe") == 0) {
        if (omni_jlayer_scan(jl, reply, sizeof(reply)) == OMNI_OK) {
            printf("[SCAN] %s\n", reply);
        }
    } else if (strcmp(cmd, "reset") == 0) {
        rc = (omni_jlayer_cpu_reset(jl, false, NULL) == OMNI_OK) ? 0 : 2;
    } else if (strcmp(cmd, "flash") == 0) {
        if (!bin_path) {
            fprintf(stderr, "[ERROR] Missing binary file path\n");
            rc = 1;
        } else {
            size_t file_len = 0;
            uint8_t *fw = load_file(bin_path, &file_len);
            if (!fw) {
                fprintf(stderr, "[ERROR] Cannot open '%s'\n", bin_path);
                rc = 1;
            } else {
                printf("[2/3] Halting, erasing 0x%08X (%zu bytes) and writing via JLayer v1...\n",
                       addr, file_len);
                omni_status_t st = omni_jlayer_cpu_halt(jl, NULL);
                if (st == OMNI_OK) st = omni_jlayer_flash_erase_range(jl, addr, (uint32_t)file_len);
                if (st == OMNI_OK) st = omni_jlayer_flash_write(jl, addr, fw, file_len);

                uint32_t target_crc = 0;
                if (st == OMNI_OK) st = omni_jlayer_flash_verify(jl, addr, (uint32_t)file_len, &target_crc);
                if (st == OMNI_OK) {
                    uint32_t exp_crc = omni_crc32_ieee(fw, file_len);
                    printf("[3/3] CRC32 verify: expected=0x%08X target=0x%08X -> %s\n",
                           exp_crc, target_crc, (exp_crc == target_crc) ? "PASS!" : "FAIL!");
                    if (exp_crc != target_crc) rc = 4;
                    else {
                        omni_jlayer_regs_t regs;
                        if (omni_jlayer_cpu_reset(jl, true, &regs) == OMNI_OK) {
                            printf("      Reset-Halt PC=0x%08X SP=0x%08X -> Resuming CPU...\n",
                                   regs.r[15], regs.r[13]);
                        }
                        omni_jlayer_cpu_run(jl);
                    }
                } else {
                    fprintf(stderr, "[ERROR] JLayer flash failed: %s (%s)\n",
                            omni_status_str(st), omni_jlayer_last_error(jl));
                    rc = 3;
                }
                free(fw);
            }
        }
    }

    omni_jlayer_disconnect(jl);
    return rc;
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

int main(int argc, char **argv)
{
    const char *mode     = STM32_PROG_MODE;
    const char *host     = OMNI_BOARD_IP;
    uint16_t    port     = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp  = (OMNI_USE_TCP != 0);
    const char *cmd      = STM32_DEFAULT_CMD;
    const char *bin_path = STM32_DEFAULT_BIN;
    uint32_t    addr     = STM32_FLASH_ADDR;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) mode = argv[++i];
        else if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc) use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--addr") == 0 && i + 1 < argc) addr = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "probe") == 0 || strcmp(argv[i], "reset") == 0) cmd = argv[i];
        else if (strcmp(argv[i], "flash") == 0) {
            cmd = "flash";
            if (i + 1 < argc) bin_path = argv[++i];
        } else if (is_ipv4_arg(argv[i])) {
            host = argv[i];
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [IP] [--mode swd|jlayer] [--ip|--host IP] [--port PORT] [--proto udp|tcp]\n"
                   "          [--addr 0x08000000] <probe | flash file.bin | reset>\n", argv[0]);
            return 0;
        }
    }

    if (strcmp(mode, "jlayer") == 0) {
        return run_jlayer_mode(host, port ? port : OMNI_JLAYER_DEFAULT_PORT, cmd, bin_path, addr);
    }
    return run_swd_mode(host, port ? port : OMNI_Z_DEFAULT_PORT, use_tcp, cmd, bin_path, addr);
}
