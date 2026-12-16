#ifndef OMNI_SJTAG_H
#define OMNI_SJTAG_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — Software Synthetic JTAG / SWD Object API
 *
 * PC-side object library talking to STM32 firmware's TIM8+DMA2 synthetic
 * JTAG/SWD core (WENP_CMD_SJTAG = 175) over Wi-Fi Z-Protocol (Z-UDP / Z-TCP)
 * or USB-CDC.
 *
 * Features:
 *   - Remote configuration of frequency (1 kHz..4 MHz), clock polarity (CPOL),
 *     sample phase (CPHA), per-signal inversion, bit order, DMA enable, and
 *     Wiegand Port pin assignments.
 *   - Hardware TIM8 + DMA2_Stream2/Stream4 zero-jitter bit streaming on STM32.
 *   - Arbitrary-width IEEE 1149.1 JTAG IR/DR/raw shifts, SWD raw wire ops,
 *     batched ADIv5 DAP transactions, 1 KB MEM-AP bursts, and packed OpenOCD
 *     remote_bitbang command execution.
 *   - Full high-level ARM Cortex-M debugger & direct PC firmware programmer:
 *     halt, run, single-step, register read/write, hardware FPB breakpoints,
 *     memory read/write, and flash erase/program/verify (.bin/.hex/.elf/.srec).
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OMNI_CMD_SJTAG              175U

#define OMNI_SJTAG_MIN_FREQ_HZ      1000U
#define OMNI_SJTAG_MAX_FREQ_HZ      4000000U
#define OMNI_SJTAG_DEFAULT_FREQ_HZ  500000U
#define OMNI_SJTAG_MAX_DATA         1152U
#define OMNI_SJTAG_MAX_TAPS         16U
#define OMNI_SJTAG_MAX_RETRIES      512U
#define OMNI_SJTAG_PIN_UNUSED       0xFFU

typedef enum {
    OMNI_SJTAG_IFACE_JTAG    = 0,
    OMNI_SJTAG_IFACE_SWD     = 1,
    OMNI_SJTAG_IFACE_BITBANG = 2
} omni_sjtag_iface_t;

/* Signal polarity inversion bits (invert_mask) */
#define OMNI_SJTAG_INV_TCK          (1U << 0)
#define OMNI_SJTAG_INV_TMS          (1U << 1)
#define OMNI_SJTAG_INV_TDI          (1U << 2)
#define OMNI_SJTAG_INV_TDO          (1U << 3)
#define OMNI_SJTAG_INV_SRST         (1U << 4)
#define OMNI_SJTAG_INV_TRST         (1U << 5)

/* Config flags */
#define OMNI_SJTAG_CFG_USE_SRST     (1U << 0)
#define OMNI_SJTAG_CFG_USE_TRST     (1U << 1)
#define OMNI_SJTAG_CFG_SRST_OD      (1U << 2)
#define OMNI_SJTAG_CFG_TRST_OD      (1U << 3)
#define OMNI_SJTAG_CFG_TDO_PULLUP   (1U << 4)
#define OMNI_SJTAG_CFG_ORUNDETECT   (1U << 5)

/* Pin bits (omni_sjtag_set_pins / pin_levels) */
#define OMNI_SJTAG_PIN_BIT_TCK      (1U << 0)
#define OMNI_SJTAG_PIN_BIT_TMS      (1U << 1)
#define OMNI_SJTAG_PIN_BIT_TDI      (1U << 2)
#define OMNI_SJTAG_PIN_BIT_TDO      (1U << 3)
#define OMNI_SJTAG_PIN_BIT_SRST     (1U << 4)
#define OMNI_SJTAG_PIN_BIT_TRST     (1U << 5)

