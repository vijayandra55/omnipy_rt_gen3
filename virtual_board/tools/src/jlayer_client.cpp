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

#include "jlayer_client.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>

#if defined(_WIN32) || defined(WIN32)
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #include <windows.h>
  #ifdef _MSC_VER
    #pragma comment(lib, "ws2_32.lib")
  #endif
  static void ensure_jlayer_winsock()
  {
      static std::once_flag flag;
      std::call_once(flag, []() {
          WSADATA wsa;
          (void)WSAStartup(MAKEWORD(2, 2), &wsa);
      });
  }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <arpa/inet.h>
  #include <netdb.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <poll.h>
  #include <sys/socket.h>
  #include <unistd.h>
#endif

JLayerClient::JLayerClient() = default;

JLayerClient::~JLayerClient()
{
    disconnect();
}

void JLayerClient::setLastError(const std::string &err)
{
    std::lock_guard<std::mutex> lk(m_errMutex);
    m_lastError = err;
}

std::string JLayerClient::lastError() const
{
    std::lock_guard<std::mutex> lk(m_errMutex);
    return m_lastError;
}

void JLayerClient::setUart6Callback(Uart6Callback cb)
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    m_uart6Cb = std::move(cb);
}

void JLayerClient::setCpuStoppedCallback(CpuStoppedCallback cb)
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    m_cpuStoppedCb = std::move(cb);
}

void JLayerClient::setRegWatchCallback(RegWatchCallback cb)
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    m_regWatchCb = std::move(cb);
}

void JLayerClient::setDisconnectCallback(DisconnectCallback cb)
{
    std::lock_guard<std::mutex> lk(m_cbMutex);
    m_disconnectCb = std::move(cb);
}

