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
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  /* POSIX / Linux */
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "jtag_client.hpp"
#include "lqfp100_pinout.hpp"

#include <iostream>
#include <fstream>
#include <sstream>
#include <cstring>
#include <cerrno>
#include <chrono>
#include <mutex>
#include <thread>

#if defined(_WIN32) || defined(WIN32)
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #include <windows.h>
  #ifdef _MSC_VER
    #pragma comment(lib, "ws2_32.lib")
  #endif
  static void ensure_winsock_init()
  {
      static std::once_flag flag;
      std::call_once(flag, []() {
          WSADATA wsa;
          (void)WSAStartup(MAKEWORD(2, 2), &wsa);
      });
  }
  static inline int sock_recv_bytes(jtag_socket_t fd, void *buf, size_t len)
  {
      return ::recv(static_cast<SOCKET>(fd), static_cast<char *>(buf), static_cast<int>(len), 0);
  }
  static inline int sock_send_bytes(jtag_socket_t fd, const void *buf, size_t len)
  {
      return ::send(static_cast<SOCKET>(fd), static_cast<const char *>(buf), static_cast<int>(len), 0);
  }
  static inline bool sock_would_block()
  {
      int e = WSAGetLastError();
      return (e == WSAEWOULDBLOCK || e == WSAEINTR);
  }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <unistd.h>
  #include <fcntl.h>
  #include <sys/socket.h>
  #include <sys/un.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  #include <poll.h>
  static inline ssize_t sock_recv_bytes(jtag_socket_t fd, void *buf, size_t len)
  {
      return ::recv(fd, buf, len, 0);
  }
  static inline ssize_t sock_send_bytes(jtag_socket_t fd, const void *buf, size_t len)
  {
      return ::send(fd, buf, len, MSG_NOSIGNAL);
  }
  static inline bool sock_would_block()
  {
      return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR);
  }
#endif

static void bytes_to_hex_str(const uint8_t *in, size_t len, std::string &out)
{
    static const char hex_chars[] = "0123456789abcdef";
    out.clear();
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(hex_chars[(in[i] >> 4) & 0x0F]);
        out.push_back(hex_chars[in[i] & 0x0F]);
    }
}

static int hex_char_to_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool hex_str_to_bytes(const std::string &hex, std::vector<uint8_t> &out)
{
    out.clear();
    if (hex.length() % 2 != 0) return false;
    out.reserve(hex.length() / 2);
    for (size_t i = 0; i < hex.length(); i += 2) {
        int hi = hex_char_to_nibble(hex[i]);
        int lo = hex_char_to_nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back((uint8_t)((hi << 4) | lo));
    }
    return true;
}

JtagClient::JtagClient()
    : m_fd(kInvalidJtagSocket), m_host("127.0.0.1"), m_port(4545)
{
}

JtagClient::~JtagClient()
{
    disconnect();
}

void JtagClient::disconnect()
{
    if (m_fd != kInvalidJtagSocket) {
#if defined(_WIN32) || defined(WIN32)
        ::closesocket(static_cast<SOCKET>(m_fd));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        ::close(m_fd);
#endif
        m_fd = kInvalidJtagSocket;
    }
}

bool JtagClient::wait_for_ready(jtag_socket_t fd, bool write, int timeout_ms)
{
    if (fd == kInvalidJtagSocket) return false;
#if defined(_WIN32) || defined(WIN32)
    fd_set fds;
    FD_ZERO(&fds);
    FD_SET(static_cast<SOCKET>(fd), &fds);
    struct timeval tv;
    if (timeout_ms < 0) timeout_ms = 0;
    tv.tv_sec  = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    int ret = ::select(0, write ? nullptr : &fds, write ? &fds : nullptr, nullptr, &tv);
    return (ret > 0 && FD_ISSET(static_cast<SOCKET>(fd), &fds) != 0);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = write ? POLLOUT : POLLIN;
    pfd.revents = 0;
    int ret = ::poll(&pfd, 1, timeout_ms);
    return (ret > 0 && ((pfd.revents & (write ? POLLOUT : POLLIN)) != 0));
#endif
}

