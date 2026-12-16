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
  #include <io.h>
  #include <windows.h>
  #ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
    #define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <unistd.h>
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "emulator_config.hpp"
#include "jlayer_client.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

static std::atomic<bool> g_interrupted{false};

static void onSigInt(int)
{
    g_interrupted.store(true);
}

static bool parseU32(const std::string &s, uint32_t &out)
{
    if (s.empty()) return false;
    char *end = nullptr;
    unsigned long long v = std::strtoull(s.c_str(), &end, 0);
    if (!end || *end != '\0' || v > 0xFFFFFFFFULL) return false;
    out = static_cast<uint32_t>(v);
    return true;
}

static bool parseDouble(const std::string &s, double &out)
{
    if (s.empty()) return false;
    char *end = nullptr;
    double v = std::strtod(s.c_str(), &end);
    if (!end || *end != '\0') return false;
    out = v;
    return true;
}

static bool readFileBytes(const std::string &path, std::vector<uint8_t> &out, std::string &err)
{
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        err = "Failed to open file: " + path;
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
    if (out.empty()) {
        err = "Binary file is empty: " + path;
        return false;
    }
    return true;
}

static std::vector<std::string> splitShellArgs(const std::string &line)
{
    std::vector<std::string> args;
    std::string cur;
    bool in_quote = false;
    char quote_char = 0;

    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        if (in_quote) {
            if (c == quote_char) {
                in_quote = false;
            } else if (c == '\\' && i + 1 < line.size()) {
                cur.push_back(line[++i]);
            } else {
                cur.push_back(c);
            }
        } else {
            if (c == '"' || c == '\'') {
                in_quote = true;
                quote_char = c;
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                if (!cur.empty()) {
                    args.push_back(cur);
                    cur.clear();
                }
            } else {
                cur.push_back(c);
            }
        }
    }
    if (!cur.empty()) {
        args.push_back(cur);
    }
    return args;
}

static bool doFlashFile(JLayerClient &cli,
                        const std::string &bin_path,
                        uint32_t addr,
                        bool do_erase,
                        bool do_verify,
                        const std::string &reset_mode,
                        bool use_color)
{
    std::vector<uint8_t> data;
    std::string err;
    if (!readFileBytes(bin_path, data, err)) {
        std::cerr << "Error: " << err << "\n";
        return false;
    }

    std::printf("Image: %s (%zu bytes, target 0x%08X)\n",
                bin_path.c_str(), data.size(), addr);
    if (addr == 0x08000000U && data.size() >= 8) {
        uint32_t sp = 0, reset_vec = 0;
        std::memcpy(&sp, data.data(), 4);
        std::memcpy(&reset_vec, data.data() + 4, 4);
        std::printf("  Vector table: Initial SP=0x%08X, Reset_Handler=0x%08X (Thumb entry 0x%08X)\n",
                    sp, reset_vec, reset_vec & ~1U);
    }

    JLayerRegs regs{};
    if (!cli.halt(regs)) {
        std::cerr << "Error: halt failed: " << cli.lastError() << "\n";
        return false;
    }

    if (do_erase) {
        std::printf("  Erasing flash range 0x%08X (%zu bytes)...\n", addr, data.size());
        std::string reply;
        if (!cli.flashEraseRange(addr, static_cast<uint32_t>(data.size()), reply)) {
            std::cerr << "Error: erase failed: " << cli.lastError() << "\n";
            return false;
        }
        std::cout << "  " << reply << "\n";
    }

    auto t0 = std::chrono::steady_clock::now();
    uint32_t written = 0;
    if (!cli.flashWrite(addr, data.data(), data.size(), written)) {
        std::cerr << "Error: flash write failed: " << cli.lastError() << "\n";
        return false;
    }
    double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("  Programmed %u bytes in %.3fs\n", written, dt);

    if (do_verify) {
        uint32_t local_crc = jlayer_crc32(data.data(), data.size());
        uint32_t target_crc = 0;
        if (!cli.flashVerifyCrc(addr, static_cast<uint32_t>(data.size()), target_crc)) {
            std::cerr << "Error: flash verify failed: " << cli.lastError() << "\n";
            return false;
        }
        if (local_crc != target_crc) {
            std::fprintf(stderr, "Error: CRC32 MISMATCH! local=0x%08X target=0x%08X\n",
                         local_crc, target_crc);
            return false;
        }
        std::printf("  Verify OK: CRC32=0x%08X\n", target_crc);
    }

    if (reset_mode == "halt") {
        JLayerRegs reset_regs{};
        if (!cli.resetHalt(reset_regs)) {
            std::cerr << "Error: reset-halt failed: " << cli.lastError() << "\n";
            return false;
        }
        std::cout << "  Reset & halted at entry vector:\n";
        std::cout << JLayerClient::formatRegs(reset_regs, nullptr, use_color) << "\n";
    } else if (reset_mode == "run") {
        std::string reply;
        if (!cli.resetRun(reply)) {
            std::cerr << "Error: reset failed: " << cli.lastError() << "\n";
            return false;
        }
        std::cout << "  " << reply << "\n";
    }
    return true;
}

