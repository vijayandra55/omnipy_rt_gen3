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

#include "ztransport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include <stdarg.h>

#if defined(_WIN32) || defined(WIN32)
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #include <windows.h>
  #ifdef _MSC_VER
    #pragma comment(lib, "ws2_32.lib")
  #endif
  typedef SOCKET omni_sock_t;
  #define OMNI_INVALID_SOCK INVALID_SOCKET
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <unistd.h>
  #include <fcntl.h>
  #include <errno.h>
  #include <poll.h>
  #include <time.h>
  #include <pthread.h>
  #include <termios.h>
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  #include <netdb.h>
  typedef int omni_sock_t;
  #define OMNI_INVALID_SOCK (-1)
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#define RX_RING_CAP 8192U

struct omni_device {
    omni_proto_t proto;
    omni_sock_t  sock;
#if defined(_WIN32) || defined(WIN32)
    HANDLE       serial_handle;
    CRITICAL_SECTION lock;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    pthread_mutex_t  lock;
#endif
    bool         connected;
    bool         is_udp;
    bool         is_serial;
    char         host[128];
    uint16_t     port;
    uint32_t     timeout_ms;
    int          retries;
    uint16_t     next_mid;
    char         last_err[256];

    struct sockaddr_in udp_peer;
    socklen_t          udp_peer_len;
    struct sockaddr_in udp_last_from;
    socklen_t          udp_last_from_len;
    bool               has_udp_from;

    uint8_t      rx_buf[RX_RING_CAP];
    size_t       rx_len;
};

/* ============================================================================
 * Platform Helpers (Time, Sleep, Lock, Error)
 * ============================================================================ */

static uint64_t monotonic_ms(void)
{
#if defined(_WIN32) || defined(WIN32)
    return (uint64_t)GetTickCount64();
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
#endif
}

uint64_t omni_monotonic_ms(void)
{
    return monotonic_ms();
}

void omni_sleep_ms(uint32_t ms)
{
#if defined(_WIN32) || defined(WIN32)
    Sleep(ms);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    struct timespec ts;
    ts.tv_sec  = (time_t)(ms / 1000U);
    ts.tv_nsec = (long)((ms % 1000U) * 1000000UL);
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {}
#endif
}

static void dev_lock(omni_device_t *dev)
{
#if defined(_WIN32) || defined(WIN32)
    EnterCriticalSection(&dev->lock);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    pthread_mutex_lock(&dev->lock);
#endif
}

static void dev_unlock(omni_device_t *dev)
{
#if defined(_WIN32) || defined(WIN32)
    LeaveCriticalSection(&dev->lock);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    pthread_mutex_unlock(&dev->lock);
#endif
}

static void dev_set_error(omni_device_t *dev, const char *fmt, ...)
{
    if (!dev) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(dev->last_err, sizeof(dev->last_err), fmt, ap);
    va_end(ap);
}

static bool starts_with_ci(const char *s, const char *prefix)
{
    while (*prefix) {
        if (!*s || tolower((unsigned char)*s) != tolower((unsigned char)*prefix))
            return false;
        s++;
        prefix++;
    }
    return true;
}

/* ============================================================================
 * Z-Protocol CRC-16 and Framing
 * ============================================================================ */

uint16_t omni_zproto_crc16(const uint8_t *body, size_t len)
{
    uint16_t crc = OMNI_Z_CRC_SEED;
    for (size_t i = 0; i < len; i++) {
        crc = (uint16_t)((crc + body[i]) & 0xFFFFU);
    }
    return crc;
}

static size_t build_z_packet(uint8_t *out, size_t out_cap,
                             uint16_t cmd, uint16_t mid,
                             const uint8_t *payload, uint16_t payload_len,
                             bool is_tcp, bool is_zlayer)
{
    uint16_t body_len  = (uint16_t)(8U + payload_len);
    uint16_t total_len = (uint16_t)(8U + body_len);
    if (total_len > out_cap) return 0;

    /* Inner body prefix (8 bytes, little-endian) */
    out[8]  = (uint8_t)(cmd & 0xFFU);
    out[9]  = (uint8_t)((cmd >> 8) & 0xFFU);

    uint16_t icomm = OMNI_ICOMM_UNICAST;
    if (is_zlayer) icomm |= OMNI_ICOMM_ZLAYER;
    if (is_tcp)    icomm |= OMNI_ICOMM_TCP;

    out[10] = (uint8_t)(icomm & 0xFFU);
    out[11] = (uint8_t)((icomm >> 8) & 0xFFU);
    out[12] = (uint8_t)(payload_len & 0xFFU);
    out[13] = (uint8_t)((payload_len >> 8) & 0xFFU);
    out[14] = 0;
    out[15] = 0;

    if (payload && payload_len > 0) {
        memcpy(out + 16, payload, payload_len);
    }

    uint16_t crc = omni_zproto_crc16(out + 8, body_len);

    /* Outer Z-Layer header (8 bytes, big-endian) */
    out[0] = OMNI_Z_HEADER_BYTE;
    out[1] = OMNI_Z_PKT_NORMAL;
    out[2] = (uint8_t)((mid >> 8) & 0xFFU);
    out[3] = (uint8_t)(mid & 0xFFU);
    out[4] = (uint8_t)((crc >> 8) & 0xFFU);
    out[5] = (uint8_t)(crc & 0xFFU);
    out[6] = (uint8_t)((total_len >> 8) & 0xFFU);
    out[7] = (uint8_t)(total_len & 0xFFU);

    return total_len;
}