bool JLayerClient::connect(const std::string &host, uint16_t port, int timeout_ms)
{
    disconnect();

#if defined(_WIN32) || defined(WIN32)
    ensure_jlayer_winsock();
#endif

    struct addrinfo hints;
    std::memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = nullptr;
    std::string port_str = std::to_string(port);
    int gai = ::getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
    if (gai != 0 || !res) {
#if defined(_WIN32) || defined(WIN32)
        setLastError(std::string("getaddrinfo failed: ") + ::gai_strerrorA(gai));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        setLastError(std::string("getaddrinfo failed: ") + ::gai_strerror(gai));
#endif
        return false;
    }

    jlayer_socket_t fd = kInvalidJLayerSocket;
    std::string connect_err = "Failed to connect";
    for (struct addrinfo *rp = res; rp != nullptr; rp = rp->ai_next) {
#if defined(_WIN32) || defined(WIN32)
        SOCKET cand = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (cand == INVALID_SOCKET) {
            connect_err = "WSA error " + std::to_string(WSAGetLastError());
            continue;
        }

        DWORD snd_to = static_cast<DWORD>(timeout_ms > 0 ? timeout_ms : 15000);
        ::setsockopt(cand, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char *>(&snd_to), sizeof(snd_to));

        if (::connect(cand, rp->ai_addr, static_cast<int>(rp->ai_addrlen)) == 0) {
            int one = 1;
            ::setsockopt(cand, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof(one));
            fd = static_cast<jlayer_socket_t>(cand);
            break;
        }
        connect_err = "WSA error " + std::to_string(WSAGetLastError());
        ::closesocket(cand);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        int cand = ::socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (cand < 0) {
            connect_err = std::strerror(errno);
            continue;
        }

        struct timeval tv;
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
        ::setsockopt(cand, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        if (::connect(cand, rp->ai_addr, rp->ai_addrlen) == 0) {
            int one = 1;
            ::setsockopt(cand, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
            fd = cand;
            break;
        }
        connect_err = std::strerror(errno);
        ::close(cand);
#endif
    }
    ::freeaddrinfo(res);

    if (fd == kInvalidJLayerSocket) {
        setLastError("Connect to " + host + ":" + port_str + " failed: " + connect_err);
        return false;
    }

    m_fd = fd;
    m_stopReader.store(false);
    m_connected.store(true);
    m_readerThread = std::thread(&JLayerClient::readerLoop, this);
    return true;
}

void JLayerClient::disconnect()
{
    m_stopReader.store(true);
    m_connected.store(false);

    if (m_fd != kInvalidJLayerSocket) {
#if defined(_WIN32) || defined(WIN32)
        ::shutdown(static_cast<SOCKET>(m_fd), SD_BOTH);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        ::shutdown(m_fd, SHUT_RDWR);
#endif
    }
    if (m_readerThread.joinable()) {
        if (m_readerThread.get_id() != std::this_thread::get_id()) {
            m_readerThread.join();
        } else {
            m_readerThread.detach();
        }
    }
    if (m_fd != kInvalidJLayerSocket) {
#if defined(_WIN32) || defined(WIN32)
        ::closesocket(static_cast<SOCKET>(m_fd));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        ::close(m_fd);
#endif
        m_fd = kInvalidJLayerSocket;
    }
}

bool JLayerClient::recvExact(uint8_t *buf, size_t len)
{
    size_t got = 0;
    while (got < len && !m_stopReader.load()) {
#if defined(_WIN32) || defined(WIN32)
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(static_cast<SOCKET>(m_fd), &rfds);
        struct timeval tv = { 0, 200000 };
        int pr = ::select(0, &rfds, nullptr, nullptr, &tv);
        if (pr == 0) {
            continue;
        }
        if (pr < 0) {
            return false;
        }
        int r = ::recv(static_cast<SOCKET>(m_fd),
                       reinterpret_cast<char *>(buf + got),
                       static_cast<int>(len - got), 0);
        if (r <= 0) {
            return false;
        }
        got += static_cast<size_t>(r);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        struct pollfd pfd;
        pfd.fd = m_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        int pr = ::poll(&pfd, 1, 200);
        if (pr == 0) {
            continue;
        }
        if (pr < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        ssize_t r = ::recv(m_fd, buf + got, len - got, 0);
        if (r <= 0) {
            if (r < 0 && errno == EINTR) continue;
            return false;
        }
        got += static_cast<size_t>(r);
#endif
    }
    return got == len;
}

bool JLayerClient::sendAll(const uint8_t *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
#if defined(_WIN32) || defined(WIN32)
        int w = ::send(static_cast<SOCKET>(m_fd),
                       reinterpret_cast<const char *>(buf + sent),
                       static_cast<int>(len - sent), 0);
        if (w <= 0) {
            int err = WSAGetLastError();
            if (w < 0 && (err == WSAEINTR || err == WSAEWOULDBLOCK)) {
                continue;
            }
            return false;
        }
        sent += static_cast<size_t>(w);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        ssize_t w = ::send(m_fd, buf + sent, len - sent, MSG_NOSIGNAL);
        if (w <= 0) {
            if (w < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
                continue;
            }
            return false;
        }
        sent += static_cast<size_t>(w);
#endif
    }
    return true;
}

void JLayerClient::readerLoop()
{
    while (!m_stopReader.load()) {
        JLayerHeader hdr;
        if (!recvExact(reinterpret_cast<uint8_t *>(&hdr), sizeof(hdr))) {
            break;
        }
        if (hdr.magic[0] != JLAYER_MAGIC_0 || hdr.magic[1] != JLAYER_MAGIC_1 ||
            hdr.version != JLAYER_VERSION || hdr.payload_len > JLAYER_MAX_PAYLOAD) {
            break;
        }

        std::vector<uint8_t> payload(hdr.payload_len);
        if (hdr.payload_len > 0) {
            if (!recvExact(payload.data(), hdr.payload_len)) {
                break;
            }
            if (hdr.crc32 != 0 && jlayer_crc32(payload.data(), payload.size()) != hdr.crc32) {
                continue;
            }
        }

        if (hdr.flags & JLAYER_FLAG_EVENT) {
            dispatchEvent(hdr.cmd, payload);
        } else {
            std::shared_ptr<PendingRequest> req;
            {
                std::lock_guard<std::mutex> lk(m_pendingMutex);
                auto it = m_pending.find(hdr.seq);
                if (it != m_pending.end()) {
                    req = it->second;
                    m_pending.erase(it);
                }
            }
            if (req) {
                {
                    std::lock_guard<std::mutex> lk(req->mtx);
                    req->flags = hdr.flags;
                    req->cmd = hdr.cmd;
                    req->payload = std::move(payload);
                    req->done = true;
                }
                req->cv.notify_all();
            }
        }
    }

    m_connected.store(false);

    /* Wake all pending requests with disconnect error */
    std::map<uint16_t, std::shared_ptr<PendingRequest>> leftover;
    {
        std::lock_guard<std::mutex> lk(m_pendingMutex);
        leftover.swap(m_pending);
    }
    for (auto &kv : leftover) {
        auto &req = kv.second;
        {
            std::lock_guard<std::mutex> lk(req->mtx);
            req->transport_error = "Connection closed";
            req->done = true;
        }
        req->cv.notify_all();
    }

    DisconnectCallback cb;
    {
        std::lock_guard<std::mutex> lk(m_cbMutex);
        cb = m_disconnectCb;
    }
    if (cb && !m_stopReader.load()) {
        cb();
    }
}

void JLayerClient::dispatchEvent(uint16_t cmd, const std::vector<uint8_t> &payload)
{
    if (cmd == JEVT_UART6_DATA && payload.size() >= sizeof(uint64_t)) {
        uint64_t seq = 0;
        std::memcpy(&seq, payload.data(), sizeof(uint64_t));
        Uart6Callback cb;
        {
            std::lock_guard<std::mutex> lk(m_cbMutex);
            cb = m_uart6Cb;
        }
        if (cb) {
            cb(seq, payload.data() + sizeof(uint64_t), payload.size() - sizeof(uint64_t));
        }
    } else if (cmd == JEVT_CPU_STOPPED && payload.size() >= sizeof(JLayerRegs)) {
        JLayerRegs regs{};
        std::memcpy(&regs, payload.data(), sizeof(JLayerRegs));
        CpuStoppedCallback cb;
        {
            std::lock_guard<std::mutex> lk(m_cbMutex);
            cb = m_cpuStoppedCb;
        }
        if (cb) {
            cb(regs);
        }
    } else if (cmd == JEVT_REG_WATCH && payload.size() >= sizeof(JLayerRegs)) {
        JLayerRegs regs{};
        std::memcpy(&regs, payload.data(), sizeof(JLayerRegs));
        RegWatchCallback cb;
        {
            std::lock_guard<std::mutex> lk(m_cbMutex);
            cb = m_regWatchCb;
        }
        if (cb) {
            cb(regs);
        }
    }
}

bool JLayerClient::request(uint16_t cmd,
                           const std::vector<uint8_t> &payload,
                           std::vector<uint8_t> &out_response,
                           std::string &out_error,
                           int timeout_ms)
{
    out_response.clear();
    out_error.clear();

    if (!m_connected.load() || m_fd == kInvalidJLayerSocket) {
        out_error = "Not connected";
        setLastError(out_error);
        return false;
    }

    auto pending = std::make_shared<PendingRequest>();
    uint16_t seq = 0;
    {
        std::lock_guard<std::mutex> lk(m_pendingMutex);
        seq = m_nextSeq++;
        if (m_nextSeq == 0) m_nextSeq = 1;
        m_pending[seq] = pending;
    }

    JLayerHeader hdr;
    hdr.magic[0] = JLAYER_MAGIC_0;
    hdr.magic[1] = JLAYER_MAGIC_1;
    hdr.version = JLAYER_VERSION;
    hdr.flags = 0;
    hdr.cmd = cmd;
    hdr.seq = seq;
    hdr.payload_len = static_cast<uint32_t>(payload.size());
    hdr.crc32 = payload.empty() ? 0 : jlayer_crc32(payload.data(), payload.size());

    bool sent_ok = false;
    {
        std::lock_guard<std::mutex> lk(m_sendMutex);
        sent_ok = sendAll(reinterpret_cast<const uint8_t *>(&hdr), sizeof(hdr));
        if (sent_ok && !payload.empty()) {
            sent_ok = sendAll(payload.data(), payload.size());
        }
    }

    if (!sent_ok) {
        {
            std::lock_guard<std::mutex> lk(m_pendingMutex);
            m_pending.erase(seq);
        }
        out_error = "Send failed";
        setLastError(out_error);
        return false;
    }

    std::unique_lock<std::mutex> lk(pending->mtx);
    bool completed = pending->cv.wait_for(
        lk, std::chrono::milliseconds(timeout_ms),
        [&]() { return pending->done; });

    if (!completed) {
        lk.unlock();
        std::lock_guard<std::mutex> plk(m_pendingMutex);
        m_pending.erase(seq);
        char msg[64];
        std::snprintf(msg, sizeof(msg), "Timed out waiting for response to cmd 0x%04X", cmd);
        out_error = msg;
        setLastError(out_error);
        return false;
    }

    if (!pending->transport_error.empty()) {
        out_error = pending->transport_error;
        setLastError(out_error);
        return false;
    }

    if (pending->flags & JLAYER_FLAG_ERROR) {
        out_error.assign(reinterpret_cast<const char *>(pending->payload.data()),
                         pending->payload.size());
        setLastError(out_error);
        return false;
    }

    out_response = std::move(pending->payload);
    return true;
}

/* ============================================================================
 * High-Level JLayer v1 Commands
 * ============================================================================ */

bool JLayerClient::ping(std::string &out_reply)
{
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_PING, {}, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::info(std::string &out_reply)
{
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_INFO, {}, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::scan(std::string &out_reply)
{
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_JTAG_SCAN, {}, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::flashEraseAll(std::string &out_reply)
{
    std::vector<uint8_t> req(9, 0);
    req[0] = 0;
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_FLASH_ERASE, req, resp, err, 20000)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::flashEraseSector(uint32_t sector, std::string &out_reply)
{
    std::vector<uint8_t> req(9, 0);
    req[0] = 1;
    std::memcpy(req.data() + 1, &sector, 4);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_FLASH_ERASE, req, resp, err, 20000)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::flashEraseRange(uint32_t addr, uint32_t len, std::string &out_reply)
{
    std::vector<uint8_t> req(9, 0);
    req[0] = 2;
    std::memcpy(req.data() + 1, &addr, 4);
    std::memcpy(req.data() + 5, &len, 4);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_FLASH_ERASE, req, resp, err, 20000)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::flashWrite(uint32_t addr, const uint8_t *data, size_t len, uint32_t &out_written)
{
    std::vector<uint8_t> req(4 + len);
    std::memcpy(req.data(), &addr, 4);
    if (len > 0 && data) {
        std::memcpy(req.data() + 4, data, len);
    }
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_FLASH_WRITE, req, resp, err, 30000)) return false;
    if (resp.size() < 4) {
        setLastError("Short FLASH_WRITE response");
        return false;
    }
    std::memcpy(&out_written, resp.data(), 4);
    return true;
}

bool JLayerClient::flashVerifyCrc(uint32_t addr, uint32_t len, uint32_t &out_crc)
{
    std::vector<uint8_t> req(8);
    std::memcpy(req.data(), &addr, 4);
    std::memcpy(req.data() + 4, &len, 4);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_FLASH_VERIFY, req, resp, err)) return false;
    if (resp.size() < 4) {
        setLastError("Short FLASH_VERIFY response");
        return false;
    }
    std::memcpy(&out_crc, resp.data(), 4);
    return true;
}

bool JLayerClient::flashRead(uint32_t addr, uint32_t len, std::vector<uint8_t> &out_bytes)
{
    std::vector<uint8_t> req(8);
    std::memcpy(req.data(), &addr, 4);
    std::memcpy(req.data() + 4, &len, 4);
    std::string err;
    return request(JCMD_FLASH_READ, req, out_bytes, err);
}

bool JLayerClient::flashRestore(std::string &out_reply)
{
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_FLASH_RESTORE, {}, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::halt(JLayerRegs &out_regs)
{
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_CPU_HALT, {}, resp, err)) return false;
    if (resp.size() < sizeof(JLayerRegs)) {
        setLastError("Short CPU_HALT register payload");
        return false;
    }
    std::memcpy(&out_regs, resp.data(), sizeof(JLayerRegs));
    return true;
}

