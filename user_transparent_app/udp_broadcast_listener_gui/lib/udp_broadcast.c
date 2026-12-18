#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
  #ifndef _WIN32_WINNT
    #define _WIN32_WINNT 0x0600
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
  #endif
  #ifndef _DEFAULT_SOURCE
    #define _DEFAULT_SOURCE
  #endif
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "udp_broadcast.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) || defined(WIN32)
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #include <windows.h>
  #ifdef _MSC_VER
    #pragma comment(lib, "ws2_32.lib")
  #endif
  typedef SOCKET omni_sock_t;
  #define OMNI_INVALID_SOCK INVALID_SOCKET
#else
  #include <arpa/inet.h>
  #include <errno.h>
  #include <ifaddrs.h>
  #include <net/if.h>
  #include <netinet/in.h>
  #include <poll.h>
  #include <sys/socket.h>
  #include <sys/types.h>
  #include <time.h>
  #include <unistd.h>
  typedef int omni_sock_t;
  #define OMNI_INVALID_SOCK (-1)
#endif

struct omni_udp_listener {
    omni_sock_t sock;
    uint16_t    port;
    char        bind_ip[OMNI_UDP_IP_STR_LEN];
    bool        open;
};

/* ============================================================================
 * Platform Utilities
 * ============================================================================ */

static void set_err(char *err_buf, size_t err_cap, const char *fmt, ...)
{
    if (!err_buf || err_cap == 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err_buf, err_cap, fmt, ap);
    va_end(ap);
}

#if defined(_WIN32) || defined(WIN32)
static bool ensure_winsock(char *err_buf, size_t err_cap)
{
    static volatile LONG s_wsa_init = 0;
    if (InterlockedCompareExchange(&s_wsa_init, 1, 0) == 0) {
        WSADATA wsa;
        int rc = WSAStartup(MAKEWORD(2, 2), &wsa);
        if (rc != 0) {
            InterlockedExchange(&s_wsa_init, 0);
            set_err(err_buf, err_cap, "WSAStartup failed (error %d)", rc);
            return false;
        }
        InterlockedExchange(&s_wsa_init, 2);
        return true;
    }
    while (InterlockedCompareExchange(&s_wsa_init, 2, 2) != 2) {
        if (InterlockedCompareExchange(&s_wsa_init, 0, 0) == 0) {
            return ensure_winsock(err_buf, err_cap);
        }
        Sleep(1);
    }
    return true;
}

static void close_sock(omni_sock_t s)
{
    if (s != OMNI_INVALID_SOCK) closesocket(s);
}

static int last_sock_err(void)
{
    return WSAGetLastError();
}
#else
static bool ensure_winsock(char *err_buf, size_t err_cap)
{
    (void)err_buf;
    (void)err_cap;
    return true;
}

static void close_sock(omni_sock_t s)
{
    if (s != OMNI_INVALID_SOCK) close(s);
}
#endif

uint64_t omni_udp_monotonic_ms(void)
{
#if defined(_WIN32) || defined(WIN32)
    return (uint64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
}

/* ============================================================================
 * Listener Lifecycle & I/O
 * ============================================================================ */

omni_udp_listener_t *omni_udp_listener_open(const char *bind_ip,
                                            uint16_t port,
                                            bool reuse_port,
                                            char *err_buf,
                                            size_t err_cap)
{
    if (port == 0) {
        set_err(err_buf, err_cap, "UDP port must be between 1 and 65535");
        return NULL;
    }

    if (!ensure_winsock(err_buf, err_cap)) {
        return NULL;
    }

    omni_sock_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == OMNI_INVALID_SOCK) {
#if defined(_WIN32) || defined(WIN32)
        set_err(err_buf, err_cap, "socket() failed (WSA %d)", last_sock_err());
#else
        set_err(err_buf, err_cap, "socket() failed: %s", strerror(errno));
#endif
        return NULL;
    }

    int opt = 1;
    (void)setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, (int)sizeof(opt));

#if defined(SO_REUSEPORT) && !defined(_WIN32)
    if (reuse_port) {
        int rp = 1;
        (void)setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &rp, sizeof(rp));
    }
#else
    (void)reuse_port;