static bool send_raw(omni_device_t *dev, const uint8_t *data, size_t len)
{
    if (!dev || !dev->connected) return false;

#if defined(_WIN32) || defined(WIN32)
    if (dev->is_serial) {
        DWORD wr = 0;
        return WriteFile(dev->serial_handle, data, (DWORD)len, &wr, NULL) && wr == (DWORD)len;
    }
    if (dev->is_udp) {
        int n = sendto(dev->sock, (const char *)data, (int)len, 0,
                       (const struct sockaddr *)&dev->udp_peer, (int)dev->udp_peer_len);
        return (n == (int)len);
    }
    size_t sent = 0;
    while (sent < len) {
        int n = send(dev->sock, (const char *)(data + sent), (int)(len - sent), 0);
        if (n > 0) sent += (size_t)n;
        else if (WSAGetLastError() == WSAEWOULDBLOCK) Sleep(1);
        else { dev_set_error(dev, "TCP send failed (WSA %d)", WSAGetLastError()); return false; }
    }
    return true;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    if (dev->is_udp) {
        ssize_t n = sendto(dev->sock, data, len, 0,
                           (const struct sockaddr *)&dev->udp_peer, dev->udp_peer_len);
        if (n != (ssize_t)len) {
            dev_set_error(dev, "UDP sendto failed: %s", strerror(errno));
            return false;
        }
        return true;
    }

    size_t sent = 0;
    uint64_t deadline = monotonic_ms() + 2000ULL;
    while (sent < len) {
        ssize_t n = dev->is_serial ? write(dev->sock, data + sent, len - sent)
                                   : send(dev->sock, data + sent, len - sent, MSG_NOSIGNAL);
        if (n > 0) {
            sent += (size_t)n;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            if (monotonic_ms() >= deadline) {
                dev_set_error(dev, "Write timeout");
                return false;
            }
            struct pollfd pfd;
            pfd.fd = dev->sock;
            pfd.events = POLLOUT;
            pfd.revents = 0;
            poll(&pfd, 1, 20);
        } else {
            dev_set_error(dev, "Send failed: %s", strerror(errno));
            return false;
        }
    }
    return true;
#endif
}

static bool send_ack(omni_device_t *dev, uint16_t mid, uint16_t crc, uint16_t pkt_len)
{
    uint8_t ack[8];
    ack[0] = OMNI_Z_HEADER_BYTE;
    ack[1] = OMNI_Z_PKT_ACK;
    ack[2] = (uint8_t)((mid >> 8) & 0xFFU);
    ack[3] = (uint8_t)(mid & 0xFFU);
    ack[4] = (uint8_t)((crc >> 8) & 0xFFU);
    ack[5] = (uint8_t)(crc & 0xFFU);
    ack[6] = (uint8_t)((pkt_len >> 8) & 0xFFU);
    ack[7] = (uint8_t)(pkt_len & 0xFFU);
    if (dev->is_udp && dev->has_udp_from) {
#if defined(_WIN32) || defined(WIN32)
        int n = sendto(dev->sock, (const char *)ack, (int)sizeof(ack), 0,
                       (const struct sockaddr *)&dev->udp_last_from, (int)dev->udp_last_from_len);
        return (n == (int)sizeof(ack));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        ssize_t n = sendto(dev->sock, ack, sizeof(ack), 0,
                           (const struct sockaddr *)&dev->udp_last_from, dev->udp_last_from_len);
        return (n == (ssize_t)sizeof(ack));
#endif
    }
    return send_raw(dev, ack, sizeof(ack));
}

static int recv_raw(omni_device_t *dev, uint8_t *buf, size_t cap, uint32_t timeout_ms)
{
    if (!dev || !dev->connected) return -1;

#if defined(_WIN32) || defined(WIN32)
    if (dev->is_serial) {
        uint64_t deadline = monotonic_ms() + timeout_ms;
        for (;;) {
            DWORD errs = 0;
            COMSTAT st;
            memset(&st, 0, sizeof(st));
            if (!ClearCommError(dev->serial_handle, &errs, &st)) return -1;
            if (st.cbInQue > 0) {
                DWORD want = (st.cbInQue < (DWORD)cap) ? st.cbInQue : (DWORD)cap;
                DWORD rd = 0;
                if (!ReadFile(dev->serial_handle, buf, want, &rd, NULL)) return -1;
                return (int)rd;
            }
            if (timeout_ms == 0 || monotonic_ms() >= deadline) return 0;
            Sleep(1);
        }
    }
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(dev->sock, &rfds);
    struct timeval tv;
    tv.tv_sec  = (long)(timeout_ms / 1000U);
    tv.tv_usec = (long)((timeout_ms % 1000U) * 1000U);
    int sr = select(0, &rfds, NULL, NULL, &tv);
    if (sr <= 0) return sr;
    if (dev->is_udp) {
        struct sockaddr_in from;
        int flen = (int)sizeof(from);
        int n = recvfrom(dev->sock, (char *)buf, (int)cap, 0, (struct sockaddr *)&from, &flen);
        if (n > 0) {
            dev->udp_last_from     = from;
            dev->udp_last_from_len = (socklen_t)flen;
            dev->has_udp_from      = true;
            return n;
        }
        return 0;
    } else {
        int n = recv(dev->sock, (char *)buf, (int)cap, 0);
        if (n == 0) return -1;
        if (n < 0) return (WSAGetLastError() == WSAEWOULDBLOCK) ? 0 : -1;
        return n;
    }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    struct pollfd pfd;
    pfd.fd = dev->sock;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int pr = poll(&pfd, 1, (int)timeout_ms);
    if (pr < 0) {
        if (errno == EINTR) return 0;
        dev_set_error(dev, "poll() failed: %s", strerror(errno));
        return -1;
    }
    if (pr == 0) return 0;

    if (dev->is_udp) {
        struct sockaddr_in from;
        socklen_t flen = sizeof(from);
        ssize_t n = recvfrom(dev->sock, buf, cap, 0, (struct sockaddr *)&from, &flen);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
            return -1;
        }
        if (n > 0) {
            dev->udp_last_from     = from;
            dev->udp_last_from_len = flen;
            dev->has_udp_from      = true;
        }
        return (int)n;
    } else if (dev->is_serial) {
        ssize_t n = read(dev->sock, buf, cap);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
            return -1;
        }
        return (int)n;
    } else {
        ssize_t n = recv(dev->sock, buf, cap, 0);
        if (n == 0) {
            dev_set_error(dev, "TCP peer closed connection");
            return -1;
        }
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return 0;
            dev_set_error(dev, "TCP recv failed: %s", strerror(errno));
            return -1;
        }
        return (int)n;
    }
