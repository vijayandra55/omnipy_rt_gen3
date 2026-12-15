/* ============================================================================
 * STEP 1: HARDWARE DEVICE IP ADDRESS — Edit here, run `make`, and run!
 *         Runtime override: `./bin/riscv_programmer <ip>` or `--ip <ip>` / `--host <ip>`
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
 * OmniPy User Application — RISC-V (Debug Spec 0.13) JTAG Programmer Example
 *
 * Demonstrates programming & debugging a NON-ARM CPU (RISC-V targets such as
 * ESP32-C3, GD32VF103, RP2350 RISC-V, or FPGA softcores) over 4/5-wire
 * IEEE 1149.1 JTAG via OmniPy's Wiegand Port (J4.3=TCK, J4.4=TMS, J3.1=TDI,
 * J3.2=TDO, J3.3=nSRST) using ONLY `omni_transparent.h`!
 *
 * Protocol:
 *   - 5-bit IR: 0x01=IDCODE, 0x10=DTMCS, 0x11=DMI
 *   - DMI register format: [abits-1:0 addr] | [31:0 data] | [1:0 op]
 *     op: 0=NOP, 1=READ, 2=WRITE
 *   - System Bus Access (SBA): sbcs (0x38), sbaddress0 (0x39), sbdata0 (0x3C)
 * ============================================================================
 */

#include "omni_transparent.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Additional Compile-Time Defaults */
#ifndef RISCV_DEFAULT_CMD
  #define RISCV_DEFAULT_CMD      "probe" /* "probe", "halt", "read32", "write32" */
#endif
#ifndef RISCV_DEFAULT_ADDR
  #define RISCV_DEFAULT_ADDR     0x20000000UL
#endif
#ifndef RISCV_DEFAULT_VAL
  #define RISCV_DEFAULT_VAL      0xCAFEBABEUL
#endif

#define RISCV_IR_LEN        5U
#define RISCV_IR_IDCODE     0x01U
#define RISCV_IR_DTMCS      0x10U
#define RISCV_IR_DMI        0x11U

/* RISC-V Debug Module (DM) Register Addresses */
#define DM_DMCONTROL        0x10U
#define DM_DMSTATUS         0x11U
#define DM_SBCS             0x38U
#define DM_SBADDRESS0       0x39U
#define DM_SBDATA0          0x3CU

static omni_status_t riscv_dmi_op(omni_jtag_t *jtag, uint8_t abits,
                                  uint8_t addr, uint32_t write_val, uint8_t op,
                                  uint32_t *out_data, uint8_t *out_status)
{
    uint32_t dmi_bits = (uint32_t)abits + 34U;
    omni_status_t st = omni_jtag_shift_ir_u64(jtag, RISCV_IR_DMI, RISCV_IR_LEN, NULL);
    if (st != OMNI_OK) return st;

    uint64_t req = (((uint64_t)addr) << 34) | (((uint64_t)write_val) << 2) | (uint64_t)(op & 0x03U);
    st = omni_jtag_shift_dr_u64(jtag, req, dmi_bits, NULL);
    if (st != OMNI_OK) return st;

    /* Shift NOP to capture response of previous DMI operation */
    uint64_t rsp = 0;
    st = omni_jtag_shift_dr_u64(jtag, 0ULL, dmi_bits, &rsp);
    if (st != OMNI_OK) return st;

    if (out_status) *out_status = (uint8_t)(rsp & 0x03U);
    if (out_data)   *out_data   = (uint32_t)((rsp >> 2) & 0xFFFFFFFFULL);
    return OMNI_OK;
}

static omni_status_t riscv_dmi_read(omni_jtag_t *jtag, uint8_t abits, uint8_t addr, uint32_t *out_val)
{
    uint8_t op_st = 0;
    omni_status_t st = riscv_dmi_op(jtag, abits, addr, 0U, 1U /* READ */, out_val, &op_st);
    if (st != OMNI_OK) return st;
    return (op_st == 0U) ? OMNI_OK : OMNI_ERR_HW;
}

