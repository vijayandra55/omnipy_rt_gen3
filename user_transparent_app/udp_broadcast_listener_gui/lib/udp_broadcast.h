#ifndef OMNI_UDP_BROADCAST_H
#define OMNI_UDP_BROADCAST_H

/*
 * ============================================================================
 * OmniPy UDP Broadcast Listener & Packet Decoder — Self-Contained C11 Library
 *
 * Cross-platform (Linux / POSIX & Windows Winsock2) UDP broadcast receiver,
 * test-broadcast transmitter, local interface enumerator, and multi-format
 * payload decoder (OmniPy Z-Protocol, JSON, Plain Text, and Raw Binary/Hex).
 *
 * Default OmniPy broadcast port: 15556 (OMNI_Z_BROADCAST_PORT).
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Default OmniPy Z-Protocol & Broadcast Constants */
#define OMNI_UDP_DEFAULT_BROADCAST_PORT 15556U
#define OMNI_UDP_DEFAULT_ZPROTO_PORT    15555U
#define OMNI_UDP_MAX_PACKET             4096U
#define OMNI_UDP_IP_STR_LEN             64U
#define OMNI_UDP_SUMMARY_LEN            256U
#define OMNI_UDP_LABEL_LEN              128U

/* OmniPy Z-Layer Wire Framing Constants (matching zproto_defs.h) */
#ifndef OMNI_Z_HEADER_BYTE
#define OMNI_Z_HEADER_BYTE              0x55U
#endif
#ifndef OMNI_Z_PKT_NORMAL
#define OMNI_Z_PKT_NORMAL               0x01U
#endif
#ifndef OMNI_Z_PKT_ACK
#define OMNI_Z_PKT_ACK                  0x02U
#endif
#ifndef OMNI_Z_CRC_SEED
#define OMNI_Z_CRC_SEED                 0xABCDU
#endif

/* Inner Z-Protocol icomm_prop flags (uint16_t LE) */
#ifndef OMNI_ICOMM_BROADCAST
#define OMNI_ICOMM_BROADCAST            (1U << 0)
#endif
#ifndef OMNI_ICOMM_UNICAST
#define OMNI_ICOMM_UNICAST              (1U << 1)
#endif
#ifndef OMNI_ICOMM_ZLAYER
#define OMNI_ICOMM_ZLAYER               (1U << 2)
#endif
#ifndef OMNI_ICOMM_RESPONSE
#define OMNI_ICOMM_RESPONSE             (1U << 3)
#endif
#ifndef OMNI_ICOMM_LITTLE_END
#define OMNI_ICOMM_LITTLE_END           (1U << 4)
#endif
#ifndef OMNI_ICOMM_AUTOMATIC
#define OMNI_ICOMM_AUTOMATIC            (1U << 5)
#endif
#ifndef OMNI_ICOMM_WIRELESS
#define OMNI_ICOMM_WIRELESS             (1U << 6)
#endif
#ifndef OMNI_ICOMM_TCP
#define OMNI_ICOMM_TCP                  (1U << 7)
#endif

/* Return status codes */
typedef enum {
    OMNI_UDP_OK          =  0,
    OMNI_UDP_TIMEOUT     =  1,
    OMNI_UDP_ERR_INVALID = -1,
    OMNI_UDP_ERR_SOCKET  = -2,
    OMNI_UDP_ERR_BIND    = -3,
    OMNI_UDP_ERR_IO      = -4,
    OMNI_UDP_ERR_CLOSED  = -5
} omni_udp_status_t;

/* Auto-detected broadcast payload format */
typedef enum {
    OMNI_UDP_FMT_UNKNOWN = 0,
    OMNI_UDP_FMT_ZPROTO  = 1,
    OMNI_UDP_FMT_JSON    = 2,
    OMNI_UDP_FMT_TEXT    = 3,
    OMNI_UDP_FMT_BINARY  = 4
} omni_udp_format_t;

/* Opaque UDP listener socket handle */
typedef struct omni_udp_listener omni_udp_listener_t;

/* Raw received UDP datagram */
typedef struct {
    char     src_ip[OMNI_UDP_IP_STR_LEN];
    uint16_t src_port;
    uint16_t dst_port;
    uint64_t rx_monotonic_ms;
    size_t   len;
    uint8_t  data[OMNI_UDP_MAX_PACKET];
} omni_udp_packet_t;