bool JtagClient::connect(const std::string &host, int port)
{
    disconnect();
    m_host = host;
    m_port = port;
    m_socket_path.clear();

#if defined(_WIN32) || defined(WIN32)
    ensure_winsock_init();
    SOCKET s = ::socket(AF_INET, SOCK_STREAM, 0);
    if (s == INVALID_SOCKET) {
        return false;
    }
    m_fd = static_cast<jtag_socket_t>(s);

    u_long nonblock = 1;
    ::ioctlsocket(s, FIONBIO, &nonblock);

    int opt = 1;
    ::setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&opt), sizeof(opt));

    struct sockaddr_in sin;
    std::memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(static_cast<uint16_t>(port));
    if (::inet_pton(AF_INET, host.c_str(), &sin.sin_addr) <= 0) {
        disconnect();
        return false;
    }

    int ret = ::connect(s, reinterpret_cast<struct sockaddr *>(&sin), sizeof(sin));
    if (ret == SOCKET_ERROR) {
        int werr = WSAGetLastError();
        if (werr != WSAEWOULDBLOCK && werr != WSAEINPROGRESS) {
            disconnect();
            return false;
        }
        fd_set wfds, efds;
        FD_ZERO(&wfds); FD_ZERO(&efds);
        FD_SET(s, &wfds); FD_SET(s, &efds);
        struct timeval tv = { 2, 0 };
        int sr = ::select(0, nullptr, &wfds, &efds, &tv);
        if (sr <= 0 || FD_ISSET(s, &efds)) {
            disconnect();
            return false;
        }
    }

    int err = 0;
    int len = static_cast<int>(sizeof(err));
    if (::getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&err), &len) != 0 || err != 0) {
        disconnect();
        return false;
    }

    return true;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    m_fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (m_fd < 0) {
        m_fd = kInvalidJtagSocket;
        return false;
    }

    int flags = fcntl(m_fd, F_GETFL, 0);
    fcntl(m_fd, F_SETFL, flags | O_NONBLOCK);

    int opt = 1;
    setsockopt(m_fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));

    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family = AF_INET;
    sin.sin_port = htons(port);
    if (inet_pton(AF_INET, host.c_str(), &sin.sin_addr) <= 0) {
        disconnect();
        return false;
    }

    int ret = ::connect(m_fd, (struct sockaddr *)&sin, sizeof(sin));
    if (ret < 0 && errno != EINPROGRESS) {
        disconnect();
        return false;
    }

    if (!wait_for_ready(m_fd, true, 2000)) {
        disconnect();
        return false;
    }

    int err = 0;
    socklen_t len = sizeof(err);
    if (getsockopt(m_fd, SOL_SOCKET, SO_ERROR, &err, &len) < 0 || err != 0) {
        disconnect();
        return false;
    }

    return true;
#endif
}

bool JtagClient::connect_unix(const std::string &socket_path)
{
    disconnect();
    m_socket_path = socket_path;

#if defined(_WIN32) || defined(WIN32)
    (void)socket_path;
    std::cerr << "[ERROR] Unix domain sockets (--sock) are only supported on Linux/POSIX. Use --host and --port on Windows.\n";
    return false;
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    m_fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (m_fd < 0) {
        m_fd = kInvalidJtagSocket;
        return false;
    }

    struct sockaddr_un sun;
    memset(&sun, 0, sizeof(sun));
    sun.sun_family = AF_UNIX;
    strncpy(sun.sun_path, socket_path.c_str(), sizeof(sun.sun_path) - 1);

    if (::connect(m_fd, (struct sockaddr *)&sun, sizeof(sun)) < 0) {
        disconnect();
        return false;
    }

    int flags = fcntl(m_fd, F_GETFL, 0);
    fcntl(m_fd, F_SETFL, flags | O_NONBLOCK);

    return true;
#endif
}

std::string JtagClient::read_line(int timeout_ms)
{
    std::string line;
    auto start = std::chrono::steady_clock::now();

    while (true) {
        auto now = std::chrono::steady_clock::now();
        int elapsed = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count());
        if (elapsed >= timeout_ms) break;

        int rem = timeout_ms - elapsed;
        if (!wait_for_ready(m_fd, false, rem > 0 ? rem : 1)) {
            break;
        }

        char c;
        auto n = sock_recv_bytes(m_fd, &c, 1);
        if (n <= 0) {
            if (n < 0 && sock_would_block()) {
                continue;
            }
            disconnect();
            break;
        }

        if (c == '\n') {
            break;
        }
        if (c != '\r') {
            line.push_back(c);
        }
    }
    return line;
}

