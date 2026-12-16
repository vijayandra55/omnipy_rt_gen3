#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  /* POSIX / Linux */
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "cli_menu.hpp"
#include "ini_file.h"
#include "lqfp100_pinout.hpp"

#include <iostream>
#include <iomanip>
#include <sstream>
#include <algorithm>
#include <cstdio>
#include <cstdlib>

CliMenu::CliMenu(JtagClient &client, const std::string &config_path)
    : m_client(client),
      m_config_path(config_path),
      m_default_firmware("example/led_blink/blink.bin"),
      m_default_target_addr(0x08000000),
      m_default_auto_reset(true),
      m_default_auto_run(true)
{
    load_config();
}

void CliMenu::load_config()
{
    CIniFile ini;
    if (ini.OpenIniFile(m_config_path.c_str())) {
        m_default_firmware = ini.ReadString("FLASH", "firmware_file", m_default_firmware.c_str());
        std::string addr_str = ini.ReadString("FLASH", "target_address", "0x08000000");
        m_default_target_addr = (uint32_t)strtoul(addr_str.c_str(), nullptr, 0);
        m_default_auto_reset = (ini.ReadInt("FLASH", "auto_reset", 1) != 0);
        m_default_auto_run = (ini.ReadInt("FLASH", "auto_run", 1) != 0);
        ini.CloseIniFile();
    }
}

void CliMenu::save_config()
{
    CIniFile ini;
    ini.OpenIniFile(m_config_path.c_str());
    ini.WriteString("CONNECTION", "host", (char*)m_client.get_host().c_str());
    ini.WriteInt("CONNECTION", "port", m_client.get_port());
    ini.WriteString("FLASH", "firmware_file", (char*)m_default_firmware.c_str());
    char addr_buf[32];
    snprintf(addr_buf, sizeof(addr_buf), "0x%08X", m_default_target_addr);
    ini.WriteString("FLASH", "target_address", addr_buf);
    ini.WriteInt("FLASH", "auto_reset", m_default_auto_reset ? 1 : 0);
    ini.WriteInt("FLASH", "auto_run", m_default_auto_run ? 1 : 0);
    ini.WriteIniFile(m_config_path.c_str());
    ini.CloseIniFile();
}

std::string CliMenu::read_input_line(const std::string &prompt) const
{
    std::cout << prompt;
    std::string line;
    std::getline(std::cin, line);
    size_t first = line.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    size_t last = line.find_last_not_of(" \t\r\n");
    return line.substr(first, (last - first + 1));
}

int CliMenu::read_input_int(const std::string &prompt, int default_val) const
{
    std::string str = read_input_line(prompt + " [" + std::to_string(default_val) + "]: ");
    if (str.empty()) return default_val;
    try {
        return std::stoi(str, nullptr, 0);
    } catch (...) {
        return default_val;
    }
}

uint32_t CliMenu::read_input_hex(const std::string &prompt, uint32_t default_val) const
{
    std::stringstream ss;
    ss << "0x" << std::hex << std::uppercase << default_val;
    std::string str = read_input_line(prompt + " [" + ss.str() + "]: ");
    if (str.empty()) return default_val;
    try {
        return (uint32_t)strtoul(str.c_str(), nullptr, 0);
    } catch (...) {
        return default_val;
    }
}

void CliMenu::print_header() const
{
    std::cout << "\033[1;36m";
    std::cout << "================================================================================\n";
    std::cout << "    STM32F4 JTAG / DAP & Boundary Scan Programming CLI (cli_jtag)              \n";
    std::cout << "================================================================================\n";
    std::cout << "\033[0m";

    std::cout << "  Target Host  : \033[1;33m" << m_client.get_host() << ":" << m_client.get_port() << "\033[0m\n";
    std::cout << "  JTAG Server  : ";
    if (m_client.is_connected()) {
        std::cout << "\033[1;32m[CONNECTED]\033[0m\n";
    } else {
        std::cout << "\033[1;31m[DISCONNECTED]\033[0m\n";
    }
    std::cout << "--------------------------------------------------------------------------------\n";
}

