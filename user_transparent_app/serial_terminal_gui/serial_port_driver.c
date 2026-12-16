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
  #ifndef _DEFAULT_SOURCE
    #define _DEFAULT_SOURCE
  #endif
  #ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
  #endif
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "serial_port_driver.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) || defined(WIN32)
  #include <windows.h>
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <errno.h>
  #include <fcntl.h>
  #include <poll.h>
  #include <sys/file.h>
  #include <sys/ioctl.h>
  #include <termios.h>
  #include <unistd.h>
#endif

omni_term_port_cfg_t omni_term_default_cfg(omni_term_port_t port)
{
    omni_term_port_cfg_t cfg;
    cfg.port      = port;
    cfg.baud_rate = (port == OMNI_TERM_PORT_RS485_UART2) ? 115200U : 115200U;
    cfg.data_bits = 8U;
    cfg.stop_bits = 1U;
    cfg.parity    = OMNI_UART_PARITY_NONE;
    cfg.rts_mode  = (port == OMNI_TERM_PORT_LOCAL_SERIAL)
                        ? OMNI_RS485_RTS_ACTIVE_LOW
                        : OMNI_RS485_RTS_NONE;
    return cfg;
}

const char *omni_term_port_name(omni_term_port_t port)
{
    switch (port) {
    case OMNI_TERM_PORT_RS485_UART2:
        return "STM32 RS485 (USART2 / J2)";
    case OMNI_TERM_PORT_LOCAL_SERIAL:
        return "PC Serial / FTDI RS485";
    case OMNI_TERM_PORT_TTL_UART1:
    default:
        return "STM32 TTL UART1 (K3)";
    }
}

const char *omni_term_rts_mode_name(omni_rs485_rts_mode_t mode)
{
    switch (mode) {
    case OMNI_RS485_RTS_ACTIVE_LOW:  return "FTDI RS485 (RTS=0 TX)";
    case OMNI_RS485_RTS_ACTIVE_HIGH: return "RS485 (RTS=1 TX)";
    case OMNI_RS485_RTS_NONE:
    default:                         return "None / Auto";
    }
}

void omni_term_format_framing(const omni_term_port_cfg_t *cfg, char *out, size_t out_cap)
{
    if (!cfg || !out || out_cap == 0U) return;
    char p = 'N';
    if (cfg->parity == OMNI_UART_PARITY_EVEN) p = 'E';
    else if (cfg->parity == OMNI_UART_PARITY_ODD) p = 'O';
    snprintf(out, out_cap, "%u %u-%c-%u",
             (unsigned)cfg->baud_rate,
             (unsigned)cfg->data_bits,
             p,
             (unsigned)cfg->stop_bits);
}

/* ============================================================================
 * STM32F4 OmniPy Hardware Ports (USART1 TTL UART & USART2 Half-Duplex RS485)
 * ============================================================================ */

omni_status_t omni_term_apply_config(omni_device_t *dev, const omni_term_port_cfg_t *cfg)
{
    if (!dev || !cfg) return OMNI_ERR_INVALID_ARG;
    if (cfg->port == OMNI_TERM_PORT_RS485_UART2) {
        /* Ensure USART2 is in raw half-duplex Normal mode (not OSDP Master/Slave) */
        (void)omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_NORMAL, 0U, true, cfg->baud_rate);
        return omni_rs485_usart2_open(dev, cfg->baud_rate, cfg->data_bits,
                                      cfg->stop_bits, cfg->parity);
    }
    return omni_usart1_open(dev, cfg->baud_rate, cfg->data_bits,
                            cfg->stop_bits, cfg->parity);
}

omni_status_t omni_term_write(omni_device_t *dev, omni_term_port_t port,
                              const uint8_t *data, size_t len, size_t *out_written)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_write(dev, data, len, out_written);
    }
    return omni_usart1_write(dev, data, len, out_written);
}

omni_status_t omni_term_read(omni_device_t *dev, omni_term_port_t port,
                             uint8_t *buf, size_t max_len, uint32_t timeout_ms,
                             size_t *out_read)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_read(dev, buf, max_len, timeout_ms, out_read);
    }
    return omni_usart1_read(dev, buf, max_len, timeout_ms, out_read);
}