bool JtagClient::send_command(const std::string &cmd, std::string &response, int timeout_ms)
{
    if (m_fd == kInvalidJtagSocket) return false;

    std::string to_send = cmd + "\n";
    size_t written = 0;
    while (written < to_send.length()) {
        if (!wait_for_ready(m_fd, true, timeout_ms)) {
            return false;
        }
        auto n = sock_send_bytes(m_fd, to_send.c_str() + written, to_send.length() - written);
        if (n <= 0) {
            disconnect();
            return false;
        }
        written += static_cast<size_t>(n);
    }

    response = read_line(timeout_ms);
    return !response.empty();
}

bool JtagClient::ping(double &rtt_ms)
{
    auto start = std::chrono::steady_clock::now();
    std::string resp;
    if (!send_command("PING", resp, 2000)) {
        return false;
    }
    auto end = std::chrono::steady_clock::now();
    rtt_ms = std::chrono::duration<double, std::milli>(end - start).count();
    return (resp.find("OK PONG") != std::string::npos);
}

bool JtagClient::get_info(std::string &info)
{
    std::string resp;
    if (!send_command("INFO", resp)) {
        return false;
    }
    if (resp.rfind("OK", 0) == 0) {
        info = resp.substr(3);
        return true;
    }
    return false;
}

bool JtagClient::scan_jtag(std::vector<JtagTap> &taps)
{
    taps.clear();
    std::string header;
    if (!send_command("SCAN", header)) {
        return false;
    }
    if (header.find("OK TAPS") == std::string::npos) {
        return false;
    }

    int count = 0;
    std::stringstream ss(header);
    std::string tok1, tok2;
    ss >> tok1 >> tok2 >> count;

    for (int i = 0; i < count; i++) {
        std::string line = read_line(2000);
        if (line.empty()) break;

        JtagTap tap;
        tap.index = i;
        tap.name = "";
        tap.idcode = 0;
        tap.irlen = 4;
        tap.desc = line;

        size_t id_pos = line.find("IDCODE=0x");
        if (id_pos != std::string::npos) {
            std::string id_str = line.substr(id_pos + 9, 8);
            tap.idcode = (uint32_t)strtoul(id_str.c_str(), nullptr, 16);
        }

        size_t ir_pos = line.find("IRLEN=");
        if (ir_pos != std::string::npos) {
            tap.irlen = atoi(line.c_str() + ir_pos + 6);
        }

        size_t name_pos = line.find("NAME=");
        if (name_pos != std::string::npos) {
            size_t end_name = line.find(' ', name_pos);
            tap.name = line.substr(name_pos + 5, end_name - (name_pos + 5));
        }

        taps.push_back(tap);
    }
    return (taps.size() == (size_t)count);
}

bool JtagClient::tap_reset()
{
    std::string resp;
    return send_command("JTAG_RESET", resp) && (resp.find("OK") != std::string::npos);
}

bool JtagClient::shift_ir(int tap, uint32_t ir, uint32_t &tdo)
{
    std::stringstream cmd;
    cmd << "JTAG_SHIFT_IR " << tap << " 0x" << std::hex << ir << " 5";
    std::string resp;
    if (!send_command(cmd.str(), resp) || resp.rfind("OK", 0) != 0) {
        return false;
    }
    tdo = (uint32_t)strtoul(resp.c_str() + 3, nullptr, 16);
    return true;
}

bool JtagClient::shift_dr(int tap, uint32_t dr, uint32_t &tdo)
{
    std::stringstream cmd;
    cmd << "JTAG_SHIFT_DR " << tap << " 0x" << std::hex << dr << " 32";
    std::string resp;
    if (!send_command(cmd.str(), resp) || resp.rfind("OK", 0) != 0) {
        return false;
    }
    tdo = (uint32_t)strtoul(resp.c_str() + 3, nullptr, 16);
    return true;
}

