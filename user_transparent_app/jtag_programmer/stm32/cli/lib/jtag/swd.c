#include "swd.h"
#include <string.h>

static uint8_t parity32(uint32_t v)
{
    v ^= v >> 16;
    v ^= v >> 8;
    v ^= v >> 4;
    v ^= v >> 2;
    v ^= v >> 1;
    return (uint8_t)(v & 1U);
}

static omni_status_t swdio_mode(omni_swd_t *swd, bool output)
{
    if (swd->swdio_is_out == output) return OMNI_OK;
    omni_status_t st = omni_gpio_set_dir(swd->dev, swd->pins.swdio,
                                         output ? OMNI_GPIO_DIR_OUTPUT : OMNI_GPIO_DIR_INPUT_PULLUP);
    if (st == OMNI_OK) swd->swdio_is_out = output;
    return st;
}

static omni_status_t swd_write_bit(omni_swd_t *swd, uint8_t bit)
{
    omni_status_t st;
    if ((st = swdio_mode(swd, true)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(swd->dev, swd->pins.swdio, bit ? OMNI_GPIO_HIGH : OMNI_GPIO_LOW, NULL)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(swd->dev, swd->pins.swclk, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    return omni_gpio_write(swd->dev, swd->pins.swclk, OMNI_GPIO_LOW, NULL);
}

static omni_status_t swd_read_bit(omni_swd_t *swd, uint8_t *out_bit)
{
    omni_status_t st;
    if ((st = swdio_mode(swd, false)) != OMNI_OK) return st;
    if ((st = omni_gpio_read(swd->dev, swd->pins.swdio, out_bit)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(swd->dev, swd->pins.swclk, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    return omni_gpio_write(swd->dev, swd->pins.swclk, OMNI_GPIO_LOW, NULL);
}

static omni_status_t swd_turnaround(omni_swd_t *swd)
{
    omni_status_t st;
    if ((st = swdio_mode(swd, false)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(swd->dev, swd->pins.swclk, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    return omni_gpio_write(swd->dev, swd->pins.swclk, OMNI_GPIO_LOW, NULL);
}

static omni_status_t swd_write_bits(omni_swd_t *swd, uint32_t data, uint8_t count)
{
    for (uint8_t i = 0; i < count; i++) {
        omni_status_t st = swd_write_bit(swd, (uint8_t)((data >> i) & 1U));
        if (st != OMNI_OK) return st;
    }
    return OMNI_OK;
}

static omni_status_t swd_line_reset(omni_swd_t *swd)
{
    omni_status_t st;
    if ((st = swdio_mode(swd, true)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(swd->dev, swd->pins.swdio, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    for (int i = 0; i < 56; i++) {
        if ((st = omni_gpio_write(swd->dev, swd->pins.swclk, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
        if ((st = omni_gpio_write(swd->dev, swd->pins.swclk, OMNI_GPIO_LOW,  NULL)) != OMNI_OK) return st;
    }
    return OMNI_OK;
}

/* Raw SWD request packet transfer (APnDP: 0=DP, 1=AP; RnW: 0=Write, 1=Read; addr: 0x0,0x4,0x8,0xC) */
static omni_status_t swd_raw_xfer(omni_swd_t *swd, uint8_t ap_ndp, uint8_t rnw,
                                  uint8_t addr, uint32_t *val)
{
    uint8_t a2 = (uint8_t)((addr >> 2) & 1U);
    uint8_t a3 = (uint8_t)((addr >> 3) & 1U);
    uint8_t par = (uint8_t)((ap_ndp ^ rnw ^ a2 ^ a3) & 1U);

    /* 8-bit SWD request byte (LSB first): Start(1), APnDP, RnW, A[2], A[3], Parity, Stop(0), Park(1) */
    uint8_t req = (uint8_t)(0x81U | ((ap_ndp & 1U) << 1) | ((rnw & 1U) << 2) |
                            (a2 << 3) | (a3 << 4) | (par << 5));

    for (int retry = 0; retry < 8; retry++) {
        omni_status_t st = swd_write_bits(swd, req, 8U);
        if (st != OMNI_OK) return st;

        /* Turnaround host -> target */
        if ((st = swd_turnaround(swd)) != OMNI_OK) return st;

        /* Read 3-bit ACK (LSB first) */
        uint8_t ack = 0;
        for (int b = 0; b < 3; b++) {
            uint8_t bit = 0;
            if ((st = swd_read_bit(swd, &bit)) != OMNI_OK) return st;
            ack |= (uint8_t)(bit << b);
        }
        swd->last_ack = ack;

        if (ack == OMNI_SWD_ACK_OK) {
            if (rnw) {
                uint32_t r = 0;
                for (int b = 0; b < 32; b++) {
                    uint8_t bit = 0;
                    if ((st = swd_read_bit(swd, &bit)) != OMNI_OK) return st;
                    if (bit) r |= (1UL << b);
                }
                uint8_t rx_par = 0;
                if ((st = swd_read_bit(swd, &rx_par)) != OMNI_OK) return st;
                /* Turnaround target -> host */
                if ((st = swd_turnaround(swd)) != OMNI_OK) return st;
                /* 2 trailing idle LOW clocks */
                if ((st = swd_write_bits(swd, 0U, 2U)) != OMNI_OK) return st;

                if (rx_par != parity32(r)) {
                    return OMNI_ERR_PROTOCOL;
                }
                if (val) *val = r;
                return OMNI_OK;
            } else {
                /* Turnaround target -> host */
                if ((st = swd_turnaround(swd)) != OMNI_OK) return st;
                uint32_t w = val ? *val : 0U;
                if ((st = swd_write_bits(swd, w, 32U)) != OMNI_OK) return st;
                if ((st = swd_write_bit(swd, parity32(w))) != OMNI_OK) return st;
                /* 2 trailing idle LOW clocks */
                return swd_write_bits(swd, 0U, 2U);
            }
        }

        /* Non-OK ACK: turnaround back to host before retry or error */
        swd_turnaround(swd);
        if (ack == OMNI_SWD_ACK_WAIT) {
            omni_sleep_ms(2U);
            continue;
        }
        if (ack == OMNI_SWD_ACK_FAULT) {
            return OMNI_ERR_HW;
        }
        return OMNI_ERR_NACK;
    }

    return OMNI_ERR_BUSY;
}

omni_status_t omni_swd_init(omni_swd_t *swd, omni_device_t *dev, const omni_swd_pins_t *pins)
{
    if (!swd || !dev) return OMNI_ERR_INVALID_ARG;
    memset(swd, 0, sizeof(*swd));
    swd->dev  = dev;
    swd->pins = pins ? *pins : omni_swd_default_pins();

    omni_status_t st;
    if ((st = omni_gpio_set_dir(dev, swd->pins.swclk, OMNI_GPIO_DIR_OUTPUT)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(dev, swd->pins.swclk, OMNI_GPIO_LOW, NULL)) != OMNI_OK) return st;
    if ((st = omni_gpio_set_dir(dev, swd->pins.swdio, OMNI_GPIO_DIR_OUTPUT)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(dev, swd->pins.swdio, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    swd->swdio_is_out = true;

    if (swd->pins.use_nsrst) {
        if ((st = omni_gpio_set_dir(dev, swd->pins.nsrst, OMNI_GPIO_DIR_OUTPUT_OD)) != OMNI_OK) return st;
        if ((st = omni_gpio_write(dev, swd->pins.nsrst, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    }

    swd->initialized = true;
    return OMNI_OK;
}

omni_status_t omni_swd_deinit(omni_swd_t *swd)
{
    if (!swd || !swd->dev) return OMNI_ERR_INVALID_ARG;
    omni_gpio_set_dir(swd->dev, swd->pins.swclk, OMNI_GPIO_DIR_INPUT);
    omni_gpio_set_dir(swd->dev, swd->pins.swdio, OMNI_GPIO_DIR_INPUT);
    if (swd->pins.use_nsrst) omni_gpio_set_dir(swd->dev, swd->pins.nsrst, OMNI_GPIO_DIR_INPUT);
    swd->initialized = false;
    return OMNI_OK;
}

omni_status_t omni_swd_pulse_srst(omni_swd_t *swd, uint32_t hold_ms)
{
    if (!swd || !swd->initialized || !swd->pins.use_nsrst) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_gpio_write(swd->dev, swd->pins.nsrst, OMNI_GPIO_LOW, NULL);
    if (st != OMNI_OK) return st;
    omni_sleep_ms(hold_ms ? hold_ms : 20U);
    return omni_gpio_write(swd->dev, swd->pins.nsrst, OMNI_GPIO_HIGH, NULL);
}

omni_status_t omni_swd_dp_read(omni_swd_t *swd, uint8_t reg_addr, uint32_t *out_val)
{
    if (!swd || !swd->initialized || !out_val) return OMNI_ERR_INVALID_ARG;
    return swd_raw_xfer(swd, 0U, 1U, reg_addr, out_val);
}

omni_status_t omni_swd_dp_write(omni_swd_t *swd, uint8_t reg_addr, uint32_t val)
{
    if (!swd || !swd->initialized) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = swd_raw_xfer(swd, 0U, 0U, reg_addr, &val);
    if (st == OMNI_OK && reg_addr == OMNI_DP_REG_SELECT) {
        swd->cached_select = val;
        swd->select_valid  = true;
    }
    return st;
}

static omni_status_t swd_select_ap_bank(omni_swd_t *swd, uint8_t ap_sel, uint8_t reg_addr)
{
    uint32_t sel = (((uint32_t)ap_sel) << 24) | ((uint32_t)(reg_addr & 0xF0U));
    if (!swd->select_valid || swd->cached_select != sel) {
        return omni_swd_dp_write(swd, OMNI_DP_REG_SELECT, sel);
    }
    return OMNI_OK;
}

omni_status_t omni_swd_ap_read(omni_swd_t *swd, uint8_t ap_sel, uint8_t reg_addr, uint32_t *out_val)
{
    if (!swd || !swd->initialized || !out_val) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = swd_select_ap_bank(swd, ap_sel, reg_addr);
    if (st != OMNI_OK) return st;
    uint32_t dummy = 0;
    if ((st = swd_raw_xfer(swd, 1U, 1U, (uint8_t)(reg_addr & 0x0CU), &dummy)) != OMNI_OK) return st;
    return omni_swd_dp_read(swd, OMNI_DP_REG_RDBUFF, out_val);
}

omni_status_t omni_swd_ap_write(omni_swd_t *swd, uint8_t ap_sel, uint8_t reg_addr, uint32_t val)
{
    if (!swd || !swd->initialized) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = swd_select_ap_bank(swd, ap_sel, reg_addr);
    if (st != OMNI_OK) return st;
    return swd_raw_xfer(swd, 1U, 0U, (uint8_t)(reg_addr & 0x0CU), &val);
}

omni_status_t omni_swd_connect_target(omni_swd_t *swd, uint32_t *out_dpidr, uint32_t *out_ap_idr)
{
    if (!swd || !swd->initialized) return OMNI_ERR_INVALID_ARG;
    swd->select_valid = false;

    omni_status_t st;
    /* ARM SWJ-DP JTAG-to-SWD switch sequence: 56x1 -> 0xE79E -> 56x1 -> 4x0 */
    if ((st = swd_line_reset(swd)) != OMNI_OK) return st;
    if ((st = swd_write_bits(swd, 0xE79EU, 16U)) != OMNI_OK) return st;
    if ((st = swd_line_reset(swd)) != OMNI_OK) return st;
    if ((st = swd_write_bits(swd, 0U, 4U)) != OMNI_OK) return st;

    /* First mandatory transaction after line reset: read DPIDR */
    uint32_t dpidr = 0;
    if ((st = omni_swd_dp_read(swd, OMNI_DP_REG_DPIDR, &dpidr)) != OMNI_OK) return st;
    swd->dpidr = dpidr;
    if (out_dpidr) *out_dpidr = dpidr;

    /* Clear sticky error flags in ABORT */
    if ((st = omni_swd_dp_write(swd, OMNI_DP_REG_ABORT, 0x0000001EUL)) != OMNI_OK) return st;

    /* Request Debug & System Power-Up (CSYSPWRUPREQ | CDBGPWRUPREQ = 0x50000000) */
    if ((st = omni_swd_dp_write(swd, OMNI_DP_REG_CTRL_STAT, 0x50000000UL)) != OMNI_OK) return st;

    bool powered = false;
    for (int i = 0; i < 10; i++) {
        uint32_t cs = 0;
        if ((st = omni_swd_dp_read(swd, OMNI_DP_REG_CTRL_STAT, &cs)) != OMNI_OK) return st;
        if ((cs & 0xA0000000UL) == 0xA0000000UL) {
            powered = true;
            break;
        }
        omni_sleep_ms(5U);
    }
    if (!powered) return OMNI_ERR_TIMEOUT;

    /* Read AHB-AP IDR (AP 0, reg 0xFC) */
    uint32_t ap_idr = 0;
    if ((st = omni_swd_ap_read(swd, 0U, OMNI_AP_REG_IDR, &ap_idr)) != OMNI_OK) return st;
    swd->ap_idr = ap_idr;
    if (out_ap_idr) *out_ap_idr = ap_idr;

    /* Configure MEM-AP CSW: 32-bit word access, auto-increment single, privileged debug */
    return omni_swd_ap_write(swd, 0U, OMNI_AP_REG_CSW, 0x23000012UL);
}

omni_status_t omni_swd_mem_read32(omni_swd_t *swd, uint32_t addr, uint32_t *out_val)
{
    if (!swd || !swd->initialized || !out_val) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_swd_ap_write(swd, 0U, OMNI_AP_REG_TAR, addr);
    if (st != OMNI_OK) return st;
    return omni_swd_ap_read(swd, 0U, OMNI_AP_REG_DRW, out_val);
}

omni_status_t omni_swd_mem_write32(omni_swd_t *swd, uint32_t addr, uint32_t val)
{
    if (!swd || !swd->initialized) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_swd_ap_write(swd, 0U, OMNI_AP_REG_TAR, addr);
    if (st != OMNI_OK) return st;
    return omni_swd_ap_write(swd, 0U, OMNI_AP_REG_DRW, val);
}

omni_status_t omni_swd_mem_read_words(omni_swd_t *swd, uint32_t addr, uint32_t *out_words, size_t count)
{
    if (!swd || !swd->initialized || !out_words) return OMNI_ERR_INVALID_ARG;
    for (size_t i = 0; i < count; i++) {
        omni_status_t st = omni_swd_mem_read32(swd, addr + (uint32_t)(i * 4U), &out_words[i]);
        if (st != OMNI_OK) return st;
    }
    return OMNI_OK;
}

omni_status_t omni_swd_mem_write_words(omni_swd_t *swd, uint32_t addr, const uint32_t *words, size_t count)
{
    if (!swd || !swd->initialized || !words) return OMNI_ERR_INVALID_ARG;
    for (size_t i = 0; i < count; i++) {
        omni_status_t st = omni_swd_mem_write32(swd, addr + (uint32_t)(i * 4U), words[i]);
        if (st != OMNI_OK) return st;
    }
    return OMNI_OK;
}

omni_status_t omni_swd_cortexm_halt(omni_swd_t *swd)
{
    /* DHCSR: DBGKEY (0xA05F<<16) | C_HALT(2) | C_DEBUGEN(1) */
    return omni_swd_mem_write32(swd, OMNI_CM_DHCSR, 0xA05F0003UL);
}

omni_status_t omni_swd_cortexm_resume(omni_swd_t *swd)
{
    /* DHCSR: DBGKEY | C_DEBUGEN (clears C_HALT) */
    return omni_swd_mem_write32(swd, OMNI_CM_DHCSR, 0xA05F0001UL);
}

omni_status_t omni_swd_cortexm_reset_halt(omni_swd_t *swd)
{
    omni_status_t st;
    /* Enable vector catch on reset (DEMCR.VC_CORERESET = bit 0) */
    if ((st = omni_swd_mem_write32(swd, OMNI_CM_DEMCR, 0x00000001UL)) != OMNI_OK) return st;
    /* Enable debug & halt */
    if ((st = omni_swd_mem_write32(swd, OMNI_CM_DHCSR, 0xA05F0003UL)) != OMNI_OK) return st;
    /* Trigger SYSRESETREQ via AIRCR (VECTKEY=0x05FA << 16 | SYSRESETREQ=bit2) */
    if ((st = omni_swd_mem_write32(swd, OMNI_CM_AIRCR, 0x05FA0004UL)) != OMNI_OK) return st;
    omni_sleep_ms(30U);
    return omni_swd_cortexm_halt(swd);
}

omni_status_t omni_swd_cortexm_reset_run(omni_swd_t *swd)
{
    omni_status_t st;
    /* Clear VC_CORERESET and disable debug halt */
    if ((st = omni_swd_mem_write32(swd, OMNI_CM_DEMCR, 0x00000000UL)) != OMNI_OK) return st;
    if ((st = omni_swd_mem_write32(swd, OMNI_CM_DHCSR, 0xA05F0000UL)) != OMNI_OK) return st;
    return omni_swd_mem_write32(swd, OMNI_CM_AIRCR, 0x05FA0004UL);
}

omni_status_t omni_swd_cortexm_read_cpuid(omni_swd_t *swd, uint32_t *out_cpuid)
{
    return omni_swd_mem_read32(swd, OMNI_CM_CPUID, out_cpuid);
}

omni_status_t omni_swd_cortexm_read_reg(omni_swd_t *swd, uint8_t reg_id, uint32_t *out_val)
{
    if (!out_val) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_swd_mem_write32(swd, OMNI_CM_DCRSR, (uint32_t)(reg_id & 0x1FU));
    if (st != OMNI_OK) return st;
    for (int i = 0; i < 10; i++) {
        uint32_t dhcsr = 0;
        if ((st = omni_swd_mem_read32(swd, OMNI_CM_DHCSR, &dhcsr)) != OMNI_OK) return st;
        if (dhcsr & (1UL << 16)) { /* S_REGRDY */
            return omni_swd_mem_read32(swd, OMNI_CM_DCRDR, out_val);
        }
    }
    return OMNI_ERR_TIMEOUT;
}

omni_status_t omni_swd_cortexm_write_reg(omni_swd_t *swd, uint8_t reg_id, uint32_t val)
{
    omni_status_t st = omni_swd_mem_write32(swd, OMNI_CM_DCRDR, val);
    if (st != OMNI_OK) return st;
    return omni_swd_mem_write32(swd, OMNI_CM_DCRSR, (1UL << 16) | (uint32_t)(reg_id & 0x1FU));
}