bool JLayerClient::run(std::string &out_reply)
{
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_CPU_RUN, {}, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::resetRun(std::string &out_reply)
{
    std::vector<uint8_t> req(1, 0);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_CPU_RESET, req, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::resetHalt(JLayerRegs &out_regs)
{
    std::vector<uint8_t> req(1, 1);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_CPU_RESET, req, resp, err)) return false;
    if (resp.size() < sizeof(JLayerRegs)) {
        setLastError("Short CPU_RESET(HALT) register payload");
        return false;
    }
    std::memcpy(&out_regs, resp.data(), sizeof(JLayerRegs));
    return true;
}

bool JLayerClient::step(uint32_t count, JLayerRegs &out_regs)
{
    if (count == 0) count = 1;
    std::vector<uint8_t> req(4);
    std::memcpy(req.data(), &count, 4);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_CPU_STEP, req, resp, err, 20000)) return false;
    if (resp.size() < sizeof(JLayerRegs)) {
        setLastError("Short CPU_STEP register payload");
        return false;
    }
    std::memcpy(&out_regs, resp.data(), sizeof(JLayerRegs));
    return true;
}

bool JLayerClient::readRegs(JLayerRegs &out_regs)
{
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_CPU_REGS_READ, {}, resp, err)) return false;
    if (resp.size() < sizeof(JLayerRegs)) {
        setLastError("Short CPU_REGS_READ register payload");
        return false;
    }
    std::memcpy(&out_regs, resp.data(), sizeof(JLayerRegs));
    return true;
}