bool JtagClient::dap_read_dp(uint32_t offset, uint32_t &val)
{
    std::stringstream cmd;
    cmd << "DAP_DP_READ 0x" << std::hex << offset;
    std::string resp;
    if (!send_command(cmd.str(), resp) || resp.rfind("OK", 0) != 0) {
        return false;
    }
    val = (uint32_t)strtoul(resp.c_str() + 3, nullptr, 16);
    return true;
}

bool JtagClient::dap_write_dp(uint32_t offset, uint32_t val)
{
    std::stringstream cmd;
    cmd << "DAP_DP_WRITE 0x" << std::hex << offset << " 0x" << val;
    std::string resp;
    return send_command(cmd.str(), resp) && (resp.find("OK") != std::string::npos);
}

bool JtagClient::dap_read_ap(int ap, uint32_t offset, uint32_t &val)
{
    std::stringstream cmd;
    cmd << "DAP_AP_READ " << ap << " 0x" << std::hex << offset;
    std::string resp;
    if (!send_command(cmd.str(), resp) || resp.rfind("OK", 0) != 0) {
        return false;
    }
    val = (uint32_t)strtoul(resp.c_str() + 3, nullptr, 16);
    return true;
}

bool JtagClient::dap_write_ap(int ap, uint32_t offset, uint32_t val)
{
    std::stringstream cmd;
    cmd << "DAP_AP_WRITE " << ap << " 0x" << std::hex << offset << " 0x" << val;
    std::string resp;
    return send_command(cmd.str(), resp) && (resp.find("OK") != std::string::npos);
}

bool JtagClient::scan_bsr(std::vector<GpioPortState> &ports)
{
    ports.clear();
    std::string header;
    if (!send_command("BSR_SCAN", header)) {
        return false;
    }
    if (header.find("OK BSR") == std::string::npos) {
        return false;
    }

    int count = 9;
    std::stringstream ss(header);
    std::string tok1, tok2;
    ss >> tok1 >> tok2 >> count;

    for (int i = 0; i < count; i++) {
        std::string line = read_line(2000);
        if (line.empty()) break;

        GpioPortState p;
        p.port = 'A' + i;
        p.idr = 0;
        p.odr = 0;
        p.moder = 0;

        size_t idr_pos = line.find("IDR=0x");
        if (idr_pos != std::string::npos) {
            p.idr = (uint32_t)strtoul(line.c_str() + idr_pos + 6, nullptr, 16);
        }
        size_t odr_pos = line.find("ODR=0x");
        if (odr_pos != std::string::npos) {
            p.odr = (uint32_t)strtoul(line.c_str() + odr_pos + 6, nullptr, 16);
        }
        size_t mod_pos = line.find("MODER=0x");
        if (mod_pos != std::string::npos) {
            p.moder = (uint32_t)strtoul(line.c_str() + mod_pos + 8, nullptr, 16);
        }
        ports.push_back(p);
    }
    return (ports.size() == (size_t)count);
}

bool JtagClient::bsr_extest(char port, int pin, int val)
{
    std::stringstream cmd;
    cmd << "BSR_EXTEST " << port << " " << pin << " " << (val != 0 ? 1 : 0);
    std::string resp;
    return send_command(cmd.str(), resp) && (resp.find("OK") != std::string::npos);
}

bool JtagClient::bsr_extest_pin(int pin_1_100, int val)
{
    const Lqfp100PinInfo *p = lqfp100_get_by_pin(pin_1_100);
    if (!p) return false;
    if (p->type != PIN_TYPE_GPIO) {
        std::cerr << "Pin " << pin_1_100 << " (" << p->name << ") is not a GPIO pin\n";
        return false;
    }
    return bsr_extest(p->port, p->bit, val);
}

bool JtagClient::bsr_float(char port, int pin)
{
    std::stringstream cmd;
    cmd << "BSR_FLOAT " << port << " " << pin;
    std::string resp;
    return send_command(cmd.str(), resp) && (resp.find("OK") != std::string::npos);
}