omni_status_t omni_term_available(omni_device_t *dev, omni_term_port_t port, uint16_t *out_bytes)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_available(dev, out_bytes);
    }
    return omni_usart1_available(dev, out_bytes);
}

omni_status_t omni_term_flush(omni_device_t *dev, omni_term_port_t port)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_flush(dev);
    }
    return omni_usart1_flush(dev);
}

omni_status_t omni_term_transact(omni_device_t *dev, omni_term_port_t port,
                                 const uint8_t *tx_data, size_t tx_len,
                                 uint8_t *rx_buf, size_t rx_max,
                                 uint32_t timeout_ms, size_t *out_rx_len)
{
    if (port == OMNI_TERM_PORT_RS485_UART2) {
        return omni_rs485_usart2_transact(dev, tx_data, tx_len, rx_buf, rx_max,
                                          timeout_ms, out_rx_len);
    }
    omni_status_t st = omni_usart1_flush(dev);
    if (st != OMNI_OK) return st;
    if (tx_len > 0U) {
        st = omni_usart1_write(dev, tx_data, tx_len, NULL);
        if (st != OMNI_OK) return st;
    }
    if (rx_max > 0U && rx_buf) {
        return omni_usart1_read(dev, rx_buf, rx_max, timeout_ms, out_rx_len);
    }
    if (out_rx_len) *out_rx_len = 0U;
    return OMNI_OK;
}

omni_status_t omni_term_uart1_loopback(omni_device_t *dev, uint32_t baud_rate)
{
    return omni_usart1_loopback_test(dev, baud_rate);
}

/* ============================================================================
 * Direct Local PC Serial / FTDI RS485 Driver (WIN32 / LINUX Guarded)
 * ============================================================================ */

#define LOCAL_ECHO_RING_CAP 8192U
#define LOCAL_RX_STASH_CAP  2048U

struct omni_local_serial {
#if defined(_WIN32) || defined(WIN32)
    HANDLE                handle;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    int                   fd;
#endif
    uint32_t              baud_rate;
    omni_rs485_rts_mode_t rts_mode;
    /* Half-duplex RS485 local bus-echo suppressor (active when rts_mode != NONE) */
    uint8_t               echo_ring[LOCAL_ECHO_RING_CAP];
    size_t                echo_head;
    size_t                echo_len;
    uint64_t              echo_expire_ms;
    /* Staging buffer for real RX bytes read during echo draining */
    uint8_t               rx_stash[LOCAL_RX_STASH_CAP];
    size_t                rx_stash_head;
    size_t                rx_stash_len;
};

static void local_echo_clear(omni_local_serial_t *ls)
{
    ls->echo_head      = 0U;
    ls->echo_len       = 0U;
    ls->echo_expire_ms = 0ULL;
}

static void local_stash_clear(omni_local_serial_t *ls)
{
    ls->rx_stash_head = 0U;
    ls->rx_stash_len  = 0U;
}

static void local_echo_push(omni_local_serial_t *ls, const uint8_t *data, size_t len)
{
    for (size_t i = 0U; i < len; ++i) {
        if (ls->echo_len == LOCAL_ECHO_RING_CAP) {
            ls->echo_head = (ls->echo_head + 1U) % LOCAL_ECHO_RING_CAP;
            ls->echo_len--;
        }
        size_t tail = (ls->echo_head + ls->echo_len) % LOCAL_ECHO_RING_CAP;
        ls->echo_ring[tail] = data[i];
        ls->echo_len++;
    }
    ls->echo_expire_ms = omni_monotonic_ms() + 150ULL;
}

static void local_stash_push(omni_local_serial_t *ls, uint8_t b)
{
    if (ls->rx_stash_len >= LOCAL_RX_STASH_CAP) return;
    size_t tail = (ls->rx_stash_head + ls->rx_stash_len) % LOCAL_RX_STASH_CAP;
    ls->rx_stash[tail] = b;
    ls->rx_stash_len++;
}