#endif
}

static void drain_rx(omni_device_t *dev)
{
    uint8_t tmp[512];
    dev->rx_len = 0;
    for (int i = 0; i < 16; i++) {
        int n = recv_raw(dev, tmp, sizeof(tmp), 0);
        if (n <= 0) break;
    }
}

/* ============================================================================
 * Socket / Serial Openers
 * ============================================================================ */

static bool resolve_ipv4(const char *host, uint16_t port, struct sockaddr_in *out)
{
    memset(out, 0, sizeof(*out));
    out->sin_family = AF_INET;
    out->sin_port   = htons(port);
    if (inet_pton(AF_INET, host, &out->sin_addr) == 1) {
        return true;
    }
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) {
        return false;
    }
    out->sin_addr = ((struct sockaddr_in *)res->ai_addr)->sin_addr;
    freeaddrinfo(res);
    return true;
}

static bool open_udp(omni_device_t *dev, const char *host, uint16_t port)
{
    if (!resolve_ipv4(host, port, &dev->udp_peer)) {
        dev_set_error(dev, "Failed to resolve UDP host '%s'", host);
        return false;
    }
    dev->udp_peer_len = sizeof(dev->udp_peer);

    omni_sock_t s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == OMNI_INVALID_SOCK) {
        dev_set_error(dev, "UDP socket() failed");
        return false;
    }
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in local;
    memset(&local, 0, sizeof(local));
    local.sin_family      = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    local.sin_port        = 0;
    bind(s, (struct sockaddr *)&local, sizeof(local));

#if defined(_WIN32) || defined(WIN32)
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    int fl = fcntl(s, F_GETFL, 0);
    if (fl >= 0) fcntl(s, F_SETFL, fl | O_NONBLOCK);
#endif

    dev->sock      = s;
    dev->is_udp    = true;
    dev->is_serial = false;
    dev->connected = true;
    return true;
}

static bool open_tcp(omni_device_t *dev, const char *host, uint16_t port, uint32_t timeout_ms)
{
    struct sockaddr_in saddr;
    if (!resolve_ipv4(host, port, &saddr)) {
        dev_set_error(dev, "Failed to resolve TCP host '%s'", host);
        return false;
    }

    omni_sock_t s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == OMNI_INVALID_SOCK) {
        dev_set_error(dev, "TCP socket() failed");
        return false;
    }

#if defined(_WIN32) || defined(WIN32)
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    int rc = connect(s, (struct sockaddr *)&saddr, sizeof(saddr));
    if (rc == SOCKET_ERROR) {
        int err = WSAGetLastError();
        if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS) {
            closesocket(s);
            dev_set_error(dev, "TCP connect failed (WSA %d)", err);
            return false;
        }
        fd_set wfds, efds;
        FD_ZERO(&wfds); FD_ZERO(&efds);
        FD_SET(s, &wfds); FD_SET(s, &efds);
        struct timeval tv = { (long)(timeout_ms / 1000U), (long)((timeout_ms % 1000U) * 1000U) };
        int sr = select(0, NULL, &wfds, &efds, &tv);
        if (sr <= 0 || FD_ISSET(s, &efds)) {
            closesocket(s);
            dev_set_error(dev, "TCP connect timeout/refused to %s:%u", host, (unsigned)port);
            return false;
        }
        int so_err = 0, slen = (int)sizeof(so_err);
        if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char *)&so_err, &slen) != 0 || so_err != 0) {
            closesocket(s);
            dev_set_error(dev, "TCP connect error (%d)", so_err);
            return false;
        }
    }
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    int fl = fcntl(s, F_GETFL, 0);
    if (fl >= 0) fcntl(s, F_SETFL, fl | O_NONBLOCK);

    int rc = connect(s, (struct sockaddr *)&saddr, sizeof(saddr));
    if (rc < 0 && errno != EINPROGRESS) {
        dev_set_error(dev, "TCP connect failed to %s:%u: %s", host, (unsigned)port, strerror(errno));
        close(s);
        return false;
    }
    if (rc < 0) {
        struct pollfd pfd = { s, POLLOUT, 0 };
        int pr = poll(&pfd, 1, (int)timeout_ms);
        if (pr <= 0) {
            dev_set_error(dev, "TCP connect timed out to %s:%u", host, (unsigned)port);
            close(s);
            return false;
        }
        int so_err = 0;
        socklen_t slen = sizeof(so_err);
        getsockopt(s, SOL_SOCKET, SO_ERROR, &so_err, &slen);
        if (so_err != 0) {
            dev_set_error(dev, "TCP connect error to %s:%u: %s", host, (unsigned)port, strerror(so_err));
            close(s);
            return false;
        }
    }
    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#endif

    dev->sock      = s;
    dev->is_udp    = false;
    dev->is_serial = false;
    dev->connected = true;
    return true;
}