static void runInteractiveDebugger(JLayerClient &cli, bool use_color)
{
    std::cout << "OmniPy STM32F429 Remote JTAG Debugger (C++ JLayer v1)\n";
    std::cout << "Type 'help' for commands. Live Debug6 UART (USART6) streaming is ON.\n\n";

    std::mutex print_mtx;
    JLayerRegs last_regs{};
    bool has_last_regs = false;
    std::atomic<bool> uart_enabled{true};

    cli.setUart6Callback([&](uint64_t, const uint8_t *data, size_t len) {
        if (!uart_enabled.load() || len == 0) return;
        std::string text(reinterpret_cast<const char *>(data), len);
        std::lock_guard<std::mutex> lk(print_mtx);
        std::cout << "\n[UART6] " << text;
        if (text.back() != '\n') std::cout << "\n";
        std::cout << "jtag> " << std::flush;
    });

    cli.setCpuStoppedCallback([&](const JLayerRegs &regs) {
        std::lock_guard<std::mutex> lk(print_mtx);
        std::printf("\n[CPU STOPPED: %s @ PC=0x%08X]\n",
                    JLayerClient::stopReasonName(regs.stop_reason), regs.r[15]);
        std::cout << JLayerClient::formatRegs(regs, has_last_regs ? &last_regs : nullptr, use_color) << "\n";
        last_regs = regs;
        has_last_regs = true;
        std::cout << "jtag> " << std::flush;
    });

    cli.setRegWatchCallback([&](const JLayerRegs &regs) {
        std::lock_guard<std::mutex> lk(print_mtx);
        std::cout << "\n[REG WATCH]\n";
        std::cout << JLayerClient::formatRegs(regs, has_last_regs ? &last_regs : nullptr, use_color) << "\n";
        last_regs = regs;
        has_last_regs = true;
        std::cout << "jtag> " << std::flush;
    });

    std::string info_str;
    if (cli.info(info_str)) {
        std::cout << info_str << "\n";
    }
    uint64_t cur_seq = 0;
    cli.uart6Subscribe(true, false, cur_seq);
    if (cli.readRegs(last_regs)) {
        has_last_regs = true;
        std::cout << JLayerClient::formatRegs(last_regs, nullptr, use_color) << "\n";
    }

    const char *kHelp =
        "Commands:\n"
        "  info | scan | ping                 Target & JTAG TAP chain info\n"
        "  erase [all | sector N | addr len]  Erase internal STM32F4 flash\n"
        "  flash <file.bin> [addr] [run|halt] Erase, program, CRC-verify, and optionally reset\n"
        "  restore                            Restore default 105C firmware and reboot\n"
        "  halt | h                           Halt Cortex-M4 CPU\n"
        "  run | c                            Resume execution\n"
        "  reset [halt]                       Reset STM32F4 (or reset & halt at entry vector)\n"
        "  step [N] | s [N]                   Single-step N instructions (shows register diffs)\n"
        "  regs | r                           Show CPU registers (R0-R15, xPSR, MSP, PSP, INSN)\n"
        "  setreg <reg> <val>                 Write CPU register (e.g. setreg r0 0x1234)\n"
        "  watch <ms>                         Live register watch every <ms> ms (0 = off)\n"
        "  bp <addr>                          Set hardware breakpoint\n"
        "  bpd <addr>                         Delete hardware breakpoint\n"
        "  bpl                                List active breakpoints\n"
        "  bpc                                Clear all breakpoints\n"
        "  x <addr> [len]                     Read/hexdump memory or peripheral registers\n"
        "  w32 <addr> <val>                   Write 32-bit word to memory/peripheral register\n"
        "  uart [on|off|hist|clear|send ...]  Control Debug6 UART (USART6) stream/input\n"
        "  raw <qemu_jtag_cmd>                Send raw QEMU JTAG/BSR command\n"
        "  quit | q                           Exit debugger\n";

    std::string line;
    while (true) {
        {
            std::lock_guard<std::mutex> lk(print_mtx);
            std::cout << "jtag> " << std::flush;
        }
        if (!std::getline(std::cin, line)) {
            std::cout << "\n";
            break;
        }
        auto parts = splitShellArgs(line);
        if (parts.empty()) continue;

        std::string op = parts[0];
        for (char &c : op) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        if (op == "quit" || op == "q" || op == "exit") {
            break;
        } else if (op == "help" || op == "?") {
            std::cout << kHelp;
        } else if (op == "ping") {
            std::string rep;
            if (cli.ping(rep)) std::cout << rep << "\n";
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "info") {
            std::string rep;
            if (cli.info(rep)) std::cout << rep << "\n";
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "scan") {
            std::string rep;
            if (cli.scan(rep)) std::cout << rep << "\n";
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "erase") {
            std::string rep;
            bool ok = false;
            if (parts.size() == 1 || parts[1] == "all") {
                ok = cli.flashEraseAll(rep);
            } else if (parts[1] == "sector" && parts.size() >= 3) {
                uint32_t sec = 0;
                if (parseU32(parts[2], sec)) ok = cli.flashEraseSector(sec, rep);
                else { std::cout << "Bad sector number\n"; continue; }
            } else if (parts.size() >= 3) {
                uint32_t a = 0, l = 0;
                if (parseU32(parts[1], a) && parseU32(parts[2], l)) ok = cli.flashEraseRange(a, l, rep);
                else { std::cout << "Bad addr/len\n"; continue; }
            } else {
                std::cout << "Usage: erase [all | sector N | <addr> <len>]\n";
                continue;
            }
            if (ok) std::cout << rep << "\n";
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "flash") {
            if (parts.size() < 2) {
                std::cout << "Usage: flash <file.bin> [addr] [run|halt|none]\n";
                continue;
            }
            std::string path = parts[1];
            uint32_t addr = 0x08000000U;
            std::string rmode = "halt";
            for (size_t i = 2; i < parts.size(); ++i) {
                if (parts[i] == "run" || parts[i] == "halt" || parts[i] == "none") {
                    rmode = parts[i];
                } else {
                    parseU32(parts[i], addr);
                }
            }
            if (doFlashFile(cli, path, addr, true, true, rmode, use_color) && rmode == "halt") {
                if (cli.readRegs(last_regs)) has_last_regs = true;
            }
        } else if (op == "restore") {
            std::string rep;
            if (cli.flashRestore(rep)) std::cout << rep << "\n";
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "halt" || op == "h") {
            JLayerRegs regs{};
            if (cli.halt(regs)) {
                std::cout << JLayerClient::formatRegs(regs, has_last_regs ? &last_regs : nullptr, use_color) << "\n";
                last_regs = regs;
                has_last_regs = true;
            } else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "run" || op == "c" || op == "cont") {
            std::string rep;
            if (cli.run(rep)) std::cout << rep << "\n";
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "reset") {
            bool halt_after = (parts.size() >= 2 && parts[1] == "halt");
            if (halt_after) {
                JLayerRegs regs{};
                if (cli.resetHalt(regs)) {
                    std::cout << JLayerClient::formatRegs(regs, has_last_regs ? &last_regs : nullptr, use_color) << "\n";
                    last_regs = regs;
                    has_last_regs = true;
                } else std::cout << "Error: " << cli.lastError() << "\n";
            } else {
                std::string rep;
                if (cli.resetRun(rep)) std::cout << rep << "\n";
                else std::cout << "Error: " << cli.lastError() << "\n";
            }
        } else if (op == "step" || op == "s" || op == "si") {
            uint32_t cnt = 1;
            if (parts.size() >= 2 && !parseU32(parts[1], cnt)) {
                std::cout << "Bad step count\n";
                continue;
            }
            JLayerRegs regs{};
            if (cli.step(cnt, regs)) {
                std::cout << JLayerClient::formatRegs(regs, has_last_regs ? &last_regs : nullptr, use_color) << "\n";
                last_regs = regs;
                has_last_regs = true;
            } else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "regs" || op == "r") {
            JLayerRegs regs{};
            if (cli.readRegs(regs)) {
                std::cout << JLayerClient::formatRegs(regs, has_last_regs ? &last_regs : nullptr, use_color) << "\n";
                last_regs = regs;
                has_last_regs = true;
            } else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "setreg") {
            if (parts.size() < 3) {
                std::cout << "Usage: setreg <reg> <val>\n";
                continue;
            }
            uint32_t rid = 0, val = 0;
            if (!JLayerClient::resolveRegId(parts[1], rid) || !parseU32(parts[2], val)) {
                std::cout << "Invalid register or value\n";
                continue;
            }
            std::string rep;
            if (cli.writeReg(rid, val, rep)) std::cout << rep << "\n";
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "watch") {
            uint32_t ms = 250;
            if (parts.size() >= 2) parseU32(parts[1], ms);
            uint32_t actual = 0;
            if (cli.setRegWatch(ms, actual)) {
                if (actual) std::cout << "Register watch enabled every " << actual << "ms\n";
                else std::cout << "Register watch disabled\n";
            } else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "bp") {
            uint32_t addr = 0, aligned = 0;
            if (parts.size() < 2 || !parseU32(parts[1], addr)) {
                std::cout << "Usage: bp <addr>\n";
                continue;
            }
            if (cli.bpSet(addr, aligned)) std::printf("Breakpoint set at 0x%08X\n", aligned);
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "bpd") {
            uint32_t addr = 0, aligned = 0;
            if (parts.size() < 2 || !parseU32(parts[1], addr)) {
                std::cout << "Usage: bpd <addr>\n";
                continue;
            }
            if (cli.bpDel(addr, aligned)) std::printf("Breakpoint removed at 0x%08X\n", aligned);
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "bpl") {
            std::vector<uint32_t> bps;
            if (cli.bpList(bps)) {
                if (bps.empty()) std::cout << "No breakpoints set.\n";
                else {
                    for (size_t i = 0; i < bps.size(); ++i) {
                        std::printf("  [%zu] 0x%08X\n", i, bps[i]);
                    }
                }
            } else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "bpc") {
            std::string rep;
            if (cli.bpClear(rep)) std::cout << rep << "\n";
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "x" || op == "mem") {
            uint32_t addr = 0, len = 64;
            if (parts.size() < 2 || !parseU32(parts[1], addr)) {
                std::cout << "Usage: x <addr> [len]\n";
                continue;
            }
            if (parts.size() >= 3) parseU32(parts[2], len);
            std::vector<uint8_t> bytes;
            if (cli.memRead(addr, len, bytes)) {
                std::cout << JLayerClient::hexdump(addr, bytes.data(), bytes.size()) << "\n";
            } else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "w32") {
            uint32_t addr = 0, val = 0, written = 0;
            if (parts.size() < 3 || !parseU32(parts[1], addr) || !parseU32(parts[2], val)) {
                std::cout << "Usage: w32 <addr> <val>\n";
                continue;
            }
            if (cli.memWrite(addr, reinterpret_cast<const uint8_t *>(&val), 4, written)) {
                std::printf("Wrote %u bytes (0x%08X) to 0x%08X\n", written, val, addr);
            } else std::cout << "Error: " << cli.lastError() << "\n";
        } else if (op == "uart") {
            std::string sub = (parts.size() >= 2) ? parts[1] : "hist";
            if (sub == "on") {
                uart_enabled.store(true);
                cli.uart6Subscribe(true, false, cur_seq);
                std::cout << "Debug6 UART live streaming enabled.\n";
            } else if (sub == "off") {
                uart_enabled.store(false);
                cli.uart6Subscribe(false, false, cur_seq);
                std::cout << "Debug6 UART live streaming disabled.\n";
            } else if (sub == "clear") {
                std::string rep;
                if (cli.uart6Clear(rep)) std::cout << rep << "\n";
                else std::cout << "Error: " << cli.lastError() << "\n";
            } else if (sub == "send") {
                std::string text;
                for (size_t i = 2; i < parts.size(); ++i) {
                    if (i > 2) text.push_back(' ');
                    text += parts[i];
                }
                text += "\r\n";
                uint32_t w = 0;
                if (cli.uart6Write(reinterpret_cast<const uint8_t *>(text.data()), text.size(), w)) {
                    std::cout << "Injected " << w << " bytes to USART6 RX.\n";
                } else std::cout << "Error: " << cli.lastError() << "\n";
            } else if (sub == "hist") {
                uint64_t next_seq = 0;
                std::vector<uint8_t> bytes;
                if (cli.uart6Read(0, 16384, next_seq, bytes)) {
                    std::cout << "--- Debug6 UART buffer (" << bytes.size()
                              << " bytes, seq=" << next_seq << ") ---\n";
                    if (!bytes.empty()) {
                        std::cout.write(reinterpret_cast<const char *>(bytes.data()),
                                        static_cast<std::streamsize>(bytes.size()));
                        if (bytes.back() != '\n') std::cout << "\n";
                    }
                } else std::cout << "Error: " << cli.lastError() << "\n";
            } else {
                std::cout << "Usage: uart [on|off|hist|clear|send <text>]\n";
            }
        } else if (op == "raw") {
            if (parts.size() < 2) {
                std::cout << "Usage: raw <qemu_jtag_cmd>\n";
                continue;
            }
            std::string raw_cmd;
            for (size_t i = 1; i < parts.size(); ++i) {
                if (i > 1) raw_cmd.push_back(' ');
                raw_cmd += parts[i];
            }
            std::string rep;
            if (cli.rawJtag(raw_cmd, rep)) std::cout << rep << "\n";
            else std::cout << "Error: " << cli.lastError() << "\n";
        } else {
            std::cout << "Unknown command '" << op << "'. Type 'help' for usage.\n";
        }
    }
}