void CliMenu::print_menu() const
{
    std::cout << "\033[1;37m";
    std::cout << "  [1]  Scan JTAG Chain & Detect TAPs (IDCODE verification)\n";
    std::cout << "  [2]  Boundary Scan (Scan GPIO Ports A-I & 100-pin LQFP map)\n";
    std::cout << "  [3]  Boundary Scan EXTEST (Drive GPIO pin by Port/Bit)\n";
    std::cout << "  [3p] Boundary Scan EXTEST (Drive LQFP-100 pin number 1-100)\n";
    std::cout << "  [4]  CPU Status & Register Dump (R0-R15, XPSR, MSP, PSP)\n";
    std::cout << "  [5]  CPU Execution Control (Halt / Resume / Step / Reset)\n";
    std::cout << "  [6]  Memory Read & Hex Dump\n";
    std::cout << "  [7]  Memory Write 32-bit Word\n";
    std::cout << "  [8]  Flash Bare-Metal Firmware (Erase -> Write -> Verify -> Reset -> Run)\n";
    std::cout << "  [9]  Erase Flash (Sector or Full Chip)\n";
    std::cout << "  [10] CoreSight DAP Inspection (DP / AHB-AP registers)\n";
    std::cout << "  [11] Ping & Connection Latency Test\n";
    std::cout << "  [12] Change Target Host / Port\n";
    std::cout << "  [13] Test All 100 Boundary Scan Pins (Bi-Directional Scan & Verification)\n";
    std::cout << "  [h]  Show Menu / Help\n";
    std::cout << "  [q]  Exit CLI\n";
    std::cout << "\033[0m";
    std::cout << "--------------------------------------------------------------------------------\n";
}

void CliMenu::run()
{
    print_header();
    print_menu();

    while (true) {
        std::string choice = read_input_line("cli_jtag> ");
        if (choice.empty()) continue;

        if (choice == "q" || choice == "quit" || choice == "exit") {
            std::cout << "Exiting cli_jtag. Goodbye!\n";
            break;
        } else if (choice == "h" || choice == "help" || choice == "?") {
            print_menu();
        } else if (choice == "1") {
            action_scan_jtag();
        } else if (choice == "2") {
            action_scan_bsr();
        } else if (choice == "3") {
            action_bsr_extest();
        } else if (choice == "3p" || choice == "3P") {
            action_bsr_extest_pin();
        } else if (choice == "4") {
            action_show_cpu_regs();
        } else if (choice == "5") {
            action_cpu_control();
        } else if (choice == "6") {
            action_mem_read();
        } else if (choice == "7") {
            action_mem_write();
        } else if (choice == "8") {
            action_flash_firmware();
        } else if (choice == "9") {
            action_flash_erase();
        } else if (choice == "10") {
            action_dap_access();
        } else if (choice == "11") {
            action_ping();
        } else if (choice == "12") {
            action_change_target();
        } else if (choice == "13" || choice == "test" || choice == "test-bsr") {
            action_test_all_pins();
        } else {
            std::cout << "\033[1;31m[ERROR] Unknown command '" << choice << "'. Type 'h' for help.\033[0m\n";
        }
    }
}

bool CliMenu::action_scan_jtag()
{
    std::cout << "\n[*] Scanning JTAG bus on target...\n";
    std::vector<JtagTap> taps;
    if (!m_client.scan_jtag(taps)) {
        std::cout << "\033[1;31m[ERROR] Failed to scan JTAG bus. Check connection.\033[0m\n";
        return false;
    }

    std::cout << "\033[1;32m================== JTAG SCAN CHAIN DISCOVERY ==================\033[0m\n";
    std::cout << "  Found " << taps.size() << " TAP controllers in scan chain:\n\n";
    for (const auto &t : taps) {
        std::cout << "  \033[1;33mTAP #" << t.index << "\033[0m: \033[1;37m" << t.name << "\033[0m\n";
        std::cout << "    IDCODE : \033[1;36m0x" << std::hex << std::setw(8) << std::setfill('0')
                  << std::uppercase << t.idcode << std::dec << "\033[0m\n";
        std::cout << "    IR Len : " << t.irlen << " bits\n";
        std::cout << "    Desc   : " << t.desc << "\n\n";
    }
    return true;
}