#if !defined(_WIN32) && !defined(WIN32)
static speed_t baud_to_termios(uint32_t baud)
{
    switch (baud) {
    case 9600:   return B9600;
    case 19200:  return B19200;
    case 38400:  return B38400;
    case 57600:  return B57600;
    case 115200: return B115200;
    case 230400: return B230400;
    case 460800: return B460800;
    case 921600: return B921600;
    default:     return B115200;
    }
}
#endif

static bool open_serial(omni_device_t *dev, const char *path, uint32_t baud)
{
#if defined(_WIN32) || defined(WIN32)
    char win_path[256];
    if (strncmp(path, "\\\\.\\", 4) == 0)
        snprintf(win_path, sizeof(win_path), "%s", path);
    else
        snprintf(win_path, sizeof(win_path), "\\\\.\\%s", path);
    HANDLE h = CreateFileA(win_path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        dev_set_error(dev, "Failed to open serial port %s", path);
        return false;
    }
    SetupComm(h, 4096, 4096);
    DCB dcb;
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    GetCommState(h, &dcb);
    dcb.BaudRate = baud;
    dcb.ByteSize = 8;
    dcb.Parity   = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary  = TRUE;
    SetCommState(h, &dcb);
    COMMTIMEOUTS to = { MAXDWORD, 0, 0, 0, 500 };
    SetCommTimeouts(h, &to);
    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    dev->serial_handle = h;
    dev->is_serial = true;
    dev->is_udp    = false;
    dev->connected = true;
    omni_sleep_ms(60);
    DWORD wr = 0;
    WriteFile(h, "u\r\n", 3, &wr, NULL);
    omni_sleep_ms(60);
    drain_rx(dev);
    return true;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    int fd = open(path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        dev_set_error(dev, "Failed to open serial port %s: %s", path, strerror(errno));
        return false;
    }
    struct termios tio;
    if (tcgetattr(fd, &tio) == 0) {
        cfmakeraw(&tio);
        speed_t spd = baud_to_termios(baud);
        cfsetispeed(&tio, spd);
        cfsetospeed(&tio, spd);
        tio.c_cflag |= (CLOCAL | CREAD);
        tio.c_cc[VMIN]  = 0;
        tio.c_cc[VTIME] = 0;
        tcsetattr(fd, TCSANOW, &tio);
    }
    dev->sock      = fd;
    dev->is_serial = true;
    dev->is_udp    = false;
    dev->connected = true;
    omni_sleep_ms(60);
    drain_rx(dev);
    ssize_t wr = write(fd, "u\r\n", 3);
    (void)wr;
    omni_sleep_ms(60);
    drain_rx(dev);
    return true;
#endif
}

/* ============================================================================
 * Public Connection API
 * ============================================================================ */

static omni_device_t *alloc_device(void)
{
#if defined(_WIN32) || defined(WIN32)
    static bool s_wsa_init = false;
    if (!s_wsa_init) {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        s_wsa_init = true;
    }
#endif
    omni_device_t *dev = (omni_device_t *)calloc(1, sizeof(omni_device_t));
    if (!dev) return NULL;
    dev->sock       = OMNI_INVALID_SOCK;
#if defined(_WIN32) || defined(WIN32)
    dev->serial_handle = INVALID_HANDLE_VALUE;
    InitializeCriticalSection(&dev->lock);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&dev->lock, &attr);
    pthread_mutexattr_destroy(&attr);
#endif
    dev->proto      = OMNI_PROTO_Z_UDP;
    dev->port       = OMNI_Z_DEFAULT_PORT;
    dev->timeout_ms = 2000U;
    dev->retries    = 3;
    dev->next_mid   = 100U;
    return dev;
}

omni_device_t *omni_connect_udp(const char *host, uint16_t port)
{
    if (!host || !host[0]) return NULL;
    omni_device_t *dev = alloc_device();
    if (!dev) return NULL;
    dev->proto = OMNI_PROTO_Z_UDP;
    snprintf(dev->host, sizeof(dev->host), "%s", host);
    dev->port = (port > 0) ? port : OMNI_Z_DEFAULT_PORT;
    if (!open_udp(dev, dev->host, dev->port)) {
        omni_disconnect(dev);
        return NULL;
    }
    return dev;
}