static void printUsage(const char *prog)
{
    std::cout
        << "OmniPy STM32F429 Remote JTAG, Flash & Debug6 UART Client (C++ JLayer v1, Port 15554)\n\n"
        << "Usage: " << prog << " [--ini FILE] [--host HOST] [--port PORT] [--timeout SEC] <command> [args...]\n\n"
        << "Note: Default host & port are loaded automatically from emulator.ini ([Emulator] IP, [JTAG] Port).\n\n"
        << "Commands:\n"
        << "  ping                                         Ping Port 15554 server & QEMU JTAG\n"
        << "  info                                         Show STM32F429 device & memory map info\n"
        << "  scan                                         Scan JTAG TAP chain\n"
        << "  erase --all | --sector N | --range ADDR LEN  Erase internal STM32F429 Flash\n"
        << "  flash <bin> [--addr A] [--no-erase] [--no-verify] [--reset | --reset-halt]\n"
        << "  verify <bin> [--addr A]                      Verify flash range CRC32 against file\n"
        << "  read <addr> <len> [--out file]               Read flash/memory bytes\n"
        << "  restore                                      Restore default 105C firmware and reset\n"
        << "  halt                                         Halt Cortex-M4 CPU and print registers\n"
        << "  run [--wait-stop SEC]                        Resume CPU (optionally wait for stop)\n"
        << "  reset [--halt]                               Reset target (or reset & halt)\n"
        << "  step [N]                                     Single-step N instructions\n"
        << "  regs                                         Read and display Cortex-M4 registers\n"
        << "  setreg <reg> <val>                           Write CPU register (r0..pc, xpsr)\n"
        << "  watch [--interval MS] [--duration SEC]       Stream live CPU register updates\n"
        << "  bp set <addr> | del <addr> | list | clear    Hardware breakpoint management\n"
        << "  mem read <addr> <len>                        Read memory/peripheral registers\n"
        << "  mem write <addr> <hex|val> [--u32]           Write memory/peripheral registers\n"
        << "  uart [--history] [--follow] [--duration SEC] [--send TEXT] [--newline] [--clear]\n"
        << "  raw <qemu_jtag_cmd...>                       Send raw QEMU JTAG/DAP/BSR command\n"
        << "  debug                                        Launch interactive learner debugger REPL\n";
}