static size_t local_stash_pop(omni_local_serial_t *ls, uint8_t *out, size_t max_len)
{
    size_t n = 0U;
    while (n < max_len && ls->rx_stash_len > 0U) {
        out[n++] = ls->rx_stash[ls->rx_stash_head];
        ls->rx_stash_head = (ls->rx_stash_head + 1U) % LOCAL_RX_STASH_CAP;
        ls->rx_stash_len--;
    }
    return n;
}

static size_t local_filter_rx(omni_local_serial_t *ls,
                              const uint8_t *raw, size_t raw_len,
                              uint8_t *out, size_t out_max)
{
    size_t kept = 0U;
    uint64_t now = (ls->echo_len > 0U) ? omni_monotonic_ms() : 0ULL;
    for (size_t i = 0U; i < raw_len; ++i) {
        uint8_t b = raw[i];
        if (ls->echo_len > 0U) {
            if (now > ls->echo_expire_ms) {
                ls->echo_len = 0U;
            } else if (b == ls->echo_ring[ls->echo_head]) {
                ls->echo_head = (ls->echo_head + 1U) % LOCAL_ECHO_RING_CAP;
                ls->echo_len--;
                continue;
            } else {
                /* Mismatch: adapter did not echo (or echo ended); keep real peer byte */
                ls->echo_len = 0U;
            }
        }
        if (out && kept < out_max) {
            out[kept++] = b;
        } else {
            local_stash_push(ls, b);
        }
    }
    return kept;
}

static uint32_t rs485_turnaround_ms(uint32_t baud)
{
    if (baud < 300U) baud = 9600U;
    /* ~2 byte times (20 bits) + 3 ms USB-serial safety margin */
    uint32_t ms = (20000U / baud) + 3U;
    return (ms > 35U) ? 35U : ms;
}

#if defined(_WIN32) || defined(WIN32)
static void win_set_rts(HANDLE h, bool high)
{
    (void)EscapeCommFunction(h, high ? SETRTS : CLRRTS);
}

static void win_set_tx_dir(omni_local_serial_t *ls, bool tx_enable)
{
    if (ls->rts_mode == OMNI_RS485_RTS_ACTIVE_LOW) {
        win_set_rts(ls->handle, !tx_enable);
    } else if (ls->rts_mode == OMNI_RS485_RTS_ACTIVE_HIGH) {
        win_set_rts(ls->handle, tx_enable);
    }
}
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
static speed_t local_baud_to_speed(uint32_t baud)
{
    switch (baud) {
    case 1200U:    return B1200;
    case 2400U:    return B2400;
    case 4800U:    return B4800;
    case 9600U:    return B9600;
    case 19200U:   return B19200;
    case 38400U:   return B38400;
    case 57600U:   return B57600;
    case 115200U:  return B115200;
    case 230400U:  return B230400;
#ifdef B460800
    case 460800U:  return B460800;
#endif
#ifdef B921600
    case 921600U:  return B921600;
#endif
#ifdef B1000000
    case 1000000U: return B1000000;
#endif
#ifdef B2000000
    case 2000000U: return B2000000;
#endif
#ifdef B3000000
    case 3000000U: return B3000000;
#endif
    default:       return B115200;
    }
}

static void linux_set_rts(int fd, bool high)
{
    int status = 0;
    if (ioctl(fd, TIOCMGET, &status) == 0) {
        if (high) status |= TIOCM_RTS;
        else      status &= ~TIOCM_RTS;
        (void)ioctl(fd, TIOCMSET, &status);
    }
}

static void linux_set_tx_dir(omni_local_serial_t *ls, bool tx_enable)
{
    if (ls->rts_mode == OMNI_RS485_RTS_ACTIVE_LOW) {
        linux_set_rts(ls->fd, !tx_enable);
    } else if (ls->rts_mode == OMNI_RS485_RTS_ACTIVE_HIGH) {
        linux_set_rts(ls->fd, tx_enable);
    }
}
#endif