/* Decoded Z-Protocol metadata (valid when format == OMNI_UDP_FMT_ZPROTO) */
typedef struct {
    uint8_t  pkt_type;       /* 0x01 = NORMAL, 0x02 = ACK */
    uint16_t msg_id;
    uint16_t crc_rx;
    uint16_t crc_calc;
    bool     crc_ok;
    uint16_t total_len;
    uint16_t cmd;            /* Inner Z-Protocol opcode (when pkt_type == NORMAL) */
    uint16_t icomm_prop;     /* Inner icomm_prop flags */
    uint16_t payload_len;    /* Inner payload length (bytes after 16-byte header) */
    size_t   payload_offset; /* Byte offset of inner payload inside raw packet */
} omni_udp_zproto_info_t;

/* Decoded packet summary & metadata */
typedef struct {
    omni_udp_format_t      format;
    omni_udp_zproto_info_t zproto;
    char                   label[OMNI_UDP_LABEL_LEN];     /* Short device name / identifier for combo list */
    char                   summary[OMNI_UDP_SUMMARY_LEN]; /* Human-readable one-line payload summary */
} omni_udp_decoded_t;

/* Local IPv4 interface entry */
typedef struct {
    char name[64];
    char ip[OMNI_UDP_IP_STR_LEN];
    char broadcast[OMNI_UDP_IP_STR_LEN];
} omni_udp_iface_t;

/* ============================================================================
 * Listener Lifecycle & I/O
 * ============================================================================ */

/*
 * Open and bind a UDP broadcast listener socket.
 *   bind_ip:    NULL, "", "*", or "0.0.0.0" to listen on all interfaces
 *               (required on Linux to receive 255.255.255.255 broadcasts),
 *               or a specific local IPv4 address.
 *   port:       UDP port to bind (e.g. OMNI_UDP_DEFAULT_BROADCAST_PORT = 15556).
 *   reuse_port: When true, enables SO_REUSEPORT where supported by OS.
 *   err_buf:    Optional error description output buffer.
 * Returns NULL on failure.
 */
omni_udp_listener_t *omni_udp_listener_open(const char *bind_ip,
                                            uint16_t port,
                                            bool reuse_port,
                                            char *err_buf,
                                            size_t err_cap);

/* Receive one UDP datagram with poll/select timeout (ms). */
omni_udp_status_t omni_udp_listener_recv(omni_udp_listener_t *listener,
                                         omni_udp_packet_t *out_pkt,
                                         uint32_t timeout_ms);

/* Retrieve bound port and bind address string. */
uint16_t    omni_udp_listener_port(const omni_udp_listener_t *listener);
const char *omni_udp_listener_bind_ip(const omni_udp_listener_t *listener);

/* Close and free listener handle (safe to pass NULL). */
void omni_udp_listener_close(omni_udp_listener_t *listener);

/* ============================================================================
 * Test Broadcast Sender & Z-Protocol Helpers
 * ============================================================================ */

/* Send a UDP packet (supports broadcast destinations like 255.255.255.255 or subnet broadcast). */
omni_udp_status_t omni_udp_send_broadcast(const char *dest_ip,
                                          uint16_t port,
                                          const uint8_t *data,
                                          size_t len,
                                          char *err_buf,
                                          size_t err_cap);

/* Z-Protocol checksum (seed 0xABCD, 16-bit additive sum of body bytes). */
uint16_t omni_udp_zproto_crc16(const uint8_t *body, size_t len);

/* Build a valid OmniPy Z-Protocol broadcast beacon frame. Returns total frame bytes or 0 on error. */
size_t omni_udp_build_zproto_beacon(uint8_t *out_buf,
                                    size_t out_cap,
                                    uint16_t cmd,
                                    uint16_t msg_id,
                                    const uint8_t *payload,
                                    uint16_t payload_len);

/* ============================================================================
 * Packet Decoder & Utilities
 * ============================================================================ */

/* Decode a raw UDP datagram into format, Z-Protocol fields, combo label, and summary. */
void omni_udp_decode_packet(const uint8_t *data, size_t len, omni_udp_decoded_t *out);

/* Human-readable format name ("Z-PROTO", "JSON", "TEXT", "BINARY", "EMPTY"). */
const char *omni_udp_format_name(omni_udp_format_t fmt);

/* Human-readable Z-Protocol opcode name (e.g. "VERSION", "LED", "PERIPH_MODE"). */
const char *omni_udp_zproto_cmd_name(uint16_t cmd);

/* Format a classic hex + ASCII dump into out_buf. Returns characters written (excluding NUL). */
size_t omni_udp_format_hexdump(const uint8_t *data, size_t len,
                               char *out_buf, size_t out_cap,
                               size_t max_bytes);

/* Enumerate active local IPv4 interfaces (up to max_ifaces). Returns count populated. */
size_t omni_udp_list_interfaces(omni_udp_iface_t *out_ifaces, size_t max_ifaces);

/* Monotonic millisecond clock helper. */
uint64_t omni_udp_monotonic_ms(void);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_UDP_BROADCAST_H */