#endif

    int bcast = 1;
    (void)setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&bcast, (int)sizeof(bcast));

    int rcvbuf = 262144;
    (void)setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char *)&rcvbuf, (int)sizeof(rcvbuf));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port   = htons(port);

    const char *canonical_bind = "0.0.0.0";
    if (!bind_ip || bind_ip[0] == '\0' || strcmp(bind_ip, "*") == 0 || strcmp(bind_ip, "0.0.0.0") == 0) {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        canonical_bind = "0.0.0.0";
    } else {
        if (inet_pton(AF_INET, bind_ip, &addr.sin_addr) != 1) {
            set_err(err_buf, err_cap, "Invalid IPv4 bind address: '%s'", bind_ip);
            close_sock(s);
            return NULL;
        }
        canonical_bind = bind_ip;
    }

    if (bind(s, (const struct sockaddr *)&addr, (int)sizeof(addr)) != 0) {
#if defined(_WIN32) || defined(WIN32)
        set_err(err_buf, err_cap, "bind(%s:%u) failed (WSA %d)", canonical_bind, (unsigned)port, last_sock_err());
#else
        set_err(err_buf, err_cap, "bind(%s:%u) failed: %s", canonical_bind, (unsigned)port, strerror(errno));
#endif
        close_sock(s);
        return NULL;
    }

    omni_udp_listener_t *h = (omni_udp_listener_t *)calloc(1, sizeof(*h));
    if (!h) {
        set_err(err_buf, err_cap, "Out of memory allocating UDP listener");
        close_sock(s);
        return NULL;
    }

    h->sock = s;
    h->port = port;
    h->open = true;
    snprintf(h->bind_ip, sizeof(h->bind_ip), "%s", canonical_bind);
    return h;
}

omni_udp_status_t omni_udp_listener_recv(omni_udp_listener_t *listener,
                                         omni_udp_packet_t *out_pkt,
                                         uint32_t timeout_ms)
{
    if (!listener || !out_pkt) return OMNI_UDP_ERR_INVALID;
    if (!listener->open || listener->sock == OMNI_INVALID_SOCK) return OMNI_UDP_ERR_CLOSED;

#if defined(_WIN32) || defined(WIN32)
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(listener->sock, &rfds);

    struct timeval tv;
    tv.tv_sec  = (long)(timeout_ms / 1000U);
    tv.tv_usec = (long)((timeout_ms % 1000U) * 1000U);

    int ready = select(0, &rfds, NULL, NULL, &tv);
    if (ready == 0) return OMNI_UDP_TIMEOUT;
    if (ready < 0)  return OMNI_UDP_ERR_IO;
#else
    struct pollfd pfd;
    pfd.fd      = listener->sock;
    pfd.events  = POLLIN;
    pfd.revents = 0;

    int ready = poll(&pfd, 1, (int)timeout_ms);
    if (ready == 0) return OMNI_UDP_TIMEOUT;
    if (ready < 0) {
        if (errno == EINTR) return OMNI_UDP_TIMEOUT;
        return OMNI_UDP_ERR_IO;
    }
    if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) && !(pfd.revents & POLLIN)) {
        return OMNI_UDP_ERR_IO;
    }
#endif

    struct sockaddr_in from;
    memset(&from, 0, sizeof(from));
#if defined(_WIN32) || defined(WIN32)
    int from_len = (int)sizeof(from);
    int n = recvfrom(listener->sock, (char *)out_pkt->data, (int)sizeof(out_pkt->data), 0,
                     (struct sockaddr *)&from, &from_len);
    if (n < 0) {
        int err = last_sock_err();
        if (err == WSAETIMEDOUT || err == WSAEWOULDBLOCK) return OMNI_UDP_TIMEOUT;
        return OMNI_UDP_ERR_IO;
    }
#else
    socklen_t from_len = sizeof(from);
    ssize_t n = recvfrom(listener->sock, out_pkt->data, sizeof(out_pkt->data), 0,
                         (struct sockaddr *)&from, &from_len);
    if (n < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) return OMNI_UDP_TIMEOUT;
        return OMNI_UDP_ERR_IO;
    }
