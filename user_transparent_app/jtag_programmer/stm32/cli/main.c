/* ============================================================================
 * STEP 1: DEFAULT CONNECTION TARGET — Edit here or pass `-c / --connect <uri>`
 *         Examples:
 *           serial:///dev/ttyACM0   (Linux OmniPy USB-CDC)
 *           serial://COM3           (Windows OmniPy USB-CDC)
 *           zudp://192.168.0.213:15555  (Wi-Fi Z-UDP)
 *           ztcp://192.168.0.213:15555  (Wi-Fi Z-TCP)
 *           jlayer://127.0.0.1:15554    (Virtual Board / Remote JLayer v1)
 * ============================================================================ */
#ifndef OMNI_BOARD_IP
  #define OMNI_BOARD_IP          "192.168.0.213"
#endif
#ifndef OMNI_BOARD_PORT
  #define OMNI_BOARD_PORT        15555U
#endif
#ifndef OMNI_USE_TCP
  #define OMNI_USE_TCP           0
#endif

#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
  #include <io.h>
  #define cli_isatty_stdout() (_isatty(_fileno(stdout)) != 0)
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
  #endif
  #include <unistd.h>
  #include <sys/time.h>
  #define cli_isatty_stdout() (isatty(STDOUT_FILENO) != 0)
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "stm32_prog_engine.h"

#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ============================================================================
 * Global CLI Runtime State (Progress Bar + Log Renderer + Ctrl+C Abort)
 * ============================================================================ */
typedef struct {
    bool             is_tty;
    bool             use_color;
    bool             verbose;
    bool             quiet;
    bool             bar_visible;
    bool             has_last_prog;
    stm32_progress_t last_prog;
    stm32_phase_t    last_plain_phase;
    uint32_t         last_plain_pct;
    FILE            *log_fp;
} cli_ui_state_t;

static volatile sig_atomic_t g_sigint_abort = 0;

static void on_sigint(int sig)
{
    (void)sig;
    g_sigint_abort = 1;
}

static bool cli_abort_check(void *user)
{
    (void)user;
    return (g_sigint_abort != 0);
}

