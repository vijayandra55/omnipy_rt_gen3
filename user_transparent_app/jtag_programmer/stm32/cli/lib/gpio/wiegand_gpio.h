#ifndef OMNI_WIEGAND_GPIO_H
#define OMNI_WIEGAND_GPIO_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — GPIO (Wiegand Port J4 / J3 ONLY)
 *
 * PCB wifi_omnipy_v105C exposes 6 dedicated, 5V-tolerant, 50-ohm series-
 * protected bidirectional GPIO pins on the Wiegand terminal blocks (J4 & J3).
 *
 * To keep the board safe and intuitive, ONLY these 6 Wiegand-port pins are
 * exposed for general-purpose user GPIO (IDs 0..5). Any pin outside [0..5]
 * is rejected by this library.
 *
 * Pin Map (STM32F429VIT6):
 *   OMNI_GPIO_WD0     (0) -> PE10 : J4 Pin 3 (WD0,  R14 50 ohm)
 *   OMNI_GPIO_WD1     (1) -> PE9  : J4 Pin 4 (WD1,  R20 50 ohm)
 *   OMNI_GPIO_RED_LED (2) -> PE8  : J3 Pin 1 (RED_LED net / GRN silk, R22 50 ohm)
 *   OMNI_GPIO_GRN_LED (3) -> PE7  : J3 Pin 2 (GRN_LED net / RED silk, R21 50 ohm)
 *   OMNI_GPIO_YEL_LED (4) -> PA3  : J3 Pin 3 (YEL_LED, R11 50 ohm)
 *   OMNI_GPIO_BUZZER  (5) -> PA2  : J3 Pin 4 (WGN_BUZZER, R10 50 ohm)
 * ============================================================================
 */

#include <stdint.h>
#include <stdbool.h>
#include "../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    OMNI_GPIO_WD0       = 0,  /* PE10 — J4.3 */
    OMNI_GPIO_WD1       = 1,  /* PE9  — J4.4 */
    OMNI_GPIO_RED_LED   = 2,  /* PE8  — J3.1 */
    OMNI_GPIO_GRN_LED   = 3,  /* PE7  — J3.2 */
    OMNI_GPIO_YEL_LED   = 4,  /* PA3  — J3.3 */
    OMNI_GPIO_BUZZER    = 5,  /* PA2  — J3.4 */
    OMNI_GPIO_PIN_COUNT = 6   /* Strictly limited to Wiegand port J4/J3 */
} omni_gpio_pin_t;

typedef enum {
    OMNI_GPIO_DIR_INPUT          = 0,  /* High-Z digital input */
    OMNI_GPIO_DIR_OUTPUT         = 1,  /* Push-pull digital output */
    OMNI_GPIO_DIR_INPUT_PULLUP   = 2,  /* Digital input with internal pull-up */
    OMNI_GPIO_DIR_INPUT_PULLDOWN = 3,  /* Digital input with internal pull-down */
    OMNI_GPIO_DIR_OUTPUT_OD      = 4   /* Open-drain output with pull-up */
} omni_gpio_dir_t;

typedef enum {
    OMNI_GPIO_LOW    = 0,
    OMNI_GPIO_HIGH   = 1,
    OMNI_GPIO_TOGGLE = 2
} omni_gpio_level_t;

/* Configure pin direction (only OMNI_GPIO_WD0 .. OMNI_GPIO_BUZZER allowed) */
omni_status_t omni_gpio_set_dir(omni_device_t *dev, omni_gpio_pin_t pin, omni_gpio_dir_t dir);

/* Write pin logic level (LOW=0, HIGH=1, TOGGLE=2); optional readback in *out_level */
omni_status_t omni_gpio_write(omni_device_t *dev, omni_gpio_pin_t pin,
                              omni_gpio_level_t level, uint8_t *out_level);

/* Read current logic level (0 or 1) */
omni_status_t omni_gpio_read(omni_device_t *dev, omni_gpio_pin_t pin, uint8_t *out_level);

/* Toggle output pin and optionally return new state */
omni_status_t omni_gpio_toggle(omni_device_t *dev, omni_gpio_pin_t pin, uint8_t *out_level);

/* Drive pin active_level for duration_ms, then return to !active_level */
omni_status_t omni_gpio_pulse_ms(omni_device_t *dev, omni_gpio_pin_t pin,
                                 uint8_t active_level, uint32_t duration_ms);

/* Read all 6 Wiegand-port GPIO pins into bitmask (bit 0 = WD0 .. bit 5 = BUZZER) */
omni_status_t omni_gpio_read_port_mask(omni_device_t *dev, uint8_t *out_mask);

/* Human-readable pin label (e.g. "PE10/WGN_D0 (J4.3)") */
const char   *omni_gpio_pin_name(omni_gpio_pin_t pin);

/*
 * MOD1 / J10 / J11 Expansion Header Control Pins (IDs 6..9):
 *   OMNI_MOD1_GPIO_RESET (6) -> PB8  : MOD1.17 / J10.10 (active-low ~RESET / GP0)
 *   OMNI_MOD1_GPIO_PWDN  (7) -> PB9  : MOD1.20          (active-low ~PWDN  / GP1)
 *   OMNI_MOD1_GPIO_VSYNC (8) -> PE0  : MOD1.15 / J10.9  (VSYNC             / GP2)
 *   OMNI_MOD1_GPIO_CS    (9) -> PA15 : MOD1.10 / J10.8  (SPI3 ~CS          / GP3)
 *
 * Kept separate from omni_gpio_* so general Wiegand-port GPIO remains strictly [0..5].
 */
typedef enum {
    OMNI_MOD1_GPIO_RESET = 6,
    OMNI_MOD1_GPIO_PWDN  = 7,
    OMNI_MOD1_GPIO_VSYNC = 8,
    OMNI_MOD1_GPIO_CS    = 9
} omni_mod1_gpio_pin_t;

omni_status_t omni_mod1_gpio_set_dir(omni_device_t *dev, omni_mod1_gpio_pin_t pin, omni_gpio_dir_t dir);
omni_status_t omni_mod1_gpio_write(omni_device_t *dev, omni_mod1_gpio_pin_t pin,
                                   omni_gpio_level_t level, uint8_t *out_level);
omni_status_t omni_mod1_gpio_read(omni_device_t *dev, omni_mod1_gpio_pin_t pin, uint8_t *out_level);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_WIEGAND_GPIO_H */
