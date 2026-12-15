/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/jtag_chain_scanner <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — Universal IEEE 1149.1 JTAG Chain Scanner & IR/DR Tool
 *
 * Works with ANY JTAG-compliant chip (Xilinx/AMD, Intel/Altera, Lattice FPGAs,
 * CPLDs, ARM, RISC-V, DSPs, AVR, multi-device daisy chains) wired to OmniPy's
 * 50-ohm protected Wiegand Port (J4.3=TCK, J4.4=TMS, J3.1=TDI, J3.2=TDO).
 *
 * Usage:
 *   ./bin/jtag_chain_scanner 192.168.0.7
 *   ./bin/jtag_chain_scanner --ip 192.168.0.7 --ir 0x09 --ir-bits 6 --dr 0x0 --dr-bits 32
 * ============================================================================
 */

#include "omni_transparent.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Additional Compile-Time Defaults */
#ifndef JTAG_DO_CUSTOM_SHIFT
  #define JTAG_DO_CUSTOM_SHIFT   0     /* 1 = also shift JTAG_IR_VAL / JTAG_DR_VAL */
#endif
#ifndef JTAG_IR_VAL
  #define JTAG_IR_VAL            0ULL
#endif
#ifndef JTAG_IR_BITS
  #define JTAG_IR_BITS           4U
#endif
#ifndef JTAG_DR_VAL
  #define JTAG_DR_VAL            0ULL
#endif
#ifndef JTAG_DR_BITS
  #define JTAG_DR_BITS           32U
#endif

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
    bool        do_shift = (JTAG_DO_CUSTOM_SHIFT != 0);
    uint64_t    ir_val   = JTAG_IR_VAL;
    uint32_t    ir_bits  = JTAG_IR_BITS;
    uint64_t    dr_val   = JTAG_DR_VAL;
    uint32_t    dr_bits  = JTAG_DR_BITS;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc)    port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc)   use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--ir") == 0 && i + 1 < argc)      { ir_val = strtoull(argv[++i], NULL, 0); do_shift = true; }
        else if (strcmp(argv[i], "--ir-bits") == 0 && i + 1 < argc) ir_bits = (uint32_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--dr") == 0 && i + 1 < argc)      dr_val = strtoull(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--dr-bits") == 0 && i + 1 < argc) dr_bits = (uint32_t)atoi(argv[++i]);
        else if (is_ipv4_arg(argv[i]))                              host = argv[i];
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [IP] [--ip|--host IP] [--port 15555] [--proto udp|tcp]\n"
                   "          [--ir HEX --ir-bits N --dr HEX --dr-bits N]\n", argv[0]);
            return 0;
        }
    }

    printf("===================================================================\n");
    printf("  OmniPy Universal IEEE 1149.1 JTAG Chain Scanner\n");
    printf("===================================================================\n");
    printf("Target: %s://%s:%u (Wiegand J4.3=TCK, J4.4=TMS, J3.1=TDI, J3.2=TDO)\n\n",
           use_tcp ? "ztcp" : "zudp", host, (unsigned)port);

    omni_device_t *dev = use_tcp ? omni_connect_tcp(host, port) : omni_connect_udp(host, port);
    if (!dev) {
        fprintf(stderr, "[ERROR] Connect failed to %s:%u\n", host, (unsigned)port);
        return 1;
    }

    omni_jtag_t jtag;
    omni_status_t st = omni_jtag_init(&jtag, dev, NULL);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] JTAG init failed: %s\n", omni_status_str(st));
        omni_disconnect(dev);
        return 1;
    }

    omni_jtag_idcode_t taps[OMNI_JTAG_MAX_TAPS];
    size_t count = 0;
    st = omni_jtag_scan_chain(&jtag, taps, OMNI_JTAG_MAX_TAPS, &count);
    if (st != OMNI_OK) {
        fprintf(stderr, "[ERROR] Chain scan failed: %s\n", omni_status_str(st));
        omni_jtag_deinit(&jtag);
        omni_disconnect(dev);
        return 2;
    }

    printf("Detected %zu JTAG TAP(s) in chain:\n", count);
    for (size_t i = 0; i < count; i++) {
        printf("  TAP[%zu]: IDCODE=0x%08X | Vendor=0x%03X (%s) | Part=0x%04X | Ver=%u\n",
               i, taps[i].idcode, taps[i].manufacturer_id,
               omni_jtag_vendor_name(taps[i].manufacturer_id),
               taps[i].part_number, taps[i].version);
    }

    if (do_shift) {
        uint64_t ir_out = 0, dr_out = 0;
        st = omni_jtag_shift_ir_u64(&jtag, ir_val, ir_bits, &ir_out);
        if (st == OMNI_OK) st = omni_jtag_shift_dr_u64(&jtag, dr_val, dr_bits, &dr_out);
        if (st == OMNI_OK) {
            printf("\nCustom Shift:\n  IR(%u bits): in=0x%llX -> out=0x%llX\n  DR(%u bits): in=0x%llX -> out=0x%llX\n",
                   ir_bits, (unsigned long long)ir_val, (unsigned long long)ir_out,
                   dr_bits, (unsigned long long)dr_val, (unsigned long long)dr_out);
        } else {
            fprintf(stderr, "[ERROR] Shift failed: %s\n", omni_status_str(st));
        }
    }

    omni_jtag_deinit(&jtag);
    omni_disconnect(dev);
    return (st == OMNI_OK) ? 0 : 3;
}