int main(int argc, char **argv)
{
    /* Pre-scan global options for --ini before resolving defaults */
    std::string ini_path;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--ini" && i + 1 < argc) {
            ini_path = argv[++i];
        } else if (!a.empty() && a[0] != '-') {
            break;
        }
    }

    EmulatorIniConfig cfg;
    emulator_cfg::loadEmulatorIni(cfg, ini_path);

    std::string host = cfg.effectiveJtagHost();
    uint16_t port = cfg.jtag_port;
    int timeout_ms = 15000;

    int idx = 1;
    while (idx < argc) {
        std::string a = argv[idx];
        if (a == "-h" || a == "--help") {
            printUsage(argv[0]);
            return 0;
        } else if (a == "--ini" && idx + 1 < argc) {
            ++idx;
        } else if (a == "--host" && idx + 1 < argc) {
            host = argv[++idx];
        } else if (a == "--port" && idx + 1 < argc) {
            uint32_t p = 0;
            if (!parseU32(argv[++idx], p) || p == 0 || p > 65535) {
                std::cerr << "Invalid port\n";
                return 1;
            }
            port = static_cast<uint16_t>(p);
        } else if (a == "--timeout" && idx + 1 < argc) {
            double sec = 15.0;
            if (!parseDouble(argv[++idx], sec) || sec <= 0) {
                std::cerr << "Invalid timeout\n";
                return 1;
            }
            timeout_ms = static_cast<int>(sec * 1000.0);
        } else if (!a.empty() && a[0] == '-') {
            std::cerr << "Unknown global option: " << a << "\n";
            printUsage(argv[0]);
            return 1;
        } else {
            break;
        }
        ++idx;
    }

    if (idx >= argc) {
        printUsage(argv[0]);
        return 1;
    }

    std::string cmd = argv[idx++];
    std::vector<std::string> args;
    for (; idx < argc; ++idx) {
        args.emplace_back(argv[idx]);
    }

