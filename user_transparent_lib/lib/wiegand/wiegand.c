#include "wiegand.h"
#include <string.h>

static uint8_t popcount64(uint64_t x)
{
    uint8_t c = 0;
    while (x) {
        c += (uint8_t)(x & 1ULL);
        x >>= 1;
    }
    return c;
}

/* ============================================================================
 * Wiegand-26 (H10301)
 *   Bit 25 (MSB) : Even parity over bits 24..13 (12 bits)
 *   Bits 24..17  : 8-bit Facility Code
 *   Bits 16..1   : 16-bit Card Number
 *   Bit 0 (LSB)  : Odd parity over bits 12..1 (12 bits)
 * ============================================================================ */

uint64_t omni_wiegand_encode_26(uint8_t facility_code, uint16_t card_number)
{
    uint64_t data24 = (((uint64_t)facility_code) << 16) | (uint64_t)card_number;
    uint64_t upper12 = (data24 >> 12) & 0xFFFULL;
    uint64_t lower12 = data24 & 0xFFFULL;
    uint64_t even_p  = (uint64_t)(popcount64(upper12) & 1U);        /* makes total 1s even */
    uint64_t odd_p   = (uint64_t)((popcount64(lower12) & 1U) ^ 1U); /* makes total 1s odd  */
    return (even_p << 25) | (data24 << 1) | odd_p;
}

bool omni_wiegand_decode_26(uint64_t raw26, omni_wiegand_card_t *out_card)
{
    if (!out_card) return false;
    memset(out_card, 0, sizeof(*out_card));
    raw26 &= ((1ULL << 26) - 1ULL);

    uint64_t upper13 = (raw26 >> 13) & 0x1FFFULL; /* bit 25..13 */
    uint64_t lower13 = raw26 & 0x1FFFULL;         /* bit 12..0  */
    bool even_ok = ((popcount64(upper13) & 1U) == 0U);
    bool odd_ok  = ((popcount64(lower13) & 1U) == 1U);

    out_card->bit_count     = 26;
    out_card->raw_bits      = raw26;
    out_card->facility_code = (uint32_t)((raw26 >> 17) & 0xFFULL);
    out_card->card_number   = (uint32_t)((raw26 >> 1) & 0xFFFFULL);
    out_card->parity_ok     = (even_ok && odd_ok);
    return out_card->parity_ok;
}

/* ============================================================================
 * Wiegand-34
 *   Bit 33 (MSB) : Even parity over bits 32..17 (16 bits)
 *   Bits 32..17  : 16-bit Facility Code
 *   Bits 16..1   : 16-bit Card Number
 *   Bit 0 (LSB)  : Odd parity over bits 16..1 (16 bits)
 * ============================================================================ */

uint64_t omni_wiegand_encode_34(uint16_t facility_code, uint16_t card_number)
{
    uint64_t data32  = (((uint64_t)facility_code) << 16) | (uint64_t)card_number;
    uint64_t upper16 = (data32 >> 16) & 0xFFFFULL;
    uint64_t lower16 = data32 & 0xFFFFULL;
    uint64_t even_p  = (uint64_t)(popcount64(upper16) & 1U);
    uint64_t odd_p   = (uint64_t)((popcount64(lower16) & 1U) ^ 1U);
    return (even_p << 33) | (data32 << 1) | odd_p;
}

bool omni_wiegand_decode_34(uint64_t raw34, omni_wiegand_card_t *out_card)
{
    if (!out_card) return false;
    memset(out_card, 0, sizeof(*out_card));
    raw34 &= ((1ULL << 34) - 1ULL);

    uint64_t upper17 = (raw34 >> 17) & 0x1FFFFULL;
    uint64_t lower17 = raw34 & 0x1FFFFULL;
    bool even_ok = ((popcount64(upper17) & 1U) == 0U);
    bool odd_ok  = ((popcount64(lower17) & 1U) == 1U);

    out_card->bit_count     = 34;
    out_card->raw_bits      = raw34;
    out_card->facility_code = (uint32_t)((raw34 >> 17) & 0xFFFFULL);
    out_card->card_number   = (uint32_t)((raw34 >> 1) & 0xFFFFULL);
    out_card->parity_ok     = (even_ok && odd_ok);
    return out_card->parity_ok;
}