omni_status_t omni_local_serial_reconfigure(omni_local_serial_t *ls,
                                            const omni_term_port_cfg_t *cfg)
{
    if (!ls || !cfg) return OMNI_ERR_INVALID_ARG;
    uint32_t baud = (cfg->baud_rate >= 300U) ? cfg->baud_rate : 115200U;
    ls->baud_rate = baud;
    ls->rts_mode  = cfg->rts_mode;

#if defined(_WIN32) || defined(WIN32)
    DCB dcb;
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(ls->handle, &dcb)) return OMNI_ERR_IO;
    dcb.BaudRate = baud;
    dcb.ByteSize = 8;
    if (cfg->parity == OMNI_UART_PARITY_EVEN)      dcb.Parity = EVENPARITY;
    else if (cfg->parity == OMNI_UART_PARITY_ODD)  dcb.Parity = ODDPARITY;
    else                                           dcb.Parity = NOPARITY;
    dcb.StopBits     = (cfg->stop_bits == 2U) ? TWOSTOPBITS : ONESTOPBIT;
    dcb.fBinary      = TRUE;
    dcb.fParity      = (cfg->parity != OMNI_UART_PARITY_NONE) ? TRUE : FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fOutX        = FALSE;
    dcb.fInX         = FALSE;
    dcb.fDtrControl  = DTR_CONTROL_DISABLE;
    dcb.fRtsControl  = (cfg->rts_mode == OMNI_RS485_RTS_ACTIVE_LOW)
                           ? RTS_CONTROL_ENABLE
                           : RTS_CONTROL_DISABLE;
    if (!SetCommState(ls->handle, &dcb)) return OMNI_ERR_IO;
    COMMTIMEOUTS to = { MAXDWORD, 0, 0, 0, 500 };
    (void)SetCommTimeouts(ls->handle, &to);
    win_set_tx_dir(ls, false);
    local_echo_clear(ls);
    local_stash_clear(ls);
    return OMNI_OK;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    struct termios tio;
    if (tcgetattr(ls->fd, &tio) != 0) return OMNI_ERR_IO;
    tio.c_iflag = 0;
    tio.c_oflag = 0;
    tio.c_lflag = 0;
    tio.c_cflag = CS8 | CREAD | CLOCAL;
    if (cfg->parity == OMNI_UART_PARITY_EVEN) {
        tio.c_cflag |= PARENB;
    } else if (cfg->parity == OMNI_UART_PARITY_ODD) {
        tio.c_cflag |= (PARENB | PARODD);
    }
    if (cfg->stop_bits == 2U) {
        tio.c_cflag |= CSTOPB;
    }
    speed_t spd = local_baud_to_speed(baud);
    cfsetispeed(&tio, spd);
    cfsetospeed(&tio, spd);
    tio.c_cc[VMIN]  = 0;
    tio.c_cc[VTIME] = 0;
    if (tcsetattr(ls->fd, TCSANOW, &tio) != 0) return OMNI_ERR_IO;
    linux_set_tx_dir(ls, false);
    local_echo_clear(ls);
    local_stash_clear(ls);
    return OMNI_OK;
#endif
}

omni_local_serial_t *omni_local_serial_open(const char *device_path,
                                            const omni_term_port_cfg_t *cfg,
                                            char *err_buf, size_t err_cap)
{
    if (!device_path || !device_path[0] || !cfg) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Invalid serial device path");
        return NULL;
    }

    /* Strip optional serial:// or uart:// prefix */
    const char *p = device_path;
    if (strncmp(p, "serial://", 9) == 0) p += 9;
    else if (strncmp(p, "uart://", 7) == 0) p += 7;

    omni_local_serial_t *ls = (omni_local_serial_t *)calloc(1, sizeof(*ls));
    if (!ls) {
        if (err_buf && err_cap) snprintf(err_buf, err_cap, "Out of memory");
        return NULL;
    }

