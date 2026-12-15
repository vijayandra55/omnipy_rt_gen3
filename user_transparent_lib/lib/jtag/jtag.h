#ifndef OMNI_JTAG_H
#define OMNI_JTAG_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — IEEE 1149.1 JTAG Host Master
 *
 * Supports programming & debugging external 3rd-party boards (ARM, RISC-V,
 * FPGAs, CPLDs, DSPs) over standard OmniPy Z-Protocol using the 6-pin,
 * 50-ohm protected Wiegand Port (J4/J3) — see HARDWARE_ANALYSIS.md for the
 * full PCB netlist analysis of K8 (next to Relay K1).
 *
 * Default Wiegand-Port JTAG Wiring (J4 / J3):
 *   J4.2 (GND)  -> Target GND
 *   J4.3 (WD0)  -> Target TCK   (OMNI_GPIO_WD0)
 *   J4.4 (WD1)  -> Target TMS   (OMNI_GPIO_WD1)
 *   J3.1 (RED)  -> Target TDI   (OMNI_GPIO_RED_LED)
 *   J3.2 (GRN)  -> Target TDO   (OMNI_GPIO_GRN_LED)
 *   J3.3 (YEL)  -> Target nSRST (OMNI_GPIO_YEL_LED, Open-Drain)
 *   J3.4 (BUZZ) -> Target nTRST (OMNI_GPIO_BUZZER,  Open-Drain, optional)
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

#define OMNI_JTAG_MAX_TAPS 16U

typedef struct {
    omni_gpio_pin_t tck;
    omni_gpio_pin_t tms;
    omni_gpio_pin_t tdi;
    omni_gpio_pin_t tdo;
    omni_gpio_pin_t nsrst;
    omni_gpio_pin_t ntrst;
    bool            use_nsrst;
    bool            use_ntrst;
} omni_jtag_pins_t;

typedef struct {
    omni_device_t   *dev;
    omni_jtag_pins_t pins;
    bool             initialized;
} omni_jtag_t;

typedef struct {
    uint32_t idcode;
    uint16_t manufacturer_id; /* 11-bit JEDEC ID (bits 11..1) */
    uint16_t part_number;     /* 16-bit part number (bits 27..12) */
    uint8_t  version;         /* 4-bit version (bits 31..28) */
} omni_jtag_idcode_t;

static inline omni_jtag_pins_t omni_jtag_default_pins(void)
{
    omni_jtag_pins_t p = {
        OMNI_GPIO_WD0,     /* TCK   = J4.3 (PE10) */
        OMNI_GPIO_WD1,     /* TMS   = J4.4 (PE9)  */
        OMNI_GPIO_RED_LED, /* TDI   = J3.1 (PE8)  */
        OMNI_GPIO_GRN_LED, /* TDO   = J3.2 (PE7)  */
        OMNI_GPIO_YEL_LED, /* nSRST = J3.3 (PA3)  */
        OMNI_GPIO_BUZZER,  /* nTRST = J3.4 (PA2)  */
        true,
        false
    };
    return p;
}

/* Initialize JTAG host pins on Wiegand port J4/J3 (pins==NULL uses defaults) */
omni_status_t omni_jtag_init(omni_jtag_t *jtag, omni_device_t *dev, const omni_jtag_pins_t *pins);

/* Release JTAG pins back to safe high-Z inputs */
omni_status_t omni_jtag_deinit(omni_jtag_t *jtag);

/* Pulse target hardware reset (nSRST LOW for hold_ms, then release HIGH) */
omni_status_t omni_jtag_pulse_srst(omni_jtag_t *jtag, uint32_t hold_ms);

/* Clock a single JTAG TCK cycle with given TMS and TDI, optionally sampling TDO */
omni_status_t omni_jtag_clock_bit(omni_jtag_t *jtag, uint8_t tms, uint8_t tdi, uint8_t *out_tdo);

/* Navigate TAP state machine: force Test-Logic-Reset (5x TMS=1) then Run-Test/Idle (1x TMS=0) */
omni_status_t omni_jtag_reset_to_idle(omni_jtag_t *jtag);

/* Send ARM CoreSight SWD-to-JTAG switching sequence (56x TMS=1, 0xE73C LSB-first, 8x TMS=1, 1x TMS=0) */
omni_status_t omni_jtag_switch_swd_to_jtag(omni_jtag_t *jtag);

/* Shift arbitrary bit_len bits (LSB-first) through IR (starts in Run-Test/Idle, ends in Run-Test/Idle) */
omni_status_t omni_jtag_shift_ir(omni_jtag_t *jtag, const uint8_t *tdi_bytes,
                                 uint8_t *tdo_bytes, uint32_t bit_len);

/* Shift arbitrary bit_len bits (LSB-first) through DR (starts in Run-Test/Idle, ends in Run-Test/Idle) */
omni_status_t omni_jtag_shift_dr(omni_jtag_t *jtag, const uint8_t *tdi_bytes,
                                 uint8_t *tdo_bytes, uint32_t bit_len);

/* Convenience <=64-bit IR/DR shifts (LSB-first) */
omni_status_t omni_jtag_shift_ir_u64(omni_jtag_t *jtag, uint64_t ir_in, uint32_t bit_len, uint64_t *ir_out);
omni_status_t omni_jtag_shift_dr_u64(omni_jtag_t *jtag, uint64_t dr_in, uint32_t bit_len, uint64_t *dr_out);

/* Scan all TAPs in the JTAG chain via Test-Logic-Reset -> Shift-DR IDCODE readout */
omni_status_t omni_jtag_scan_chain(omni_jtag_t *jtag,
                                   omni_jtag_idcode_t *out_taps, size_t max_taps,
                                   size_t *out_count);

/* Decode a raw 32-bit IEEE 1149.1 IDCODE and look up JEDEC vendor name */
void          omni_jtag_decode_idcode(uint32_t raw_idcode, omni_jtag_idcode_t *out);
const char   *omni_jtag_vendor_name(uint16_t jedec_id);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_JTAG_H */