/* ============================================================================
 * Wiegand-35 (HID Corporate 1000)
 *   Bit 34 (MSB, P1) : Odd parity over entire 35-bit frame (bits 34..0)
 *   Bit 33 (P2)      : Even parity over mask 0x01B6DB6DB6 (22 interleaved bits)
 *   Bits 32..21      : 12-bit Company ID
 *   Bits 20..1       : 20-bit Card Number
 *   Bit 0 (LSB, P3)  : Odd parity over mask 0x036DB6DB6C (22 interleaved bits)
 * ============================================================================ */

static const uint64_t CORP1000_EVEN_MASK = 0x01B6DB6DB6ULL;
static const uint64_t CORP1000_ODD_MASK  = 0x036DB6DB6CULL;

uint64_t omni_wiegand_encode_35_corp1000(uint16_t company_id, uint32_t card_number)
{
    uint64_t frame = (((uint64_t)(company_id & 0xFFFU)) << 21) |
                     (((uint64_t)(card_number & 0xFFFFFU)) << 1);
    /* P2 (bit 33): even parity over CORP1000_EVEN_MASK */
    if (popcount64(frame & CORP1000_EVEN_MASK) & 1U) {
        frame |= (1ULL << 33);
    }
    /* P3 (bit 0): odd parity over CORP1000_ODD_MASK (includes P2 bit 33? bit 33 is bit 33 in mask 0x036...) */
    if ((popcount64(frame & CORP1000_ODD_MASK) & 1U) == 0U) {
        frame |= 1ULL;
    }
    /* P1 (bit 34): odd parity over all bits 33..0 */
    if ((popcount64(frame) & 1U) == 0U) {
        frame |= (1ULL << 34);
    }
    return frame;
}

bool omni_wiegand_decode_35_corp1000(uint64_t raw35, omni_wiegand_card_t *out_card)
{
    if (!out_card) return false;
    memset(out_card, 0, sizeof(*out_card));
    raw35 &= ((1ULL << 35) - 1ULL);

    bool p1_ok = ((popcount64(raw35) & 1U) == 1U);
    bool p2_ok = ((popcount64(raw35 & (CORP1000_EVEN_MASK | (1ULL << 33))) & 1U) == 0U);
    bool p3_ok = ((popcount64(raw35 & (CORP1000_ODD_MASK  | 1ULL)) & 1U) == 1U);

    out_card->bit_count     = 35;
    out_card->raw_bits      = raw35;
    out_card->facility_code = (uint32_t)((raw35 >> 21) & 0xFFFULL);
    out_card->card_number   = (uint32_t)((raw35 >> 1)  & 0xFFFFFULL);
    out_card->parity_ok     = (p1_ok && p2_ok && p3_ok);
    return out_card->parity_ok;
}

/* ============================================================================
 * Wiegand-37 (H10304)
 *   Bit 36 (MSB) : Even parity over bits 35..18 (18 bits)
 *   Bits 35..20  : 16-bit Facility Code
 *   Bits 19..1   : 19-bit Card Number
 *   Bit 0 (LSB)  : Odd parity over bits 18..1 (18 bits)
 * ============================================================================ */

uint64_t omni_wiegand_encode_37(uint16_t facility_code, uint32_t card_number)
{
    uint64_t data35  = (((uint64_t)facility_code) << 19) | ((uint64_t)(card_number & 0x7FFFFU));
    uint64_t upper18 = (data35 >> 17) & 0x3FFFFULL;
    uint64_t lower18 = data35 & 0x3FFFFULL;
    uint64_t even_p  = (uint64_t)(popcount64(upper18) & 1U);
    uint64_t odd_p   = (uint64_t)((popcount64(lower18) & 1U) ^ 1U);
    return (even_p << 36) | (data35 << 1) | odd_p;
}

