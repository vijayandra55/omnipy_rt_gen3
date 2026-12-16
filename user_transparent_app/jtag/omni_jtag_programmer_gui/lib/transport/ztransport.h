#ifndef OMNI_ZTRANSPORT_H
#define OMNI_ZTRANSPORT_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — Z-Protocol Transport Layer (UDP & TCP)
 *
 * Provides thread-safe multi-board connections to OmniPy STM32F429 Gen3 boards
 * running standard firmware over:
 *   - Z-UDP (reliable ACK + CRC16 over UDP :15555) -> "zudp://192.168.0.7:15555"
 *   - Z-TCP (reliable ACK + CRC16 over TCP :15555) -> "ztcp://192.168.0.7:15555"
 *   - Plain UDP / Plain TCP (0x55 + CRC16 framing) -> "udp://..." / "tcp://..."
 *   - USB-CDC / Serial UART                        -> "/dev/ttyACM0" or "COM3"
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "zproto_defs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Transport Protocol Selector */
typedef enum {
    OMNI_PROTO_Z_TCP = 1,  /* TCP with Z-Layer CRC16 + ACK + retry */
    OMNI_PROTO_Z_UDP = 2,  /* UDP with Z-Layer CRC16 + ACK + retry (default for Wi-Fi) */
    OMNI_PROTO_TCP   = 3,  /* Plain TCP with 0x55 + CRC16 framing */
    OMNI_PROTO_UDP   = 4,  /* Plain UDP with 0x55 + CRC16 framing */
    OMNI_PROTO_UART  = 5   /* Serial / USB-CDC Z-Layer */
} omni_proto_t;

/* Unified Return Codes across all peripheral libraries */
typedef enum {
    OMNI_OK                =   0,
    OMNI_ERR_INVALID_ARG   =  -1,
    OMNI_ERR_NOT_CONNECTED =  -2,
    OMNI_ERR_CONNECT       =  -3,
    OMNI_ERR_IO            =  -4,
    OMNI_ERR_TIMEOUT       =  -5,
    OMNI_ERR_PROTOCOL      =  -6,
    OMNI_ERR_NACK          =  -7,
    OMNI_ERR_BUSY          =  -8,
    OMNI_ERR_HW            =  -9,
    OMNI_ERR_PYTHON_ACTIVE = -10,
    OMNI_ERR_MODE_MISMATCH = -11,
    OMNI_ERR_UNSUPPORTED   = -12
} omni_status_t;

/* Global Board Control Modes (2-Mode Architecture: Standard + Python) */
typedef enum {
    OMNI_MODE_STANDARD = 0, /* Z-UDP / Z-TCP & C Periph API access (boot default) */
    OMNI_MODE_C_GLUE   = 0, /* Legacy alias for Standard Mode */
    OMNI_MODE_PYTHON   = 2, /* Autonomous embedded MicroPython mode */
    OMNI_MODE_MODULE   = 3  /* Dedicated hardware module driver (FLIR/IMU/MLX/OSDP) */
} omni_board_mode_t;

/* Opaque handle representing one connected OmniPy STM32F429 board */
typedef struct omni_device omni_device_t;

/* FLIR full-frame metadata returned by omni_flir_pull_frame() */
typedef struct {
    uint16_t frame_seq;
    uint8_t  source_mode;
    uint8_t  lepton_gen;
    uint8_t  vospi_live;
    uint8_t  width;
    uint8_t  height;
    float    fpa_temp_c;   /* NAN if unavailable */
    uint32_t timestamp_ms;
} omni_flir_frame_meta_t;

/* ============================================================================
 * Connection Lifecycle
 * ============================================================================ */

/*
 * Connect using a URI or bare address:
 *   "zudp://192.168.0.7:15555"  -> Z-UDP (port 15555)
 *   "ztcp://192.168.0.7:15555"  -> Z-TCP (port 15555)
 *   "udp://192.168.0.7:15555"   -> Plain UDP
 *   "tcp://192.168.0.7:15555"   -> Plain TCP
 *   "192.168.0.7"               -> Defaults to Z-UDP on port 15555
 *   "/dev/ttyACM0" / "COM3"     -> USB-CDC Serial Z-Layer
 * Returns NULL on failure.
 */
omni_device_t *omni_connect(const char *target_uri);

/* Explicit convenience constructors for Z-UDP and Z-TCP */
omni_device_t *omni_connect_udp(const char *host, uint16_t port);
omni_device_t *omni_connect_tcp(const char *host, uint16_t port);

/* Disconnect and free handle */
void           omni_disconnect(omni_device_t *dev);

/* Connection status & configuration */
bool           omni_is_connected(const omni_device_t *dev);
omni_proto_t   omni_get_protocol(const omni_device_t *dev);
void           omni_set_timeout_ms(omni_device_t *dev, uint32_t timeout_ms);
uint32_t       omni_get_timeout_ms(const omni_device_t *dev);
void           omni_set_retries(omni_device_t *dev, int retries);
const char    *omni_last_error(const omni_device_t *dev);
const char    *omni_status_str(omni_status_t status);

/* ============================================================================
 * Board Info, Mode Control & Utility Helpers
 * ============================================================================ */

/* Query firmware version string (wenp_version = 0) */
omni_status_t  omni_get_version(omni_device_t *dev, char *out_buf, size_t buf_size);

/* Switch global board control mode (default STANDARD allows all peripheral calls) */
omni_status_t  omni_set_board_mode(omni_device_t *dev, omni_board_mode_t mode);
omni_status_t  omni_get_board_mode(omni_device_t *dev, omni_board_mode_t *out_mode);

/* On-board LEDs (0..5 = L2..L7 on PD15..PD10) and Buzzer (PA6) convenience */
omni_status_t  omni_led_set(omni_device_t *dev, uint8_t led_index, uint8_t state, uint8_t *out_state);
omni_status_t  omni_buzzer_beep(omni_device_t *dev, uint16_t duration_ms);
omni_status_t  omni_buzzer_set(omni_device_t *dev, uint8_t state);

/* Pull full 80x60 (4800 uint16_t) FLIR frame via WENP_CMD_PERIPH_MODE op=7 (10 chunks) */
omni_status_t  omni_flir_pull_frame(omni_device_t *dev,
                                    uint16_t out_pixels[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT],
                                    omni_flir_frame_meta_t *out_meta);

/* ============================================================================
 * Low-Level Z-Protocol Transaction (used internally by all peripheral libs)
 * ============================================================================ */

uint16_t       omni_zproto_crc16(const uint8_t *body, size_t len);

omni_status_t  omni_zproto_transact(omni_device_t *dev,
                                    uint16_t cmd,
                                    const void *req_payload, size_t req_len,
                                    uint16_t expected_cmd,
                                    void *resp_buf, size_t resp_cap, uint16_t *out_resp_len,
                                    uint32_t timeout_override_ms);

/* Thread-safe sleep & monotonic millisecond clock helpers */
void           omni_sleep_ms(uint32_t ms);
uint64_t       omni_monotonic_ms(void);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_ZTRANSPORT_H */