static omni_status_t riscv_dmi_write(omni_jtag_t *jtag, uint8_t abits, uint8_t addr, uint32_t val)
{
    uint8_t op_st = 0;
    omni_status_t st = riscv_dmi_op(jtag, abits, addr, val, 2U /* WRITE */, NULL, &op_st);
    if (st != OMNI_OK) return st;
    return (op_st == 0U) ? OMNI_OK : OMNI_ERR_HW;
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
    const char *host    = OMNI_BOARD_IP;
    uint16_t    port    = (uint16_t)(OMNI_BOARD_PORT);
    bool        use_tcp = (OMNI_USE_TCP != 0);
    const char *cmd     = RISCV_DEFAULT_CMD;
    uint32_t    addr    = RISCV_DEFAULT_ADDR;
    uint32_t    val     = RISCV_DEFAULT_VAL;

    for (int i = 1; i < argc; i++) {
        if ((strcmp(argv[i], "--host") == 0 || strcmp(argv[i], "--ip") == 0) && i + 1 < argc) host = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--proto") == 0 && i + 1 < argc) use_tcp = (strcmp(argv[++i], "tcp") == 0);
        else if (strcmp(argv[i], "--addr") == 0 && i + 1 < argc) addr = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--val") == 0 && i + 1 < argc)  val  = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "probe") == 0 || strcmp(argv[i], "halt") == 0 ||
                 strcmp(argv[i], "write32") == 0 || strcmp(argv[i], "read32") == 0) {
            cmd = argv[i];
        } else if (is_ipv4_arg(argv[i])) {
            host = argv[i];
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: %s [IP] [--ip|--host IP] [--port 15555] [--proto udp|tcp] [--addr HEX] [--val HEX]\n"
                   "          <probe | halt | read32 | write32>\n", argv[0]);
            return 0;
        }
    }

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
    size_t n_taps = 0;
    st = omni_jtag_scan_chain(&jtag, taps, OMNI_JTAG_MAX_TAPS, &n_taps);
    if (st != OMNI_OK || n_taps == 0) {
        fprintf(stderr, "[ERROR] No RISC-V JTAG TAP detected on Wiegand JTAG pins\n");
        omni_jtag_deinit(&jtag);
        omni_disconnect(dev);
        return 2;
    }
    printf("[1/3] RISC-V JTAG TAP detected: IDCODE=0x%08X (%s, Part=0x%04X, Ver=%u)\n",
           taps[0].idcode, omni_jtag_vendor_name(taps[0].manufacturer_id),
           taps[0].part_number, taps[0].version);

    /* Read 32-bit DTMCS register (IR = 0x10) */
    uint64_t dtmcs64 = 0;
    st = omni_jtag_shift_ir_u64(&jtag, RISCV_IR_DTMCS, RISCV_IR_LEN, NULL);
    if (st == OMNI_OK) st = omni_jtag_shift_dr_u64(&jtag, 0ULL, 32U, &dtmcs64);
    uint32_t dtmcs = (uint32_t)dtmcs64;
    uint8_t  dtm_ver = (uint8_t)(dtmcs & 0x0FU);
    uint8_t  abits   = (uint8_t)((dtmcs >> 4) & 0x3FU);
    if (abits < 6U || abits > 16U) abits = 7U;
    printf("[2/3] DTMCS=0x%08X (Debug Spec v0.%u, abits=%u)\n",
           dtmcs, (dtm_ver == 1U) ? 13U : 11U, abits);

    /* Activate Debug Module (dmcontrol.dmactive = 1) and query dmstatus */
    uint32_t dmstatus = 0;
    st = riscv_dmi_write(&jtag, abits, DM_DMCONTROL, 0x00000001UL);
    if (st == OMNI_OK) st = riscv_dmi_read(&jtag, abits, DM_DMSTATUS, &dmstatus);
    printf("[3/3] DMSTATUS=0x%08X (allhalted=%u, allrunning=%u)\n",
           dmstatus, (dmstatus >> 9) & 1U, (dmstatus >> 11) & 1U);

    if (strcmp(cmd, "halt") == 0) {
        st = riscv_dmi_write(&jtag, abits, DM_DMCONTROL, (1UL << 31) | 1UL); /* haltreq | dmactive */
        riscv_dmi_read(&jtag, abits, DM_DMSTATUS, &dmstatus);
        printf("[HALT] Status=%s | DMSTATUS=0x%08X\n", omni_status_str(st), dmstatus);
    } else if (strcmp(cmd, "write32") == 0) {
        /* System Bus Access 32-bit write (sbaccess=2 -> 32-bit) */
        st = riscv_dmi_write(&jtag, abits, DM_SBCS, (2UL << 17));
        if (st == OMNI_OK) st = riscv_dmi_write(&jtag, abits, DM_SBADDRESS0, addr);
        if (st == OMNI_OK) st = riscv_dmi_write(&jtag, abits, DM_SBDATA0, val);
        printf("[WRITE32] [0x%08X] <- 0x%08X : %s\n", addr, val, omni_status_str(st));
    } else if (strcmp(cmd, "read32") == 0) {
        /* System Bus Access 32-bit read (sbreadonaddr=1, sbaccess=2) */
        uint32_t got = 0;
        st = riscv_dmi_write(&jtag, abits, DM_SBCS, (1UL << 20) | (2UL << 17));
        if (st == OMNI_OK) st = riscv_dmi_write(&jtag, abits, DM_SBADDRESS0, addr);
        if (st == OMNI_OK) st = riscv_dmi_read(&jtag, abits, DM_SBDATA0, &got);
        printf("[READ32] [0x%08X] = 0x%08X (%s)\n", addr, got, omni_status_str(st));
    }

    omni_jtag_deinit(&jtag);
    omni_disconnect(dev);
    return (st == OMNI_OK) ? 0 : 3;
}