#if defined(_WIN32) || defined(WIN32)
    bool use_color = (::_isatty(::_fileno(stdout)) != 0);
    if (use_color) {
        HANDLE hOut = ::GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        if (hOut != INVALID_HANDLE_VALUE && ::GetConsoleMode(hOut, &mode)) {
            ::SetConsoleMode(hOut, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    bool use_color = (::isatty(STDOUT_FILENO) != 0);
#endif
    std::signal(SIGINT, onSigInt);

    JLayerClient cli;
    if (!cli.connect(host, port, timeout_ms)) {
        std::cerr << "Error: " << cli.lastError() << "\n";
        return 1;
    }

    if (cmd == "ping") {
        std::string rep;
        if (!cli.ping(rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << rep << "\n";
    } else if (cmd == "info") {
        std::string rep;
        if (!cli.info(rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << rep << "\n";
    } else if (cmd == "scan") {
        std::string rep;
        if (!cli.scan(rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << rep << "\n";
    } else if (cmd == "erase") {
        std::string rep;
        bool ok = false;
        if (args.size() >= 1 && args[0] == "--all") {
            ok = cli.flashEraseAll(rep);
        } else if (args.size() >= 2 && args[0] == "--sector") {
            uint32_t sec = 0;
            if (!parseU32(args[1], sec)) { std::cerr << "Invalid sector\n"; return 1; }
            ok = cli.flashEraseSector(sec, rep);
        } else if (args.size() >= 3 && args[0] == "--range") {
            uint32_t a = 0, l = 0;
            if (!parseU32(args[1], a) || !parseU32(args[2], l)) { std::cerr << "Invalid range\n"; return 1; }
            ok = cli.flashEraseRange(a, l, rep);
        } else {
            std::cerr << "Usage: erase --all | --sector N | --range ADDR LEN\n";
            return 1;
        }
        if (!ok) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << rep << "\n";
    } else if (cmd == "flash") {
        if (args.empty()) {
            std::cerr << "Usage: flash <bin_file> [--addr A] [--no-erase] [--no-verify] [--reset | --reset-halt]\n";
            return 1;
        }
        std::string bin_file;
        uint32_t addr = 0x08000000U;
        bool do_erase = true;
        bool do_verify = true;
        std::string reset_mode = "none";

        for (size_t i = 0; i < args.size(); ++i) {
            if (args[i] == "--addr" && i + 1 < args.size()) {
                if (!parseU32(args[++i], addr)) { std::cerr << "Invalid --addr\n"; return 1; }
            } else if (args[i] == "--no-erase") {
                do_erase = false;
            } else if (args[i] == "--no-verify") {
                do_verify = false;
            } else if (args[i] == "--reset") {
                reset_mode = "run";
            } else if (args[i] == "--reset-halt") {
                reset_mode = "halt";
            } else if (bin_file.empty()) {
                bin_file = args[i];
            } else {
                std::cerr << "Unknown flash arg: " << args[i] << "\n";
                return 1;
            }
        }
        if (bin_file.empty()) { std::cerr << "Missing bin_file\n"; return 1; }
        if (!doFlashFile(cli, bin_file, addr, do_erase, do_verify, reset_mode, use_color)) return 1;
    } else if (cmd == "verify") {
        if (args.empty()) { std::cerr << "Usage: verify <bin_file> [--addr A]\n"; return 1; }
        std::string bin_file = args[0];
        uint32_t addr = 0x08000000U;
        for (size_t i = 1; i < args.size(); ++i) {
            if (args[i] == "--addr" && i + 1 < args.size()) {
                if (!parseU32(args[++i], addr)) { std::cerr << "Invalid --addr\n"; return 1; }
            }
        }
        std::vector<uint8_t> data;
        std::string err;
        if (!readFileBytes(bin_file, data, err)) { std::cerr << "Error: " << err << "\n"; return 1; }
        uint32_t local_crc = jlayer_crc32(data.data(), data.size());
        uint32_t target_crc = 0;
        if (!cli.flashVerifyCrc(addr, static_cast<uint32_t>(data.size()), target_crc)) {
            std::cerr << "Error: " << cli.lastError() << "\n";
            return 1;
        }
        std::printf("Local CRC32 : 0x%08X\nTarget CRC32: 0x%08X\n", local_crc, target_crc);
        if (local_crc != target_crc) {
            std::cerr << "VERIFY FAILED: CRC32 mismatch!\n";
            return 2;
        }
        std::cout << "VERIFY OK\n";
    } else if (cmd == "read") {
        if (args.size() < 2) { std::cerr << "Usage: read <addr> <len> [--out file]\n"; return 1; }
        uint32_t addr = 0, len = 0;
        if (!parseU32(args[0], addr) || !parseU32(args[1], len)) { std::cerr << "Invalid addr/len\n"; return 1; }
        std::string out_file;
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--out" && i + 1 < args.size()) out_file = args[++i];
        }
        std::vector<uint8_t> data;
        if (!cli.flashRead(addr, len, data)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        if (!out_file.empty()) {
            std::ofstream ofs(out_file, std::ios::binary);
            if (!ofs) { std::cerr << "Failed to open " << out_file << "\n"; return 1; }
            ofs.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
            std::cout << "Saved " << data.size() << " bytes to " << out_file << "\n";
        } else {
            std::cout << JLayerClient::hexdump(addr, data.data(), data.size()) << "\n";
        }
    } else if (cmd == "restore") {
        std::string rep;
        if (!cli.flashRestore(rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << rep << "\n";
    } else if (cmd == "halt") {
        JLayerRegs regs{};
        if (!cli.halt(regs)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << JLayerClient::formatRegs(regs, nullptr, use_color) << "\n";
    } else if (cmd == "run") {
        double wait_sec = 0.0;
        for (size_t i = 0; i < args.size(); ++i) {
            if (args[i] == "--wait-stop" && i + 1 < args.size()) {
                if (!parseDouble(args[++i], wait_sec)) { std::cerr << "Invalid --wait-stop\n"; return 1; }
            }
        }
        std::mutex stop_mtx;
        std::condition_variable stop_cv;
        bool stopped = false;
        JLayerRegs stop_regs{};
        if (wait_sec > 0.0) {
            cli.setCpuStoppedCallback([&](const JLayerRegs &r) {
                {
                    std::lock_guard<std::mutex> lk(stop_mtx);
                    stop_regs = r;
                    stopped = true;
                }
                stop_cv.notify_all();
            });
        }
        std::string rep;
        if (!cli.run(rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << rep << "\n";
        if (wait_sec > 0.0) {
            std::unique_lock<std::mutex> lk(stop_mtx);
            bool hit = stop_cv.wait_for(
                lk, std::chrono::milliseconds(static_cast<int>(wait_sec * 1000.0)),
                [&]() { return stopped; });
            if (hit) {
                std::cout << JLayerClient::formatRegs(stop_regs, nullptr, use_color) << "\n";
            } else {
                std::cerr << "Timed out waiting for CPU stop.\n";
                return 3;
            }
        }
    } else if (cmd == "reset") {
        bool halt_after = (!args.empty() && args[0] == "--halt");
        if (halt_after) {
            JLayerRegs regs{};
            if (!cli.resetHalt(regs)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
            std::cout << JLayerClient::formatRegs(regs, nullptr, use_color) << "\n";
        } else {
            std::string rep;
            if (!cli.resetRun(rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
            std::cout << rep << "\n";
        }
    } else if (cmd == "step") {
        uint32_t count = 1;
        if (!args.empty() && !parseU32(args[0], count)) { std::cerr << "Invalid count\n"; return 1; }
        JLayerRegs regs{};
        if (!cli.step(count, regs)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << JLayerClient::formatRegs(regs, nullptr, use_color) << "\n";
    } else if (cmd == "regs") {
        JLayerRegs regs{};
        if (!cli.readRegs(regs)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << JLayerClient::formatRegs(regs, nullptr, use_color) << "\n";
    } else if (cmd == "setreg") {
        if (args.size() < 2) { std::cerr << "Usage: setreg <reg> <val>\n"; return 1; }
        uint32_t rid = 0, val = 0;
        if (!JLayerClient::resolveRegId(args[0], rid) || !parseU32(args[1], val)) {
            std::cerr << "Invalid register or value\n";
            return 1;
        }
        std::string rep;
        if (!cli.writeReg(rid, val, rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << rep << "\n";
    } else if (cmd == "watch") {
        uint32_t interval_ms = 250;
        double duration_sec = 0.0;
        for (size_t i = 0; i < args.size(); ++i) {
            if (args[i] == "--interval" && i + 1 < args.size()) parseU32(args[++i], interval_ms);
            else if (args[i] == "--duration" && i + 1 < args.size()) parseDouble(args[++i], duration_sec);
        }
        JLayerRegs prev{};
        bool has_prev = false;
        cli.setRegWatchCallback([&](const JLayerRegs &r) {
            std::cout << JLayerClient::formatRegs(r, has_prev ? &prev : nullptr, use_color) << "\n\n" << std::flush;
            prev = r;
            has_prev = true;
        });
        uint32_t actual = 0;
        if (!cli.setRegWatch(interval_ms, actual)) {
            std::cerr << "Error: " << cli.lastError() << "\n";
            return 1;
        }
        auto start = std::chrono::steady_clock::now();
        while (!g_interrupted.load() && cli.isConnected()) {
            if (duration_sec > 0.0) {
                double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                if (el >= duration_sec) break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        cli.setRegWatch(0, actual);
    } else if (cmd == "bp") {
        if (args.empty()) { std::cerr << "Usage: bp set <addr> | del <addr> | list | clear\n"; return 1; }
        if (args[0] == "set" && args.size() >= 2) {
            uint32_t a = 0, aligned = 0;
            if (!parseU32(args[1], a)) { std::cerr << "Invalid addr\n"; return 1; }
            if (!cli.bpSet(a, aligned)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
            std::printf("Breakpoint set at 0x%08X\n", aligned);
        } else if (args[0] == "del" && args.size() >= 2) {
            uint32_t a = 0, aligned = 0;
            if (!parseU32(args[1], a)) { std::cerr << "Invalid addr\n"; return 1; }
            if (!cli.bpDel(a, aligned)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
            std::printf("Breakpoint deleted at 0x%08X\n", aligned);
        } else if (args[0] == "clear") {
            std::string rep;
            if (!cli.bpClear(rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
            std::cout << rep << "\n";
        } else if (args[0] == "list") {
            std::vector<uint32_t> bps;
            if (!cli.bpList(bps)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
            if (bps.empty()) std::cout << "No breakpoints set.\n";
            else {
                for (size_t i = 0; i < bps.size(); ++i) {
                    std::printf("  [%zu] 0x%08X\n", i, bps[i]);
                }
            }
        } else {
            std::cerr << "Usage: bp set <addr> | del <addr> | list | clear\n";
            return 1;
        }
    } else if (cmd == "mem") {
        if (args.size() >= 3 && args[0] == "read") {
            uint32_t addr = 0, len = 0;
            if (!parseU32(args[1], addr) || !parseU32(args[2], len)) { std::cerr << "Invalid addr/len\n"; return 1; }
            std::vector<uint8_t> data;
            if (!cli.memRead(addr, len, data)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
            std::cout << JLayerClient::hexdump(addr, data.data(), data.size()) << "\n";
        } else if (args.size() >= 3 && args[0] == "write") {
            uint32_t addr = 0;
            if (!parseU32(args[1], addr)) { std::cerr << "Invalid addr\n"; return 1; }
            bool is_u32 = (args.size() >= 4 && args[3] == "--u32");
            std::vector<uint8_t> raw;
            if (is_u32) {
                uint32_t v = 0;
                if (!parseU32(args[2], v)) { std::cerr << "Invalid u32 value\n"; return 1; }
                raw.resize(4);
                std::memcpy(raw.data(), &v, 4);
            } else {
                if (!JLayerClient::hexToBytes(args[2], raw)) { std::cerr << "Invalid hex bytes\n"; return 1; }
            }
            uint32_t written = 0;
            if (!cli.memWrite(addr, raw.data(), raw.size(), written)) {
                std::cerr << "Error: " << cli.lastError() << "\n";
                return 1;
            }
            std::printf("Wrote %u bytes to 0x%08X\n", written, addr);
        } else {
            std::cerr << "Usage: mem read <addr> <len> | mem write <addr> <hex|val> [--u32]\n";
            return 1;
        }
    } else if (cmd == "uart") {
        bool opt_history = false;
        bool opt_follow = false;
        bool opt_clear = false;
        bool opt_newline = false;
        bool has_send = false;
        std::string send_text;
        double duration_sec = 0.0;

        for (size_t i = 0; i < args.size(); ++i) {
            if (args[i] == "--history") opt_history = true;
            else if (args[i] == "--follow") opt_follow = true;
            else if (args[i] == "--clear") opt_clear = true;
            else if (args[i] == "--newline") opt_newline = true;
            else if (args[i] == "--send" && i + 1 < args.size()) { has_send = true; send_text = args[++i]; }
            else if (args[i] == "--duration" && i + 1 < args.size()) parseDouble(args[++i], duration_sec);
        }

        if (opt_clear) {
            std::string rep;
            if (!cli.uart6Clear(rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
            std::cout << rep << "\n";
        }
        if (has_send) {
            if (opt_newline) send_text += "\r\n";
            uint32_t w = 0;
            if (!cli.uart6Write(reinterpret_cast<const uint8_t *>(send_text.data()), send_text.size(), w)) {
                std::cerr << "Error: " << cli.lastError() << "\n";
                return 1;
            }
            std::cout << "Sent " << w << " bytes to USART6 RX\n";
        }
        if (opt_follow) {
            cli.setUart6Callback([](uint64_t, const uint8_t *data, size_t len) {
                std::cout.write(reinterpret_cast<const char *>(data), static_cast<std::streamsize>(len));
                std::cout.flush();
            });
            uint64_t cur_seq = 0;
            if (!cli.uart6Subscribe(true, opt_history, cur_seq)) {
                std::cerr << "Error: " << cli.lastError() << "\n";
                return 1;
            }
            auto start = std::chrono::steady_clock::now();
            while (!g_interrupted.load() && cli.isConnected()) {
                if (duration_sec > 0.0) {
                    double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
                    if (el >= duration_sec) break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            cli.uart6Subscribe(false, false, cur_seq);
        } else if (opt_history || (!opt_clear && !has_send)) {
            uint64_t next_seq = 0;
            std::vector<uint8_t> bytes;
            if (!cli.uart6Read(0, 16384, next_seq, bytes)) {
                std::cerr << "Error: " << cli.lastError() << "\n";
                return 1;
            }
            if (!bytes.empty()) {
                std::cout.write(reinterpret_cast<const char *>(bytes.data()),
                                static_cast<std::streamsize>(bytes.size()));
                std::cout.flush();
            }
        }
    } else if (cmd == "raw") {
        if (args.empty()) { std::cerr << "Usage: raw <qemu_jtag_cmd...>\n"; return 1; }
        std::string line;
        for (size_t i = 0; i < args.size(); ++i) {
            if (i > 0) line.push_back(' ');
            line += args[i];
        }
        std::string rep;
        if (!cli.rawJtag(line, rep)) { std::cerr << "Error: " << cli.lastError() << "\n"; return 1; }
        std::cout << rep << "\n";
    } else if (cmd == "debug") {
        runInteractiveDebugger(cli, use_color);
    } else {
        std::cerr << "Unknown command: " << cmd << "\n";
        printUsage(argv[0]);
        return 1;
    }

    return 0;
}