#endif

    out_pkt->len             = (size_t)n;
    out_pkt->src_port        = ntohs(from.sin_port);
    out_pkt->dst_port        = listener->port;
    out_pkt->rx_monotonic_ms = omni_udp_monotonic_ms();
    if (!inet_ntop(AF_INET, &from.sin_addr, out_pkt->src_ip, (socklen_t)sizeof(out_pkt->src_ip))) {
        snprintf(out_pkt->src_ip, sizeof(out_pkt->src_ip), "0.0.0.0");
    }

    return OMNI_UDP_OK;
}

uint16_t omni_udp_listener_port(const omni_udp_listener_t *listener)
{
    return listener ? listener->port : 0U;
}

const char *omni_udp_listener_bind_ip(const omni_udp_listener_t *listener)
{
    return listener ? listener->bind_ip : "";
}

void omni_udp_listener_close(omni_udp_listener_t *listener)
{
    if (!listener) return;
    listener->open = false;
    close_sock(listener->sock);
    listener->sock = OMNI_INVALID_SOCK;
    free(listener);
}

/* ============================================================================
 * Test Broadcast Sender & Z-Protocol Builder
 * ============================================================================ */

omni_udp_status_t omni_udp_send_broadcast(const char *dest_ip,
                                          uint16_t port,
                                          const uint8_t *data,
                                          size_t len,
                                          char *err_buf,
                                          size_t err_cap)
{
    if (!dest_ip || dest_ip[0] == '\0' || port == 0 || (!data && len > 0)) {
        set_err(err_buf, err_cap, "Invalid broadcast destination, port, or payload");
        return OMNI_UDP_ERR_INVALID;
    }

    if (!ensure_winsock(err_buf, err_cap)) {
        return OMNI_UDP_ERR_SOCKET;
    }

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port   = htons(port);
    if (inet_pton(AF_INET, dest_ip, &dst.sin_addr) != 1) {
        set_err(err_buf, err_cap, "Invalid destination IPv4 address: '%s'", dest_ip);
        return OMNI_UDP_ERR_INVALID;
    }

    omni_sock_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == OMNI_INVALID_SOCK) {
#if defined(_WIN32) || defined(WIN32)
        set_err(err_buf, err_cap, "socket() failed (WSA %d)", last_sock_err());
#else
        set_err(err_buf, err_cap, "socket() failed: %s", strerror(errno));
#endif
        return OMNI_UDP_ERR_SOCKET;
    }

    int bcast = 1;
    (void)setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&bcast, (int)sizeof(bcast));

#if defined(_WIN32) || defined(WIN32)
    int n = sendto(s, (const char *)data, (int)len, 0, (const struct sockaddr *)&dst, (int)sizeof(dst));
    if (n != (int)len) {
        set_err(err_buf, err_cap, "sendto(%s:%u) failed (WSA %d)", dest_ip, (unsigned)port, last_sock_err());
        close_sock(s);
        return OMNI_UDP_ERR_IO;
    }
#else
    ssize_t n = sendto(s, data, len, 0, (const struct sockaddr *)&dst, sizeof(dst));
    if (n != (ssize_t)len) {
        set_err(err_buf, err_cap, "sendto(%s:%u) failed: %s", dest_ip, (unsigned)port, strerror(errno));
        close_sock(s);
        return OMNI_UDP_ERR_IO;
    }
#endif

    close_sock(s);
    return OMNI_UDP_OK;
}

uint16_t omni_udp_zproto_crc16(const uint8_t *body, size_t len)
{
    uint16_t crc = OMNI_Z_CRC_SEED;
    for (size_t i = 0; i < len; i++) {
        crc = (uint16_t)((crc + body[i]) & 0xFFFFU);
    }
    return crc;
}