bool omni_wiegand_decode_37(uint64_t raw37, omni_wiegand_card_t *out_card)
{
    if (!out_card) return false;
    memset(out_card, 0, sizeof(*out_card));
    raw37 &= ((1ULL << 37) - 1ULL);

    uint64_t upper19 = (raw37 >> 18) & 0x7FFFFULL;
    uint64_t lower19 = raw37 & 0x7FFFFULL;
    bool even_ok = ((popcount64(upper19) & 1U) == 0U);
    bool odd_ok  = ((popcount64(lower19) & 1U) == 1U);

    out_card->bit_count     = 37;
    out_card->raw_bits      = raw37;
    out_card->facility_code = (uint32_t)((raw37 >> 20) & 0xFFFFULL);
    out_card->card_number   = (uint32_t)((raw37 >> 1)  & 0x7FFFFULL);
    out_card->parity_ok     = (even_ok && odd_ok);
    return out_card->parity_ok;
}

bool omni_wiegand_decode(uint64_t raw_bits, uint8_t bit_count, omni_wiegand_card_t *out_card)
{
    if (!out_card || bit_count == 0 || bit_count > 64) return false;
    switch (bit_count) {
    case 26: return omni_wiegand_decode_26(raw_bits, out_card);
    case 34: return omni_wiegand_decode_34(raw_bits, out_card);
    case 35: return omni_wiegand_decode_35_corp1000(raw_bits, out_card);
    case 37: return omni_wiegand_decode_37(raw_bits, out_card);
    default:
        memset(out_card, 0, sizeof(*out_card));
        out_card->bit_count   = bit_count;
        out_card->raw_bits    = (bit_count == 64) ? raw_bits : (raw_bits & ((1ULL << bit_count) - 1ULL));
        out_card->card_number = (uint32_t)(out_card->raw_bits & 0xFFFFFFFFULL);
        out_card->parity_ok   = true;
        return true;
    }
}

/* ============================================================================
 * Hardware GPIO Operations on J4 & J3
 * ============================================================================ */