bool JLayerClient::writeReg(uint32_t reg_id, uint32_t value, std::string &out_reply)
{
    std::vector<uint8_t> req(8);
    std::memcpy(req.data(), &reg_id, 4);
    std::memcpy(req.data() + 4, &value, 4);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_CPU_REG_WRITE, req, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::setRegWatch(uint32_t interval_ms, uint32_t &out_actual_ms)
{
    std::vector<uint8_t> req(4);
    std::memcpy(req.data(), &interval_ms, 4);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_REG_WATCH, req, resp, err)) return false;
    if (resp.size() < 4) {
        setLastError("Short REG_WATCH response");
        return false;
    }
    std::memcpy(&out_actual_ms, resp.data(), 4);
    return true;
}

bool JLayerClient::bpSet(uint32_t addr, uint32_t &out_aligned)
{
    std::vector<uint8_t> req(4);
    std::memcpy(req.data(), &addr, 4);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_BP_SET, req, resp, err)) return false;
    if (resp.size() < 4) {
        setLastError("Short BP_SET response");
        return false;
    }
    std::memcpy(&out_aligned, resp.data(), 4);
    return true;
}

bool JLayerClient::bpDel(uint32_t addr, uint32_t &out_aligned)
{
    std::vector<uint8_t> req(4);
    std::memcpy(req.data(), &addr, 4);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_BP_DEL, req, resp, err)) return false;
    if (resp.size() < 4) {
        setLastError("Short BP_DEL response");
        return false;
    }
    std::memcpy(&out_aligned, resp.data(), 4);
    return true;
}