size_t omni_udp_build_zproto_beacon(uint8_t *out_buf,
                                    size_t out_cap,
                                    uint16_t cmd,
                                    uint16_t msg_id,
                                    const uint8_t *payload,
                                    uint16_t payload_len)
{
    if (!out_buf) return 0;
    size_t body_len  = 8U + (size_t)payload_len;
    size_t total_len = 8U + body_len;
    if (total_len > out_cap || total_len > 65535U) return 0;

    /* Inner 8-byte header (little-endian) */
    out_buf[8]  = (uint8_t)(cmd & 0xFFU);
    out_buf[9]  = (uint8_t)((cmd >> 8) & 0xFFU);

    uint16_t icomm = (uint16_t)(OMNI_ICOMM_BROADCAST | OMNI_ICOMM_ZLAYER | OMNI_ICOMM_WIRELESS | OMNI_ICOMM_AUTOMATIC);
    out_buf[10] = (uint8_t)(icomm & 0xFFU);
    out_buf[11] = (uint8_t)((icomm >> 8) & 0xFFU);
    out_buf[12] = (uint8_t)(payload_len & 0xFFU);
    out_buf[13] = (uint8_t)((payload_len >> 8) & 0xFFU);
    out_buf[14] = 0;
    out_buf[15] = 0;

    if (payload && payload_len > 0) {
        memcpy(out_buf + 16, payload, payload_len);
    }

    uint16_t crc = omni_udp_zproto_crc16(out_buf + 8, body_len);

    /* Outer 8-byte Z-Layer header (big-endian) */
    out_buf[0] = OMNI_Z_HEADER_BYTE;
    out_buf[1] = OMNI_Z_PKT_NORMAL;
    out_buf[2] = (uint8_t)((msg_id >> 8) & 0xFFU);
    out_buf[3] = (uint8_t)(msg_id & 0xFFU);
    out_buf[4] = (uint8_t)((crc >> 8) & 0xFFU);
    out_buf[5] = (uint8_t)(crc & 0xFFU);
    out_buf[6] = (uint8_t)((total_len >> 8) & 0xFFU);
    out_buf[7] = (uint8_t)(total_len & 0xFFU);

    return total_len;
}

/* ============================================================================
 * Packet Decoder (Z-Protocol, JSON, Plain Text, Raw Binary/Hex)
 * ============================================================================ */

static size_t strip_trailing_nuls(const uint8_t *data, size_t len)
{
    while (len > 0 && data[len - 1] == 0) {
        len--;
    }
    return len;
}

static bool is_printable_text(const uint8_t *data, size_t len)
{
    if (!data || len == 0) return false;
    size_t printable_count = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t c = data[i];
        if (c == '\r' || c == '\n' || c == '\t') {
            continue;
        }
        if (c >= 0x20U && c <= 0x7EU) {
            printable_count++;
            continue;
        }
        /* Allow valid UTF-8 non-ASCII continuation/leading bytes (0x80..0xF4) */
        if (c >= 0x80U && c <= 0xF4U) {
            printable_count++;
            continue;
        }
        return false;
    }
    return printable_count > 0;
}

static void copy_clean_single_line(const uint8_t *data, size_t len, char *out, size_t out_cap)
{
    if (!out || out_cap == 0) return;
    size_t j = 0;
    bool prev_space = true;

    for (size_t i = 0; i < len && j + 1 < out_cap; i++) {
        unsigned char c = data[i];
        if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
            if (!prev_space) {
                out[j++] = ' ';
                prev_space = true;
            }
        } else if (c >= 0x20U && c != 0x7FU) {
            out[j++] = (char)c;
            prev_space = false;
        }
    }
    while (j > 0 && out[j - 1] == ' ') {
        j--;
    }
    out[j] = '\0';
}

/* Lightweight case-insensitive JSON string field extractor (e.g. "name": "OmniPy-1") */
static bool extract_json_string_field(const char *json, size_t len, const char *key,
                                      char *out, size_t out_cap)
{
    size_t key_len = strlen(key);
    if (!json || len < key_len + 4 || !out || out_cap == 0) return false;

    for (size_t i = 0; i + key_len + 2 < len; i++) {
        if (json[i] != '"') continue;
        size_t kstart = i + 1;
        if (kstart + key_len >= len || json[kstart + key_len] != '"') continue;

        bool match = true;
        for (size_t k = 0; k < key_len; k++) {
            if (tolower((unsigned char)json[kstart + k]) != tolower((unsigned char)key[k])) {
                match = false;
                break;
            }
        }
        if (!match) continue;

        size_t p = kstart + key_len + 1;
        while (p < len && isspace((unsigned char)json[p])) p++;
        if (p >= len || json[p] != ':') continue;
        p++;
        while (p < len && isspace((unsigned char)json[p])) p++;
        if (p >= len) continue;

        size_t j = 0;
        if (json[p] == '"') {
            p++;
            while (p < len && json[p] != '"' && j + 1 < out_cap) {
                if (json[p] == '\\' && p + 1 < len) {
                    p++;
                }
                if ((unsigned char)json[p] >= 0x20U) {
                    out[j++] = json[p];
                }
                p++;
            }
        } else {
            /* Numeric or bare token value */
            while (p < len && json[p] != ',' && json[p] != '}' && json[p] != ']' &&
                   !isspace((unsigned char)json[p]) && j + 1 < out_cap) {
                out[j++] = json[p++];
            }
        }
        out[j] = '\0';
        if (j > 0) return true;
    }
    return false;
}