omni_device_t *omni_connect_tcp(const char *host, uint16_t port)
{
    if (!host || !host[0]) return NULL;
    omni_device_t *dev = alloc_device();
    if (!dev) return NULL;
    dev->proto = OMNI_PROTO_Z_TCP;
    snprintf(dev->host, sizeof(dev->host), "%s", host);
    dev->port = (port > 0) ? port : OMNI_Z_DEFAULT_PORT;
    if (!open_tcp(dev, dev->host, dev->port, 4000U)) {
        omni_disconnect(dev);
        return NULL;
    }
    return dev;
}

omni_device_t *omni_connect(const char *target_uri)
{
    if (!target_uri || !target_uri[0]) return NULL;
    omni_device_t *dev = alloc_device();
    if (!dev) return NULL;

    const char *p = target_uri;
    omni_proto_t proto = OMNI_PROTO_Z_UDP; /* default for Wi-Fi standard firmware */

    if (starts_with_ci(p, "zudp://"))      { proto = OMNI_PROTO_Z_UDP; p += 7; }
    else if (starts_with_ci(p, "ztcp://")) { proto = OMNI_PROTO_Z_TCP; p += 7; }
    else if (starts_with_ci(p, "udp://"))  { proto = OMNI_PROTO_UDP;   p += 6; }
    else if (starts_with_ci(p, "tcp://"))  { proto = OMNI_PROTO_TCP;   p += 6; }
    else if (starts_with_ci(p, "uart://")) { proto = OMNI_PROTO_UART;  p += 7; }
    else if (starts_with_ci(p, "serial://")) { proto = OMNI_PROTO_UART; p += 9; }

    bool is_serial = (proto == OMNI_PROTO_UART) ||
                     starts_with_ci(p, "/dev/") ||
                     starts_with_ci(p, "COM") ||
                     starts_with_ci(p, "\\\\.\\COM");

    if (is_serial) {
        char path[128];
        uint32_t baud = 115200U;
        snprintf(path, sizeof(path), "%s", p);
        char *colon = strrchr(path, ':');
        if (colon && colon > path + 1) {
            bool digits = true;
            for (const char *c = colon + 1; *c; c++) {
                if (!isdigit((unsigned char)*c)) { digits = false; break; }
            }
            if (digits && colon[1] != '\0') {
                baud = (uint32_t)strtoul(colon + 1, NULL, 10);
                *colon = '\0';
            }
        }
        dev->proto = OMNI_PROTO_UART;
        snprintf(dev->host, sizeof(dev->host), "%s", path);
        if (!open_serial(dev, path, baud)) {
            omni_disconnect(dev);
            return NULL;
        }
        return dev;
    }

    char host[128];
    uint16_t port = OMNI_Z_DEFAULT_PORT;
    snprintf(host, sizeof(host), "%s", p);
    char *colon = strrchr(host, ':');
    if (colon) {
        int parsed = atoi(colon + 1);
        if (parsed > 0 && parsed <= 65535) port = (uint16_t)parsed;
        *colon = '\0';
    }

    dev->proto = proto;
    snprintf(dev->host, sizeof(dev->host), "%s", host);
    dev->port = port;

    bool ok = (proto == OMNI_PROTO_Z_UDP || proto == OMNI_PROTO_UDP)
              ? open_udp(dev, host, port)
              : open_tcp(dev, host, port, 4000U);
    if (!ok) {
        omni_disconnect(dev);
        return NULL;
    }
    return dev;
}

void omni_disconnect(omni_device_t *dev)
{
    if (!dev) return;
    dev_lock(dev);
    if (dev->sock != OMNI_INVALID_SOCK) {
#if defined(_WIN32) || defined(WIN32)
        closesocket(dev->sock);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        close(dev->sock);
#endif
        dev->sock = OMNI_INVALID_SOCK;
    }
#if defined(_WIN32) || defined(WIN32)
    if (dev->serial_handle != INVALID_HANDLE_VALUE) {
        CloseHandle(dev->serial_handle);
        dev->serial_handle = INVALID_HANDLE_VALUE;
    }
#endif
    dev->connected = false;
    dev_unlock(dev);

#if defined(_WIN32) || defined(WIN32)
    DeleteCriticalSection(&dev->lock);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    pthread_mutex_destroy(&dev->lock);
#endif
    free(dev);
}

bool omni_is_connected(const omni_device_t *dev)
{
    return dev ? dev->connected : false;
}

omni_proto_t omni_get_protocol(const omni_device_t *dev)
{
    return dev ? dev->proto : OMNI_PROTO_Z_UDP;
}

void omni_set_timeout_ms(omni_device_t *dev, uint32_t timeout_ms)
{
    if (!dev) return;
    dev_lock(dev);
    dev->timeout_ms = (timeout_ms > 0) ? timeout_ms : 2000U;
    dev_unlock(dev);
}

uint32_t omni_get_timeout_ms(const omni_device_t *dev)
{
    return dev ? dev->timeout_ms : 0;
}

void omni_set_retries(omni_device_t *dev, int retries)
{
    if (!dev) return;
    dev_lock(dev);
    dev->retries = (retries >= 1 && retries <= 10) ? retries : 3;
    dev_unlock(dev);
}

const char *omni_last_error(const omni_device_t *dev)
{
    return dev ? dev->last_err : "NULL device handle";
}

