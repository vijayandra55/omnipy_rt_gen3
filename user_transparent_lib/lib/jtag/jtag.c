#include "jtag.h"
#include <string.h>

omni_status_t omni_jtag_init(omni_jtag_t *jtag, omni_device_t *dev, const omni_jtag_pins_t *pins)
{
    if (!jtag || !dev) return OMNI_ERR_INVALID_ARG;
    memset(jtag, 0, sizeof(*jtag));
    jtag->dev  = dev;
    jtag->pins = pins ? *pins : omni_jtag_default_pins();

    omni_status_t st;
    if ((st = omni_gpio_set_dir(dev, jtag->pins.tck, OMNI_GPIO_DIR_OUTPUT)) != OMNI_OK) return st;
    if ((st = omni_gpio_set_dir(dev, jtag->pins.tms, OMNI_GPIO_DIR_OUTPUT)) != OMNI_OK) return st;
    if ((st = omni_gpio_set_dir(dev, jtag->pins.tdi, OMNI_GPIO_DIR_OUTPUT)) != OMNI_OK) return st;
    if ((st = omni_gpio_set_dir(dev, jtag->pins.tdo, OMNI_GPIO_DIR_INPUT_PULLUP)) != OMNI_OK) return st;

    if ((st = omni_gpio_write(dev, jtag->pins.tck, OMNI_GPIO_LOW,  NULL)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(dev, jtag->pins.tms, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(dev, jtag->pins.tdi, OMNI_GPIO_LOW,  NULL)) != OMNI_OK) return st;

    if (jtag->pins.use_nsrst) {
        if ((st = omni_gpio_set_dir(dev, jtag->pins.nsrst, OMNI_GPIO_DIR_OUTPUT_OD)) != OMNI_OK) return st;
        if ((st = omni_gpio_write(dev, jtag->pins.nsrst, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    }
    if (jtag->pins.use_ntrst) {
        if ((st = omni_gpio_set_dir(dev, jtag->pins.ntrst, OMNI_GPIO_DIR_OUTPUT_OD)) != OMNI_OK) return st;
        if ((st = omni_gpio_write(dev, jtag->pins.ntrst, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    }

    jtag->initialized = true;
    return OMNI_OK;
}

omni_status_t omni_jtag_deinit(omni_jtag_t *jtag)
{
    if (!jtag || !jtag->dev) return OMNI_ERR_INVALID_ARG;
    omni_gpio_set_dir(jtag->dev, jtag->pins.tck, OMNI_GPIO_DIR_INPUT);
    omni_gpio_set_dir(jtag->dev, jtag->pins.tms, OMNI_GPIO_DIR_INPUT);
    omni_gpio_set_dir(jtag->dev, jtag->pins.tdi, OMNI_GPIO_DIR_INPUT);
    omni_gpio_set_dir(jtag->dev, jtag->pins.tdo, OMNI_GPIO_DIR_INPUT);
    if (jtag->pins.use_nsrst) omni_gpio_set_dir(jtag->dev, jtag->pins.nsrst, OMNI_GPIO_DIR_INPUT);
    if (jtag->pins.use_ntrst) omni_gpio_set_dir(jtag->dev, jtag->pins.ntrst, OMNI_GPIO_DIR_INPUT);
    jtag->initialized = false;
    return OMNI_OK;
}

omni_status_t omni_jtag_pulse_srst(omni_jtag_t *jtag, uint32_t hold_ms)
{
    if (!jtag || !jtag->initialized || !jtag->pins.use_nsrst) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_gpio_write(jtag->dev, jtag->pins.nsrst, OMNI_GPIO_LOW, NULL);
    if (st != OMNI_OK) return st;
    omni_sleep_ms(hold_ms ? hold_ms : 20U);
    return omni_gpio_write(jtag->dev, jtag->pins.nsrst, OMNI_GPIO_HIGH, NULL);
}

omni_status_t omni_jtag_clock_bit(omni_jtag_t *jtag, uint8_t tms, uint8_t tdi, uint8_t *out_tdo)
{
    if (!jtag || !jtag->initialized) return OMNI_ERR_INVALID_ARG;
    omni_status_t st;
    if ((st = omni_gpio_write(jtag->dev, jtag->pins.tms, tms ? OMNI_GPIO_HIGH : OMNI_GPIO_LOW, NULL)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(jtag->dev, jtag->pins.tdi, tdi ? OMNI_GPIO_HIGH : OMNI_GPIO_LOW, NULL)) != OMNI_OK) return st;
    /* Rising edge of TCK: target samples TMS/TDI; TDO holds current shifted bit */
    if ((st = omni_gpio_write(jtag->dev, jtag->pins.tck, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    if (out_tdo) {
        if ((st = omni_gpio_read(jtag->dev, jtag->pins.tdo, out_tdo)) != OMNI_OK) return st;
    }
    /* Falling edge of TCK: target updates TDO for next bit */
    return omni_gpio_write(jtag->dev, jtag->pins.tck, OMNI_GPIO_LOW, NULL);
}

static omni_status_t tms_seq(omni_jtag_t *jtag, uint8_t bits, uint8_t count)
{
    for (uint8_t i = 0; i < count; i++) {
        omni_status_t st = omni_jtag_clock_bit(jtag, (uint8_t)((bits >> i) & 1U), 0U, NULL);
        if (st != OMNI_OK) return st;
    }
    return OMNI_OK;
}

omni_status_t omni_jtag_reset_to_idle(omni_jtag_t *jtag)
{
    if (!jtag || !jtag->initialized) return OMNI_ERR_INVALID_ARG;
    /* 5 clocks with TMS=1 guarantees Test-Logic-Reset from any TAP state; 1 clock TMS=0 -> Run-Test/Idle */
    return tms_seq(jtag, 0x1FU /* 0b011111: five 1s then 0 */, 6U);
}

omni_status_t omni_jtag_switch_swd_to_jtag(omni_jtag_t *jtag)
{
    if (!jtag || !jtag->initialized) return OMNI_ERR_INVALID_ARG;
    omni_status_t st;
    for (uint8_t i = 0; i < 56U; i++) {
        if ((st = omni_jtag_clock_bit(jtag, 1U, 0U, NULL)) != OMNI_OK) return st;
    }
    for (uint8_t i = 0; i < 16U; i++) {
        if ((st = omni_jtag_clock_bit(jtag, (uint8_t)((0xE73CU >> i) & 1U), 0U, NULL)) != OMNI_OK) return st;
    }
    for (uint8_t i = 0; i < 8U; i++) {
        if ((st = omni_jtag_clock_bit(jtag, 1U, 0U, NULL)) != OMNI_OK) return st;
    }
    return omni_jtag_clock_bit(jtag, 0U, 0U, NULL);
}

static omni_status_t shift_bits_in_shift_state(omni_jtag_t *jtag,
                                               const uint8_t *tdi_bytes,
                                               uint8_t *tdo_bytes,
                                               uint32_t bit_len)
{
    if (tdo_bytes) {
        memset(tdo_bytes, 0, (bit_len + 7U) / 8U);
    }
    for (uint32_t i = 0; i < bit_len; i++) {
        uint8_t tdi = tdi_bytes ? (uint8_t)((tdi_bytes[i / 8U] >> (i % 8U)) & 1U) : 0U;
        uint8_t tms = (i == bit_len - 1U) ? 1U : 0U; /* Exit1 on last bit */
        uint8_t tdo = 0U;
        omni_status_t st = omni_jtag_clock_bit(jtag, tms, tdi, tdo_bytes ? &tdo : NULL);
        if (st != OMNI_OK) return st;
        if (tdo_bytes && tdo) {
            tdo_bytes[i / 8U] |= (uint8_t)(1U << (i % 8U));
        }
    }
    /* Exit1 -> Update (TMS=1) -> Run-Test/Idle (TMS=0) */
    return tms_seq(jtag, 0x01U, 2U);
}

omni_status_t omni_jtag_shift_ir(omni_jtag_t *jtag, const uint8_t *tdi_bytes,
                                 uint8_t *tdo_bytes, uint32_t bit_len)
{
    if (!jtag || !jtag->initialized || bit_len == 0U) return OMNI_ERR_INVALID_ARG;
    /* Run-Test/Idle -> Select-DR(1) -> Select-IR(1) -> Capture-IR(0) -> Shift-IR(0) */
    omni_status_t st = tms_seq(jtag, 0x03U /* 1,1,0,0 */, 4U);
    if (st != OMNI_OK) return st;
    return shift_bits_in_shift_state(jtag, tdi_bytes, tdo_bytes, bit_len);
}

omni_status_t omni_jtag_shift_dr(omni_jtag_t *jtag, const uint8_t *tdi_bytes,
                                 uint8_t *tdo_bytes, uint32_t bit_len)
{
    if (!jtag || !jtag->initialized || bit_len == 0U) return OMNI_ERR_INVALID_ARG;
    /* Run-Test/Idle -> Select-DR(1) -> Capture-DR(0) -> Shift-DR(0) */
    omni_status_t st = tms_seq(jtag, 0x01U /* 1,0,0 */, 3U);
    if (st != OMNI_OK) return st;
    return shift_bits_in_shift_state(jtag, tdi_bytes, tdo_bytes, bit_len);
}

omni_status_t omni_jtag_shift_ir_u64(omni_jtag_t *jtag, uint64_t ir_in, uint32_t bit_len, uint64_t *ir_out)
{
    if (bit_len == 0U || bit_len > 64U) return OMNI_ERR_INVALID_ARG;
    uint8_t tx[8] = {0}, rx[8] = {0};
    for (int i = 0; i < 8; i++) tx[i] = (uint8_t)((ir_in >> (8 * i)) & 0xFFU);
    omni_status_t st = omni_jtag_shift_ir(jtag, tx, ir_out ? rx : NULL, bit_len);
    if (st == OMNI_OK && ir_out) {
        uint64_t v = 0;
        for (int i = 0; i < 8; i++) v |= ((uint64_t)rx[i]) << (8 * i);
        *ir_out = v;
    }
    return st;
}

omni_status_t omni_jtag_shift_dr_u64(omni_jtag_t *jtag, uint64_t dr_in, uint32_t bit_len, uint64_t *dr_out)
{
    if (bit_len == 0U || bit_len > 64U) return OMNI_ERR_INVALID_ARG;
    uint8_t tx[8] = {0}, rx[8] = {0};
    for (int i = 0; i < 8; i++) tx[i] = (uint8_t)((dr_in >> (8 * i)) & 0xFFU);
    omni_status_t st = omni_jtag_shift_dr(jtag, tx, dr_out ? rx : NULL, bit_len);
    if (st == OMNI_OK && dr_out) {
        uint64_t v = 0;
        for (int i = 0; i < 8; i++) v |= ((uint64_t)rx[i]) << (8 * i);
        *dr_out = v;
    }
    return st;
}

void omni_jtag_decode_idcode(uint32_t raw_idcode, omni_jtag_idcode_t *out)
{
    if (!out) return;
    out->idcode          = raw_idcode;
    out->manufacturer_id = (uint16_t)((raw_idcode >> 1) & 0x7FFU);
    out->part_number     = (uint16_t)((raw_idcode >> 12) & 0xFFFFU);
    out->version         = (uint8_t)((raw_idcode >> 28) & 0x0FU);
}

const char *omni_jtag_vendor_name(uint16_t jedec_id)
{
    switch (jedec_id) {
    case 0x23BU: return "ARM Ltd. (CoreSight)";
    case 0x020U: return "STMicroelectronics";
    case 0x244U: return "Nordic Semiconductor";
    case 0x049U: return "Xilinx / AMD";
    case 0x06EU: return "Altera / Intel FPGA";
    case 0x043U: return "Lattice Semiconductor";
    case 0x01FU: return "Atmel / Microchip";
    case 0x015U: return "NXP / Freescale";
    case 0x017U: return "Texas Instruments";
    case 0x489U: return "SiFive (RISC-V)";
    case 0x612U: return "Espressif Systems";
    case 0x7A3U: return "GigaDevice";
    case 0x093U: return "Raspberry Pi";
    default:     return "Unknown JEDEC Manufacturer";
    }
}

omni_status_t omni_jtag_scan_chain(omni_jtag_t *jtag,
                                   omni_jtag_idcode_t *out_taps, size_t max_taps,
                                   size_t *out_count)
{
    if (!jtag || !jtag->initialized || !out_count) return OMNI_ERR_INVALID_ARG;
    *out_count = 0;

    /* Reset loads every TAP's IR with IDCODE (or BYPASS if no IDCODE) */
    omni_status_t st = omni_jtag_reset_to_idle(jtag);
    if (st != OMNI_OK) return st;

    /* Enter Shift-DR: Run-Test/Idle -> Select-DR(1) -> Capture-DR(0) -> Shift-DR(0) */
    if ((st = tms_seq(jtag, 0x01U, 3U)) != OMNI_OK) return st;

    size_t found = 0;
    size_t limit = (max_taps > 0 && max_taps < OMNI_JTAG_MAX_TAPS) ? max_taps : OMNI_JTAG_MAX_TAPS;

    /* Shift out 0s on TDI so once chain ends we observe >=32 consecutive 0 bits */
    size_t zero_run = 0;
    for (size_t step = 0; step < 64U && found < limit; step++) {
        uint8_t first_bit = 0;
        if ((st = omni_jtag_clock_bit(jtag, 0U, 0U, &first_bit)) != OMNI_OK) return st;

        if (first_bit == 0U) {
            /* 1-bit BYPASS TAP outputs a single '0'; 32 consecutive '0's = end of chain */
            if (++zero_run >= 32U) break;
            continue;
        }
        zero_run = 0;

        uint32_t id = 1U;
        for (int b = 1; b < 32; b++) {
            uint8_t bit = 0;
            if ((st = omni_jtag_clock_bit(jtag, 0U, 0U, &bit)) != OMNI_OK) return st;
            if (bit) id |= (1UL << b);
        }

        if (id == 0xFFFFFFFFUL || id == 0x00000000UL) {
            break; /* Open TDO pull-up or no target attached */
        }

        if (out_taps && found < max_taps) {
            omni_jtag_decode_idcode(id, &out_taps[found]);
        }
        found++;
    }

    /* Return cleanly to Test-Logic-Reset -> Run-Test/Idle */
    omni_jtag_reset_to_idle(jtag);
    *out_count = found;
    return OMNI_OK;
}