/* Extract key=value or key: value token from plain text beacons */
static bool extract_text_kv_field(const char *txt, const char *key, char *out, size_t out_cap)
{
    size_t key_len = strlen(key);
    size_t txt_len = strlen(txt);
    if (key_len == 0 || txt_len < key_len + 2 || !out || out_cap == 0) return false;

    for (size_t i = 0; i + key_len + 1 < txt_len; i++) {
        if (i > 0 && (isalnum((unsigned char)txt[i - 1]) || txt[i - 1] == '_')) continue;

        bool match = true;
        for (size_t k = 0; k < key_len; k++) {
            if (tolower((unsigned char)txt[i + k]) != tolower((unsigned char)key[k])) {
                match = false;
                break;
            }
        }
        if (!match) continue;

        size_t p = i + key_len;
        while (p < txt_len && (txt[p] == ' ' || txt[p] == '\t')) p++;
        if (p >= txt_len || (txt[p] != '=' && txt[p] != ':')) continue;
        p++;
        while (p < txt_len && (txt[p] == ' ' || txt[p] == '\t')) p++;
        if (p >= txt_len) continue;

        size_t j = 0;
        if (txt[p] == '"' || txt[p] == '\'') {
            char q = txt[p++];
            while (p < txt_len && txt[p] != q && j + 1 < out_cap) {
                out[j++] = txt[p++];
            }
        } else {
            while (p < txt_len && txt[p] != ',' && txt[p] != ';' && txt[p] != '\r' &&
                   txt[p] != '\n' && txt[p] != '|' && j + 1 < out_cap) {
                out[j++] = txt[p++];
            }
            while (j > 0 && isspace((unsigned char)out[j - 1])) j--;
        }
        out[j] = '\0';
        if (j > 0) return true;
    }
    return false;
}