const char *omni_status_str(omni_status_t status)
{
    switch (status) {
    case OMNI_OK:                return "OK";
    case OMNI_ERR_INVALID_ARG:   return "Invalid argument";
    case OMNI_ERR_NOT_CONNECTED: return "Not connected";
    case OMNI_ERR_CONNECT:       return "Connection failed";
    case OMNI_ERR_IO:            return "Transport I/O error";
    case OMNI_ERR_TIMEOUT:       return "Timeout waiting for board response";
    case OMNI_ERR_PROTOCOL:      return "Protocol/framing error";
    case OMNI_ERR_NACK:          return "Bus NACK (device did not acknowledge)";
    case OMNI_ERR_BUSY:          return "Peripheral busy";
    case OMNI_ERR_HW:            return "Hardware error";
    case OMNI_ERR_PYTHON_ACTIVE: return "MicroPython script actively owns peripherals";
    case OMNI_ERR_MODE_MISMATCH: return "Peripheral owned by another board mode";
    case OMNI_ERR_UNSUPPORTED:   return "Operation unsupported";
    default:                     return "Unknown error";
    }
}

/* ============================================================================
 * Core Z-Protocol Request / Response Engine
 * ============================================================================ */

omni_status_t omni_zproto_transact(omni_device_t *dev,
                                   uint16_t cmd,
                                   const void *req_payload, size_t req_len,
                                   uint16_t expected_cmd,
                                   void *resp_buf, size_t resp_cap, uint16_t *out_resp_len,
                                   uint32_t timeout_override_ms)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    if (out_resp_len) *out_resp_len = 0;
    if (req_len > OMNI_Z_MAX_PAYLOAD) {
        dev_set_error(dev, "Payload %zu exceeds Z-Protocol max (%u)", req_len, OMNI_Z_MAX_PAYLOAD);
        return OMNI_ERR_INVALID_ARG;
    }

    dev_lock(dev);
    if (!dev->connected) {
        dev_set_error(dev, "Device not connected");
        dev_unlock(dev);
        return OMNI_ERR_NOT_CONNECTED;
    }

    bool is_tcp    = (dev->proto == OMNI_PROTO_Z_TCP || dev->proto == OMNI_PROTO_TCP);
    bool is_zlayer = (dev->proto == OMNI_PROTO_Z_TCP || dev->proto == OMNI_PROTO_Z_UDP ||
                      dev->proto == OMNI_PROTO_UART);

    uint32_t timeout = (timeout_override_ms > 0U) ? timeout_override_ms : dev->timeout_ms;
    int max_tries    = is_tcp ? 1 : ((dev->retries > 0) ? dev->retries : 3);

    uint8_t tx_pkt[16U + OMNI_Z_MAX_PAYLOAD];

    for (int attempt = 0; attempt < max_tries; attempt++) {
        uint16_t mid = dev->next_mid++;
        if (dev->next_mid == 0 || dev->next_mid > 0x7FFFU) dev->next_mid = 1;

        size_t tx_len = build_z_packet(tx_pkt, sizeof(tx_pkt), cmd, mid,
                                       (const uint8_t *)req_payload, (uint16_t)req_len,
                                       is_tcp, is_zlayer);
        if (tx_len == 0) {
            dev_set_error(dev, "Failed to frame Z-Protocol packet");
            dev_unlock(dev);
            return OMNI_ERR_PROTOCOL;
        }

        if (dev->is_udp) {
            drain_rx(dev);
        }

        if (!send_raw(dev, tx_pkt, tx_len)) {
            dev_unlock(dev);
            return OMNI_ERR_IO;
        }

        uint64_t deadline = monotonic_ms() + (uint64_t)timeout;
        while (monotonic_ms() < deadline) {
            uint64_t now = monotonic_ms();
            uint32_t rem = (now < deadline) ? (uint32_t)(deadline - now) : 0U;
            if (rem > 100U) rem = 100U;

            uint8_t chunk[2048];
            int n = recv_raw(dev, chunk, sizeof(chunk), rem);
            if (n < 0) {
                dev->connected = false;
                dev_unlock(dev);
                return OMNI_ERR_IO;
            }
            if (n > 0) {
                if (dev->rx_len + (size_t)n > RX_RING_CAP) {
                    dev->rx_len = 0; /* resync on overflow */
                }
                size_t to_copy = ((size_t)n <= (RX_RING_CAP - dev->rx_len))
                                 ? (size_t)n : (RX_RING_CAP - dev->rx_len);
                memcpy(dev->rx_buf + dev->rx_len, chunk, to_copy);
                dev->rx_len += to_copy;
            }

            /* Parse all complete frames currently in dev->rx_buf */
            while (dev->rx_len >= 8U) {
                /* Resync to 0x55 header byte */
                size_t hdr_pos = 0;
                while (hdr_pos < dev->rx_len && dev->rx_buf[hdr_pos] != OMNI_Z_HEADER_BYTE) {
                    hdr_pos++;
                }
                if (hdr_pos > 0) {
                    memmove(dev->rx_buf, dev->rx_buf + hdr_pos, dev->rx_len - hdr_pos);
                    dev->rx_len -= hdr_pos;
                }
                if (dev->rx_len < 8U) break;

                uint8_t  ptype   = dev->rx_buf[1];
                uint16_t rx_mid  = (uint16_t)(((uint16_t)dev->rx_buf[2] << 8) | dev->rx_buf[3]);
                uint16_t rx_crc  = (uint16_t)(((uint16_t)dev->rx_buf[4] << 8) | dev->rx_buf[5]);
                uint16_t rx_plen = (uint16_t)(((uint16_t)dev->rx_buf[6] << 8) | dev->rx_buf[7]);

                if (ptype == OMNI_Z_PKT_ACK) {
                    memmove(dev->rx_buf, dev->rx_buf + 8U, dev->rx_len - 8U);
                    dev->rx_len -= 8U;
                    continue;
                }

                if (ptype != OMNI_Z_PKT_NORMAL || rx_plen < 16U || rx_plen > 4096U) {
                    /* False sync byte — advance by 1 and resync */
                    memmove(dev->rx_buf, dev->rx_buf + 1U, dev->rx_len - 1U);
                    dev->rx_len -= 1U;
                    continue;
                }

                if (dev->rx_len < (size_t)rx_plen) {
                    break; /* Wait for more bytes */
                }

                const uint8_t *body = dev->rx_buf + 8U;
                size_t body_len = (size_t)rx_plen - 8U;
                uint16_t calc_crc = omni_zproto_crc16(body, body_len);

                if (calc_crc != rx_crc) {
                    /* Corrupt frame or false sync — skip 1 byte */
                    memmove(dev->rx_buf, dev->rx_buf + 1U, dev->rx_len - 1U);
                    dev->rx_len -= 1U;
                    continue;
                }

                uint16_t rx_cmd  = (uint16_t)((uint16_t)body[0] | ((uint16_t)body[1] << 8));
                uint16_t rx_used = (uint16_t)((uint16_t)body[4] | ((uint16_t)body[5] << 8));
                size_t avail_pay = body_len - 8U;
                if (rx_used > avail_pay) rx_used = (uint16_t)avail_pay;

                /* Acknowledge valid Z-Layer response packet (skip on reliable USB-CDC stream) */
                if (is_zlayer && !dev->is_serial) {
                    send_ack(dev, rx_mid, rx_crc, rx_plen);
                }

                bool matched = (rx_cmd == expected_cmd);
                if (matched && resp_buf && resp_cap > 0 && rx_used > 0) {
                    size_t cpy = (rx_used <= resp_cap) ? rx_used : resp_cap;
                    memcpy(resp_buf, body + 8U, cpy);
                }
                if (matched && out_resp_len) {
                    *out_resp_len = rx_used;
                }

                /* Consume frame */
                memmove(dev->rx_buf, dev->rx_buf + rx_plen, dev->rx_len - rx_plen);
                dev->rx_len -= rx_plen;

                if (matched) {
                    dev->last_err[0] = '\0';
                    dev_unlock(dev);
                    return OMNI_OK;
                }
            }
        }
    }

    dev_set_error(dev, "Timeout waiting for response to Z-Protocol cmd=%u", (unsigned)cmd);
    dev_unlock(dev);
    return OMNI_ERR_TIMEOUT;
}