static void format_timestamp(char *out, size_t cap)
{
#if defined(_WIN32) || defined(WIN32)
    SYSTEMTIME st;
    GetLocalTime(&st);
    snprintf(out, cap, "%02u:%02u:%02u.%03u",
             (unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond, (unsigned)st.wMilliseconds);
#else
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm tm_now;
    localtime_r(&tv.tv_sec, &tm_now);
    snprintf(out, cap, "%02d:%02d:%02d.%03u",
             tm_now.tm_hour, tm_now.tm_min, tm_now.tm_sec, (unsigned)(tv.tv_usec / 1000L));
#endif
}

static void format_bytes(uint32_t bytes, char *out, size_t cap)
{
    if (bytes >= 1024U * 1024U) {
        snprintf(out, cap, "%.2f MB", (double)bytes / (1024.0 * 1024.0));
    } else if (bytes >= 1024U) {
        snprintf(out, cap, "%.1f KB", (double)bytes / 1024.0);
    } else {
        snprintf(out, cap, "%u B", (unsigned)bytes);
    }
}

static void clear_progress_line(cli_ui_state_t *ui)
{
    if (!ui || !ui->is_tty || !ui->bar_visible) return;
    if (ui->use_color) {
        fputs("\r\033[2K", stdout);
    } else {
        fputs("\r                                                                                                    \r", stdout);
    }
    fflush(stdout);
    ui->bar_visible = false;
}

static void render_progress_bar(cli_ui_state_t *ui, const stm32_progress_t *p)
{
    if (!ui || !p || ui->quiet) return;

    const char *phase_str = stm32_phase_name(p->phase);
    char done_s[32], total_s[32];
    format_bytes(p->bytes_done, done_s, sizeof(done_s));
    format_bytes(p->bytes_total, total_s, sizeof(total_s));

    if (!ui->is_tty) {
        /* Non-interactive / piped output: print clean milestone progress lines */
        bool phase_changed = (p->phase != ui->last_plain_phase);
        bool pct_step = (p->overall_percent == 100U) ||
                        (p->overall_percent >= ui->last_plain_pct + 10U);
        if (phase_changed || pct_step) {
            char ts[24];
            format_timestamp(ts, sizeof(ts));
            if (p->bytes_total > 0U) {
                printf("[%s] [PROG] [%-11s] %3u%% (%s / %s, %.1f KB/s, %.2fs) %s\n",
                       ts, phase_str, (unsigned)p->overall_percent,
                       done_s, total_s, p->speed_kbps,
                       (double)p->elapsed_ms / 1000.0, p->status_text);
            } else {
                printf("[%s] [PROG] [%-11s] %3u%% (%.2fs) %s\n",
                       ts, phase_str, (unsigned)p->overall_percent,
                       (double)p->elapsed_ms / 1000.0, p->status_text);
            }
            fflush(stdout);
            if (ui->log_fp) {
                fprintf(ui->log_fp, "[%s] [PROG] [%-11s] %3u%% %s\n",
                        ts, phase_str, (unsigned)p->overall_percent, p->status_text);
                fflush(ui->log_fp);
            }
            ui->last_plain_phase = p->phase;
            ui->last_plain_pct   = p->overall_percent;
        }
        return;
    }

    /* Interactive TTY single-line bar */
    const int bar_w = 26;
    int filled = (int)((p->overall_percent * (uint32_t)bar_w) / 100U);
    if (filled > bar_w) filled = bar_w;

    char bar[64];
    int pos = 0;
    for (int i = 0; i < bar_w; i++) {
        bar[pos++] = (i < filled) ? '#' : '-';
    }
    bar[pos] = '\0';

    const char *c_phase = "";
    const char *c_reset = "";
    if (ui->use_color) {
        c_reset = "\033[0m";
        if (p->phase == STM32_PHASE_DONE)         c_phase = "\033[1;32m";
        else if (p->phase == STM32_PHASE_ERROR)   c_phase = "\033[1;31m";
        else if (p->phase == STM32_PHASE_ABORTED) c_phase = "\033[1;33m";
        else                                      c_phase = "\033[1;36m";
    }

    if (ui->use_color) fputs("\r\033[2K", stdout);
    else fputs("\r", stdout);

    if (p->bytes_total > 0U) {
        printf("%s[%-11s]%s [%s] %3u%%  %s/%s  %.1f KB/s  %.1fs",
               c_phase, phase_str, c_reset, bar, (unsigned)p->overall_percent,
               done_s, total_s, p->speed_kbps, (double)p->elapsed_ms / 1000.0);
    } else {
        printf("%s[%-11s]%s [%s] %3u%%  %.1fs  %.42s",
               c_phase, phase_str, c_reset, bar, (unsigned)p->overall_percent,
               (double)p->elapsed_ms / 1000.0, p->status_text);
    }

    if (p->phase == STM32_PHASE_DONE || p->phase == STM32_PHASE_ERROR || p->phase == STM32_PHASE_ABORTED) {
        fputc('\n', stdout);
        ui->bar_visible = false;
    } else {
        ui->bar_visible = true;
    }
    fflush(stdout);
}

static void cli_progress_cb(const stm32_progress_t *p, void *user)
{
    cli_ui_state_t *ui = (cli_ui_state_t *)user;
    if (!ui || !p) return;
    ui->last_prog = *p;
    ui->has_last_prog = true;
    render_progress_bar(ui, p);
}

static void cli_log_cb(stm32_log_level_t level, const char *message, void *user)
{
    cli_ui_state_t *ui = (cli_ui_state_t *)user;
    if (!ui || !message) return;

    char ts[24];
    format_timestamp(ts, sizeof(ts));

    if (ui->log_fp) {
        fprintf(ui->log_fp, "[%s] [%-4s] %s\n", ts, stm32_log_level_str(level), message);
        fflush(ui->log_fp);
    }

    if (level == STM32_LOG_DEBUG && !ui->verbose) return;
    if (ui->quiet && level < STM32_LOG_ERROR) return;

    bool restore_bar = ui->bar_visible;
    clear_progress_line(ui);

    const char *c_lvl = "";
    const char *c_rst = "";
    if (ui->use_color) {
        c_rst = "\033[0m";
        switch (level) {
        case STM32_LOG_DEBUG: c_lvl = "\033[90m";   break;
        case STM32_LOG_INFO:  c_lvl = "\033[36m";   break;
        case STM32_LOG_OK:    c_lvl = "\033[1;32m"; break;
        case STM32_LOG_WARN:  c_lvl = "\033[1;33m"; break;
        case STM32_LOG_ERROR: c_lvl = "\033[1;31m"; break;
        }
    }

    FILE *out = (level == STM32_LOG_ERROR) ? stderr : stdout;
    fprintf(out, "[%s] %s[%-4s]%s %s\n", ts, c_lvl, stm32_log_level_str(level), c_rst, message);
    fflush(out);

    if (restore_bar && ui->has_last_prog &&
        ui->last_prog.phase != STM32_PHASE_DONE &&
        ui->last_prog.phase != STM32_PHASE_ERROR &&
        ui->last_prog.phase != STM32_PHASE_ABORTED &&
        ui->last_prog.phase != STM32_PHASE_IDLE) {
        render_progress_bar(ui, &ui->last_prog);
    }
}

/* ============================================================================
 * Hex Dump & Help Output
 * ============================================================================ */
static void print_hex_dump(uint32_t base_addr, const uint8_t *buf, uint32_t len)
{
    for (uint32_t off = 0; off < len; off += 16U) {
        printf("0x%08X: ", base_addr + off);
        for (uint32_t c = 0; c < 16U; c++) {
            if (off + c < len) printf("%02X ", (unsigned)buf[off + c]);
            else printf("   ");
            if (c == 7U) putchar(' ');
        }
        printf(" |");
        for (uint32_t c = 0; c < 16U && (off + c) < len; c++) {
            uint8_t b = buf[off + c];
            putchar((b >= 32U && b <= 126U) ? (int)b : '.');
        }
        printf("|\n");
    }
}

static bool is_ipv4_literal(const char *s)
{
    if (!s || !*s) return false;
    int dots = 0, digits = 0;
    for (const char *p = s; *p; p++) {
        if (*p == '.') dots++;
        else if (*p >= '0' && *p <= '9') digits++;
        else return false;
    }
    return (dots == 3 && digits >= 4);
}

static void print_usage(const char *prog)
{
    printf(
        "========================================================================\n"
        "  OmniPy STM32 JTAG / SWD End-User Programmer (CLI)\n"
        "========================================================================\n"
        "Usage:\n"
        "  %s [OPTIONS] <COMMAND> [ARGS]\n"
        "\n"
        "Commands:\n"
        "  program <file>         Erase, program, verify & run (.hex/.bin/.elf/.srec)\n"
        "                         (alias: flash)\n"
        "  probe                  Detect and identify connected STM32 MCU\n"
        "                         (aliases: detect, info)\n"
        "  verify <file>          Verify STM32 flash contents against firmware file\n"
        "  erase                  Erase STM32 flash range (--addr/--size) or --mass\n"
        "  read <out.bin | ->     Read STM32 flash/memory to file (or '-' for hex dump)\n"
        "                         (alias: dump)\n"
        "  reset                  Reset STM32 target (add --halt to reset and halt)\n"
        "  scan-ports             Scan available USB-CDC / Serial ports\n"
        "\n"
        "Connection Options:\n"
        "  -c, --connect <uri>    Target URI:\n"
        "                           serial:///dev/ttyACM0  |  serial://COM3\n"
        "                           zudp://192.168.0.7:15555\n"
        "                           ztcp://192.168.0.7:15555\n"
        "                           jlayer://127.0.0.1:15554\n"
        "  --ip, --host <addr>    OmniPy board IP address (default: %s)\n"
        "  --port <num>           TCP/UDP port (default: %u, or 15554 for jlayer)\n"
        "  --proto <udp|tcp>      Wi-Fi Z-Protocol transport when using --ip\n"
        "  -b, --backend <mode>   auto (default) | fw | sjtag | swd-gpio | jlayer\n"
        "\n"
        "STM32 & Programming Options:\n"
        "  -f, --family <fam>     auto (default), f0, f1, f2, f3, f4, f7, g0, g4,\n"
        "                         l0, l1, l4, l5, h5, h7, u0, u5, c0, wb, wl, wba\n"
        "  -i, --iface <if>       swd (default) | jtag | auto\n"
        "  --freq <hz>            Clock frequency (e.g. 500k, 1M, 2000000; def 500k)\n"
        "  --addr <hex>           Base flash address (default: 0x08000000)\n"
        "  --size <bytes|hex>     Byte count for erase/read (default: 65536 / 256)\n"
        "  --mass                 Full chip mass erase (with 'erase' command)\n"
        "  --halt                 Reset & halt CPU (with 'reset' command)\n"
        "  --tag <name>           SPI Vault tag name (used by 'fw' backend)\n"
        "  --srst                 Use hardware nSRST (J3.3 / PA3) / connect under reset\n"
        "  --k8                   Use K6/K8 header (fw backend only)\n"
        "  --no-dma               Disable TIM8+DMA2 (sjtag backend)\n"
        "  --no-erase             Skip flash erase before programming\n"
        "  --no-verify            Skip CRC32 verification after programming\n"
        "  --no-reset             Do not reset & run target after programming\n"
        "  --hexdump              Also print hex dump for 'read' command\n"
        "\n"
        "Logging & Output Options:\n"
        "  --log-file <path>      Save timestamped log output to file\n"
        "  -v, --verbose          Show debug-level log messages\n"
        "  -q, --quiet            Only show errors and final result\n"
        "  --no-color             Disable ANSI colors\n"
        "  -h, --help             Show this help message\n"
        "\n"
        "Examples:\n"
        "  %s scan-ports\n"
        "  %s -c serial:///dev/ttyACM0 probe\n"
        "  %s -c zudp://192.168.0.7:15555 program app.hex --log-file flash.log\n"
        "  %s -c jlayer://127.0.0.1:15554 program firmware.bin --addr 0x08000000\n"
        "  %s -c serial:///dev/ttyACM0 read - --addr 0x08000000 --size 256\n",
        prog, OMNI_BOARD_IP, (unsigned)OMNI_BOARD_PORT,
        prog, prog, prog, prog, prog);
}

int main(int argc, char **argv)
{
    cli_ui_state_t ui;
    memset(&ui, 0, sizeof(ui));
    ui.is_tty           = cli_isatty_stdout();
    ui.use_color        = ui.is_tty;
    ui.last_plain_phase = STM32_PHASE_IDLE;
    ui.last_plain_pct   = 0U;

#if defined(_WIN32) || defined(WIN32)
    /* Enable ANSI VT sequences on Windows 10/11 consoles when attached to TTY */
    if (ui.is_tty) {
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        if (hOut != INVALID_HANDLE_VALUE && GetConsoleMode(hOut, &mode)) {
            if (!SetConsoleMode(hOut, mode | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */)) {
                ui.use_color = false;
            }
        }
    }
#endif

    const char *explicit_uri = NULL;
    const char *host         = OMNI_BOARD_IP;
    uint16_t    port         = (uint16_t)OMNI_BOARD_PORT;
    bool        port_set     = false;
    bool        use_tcp      = (OMNI_USE_TCP != 0);
    const char *cmd          = NULL;
    const char *arg_file     = NULL;
    const char *log_file     = NULL;
    uint32_t    size_bytes   = 0U;
    bool        size_set     = false;
    bool        mass_erase   = false;
    bool        reset_halt   = false;
    bool        hexdump      = false;

    stm32_prog_options_t opts;
    stm32_prog_default_options(&opts);

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if ((strcmp(a, "-c") == 0 || strcmp(a, "--connect") == 0 || strcmp(a, "--target") == 0) && i + 1 < argc) {
            explicit_uri = argv[++i];
        } else if ((strcmp(a, "--ip") == 0 || strcmp(a, "--host") == 0) && i + 1 < argc) {
            host = argv[++i];
        } else if (strcmp(a, "--port") == 0 && i + 1 < argc) {
            port = (uint16_t)atoi(argv[++i]);
            port_set = true;
        } else if (strcmp(a, "--proto") == 0 && i + 1 < argc) {
            use_tcp = (strcmp(argv[++i], "tcp") == 0);
        } else if ((strcmp(a, "-b") == 0 || strcmp(a, "--backend") == 0) && i + 1 < argc) {
            if (!stm32_parse_backend(argv[++i], &opts.backend)) {
                fprintf(stderr, "Error: unknown backend '%s' (expected auto|fw|sjtag|swd-gpio|jlayer)\n", argv[i]);
                return 2;
            }
        } else if ((strcmp(a, "-f") == 0 || strcmp(a, "--family") == 0) && i + 1 < argc) {
            if (!stm32_parse_family(argv[++i], &opts.family)) {
                fprintf(stderr, "Error: unknown STM32 family '%s'\n", argv[i]);
                return 2;
            }
        } else if ((strcmp(a, "-i") == 0 || strcmp(a, "--iface") == 0) && i + 1 < argc) {
            if (!stm32_parse_iface(argv[++i], &opts.iface)) {
                fprintf(stderr, "Error: unknown interface '%s' (expected swd|jtag|auto)\n", argv[i]);
                return 2;
            }
        } else if (strcmp(a, "--freq") == 0 && i + 1 < argc) {
            if (!stm32_parse_freq_hz(argv[++i], &opts.freq_hz)) {
                fprintf(stderr, "Error: invalid frequency '%s'\n", argv[i]);
                return 2;
            }
        } else if (strcmp(a, "--addr") == 0 && i + 1 < argc) {
            opts.base_addr = (uint32_t)strtoul(argv[++i], NULL, 0);
        } else if (strcmp(a, "--size") == 0 && i + 1 < argc) {
            size_bytes = (uint32_t)strtoul(argv[++i], NULL, 0);
            size_set = true;
        } else if (strcmp(a, "--tag") == 0 && i + 1 < argc) {
            snprintf(opts.vault_tag, sizeof(opts.vault_tag), "%s", argv[++i]);
        } else if (strcmp(a, "--log-file") == 0 && i + 1 < argc) {
            log_file = argv[++i];
        } else if (strcmp(a, "--srst") == 0 || strcmp(a, "--connect-under-reset") == 0) {
            opts.use_srst = true;
        } else if (strcmp(a, "--k8") == 0) {
            opts.use_port_k8 = true;
        } else if (strcmp(a, "--no-dma") == 0) {
            opts.use_dma = false;
        } else if (strcmp(a, "--no-erase") == 0) {
            opts.erase = false;
        } else if (strcmp(a, "--no-verify") == 0) {
            opts.verify = false;
        } else if (strcmp(a, "--no-reset") == 0) {
            opts.reset_run = false;
        } else if (strcmp(a, "--mass") == 0) {
            mass_erase = true;
        } else if (strcmp(a, "--halt") == 0) {
            reset_halt = true;
        } else if (strcmp(a, "--hexdump") == 0) {
            hexdump = true;
        } else if (strcmp(a, "-v") == 0 || strcmp(a, "--verbose") == 0) {
            ui.verbose = true;
        } else if (strcmp(a, "-q") == 0 || strcmp(a, "--quiet") == 0) {
            ui.quiet = true;
        } else if (strcmp(a, "--no-color") == 0) {
            ui.use_color = false;
        } else if (strcmp(a, "program") == 0 || strcmp(a, "flash") == 0 ||
                   strcmp(a, "verify") == 0 || strcmp(a, "read") == 0 || strcmp(a, "dump") == 0) {
            cmd = a;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                arg_file = argv[++i];
            } else if (i + 1 < argc && strcmp(argv[i + 1], "-") == 0) {
                arg_file = argv[++i];
            }
        } else if (strcmp(a, "probe") == 0 || strcmp(a, "detect") == 0 || strcmp(a, "info") == 0 ||
                   strcmp(a, "erase") == 0 || strcmp(a, "reset") == 0 ||
                   strcmp(a, "scan-ports") == 0 || strcmp(a, "ports") == 0) {
            cmd = a;
        } else if (!explicit_uri && is_ipv4_literal(a)) {
            host = a;
        } else if (cmd && !arg_file && a[0] != '-') {
            arg_file = a;
        } else {
            fprintf(stderr, "Error: unrecognized argument '%s'\nUse --help for usage.\n", a);
            return 2;
        }
    }

    if (!cmd) {
        print_usage(argv[0]);
        return 0;
    }

    /* Handle local port scan without connecting */
    if (strcmp(cmd, "scan-ports") == 0 || strcmp(cmd, "ports") == 0) {
        stm32_serial_port_t ports[32];
        size_t n = stm32_enumerate_serial_ports(ports, 32);
        printf("Detected Serial / USB-CDC Ports (%zu):\n", n);
        if (n == 0) {
            printf("  (none found)\n");
        } else {
            for (size_t i = 0; i < n; i++) {
                printf("  %s %s  ->  serial://%s\n",
                       ports[i].is_omnipy ? "*" : "-",
                       ports[i].display_label,
                       ports[i].device_path);
            }
        }
        return 0;
    }

    if (log_file) {
        ui.log_fp = fopen(log_file, "a");
        if (!ui.log_fp) {
            fprintf(stderr, "Warning: could not open log file '%s' for writing.\n", log_file);
        }
    }

    signal(SIGINT, on_sigint);

    /* Build effective connection URI */
    char uri[256];
    if (explicit_uri) {
        snprintf(uri, sizeof(uri), "%s", explicit_uri);
    } else if (opts.backend == STM32_BACKEND_JLAYER) {
        uint16_t jp = port_set ? port : OMNI_JLAYER_DEFAULT_PORT;
        snprintf(uri, sizeof(uri), "jlayer://%s:%u", host, (unsigned)jp);
    } else {
        uint16_t zp = port_set ? port : OMNI_Z_DEFAULT_PORT;
        snprintf(uri, sizeof(uri), "%s://%s:%u", use_tcp ? "ztcp" : "zudp", host, (unsigned)zp);
    }

    stm32_prog_ctx_t ctx;
    stm32_prog_init(&ctx, cli_progress_cb, cli_log_cb, cli_abort_check, &ui);

    omni_status_t st = stm32_prog_connect(&ctx, uri, opts.backend);
    if (st != OMNI_OK) {
        clear_progress_line(&ui);
        if (ui.log_fp) fclose(ui.log_fp);
        return 1;
    }

    int exit_code = 0;
    stm32_op_result_t res;
    memset(&res, 0, sizeof(res));

    if (strcmp(cmd, "probe") == 0 || strcmp(cmd, "detect") == 0 || strcmp(cmd, "info") == 0) {
        stm32_target_info_t info;
        st = stm32_prog_probe(&ctx, &opts, &info);
        clear_progress_line(&ui);
        if (st == OMNI_OK && info.attached && !ui.quiet) {
            printf("\n--- Connected STM32 Target Summary ---\n");
            printf("  Target Name : %s\n", info.target_name);
            printf("  Family      : %s\n", stm32_family_name(info.family));
            printf("  ARM Core    : %s\n", info.core_name);
            printf("  Interface   : %s (%s)\n", stm32_iface_name(info.active_iface),
                   stm32_backend_name(ctx.active_backend));
            printf("  DPIDR/IDCODE: 0x%08X\n", info.dpidr_or_idcode);
            printf("  AP_IDR      : 0x%08X\n", info.ap_idr);
            printf("  CPUID       : 0x%08X\n", info.cpuid);
            printf("  DBGMCU_ID   : 0x%08X (DEV_ID=0x%03X, REV=0x%04X)\n",
                   info.dbgmcu_idcode, (unsigned)info.dev_id, (unsigned)info.rev_id);
            printf("  Memory      : Flash %u KB | RAM %u KB\n",
                   (unsigned)info.flash_kb, (unsigned)info.ram_kb);
            printf("--------------------------------------\n");
        }
        exit_code = (st == OMNI_OK && info.attached) ? 0 : 2;
    } else if (strcmp(cmd, "program") == 0 || strcmp(cmd, "flash") == 0) {
        if (!arg_file) {
            fprintf(stderr, "Error: 'program' requires a firmware file path (.hex/.bin/.elf/.srec).\n");
            exit_code = 2;
        } else {
            st = stm32_prog_program_file(&ctx, arg_file, &opts, &res);
            clear_progress_line(&ui);
            if (!ui.quiet) {
                printf("\n========================================\n");
                printf("  Result  : %s\n", res.aborted ? "ABORTED" : (st == OMNI_OK ? "PASS" : "FAIL"));
                printf("  Summary : %s\n", res.summary);
                if (ctx.last_target.attached) {
                    printf("  Target  : %s\n", ctx.last_target.target_name);
                }
                printf("  File    : %s\n", arg_file);
                printf("  CRC32   : expected=0x%08X  actual=0x%08X\n", res.crc32_expected, res.crc32_actual);
                printf("  Time    : %u ms (%.1f KB/s)\n", (unsigned)res.elapsed_ms, res.avg_kbps);
                printf("========================================\n");
            }
            exit_code = (st == OMNI_OK) ? 0 : (res.aborted ? 130 : 3);
        }
    } else if (strcmp(cmd, "verify") == 0) {
        if (!arg_file) {
            fprintf(stderr, "Error: 'verify' requires a firmware file path.\n");
            exit_code = 2;
        } else {
            st = stm32_prog_verify_file(&ctx, arg_file, &opts, &res);
            clear_progress_line(&ui);
            exit_code = (st == OMNI_OK) ? 0 : 4;
        }
    } else if (strcmp(cmd, "erase") == 0) {
        uint32_t elen = size_set ? size_bytes : 65536U;
        st = stm32_prog_erase(&ctx, opts.base_addr, elen, mass_erase, &opts, &res);
        clear_progress_line(&ui);
        exit_code = (st == OMNI_OK) ? 0 : 3;
    } else if (strcmp(cmd, "read") == 0 || strcmp(cmd, "dump") == 0) {
        bool to_stdout = (!arg_file || strcmp(arg_file, "-") == 0);
        uint32_t rlen = size_set ? size_bytes : (to_stdout ? 256U : 65536U);
        uint8_t *buf = (uint8_t *)malloc(rlen);
        if (!buf) {
            fprintf(stderr, "Error: out of memory allocating %u bytes\n", rlen);
            exit_code = 1;
        } else {
            st = stm32_prog_read_memory(&ctx, opts.base_addr, buf, rlen, &opts, &res);
            clear_progress_line(&ui);
            if (st == OMNI_OK) {
                if (!to_stdout) {
                    FILE *fp = fopen(arg_file, "wb");
                    if (!fp || fwrite(buf, 1, rlen, fp) != rlen) {
                        fprintf(stderr, "Error: failed to write '%s'\n", arg_file);
                        if (fp) fclose(fp);
                        exit_code = 1;
                    } else {
                        fclose(fp);
                        cli_log_cb(STM32_LOG_OK, "Saved readback binary to output file.", &ui);
                    }
                }
                if (to_stdout || hexdump) {
                    printf("\n");
                    print_hex_dump(opts.base_addr, buf, rlen);
                }
            } else {
                exit_code = 3;
            }
            free(buf);
        }
    } else if (strcmp(cmd, "reset") == 0) {
        st = stm32_prog_reset(&ctx, reset_halt, &opts, &res);
        clear_progress_line(&ui);
        exit_code = (st == OMNI_OK) ? 0 : 3;
    }

    stm32_prog_disconnect(&ctx);
    if (ui.log_fp) fclose(ui.log_fp);
    return exit_code;
}