static bool try_decode_zproto(const uint8_t *data, size_t len, omni_udp_decoded_t *out)
{
    if (!data || len < 8U) return false;
    if (data[0] != OMNI_Z_HEADER_BYTE) return false;

    uint8_t pkt_type = data[1];
    if (pkt_type != OMNI_Z_PKT_NORMAL && pkt_type != OMNI_Z_PKT_ACK) return false;

    uint16_t msg_id    = (uint16_t)(((uint16_t)data[2] << 8) | data[3]);
    uint16_t crc_rx    = (uint16_t)(((uint16_t)data[4] << 8) | data[5]);
    uint16_t total_len = (uint16_t)(((uint16_t)data[6] << 8) | data[7]);

    if ((size_t)total_len != len) return false;

    if (pkt_type == OMNI_Z_PKT_ACK) {
        if (total_len != 8U) return false;
        out->format                  = OMNI_UDP_FMT_ZPROTO;
        out->zproto.pkt_type         = pkt_type;
        out->zproto.msg_id           = msg_id;
        out->zproto.crc_rx           = crc_rx;
        out->zproto.crc_calc         = crc_rx;
        out->zproto.crc_ok           = true;
        out->zproto.total_len        = total_len;
        out->zproto.payload_offset   = 8U;
        snprintf(out->label, sizeof(out->label), "Z-ACK mid=%u", (unsigned)msg_id);
        snprintf(out->summary, sizeof(out->summary),
                 "Z-Protocol ACK (mid=%u, crc=0x%04X)", (unsigned)msg_id, (unsigned)crc_rx);
        return true;
    }

    /* Normal Z-Protocol frame requires 8-byte outer + 8-byte inner header = 16 bytes */
    if (total_len < 16U) return false;

    uint16_t cmd         = (uint16_t)(data[8]  | ((uint16_t)data[9]  << 8));
    uint16_t icomm_prop  = (uint16_t)(data[10] | ((uint16_t)data[11] << 8));
    uint16_t payload_len = (uint16_t)(data[12] | ((uint16_t)data[13] << 8));
    if (16U + (size_t)payload_len > (size_t)total_len) return false;

    uint16_t crc_calc = omni_udp_zproto_crc16(data + 8, (size_t)total_len - 8U);

    out->format                = OMNI_UDP_FMT_ZPROTO;
    out->zproto.pkt_type       = pkt_type;
    out->zproto.msg_id         = msg_id;
    out->zproto.crc_rx         = crc_rx;
    out->zproto.crc_calc       = crc_calc;
    out->zproto.crc_ok         = (crc_rx == crc_calc);
    out->zproto.total_len      = total_len;
    out->zproto.cmd            = cmd;
    out->zproto.icomm_prop     = icomm_prop;
    out->zproto.payload_len    = payload_len;
    out->zproto.payload_offset = 16U;

    const char *cmd_name = omni_udp_zproto_cmd_name(cmd);

    /* Extract clean printable text inside Z-Protocol payload if present */
    char inner_txt[160] = {0};
    if (payload_len > 0) {
        size_t clean_len = strip_trailing_nuls(data + 16, payload_len);
        /* Also handle fixed-width C strings inside structs (e.g. WENP_Version_Resp starts with char[128]) */
        size_t cstr_len = 0;
        while (cstr_len < payload_len && data[16 + cstr_len] != '\0') cstr_len++;

        if (clean_len > 0 && is_printable_text(data + 16, clean_len)) {
            copy_clean_single_line(data + 16, clean_len, inner_txt, sizeof(inner_txt));
        } else if (cstr_len >= 3 && is_printable_text(data + 16, cstr_len)) {
            copy_clean_single_line(data + 16, cstr_len, inner_txt, sizeof(inner_txt));
        }
    }

    if (inner_txt[0] != '\0') {
        char extracted[OMNI_UDP_LABEL_LEN] = {0};
        if (inner_txt[0] == '{') {
            static const char *const kKeys[] = { "name", "device", "board", "hostname", "id", "model", NULL };
            for (int k = 0; kKeys[k]; k++) {
                if (extract_json_string_field(inner_txt, strlen(inner_txt), kKeys[k], extracted, sizeof(extracted))) {
                    break;
                }
            }
        }
        if (extracted[0] != '\0') {
            snprintf(out->label, sizeof(out->label), "%s", extracted);
        } else {
            snprintf(out->label, sizeof(out->label), "%.48s", inner_txt);
        }
        snprintf(out->summary, sizeof(out->summary), "Z-Proto %s (cmd=%u%s): %s",
                 cmd_name, (unsigned)cmd, out->zproto.crc_ok ? "" : ", CRC ERR", inner_txt);
    } else {
        snprintf(out->label, sizeof(out->label), "OmniPy %s", cmd_name);
        snprintf(out->summary, sizeof(out->summary),
                 "Z-Proto %s (cmd=%u, mid=%u, flags=0x%04X, payload=%u B%s)",
                 cmd_name, (unsigned)cmd, (unsigned)msg_id, (unsigned)icomm_prop,
                 (unsigned)payload_len, out->zproto.crc_ok ? "" : ", CRC ERR");
    }

    return true;
}