/* JTAG shift modes */
#define OMNI_SJTAG_SHIFT_RAW_TMS_TDI 0U
#define OMNI_SJTAG_SHIFT_TDI_ONLY    1U
#define OMNI_SJTAG_SHIFT_TMS_ONLY    2U
#define OMNI_SJTAG_SHIFT_IR          3U
#define OMNI_SJTAG_SHIFT_DR          4U
#define OMNI_SJTAG_SHIFT_FLAG_EXIT1  (1U << 7)
#define OMNI_SJTAG_SHIFT_FLAG_TDI1   (1U << 6)

/* SWD switch sequences */
#define OMNI_SJTAG_SEQ_JTAG_TO_SWD   0U
#define OMNI_SJTAG_SEQ_SWD_TO_JTAG   1U
#define OMNI_SJTAG_SEQ_LINE_RESET    2U
#define OMNI_SJTAG_SEQ_CUSTOM_16     3U

/* DAP batch op flags */
#define OMNI_DAP_OP_AP               (1U << 0)
#define OMNI_DAP_OP_READ             (1U << 1)
#define OMNI_DAP_OP_ABORT            (1U << 2)

OMNI_PACK_BEGIN

typedef struct OMNI_PACKED {
    uint32_t freq_hz;
    uint8_t  iface;            /* omni_sjtag_iface_t */
    uint8_t  cpol;             /* 0=idle LOW, 1=idle HIGH */
    uint8_t  cpha;             /* 0=sample before active edge, 1=after active edge */
    uint8_t  bit_order;        /* 0=LSB-first, 1=MSB-first */
    uint8_t  use_dma;          /* 1=TIM8+DMA2 hardware waveform, 0=DWT CPU */
    uint8_t  invert_mask;      /* OMNI_SJTAG_INV_* */
    uint8_t  flags;            /* OMNI_SJTAG_CFG_* */
    uint8_t  pin_tck;          /* 0..5 (default 0 = WD0/PE10) */
    uint8_t  pin_tms;          /* 0..5 (default 1 = WD1/PE9) */
    uint8_t  pin_tdi;          /* 0..5 (default 2 = RED/PE8) */
    uint8_t  pin_tdo;          /* 0..5 (default 3 = GRN/PE7) */
    uint8_t  pin_srst;         /* 0..5 (default 4 = YEL/PA3) */
    uint8_t  pin_trst;         /* 0..5 or 0xFF */
    uint8_t  turnaround_clks;  /* default 1 */
    uint8_t  idle_clks;        /* default 2 */
    uint16_t wait_retries;     /* default 255 */
    uint8_t  jtag_has_bs_tap;  /* 1=STM32 dual-TAP, 0=single DAP */
    uint8_t  reserved[10];
} omni_sjtag_config_t;

typedef struct OMNI_PACKED {
    omni_sjtag_config_t cfg;
    uint32_t actual_freq_hz;
    uint32_t dma_xfers;
    uint32_t cpu_xfers;
    uint32_t total_bits;
    uint8_t  initialized;
    uint8_t  dma_capable;
    uint8_t  last_ack;
    uint8_t  pin_levels;
    uint32_t last_dpidr;
    uint8_t  reserved[8];
} omni_sjtag_info_t;

typedef struct OMNI_PACKED {
    uint8_t  flags;            /* OMNI_DAP_OP_* */
    uint8_t  ap_sel;
    uint8_t  reg_addr;
    uint8_t  ack;
    uint32_t value;
    int32_t  status;
} omni_sjtag_dap_op_t;

typedef struct OMNI_PACKED {
    uint8_t  hdr;              /* 8-bit SWD request header (start=1, park=1) */
    uint8_t  ack;              /* Out: 3-bit wire ACK */
    uint8_t  parity;           /* Out: RX parity */
    uint8_t  flags;            /* bit0: 1=no WAIT retry */
    uint32_t data;             /* In (write) / Out (read) 32-bit word */
} omni_sjtag_swd_batch_op_t;

OMNI_PACK_END

