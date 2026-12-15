#ifndef OMNI_WIEGAND_H
#define OMNI_WIEGAND_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — Wiegand Access Control Port (J4 & J3)
 *
 * Hardware Connections on wifi_omnipy_v105C (STM32F429VIT6):
 *   Connector J4 (Data & Power):
 *     Pin 1 : +12V  (Reader power supply)
 *     Pin 2 : GND
 *     Pin 3 : WD0   -> PE10 (OMNI_GPIO_WD0, 50 ohm series)
 *     Pin 4 : WD1   -> PE9  (OMNI_GPIO_WD1, 50 ohm series)
 *   Connector J3 (Reader Feedback):
 *     Pin 1 : RED   -> PE8  (OMNI_GPIO_RED_LED, 50 ohm series)
 *     Pin 2 : GRN   -> PE7  (OMNI_GPIO_GRN_LED, 50 ohm series)
 *     Pin 3 : YEL   -> PA3  (OMNI_GPIO_YEL_LED, 50 ohm series)
 *     Pin 4 : BUZZ  -> PA2  (OMNI_GPIO_BUZZER,  50 ohm series)
 *
 * Features:
 *   - Complete standard Wiegand encoding & decoding with parity validation:
 *       * Wiegand-26 (H10301): 8-bit Facility Code + 16-bit Card Number
 *       * Wiegand-34         : 16-bit Facility Code + 16-bit Card Number
 *       * Wiegand-35 (Corp1000): 12-bit Company ID + 20-bit Card Number (3 parities)
 *       * Wiegand-37 (H10304): 16-bit Facility Code + 19-bit Card Number
 *       * Generic Raw N-bit  : up to 64 bits
 *   - Direct J3 Reader LED (Red / Green / Yellow) & Buzzer feedback control
 *     over standard Z-Protocol (including grant_access / deny_access sequences)
 *   - Direct J4 WD0 / WD1 GPIO signaling for bench testing & slow-rate emulation
 *     (Note: over Wi-Fi Z-Protocol each GPIO edge takes ~5-20 ms RTT; standard
 *      50 us Wiegand pulses for strict commercial panels require local MCU timing).
 * ============================================================================
 */

#include <stdint.h>
#include <stdbool.h>
#include "../transport/ztransport.h"
#include "../gpio/wiegand_gpio.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    OMNI_WIEGAND_FMT_26_H10301  = 26,
    OMNI_WIEGAND_FMT_34         = 34,
    OMNI_WIEGAND_FMT_35_CORP1000= 35,
    OMNI_WIEGAND_FMT_37_H10304  = 37
} omni_wiegand_format_t;

typedef struct {
    uint8_t  bit_count;       /* Total bits (26, 34, 35, 37, or custom 1..64) */
    uint64_t raw_bits;        /* MSB-first bit stream in bits [bit_count-1 .. 0] */
    uint32_t facility_code;   /* Decoded facility / company code */
    uint32_t card_number;     /* Decoded card number */
    bool     parity_ok;       /* True if all format parity checks pass */
} omni_wiegand_card_t;

/* ============================================================================
 * Pure Wiegand Protocol Codecs (Parity Generation & Verification)
 * ============================================================================ */

/* Encode / decode Wiegand 26-bit (H10301): 1 even parity + 8b facility + 16b card + 1 odd parity */
uint64_t omni_wiegand_encode_26(uint8_t facility_code, uint16_t card_number);
bool     omni_wiegand_decode_26(uint64_t raw26, omni_wiegand_card_t *out_card);

/* Encode / decode Wiegand 34-bit: 1 even parity + 16b facility + 16b card + 1 odd parity */
uint64_t omni_wiegand_encode_34(uint16_t facility_code, uint16_t card_number);
bool     omni_wiegand_decode_34(uint64_t raw34, omni_wiegand_card_t *out_card);

/* Encode / decode Wiegand 35-bit (HID Corporate 1000): 12b company + 20b card + 3 parity bits */
uint64_t omni_wiegand_encode_35_corp1000(uint16_t company_id, uint32_t card_number);
bool     omni_wiegand_decode_35_corp1000(uint64_t raw35, omni_wiegand_card_t *out_card);

/* Encode / decode Wiegand 37-bit (H10304): 1 even parity + 16b facility + 19b card + 1 odd parity */
uint64_t omni_wiegand_encode_37(uint16_t facility_code, uint32_t card_number);
bool     omni_wiegand_decode_37(uint64_t raw37, omni_wiegand_card_t *out_card);

/* Auto-decode based on bit_count (26, 34, 35, 37, or raw fallback) */
bool     omni_wiegand_decode(uint64_t raw_bits, uint8_t bit_count, omni_wiegand_card_t *out_card);

/* ============================================================================
 * Hardware Port Control over Z-Protocol (J4 Data Lines & J3 Feedback Lines)
 * ============================================================================ */

/* Initialize J4 WD0/WD1 as idle-HIGH outputs (for Wiegand transmit/emulation) */
omni_status_t omni_wiegand_init_tx(omni_device_t *dev);

/* Initialize J4 WD0/WD1 as pull-up inputs (for idle-HIGH monitoring) */
omni_status_t omni_wiegand_init_rx(omni_device_t *dev);

/* Read instantaneous logic levels of WD0 and WD1 on J4 */
omni_status_t omni_wiegand_read_lines(omni_device_t *dev, uint8_t *out_d0, uint8_t *out_d1);

/* Bit-bang arbitrary Wiegand frame over Z-Protocol GPIO (active-LOW pulses on WD0/WD1) */
omni_status_t omni_wiegand_send_bits_gpio(omni_device_t *dev, uint64_t raw_bits, uint8_t bit_count);

/* Convenience: encode and send 26-bit H10301 card over J4 GPIO */
omni_status_t omni_wiegand_send_26_gpio(omni_device_t *dev, uint8_t facility_code, uint16_t card_number);

/* Reader feedback controls on J3 (note: standard Wiegand readers use active-LOW LED/beep inputs;
 * `active_high` selects electrical polarity: true = HIGH turns on, false = LOW turns on) */
omni_status_t omni_wiegand_set_red_led(omni_device_t *dev, bool on, bool active_high);
omni_status_t omni_wiegand_set_green_led(omni_device_t *dev, bool on, bool active_high);
omni_status_t omni_wiegand_set_yellow_led(omni_device_t *dev, bool on, bool active_high);
omni_status_t omni_wiegand_set_buzzer(omni_device_t *dev, bool on, bool active_high);

/* High-level access control visual/audible feedback on J3 */
omni_status_t omni_wiegand_grant_access(omni_device_t *dev, uint32_t duration_ms, bool active_high);
omni_status_t omni_wiegand_deny_access(omni_device_t *dev, uint32_t duration_ms, bool active_high);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_WIEGAND_H */
