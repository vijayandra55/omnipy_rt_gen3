#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  #ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
    #define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
  #endif
  static inline int cli_strcasecmp(const char *a, const char *b) { return _stricmp(a, b); }
  static inline void cli_enable_vt_console()
  {
      HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
      DWORD mode = 0;
      if (hOut != INVALID_HANDLE_VALUE && GetConsoleMode(hOut, &mode)) {
          SetConsoleMode(hOut, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
      }
  }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <strings.h>
  static inline int cli_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }
  static inline void cli_enable_vt_console() {}
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "jtag_client.hpp"
#include "cli_menu.hpp"
#include "ini_file.h"
#include "lqfp100_pinout.hpp"

#include <iostream>
#include <fstream>
#include <iomanip>
#include <string>
#include <vector>
#include <cstring>

static void print_usage(const char *prog)
{
    std::cout << "Usage: " << prog << " [OPTIONS]\n\n"
              << "Options:\n"
              << "  -i, --ini <path>         Path to configuration INI file (default: config.ini / jtag.ini / qemu.ini)\n"
              << "  -h, --host <ip>          Target host IP (default: 127.0.0.1)\n"
              << "  -p, --port <port>        Target JTAG port (default: 4545)\n"
              << "  --sock <path>            Connect via Unix domain socket path\n"
              << "  -s, --scan               Scan JTAG bus and detect chained TAPs\n"
              << "  -b, --bsr                Scan Boundary Scan Register (GPIO pin states & 100-pin map)\n"
              << "  -f, --flash <file.bin>   Flash bare-metal firmware, verify, reset and run\n"
              << "  --addr <hex>             Target flash address for --flash (default: 0x08000000)\n"
              << "  --no-reset               Do not reset CPU after flashing\n"
              << "  --no-run                 Do not resume CPU after flashing (leave halted)\n"
              << "  --erase [sec|all]        Erase flash sector (0-23) or all flash\n"
              << "  --halt                   Halt Cortex-M4 CPU via JTAG\n"
              << "  --resume                 Resume Cortex-M4 CPU execution\n"
              << "  --reset [halt]           Reset target MCU (optional: halt at reset vector)\n"
              << "  --step                   Single-step one instruction\n"
              << "  --regs                   Dump Cortex-M4 CPU registers\n"
              << "  --read <addr> <count>    Read and display memory dump\n"
              << "  --write <addr> <val>     Write 32-bit word to memory address\n"
              << "  --extest <P> <pin> <val> Drive pin via Boundary Scan EXTEST (e.g. B 13 1)\n"
              << "  --extest-pin <pin> <val> Drive LQFP-100 pin number (1-100) via EXTEST\n"
              << "  --test-bsr, --test-pins  Run automated bi-directional scan test on all 100 pins\n"
              << "  --ping                   Test JTAG server connection latency\n"
              << "  --help                   Display this help message\n\n"
              << "If no action flags are provided, cli_jtag launches in interactive menu mode.\n";
}

