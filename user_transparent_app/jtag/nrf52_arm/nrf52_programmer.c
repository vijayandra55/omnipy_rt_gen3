/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/nrf52_programmer <ip>` or `--ip <ip>` / `--host <ip>`
 * ============================================================================ */
#ifndef OMNI_BOARD_IP
  #define OMNI_BOARD_IP          "192.168.0.213" /* OmniPy board or Android emulator IP */
#endif
#ifndef OMNI_BOARD_PORT
  #define OMNI_BOARD_PORT        15555U          /* Z-Protocol UDP/TCP port */
#endif
#ifndef OMNI_USE_TCP
  #define OMNI_USE_TCP           0               /* 0 = Z-UDP (default), 1 = Z-TCP */
#endif

/*
 * ============================================================================
 * OmniPy User Application — Nordic nRF52 (ARM Cortex-M4F) SWD Flash Programmer
 *
 * Example showing how to program a DIFFERENT ARM Cortex-M vendor (Nordic
 * nRF52832 / nRF52840 NVMC Flash Controller) through OmniPy's Wiegand SWD
 * port (J4.3=SWCLK, J4.4=SWDIO, J3.3=nSRST) using ONLY `omni_transparent.h`!
 *
 * Usage:
 *   ./bin/nrf52_programmer 192.168.0.7 probe
 *   ./bin/nrf52_programmer --ip 192.168.0.7 flash blinky.bin --addr 0x00000000
 * ============================================================================
 */

#include "omni_transparent.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Additional Compile-Time Defaults */
#ifndef NRF52_DEFAULT_CMD
  #define NRF52_DEFAULT_CMD      "probe" /* "probe" or "flash" */
#endif
#ifndef NRF52_DEFAULT_BIN
  #define NRF52_DEFAULT_BIN      NULL    /* e.g. "blinky.bin" */
#endif
#ifndef NRF52_FLASH_ADDR
  #define NRF52_FLASH_ADDR       0x00000000UL
#endif

/* Nordic nRF52 FICR & NVMC Register Map */
#define NRF52_FICR_INFO_PART   0x10000100UL
#define NRF52_FICR_INFO_RAM    0x1000010CUL
#define NRF52_FICR_INFO_FLASH  0x10000110UL

#define NRF52_NVMC_READY       0x4001E400UL
#define NRF52_NVMC_CONFIG      0x4001E504UL
#define NRF52_NVMC_ERASEPAGE   0x4001E508UL

#define NRF52_NVMC_REN         0UL
#define NRF52_NVMC_WEN         1UL
#define NRF52_NVMC_EEN         2UL
#define NRF52_PAGE_SIZE        4096UL

static omni_status_t nrf52_wait_nvmc(omni_swd_t *swd)
{
    for (int i = 0; i < 100; i++) {
        uint32_t rdy = 0;
        omni_status_t st = omni_swd_mem_read32(swd, NRF52_NVMC_READY, &rdy);
        if (st != OMNI_OK) return st;
        if (rdy & 1UL) return OMNI_OK;
        omni_sleep_ms(5U);
    }
    return OMNI_ERR_TIMEOUT;
}

static uint8_t *load_bin(const char *path, size_t *out_len)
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
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) { free(buf); fclose(fp); return NULL; }
    fclose(fp);
    *out_len = (size_t)sz;
    return buf;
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
    const char *host     = OMNI_BOARD_IP;
    uint16_t    port     = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp  = (OMNI_USE_TCP != 0);
    const char *cmd      = NRF52_DEFAULT_CMD;
    const char *bin_path = NRF52_DEFAULT_BIN;
    uint32_t    addr     = NRF52_FLASH_ADDR;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc) use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--addr") == 0 && i + 1 < argc) addr = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "probe") == 0) cmd = "probe";
        else if (strcmp(argv[i], "flash") == 0) { cmd = "flash"; if (i + 1 < argc) bin_path = argv[++i]; }
        else if (is_ipv4_arg(argv[i])) host = argv[i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [IP] [--ip|--host IP] [--port 15555] [--proto udp|tcp] [--addr 0x0] <probe | flash file.bin>\n", argv[0]);
            return 0;
        }
    }

    omni_device_t *dev = use_tcp ? omni_connect_tcp(host, port) : omni_connect_udp(host, port);
    if (!dev) {
        fprintf(stderr, "[ERROR] Connect failed to %s:%u\n", host, (unsigned)port);
        return 1;
    }

    omni_swd_t swd;
    omni_status_t st = omni_swd_init(&swd, dev, NULL);
    uint32_t dpidr = 0, ap_idr = 0;
    if (st == OMNI_OK) st = omni_swd_connect_target(&swd, &dpidr, &ap_idr);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] nRF52 SWD connect failed: %s\n", omni_status_str(st));
        omni_swd_deinit(&swd);
        omni_disconnect(dev);
        return 2;
    }

    uint32_t part = 0, flash_kb = 0, ram_kb = 0;
    omni_swd_mem_read32(&swd, NRF52_FICR_INFO_PART,  &part);
    omni_swd_mem_read32(&swd, NRF52_FICR_INFO_FLASH, &flash_kb);
    omni_swd_mem_read32(&swd, NRF52_FICR_INFO_RAM,   &ram_kb);
    printf("[1/3] Nordic nRF52 detected via SWD: DPIDR=0x%08X | PART=nRF%X | Flash=%u KB | RAM=%u KB\n",
           dpidr, part, flash_kb, ram_kb);

    int rc = 0;
    if (strcmp(cmd, "flash") == 0) {
        if (!bin_path) {
            fprintf(stderr, "[ERROR] Missing firmware binary file\n");
            rc = 1;
        } else {
            size_t len = 0;
            uint8_t *fw = load_bin(bin_path, &len);
            if (!fw) {
                fprintf(stderr, "[ERROR] Cannot open '%s'\n", bin_path);
                rc = 1;
            } else {
                printf("[2/3] Halting core and erasing NVMC 4 KB pages @ 0x%08X (%zu bytes)...\n", addr, len);
                st = omni_swd_cortexm_reset_halt(&swd);
                if (st == OMNI_OK) st = omni_swd_mem_write32(&swd, NRF52_NVMC_CONFIG, NRF52_NVMC_EEN);
                if (st == OMNI_OK) st = nrf52_wait_nvmc(&swd);

                uint32_t page_start = addr & ~(NRF52_PAGE_SIZE - 1UL);
                uint32_t page_end   = (addr + (uint32_t)len + NRF52_PAGE_SIZE - 1UL) & ~(NRF52_PAGE_SIZE - 1UL);
                for (uint32_t p = page_start; st == OMNI_OK && p < page_end; p += NRF52_PAGE_SIZE) {
                    printf("      Erasing page 0x%08X...\n", p);
                    st = omni_swd_mem_write32(&swd, NRF52_NVMC_ERASEPAGE, p);
                    if (st == OMNI_OK) st = nrf52_wait_nvmc(&swd);
                }

                if (st == OMNI_OK) {
                    size_t words = (len + 3U) / 4U;
                    printf("[3/3] Writing %zu words via NVMC...\n", words);
                    st = omni_swd_mem_write32(&swd, NRF52_NVMC_CONFIG, NRF52_NVMC_WEN);
                    if (st == OMNI_OK) st = nrf52_wait_nvmc(&swd);
                    for (size_t i = 0; st == OMNI_OK && i < words; i++) {
                        uint32_t w = (uint32_t)fw[4 * i] | ((uint32_t)fw[4 * i + 1] << 8) |
                                     ((uint32_t)fw[4 * i + 2] << 16) | ((uint32_t)fw[4 * i + 3] << 24);
                        st = omni_swd_mem_write32(&swd, addr + (uint32_t)(4 * i), w);
                        if (st == OMNI_OK) st = nrf52_wait_nvmc(&swd);
                    }
                    omni_swd_mem_write32(&swd, NRF52_NVMC_CONFIG, NRF52_NVMC_REN);
                    nrf52_wait_nvmc(&swd);
                }

                if (st == OMNI_OK) {
                    printf("[OK] nRF52 Flash programming complete! Resetting target...\n");
                    omni_swd_cortexm_reset_run(&swd);
                } else {
                    fprintf(stderr, "[ERROR] nRF52 Flash failed: %s\n", omni_status_str(st));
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
