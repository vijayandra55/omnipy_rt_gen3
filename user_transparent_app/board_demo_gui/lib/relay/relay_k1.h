#ifndef OMNI_RELAY_K1_H
#define OMNI_RELAY_K1_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — On-Board Relay K1 (STM32F429 PD7 / J6)
 *
 * Hardware Instance on wifi_omnipy_v105C:
 *   - Relay Part       : K1 (SRD-3VDC-SL-C, SPDT electromechanical relay)
 *   - MCU Control Pin  : PD7 (N_RELAY, Active HIGH -> Q1 coil driver)
 *   - Terminal Block   : J6 (Pin 1: NO [C2], Pin 2: COM [C3], Pin 3: NC [C1], Pin 4: +3.3V)
 *   - Z-Protocol       : wenp_relay (64), 4-byte IWLED payload
 * ============================================================================
 */

#include <stdint.h>
#include <stdbool.h>
#include "../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    OMNI_RELAY_OPEN   = 0,  /* De-energized (OFF): COM connected to NC */
    OMNI_RELAY_CLOSED = 1   /* Energized (ON):     COM connected to NO */
} omni_relay_state_t;

/* Energize Relay K1 (connects COM <-> NO) */
omni_status_t omni_relay_k1_on(omni_device_t *dev);

/* De-energize Relay K1 (connects COM <-> NC) */
omni_status_t omni_relay_k1_off(omni_device_t *dev);

/* Set Relay K1 explicitly to OMNI_RELAY_OPEN or OMNI_RELAY_CLOSED */
omni_status_t omni_relay_k1_set(omni_device_t *dev, omni_relay_state_t state);

/* Toggle Relay K1 and optionally return the resulting state */
omni_status_t omni_relay_k1_toggle(omni_device_t *dev, omni_relay_state_t *out_state);

/* Query current Relay K1 state without changing it */
omni_status_t omni_relay_k1_get_state(omni_device_t *dev, omni_relay_state_t *out_state);

/* Pulse Relay K1 ON (closed) for duration_ms (e.g. door strike unlock), then OFF */
omni_status_t omni_relay_k1_pulse_ms(omni_device_t *dev, uint32_t duration_ms);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_RELAY_K1_H */