bool CliMenu::action_scan_bsr()
{
    std::cout << "\n[*] Scanning Boundary Scan Register (BSR) pins across GPIO ports...\n";
    std::vector<GpioPortState> ports;
    if (!m_client.scan_bsr(ports)) {
        std::cout << "\033[1;31m[ERROR] Failed to scan Boundary Scan Register.\033[0m\n";
        return false;
    }

    std::cout << "\033[1;32m================== BOUNDARY SCAN PIN STATES ==================\033[0m\n";
    std::cout << "  PORT | IDR (Input) | ODR (Output) | MODER (Config) | Active Pins (0-15)\n";
    std::cout << "  -----+-------------+--------------+----------------+--------------------\n";

    for (const auto &p : ports) {
        std::stringstream ss_idr, ss_odr, ss_mod;
        ss_idr << "0x" << std::hex << std::setw(4) << std::setfill('0') << std::uppercase << (p.idr & 0xFFFF);
        ss_odr << "0x" << std::hex << std::setw(4) << std::setfill('0') << std::uppercase << (p.odr & 0xFFFF);
        ss_mod << "0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << p.moder;

        std::string pin_levels = "";
        for (int b = 15; b >= 0; b--) {
            pin_levels.push_back((p.idr & (1U << b)) ? '1' : '0');
            if (b % 4 == 0 && b != 0) pin_levels.push_back('.');
        }

        std::cout << "   " << p.port << "   |   " << ss_idr.str() << "    |    "
                  << ss_odr.str() << "    |   " << ss_mod.str() << "   | " << pin_levels << "\n";
    }
    std::cout << "--------------------------------------------------------------------------------\n";

    std::string show_all = read_input_line("Show detailed 100-pin LQFP map? [Y/n]: ");
    if (show_all.empty() || tolower(show_all[0]) == 'y') {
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
        std::cout << "--------------------------------------------------------------------------------\n";
    }

    return true;
}

bool CliMenu::action_bsr_extest()
{
    std::string port_str = read_input_line("Target GPIO Port [A-I]: ");
    if (port_str.empty()) return false;
    char port = toupper(port_str[0]);
    if (port < 'A' || port > 'I') {
        std::cout << "\033[1;31m[ERROR] Invalid port. Must be between A and I.\033[0m\n";
        return false;
    }

    int pin = read_input_int("Pin number [0-15]", 0);
    int val = read_input_int("Pin logic level [0 or 1]", 1);

    if (m_client.bsr_extest(port, pin, val)) {
        std::cout << "\033[1;32m[OK] Successfully driven GPIO" << port << " pin " << pin << " to " << val << " via Boundary Scan EXTEST.\033[0m\n";
        return true;
    } else {
        std::cout << "\033[1;31m[ERROR] Boundary scan EXTEST operation failed.\033[0m\n";
        return false;
    }
}

bool CliMenu::action_bsr_extest_pin()
{
    int pin_num = read_input_int("Target LQFP-100 Pin Number [1-100]", 1);
    const Lqfp100PinInfo *p = lqfp100_get_by_pin(pin_num);
    if (!p) {
        std::cout << "\033[1;31m[ERROR] Invalid pin number " << pin_num << " (valid: 1-100).\033[0m\n";
        return false;
    }
    if (p->type != PIN_TYPE_GPIO) {
        std::cout << "\033[1;31m[ERROR] Pin " << pin_num << " (" << p->name << ", " << p->desc
                  << ") is a non-GPIO pin and cannot be driven via EXTEST.\033[0m\n";
        return false;
    }

    std::cout << "Selected Pin " << pin_num << " -> GPIO" << p->port << "." << p->bit << " (" << p->desc << ")\n";
    int val = read_input_int("Pin logic level [0 or 1]", 1);

    if (m_client.bsr_extest_pin(pin_num, val)) {
        std::cout << "\033[1;32m[OK] Successfully driven Pin " << pin_num << " (" << p->name
                  << ", GPIO" << p->port << "." << p->bit << ") to " << val << " via EXTEST.\033[0m\n";
        return true;
    } else {
        std::cout << "\033[1;31m[ERROR] Boundary scan EXTEST operation failed.\033[0m\n";
        return false;
    }
}