void omni_udp_decode_packet(const uint8_t *data, size_t len, omni_udp_decoded_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));

    if (!data || len == 0) {
        out->format = OMNI_UDP_FMT_UNKNOWN;
        snprintf(out->label, sizeof(out->label), "(empty)");
        snprintf(out->summary, sizeof(out->summary), "Empty UDP datagram (0 bytes)");
        return;
    }

    /* 1. Try OmniPy Z-Protocol framing */
    if (try_decode_zproto(data, len, out)) {
        return;
    }

    size_t clean_len = strip_trailing_nuls(data, len);

    /* 2. Try JSON */
    if (clean_len >= 2 && is_printable_text(data, clean_len)) {
        size_t start = 0;
        size_t end   = clean_len;
        while (start < end && isspace((unsigned char)data[start])) start++;
        while (end > start && isspace((unsigned char)data[end - 1])) end--;

        if (end - start >= 2 &&
            ((data[start] == '{' && data[end - 1] == '}') ||
             (data[start] == '[' && data[end - 1] == ']'))) {
            out->format = OMNI_UDP_FMT_JSON;
            copy_clean_single_line(data + start, end - start, out->summary, sizeof(out->summary));

            static const char *const kJsonKeys[] = {
                "name", "device", "board", "hostname", "host", "id", "model", "type", "mac", NULL
            };
            bool found = false;
            for (int i = 0; kJsonKeys[i]; i++) {
                if (extract_json_string_field((const char *)(data + start), end - start,
                                              kJsonKeys[i], out->label, sizeof(out->label))) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                snprintf(out->label, sizeof(out->label), "JSON (%lu B)", (unsigned long)len);
            }
            return;
        }
    }

    /* 3. Try Plain Text */
    if (clean_len > 0 && is_printable_text(data, clean_len)) {
        out->format = OMNI_UDP_FMT_TEXT;
        copy_clean_single_line(data, clean_len, out->summary, sizeof(out->summary));

        static const char *const kKvKeys[] = {
            "name", "device", "board", "host", "hostname", "id", "model", "mac", NULL
        };
        bool found = false;
        for (int i = 0; kKvKeys[i]; i++) {
            if (extract_text_kv_field(out->summary, kKvKeys[i], out->label, sizeof(out->label))) {
                found = true;
                break;
            }
        }
        if (!found) {
            snprintf(out->label, sizeof(out->label), "%.48s", out->summary);
        }
        return;
    }

    /* 4. Raw Binary / Hex */
    out->format = OMNI_UDP_FMT_BINARY;
    char hex_preview[96] = {0};
    size_t pos = 0;
    size_t show = len < 12U ? len : 12U;
    for (size_t i = 0; i < show && pos + 4 < sizeof(hex_preview); i++) {
        pos += (size_t)snprintf(hex_preview + pos, sizeof(hex_preview) - pos,
                                "%s%02X", (i == 0 ? "" : " "), (unsigned)data[i]);
    }
    if (len > show && pos + 4 < sizeof(hex_preview)) {
        snprintf(hex_preview + pos, sizeof(hex_preview) - pos, "...");
    }

    snprintf(out->label, sizeof(out->label), "Binary (%lu B)", (unsigned long)len);
    snprintf(out->summary, sizeof(out->summary), "RAW %lu B: %s", (unsigned long)len, hex_preview);
}

const char *omni_udp_format_name(omni_udp_format_t fmt)
{
    switch (fmt) {
    case OMNI_UDP_FMT_ZPROTO: return "Z-PROTO";
    case OMNI_UDP_FMT_JSON:   return "JSON";
    case OMNI_UDP_FMT_TEXT:   return "TEXT";
    case OMNI_UDP_FMT_BINARY: return "BINARY";
    default:                  return "EMPTY";
    }
}

const char *omni_udp_zproto_cmd_name(uint16_t cmd)
{
    switch (cmd) {
    case 0:   return "VERSION";
    case 23:  return "OSDP_MASTER";
    case 24:  return "OSDP_SLAVE";
    case 28:  return "I2C";
    case 29:  return "UART_READ";
    case 30:  return "UART_WRITE";
    case 34:  return "SET_ADC";
    case 35:  return "GET_ADC";
    case 36:  return "ADC_DATA";
    case 37:  return "SET_DAC";
    case 38:  return "DAC";
    case 40:  return "LED";
    case 45:  return "WR_TTL_UART1";
    case 46:  return "RD_TTL_UART1";
    case 49:  return "WR_RS485";
    case 50:  return "RD_RS485";
    case 63:  return "BUZZER";
    case 64:  return "RELAY";
    case 78:  return "GPIO_DIR";
    case 79:  return "GPIO_READ";
    case 80:  return "GPIO_WRITE";
    case 97:  return "IMU_REPORT";
    case 98:  return "THRML_REPORT";
    case 114: return "CARD_SLV_RDR";
    case 115: return "CARD_MST_RDR";
    case 150: return "SPI";
    case 160: return "SETHOST";
    case 167: return "PERIPH_MODE";
    case 168: return "DAC_WAVE";
    default:  return "BEACON/CUSTOM";
    }
}