/* High-level detected target descriptor */
typedef enum {
    OMNI_SJTAG_TGT_UNKNOWN  = 0,
    OMNI_SJTAG_TGT_STM32F4  = 1,
    OMNI_SJTAG_TGT_STM32F1  = 2,
    OMNI_SJTAG_TGT_NRF52    = 3,
    OMNI_SJTAG_TGT_CORTEXM  = 4
} omni_sjtag_tgt_family_t;

typedef struct {
    bool                    attached;
    omni_sjtag_tgt_family_t family;
    uint32_t                dpidr;
    uint32_t                ap_idr;
    uint32_t                cpuid;
    uint32_t                dev_id;
    uint32_t                flash_kb;
    uint32_t                ram_kb;
    char                    name[48];
} omni_sjtag_target_t;

/* ARM Cortex-M CPU register snapshot */
typedef struct {
    uint32_t r[16];     /* R0..R12, SP(13), LR(14), PC(15) */
    uint32_t xpsr;
    uint32_t msp;
    uint32_t psp;
    uint32_t special;   /* [7:0]=PRIMASK, [15:8]=BASEPRI, [23:16]=FAULTMASK, [31:24]=CONTROL */
    uint32_t dhcsr;
    uint32_t insn;      /* 32-bit memory word at PC */
} omni_sjtag_regs_t;

typedef void (*omni_sjtag_progress_cb_t)(const char *phase, size_t done, size_t total, void *user);

/* PC-side Software Synthetic JTAG / SWD Object */
typedef struct {
    omni_device_t      *dev;
    omni_sjtag_config_t cfg;
    omni_sjtag_info_t   info;
    omni_sjtag_target_t target;
    uint32_t            bp_addrs[6];
    uint8_t             bp_used[6];
    uint8_t             fpb_num_code;
    uint8_t             fpb_rev;
    bool                open;
} omni_sjtag_t;

/* Default configuration helper (SWD or JTAG on Wiegand J4/J3 with TIM8+DMA2 enabled) */
omni_sjtag_config_t omni_sjtag_default_config(omni_sjtag_iface_t iface, uint32_t freq_hz);

/* Lifecycle & Remote Configuration */
omni_status_t omni_sjtag_open(omni_sjtag_t *sj, omni_device_t *dev, const omni_sjtag_config_t *cfg);
omni_status_t omni_sjtag_configure(omni_sjtag_t *sj, const omni_sjtag_config_t *cfg);
omni_status_t omni_sjtag_get_info(omni_sjtag_t *sj, omni_sjtag_info_t *out_info);
omni_status_t omni_sjtag_close(omni_sjtag_t *sj);

/* Direct Pin / Reset Control */
omni_status_t omni_sjtag_set_pins(omni_sjtag_t *sj, uint32_t mask, uint32_t val,
                                  uint32_t pulse_ms, uint8_t *out_pins);
omni_status_t omni_sjtag_pulse_srst(omni_sjtag_t *sj, uint32_t hold_ms);

/* Low-Level DMA-Accelerated JTAG, SWD & OpenOCD Bitbang Primitives */
omni_status_t omni_sjtag_jtag_scan(omni_sjtag_t *sj, bool send_swd_to_jtag,
                                   uint32_t *out_ids, size_t max_taps, size_t *out_count);
omni_status_t omni_sjtag_jtag_shift(omni_sjtag_t *sj, uint8_t mode, uint32_t num_bits,
                                    const uint8_t *tx, size_t tx_len, uint8_t *rx);
omni_status_t omni_sjtag_swd_switch(omni_sjtag_t *sj, uint8_t seq_type, uint16_t custom_key);
omni_status_t omni_sjtag_swd_transfer(omni_sjtag_t *sj, uint8_t hdr, uint32_t *val_inout,
                                      uint8_t *out_ack, uint8_t *out_par, bool no_retry);
