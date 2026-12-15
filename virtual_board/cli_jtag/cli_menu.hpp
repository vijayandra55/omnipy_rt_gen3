#ifndef CLI_MENU_HPP
#define CLI_MENU_HPP

#include "jtag_client.hpp"
#include <string>

class CliMenu {
public:
    explicit CliMenu(JtagClient &client, const std::string &config_path = "config.ini");
    ~CliMenu() = default;

    void run();

    bool action_scan_jtag();
    bool action_scan_bsr();
    bool action_bsr_extest();
    bool action_bsr_extest_pin();
    bool action_test_all_pins();
    bool action_show_cpu_regs();
    bool action_cpu_control();
    bool action_mem_read();
    bool action_mem_write();
    bool action_flash_firmware(const std::string &path = "");
    bool action_flash_erase();
    bool action_dap_access();
    bool action_ping();
    bool action_change_target();

private:
    JtagClient &m_client;
    std::string m_config_path;
    std::string m_default_firmware;
    uint32_t m_default_target_addr;
    bool m_default_auto_reset;
    bool m_default_auto_run;

    void print_header() const;
    void print_menu() const;
    std::string read_input_line(const std::string &prompt) const;
    int read_input_int(const std::string &prompt, int default_val) const;
    uint32_t read_input_hex(const std::string &prompt, uint32_t default_val) const;
    void load_config();
    void save_config();
};

#endif // CLI_MENU_HPP