bool JLayerClient::bpClear(std::string &out_reply)
{
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_BP_CLEAR, {}, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::bpList(std::vector<uint32_t> &out_addrs)
{
    out_addrs.clear();
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_BP_LIST, {}, resp, err)) return false;
    if (resp.size() < 4) return true;
    uint32_t count = 0;
    std::memcpy(&count, resp.data(), 4);
    for (uint32_t i = 0; i < count; ++i) {
        size_t off = 4 + static_cast<size_t>(i) * 4;
        if (off + 4 <= resp.size()) {
            uint32_t a = 0;
            std::memcpy(&a, resp.data() + off, 4);
            out_addrs.push_back(a);
        }
    }
    return true;
}

bool JLayerClient::memRead(uint32_t addr, uint32_t len, std::vector<uint8_t> &out_bytes)
{
    std::vector<uint8_t> req(8);
    std::memcpy(req.data(), &addr, 4);
    std::memcpy(req.data() + 4, &len, 4);
    std::string err;
    return request(JCMD_MEM_READ, req, out_bytes, err);
}

bool JLayerClient::memWrite(uint32_t addr, const uint8_t *data, size_t len, uint32_t &out_written)
{
    std::vector<uint8_t> req(4 + len);
    std::memcpy(req.data(), &addr, 4);
    if (len > 0 && data) {
        std::memcpy(req.data() + 4, data, len);
    }
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_MEM_WRITE, req, resp, err)) return false;
    if (resp.size() < 4) {
        setLastError("Short MEM_WRITE response");
        return false;
    }
    std::memcpy(&out_written, resp.data(), 4);
    return true;
}

