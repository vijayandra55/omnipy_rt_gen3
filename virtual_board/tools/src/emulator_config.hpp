#ifndef EMULATOR_CONFIG_HPP
#define EMULATOR_CONFIG_HPP

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#if defined(_WIN32) || defined(WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <limits.h>
  #include <sys/stat.h>
  #include <unistd.h>
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

struct EmulatorIniConfig {
    std::string loaded_path;

    /* [Emulator] */
    std::string emulator_ip   = "127.0.0.1";
    std::string bind_ip       = "0.0.0.0";
    std::string advertised_ip = "auto";

    /* [ZLayer] */
    uint16_t zlayer_port      = 15555;

    /* [JTAG] */
    std::string jtag_host;    /* empty => inherit emulator_ip */
    uint16_t jtag_port        = 15554;
    std::string qemu_host     = "127.0.0.1";
    uint16_t qemu_port        = 4545;

    std::string effectiveJtagHost() const
    {
        return !jtag_host.empty() ? jtag_host : emulator_ip;
    }
};

namespace emulator_cfg {

inline std::string trim(const std::string &s)
{
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

inline std::string toLower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

inline bool fileExists(const std::string &path)
{
    if (path.empty()) return false;
#if defined(_WIN32) || defined(WIN32)
    DWORD attrs = ::GetFileAttributesA(path.c_str());
    return (attrs != INVALID_FILE_ATTRIBUTES) && ((attrs & FILE_ATTRIBUTE_DIRECTORY) == 0);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    struct stat st;
    return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
#endif
}

inline std::string executableDir()
{
#if defined(_WIN32) || defined(WIN32)
    char buf[MAX_PATH];
    DWORD n = ::GetModuleFileNameA(nullptr, buf, static_cast<DWORD>(sizeof(buf)));
    if (n > 0 && n < sizeof(buf)) {
        std::string full(buf, n);
        size_t slash = full.find_last_of("\\/");
        if (slash != std::string::npos) {
            return full.substr(0, slash);
        }
    }
#elif defined(__linux__) || defined(LINUX)
    char buf[PATH_MAX];
    ssize_t n = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) {
        buf[n] = '\0';
        std::string full(buf);
        size_t slash = full.find_last_of('/');
        if (slash != std::string::npos) {
            return full.substr(0, slash);
        }
    }
#endif
    return "";
}

inline std::string findEmulatorIni(const std::string &explicit_path = "",
                                   const std::string &hint_dir = "")
{
    if (!explicit_path.empty()) {
        return fileExists(explicit_path) ? explicit_path : "";
    }
    if (const char *env_path = std::getenv("OMNIPY_EMU_INI")) {
        if (env_path[0] && fileExists(env_path)) {
            return env_path;
        }
    }

    std::vector<std::string> candidates;
    if (!hint_dir.empty()) {
        candidates.push_back(hint_dir + "/emulator.ini");
        candidates.push_back(hint_dir + "/../emulator.ini");
    }
    candidates.push_back("emulator.ini");
    candidates.push_back("../emulator.ini");
    candidates.push_back("../../emulator.ini");

    std::string exe_dir = executableDir();
    if (!exe_dir.empty()) {
        candidates.push_back(exe_dir + "/emulator.ini");
        candidates.push_back(exe_dir + "/../emulator.ini");
        candidates.push_back(exe_dir + "/../../emulator.ini");
    }

    for (const auto &c : candidates) {
        if (fileExists(c)) {
            return c;
        }
    }
    return "";
}

inline bool loadEmulatorIni(EmulatorIniConfig &cfg,
                            const std::string &explicit_path = "",
                            const std::string &hint_dir = "")
{
    std::string path = findEmulatorIni(explicit_path, hint_dir);
    if (path.empty()) {
        return false;
    }

    std::ifstream ifs(path);
    if (!ifs) {
        return false;
    }

    cfg.loaded_path = path;
    std::string section;
    std::string line;
    while (std::getline(ifs, line)) {
        /* Strip inline comments starting with # or ; */
        size_t cpos = line.find_first_of("#;");
        if (cpos != std::string::npos) {
            line.erase(cpos);
        }
        line = trim(line);
        if (line.empty()) continue;

        if (line.front() == '[' && line.back() == ']') {
            section = toLower(trim(line.substr(1, line.size() - 2)));
            continue;
        }

        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = toLower(trim(line.substr(0, eq)));
        std::string val = trim(line.substr(eq + 1));

        auto parsePort = [](const std::string &v, uint16_t &dst) {
            if (v.empty()) return;
            long p = std::strtol(v.c_str(), nullptr, 10);
            if (p > 0 && p <= 65535) {
                dst = static_cast<uint16_t>(p);
            }
        };

        if (section == "emulator") {
            if ((key == "ip" || key == "host") && !val.empty()) {
                cfg.emulator_ip = val;
            } else if ((key == "bindip" || key == "bind_ip") && !val.empty()) {
                cfg.bind_ip = val;
            } else if ((key == "advertisedip" || key == "advertised_ip") && !val.empty()) {
                cfg.advertised_ip = val;
            }
        } else if (section == "zlayer") {
            if (key == "port") {
                parsePort(val, cfg.zlayer_port);
            }
        } else if (section == "jtag") {
            if (key == "host" || key == "ip") {
                cfg.jtag_host = val;
            } else if (key == "port") {
                parsePort(val, cfg.jtag_port);
            } else if ((key == "qemuhost" || key == "qemu_host") && !val.empty()) {
                cfg.qemu_host = val;
            } else if (key == "qemuport" || key == "qemu_port") {
                parsePort(val, cfg.qemu_port);
            }
        }
    }
    return true;
}

} /* namespace emulator_cfg */

#endif /* EMULATOR_CONFIG_HPP */