bool CliMenu::action_test_all_pins()
{
    std::cout << "\n\033[1;36m================== AUTOMATED 100-PIN BOUNDARY SCAN TEST ==================\033[0m\n";
    std::cout << "Testing all pins bi-directionally (EXTEST Drive HIGH -> Sense -> Drive LOW -> Sense)...\n\n";

    int passed = 0;
    int failed = 0;
    int non_gpio = 0;

    bool ok = m_client.test_all_bsr_pins([&](int pin, const std::string &name, bool res, const std::string &detail) {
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
    std::cout << "Summary: " << (passed + failed) << " GPIO pins tested: "
              << passed << " PASSED, " << failed << " FAILED, " << non_gpio << " non-GPIO power/reset pins skipped.\n";

    if (ok) {
        std::cout << "\033[1;32m[SUCCESS] All Boundary Scan GPIO pins verified successfully!\033[0m\n";
    } else {
        std::cout << "\033[1;31m[FAILURE] One or more pin tests failed!\033[0m\n";
    }
    return ok;
}

bool CliMenu::action_show_cpu_regs()
{
    CpuRegs regs;
    if (!m_client.cpu_get_regs(regs)) {
        std::cout << "\033[1;31m[ERROR] Failed to read CPU registers via DAP.\033[0m\n";
        return false;
    }

    std::cout << "\033[1;32m================== CORTEX-M4 CPU REGISTERS ==================\033[0m\n";
    std::cout << "  Status: " << (regs.halted ? "\033[1;33m[HALTED]\033[0m" : "\033[1;32m[RUNNING]\033[0m") << "\n\n";

    for (int i = 0; i < 16; i += 4) {
        std::cout << "  ";
        for (int j = 0; j < 4; j++) {
            int r = i + j;
            std::cout << "R" << std::setw(2) << std::left << r << "=0x"
                      << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << regs.r[r] << std::dec << "  ";
        }
        std::cout << "\n";
    }

    std::cout << "\n  ";
    std::cout << "PC  =0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << regs.r[15] << "  ";
    std::cout << "LR  =0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << regs.r[14] << "  ";
    std::cout << "SP  =0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << regs.r[13] << "  ";
    std::cout << "XPSR=0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << regs.xpsr << "\n";
    std::cout << "  MSP =0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << regs.msp << "  ";
    std::cout << "PSP =0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << regs.psp << std::dec << "\n";
    std::cout << "--------------------------------------------------------------------------------\n";
    return true;
}

bool CliMenu::action_cpu_control()
{
    std::cout << "\n  CPU Execution Control:\n";
    std::cout << "  [1] Halt CPU\n";
    std::cout << "  [2] Resume / Run CPU\n";
    std::cout << "  [3] Single Step Instruction\n";
    std::cout << "  [4] Reset System (and Run)\n";
    std::cout << "  [5] Reset System (and Halt at Reset Vector)\n";
    std::cout << "  [b] Back to main menu\n";

    std::string sub = read_input_line("Select option: ");
    if (sub == "1") {
        uint32_t pc = 0;
        if (m_client.cpu_halt(pc)) {
            std::cout << "\033[1;32m[OK] CPU halted at PC=0x" << std::hex << std::uppercase << pc << std::dec << "\033[0m\n";
        }
    } else if (sub == "2") {
        if (m_client.cpu_resume()) {
            std::cout << "\033[1;32m[OK] CPU resumed. Running.\033[0m\n";
        }
    } else if (sub == "3") {
        uint32_t pc = 0;
        if (m_client.cpu_step(pc)) {
            std::cout << "\033[1;32m[OK] Stepped to PC=0x" << std::hex << std::uppercase << pc << std::dec << "\033[0m\n";
        }
    } else if (sub == "4") {
        if (m_client.cpu_reset(false)) {
            std::cout << "\033[1;32m[OK] CPU reset triggered. Running from Flash.\033[0m\n";
        }
    } else if (sub == "5") {
        uint32_t pc = 0;
        if (m_client.cpu_reset(true, &pc)) {
            std::cout << "\033[1;32m[OK] CPU reset and halted at PC=0x" << std::hex << std::uppercase << pc << std::dec << "\033[0m\n";
        }
    }
    return true;
}

bool CliMenu::action_mem_read()
{
    uint32_t addr = read_input_hex("Target Address", 0x08000000);
    int count = read_input_int("Number of bytes to read", 64);
    if (count <= 0 || count > 4096) count = 64;

    std::vector<uint8_t> data;
    if (!m_client.mem_read(addr, count, data)) {
        std::cout << "\033[1;31m[ERROR] Memory read failed.\033[0m\n";
        return false;
    }

    std::cout << "\033[1;32m================== MEMORY DUMP (0x" << std::hex << std::uppercase << addr << ") ==================\033[0m\n";
    for (size_t i = 0; i < data.size(); i += 16) {
        std::cout << "  0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << (addr + i) << ": ";
        for (size_t j = 0; j < 16; j++) {
            if (i + j < data.size()) {
                std::cout << std::hex << std::setw(2) << std::setfill('0') << std::uppercase << (int)data[i + j] << " ";
            } else {
                std::cout << "   ";
            }
            if (j == 7) std::cout << " ";
        }
        std::cout << " |";
        for (size_t j = 0; j < 16; j++) {
            if (i + j < data.size()) {
                char c = (char)data[i + j];
                std::cout << (c >= 32 && c <= 126 ? c : '.');
            }
        }
        std::cout << "|\n";
    }
    std::cout << std::dec << "--------------------------------------------------------------------------------\n";
    return true;
}

bool CliMenu::action_mem_write()
{
    uint32_t addr = read_input_hex("Target Address", 0x20000000);
    uint32_t val = read_input_hex("32-bit Word Value", 0x12345678);

    if (m_client.mem_write32(addr, val)) {
        std::cout << "\033[1;32m[OK] Successfully wrote 0x" << std::hex << std::uppercase << val
                  << " to 0x" << addr << std::dec << "\033[0m\n";
        return true;
    } else {
        std::cout << "\033[1;31m[ERROR] Memory write failed.\033[0m\n";
        return false;
    }
}

bool CliMenu::action_flash_firmware(const std::string &path)
{
    std::string fw_path = path;
    if (fw_path.empty()) {
        fw_path = read_input_line("Firmware binary path [" + m_default_firmware + "]: ");
        if (fw_path.empty()) {
            fw_path = m_default_firmware;
        }
    }

    uint32_t target_addr = read_input_hex("Target Flash Address", m_default_target_addr);
    bool auto_reset = (read_input_int("Auto-reset after flash? (1=Yes, 0=No)", m_default_auto_reset ? 1 : 0) != 0);
    bool auto_run = (read_input_int("Auto-run after reset? (1=Yes, 0=No)", m_default_auto_run ? 1 : 0) != 0);

    m_default_firmware = fw_path;
    m_default_target_addr = target_addr;
    m_default_auto_reset = auto_reset;
    m_default_auto_run = auto_run;
    save_config();

    std::cout << "\n\033[1;33m[*] Starting JTAG Flash Programming...\033[0m\n";
    std::cout << "    File    : " << fw_path << "\n";
    std::cout << "    Address : 0x" << std::hex << std::uppercase << target_addr << std::dec << "\n";

    bool success = m_client.flash_file(fw_path, target_addr, auto_reset, auto_run,
        [](float progress, const std::string &status) {
            int pct = (int)(progress * 100.0f);
            std::cout << "  [" << std::setw(3) << pct << "%] " << status << "\n";
        });

    if (success) {
        std::cout << "\033[1;32m[SUCCESS] Target programmed and verified successfully via JTAG!\033[0m\n";
    } else {
        std::cout << "\033[1;31m[ERROR] Firmware programming failed.\033[0m\n";
    }
    return success;
}

bool CliMenu::action_flash_erase()
{
    std::cout << "\n  Flash Erase Options:\n";
    std::cout << "  [1] Erase Sector 0 (0x08000000, 16 KB)\n";
    std::cout << "  [2] Erase Specific Sector (0-23)\n";
    std::cout << "  [3] Mass Erase Full Chip (2 MB)\n";
    std::cout << "  [b] Cancel\n";

    std::string sub = read_input_line("Select option: ");
    if (sub == "1") {
        if (m_client.flash_erase("0")) {
            std::cout << "\033[1;32m[OK] Sector 0 erased successfully.\033[0m\n";
        }
    } else if (sub == "2") {
        int sec = read_input_int("Sector number [0-23]", 0);
        if (m_client.flash_erase(std::to_string(sec))) {
            std::cout << "\033[1;32m[OK] Sector " << sec << " erased successfully.\033[0m\n";
        }
    } else if (sub == "3") {
        std::string confirm = read_input_line("Are you sure you want to mass erase full flash? (y/N): ");
        if (confirm == "y" || confirm == "Y") {
            if (m_client.flash_erase("ALL")) {
                std::cout << "\033[1;32m[OK] Full Flash mass erased successfully.\033[0m\n";
            }
        }
    }
    return true;
}

bool CliMenu::action_dap_access()
{
    std::cout << "\n[*] Querying CoreSight DAP Registers...\n";
    uint32_t dp_id = 0, dp_ctrl = 0, ahb_idr = 0, ahb_base = 0;
    m_client.dap_read_dp(0x0, dp_id);
    m_client.dap_read_dp(0x4, dp_ctrl);
    m_client.dap_read_ap(0, 0xFC, ahb_idr);
    m_client.dap_read_ap(0, 0xF8, ahb_base);

    std::cout << "\033[1;32m================== CORESIGHT DAP REGISTERS ==================\033[0m\n";
    std::cout << "  DP IDCODE     : 0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << dp_id << " (Cortex-M4 JTAG-DP)\n";
    std::cout << "  DP CTRL/STAT  : 0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << dp_ctrl << "\n";
    std::cout << "  AHB-AP IDR    : 0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << ahb_idr << " (ARM AHB Access Port)\n";
    std::cout << "  AHB-AP BASE   : 0x" << std::hex << std::setw(8) << std::setfill('0') << std::uppercase << ahb_base << " (CoreSight ROM Table)\n";
    std::cout << std::dec << "--------------------------------------------------------------------------------\n";
    return true;
}

bool CliMenu::action_ping()
{
    std::cout << "[*] Measuring JTAG server round-trip latency...\n";
    double rtt = 0;
    if (m_client.ping(rtt)) {
        std::cout << "\033[1;32m[OK] Pong received from " << m_client.get_host() << ":" << m_client.get_port()
                  << " in " << std::fixed << std::setprecision(2) << rtt << " ms.\033[0m\n";
        return true;
    } else {
        std::cout << "\033[1;31m[ERROR] Ping failed. Target not responding.\033[0m\n";
        return false;
    }
}

bool CliMenu::action_change_target()
{
    std::string host = read_input_line("Enter target host IP [" + m_client.get_host() + "]: ");
    if (host.empty()) host = m_client.get_host();

    int port = read_input_int("Enter target JTAG port", m_client.get_port());

    std::cout << "[*] Reconnecting to " << host << ":" << port << "...\n";
    if (m_client.connect(host, port)) {
        std::cout << "\033[1;32m[OK] Connected to " << host << ":" << port << "\033[0m\n";
        save_config();
        return true;
    } else {
        std::cout << "\033[1;31m[ERROR] Connection failed to " << host << ":" << port << "\033[0m\n";
        return false;
    }
}