bool JtagClient::test_all_bsr_pins(std::function<void(int pin, const std::string &name, bool ok, const std::string &detail)> report_cb)
{
    std::vector<GpioPortState> ports;
    if (!scan_bsr(ports)) {
        if (report_cb) report_cb(0, "ALL", false, "Failed initial BSR_SCAN");
        return false;
    }

    bool all_passed = true;
    for (int i = 0; i < 100; i++) {
        const Lqfp100PinInfo *p = &g_lqfp100_pins[i];
        if (p->type != PIN_TYPE_GPIO) {
            if (report_cb) report_cb(p->pin_num, p->name, true, std::string("Non-GPIO ") + p->desc);
            continue;
        }

        // 1. Drive HIGH (1)
        if (!bsr_extest(p->port, p->bit, 1)) {
            if (report_cb) report_cb(p->pin_num, p->name, false, "EXTEST 1 failed");
            all_passed = false;
            continue;
        }

        // Read back BSR
        std::vector<GpioPortState> read_high;
        if (!scan_bsr(read_high)) {
            if (report_cb) report_cb(p->pin_num, p->name, false, "Scan readback failed");
            all_passed = false;
            continue;
        }

        int port_idx = p->port - 'A';
        bool sensed_high = (port_idx >= 0 && port_idx < (int)read_high.size()) &&
                           ((read_high[port_idx].idr & (1 << p->bit)) != 0);

        if (!sensed_high) {
            if (report_cb) report_cb(p->pin_num, p->name, false, "Readback mismatch for HIGH");
            all_passed = false;
            continue;
        }

        // 2. Drive LOW (0)
        if (!bsr_extest(p->port, p->bit, 0)) {
            if (report_cb) report_cb(p->pin_num, p->name, false, "EXTEST 0 failed");
            all_passed = false;
            continue;
        }

        std::vector<GpioPortState> read_low;
        if (!scan_bsr(read_low)) {
            if (report_cb) report_cb(p->pin_num, p->name, false, "Scan readback failed");
            all_passed = false;
            continue;
        }

        bool sensed_low = (port_idx >= 0 && port_idx < (int)read_low.size()) &&
                          ((read_low[port_idx].idr & (1 << p->bit)) == 0);

        if (!sensed_low) {
            if (report_cb) report_cb(p->pin_num, p->name, false, "Readback mismatch for LOW");
            all_passed = false;
            continue;
        }

        if (report_cb) report_cb(p->pin_num, p->name, true, "PASS (Drive HIGH -> OK, Drive LOW -> OK)");
    }

    return all_passed;
}

bool JtagClient::mem_read(uint32_t addr, uint32_t count, std::vector<uint8_t> &data)
{
    std::stringstream cmd;
    cmd << "MEM_READ 0x" << std::hex << addr << " " << std::dec << count;
    std::string resp;
    if (!send_command(cmd.str(), resp, 5000) || resp.rfind("OK ", 0) != 0) {
        return false;
    }
    std::string hex = resp.substr(3);
    return hex_str_to_bytes(hex, data);
}

bool JtagClient::mem_write(uint32_t addr, const std::vector<uint8_t> &data)
{
    std::string hex;
    bytes_to_hex_str(data.data(), data.size(), hex);
    std::stringstream cmd;
    cmd << "MEM_WRITE 0x" << std::hex << addr << " " << hex;
    std::string resp;
    return send_command(cmd.str(), resp, 5000) && (resp.rfind("OK", 0) == 0);
}

bool JtagClient::mem_read32(uint32_t addr, uint32_t &val)
{
    std::stringstream cmd;
    cmd << "MEM_READ32 0x" << std::hex << addr;
    std::string resp;
    if (!send_command(cmd.str(), resp) || resp.rfind("OK", 0) != 0) {
        return false;
    }
    val = (uint32_t)strtoul(resp.c_str() + 3, nullptr, 16);
    return true;
}

bool JtagClient::mem_write32(uint32_t addr, uint32_t val)
{
    std::stringstream cmd;
    cmd << "MEM_WRITE32 0x" << std::hex << addr << " 0x" << val;
    std::string resp;
    return send_command(cmd.str(), resp) && (resp.find("OK") != std::string::npos);
}

bool JtagClient::flash_erase(const std::string &sector_or_all)
{
    std::string cmd = "FLASH_ERASE " + sector_or_all;
    std::string resp;
    return send_command(cmd, resp, 10000) && (resp.find("OK") != std::string::npos);
}

