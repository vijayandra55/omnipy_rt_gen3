#ifndef OMNI_CUSTOM_APP_HOOKS_H
#define OMNI_CUSTOM_APP_HOOKS_H

/*
 * ============================================================================
 * OmniPy Serial / RS485 HyperTerminal — User Custom App Extension Hooks
 *
 * START HERE TO BUILD YOUR OWN CUSTOM UART / RS485 APPLICATION!
 *
 * This single header/source pair separates your custom protocol logic from
 * all Qt GUI and Z-Protocol transport boilerplate:
 *   1. Edit `omni_custom_default_presets()` in `custom_app_hooks.c` to define
 *      your own one-click command buttons (ASCII or HEX, EOL, CRC).
 *   2. Edit `decode_user_custom()` in `custom_app_hooks.c` to parse incoming
 *      frames from your sensor, PLC, modem, BMS, motor controller, or reader
 *      and display live decoded engineering values in the right-hand panel.
 * ============================================================================
 */

#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  /* POSIX / Linux */
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "serial_port_driver.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    OMNI_DECODER_NONE        = 0, /* Raw terminal only */
    OMNI_DECODER_LINE_ASCII  = 1, /* Line-buffered AT / SCPI / NMEA-0183 / CSV text decoder */
    OMNI_DECODER_MODBUS_RTU  = 2, /* Modbus RTU reply frame validator & register decoder */
    OMNI_DECODER_USER_CUSTOM = 3  /* User-customizable template hook (edit custom_app_hooks.c) */
} omni_custom_decoder_id_t;

typedef struct {
    const char      *label;
    const char      *payload;
    bool             is_hex;
    omni_term_eol_t  eol;
    omni_term_crc_t  crc_mode;
    const char      *tooltip;
} omni_custom_preset_t;

typedef struct {
    omni_custom_decoder_id_t mode;
    uint8_t                  buf[2048];
    size_t                   len;
    uint32_t                 frames_decoded;
} omni_custom_ctx_t;

/* Initialize / reset stateful protocol parser buffer */
void   omni_custom_ctx_init(omni_custom_ctx_t *ctx, omni_custom_decoder_id_t mode);
void   omni_custom_ctx_reset(omni_custom_ctx_t *ctx);

/*
 * Feed newly received UART/RS485 bytes into the selected protocol decoder.
 * Returns true if `decoded_out` contains a human-readable decoded line/report
 * to append to the Custom Protocol Output panel.
 */
bool   omni_custom_on_rx(omni_custom_ctx_t *ctx,
                         omni_term_port_t port,
                         const uint8_t *rx, size_t rx_len,
                         char *decoded_out, size_t decoded_cap);

/* Default customizable Quick-Command Macro buttons shown in the sidebar */
const omni_custom_preset_t *omni_custom_default_presets(size_t *out_count);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_CUSTOM_APP_HOOKS_H */