#if defined(_WIN32) || defined(WIN32)
    char win_path[256];
    if (strncmp(p, "\\\\.\\", 4) == 0) snprintf(win_path, sizeof(win_path), "%s", p);
    else                               snprintf(win_path, sizeof(win_path), "\\\\.\\%s", p);
    HANDLE h = CreateFileA(win_path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Failed to open %s (Win32 error %lu)",
                     p, (unsigned long)GetLastError());
        }
        free(ls);
        return NULL;
    }
    SetupComm(h, 8192, 8192);
    ls->handle = h;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    int fd = open(p, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Failed to open %s: %s", p, strerror(errno));
        }
        free(ls);
        return NULL;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Serial port %s is already open in another window or process", p);
        }
        close(fd);
        free(ls);
        return NULL;
    }
#ifdef TIOCEXCL
    (void)ioctl(fd, TIOCEXCL);
#endif
    ls->fd = fd;
#endif

    if (omni_local_serial_reconfigure(ls, cfg) != OMNI_OK) {
        if (err_buf && err_cap) {
            snprintf(err_buf, err_cap, "Failed to configure serial port %s", p);
        }
        omni_local_serial_close(ls);
        return NULL;
    }
    (void)omni_local_serial_flush(ls);
    return ls;
}

void omni_local_serial_close(omni_local_serial_t *ls)
{
    if (!ls) return;
#if defined(_WIN32) || defined(WIN32)
    if (ls->handle != INVALID_HANDLE_VALUE && ls->handle != NULL) {
        win_set_tx_dir(ls, false);
        CloseHandle(ls->handle);
        ls->handle = INVALID_HANDLE_VALUE;
    }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    if (ls->fd >= 0) {
        linux_set_tx_dir(ls, false);
#ifdef TIOCNXCL
        (void)ioctl(ls->fd, TIOCNXCL);
#endif
        (void)flock(ls->fd, LOCK_UN);
        close(ls->fd);
        ls->fd = -1;
    }
#endif
    free(ls);
}

static void local_drain_echo_nonblock(omni_local_serial_t *ls)
{
    uint8_t tmp[512];
#if defined(_WIN32) || defined(WIN32)
    for (int iter = 0; iter < 16 && ls->echo_len > 0U; ++iter) {
        DWORD errs = 0;
        COMSTAT st;
        memset(&st, 0, sizeof(st));
        if (!ClearCommError(ls->handle, &errs, &st) || st.cbInQue == 0) break;
        DWORD want = (st.cbInQue < (DWORD)sizeof(tmp)) ? st.cbInQue : (DWORD)sizeof(tmp);
        DWORD rd = 0;
        if (!ReadFile(ls->handle, tmp, want, &rd, NULL) || rd == 0) break;
        (void)local_filter_rx(ls, tmp, (size_t)rd, NULL, 0U);
    }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    for (int iter = 0; iter < 16 && ls->echo_len > 0U; ++iter) {
        ssize_t n = read(ls->fd, tmp, sizeof(tmp));
        if (n <= 0) break;
        (void)local_filter_rx(ls, tmp, (size_t)n, NULL, 0U);
    }
#endif
}

omni_status_t omni_local_serial_flush(omni_local_serial_t *ls)
{
    if (!ls) return OMNI_ERR_INVALID_ARG;
    local_echo_clear(ls);
    local_stash_clear(ls);
#if defined(_WIN32) || defined(WIN32)
    return PurgeComm(ls->handle, PURGE_RXCLEAR | PURGE_TXCLEAR) ? OMNI_OK : OMNI_ERR_IO;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    return (tcflush(ls->fd, TCIOFLUSH) == 0) ? OMNI_OK : OMNI_ERR_IO;
#endif
}