int main(int argc, char *argv[])
{
    cli_enable_vt_console();
    std::string config_path = "";
    std::string host = "127.0.0.1";
    int port = 4545;
    std::string sock_path = "";
    uint32_t flash_addr = 0x08000000;
    bool auto_reset = true;
    bool auto_run = true;
    std::string default_firmware = "example/led_blink/blink.bin";

    // Check for -i or --ini argument first
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if ((arg == "-i" || arg == "--ini") && i + 1 < argc) {
            config_path = argv[++i];
            break;
        }
    }

    // Default candidate search if not explicitly specified
    if (config_path.empty()) {
        const char *candidates[] = {"config.ini", "jtag.ini", "qemu.ini", "gui/qemu.ini", nullptr};
        for (int c = 0; candidates[c]; ++c) {
            std::ifstream test(candidates[c]);
            if (test.good()) {
                config_path = candidates[c];
                break;
            }
        }
    }

    // Load defaults from selected ini file
    if (!config_path.empty()) {
        CIniFile ini;
        if (ini.OpenIniFile(config_path.c_str())) {
            // Check [CONNECTION] section (cli_jtag config.ini standard)
            std::string conn_host = ini.ReadString("CONNECTION", "host", "");
            if (!conn_host.empty()) {
                host = conn_host;
                port = ini.ReadInt("CONNECTION", "port", port);
                sock_path = ini.ReadString("CONNECTION", "socket_path", sock_path.c_str());
            } else {
                // Check [JTAG] section (e.g. in qemu.ini or jtag.ini)
                std::string jtag_host = ini.ReadString("JTAG", "Host", ini.ReadString("JTAG", "host", ""));
                if (!jtag_host.empty()) {
                    host = jtag_host;
                }
                port = ini.ReadInt("JTAG", "Port", ini.ReadInt("JTAG", "port", port));
                sock_path = ini.ReadString("JTAG", "SocketPath", ini.ReadString("JTAG", "socket_path", sock_path.c_str()));
            }

            // Trim whitespace from sock_path
            while (!sock_path.empty() && (sock_path.back() == ' ' || sock_path.back() == '\t' || sock_path.back() == '\r' || sock_path.back() == '\n')) {
                sock_path.pop_back();
            }

            std::string addr_str = ini.ReadString("FLASH", "target_address", "0x08000000");
            flash_addr = (uint32_t)strtoul(addr_str.c_str(), nullptr, 0);
            auto_reset = (ini.ReadInt("FLASH", "auto_reset", 1) != 0);
            auto_run = (ini.ReadInt("FLASH", "auto_run", 1) != 0);
            default_firmware = ini.ReadString("FLASH", "firmware_file", default_firmware.c_str());
            ini.CloseIniFile();
        }
    }

    enum Action {
        ACT_MENU,
        ACT_SCAN,
        ACT_BSR,
        ACT_FLASH,
        ACT_ERASE,
        ACT_HALT,
        ACT_RESUME,
        ACT_RESET,
        ACT_STEP,
        ACT_REGS,
        ACT_READ,
        ACT_WRITE,
        ACT_EXTEST,
        ACT_EXTEST_PIN,
        ACT_TEST_BSR,
        ACT_PING
    };

    Action action = ACT_MENU;
    std::string flash_file_arg = "";
    std::string erase_arg = "ALL";
    bool reset_halt_arg = false;
    uint32_t read_addr_arg = 0x08000000;
    int read_count_arg = 64;
    uint32_t write_addr_arg = 0x20000000;
    uint32_t write_val_arg = 0;
    char extest_port_arg = 'A';
    int extest_pin_arg = 0;
    int extest_pin_num_arg = 1;
    int extest_val_arg = 0;

    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "-i" || arg == "--ini") {
            if (i + 1 < argc) i++;
        } else if (arg == "-h" || arg == "--host") {
            if (i + 1 < argc) host = argv[++i];
        } else if (arg == "-p" || arg == "--port") {
            if (i + 1 < argc) port = atoi(argv[++i]);
        } else if (arg == "--sock") {
            if (i + 1 < argc) sock_path = argv[++i];
        } else if (arg == "--addr") {
            if (i + 1 < argc) flash_addr = (uint32_t)strtoul(argv[++i], nullptr, 0);
        } else if (arg == "--no-reset") {
            auto_reset = false;
        } else if (arg == "--no-run") {
            auto_run = false;
        } else if (arg == "-s" || arg == "--scan") {
            action = ACT_SCAN;
        } else if (arg == "-b" || arg == "--bsr") {
            action = ACT_BSR;
        } else if (arg == "-f" || arg == "--flash") {
            action = ACT_FLASH;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                flash_file_arg = argv[++i];
            }
        } else if (arg == "--erase") {
            action = ACT_ERASE;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                erase_arg = argv[++i];
            }
        } else if (arg == "--halt") {
            action = ACT_HALT;
        } else if (arg == "--resume") {
            action = ACT_RESUME;
        } else if (arg == "--reset") {
            action = ACT_RESET;
            if (i + 1 < argc && cli_strcasecmp(argv[i + 1], "halt") == 0) {
                reset_halt_arg = true;
                i++;
            }
        } else if (arg == "--step") {
            action = ACT_STEP;
        } else if (arg == "--regs") {
            action = ACT_REGS;
        } else if (arg == "--read") {
            action = ACT_READ;
            if (i + 1 < argc) read_addr_arg = (uint32_t)strtoul(argv[++i], nullptr, 0);
            if (i + 1 < argc) read_count_arg = atoi(argv[++i]);
        } else if (arg == "--write") {
            action = ACT_WRITE;
            if (i + 1 < argc) write_addr_arg = (uint32_t)strtoul(argv[++i], nullptr, 0);
            if (i + 1 < argc) write_val_arg = (uint32_t)strtoul(argv[++i], nullptr, 0);
        } else if (arg == "--extest") {
            action = ACT_EXTEST;
            if (i + 1 < argc) extest_port_arg = argv[++i][0];
            if (i + 1 < argc) extest_pin_arg = atoi(argv[++i]);
            if (i + 1 < argc) extest_val_arg = atoi(argv[++i]);
        } else if (arg == "--extest-pin") {
            action = ACT_EXTEST_PIN;
            if (i + 1 < argc) extest_pin_num_arg = atoi(argv[++i]);
            if (i + 1 < argc) extest_val_arg = atoi(argv[++i]);
        } else if (arg == "--test-bsr" || arg == "--test-pins") {
            action = ACT_TEST_BSR;
        } else if (arg == "--ping") {
            action = ACT_PING;
        } else if (arg == "--help") {
            print_usage(argv[0]);
            return 0;
        }
    }

    JtagClient client;
    bool connected = false;

    if (!sock_path.empty()) {
        connected = client.connect_unix(sock_path);
    } else {
        connected = client.connect(host, port);
    }

    if (!connected) {
        std::cerr << "\033[1;31m[ERROR] Failed to connect to JTAG server at "
                  << (sock_path.empty() ? (host + ":" + std::to_string(port)) : sock_path)
                  << "\033[0m\n";
        if (action != ACT_MENU) {
            return 1;
        }
    }

    // Execute requested command or launch menu
    switch (action) {
    case ACT_SCAN: {
        std::vector<JtagTap> taps;
        if (client.scan_jtag(taps)) {
            std::cout << "Discovered " << taps.size() << " JTAG TAPs in chain:\n";
            for (const auto &t : taps) {
                std::cout << "  TAP #" << t.index << ": " << t.name
                          << " (IDCODE: 0x" << std::hex << std::uppercase << std::setw(8)
                          << std::setfill('0') << t.idcode << std::dec
                          << ", IRLEN: " << t.irlen << ")\n";
            }
            return 0;
        }
        return 1;
    }
    case ACT_BSR: {
        std::vector<GpioPortState> ports;
        if (client.scan_bsr(ports)) {
            std::cout << "\033[1;32m================== BOUNDARY SCAN GPIO PORTS ==================\033[0m\n";
            for (const auto &p : ports) {
                std::cout << "  PORT " << p.port
                          << ": IDR=0x" << std::hex << std::setw(4) << std::setfill('0') << (p.idr & 0xFFFF)
                          << " ODR=0x" << std::setw(4) << (p.odr & 0xFFFF)
                          << " MODER=0x" << std::setw(8) << p.moder << std::dec << "\n";
            }
            std::cout << std::setfill(' ');
            std::cout << "\n\033[1;32m================== 100-PIN LQFP BOUNDARY SCAN MAP ==================\033[0m\n";
            std::cout << " PIN | NAME  | PORT.BIT | TYPE  | STATE    | DESCRIPTION\n";
            std::cout << "-----+-------+----------+-------+----------+---------------------------------\n";
            for (int i = 0; i < 100; i++) {
                const Lqfp100PinInfo *p = &g_lqfp100_pins[i];
                std::string type_str = "GPIO";
                std::string state_str = "---";
                if (p->type == PIN_TYPE_GPIO) {
                    int pidx = p->port - 'A';
                    if (pidx >= 0 && pidx < (int)ports.size()) {
                        bool high = (ports[pidx].idr & (1U << p->bit)) != 0;
                        state_str = high ? "\033[1;32mHIGH (1)\033[0m " : "\033[1;34mLOW  (0)\033[0m ";
                    }
                } else if (p->type == PIN_TYPE_POWER) {
                    type_str = "PWR";
                    state_str = "\033[1;33m+3.3V   \033[0m ";
                } else if (p->type == PIN_TYPE_GND) {
                    type_str = "GND";
                    state_str = "\033[1;30m0V (GND)\033[0m ";
                } else if (p->type == PIN_TYPE_RESET) {
                    type_str = "NRST";
                    state_str = "\033[1;35mRESET   \033[0m ";
                } else if (p->type == PIN_TYPE_VCAP) {
                    type_str = "VCAP";
                    state_str = "\033[1;33m1.2V    \033[0m ";
                } else if (p->type == PIN_TYPE_VREF) {
                    type_str = "VREF";
                    state_str = "\033[1;33mVREF+   \033[0m ";
                } else if (p->type == PIN_TYPE_BOOT) {
                    type_str = "BOOT";
                    state_str = "\033[1;37mBOOT0   \033[0m ";
                }

                std::stringstream pbit;
                if (p->port != '-') {
                    pbit << "P" << p->port << "." << std::setw(2) << std::left << p->bit;
                } else {
                    pbit << "  -  ";
                }

                std::cout << " " << std::setw(3) << std::right << p->pin_num << " | "
                          << std::setw(5) << std::left << p->name << " | "
                          << std::setw(8) << std::left << pbit.str() << " | "
                          << std::setw(5) << std::left << type_str << " | "
                          << state_str << "| "
                          << p->desc << "\n";
            }
            return 0;
        }
        return 1;
    }
    case ACT_FLASH: {
        if (flash_file_arg.empty()) {
            flash_file_arg = default_firmware;
        }
        std::cout << "[*] Flashing " << flash_file_arg << " to target at 0x"
                  << std::hex << std::uppercase << flash_addr << std::dec << "...\n";
        bool ok = client.flash_file(flash_file_arg, flash_addr, auto_reset, auto_run,
            [](float p, const std::string &msg) {
                std::cout << "  [" << (int)(p * 100) << "%] " << msg << "\n";
            });
        if (ok) {
            std::cout << "\033[1;32m[SUCCESS] Target programmed successfully!\033[0m\n";
            return 0;
        } else {
            std::cerr << "\033[1;31m[ERROR] Flash programming failed!\033[0m\n";
            return 1;
        }
    }
    case ACT_ERASE: {
        std::cout << "[*] Erasing flash: " << erase_arg << "...\n";
        if (client.flash_erase(erase_arg)) {
            std::cout << "\033[1;32m[OK] Flash erased successfully.\033[0m\n";
            return 0;
        }
        return 1;
    }
    case ACT_HALT: {
        uint32_t pc = 0;
        if (client.cpu_halt(pc)) {
            std::cout << "CPU halted at PC=0x" << std::hex << std::uppercase << pc << "\n";
            return 0;
        }
        return 1;
    }
    case ACT_RESUME: {
        if (client.cpu_resume()) {
            std::cout << "CPU resumed.\n";
            return 0;
        }
        return 1;
    }
    case ACT_RESET: {
        uint32_t pc = 0;
        if (client.cpu_reset(reset_halt_arg, &pc)) {
            std::cout << "Target reset" << (reset_halt_arg ? (" (halted at PC=0x" + std::to_string(pc) + ")") : "") << ".\n";
            return 0;
        }
        return 1;
    }
    case ACT_STEP: {
        uint32_t pc = 0;
        if (client.cpu_step(pc)) {
            std::cout << "Stepped to PC=0x" << std::hex << std::uppercase << pc << "\n";
            return 0;
        }
        return 1;
    }
    case ACT_REGS: {
        CpuRegs regs;
        if (client.cpu_get_regs(regs)) {
            std::cout << "Cortex-M4 Registers (" << (regs.halted ? "HALTED" : "RUNNING") << "):\n";
            for (int i = 0; i < 16; i++) {
                std::cout << "  R" << std::dec << std::left << std::setfill(' ') << std::setw(2) << i << " = 0x"
                          << std::hex << std::right << std::setfill('0') << std::setw(8) << std::uppercase << regs.r[i] << "\n";
            }
            std::cout << "  XPSR = 0x" << std::hex << std::right << std::setfill('0') << std::setw(8) << std::uppercase << regs.xpsr << "\n";
            std::cout << "  MSP  = 0x" << std::hex << std::right << std::setfill('0') << std::setw(8) << std::uppercase << regs.msp << "\n";
            std::cout << "  PSP  = 0x" << std::hex << std::right << std::setfill('0') << std::setw(8) << std::uppercase << regs.psp << "\n";
            std::cout << std::dec << std::setfill(' ');
            return 0;
        }
        return 1;
    }
    case ACT_READ: {
        std::vector<uint8_t> data;
        if (client.mem_read(read_addr_arg, read_count_arg, data)) {
            std::cout << "Memory dump 0x" << std::hex << std::uppercase << read_addr_arg << " (" << std::dec << data.size() << " bytes):\n";
            for (size_t i = 0; i < data.size(); i += 16) {
                std::cout << "  0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << (read_addr_arg + i) << ": ";
                for (size_t j = 0; j < 16; j++) {
                    if (i + j < data.size()) {
                        std::cout << std::hex << std::setw(2) << std::setfill('0') << std::uppercase << (int)data[i + j] << " ";
                    } else {
                        std::cout << "   ";
                    }
                }
                std::cout << "\n";
            }
            return 0;
        }
        return 1;
    }
    case ACT_WRITE: {
        if (client.mem_write32(write_addr_arg, write_val_arg)) {
            std::cout << "Wrote 0x" << std::hex << std::uppercase << write_val_arg
                      << " to 0x" << write_addr_arg << "\n";
            return 0;
        }
        return 1;
    }
    case ACT_EXTEST: {
        if (client.bsr_extest(extest_port_arg, extest_pin_arg, extest_val_arg)) {
            std::cout << "Driven GPIO" << (char)toupper(extest_port_arg) << extest_pin_arg << " to " << extest_val_arg << "\n";
            return 0;
        }
        return 1;
    }
    case ACT_EXTEST_PIN: {
        const Lqfp100PinInfo *p = lqfp100_get_by_pin(extest_pin_num_arg);
        if (!p) {
            std::cerr << "\033[1;31m[ERROR] Invalid pin number " << extest_pin_num_arg << " (valid: 1-100)\033[0m\n";
            return 1;
        }
        if (p->type != PIN_TYPE_GPIO) {
            std::cerr << "\033[1;31m[ERROR] Pin " << extest_pin_num_arg << " (" << p->name << ") is not a GPIO pin\033[0m\n";
            return 1;
        }
        if (client.bsr_extest_pin(extest_pin_num_arg, extest_val_arg)) {
            std::cout << "\033[1;32m[OK] Driven Pin " << extest_pin_num_arg << " (" << p->name
                      << ", P" << p->port << "." << p->bit << ") to " << extest_val_arg
                      << " via Boundary Scan EXTEST.\033[0m\n";
            return 0;
        }
        std::cerr << "\033[1;31m[ERROR] Boundary Scan EXTEST failed for pin " << extest_pin_num_arg << "\033[0m\n";
        return 1;
    }
    case ACT_TEST_BSR: {
        std::cout << "\033[1;36m[*] Running bi-directional Boundary Scan test on all 100 pins...\033[0m\n";
        int passed = 0;
        int failed = 0;
        int non_gpio = 0;
        bool ok = client.test_all_bsr_pins([&](int pin, const std::string &name, bool res, const std::string &detail) {
            if (detail.find("Non-GPIO") != std::string::npos) {
                non_gpio++;
                std::cout << "  Pin " << std::setw(3) << pin << " [" << std::setw(5) << std::left << name << "] "
                          << "\033[1;33m[SKIP]\033[0m " << detail << "\n";
            } else if (res) {
                passed++;
                std::cout << "  Pin " << std::setw(3) << pin << " [" << std::setw(5) << std::left << name << "] "
                          << "\033[1;32m[PASS]\033[0m " << detail << "\n";
            } else {
                failed++;
                std::cout << "  Pin " << std::setw(3) << pin << " [" << std::setw(5) << std::left << name << "] "
                          << "\033[1;31m[FAIL]\033[0m " << detail << "\n";
            }
        });
        std::cout << "--------------------------------------------------------------------------------\n";
        std::cout << "Test Summary: " << (passed + failed) << " GPIO pins tested ("
                  << passed << " PASSED, " << failed << " FAILED, " << non_gpio << " non-GPIO power/rst pins skipped)\n";
        if (ok) {
            std::cout << "\033[1;32m[SUCCESS] All Boundary Scan pin tests passed!\033[0m\n";
            return 0;
        } else {
            std::cout << "\033[1;31m[FAILURE] One or more pin tests failed.\033[0m\n";
            return 1;
        }
    }
    case ACT_PING: {
        double rtt = 0;
        if (client.ping(rtt)) {
            std::cout << "Ping OK, RTT=" << std::fixed << std::setprecision(2) << rtt << " ms\n";
            return 0;
        }
        return 1;
    }
    case ACT_MENU:
    default: {
        CliMenu menu(client, config_path);
        menu.run();
        return 0;
    }
    }

    return 0;
}
