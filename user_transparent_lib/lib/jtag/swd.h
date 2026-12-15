#ifndef OMNI_SWD_H
#define OMNI_SWD_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — ARM CoreSight SWD Master (ADIv5)
 *
 * Bit-bangs ARM Serial Wire Debug (SWD) over the OmniPy Wiegand 50-ohm
 * protected GPIO port (J4/J3) using standard Z-Protocol (no FW changes!).
 *
 * Default Wiring (J4 / J3 -> External ARM Cortex-M Target Board):
 *   J4.2 (GND) -> Target GND
 *   J4.3 (WD0) -> Target SWCLK (OMNI_GPIO_WD0)
 *   J4.4 (WD1) -> Target SWDIO (OMNI_GPIO_WD1, bidirectional)
 *   J3.3 (YEL) -> Target nSRST (OMNI_GPIO_YEL_LED, Open-Drain, optional)
 *
 * Provides full CoreSight ADIv5 DP/AP transactions, 32-bit MEM-AP memory
 * read/write, and Cortex-M core debug control (halt, resume, reset-halt,
 * register access, CPUID inspection) for programming STM32, nRF52, RP2040,
 * NXP LPC/Kinetis, TI MSPM0/TM4C, and any Cortex-M target!
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "../transport/ztransport.h"
#include "../gpio/wiegand_gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

/* SWD ACK Codes */
#define OMNI_SWD_ACK_OK    0x01U
#define OMNI_SWD_ACK_WAIT  0x02U
#define OMNI_SWD_ACK_FAULT 0x04U

/* CoreSight DP Registers */
#define OMNI_DP_REG_DPIDR     0x00U  /* R */
#define OMNI_DP_REG_ABORT     0x00U  /* W */
#define OMNI_DP_REG_CTRL_STAT 0x04U  /* R/W */
#define OMNI_DP_REG_SELECT    0x08U  /* W */
#define OMNI_DP_REG_RDBUFF    0x0CU  /* R */

/* CoreSight MEM-AP Registers (APSEL=0) */
#define OMNI_AP_REG_CSW       0x00U
#define OMNI_AP_REG_TAR       0x04U
#define OMNI_AP_REG_DRW       0x0CU
#define OMNI_AP_REG_IDR       0xFCU

/* Standard ARM Cortex-M System Control & Debug Space */
#define OMNI_CM_CPUID         0xE000ED00UL
#define OMNI_CM_AIRCR         0xE000ED0CUL
#define OMNI_CM_DHCSR         0xE000EDF0UL
#define OMNI_CM_DCRSR         0xE000EDF4UL
#define OMNI_CM_DCRDR         0xE000EDF8UL
#define OMNI_CM_DEMCR         0xE000EDFCUL

typedef struct {
    omni_gpio_pin_t swclk;
    omni_gpio_pin_t swdio;
    omni_gpio_pin_t nsrst;
    bool            use_nsrst;
} omni_swd_pins_t;

typedef struct {
    omni_device_t  *dev;
    omni_swd_pins_t pins;
    bool            initialized;
    bool            swdio_is_out;
    uint32_t        dpidr;
    uint32_t        ap_idr;
    uint32_t        cached_select;
    bool            select_valid;
    uint8_t         last_ack;
} omni_swd_t;

static inline omni_swd_pins_t omni_swd_default_pins(void)
{
    omni_swd_pins_t p = {
        OMNI_GPIO_WD0,     /* SWCLK = J4.3 (PE10) */
        OMNI_GPIO_WD1,     /* SWDIO = J4.4 (PE9)  */
        OMNI_GPIO_YEL_LED, /* nSRST = J3.3 (PA3)  */
        true
    };
    return p;
}

/* Initialize / deinit SWD master pins on J4/J3 */
omni_status_t omni_swd_init(omni_swd_t *swd, omni_device_t *dev, const omni_swd_pins_t *pins);
omni_status_t omni_swd_deinit(omni_swd_t *swd);

/* Perform JTAG-to-SWD switch sequence (0xE79E), read DPIDR, power up DAP, verify MEM-AP */
omni_status_t omni_swd_connect_target(omni_swd_t *swd, uint32_t *out_dpidr, uint32_t *out_ap_idr);

/* Pulse target nSRST LOW for hold_ms */
omni_status_t omni_swd_pulse_srst(omni_swd_t *swd, uint32_t hold_ms);

/* Low-level SWD DP / AP 32-bit register access */
omni_status_t omni_swd_dp_read(omni_swd_t *swd, uint8_t reg_addr, uint32_t *out_val);
omni_status_t omni_swd_dp_write(omni_swd_t *swd, uint8_t reg_addr, uint32_t val);
omni_status_t omni_swd_ap_read(omni_swd_t *swd, uint8_t ap_sel, uint8_t reg_addr, uint32_t *out_val);
omni_status_t omni_swd_ap_write(omni_swd_t *swd, uint8_t ap_sel, uint8_t reg_addr, uint32_t val);

/* 32-bit AHB-AP / MEM-AP target memory access */
omni_status_t omni_swd_mem_read32(omni_swd_t *swd, uint32_t addr, uint32_t *out_val);
omni_status_t omni_swd_mem_write32(omni_swd_t *swd, uint32_t addr, uint32_t val);
omni_status_t omni_swd_mem_read_words(omni_swd_t *swd, uint32_t addr, uint32_t *out_words, size_t count);
omni_status_t omni_swd_mem_write_words(omni_swd_t *swd, uint32_t addr, const uint32_t *words, size_t count);

/* ARM Cortex-M Core Debug Controls */
omni_status_t omni_swd_cortexm_halt(omni_swd_t *swd);
omni_status_t omni_swd_cortexm_resume(omni_swd_t *swd);
omni_status_t omni_swd_cortexm_reset_halt(omni_swd_t *swd);
omni_status_t omni_swd_cortexm_reset_run(omni_swd_t *swd);
omni_status_t omni_swd_cortexm_read_cpuid(omni_swd_t *swd, uint32_t *out_cpuid);
omni_status_t omni_swd_cortexm_read_reg(omni_swd_t *swd, uint8_t reg_id, uint32_t *out_val);
omni_status_t omni_swd_cortexm_write_reg(omni_swd_t *swd, uint8_t reg_id, uint32_t val);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_SWD_H */