omni_status_t omni_local_serial_write(omni_local_serial_t *ls,
                                      const uint8_t *data, size_t len,
                                      size_t *out_written)
{
    if (!ls || (!data && len > 0U)) return OMNI_ERR_INVALID_ARG;
    if (out_written) *out_written = 0U;
    if (len == 0U) return OMNI_OK;

    const bool use_rts = (ls->rts_mode != OMNI_RS485_RTS_NONE);

#if defined(_WIN32) || defined(WIN32)
    if (use_rts) {
        win_set_tx_dir(ls, true);
        omni_sleep_ms(1U);
    }
    size_t sent = 0U;
    while (sent < len) {
        size_t chunk = len - sent;
        if (use_rts && chunk > 1024U) chunk = 1024U;
        DWORD wr = 0;
        if (!WriteFile(ls->handle, data + sent, (DWORD)chunk, &wr, NULL)) {
            if (use_rts) win_set_tx_dir(ls, false);
            return OMNI_ERR_IO;
        }
        if (wr == 0) break;
        if (use_rts) {
            local_echo_push(ls, data + sent, (size_t)wr);
            if (ls->echo_len > (LOCAL_ECHO_RING_CAP / 2U)) {
                (void)FlushFileBuffers(ls->handle);
                local_drain_echo_nonblock(ls);
            }
        }
        sent += (size_t)wr;
    }
    if (use_rts) {
        (void)FlushFileBuffers(ls->handle);
        omni_sleep_ms(rs485_turnaround_ms(ls->baud_rate));
        win_set_tx_dir(ls, false);
        ls->echo_expire_ms = omni_monotonic_ms() + 150ULL;
        local_drain_echo_nonblock(ls);
    }
    if (out_written) *out_written = sent;
    return (sent == len) ? OMNI_OK : OMNI_ERR_IO;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    if (use_rts) {
        linux_set_tx_dir(ls, true);
        omni_sleep_ms(1U);
    }
    size_t sent = 0U;
    uint64_t deadline = omni_monotonic_ms() + 3000ULL;
    while (sent < len) {
        size_t chunk = len - sent;
        if (use_rts && chunk > 1024U) chunk = 1024U;
        ssize_t n = write(ls->fd, data + sent, chunk);
        if (n > 0) {
            if (use_rts) {
                local_echo_push(ls, data + sent, (size_t)n);
                if (ls->echo_len > (LOCAL_ECHO_RING_CAP / 2U)) {
                    (void)tcdrain(ls->fd);
                    local_drain_echo_nonblock(ls);
                }
            }
            sent += (size_t)n;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            if (omni_monotonic_ms() >= deadline) {
                if (use_rts) linux_set_tx_dir(ls, false);
                return OMNI_ERR_TIMEOUT;
            }
            struct pollfd pfd = { ls->fd, POLLOUT, 0 };
            (void)poll(&pfd, 1, 20);
        } else {
            if (use_rts) linux_set_tx_dir(ls, false);
            return OMNI_ERR_IO;
        }
    }
    if (use_rts) {
        (void)tcdrain(ls->fd);
        omni_sleep_ms(rs485_turnaround_ms(ls->baud_rate));
        linux_set_tx_dir(ls, false);
        ls->echo_expire_ms = omni_monotonic_ms() + 150ULL;
        local_drain_echo_nonblock(ls);
    }
    if (out_written) *out_written = sent;
    return OMNI_OK;
#endif
}