bool JtagClient::flash_write(uint32_t addr, const std::vector<uint8_t> &data)
{
    std::string hex;
    bytes_to_hex_str(data.data(), data.size(), hex);
    std::stringstream cmd;
    cmd << "FLASH_WRITE 0x" << std::hex << addr << " " << hex;
    std::string resp;
    return send_command(cmd.str(), resp, 10000) && (resp.rfind("OK", 0) == 0);
}

bool JtagClient::flash_load_bin(uint32_t addr, const uint8_t *data, size_t size)
{
    if (m_fd == kInvalidJtagSocket || !data || size == 0) return false;

    std::stringstream cmd;
    cmd << "FLASH_LOAD_BIN 0x" << std::hex << addr << " " << std::dec << size << "\n";
    std::string cmd_str = cmd.str();

    if (sock_send_bytes(m_fd, cmd_str.c_str(), cmd_str.length()) <= 0) {
        return false;
    }

    // Wait for READY response
    std::string ack = read_line(4000);
    if (ack.find("READY") == std::string::npos) {
        return false;
    }

    // Send binary payload
    size_t written = 0;
    while (written < size) {
        if (!wait_for_ready(m_fd, true, 5000)) {
            return false;
        }
        auto n = sock_send_bytes(m_fd, data + written, size - written);
        if (n <= 0) {
            return false;
        }
        written += static_cast<size_t>(n);
    }

    // Read completion response
    std::string resp = read_line(5000);
    return (resp.find("OK FLASH_LOAD_BIN") != std::string::npos);
}

bool JtagClient::flash_verify(uint32_t addr, const std::vector<uint8_t> &data)
{
    std::string hex;
    bytes_to_hex_str(data.data(), data.size(), hex);
    std::stringstream cmd;
    cmd << "FLASH_VERIFY 0x" << std::hex << addr << " " << hex;
    std::string resp;
    return send_command(cmd.str(), resp, 10000) && (resp.find("OK MATCH") != std::string::npos);
}

bool JtagClient::flash_file(const std::string &filepath, uint32_t addr,
                            bool auto_reset, bool auto_run,
                            std::function<void(float, const std::string&)> progress_cb)
{
    std::ifstream file(filepath, std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        if (progress_cb) progress_cb(0.0f, "Error: Failed to open firmware file: " + filepath);
        return false;
    }

    std::streamsize file_size = file.tellg();
    file.seekg(0, std::ios::beg);

    if (file_size <= 0) {
        if (progress_cb) progress_cb(0.0f, "Error: Firmware file is empty.");
        return false;
    }

    std::vector<uint8_t> buffer(file_size);
    if (!file.read(reinterpret_cast<char*>(buffer.data()), file_size)) {
        if (progress_cb) progress_cb(0.0f, "Error: Failed to read firmware file.");
        return false;
    }
    file.close();

    if (progress_cb) progress_cb(0.05f, "Halting CPU via JTAG...");
    uint32_t halt_pc = 0;
    cpu_halt(halt_pc);

    if (progress_cb) progress_cb(0.15f, "Erasing Flash sectors...");
    flash_erase("ALL");

    if (progress_cb) progress_cb(0.30f, "Programming Flash memory (" + std::to_string(file_size) + " bytes)...");
    if (!flash_load_bin(addr, buffer.data(), buffer.size())) {
        // Fallback to chunked write if needed
        size_t chunk_size = 1024;
        for (size_t offset = 0; offset < buffer.size(); offset += chunk_size) {
            size_t len = std::min(chunk_size, buffer.size() - offset);
            std::vector<uint8_t> chunk(buffer.begin() + offset, buffer.begin() + offset + len);
            if (!flash_write(addr + offset, chunk)) {
                if (progress_cb) progress_cb(0.0f, "Error: Flash programming failed at 0x" + std::to_string(addr + offset));
                return false;
            }
            float p = 0.30f + 0.40f * ((float)(offset + len) / buffer.size());
            if (progress_cb) progress_cb(p, "Writing block...");
        }
    }

    if (progress_cb) progress_cb(0.75f, "Verifying Flash contents...");
    size_t verify_chunk = 1024;
    for (size_t offset = 0; offset < buffer.size(); offset += verify_chunk) {
        size_t len = std::min(verify_chunk, buffer.size() - offset);
        std::vector<uint8_t> chunk(buffer.begin() + offset, buffer.begin() + offset + len);
        if (!flash_verify(addr + offset, chunk)) {
            if (progress_cb) progress_cb(0.0f, "Error: Verification mismatch at 0x" + std::to_string(addr + offset));
            return false;
        }
    }

    if (auto_reset) {
        if (progress_cb) progress_cb(0.90f, "Resetting target MCU via JTAG...");
        uint32_t reset_pc = 0;
        cpu_reset(!auto_run, &reset_pc);
        if (auto_run) {
            if (progress_cb) progress_cb(1.0f, "CPU resumed. Target firmware running!");
        } else {
            if (progress_cb) progress_cb(1.0f, "CPU halted at reset vector 0x" + std::to_string(reset_pc));
        }
    } else {
        if (progress_cb) progress_cb(1.0f, "Flash successful! Target halted.");
    }

    return true;
}