/* ============================================================================
 * Board Info, Mode Control, LED, Buzzer & FLIR Frame Pull
 * ============================================================================ */

omni_status_t omni_get_version(omni_device_t *dev, char *out_buf, size_t buf_size)
{
    if (!dev || !out_buf || buf_size == 0) return OMNI_ERR_INVALID_ARG;
    omni_wire_version_t resp;
    memset(&resp, 0, sizeof(resp));
    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_VERSION, NULL, 0,
                                            OMNI_CMD_VERSION, &resp, sizeof(resp), &rlen, 2000U);
    if (st != OMNI_OK) return st;
    resp.full_string[sizeof(resp.full_string) - 1] = '\0';
    snprintf(out_buf, buf_size, "%s", resp.full_string);
    return OMNI_OK;
}

omni_status_t omni_set_board_mode(omni_device_t *dev, omni_board_mode_t mode)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    omni_wire_mode_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op        = 1U;    /* WENP_MODE_OP_SET */
    req.periph_id = 0xFFU; /* OMNIPI_PERIPH_ALL */
    req.mode      = (uint8_t)mode;
    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_PERIPH_MODE,
                                            &req, offsetof(omni_wire_mode_t, data),
                                            OMNI_CMD_PERIPH_MODE,
                                            &resp, sizeof(resp), &rlen, 2000U);
    if (st != OMNI_OK) return st;
    if (resp.status == -10) return OMNI_ERR_PYTHON_ACTIVE;
    if (resp.status == -11) return OMNI_ERR_MODE_MISMATCH;
    return (resp.status == 0) ? OMNI_OK : OMNI_ERR_HW;
}

omni_status_t omni_get_board_mode(omni_device_t *dev, omni_board_mode_t *out_mode)
{
    if (!dev || !out_mode) return OMNI_ERR_INVALID_ARG;
    omni_wire_mode_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op        = 0U;    /* WENP_MODE_OP_GET */
    req.periph_id = 0xFFU; /* OMNIPI_PERIPH_ALL */
    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_PERIPH_MODE,
                                            &req, offsetof(omni_wire_mode_t, data),
                                            OMNI_CMD_PERIPH_MODE,
                                            &resp, sizeof(resp), &rlen, 2000U);
    if (st != OMNI_OK) return st;
    if (resp.status != 0) return OMNI_ERR_HW;
    *out_mode = (omni_board_mode_t)resp.mode;
    return OMNI_OK;
}