bool JLayerClient::uart6Read(uint64_t since_seq, uint32_t max_len,
                             uint64_t &out_next_seq, std::vector<uint8_t> &out_bytes)
{
    out_bytes.clear();
    std::vector<uint8_t> req(12);
    std::memcpy(req.data(), &since_seq, 8);
    std::memcpy(req.data() + 8, &max_len, 4);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_UART6_READ, req, resp, err)) return false;
    if (resp.size() < 8) {
        setLastError("Short UART6_READ response");
        return false;
    }
    std::memcpy(&out_next_seq, resp.data(), 8);
    out_bytes.assign(resp.begin() + 8, resp.end());
    return true;
}

bool JLayerClient::uart6Subscribe(bool enable, bool include_history, uint64_t &out_cur_seq)
{
    std::vector<uint8_t> req = {
        static_cast<uint8_t>(enable ? 1 : 0),
        static_cast<uint8_t>(include_history ? 1 : 0),
    };
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_UART6_SUBSCRIBE, req, resp, err)) return false;
    if (resp.size() < 8) {
        setLastError("Short UART6_SUBSCRIBE response");
        return false;
    }
    std::memcpy(&out_cur_seq, resp.data(), 8);
    return true;
}

bool JLayerClient::uart6Write(const uint8_t *data, size_t len, uint32_t &out_written)
{
    std::vector<uint8_t> req(data, data + len);
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_UART6_WRITE, req, resp, err)) return false;
    if (resp.size() < 4) {
        setLastError("Short UART6_WRITE response");
        return false;
    }
    std::memcpy(&out_written, resp.data(), 4);
    return true;
}