omni_status_t omni_local_serial_read(omni_local_serial_t *ls,
                                     uint8_t *buf, size_t max_len,
                                     uint32_t timeout_ms,
                                     size_t *out_read)
{
    if (!ls || !buf || max_len == 0U) return OMNI_ERR_INVALID_ARG;
    if (out_read) *out_read = 0U;

    if (ls->rx_stash_len > 0U) {
        size_t got = local_stash_pop(ls, buf, max_len);
        if (out_read) *out_read = got;
        return OMNI_OK;
    }

    uint64_t deadline = omni_monotonic_ms() + (uint64_t)timeout_ms;
    uint8_t tmp[1024];

#if defined(_WIN32) || defined(WIN32)
    for (;;) {
        DWORD errs = 0;
        COMSTAT st;
        memset(&st, 0, sizeof(st));
        if (!ClearCommError(ls->handle, &errs, &st)) return OMNI_ERR_IO;
        if (st.cbInQue > 0) {
            DWORD want = (st.cbInQue < (DWORD)sizeof(tmp)) ? st.cbInQue : (DWORD)sizeof(tmp);
            DWORD rd = 0;
            if (!ReadFile(ls->handle, tmp, want, &rd, NULL)) return OMNI_ERR_IO;
            if (rd > 0) {
                size_t kept = local_filter_rx(ls, tmp, (size_t)rd, buf, max_len);
                if (kept > 0U) {
                    if (out_read) *out_read = kept;
                    return OMNI_OK;
                }
            }
        }
        if (timeout_ms == 0U || omni_monotonic_ms() >= deadline) {
            return OMNI_ERR_TIMEOUT;
        }
        omni_sleep_ms(1U);
    }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    for (;;) {
        uint64_t now = omni_monotonic_ms();
        int wait_ms = 0;
        if (timeout_ms > 0U) {
            if (now >= deadline) return OMNI_ERR_TIMEOUT;
            uint64_t rem = deadline - now;
            wait_ms = (rem > 10000ULL) ? 10000 : (int)rem;
        }

        struct pollfd pfd = { ls->fd, POLLIN, 0 };
        int pr = poll(&pfd, 1, wait_ms);
        if (pr < 0) {
            if (errno == EINTR) {
                if (timeout_ms == 0U || omni_monotonic_ms() >= deadline) return OMNI_ERR_TIMEOUT;
                continue;
            }
            return OMNI_ERR_IO;
        }
        if (pr == 0) return OMNI_ERR_TIMEOUT;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) return OMNI_ERR_IO;

        ssize_t n = read(ls->fd, tmp, sizeof(tmp));
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
                if (timeout_ms == 0U || omni_monotonic_ms() >= deadline) return OMNI_ERR_TIMEOUT;
                continue;
            }
            return OMNI_ERR_IO;
        }
        if (n == 0) {
            if (timeout_ms == 0U || omni_monotonic_ms() >= deadline) return OMNI_ERR_TIMEOUT;
            continue;
        }
        size_t kept = local_filter_rx(ls, tmp, (size_t)n, buf, max_len);
        if (kept > 0U) {
            if (out_read) *out_read = kept;
            return OMNI_OK;
        }
        if (timeout_ms == 0U || omni_monotonic_ms() >= deadline) {
            return OMNI_ERR_TIMEOUT;
        }
    }
#endif
}

omni_status_t omni_local_serial_transact(omni_local_serial_t *ls,
                                         const uint8_t *tx_data, size_t tx_len,
                                         uint8_t *rx_buf, size_t rx_max,
                                         uint32_t timeout_ms, size_t *out_rx_len)
{
    if (!ls) return OMNI_ERR_INVALID_ARG;
    if (out_rx_len) *out_rx_len = 0U;
    (void)omni_local_serial_flush(ls);
    if (tx_len > 0U) {
        omni_status_t st = omni_local_serial_write(ls, tx_data, tx_len, NULL);
        if (st != OMNI_OK) return st;
    }
    if (!rx_buf || rx_max == 0U) return OMNI_OK;

    /* Collect complete half-duplex response frame until brief inter-byte idle gap */
    size_t total = 0U;
    uint64_t deadline = omni_monotonic_ms() + (uint64_t)(timeout_ms ? timeout_ms : 350U);
    while (total < rx_max) {
        uint64_t now = omni_monotonic_ms();
        if (now >= deadline) break;
        uint32_t rem = (uint32_t)(deadline - now);
        uint32_t wait_ms = (total > 0U && rem > 35U) ? 35U : rem;
        size_t chunk = 0U;
        omni_status_t rst = omni_local_serial_read(ls, rx_buf + total, rx_max - total, wait_ms, &chunk);
        if (rst == OMNI_OK && chunk > 0U) {
            total += chunk;
        } else if (rst == OMNI_ERR_TIMEOUT) {
            if (total > 0U) break;
        } else {
            return rst;
        }
    }
    if (out_rx_len) *out_rx_len = total;
    return OMNI_OK;
}