omni_status_t omni_led_set(omni_device_t *dev, uint8_t led_index, uint8_t state, uint8_t *out_state)
{
    if (!dev || led_index > 5U || state > 3U) return OMNI_ERR_INVALID_ARG;
    omni_wire_iwled_t req = { led_index, state, 0, 0 };
    omni_wire_iwled_t resp;
    memset(&resp, 0, sizeof(resp));
    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_LED, &req, sizeof(req),
                                            OMNI_CMD_LED, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (resp.ledCtrl == OMNI_IWLED_ERR_MODE_TAG) return OMNI_ERR_MODE_MISMATCH;
    if (out_state) *out_state = resp.ledVal;
    return OMNI_OK;
}

omni_status_t omni_buzzer_set(omni_device_t *dev, uint8_t state)
{
    if (!dev || state > 2U) return OMNI_ERR_INVALID_ARG;
    omni_wire_iwled_t req = { 0, state, 0, 0 };
    omni_wire_iwled_t resp;
    memset(&resp, 0, sizeof(resp));
    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_BUZZER, &req, sizeof(req),
                                            OMNI_CMD_BUZZER, &resp, sizeof(resp), &rlen, 0);
    if (st != OMNI_OK) return st;
    if (resp.ledCtrl == OMNI_IWLED_ERR_MODE_TAG) return OMNI_ERR_MODE_MISMATCH;
    return OMNI_OK;
}

omni_status_t omni_buzzer_beep(omni_device_t *dev, uint16_t duration_ms)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    if (duration_ms < 10U) duration_ms = 10U;
    if (duration_ms > 10000U) duration_ms = 10000U;
    omni_wire_iwled_t req;
    memset(&req, 0, sizeof(req));
    req.ledVal  = (uint8_t)(duration_ms & 0xFFU);
    req.ledMode = (uint8_t)((duration_ms >> 8) & 0xFFU);
    omni_wire_iwled_t resp;
    memset(&resp, 0, sizeof(resp));
    uint16_t rlen = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_BUZZER, &req, sizeof(req),
                                            OMNI_CMD_BUZZER, &resp, sizeof(resp), &rlen,
                                            dev->timeout_ms + duration_ms);
    if (st != OMNI_OK) return st;
    if (resp.ledCtrl == OMNI_IWLED_ERR_MODE_TAG) return OMNI_ERR_MODE_MISMATCH;
    return OMNI_OK;
}

omni_status_t omni_flir_pull_frame(omni_device_t *dev,
                                   uint16_t out_pixels[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT],
                                   omni_flir_frame_meta_t *out_meta)
{
    if (!dev || !out_pixels) return OMNI_ERR_INVALID_ARG;

    uint8_t rx_chunk[32U + OMNI_FLIR_CHUNK_BYTES];
    for (uint8_t chunk = 0; chunk < OMNI_FLIR_NUM_CHUNKS; chunk++) {
        omni_wire_mode_t req;
        memset(&req, 0, sizeof(req));
        req.op        = 7U;    /* WENP_MODE_OP_FLIR_FRAME_CHUNK */
        req.periph_id = chunk; /* 0..9 */
        req.module_id = 1U;    /* OMNIPI_MOD_FLIR */
        req.flags     = (chunk == 0U) ? 1U : 0U; /* flags=1 triggers fresh local SPI3 capture */

        uint16_t rlen = 0;
        omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_PERIPH_MODE,
                                                &req, offsetof(omni_wire_mode_t, data),
                                                OMNI_CMD_PERIPH_MODE,
                                                rx_chunk, sizeof(rx_chunk), &rlen, 2500U);
        if (st != OMNI_OK) return st;
        if (rlen < 32U) return OMNI_ERR_PROTOCOL;

        const omni_wire_mode_t *hdr = (const omni_wire_mode_t *)rx_chunk;
        if (hdr->status == -10) return OMNI_ERR_PYTHON_ACTIVE;
        if (hdr->status == -11) return OMNI_ERR_MODE_MISMATCH;
        if (hdr->status == -3)  return OMNI_ERR_TIMEOUT;
        if (hdr->status != 0)   return OMNI_ERR_HW;

        if (rlen < 32U + OMNI_FLIR_CHUNK_BYTES) return OMNI_ERR_PROTOCOL;

        if (chunk == 0U && out_meta) {
            uint16_t fpa_dk = (uint16_t)((uint16_t)hdr->reserved[4] | ((uint16_t)hdr->reserved[5] << 8));
            out_meta->frame_seq    = hdr->period_ms;
            out_meta->source_mode  = hdr->mode;
            out_meta->lepton_gen   = hdr->reserved[0];
            out_meta->vospi_live   = hdr->reserved[1];
            out_meta->width        = hdr->reserved[2] ? hdr->reserved[2] : OMNI_FLIR_WIDTH;
            out_meta->height       = hdr->reserved[3] ? hdr->reserved[3] : OMNI_FLIR_HEIGHT;
            out_meta->fpa_temp_c   = (fpa_dk >= 20000U) ? ((float)fpa_dk * 0.01f - 273.15f) : (float)NAN;
            out_meta->timestamp_ms = hdr->timestamp;
        }

        const uint8_t *px_src = rx_chunk + 32U;
        uint16_t *px_dst = out_pixels + ((size_t)chunk * OMNI_FLIR_CHUNK_PIXELS);
        for (size_t i = 0; i < OMNI_FLIR_CHUNK_PIXELS; i++) {
            px_dst[i] = (uint16_t)((uint16_t)px_src[2U * i] | ((uint16_t)px_src[2U * i + 1U] << 8));
        }
    }
    return OMNI_OK;
}