omni_status_t omni_sjtag_swd_phase_a(omni_sjtag_t *sj, uint8_t hdr, uint8_t *out_ack);
omni_status_t omni_sjtag_swd_phase_b_wr(omni_sjtag_t *sj, uint32_t data, uint8_t parity);
omni_status_t omni_sjtag_swd_phase_b_rd(omni_sjtag_t *sj, uint32_t *out_data, uint8_t *out_parity);
omni_status_t omni_sjtag_swd_write_bytes(omni_sjtag_t *sj, const uint8_t *bytes, uint32_t num_bits);
omni_status_t omni_sjtag_bitbang_batch(omni_sjtag_t *sj, const uint8_t *cmds, size_t cmd_len,
                                       uint8_t *out_rx, size_t out_cap, size_t *out_rx_len);
omni_status_t omni_sjtag_dap_batch(omni_sjtag_t *sj, omni_sjtag_dap_op_t *ops,
                                   size_t count, size_t *out_done);
omni_status_t omni_sjtag_swd_batch(omni_sjtag_t *sj, omni_sjtag_swd_batch_op_t *ops,
                                   size_t count, size_t *out_done);

/* High-Level Target Connect, Memory, Debug, Step & Breakpoint Control */
omni_status_t omni_sjtag_connect(omni_sjtag_t *sj, bool connect_under_reset,
                                 omni_sjtag_target_t *out_target);
omni_status_t omni_sjtag_mem_read(omni_sjtag_t *sj, uint32_t addr, uint8_t *buf, size_t len);
omni_status_t omni_sjtag_mem_write(omni_sjtag_t *sj, uint32_t addr, const uint8_t *buf, size_t len);
omni_status_t omni_sjtag_mem_read32(omni_sjtag_t *sj, uint32_t addr, uint32_t *out_val);
omni_status_t omni_sjtag_mem_write32(omni_sjtag_t *sj, uint32_t addr, uint32_t val);

omni_status_t omni_sjtag_cpu_halt(omni_sjtag_t *sj);
omni_status_t omni_sjtag_cpu_run(omni_sjtag_t *sj);
omni_status_t omni_sjtag_cpu_detach(omni_sjtag_t *sj);
omni_status_t omni_sjtag_cpu_step(omni_sjtag_t *sj, uint32_t steps, omni_sjtag_regs_t *out_regs);
omni_status_t omni_sjtag_cpu_reset(omni_sjtag_t *sj, bool halt_after, bool use_srst);
omni_status_t omni_sjtag_cpu_is_halted(omni_sjtag_t *sj, bool *out_halted, uint32_t *out_dhcsr);

omni_status_t omni_sjtag_reg_read(omni_sjtag_t *sj, uint8_t reg_idx, uint32_t *out_val);
omni_status_t omni_sjtag_reg_write(omni_sjtag_t *sj, uint8_t reg_idx, uint32_t val);
omni_status_t omni_sjtag_regs_read(omni_sjtag_t *sj, omni_sjtag_regs_t *out_regs);

omni_status_t omni_sjtag_bp_set(omni_sjtag_t *sj, uint32_t addr, int *out_slot);
omni_status_t omni_sjtag_bp_clear(omni_sjtag_t *sj, uint32_t addr);
omni_status_t omni_sjtag_bp_clear_all(omni_sjtag_t *sj);

/* Direct PC-to-Target Flash Programming over Wi-Fi Z-Protocol / USB-CDC */
omni_status_t omni_sjtag_flash_erase(omni_sjtag_t *sj, uint32_t addr, uint32_t len);
omni_status_t omni_sjtag_flash_write(omni_sjtag_t *sj, uint32_t addr, const uint8_t *data, size_t len,
                                     omni_sjtag_progress_cb_t cb, void *user);
omni_status_t omni_sjtag_flash_verify(omni_sjtag_t *sj, uint32_t addr, const uint8_t *expected, size_t len,
                                      uint32_t *out_exp_crc, uint32_t *out_act_crc);
omni_status_t omni_sjtag_flash_program_file(omni_sjtag_t *sj, const char *path, uint32_t base_addr,
                                            bool verify, bool reset_run,
                                            omni_sjtag_progress_cb_t cb, void *user);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_SJTAG_H */