omni_status_t omni_local_serial_send_break(omni_local_serial_t *ls, uint32_t duration_ms)
{
    if (!ls) return OMNI_ERR_INVALID_ARG;
    if (duration_ms < 10U) duration_ms = 250U;
#if defined(_WIN32) || defined(WIN32)
    if (!SetCommBreak(ls->handle)) return OMNI_ERR_IO;
    omni_sleep_ms(duration_ms);
    return ClearCommBreak(ls->handle) ? OMNI_OK : OMNI_ERR_IO;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    (void)duration_ms;
    return (tcsendbreak(ls->fd, 0) == 0) ? OMNI_OK : OMNI_ERR_IO;
#endif
}

/* ============================================================================
 * Protocol CRC / Checksum & Hex Helpers
 * ============================================================================ */

uint16_t omni_term_crc16_modbus(const uint8_t *data, size_t len)
{
    uint16_t crc = 0xFFFFU;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i];
        for (int b = 0; b < 8; b++) {
            if (crc & 0x0001U) crc = (uint16_t)((crc >> 1) ^ 0xA001U);
            else               crc >>= 1;
        }
    }
    return crc;
}

uint16_t omni_term_crc16_osdp(const uint8_t *data, size_t len)
{
    uint16_t crc = 0x1D0FU;
    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000U) crc = (uint16_t)(((crc << 1) ^ 0x1021U) & 0xFFFFU);
            else               crc = (uint16_t)((crc << 1) & 0xFFFFU);
        }
    }
    return crc;
}

uint8_t omni_term_checksum_xor(const uint8_t *data, size_t len)
{
    uint8_t x = 0U;
    for (size_t i = 0; i < len; i++) {
        x ^= data[i];
    }
    return x;
}

size_t omni_term_finalize_frame(uint8_t *buf, size_t len, size_t cap,
                                omni_term_eol_t eol, omni_term_crc_t crc_mode)
{
    if (!buf) return 0U;

    if (eol == OMNI_TERM_EOL_CR) {
        if (len + 1U > cap) return 0U;
        buf[len++] = '\r';
    } else if (eol == OMNI_TERM_EOL_LF) {
        if (len + 1U > cap) return 0U;
        buf[len++] = '\n';
    } else if (eol == OMNI_TERM_EOL_CRLF) {
        if (len + 2U > cap) return 0U;
        buf[len++] = '\r';
        buf[len++] = '\n';
    }

    if (crc_mode == OMNI_TERM_CRC_MODBUS_LE) {
        if (len + 2U > cap) return 0U;
        uint16_t crc = omni_term_crc16_modbus(buf, len);
        buf[len++] = (uint8_t)(crc & 0xFFU);
        buf[len++] = (uint8_t)((crc >> 8) & 0xFFU);
    } else if (crc_mode == OMNI_TERM_CRC_OSDP_LE) {
        if (len + 2U > cap) return 0U;
        uint16_t crc = omni_term_crc16_osdp(buf, len);
        buf[len++] = (uint8_t)(crc & 0xFFU);
        buf[len++] = (uint8_t)((crc >> 8) & 0xFFU);
    } else if (crc_mode == OMNI_TERM_CRC_XOR8) {
        if (len + 1U > cap) return 0U;
        uint8_t x = omni_term_checksum_xor(buf, len);
        buf[len++] = x;
    }

    return len;
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

int omni_term_parse_hex(const char *text, uint8_t *out, size_t max_len)
{
    if (!text || !out) return -1;
    size_t n = 0U;
    const char *p = text;

    while (*p) {
        while (*p && (*p == ' ' || *p == '\t' || *p == ',' || *p == ':' ||
                      *p == ';' || *p == '-' || *p == '\r' || *p == '\n')) {
            p++;
        }
        if (!*p) break;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            p += 2;
        }
        int hi = hex_nibble(*p);
        if (hi < 0) return -1;
        p++;

        int lo = hex_nibble(*p);
        uint8_t byte_val = 0U;
        if (lo >= 0) {
            byte_val = (uint8_t)((hi << 4) | lo);
            p++;
        } else {
            /* Single hex digit before delimiter, e.g. "0x5, 0xA" */
            byte_val = (uint8_t)hi;
        }

        if (n >= max_len) return -1;
        out[n++] = byte_val;
    }

    return (int)n;
}