size_t omni_udp_format_hexdump(const uint8_t *data, size_t len,
                               char *out_buf, size_t out_cap,
                               size_t max_bytes)
{
    if (!out_buf || out_cap == 0) return 0;
    out_buf[0] = '\0';
    if (!data || len == 0) return 0;

    size_t limit = (max_bytes > 0 && max_bytes < len) ? max_bytes : len;
    size_t pos   = 0;

    for (size_t off = 0; off < limit; off += 16U) {
        if (pos + 80U >= out_cap) break;

        pos += (size_t)snprintf(out_buf + pos, out_cap - pos, "%04lX  ", (unsigned long)off);
        for (size_t i = 0; i < 16U; i++) {
            if (off + i < limit) {
                pos += (size_t)snprintf(out_buf + pos, out_cap - pos, "%02X ", (unsigned)data[off + i]);
            } else {
                pos += (size_t)snprintf(out_buf + pos, out_cap - pos, "   ");
            }
            if (i == 7U) {
                pos += (size_t)snprintf(out_buf + pos, out_cap - pos, " ");
            }
        }
        pos += (size_t)snprintf(out_buf + pos, out_cap - pos, " |");
        for (size_t i = 0; i < 16U && (off + i) < limit; i++) {
            unsigned char c = data[off + i];
            out_buf[pos++] = (c >= 0x20U && c <= 0x7EU) ? (char)c : '.';
        }
        pos += (size_t)snprintf(out_buf + pos, out_cap - pos, "|\n");
    }

    if (limit < len && pos + 64U < out_cap) {
        pos += (size_t)snprintf(out_buf + pos, out_cap - pos,
                                "... (%lu more bytes truncated)\n", (unsigned long)(len - limit));
    }
    return pos;
}

size_t omni_udp_list_interfaces(omni_udp_iface_t *out_ifaces, size_t max_ifaces)
{
    if (!out_ifaces || max_ifaces == 0) return 0;
    size_t count = 0;

#if defined(_WIN32) || defined(WIN32)
    /* Keep zero extra Windows DLL dependencies (no iphlpapi required): expose loopback */
    snprintf(out_ifaces[count].name, sizeof(out_ifaces[count].name), "loopback");
    snprintf(out_ifaces[count].ip, sizeof(out_ifaces[count].ip), "127.0.0.1");
    snprintf(out_ifaces[count].broadcast, sizeof(out_ifaces[count].broadcast), "127.255.255.255");
    count++;
#else
    struct ifaddrs *ifaddr = NULL;
    if (getifaddrs(&ifaddr) == 0 && ifaddr) {
        for (struct ifaddrs *ifa = ifaddr; ifa && count < max_ifaces; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
            if (!(ifa->ifa_flags & IFF_UP)) continue;

            const struct sockaddr_in *sin = (const struct sockaddr_in *)ifa->ifa_addr;
            char ipbuf[OMNI_UDP_IP_STR_LEN] = {0};
            if (!inet_ntop(AF_INET, &sin->sin_addr, ipbuf, (socklen_t)sizeof(ipbuf))) continue;

            snprintf(out_ifaces[count].name, sizeof(out_ifaces[count].name), "%s",
                     ifa->ifa_name ? ifa->ifa_name : "if");
            snprintf(out_ifaces[count].ip, sizeof(out_ifaces[count].ip), "%s", ipbuf);

            if ((ifa->ifa_flags & IFF_BROADCAST) && ifa->ifa_broadaddr &&
                ifa->ifa_broadaddr->sa_family == AF_INET) {
                const struct sockaddr_in *bsin = (const struct sockaddr_in *)ifa->ifa_broadaddr;
                if (!inet_ntop(AF_INET, &bsin->sin_addr,
                               out_ifaces[count].broadcast,
                               (socklen_t)sizeof(out_ifaces[count].broadcast))) {
                    snprintf(out_ifaces[count].broadcast, sizeof(out_ifaces[count].broadcast),
                             "255.255.255.255");
                }
            } else {
                snprintf(out_ifaces[count].broadcast, sizeof(out_ifaces[count].broadcast),
                         "%s", ipbuf);
            }
            count++;
        }
        freeifaddrs(ifaddr);
    }
#endif

    return count;
}
