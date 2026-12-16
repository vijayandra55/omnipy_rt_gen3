#ifndef JTAG_CLIENT_HPP
#define JTAG_CLIENT_HPP

#include <string>
#include <vector>
#include <cstdint>
#include <functional>

#if defined(_WIN32) || defined(WIN32)
  using jtag_socket_t = std::uintptr_t;
  static constexpr jtag_socket_t kInvalidJtagSocket = static_cast<jtag_socket_t>(~static_cast<std::uintptr_t>(0));
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  using jtag_socket_t = int;
  static constexpr jtag_socket_t kInvalidJtagSocket = -1;
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

struct JtagTap {
    int index;
    std::string name;
    uint32_t idcode;
    int irlen;
    std::string desc;
};

struct GpioPortState {
    char port;
    uint32_t idr;
    uint32_t odr;
    uint32_t moder;
};

struct CpuRegs {
    uint32_t r[16];
    uint32_t xpsr;
    uint32_t msp;
    uint32_t psp;
    bool halted;
};

class JtagClient {
public:
    JtagClient();
    ~JtagClient();

    bool connect(const std::string &host, int port);
    bool connect_unix(const std::string &socket_path);
    void disconnect();
    bool is_connected() const { return m_fd != kInvalidJtagSocket; }

    std::string get_host() const { return m_host; }
    int get_port() const { return m_port; }

    // Communication primitives
    bool send_command(const std::string &cmd, std::string &response, int timeout_ms = 4000);
    bool ping(double &rtt_ms);
    bool get_info(std::string &info);

    // JTAG Chain & TAP
    bool scan_jtag(std::vector<JtagTap> &taps);
    bool tap_reset();
    bool shift_ir(int tap, uint32_t ir, uint32_t &tdo);
    bool shift_dr(int tap, uint32_t dr, uint32_t &tdo);

    // CoreSight DAP
    bool dap_read_dp(uint32_t offset, uint32_t &val);
    bool dap_write_dp(uint32_t offset, uint32_t val);
    bool dap_read_ap(int ap, uint32_t offset, uint32_t &val);
    bool dap_write_ap(int ap, uint32_t offset, uint32_t val);

    // Boundary Scan (BSR)
    bool scan_bsr(std::vector<GpioPortState> &ports);
    bool bsr_extest(char port, int pin, int val);
    bool bsr_extest_pin(int pin_1_100, int val);
    bool bsr_float(char port, int pin);
    bool test_all_bsr_pins(std::function<void(int pin, const std::string &name, bool ok, const std::string &detail)> report_cb = nullptr);

    // Memory operations
    bool mem_read(uint32_t addr, uint32_t count, std::vector<uint8_t> &data);
    bool mem_write(uint32_t addr, const std::vector<uint8_t> &data);
    bool mem_read32(uint32_t addr, uint32_t &val);
    bool mem_write32(uint32_t addr, uint32_t val);

    // Flash operations
    bool flash_erase(const std::string &sector_or_all = "ALL");
    bool flash_write(uint32_t addr, const std::vector<uint8_t> &data);
    bool flash_load_bin(uint32_t addr, const uint8_t *data, size_t size);
    bool flash_verify(uint32_t addr, const std::vector<uint8_t> &data);
    bool flash_file(const std::string &filepath, uint32_t addr = 0x08000000,
                    bool auto_reset = true, bool auto_run = true,
                    std::function<void(float, const std::string&)> progress_cb = nullptr);

    // CPU Control
    bool cpu_halt(uint32_t &pc);
    bool cpu_resume();
    bool cpu_reset(bool halt_after = false, uint32_t *pc = nullptr);
    bool cpu_step(uint32_t &pc);
    bool cpu_get_regs(CpuRegs &regs);
    bool cpu_write_reg(int reg_num, uint32_t val);

private:
    jtag_socket_t m_fd;
    std::string m_host;
    int m_port;
    std::string m_socket_path;

    bool wait_for_ready(jtag_socket_t fd, bool write, int timeout_ms);
    std::string read_line(int timeout_ms = 4000);
};

#endif // JTAG_CLIENT_HPP