omni_status_t omni_wiegand_init_tx(omni_device_t *dev)
{
    omni_status_t st;
    if ((st = omni_gpio_set_dir(dev, OMNI_GPIO_WD0, OMNI_GPIO_DIR_OUTPUT)) != OMNI_OK) return st;
    if ((st = omni_gpio_set_dir(dev, OMNI_GPIO_WD1, OMNI_GPIO_DIR_OUTPUT)) != OMNI_OK) return st;
    if ((st = omni_gpio_write(dev, OMNI_GPIO_WD0, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    return omni_gpio_write(dev, OMNI_GPIO_WD1, OMNI_GPIO_HIGH, NULL);
}

omni_status_t omni_wiegand_init_rx(omni_device_t *dev)
{
    omni_status_t st;
    if ((st = omni_gpio_set_dir(dev, OMNI_GPIO_WD0, OMNI_GPIO_DIR_INPUT_PULLUP)) != OMNI_OK) return st;
    return omni_gpio_set_dir(dev, OMNI_GPIO_WD1, OMNI_GPIO_DIR_INPUT_PULLUP);
}

omni_status_t omni_wiegand_read_lines(omni_device_t *dev, uint8_t *out_d0, uint8_t *out_d1)
{
    if (!dev || !out_d0 || !out_d1) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_gpio_read(dev, OMNI_GPIO_WD0, out_d0);
    if (st != OMNI_OK) return st;
    return omni_gpio_read(dev, OMNI_GPIO_WD1, out_d1);
}

omni_status_t omni_wiegand_send_bits_gpio(omni_device_t *dev, uint64_t raw_bits, uint8_t bit_count)
{
    if (!dev || bit_count == 0 || bit_count > 64) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_wiegand_init_tx(dev);
    if (st != OMNI_OK) return st;

    for (int i = (int)bit_count - 1; i >= 0; i--) {
        omni_gpio_pin_t pin = ((raw_bits >> i) & 1ULL) ? OMNI_GPIO_WD1 : OMNI_GPIO_WD0;
        if ((st = omni_gpio_write(dev, pin, OMNI_GPIO_LOW, NULL)) != OMNI_OK) return st;
        if ((st = omni_gpio_write(dev, pin, OMNI_GPIO_HIGH, NULL)) != OMNI_OK) return st;
    }
    return OMNI_OK;
}

omni_status_t omni_wiegand_send_26_gpio(omni_device_t *dev, uint8_t facility_code, uint16_t card_number)
{
    uint64_t frame = omni_wiegand_encode_26(facility_code, card_number);
    return omni_wiegand_send_bits_gpio(dev, frame, 26);
}

static omni_status_t drive_feedback_pin(omni_device_t *dev, omni_gpio_pin_t pin, bool on, bool active_high)
{
    omni_gpio_level_t lvl = (on == active_high) ? OMNI_GPIO_HIGH : OMNI_GPIO_LOW;
    return omni_gpio_write(dev, pin, lvl, NULL);
}

omni_status_t omni_wiegand_set_red_led(omni_device_t *dev, bool on, bool active_high)
{
    return drive_feedback_pin(dev, OMNI_GPIO_RED_LED, on, active_high);
}

omni_status_t omni_wiegand_set_green_led(omni_device_t *dev, bool on, bool active_high)
{
    return drive_feedback_pin(dev, OMNI_GPIO_GRN_LED, on, active_high);
}

omni_status_t omni_wiegand_set_yellow_led(omni_device_t *dev, bool on, bool active_high)
{
    return drive_feedback_pin(dev, OMNI_GPIO_YEL_LED, on, active_high);
}

omni_status_t omni_wiegand_set_buzzer(omni_device_t *dev, bool on, bool active_high)
{
    return drive_feedback_pin(dev, OMNI_GPIO_BUZZER, on, active_high);
}

omni_status_t omni_wiegand_grant_access(omni_device_t *dev, uint32_t duration_ms, bool active_high)
{
    omni_status_t st;
    if ((st = omni_wiegand_set_red_led(dev, false, active_high)) != OMNI_OK) return st;
    if ((st = omni_wiegand_set_green_led(dev, true, active_high)) != OMNI_OK) return st;
    if ((st = omni_wiegand_set_buzzer(dev, true, active_high)) != OMNI_OK) return st;
    omni_sleep_ms(120U);
    if ((st = omni_wiegand_set_buzzer(dev, false, active_high)) != OMNI_OK) return st;
    if (duration_ms > 120U) omni_sleep_ms(duration_ms - 120U);
    return omni_wiegand_set_green_led(dev, false, active_high);
}

omni_status_t omni_wiegand_deny_access(omni_device_t *dev, uint32_t duration_ms, bool active_high)
{
    omni_status_t st;
    if ((st = omni_wiegand_set_green_led(dev, false, active_high)) != OMNI_OK) return st;
    if ((st = omni_wiegand_set_red_led(dev, true, active_high)) != OMNI_OK) return st;
    for (int i = 0; i < 3; i++) {
        if ((st = omni_wiegand_set_buzzer(dev, true, active_high)) != OMNI_OK) return st;
        omni_sleep_ms(80U);
        if ((st = omni_wiegand_set_buzzer(dev, false, active_high)) != OMNI_OK) return st;
        omni_sleep_ms(80U);
    }
    if (duration_ms > 480U) omni_sleep_ms(duration_ms - 480U);
    return omni_wiegand_set_red_led(dev, false, active_high);
}
