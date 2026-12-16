#ifndef JLAYER_CLIENT_HPP
#define JLAYER_CLIENT_HPP

#include "jlayer_protocol.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32) || defined(WIN32)
  using jlayer_socket_t = std::uintptr_t;
  static constexpr jlayer_socket_t kInvalidJLayerSocket = static_cast<jlayer_socket_t>(~static_cast<std::uintptr_t>(0));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  using jlayer_socket_t = int;
  static constexpr jlayer_socket_t kInvalidJLayerSocket = -1;
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

/*
 * Thread-safe C++17 client for OmniPy Remote JTAG & Debug6 UART (JLayer v1)
 * Connects to TCP port 15554 (external to ESP32 Z-Layer port 15555).
 */
class JLayerClient
{
public:
    using Uart6Callback      = std::function<void(uint64_t next_seq, const uint8_t *data, size_t len)>;
    using CpuStoppedCallback = std::function<void(const JLayerRegs &regs)>;
    using RegWatchCallback   = std::function<void(const JLayerRegs &regs)>;
    using DisconnectCallback = std::function<void()>;

    JLayerClient();
    ~JLayerClient();

    JLayerClient(const JLayerClient &) = delete;
    JLayerClient &operator=(const JLayerClient &) = delete;

    /* Connection management */
    bool connect(const std::string &host = "127.0.0.1",
                 uint16_t port = JLAYER_DEFAULT_PORT,
                 int timeout_ms = 15000);
    void disconnect();
    bool isConnected() const { return m_connected.load(); }
    std::string lastError() const;

    /* Async event callbacks (invoked from reader thread) */
    void setUart6Callback(Uart6Callback cb);
    void setCpuStoppedCallback(CpuStoppedCallback cb);
    void setRegWatchCallback(RegWatchCallback cb);
    void setDisconnectCallback(DisconnectCallback cb);

    /* Low-level request/response */
    bool request(uint16_t cmd,
                 const std::vector<uint8_t> &payload,
                 std::vector<uint8_t> &out_response,
                 std::string &out_error,
                 int timeout_ms = 15000);

    /* Discovery & JTAG TAP scan */
    bool ping(std::string &out_reply);
    bool info(std::string &out_reply);
    bool scan(std::string &out_reply);

    /* Internal Flash programming (0x08000000 .. 0x081FFFFF) */
    bool flashEraseAll(std::string &out_reply);
    bool flashEraseSector(uint32_t sector, std::string &out_reply);
    bool flashEraseRange(uint32_t addr, uint32_t len, std::string &out_reply);
    bool flashWrite(uint32_t addr, const uint8_t *data, size_t len, uint32_t &out_written);
    bool flashVerifyCrc(uint32_t addr, uint32_t len, uint32_t &out_crc);
    bool flashRead(uint32_t addr, uint32_t len, std::vector<uint8_t> &out_bytes);
    bool flashRestore(std::string &out_reply);

    /* Cortex-M4 CPU execution & registers */
    bool halt(JLayerRegs &out_regs);
    bool run(std::string &out_reply);
    bool resetRun(std::string &out_reply);
    bool resetHalt(JLayerRegs &out_regs);
    bool step(uint32_t count, JLayerRegs &out_regs);
    bool readRegs(JLayerRegs &out_regs);
    bool writeReg(uint32_t reg_id, uint32_t value, std::string &out_reply);
    bool setRegWatch(uint32_t interval_ms, uint32_t &out_actual_ms);

    /* Hardware breakpoints */
    bool bpSet(uint32_t addr, uint32_t &out_aligned);
    bool bpDel(uint32_t addr, uint32_t &out_aligned);
    bool bpClear(std::string &out_reply);
    bool bpList(std::vector<uint32_t> &out_addrs);

    /* Arbitrary memory & peripheral registers */
    bool memRead(uint32_t addr, uint32_t len, std::vector<uint8_t> &out_bytes);
    bool memWrite(uint32_t addr, const uint8_t *data, size_t len, uint32_t &out_written);

    /* Debug6 UART (USART6 @ 0x40011400) */
    bool uart6Read(uint64_t since_seq, uint32_t max_len,
                   uint64_t &out_next_seq, std::vector<uint8_t> &out_bytes);
    bool uart6Subscribe(bool enable, bool include_history, uint64_t &out_cur_seq);
    bool uart6Write(const uint8_t *data, size_t len, uint32_t &out_written);
    bool uart6Clear(std::string &out_reply);

    /* Raw QEMU JTAG/DAP/Boundary-Scan passthrough */
    bool rawJtag(const std::string &cmd_line, std::string &out_reply);

    /* Formatting & utility helpers */
    static const char *stopReasonName(uint32_t reason);
    static std::string decodeXpsrFlags(uint32_t xpsr);
    static std::string formatRegs(const JLayerRegs &regs,
                                  const JLayerRegs *prev = nullptr,
                                  bool use_color = false);
    static std::string hexdump(uint32_t base_addr, const uint8_t *data, size_t len);
    static bool resolveRegId(const std::string &name_or_id, uint32_t &out_id);
    static bool hexToBytes(const std::string &hex, std::vector<uint8_t> &out);

private:
    struct PendingRequest {
        std::mutex mtx;
        std::condition_variable cv;
        bool done = false;
        uint8_t flags = 0;
        uint16_t cmd = 0;
        std::vector<uint8_t> payload;
        std::string transport_error;
    };

    void readerLoop();
    void dispatchEvent(uint16_t cmd, const std::vector<uint8_t> &payload);
    bool recvExact(uint8_t *buf, size_t len);
    bool sendAll(const uint8_t *buf, size_t len);
    void setLastError(const std::string &err);

    jlayer_socket_t m_fd = kInvalidJLayerSocket;
    std::atomic<bool> m_connected{false};
    std::atomic<bool> m_stopReader{false};
    std::thread m_readerThread;

    std::mutex m_sendMutex;
    std::mutex m_pendingMutex;
    std::map<uint16_t, std::shared_ptr<PendingRequest>> m_pending;
    uint16_t m_nextSeq = 1;

    mutable std::mutex m_errMutex;
    std::string m_lastError;

    std::mutex m_cbMutex;
    Uart6Callback m_uart6Cb;
    CpuStoppedCallback m_cpuStoppedCb;
    RegWatchCallback m_regWatchCb;
    DisconnectCallback m_disconnectCb;
};

#endif /* JLAYER_CLIENT_HPP */