bool JLayerClient::uart6Clear(std::string &out_reply)
{
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_UART6_CLEAR, {}, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

bool JLayerClient::rawJtag(const std::string &cmd_line, std::string &out_reply)
{
    std::vector<uint8_t> req(cmd_line.begin(), cmd_line.end());
    std::vector<uint8_t> resp;
    std::string err;
    if (!request(JCMD_RAW_JTAG, req, resp, err)) return false;
    out_reply.assign(reinterpret_cast<const char *>(resp.data()), resp.size());
    return true;
}

/* ============================================================================
 * Formatting & Utility Helpers
 * ============================================================================ */

const char *JLayerClient::stopReasonName(uint32_t reason)
{
    switch (reason) {
    case JSTOP_RUNNING:    return "RUNNING";
    case JSTOP_HALTED:     return "HALTED";
    case JSTOP_STEP:       return "STEP";
    case JSTOP_BREAKPOINT: return "BREAKPOINT";
    case JSTOP_RESET:      return "RESET";
    default:               return "UNKNOWN";
    }
}

std::string JLayerClient::decodeXpsrFlags(uint32_t xpsr)
{
    char flags[8];
    flags[0] = (xpsr & (1U << 31)) ? 'N' : 'n';
    flags[1] = (xpsr & (1U << 30)) ? 'Z' : 'z';
    flags[2] = (xpsr & (1U << 29)) ? 'C' : 'c';
    flags[3] = (xpsr & (1U << 28)) ? 'V' : 'v';
    flags[4] = (xpsr & (1U << 27)) ? 'Q' : 'q';
    flags[5] = (xpsr & (1U << 24)) ? 'T' : 't';
    flags[6] = '\0';
    char out[48];
    std::snprintf(out, sizeof(out), "%s IPSR=%u", flags, xpsr & 0x1FFU);
    return out;
}

std::string JLayerClient::formatRegs(const JLayerRegs &regs,
                                     const JLayerRegs *prev,
                                     bool use_color)
{
    auto fmtVal = [&](const char *name, uint32_t val, bool has_prev, uint32_t old_val) -> std::string {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%-4s=0x%08X", name, val);
        bool changed = has_prev && (old_val != val);
        if (changed) {
            if (use_color) {
                return std::string("\033[1;33m") + buf + "*\033[0m";
            }
            return std::string(buf) + "*";
        }
        return std::string(buf) + " ";
    };

    static const char *kLabels[16] = {
        "R0", "R1", "R2", "R3",
        "R4", "R5", "R6", "R7",
        "R8", "R9", "R10", "R11",
        "R12", "SP", "LR", "PC",
    };

    std::ostringstream oss;
    char hdr[160];
    std::snprintf(hdr, sizeof(hdr),
                  "CPU: %s (%s)  PC=0x%08X  INSN=0x%08X  xPSR=0x%08X [%s]",
                  regs.halted ? "HALTED" : "RUNNING",
                  stopReasonName(regs.stop_reason),
                  regs.r[15], regs.insn, regs.xpsr,
                  decodeXpsrFlags(regs.xpsr).c_str());
    oss << hdr << "\n";

    for (int row = 0; row < 16; row += 4) {
        oss << "  ";
        for (int c = 0; c < 4; ++c) {
            int idx = row + c;
            if (c > 0) oss << "  ";
            oss << fmtVal(kLabels[idx], regs.r[idx], prev != nullptr, prev ? prev->r[idx] : 0);
        }
        oss << "\n";
    }
    oss << "  "
        << fmtVal("MSP", regs.msp, prev != nullptr, prev ? prev->msp : 0) << "  "
        << fmtVal("PSP", regs.psp, prev != nullptr, prev ? prev->psp : 0) << "  "
        << fmtVal("PMK", regs.primask, prev != nullptr, prev ? prev->primask : 0) << "  "
        << fmtVal("CTL", regs.control, prev != nullptr, prev ? prev->control : 0);
    return oss.str();
}

std::string JLayerClient::hexdump(uint32_t base_addr, const uint8_t *data, size_t len)
{
    std::ostringstream oss;
    for (size_t off = 0; off < len; off += 16) {
        char addr_buf[24];
        std::snprintf(addr_buf, sizeof(addr_buf), "0x%08X: ", base_addr + static_cast<uint32_t>(off));
        oss << addr_buf;

        std::string ascii;
        for (size_t i = 0; i < 16; ++i) {
            if (off + i < len) {
                uint8_t b = data[off + i];
                char hb[4];
                std::snprintf(hb, sizeof(hb), "%02x", b);
                oss << hb;
                ascii.push_back((b >= 32 && b < 127) ? static_cast<char>(b) : '.');
            } else {
                oss << "  ";
            }
            if (i + 1 < 16) oss << ' ';
        }
        oss << "  |" << ascii << "|";
        if (off + 16 < len) oss << "\n";
    }
    return oss.str();
}

bool JLayerClient::resolveRegId(const std::string &name_or_id, uint32_t &out_id)
{
    std::string low = name_or_id;
    std::transform(low.begin(), low.end(), low.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    if (low == "sp" || low == "r13") { out_id = 13; return true; }
    if (low == "lr" || low == "r14") { out_id = 14; return true; }
    if (low == "pc" || low == "r15") { out_id = 15; return true; }
    if (low == "xpsr")               { out_id = 16; return true; }
    if (low.size() >= 2 && low[0] == 'r') {
        char *end = nullptr;
        unsigned long v = std::strtoul(low.c_str() + 1, &end, 10);
        if (end && *end == '\0' && v <= 15) {
            out_id = static_cast<uint32_t>(v);
            return true;
        }
    }
    char *end = nullptr;
    unsigned long v = std::strtoul(low.c_str(), &end, 0);
    if (end && *end == '\0' && v <= 16) {
        out_id = static_cast<uint32_t>(v);
        return true;
    }
    return false;
}

bool JLayerClient::hexToBytes(const std::string &hex, std::vector<uint8_t> &out)
{
    out.clear();
    if (hex.size() % 2 != 0) return false;
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = nib(hex[i]);
        int lo = nib(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return true;
}