bool JtagClient::cpu_halt(uint32_t &pc)
{
    std::string resp;
    if (!send_command("CPU_HALT", resp) || resp.rfind("OK", 0) != 0) {
        return false;
    }
    size_t pc_pos = resp.find("PC=0x");
    if (pc_pos != std::string::npos) {
        pc = (uint32_t)strtoul(resp.c_str() + pc_pos + 5, nullptr, 16);
    }
    return true;
}

bool JtagClient::cpu_resume()
{
    std::string resp;
    return send_command("CPU_RESUME", resp) && (resp.find("OK RUNNING") != std::string::npos);
}

bool JtagClient::cpu_reset(bool halt_after, uint32_t *pc)
{
    std::string cmd = halt_after ? "CPU_RESET HALT" : "CPU_RESET";
    std::string resp;
    if (!send_command(cmd, resp) || resp.rfind("OK", 0) != 0) {
        return false;
    }
    if (pc) {
        size_t pc_pos = resp.find("PC=0x");
        if (pc_pos != std::string::npos) {
            *pc = (uint32_t)strtoul(resp.c_str() + pc_pos + 5, nullptr, 16);
        }
    }
    return true;
}

bool JtagClient::cpu_step(uint32_t &pc)
{
    std::string resp;
    if (!send_command("CPU_STEP", resp) || resp.rfind("OK", 0) != 0) {
        return false;
    }
    size_t pc_pos = resp.find("PC=0x");
    if (pc_pos != std::string::npos) {
        pc = (uint32_t)strtoul(resp.c_str() + pc_pos + 5, nullptr, 16);
    }
    return true;
}

bool JtagClient::cpu_get_regs(CpuRegs &regs)
{
    memset(&regs, 0, sizeof(regs));
    std::string resp;
    if (!send_command("CPU_REGS", resp) || resp.rfind("OK", 0) != 0) {
        return false;
    }

    std::stringstream ss(resp.substr(3));
    std::string item;
    while (ss >> item) {
        size_t eq = item.find('=');
        if (eq == std::string::npos) continue;
        std::string key = item.substr(0, eq);
        std::string val_str = item.substr(eq + 1);
        uint32_t val = (uint32_t)strtoul(val_str.c_str(), nullptr, 0);

        if (key.rfind("R", 0) == 0 && key.length() >= 2) {
            int r_idx = atoi(key.c_str() + 1);
            if (r_idx >= 0 && r_idx < 16) {
                regs.r[r_idx] = val;
            }
        } else if (key == "XPSR") {
            regs.xpsr = val;
        } else if (key == "MSP") {
            regs.msp = val;
        } else if (key == "PSP") {
            regs.psp = val;
        } else if (key == "HALTED") {
            regs.halted = (val != 0);
        }
    }
    return true;
}

bool JtagClient::cpu_write_reg(int reg_num, uint32_t val)
{
    std::stringstream cmd;
    cmd << "CPU_WRITE_REG " << reg_num << " 0x" << std::hex << val;
    std::string resp;
    return send_command(cmd.str(), resp) && (resp.find("OK") != std::string::npos);
}
