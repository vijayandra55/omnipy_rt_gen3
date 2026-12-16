#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #include <windows.h>
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
  #endif
  #ifndef _DEFAULT_SOURCE
    #define _DEFAULT_SOURCE
  #endif
  #include <dirent.h>
  #include <unistd.h>
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "stm32_prog_engine.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * ARM Cortex-M & STM32 Hardware Register Definitions
 * ============================================================================ */
#define CM_CPUID_ADDR          0xE000ED00UL
#define STM32_DBGMCU_M347      0xE0042000UL /* F1/F2/F3/F4/F7/G4/L1/L4/WB/WL */
#define STM32_DBGMCU_M0        0x40015800UL /* F0/G0/L0/C0/U0 */
#define STM32_DBGMCU_H7        0x5C001000UL /* H7 */
#define STM32_DBGMCU_M33       0xE0044000UL /* L5/U5/H5/WBA */

/* STM32F2 / F4 / F7 Flash Controller (0x40023C00) */
#define F4_FLASH_KEYR          0x40023C04UL
#define F4_FLASH_SR            0x40023C0CUL
#define F4_FLASH_CR            0x40023C10UL
#define F4_FLASH_SR_BSY        (1UL << 16)
#define F4_FLASH_SR_ERRS       0x000000F2UL
#define F4_FLASH_CR_PG         (1UL << 0)
#define F4_FLASH_CR_SER        (1UL << 1)
#define F4_FLASH_CR_MER        (1UL << 2)
#define F4_FLASH_CR_PSIZE32    (2UL << 8)
#define F4_FLASH_CR_STRT       (1UL << 16)
#define F4_FLASH_CR_LOCK       (1UL << 31)

/* STM32F0 / F1 / F3 Flash Controller (0x40022000) */
#define F1_FLASH_KEYR          0x40022004UL
#define F1_FLASH_SR            0x4002200CUL
#define F1_FLASH_CR            0x40022010UL
#define F1_FLASH_AR            0x40022014UL
#define F1_FLASH_SR_BSY        (1UL << 0)
#define F1_FLASH_SR_ERRS       0x00000014UL /* PGERR | WRPRTERR */
#define F1_FLASH_SR_CLR        0x00000034UL /* EOP | PGERR | WRPRTERR */
#define F1_FLASH_CR_PG         (1UL << 0)
#define F1_FLASH_CR_PER        (1UL << 1)
#define F1_FLASH_CR_MER        (1UL << 2)
#define F1_FLASH_CR_STRT       (1UL << 6)
#define F1_FLASH_CR_LOCK       (1UL << 7)

/* STM32G0 / G4 / L4 Flash Controller (0x40022000) */
#define L4_FLASH_KEYR          0x40022008UL
#define L4_FLASH_SR            0x40022010UL
#define L4_FLASH_CR            0x40022014UL
#define L4_FLASH_SR_BSY        (1UL << 16)
#define L4_FLASH_SR_ERRS       0x0000C3FAUL
#define L4_FLASH_CR_PG         (1UL << 0)
#define L4_FLASH_CR_PER        (1UL << 1)
#define L4_FLASH_CR_MER1       (1UL << 2)
#define L4_FLASH_CR_STRT       (1UL << 16)
#define L4_FLASH_CR_LOCK       (1UL << 31)

#define STM32_FLASH_KEY1       0x45670123UL
#define STM32_FLASH_KEY2       0xCDEF89ABUL

/* ============================================================================
 * Family Table & String Helpers
 * ============================================================================ */
static const stm32_family_desc_t kStm32Families[] = {
    { OMNI_JP_VENDOR_AUTO,     "auto", "Auto-Detect STM32",          "Auto"       },
    { OMNI_JP_VENDOR_STM32F0,  "f0",   "STM32F0xx (Cortex-M0)",      "Cortex-M0"  },
    { OMNI_JP_VENDOR_STM32F1,  "f1",   "STM32F1xx (Cortex-M3)",      "Cortex-M3"  },
    { OMNI_JP_VENDOR_STM32F2,  "f2",   "STM32F2xx (Cortex-M3)",      "Cortex-M3"  },
    { OMNI_JP_VENDOR_STM32F3,  "f3",   "STM32F3xx (Cortex-M4)",      "Cortex-M4"  },
    { OMNI_JP_VENDOR_STM32F4,  "f4",   "STM32F4xx (Cortex-M4)",      "Cortex-M4"  },
    { OMNI_JP_VENDOR_STM32F7,  "f7",   "STM32F7xx (Cortex-M7)",      "Cortex-M7"  },
    { OMNI_JP_VENDOR_STM32G0,  "g0",   "STM32G0xx (Cortex-M0+)",     "Cortex-M0+" },
    { OMNI_JP_VENDOR_STM32G4,  "g4",   "STM32G4xx (Cortex-M4)",      "Cortex-M4"  },
    { OMNI_JP_VENDOR_STM32L0,  "l0",   "STM32L0xx (Cortex-M0+)",     "Cortex-M0+" },
    { OMNI_JP_VENDOR_STM32L1,  "l1",   "STM32L1xx (Cortex-M3)",      "Cortex-M3"  },
    { OMNI_JP_VENDOR_STM32L4,  "l4",   "STM32L4xx / L4+ (Cortex-M4)","Cortex-M4"  },
    { OMNI_JP_VENDOR_STM32L5,  "l5",   "STM32L5xx (Cortex-M33)",     "Cortex-M33" },
    { OMNI_JP_VENDOR_STM32H5,  "h5",   "STM32H5xx (Cortex-M33)",     "Cortex-M33" },
    { OMNI_JP_VENDOR_STM32H7,  "h7",   "STM32H7xx (Cortex-M7)",      "Cortex-M7"  },
    { OMNI_JP_VENDOR_STM32U0,  "u0",   "STM32U0xx (Cortex-M0+)",     "Cortex-M0+" },
    { OMNI_JP_VENDOR_STM32U5,  "u5",   "STM32U5xx (Cortex-M33)",     "Cortex-M33" },
    { OMNI_JP_VENDOR_STM32C0,  "c0",   "STM32C0xx (Cortex-M0+)",     "Cortex-M0+" },
    { OMNI_JP_VENDOR_STM32WB,  "wb",   "STM32WBxx (Cortex-M4)",      "Cortex-M4"  },
    { OMNI_JP_VENDOR_STM32WL,  "wl",   "STM32WLxx (Cortex-M4)",      "Cortex-M4"  },
    { OMNI_JP_VENDOR_STM32WBA, "wba",  "STM32WBAxx (Cortex-M33)",    "Cortex-M33" }
};

static int str_casecmp(const char *a, const char *b)
{
    if (!a || !b) return (a == b) ? 0 : (a ? 1 : -1);
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static bool str_starts_with_ci(const char *s, const char *prefix)
{
    if (!s || !prefix) return false;
    while (*prefix) {
        if (tolower((unsigned char)*s) != tolower((unsigned char)*prefix)) return false;
        s++;
        prefix++;
    }
    return true;
}

const stm32_family_desc_t *stm32_family_table(size_t *out_count)
{
    if (out_count) *out_count = sizeof(kStm32Families) / sizeof(kStm32Families[0]);
    return kStm32Families;
}

const char *stm32_family_name(omni_jp_vendor_t vendor_id)
{
    size_t n = sizeof(kStm32Families) / sizeof(kStm32Families[0]);
    for (size_t i = 0; i < n; i++) {
        if (kStm32Families[i].vendor_id == vendor_id) {
            return kStm32Families[i].display_name;
        }
    }
    return omni_jp_vendor_name((uint8_t)vendor_id);
}

bool stm32_parse_family(const char *str, omni_jp_vendor_t *out_vendor)
{
    if (!str || !str[0]) return false;
    const char *s = str;
    if (str_starts_with_ci(s, "stm32")) s += 5;

    size_t n = sizeof(kStm32Families) / sizeof(kStm32Families[0]);
    for (size_t i = 0; i < n; i++) {
        if (str_casecmp(s, kStm32Families[i].cli_key) == 0 ||
            str_casecmp(str, kStm32Families[i].display_name) == 0) {
            if (out_vendor) *out_vendor = kStm32Families[i].vendor_id;
            return true;
        }
    }
    /* Accept suffix forms like "f4xx", "f103", "f429", "h743", etc. */
    for (size_t i = 1; i < n; i++) {
        size_t klen = strlen(kStm32Families[i].cli_key);
        if (klen >= 2 && strlen(s) >= klen) {
            bool match = true;
            for (size_t k = 0; k < klen; k++) {
                if (tolower((unsigned char)s[k]) != tolower((unsigned char)kStm32Families[i].cli_key[k])) {
                    match = false;
                    break;
                }
            }
            /* Avoid matching "wba" as "wb" */
            if (match && strcmp(kStm32Families[i].cli_key, "wb") == 0 &&
                tolower((unsigned char)s[2]) == 'a') {
                match = false;
            }
            if (match) {
                if (out_vendor) *out_vendor = kStm32Families[i].vendor_id;
                return true;
            }
        }
    }
    return false;
}

const char *stm32_backend_name(stm32_backend_t backend)
{
    switch (backend) {
    case STM32_BACKEND_AUTO:     return "Auto";
    case STM32_BACKEND_FW_VAULT: return "In-Firmware + SPI Vault";
    case STM32_BACKEND_SJTAG:    return "Direct SJTAG/SWD (TIM8+DMA2)";
    case STM32_BACKEND_GPIO_SWD: return "Wiegand GPIO Bit-Bang SWD";
    case STM32_BACKEND_JLAYER:   return "JLayer v1 Remote JTAG";
    default:                     return "Unknown";
    }
}

bool stm32_parse_backend(const char *str, stm32_backend_t *out_backend)
{
    if (!str || !str[0]) return false;
    stm32_backend_t b;
    if (str_casecmp(str, "auto") == 0) b = STM32_BACKEND_AUTO;
    else if (str_casecmp(str, "fw") == 0 || str_casecmp(str, "vault") == 0 ||
             str_casecmp(str, "fw-vault") == 0 || str_casecmp(str, "firmware") == 0)
        b = STM32_BACKEND_FW_VAULT;
    else if (str_casecmp(str, "sjtag") == 0 || str_casecmp(str, "direct") == 0 ||
             str_casecmp(str, "dma") == 0)
        b = STM32_BACKEND_SJTAG;
    else if (str_casecmp(str, "swd-gpio") == 0 || str_casecmp(str, "gpio") == 0 ||
             str_casecmp(str, "bitbang") == 0 || str_casecmp(str, "swd") == 0)
        b = STM32_BACKEND_GPIO_SWD;
    else if (str_casecmp(str, "jlayer") == 0 || str_casecmp(str, "remote") == 0)
        b = STM32_BACKEND_JLAYER;
    else
        return false;

    if (out_backend) *out_backend = b;
    return true;
}

const char *stm32_iface_name(stm32_iface_t iface)
{
    switch (iface) {
    case STM32_IFACE_SWD:  return "SWD";
    case STM32_IFACE_JTAG: return "JTAG";
    case STM32_IFACE_AUTO: return "AUTO";
    default:               return "SWD";
    }
}

bool stm32_parse_iface(const char *str, stm32_iface_t *out_iface)
{
    if (!str || !str[0]) return false;
    stm32_iface_t v;
    if (str_casecmp(str, "swd") == 0) v = STM32_IFACE_SWD;
    else if (str_casecmp(str, "jtag") == 0) v = STM32_IFACE_JTAG;
    else if (str_casecmp(str, "auto") == 0) v = STM32_IFACE_AUTO;
    else return false;
    if (out_iface) *out_iface = v;
    return true;
}

const char *stm32_phase_name(stm32_phase_t phase)
{
    switch (phase) {
    case STM32_PHASE_IDLE:        return "IDLE";
    case STM32_PHASE_CONNECTING:  return "CONNECTING";
    case STM32_PHASE_PROBING:     return "PROBING";
    case STM32_PHASE_UPLOADING:   return "STAGING";
    case STM32_PHASE_HALTING:     return "HALTING";
    case STM32_PHASE_ERASING:     return "ERASING";
    case STM32_PHASE_PROGRAMMING: return "PROGRAMMING";
    case STM32_PHASE_VERIFYING:   return "VERIFYING";
    case STM32_PHASE_READING:     return "READING";
    case STM32_PHASE_RESETTING:   return "RESETTING";
    case STM32_PHASE_DONE:        return "DONE";
    case STM32_PHASE_ERROR:       return "ERROR";
    case STM32_PHASE_ABORTED:     return "ABORTED";
    default:                      return "UNKNOWN";
    }
}

const char *stm32_log_level_str(stm32_log_level_t level)
{
    switch (level) {
    case STM32_LOG_DEBUG: return "DBG";
    case STM32_LOG_INFO:  return "INFO";
    case STM32_LOG_OK:    return "OK";
    case STM32_LOG_WARN:  return "WARN";
    case STM32_LOG_ERROR: return "ERR";
    default:              return "INFO";
    }
}

bool stm32_parse_freq_hz(const char *str, uint32_t *out_hz)
{
    if (!str || !str[0]) return false;
    char *endp = NULL;
    double val = strtod(str, &endp);
    if (endp == str || val <= 0.0) return false;
    while (*endp == ' ' || *endp == '\t') endp++;
    if (*endp == 'm' || *endp == 'M') {
        val *= 1000000.0;
    } else if (*endp == 'k' || *endp == 'K') {
        val *= 1000.0;
    }
    if (val < 1000.0) val = 1000.0;
    if (val > 4000000.0) val = 4000000.0;
    if (out_hz) *out_hz = (uint32_t)(val + 0.5);
    return true;
}

void stm32_prog_default_options(stm32_prog_options_t *opts)
{
    if (!opts) return;
    memset(opts, 0, sizeof(*opts));
    opts->backend     = STM32_BACKEND_AUTO;
    opts->iface       = STM32_IFACE_SWD;
    opts->family      = OMNI_JP_VENDOR_AUTO;
    opts->freq_hz     = OMNI_JP_DEFAULT_FREQ_HZ;
    opts->base_addr   = 0x08000000UL;
    opts->erase       = true;
    opts->verify      = true;
    opts->reset_run   = true;
    opts->use_srst    = false;
    opts->use_port_k8 = false;
    opts->use_dma     = true;
}

void stm32_prog_init(stm32_prog_ctx_t *ctx,
                     stm32_progress_cb_t progress_cb,
                     stm32_log_cb_t log_cb,
                     stm32_abort_cb_t abort_cb,
                     void *cb_user)
{
    if (!ctx) return;
    memset(ctx, 0, sizeof(*ctx));
    ctx->progress_cb = progress_cb;
    ctx->log_cb      = log_cb;
    ctx->abort_cb    = abort_cb;
    ctx->cb_user     = cb_user;
}

/* ============================================================================
 * Logging, Progress, and Abort Helpers
 * ============================================================================ */
static void emit_log(stm32_prog_ctx_t *ctx, stm32_log_level_t level, const char *fmt, ...)
{
    if (!ctx || !ctx->log_cb || !fmt) return;
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    ctx->log_cb(level, buf, ctx->cb_user);
}

static void emit_progress(stm32_prog_ctx_t *ctx,
                          stm32_phase_t phase,
                          uint32_t overall_pct,
                          uint32_t phase_pct,
                          uint32_t bytes_done,
                          uint32_t bytes_total,
                          uint32_t cur_seg,
                          uint32_t total_segs,
                          double speed_kbps,
                          uint32_t elapsed_ms,
                          const char *fmt, ...)
{
    if (!ctx || !ctx->progress_cb) return;
    stm32_progress_t p;
    memset(&p, 0, sizeof(p));
    p.phase           = phase;
    p.overall_percent = (overall_pct > 100U) ? 100U : overall_pct;
    p.phase_percent   = (phase_pct > 100U) ? 100U : phase_pct;
    p.bytes_done      = bytes_done;
    p.bytes_total     = bytes_total;
    p.current_seg     = cur_seg;
    p.total_segs      = total_segs;
    p.speed_kbps      = speed_kbps;
    p.elapsed_ms      = elapsed_ms;
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(p.status_text, sizeof(p.status_text), fmt, ap);
        va_end(ap);
    }
    ctx->progress_cb(&p, ctx->cb_user);
}

static bool is_aborted(stm32_prog_ctx_t *ctx)
{
    return (ctx && ctx->abort_cb && ctx->abort_cb(ctx->cb_user));
}

static uint32_t calc_elapsed_ms(uint64_t t0)
{
    uint64_t now = omni_monotonic_ms();
    return (now >= t0) ? (uint32_t)(now - t0) : 0U;
}

static double calc_kbps(uint32_t bytes, uint64_t t0)
{
    uint32_t ms = calc_elapsed_ms(t0);
    if (ms < 5U) return 0.0;
    return ((double)bytes / 1024.0) / ((double)ms / 1000.0);
}

/* ============================================================================
 * Serial Port Enumeration (Cross-Platform Linux & Windows)
 * ============================================================================ */
#if defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
static bool read_text_trimmed(const char *path, char *out, size_t cap)
{
    if (!out || cap == 0) return false;
    out[0] = '\0';
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    size_t n = fread(out, 1, cap - 1U, fp);
    fclose(fp);
    out[n] = '\0';
    while (n > 0 && (out[n - 1U] == '\n' || out[n - 1U] == '\r' || out[n - 1U] == ' ' || out[n - 1U] == '\t')) {
        out[--n] = '\0';
    }
    return n > 0;
}
#endif

static int cmp_serial_ports(const void *a, const void *b)
{
    const stm32_serial_port_t *pa = (const stm32_serial_port_t *)a;
    const stm32_serial_port_t *pb = (const stm32_serial_port_t *)b;
    if (pa->is_omnipy != pb->is_omnipy) return pa->is_omnipy ? -1 : 1;
    return strcmp(pa->device_path, pb->device_path);
}

size_t stm32_enumerate_serial_ports(stm32_serial_port_t *out_ports, size_t max_ports)
{
    if (!out_ports || max_ports == 0) return 0;
    size_t count = 0;

#if defined(_WIN32) || defined(WIN32)
    char *buf = (char *)calloc(65536, 1);
    if (!buf) return 0;
    DWORD nchars = QueryDosDeviceA(NULL, buf, 65535);
    if (nchars > 0) {
        const char *p = buf;
        const char *end = buf + nchars;
        while (p < end && *p && count < max_ports) {
            if (str_starts_with_ci(p, "COM") && isdigit((unsigned char)p[3])) {
                snprintf(out_ports[count].device_path, sizeof(out_ports[count].device_path), "%s", p);
                snprintf(out_ports[count].display_label, sizeof(out_ports[count].display_label), "%s (Serial / USB-CDC)", p);
                out_ports[count].is_omnipy = false;
                count++;
            }
            p += strlen(p) + 1;
        }
    }
    free(buf);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    DIR *dir = opendir("/dev");
    if (!dir) return 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL && count < max_ports) {
        const char *name = ent->d_name;
        if (strncmp(name, "ttyACM", 6) != 0 && strncmp(name, "ttyUSB", 6) != 0) continue;
        if (strlen(name) > 64U) continue;

        char dev_path[128];
        snprintf(dev_path, sizeof(dev_path), "/dev/%.64s", name);

        char vid[32] = {0}, pid[32] = {0}, prod[64] = {0};
        char sys_path[320];
        snprintf(sys_path, sizeof(sys_path), "/sys/class/tty/%.64s/device/../idVendor", name);
        read_text_trimmed(sys_path, vid, sizeof(vid));
        snprintf(sys_path, sizeof(sys_path), "/sys/class/tty/%.64s/device/../idProduct", name);
        read_text_trimmed(sys_path, pid, sizeof(pid));
        snprintf(sys_path, sizeof(sys_path), "/sys/class/tty/%.64s/device/../product", name);
        read_text_trimmed(sys_path, prod, sizeof(prod));

        bool is_omni = (str_casecmp(vid, "2429") == 0 && str_casecmp(pid, "0041") == 0);
        out_ports[count].is_omnipy = is_omni;
        snprintf(out_ports[count].device_path, sizeof(out_ports[count].device_path), "%.127s", dev_path);
        if (is_omni) {
            snprintf(out_ports[count].display_label, sizeof(out_ports[count].display_label),
                     "OmniPy USB-CDC (%.80s) [2429:0041]", dev_path);
        } else if (vid[0] && pid[0]) {
            snprintf(out_ports[count].display_label, sizeof(out_ports[count].display_label),
                     "%.72s [%.16s:%.16s%s%.60s]", dev_path, vid, pid, prod[0] ? " " : "", prod);
        } else {
            snprintf(out_ports[count].display_label, sizeof(out_ports[count].display_label),
                     "%.127s", dev_path);
        }
        count++;
    }
    closedir(dir);
#endif

    if (count > 1) {
        qsort(out_ports, count, sizeof(stm32_serial_port_t), cmp_serial_ports);
    }
    return count;
}

/* ============================================================================
 * STM32 DBGMCU_IDCODE & Chip Identification Database
 * ============================================================================ */
typedef struct {
    uint16_t         dev_id;
    omni_jp_vendor_t family;
    const char      *name;
    uint32_t         flash_size_reg;
    uint32_t         default_flash_kb;
    uint32_t         default_ram_kb;
    uint32_t         page_size; /* Used by page-based families (F0/F1/F3/G0/G4/L4) */
} stm32_devid_entry_t;

static const stm32_devid_entry_t kStm32DevIds[] = {
    /* STM32F4 */
    { 0x413U, OMNI_JP_VENDOR_STM32F4, "STM32F405/407/415/417", 0x1FFF7A22UL, 1024U, 192U, 0U },
    { 0x419U, OMNI_JP_VENDOR_STM32F4, "STM32F427/429/437/439", 0x1FFF7A22UL, 2048U, 256U, 0U },
    { 0x421U, OMNI_JP_VENDOR_STM32F4, "STM32F446xx",           0x1FFF7A22UL,  512U, 128U, 0U },
    { 0x423U, OMNI_JP_VENDOR_STM32F4, "STM32F401xB/C",         0x1FFF7A22UL,  256U,  64U, 0U },
    { 0x431U, OMNI_JP_VENDOR_STM32F4, "STM32F411xC/E",         0x1FFF7A22UL,  512U, 128U, 0U },
    { 0x433U, OMNI_JP_VENDOR_STM32F4, "STM32F401xD/E",         0x1FFF7A22UL,  512U,  96U, 0U },
    { 0x434U, OMNI_JP_VENDOR_STM32F4, "STM32F469/479",         0x1FFF7A22UL, 2048U, 384U, 0U },
    { 0x441U, OMNI_JP_VENDOR_STM32F4, "STM32F412xx",           0x1FFF7A22UL, 1024U, 256U, 0U },
    { 0x458U, OMNI_JP_VENDOR_STM32F4, "STM32F410xx",           0x1FFF7A22UL,  128U,  32U, 0U },
    { 0x463U, OMNI_JP_VENDOR_STM32F4, "STM32F413/423",         0x1FFF7A22UL, 1536U, 320U, 0U },
    /* STM32F2 */
    { 0x411U, OMNI_JP_VENDOR_STM32F2, "STM32F205/207/215/217", 0x1FFF7A22UL, 1024U, 128U, 0U },
    /* STM32F7 */
    { 0x449U, OMNI_JP_VENDOR_STM32F7, "STM32F74x/75x",         0x1FF0F442UL, 1024U, 320U, 0U },
    { 0x451U, OMNI_JP_VENDOR_STM32F7, "STM32F76x/77x",         0x1FF0F442UL, 2048U, 512U, 0U },
    { 0x452U, OMNI_JP_VENDOR_STM32F7, "STM32F72x/73x",         0x1FF07A22UL,  512U, 256U, 0U },
    /* STM32F1 */
    { 0x412U, OMNI_JP_VENDOR_STM32F1, "STM32F10x Low-Density", 0x1FFFF7E0UL,   32U,  10U, 1024U },
    { 0x410U, OMNI_JP_VENDOR_STM32F1, "STM32F10x Med-Density", 0x1FFFF7E0UL,  128U,  20U, 1024U },
    { 0x414U, OMNI_JP_VENDOR_STM32F1, "STM32F10x High-Density",0x1FFFF7E0UL,  512U,  64U, 2048U },
    { 0x418U, OMNI_JP_VENDOR_STM32F1, "STM32F105/107 Conn",    0x1FFFF7E0UL,  256U,  64U, 2048U },
    { 0x420U, OMNI_JP_VENDOR_STM32F1, "STM32F100 VL LD/MD",    0x1FFFF7E0UL,  128U,   8U, 1024U },
    { 0x428U, OMNI_JP_VENDOR_STM32F1, "STM32F100 VL HD",       0x1FFFF7E0UL,  512U,  32U, 2048U },
    { 0x430U, OMNI_JP_VENDOR_STM32F1, "STM32F10x XL-Density",  0x1FFFF7E0UL, 1024U,  96U, 2048U },
    /* STM32F0 */
    { 0x440U, OMNI_JP_VENDOR_STM32F0, "STM32F05x / F030x8",    0x1FFFF7CCUL,   64U,   8U, 1024U },
    { 0x444U, OMNI_JP_VENDOR_STM32F0, "STM32F03x",             0x1FFFF7CCUL,   32U,   4U, 1024U },
    { 0x445U, OMNI_JP_VENDOR_STM32F0, "STM32F04x / F070x6",    0x1FFFF7CCUL,   32U,   6U, 1024U },
    { 0x448U, OMNI_JP_VENDOR_STM32F0, "STM32F07x",             0x1FFFF7CCUL,  128U,  16U, 2048U },
    { 0x442U, OMNI_JP_VENDOR_STM32F0, "STM32F09x / F030xC",    0x1FFFF7CCUL,  256U,  32U, 2048U },
    /* STM32F3 */
    { 0x422U, OMNI_JP_VENDOR_STM32F3, "STM32F302/303xB/C",     0x1FFFF7CCUL,  256U,  40U, 2048U },
    { 0x432U, OMNI_JP_VENDOR_STM32F3, "STM32F37x",             0x1FFFF7CCUL,  256U,  32U, 2048U },
    { 0x438U, OMNI_JP_VENDOR_STM32F3, "STM32F303x6/8 / F334",  0x1FFFF7CCUL,   64U,  12U, 2048U },
    { 0x439U, OMNI_JP_VENDOR_STM32F3, "STM32F301/302x6/8",     0x1FFFF7CCUL,   64U,  16U, 2048U },
    { 0x446U, OMNI_JP_VENDOR_STM32F3, "STM32F302/303xD/E",     0x1FFFF7CCUL,  512U,  64U, 2048U },
    /* STM32G0 */
    { 0x460U, OMNI_JP_VENDOR_STM32G0, "STM32G07x/08x",         0x1FFF75E0UL,  128U,  36U, 2048U },
    { 0x466U, OMNI_JP_VENDOR_STM32G0, "STM32G03x/04x",         0x1FFF75E0UL,   64U,   8U, 2048U },
    { 0x467U, OMNI_JP_VENDOR_STM32G0, "STM32G0B1/0C1",         0x1FFF75E0UL,  512U, 144U, 2048U },
    { 0x456U, OMNI_JP_VENDOR_STM32G0, "STM32G05x/06x",         0x1FFF75E0UL,   64U,  18U, 2048U },
    /* STM32G4 */
    { 0x468U, OMNI_JP_VENDOR_STM32G4, "STM32G431/441",         0x1FFF75E0UL,  128U,  32U, 2048U },
    { 0x469U, OMNI_JP_VENDOR_STM32G4, "STM32G47x/48x",         0x1FFF75E0UL,  512U, 128U, 2048U },
    { 0x479U, OMNI_JP_VENDOR_STM32G4, "STM32G491/4A1",         0x1FFF75E0UL,  512U, 112U, 2048U },
    /* STM32L4 */
    { 0x415U, OMNI_JP_VENDOR_STM32L4, "STM32L47x/48x",         0x1FFF75E0UL, 1024U, 128U, 2048U },
    { 0x435U, OMNI_JP_VENDOR_STM32L4, "STM32L43x/44x",         0x1FFF75E0UL,  256U,  64U, 2048U },
    { 0x461U, OMNI_JP_VENDOR_STM32L4, "STM32L496/4A6",         0x1FFF75E0UL, 1024U, 320U, 2048U },
    { 0x462U, OMNI_JP_VENDOR_STM32L4, "STM32L45x/46x",         0x1FFF75E0UL,  512U, 160U, 2048U },
    { 0x464U, OMNI_JP_VENDOR_STM32L4, "STM32L41x/42x",         0x1FFF75E0UL,  128U,  40U, 2048U },
    /* STM32H7 */
    { 0x450U, OMNI_JP_VENDOR_STM32H7, "STM32H742/743/753/750", 0x1FF1E880UL, 2048U,1024U, 0U },
    { 0x480U, OMNI_JP_VENDOR_STM32H7, "STM32H7A3/7B3/7B0",     0x08FFF80CUL, 2048U,1408U, 0U },
    { 0x483U, OMNI_JP_VENDOR_STM32H7, "STM32H72x/73x",         0x1FF1E880UL, 1024U, 564U, 0U },
    /* STM32L0 / L1 / L5 / U5 / H5 / C0 / WB / WL */
    { 0x417U, OMNI_JP_VENDOR_STM32L0, "STM32L05x/06x",         0x1FF8007CUL,   64U,   8U, 128U },
    { 0x447U, OMNI_JP_VENDOR_STM32L0, "STM32L07x/08x",         0x1FF8007CUL,  192U,  20U, 128U },
    { 0x416U, OMNI_JP_VENDOR_STM32L1, "STM32L1xx Cat.1/2",     0x1FF8004CUL,  128U,  16U, 256U },
    { 0x472U, OMNI_JP_VENDOR_STM32L5, "STM32L552/562",         0x0BFA05E0UL,  512U, 256U, 2048U },
    { 0x482U, OMNI_JP_VENDOR_STM32U5, "STM32U575/585",         0x0BFA07A0UL, 2048U, 786U, 8192U },
    { 0x484U, OMNI_JP_VENDOR_STM32H5, "STM32H56x/57x",         0x08FFF80CUL, 2048U, 640U, 8192U },
    { 0x443U, OMNI_JP_VENDOR_STM32C0, "STM32C011",             0x1FFF75A0UL,   32U,   6U, 2048U },
    { 0x453U, OMNI_JP_VENDOR_STM32C0, "STM32C031",             0x1FFF75A0UL,   32U,  12U, 2048U },
    { 0x495U, OMNI_JP_VENDOR_STM32WB, "STM32WB5x",             0x1FFF75E0UL, 1024U, 256U, 4096U },
    { 0x497U, OMNI_JP_VENDOR_STM32WL, "STM32WL5x/WLE5",        0x1FFF75E0UL,  256U,  64U, 2048U }
};

static const stm32_devid_entry_t *lookup_devid(uint16_t dev_id)
{
    size_t n = sizeof(kStm32DevIds) / sizeof(kStm32DevIds[0]);
    for (size_t i = 0; i < n; i++) {
        if (kStm32DevIds[i].dev_id == dev_id) return &kStm32DevIds[i];
    }
    return NULL;
}

static const char *cpuid_to_core_name(uint32_t cpuid)
{
    uint16_t part = (uint16_t)((cpuid >> 4) & 0x0FFFU);
    switch (part) {
    case 0xC20U: return "Cortex-M0";
    case 0xC60U: return "Cortex-M0+";
    case 0xC23U: return "Cortex-M3";
    case 0xC24U: return "Cortex-M4";
    case 0xC27U: return "Cortex-M7";
    case 0xD21U: return "Cortex-M33";
    default:     return "ARM Cortex-M";
    }
}

/* ============================================================================
 * Connection Lifecycle
 * ============================================================================ */
static bool parse_jlayer_uri(const char *uri, char *out_host, size_t host_cap, uint16_t *out_port)
{
    const char *p = uri;
    if (str_starts_with_ci(p, "jlayer://")) p += 9;
    else if (str_starts_with_ci(p, "tcp://")) p += 6;
    else if (str_starts_with_ci(p, "ztcp://")) p += 7;
    else if (str_starts_with_ci(p, "zudp://")) p += 7;

    const char *colon = strrchr(p, ':');
    uint16_t port = OMNI_JLAYER_DEFAULT_PORT;
    size_t hlen = strlen(p);
    if (colon && colon > p) {
        int pv = atoi(colon + 1);
        if (pv > 0 && pv <= 65535) {
            port = (uint16_t)pv;
            hlen = (size_t)(colon - p);
        }
    }
    if (hlen == 0 || hlen >= host_cap) return false;
    memcpy(out_host, p, hlen);
    out_host[hlen] = '\0';
    *out_port = port;
    return true;
}

static const char *proto_label(omni_proto_t p)
{
    switch (p) {
    case OMNI_PROTO_Z_UDP: return "Wi-Fi Z-UDP";
    case OMNI_PROTO_Z_TCP: return "Wi-Fi Z-TCP";
    case OMNI_PROTO_UDP:   return "Plain UDP";
    case OMNI_PROTO_TCP:   return "Plain TCP";
    case OMNI_PROTO_UART:  return "USB-CDC Serial";
    default:               return "Unknown";
    }
}

void stm32_prog_disconnect(stm32_prog_ctx_t *ctx)
{
    if (!ctx) return;
    if (ctx->sjtag_open) {
        (void)omni_sjtag_close(&ctx->sjtag);
        ctx->sjtag_open = false;
    }
    if (ctx->swd_open) {
        (void)omni_swd_deinit(&ctx->swd);
        ctx->swd_open = false;
    }
    if (ctx->dev) {
        omni_disconnect(ctx->dev);
        ctx->dev = NULL;
    }
    if (ctx->jlayer) {
        omni_jlayer_disconnect(ctx->jlayer);
        ctx->jlayer = NULL;
    }
    ctx->connected = false;
    memset(&ctx->last_target, 0, sizeof(ctx->last_target));
    emit_log(ctx, STM32_LOG_INFO, "Disconnected.");
}

omni_status_t stm32_prog_connect(stm32_prog_ctx_t *ctx,
                                 const char *uri,
                                 stm32_backend_t backend)
{
    if (!ctx || !uri || !uri[0]) return OMNI_ERR_INVALID_ARG;

    if (ctx->connected) {
        stm32_prog_disconnect(ctx);
    }

    ctx->requested_backend = backend;
    snprintf(ctx->uri, sizeof(ctx->uri), "%s", uri);
    ctx->board_version[0] = '\0';
    ctx->transport_name[0] = '\0';

    /* Auto-detect JLayer URI if requested backend is AUTO */
    stm32_backend_t eff = backend;
    if (eff == STM32_BACKEND_AUTO) {
        if (str_starts_with_ci(uri, "jlayer://") || strstr(uri, ":15554") != NULL) {
            eff = STM32_BACKEND_JLAYER;
        }
    }

    emit_progress(ctx, STM32_PHASE_CONNECTING, 10, 10, 0, 0, 0, 0, 0.0, 0,
                  "Connecting to %s (%s)...", uri, stm32_backend_name(eff));
    emit_log(ctx, STM32_LOG_INFO, "Connecting to '%s' (backend=%s)...", uri, stm32_backend_name(eff));

    if (eff == STM32_BACKEND_JLAYER) {
        char host[192] = {0};
        uint16_t port = OMNI_JLAYER_DEFAULT_PORT;
        if (!parse_jlayer_uri(uri, host, sizeof(host), &port)) {
            emit_log(ctx, STM32_LOG_ERROR, "Invalid JLayer host/port URI: '%s'", uri);
            return OMNI_ERR_INVALID_ARG;
        }
        ctx->jlayer = omni_jlayer_connect(host, port, 10000U);
        if (!ctx->jlayer) {
            emit_log(ctx, STM32_LOG_ERROR, "Failed to connect to JLayer v1 server at %s:%u",
                     host, (unsigned)port);
            return OMNI_ERR_CONNECT;
        }
        char ping_reply[64] = {0};
        omni_status_t pst = omni_jlayer_ping(ctx->jlayer, ping_reply, sizeof(ping_reply));
        if (pst != OMNI_OK) {
            emit_log(ctx, STM32_LOG_WARN, "JLayer connected but PING returned %s (%s)",
                     omni_status_str(pst), omni_jlayer_last_error(ctx->jlayer));
        }
        char info_reply[256] = {0};
        if (omni_jlayer_info(ctx->jlayer, info_reply, sizeof(info_reply)) == OMNI_OK && info_reply[0]) {
            /* Flatten newlines into one clean summary line */
            for (char *q = info_reply; *q; q++) {
                if (*q == '\r' || *q == '\n') *q = ' ';
            }
            snprintf(ctx->board_version, sizeof(ctx->board_version), "%.127s", info_reply);
        } else {
            snprintf(ctx->board_version, sizeof(ctx->board_version), "JLayer v1 Server (%.96s:%u)",
                     host, (unsigned)port);
        }
        snprintf(ctx->transport_name, sizeof(ctx->transport_name), "JLayer TCP:%u", (unsigned)port);
        ctx->active_backend = STM32_BACKEND_JLAYER;
        ctx->connected = true;
        emit_log(ctx, STM32_LOG_OK, "Connected [%s] — %s", ctx->transport_name, ctx->board_version);
        emit_progress(ctx, STM32_PHASE_IDLE, 100, 100, 0, 0, 0, 0, 0.0, 0, "Connected");
        return OMNI_OK;
    }

    /* Z-Protocol / USB-CDC connection */
    ctx->dev = omni_connect(uri);
    if (!ctx->dev) {
        emit_log(ctx, STM32_LOG_ERROR, "Failed to open OmniPy connection to '%s'", uri);
        emit_progress(ctx, STM32_PHASE_ERROR, 0, 0, 0, 0, 0, 0, 0.0, 0, "Connection failed");
        return OMNI_ERR_CONNECT;
    }
    omni_set_timeout_ms(ctx->dev, 4000U);
    snprintf(ctx->transport_name, sizeof(ctx->transport_name), "%s",
             proto_label(omni_get_protocol(ctx->dev)));

    char ver[128] = {0};
    omni_status_t vst = omni_get_version(ctx->dev, ver, sizeof(ver));
    if (vst == OMNI_OK && ver[0]) {
        /* Trim trailing CR/LF */
        size_t vl = strlen(ver);
        while (vl > 0 && (ver[vl - 1] == '\r' || ver[vl - 1] == '\n' || ver[vl - 1] == ' ')) ver[--vl] = '\0';
        snprintf(ctx->board_version, sizeof(ctx->board_version), "%s", ver);
    } else {
        snprintf(ctx->board_version, sizeof(ctx->board_version), "(firmware version unavailable)");
        emit_log(ctx, STM32_LOG_WARN, "Connected to %s, version query returned: %s",
                 uri, omni_status_str(vst));
    }

    /* Resolve AUTO backend safely without disturbing attached target pins */
    if (eff == STM32_BACKEND_AUTO) {
        omni_wire_jtag_prog_t st_probe;
        memset(&st_probe, 0, sizeof(st_probe));
        omni_set_timeout_ms(ctx->dev, 1500U);
        if (omni_jtag_prog_status(ctx->dev, &st_probe) == OMNI_OK) {
            eff = STM32_BACKEND_FW_VAULT;
            emit_log(ctx, STM32_LOG_INFO, "Auto-detected OmniPy In-Firmware Programmer (CMD 174 + W25Q128 Vault).");
        } else {
            omni_sjtag_info_t sji;
            memset(&sji, 0, sizeof(sji));
            ctx->sjtag.dev = ctx->dev;
            if (omni_sjtag_get_info(&ctx->sjtag, &sji) == OMNI_OK) {
                eff = STM32_BACKEND_SJTAG;
                emit_log(ctx, STM32_LOG_INFO, "Auto-detected Direct Synthetic JTAG/SWD Engine (CMD 175, TIM8+DMA2).");
            } else {
                eff = STM32_BACKEND_GPIO_SWD;
                emit_log(ctx, STM32_LOG_INFO, "Falling back to zero-FW-change Wiegand GPIO SWD backend.");
            }
            ctx->sjtag.dev = NULL;
        }
        omni_set_timeout_ms(ctx->dev, 4000U);
    }

    ctx->active_backend = eff;
    ctx->connected = true;

    emit_log(ctx, STM32_LOG_OK, "Connected [%s] %s — FW: %s | Backend: %s",
             ctx->transport_name, uri, ctx->board_version, stm32_backend_name(ctx->active_backend));
    emit_progress(ctx, STM32_PHASE_IDLE, 100, 100, 0, 0, 0, 0, 0.0, 0, "Connected");
    return OMNI_OK;
}

/* ============================================================================
 * SJTAG Session Helpers & Multi-Family STM32 Flash Algorithms
 * ============================================================================ */
static omni_status_t sjtag_ensure_open(stm32_prog_ctx_t *ctx,
                                       stm32_iface_t iface,
                                       uint32_t freq_hz,
                                       bool use_dma,
                                       bool use_srst)
{
    omni_sjtag_iface_t si = (iface == STM32_IFACE_JTAG) ? OMNI_SJTAG_IFACE_JTAG : OMNI_SJTAG_IFACE_SWD;
    uint32_t f = freq_hz ? freq_hz : OMNI_SJTAG_DEFAULT_FREQ_HZ;
    omni_sjtag_config_t cfg = omni_sjtag_default_config(si, f);
    cfg.use_dma = use_dma ? 1U : 0U;
    if (use_srst) cfg.flags |= OMNI_SJTAG_CFG_USE_SRST;

    if (ctx->sjtag_open) {
        if (ctx->sjtag.cfg.iface == cfg.iface &&
            ctx->sjtag.cfg.freq_hz == cfg.freq_hz &&
            ctx->sjtag.cfg.use_dma == cfg.use_dma) {
            return OMNI_OK;
        }
        (void)omni_sjtag_close(&ctx->sjtag);
        ctx->sjtag_open = false;
    }

    omni_status_t st = omni_sjtag_open(&ctx->sjtag, ctx->dev, &cfg);
    if (st == OMNI_OK) {
        ctx->sjtag_open = true;
    }
    return st;
}

/* Read STM32 DBGMCU_IDCODE and populate stm32_target_info_t using generic mem_read32 callback */
typedef omni_status_t (*mem_rd32_fn_t)(void *hw, uint32_t addr, uint32_t *out_val);

static void populate_stm32_id_from_mem(stm32_target_info_t *info,
                                       mem_rd32_fn_t rd32,
                                       void *hw,
                                       omni_jp_vendor_t hint)
{
    uint32_t cpuid = 0;
    if (rd32(hw, CM_CPUID_ADDR, &cpuid) == OMNI_OK) {
        info->cpuid = cpuid;
    }
    snprintf(info->core_name, sizeof(info->core_name), "%s", cpuid_to_core_name(info->cpuid));

    uint16_t part = (uint16_t)((info->cpuid >> 4) & 0x0FFFU);
    uint32_t dbgmcu = 0;
    uint32_t primary_addr = STM32_DBGMCU_M347;
    if (part == 0xC20U || part == 0xC60U) primary_addr = STM32_DBGMCU_M0;
    else if (part == 0xD21U) primary_addr = STM32_DBGMCU_M33;

    if (rd32(hw, primary_addr, &dbgmcu) != OMNI_OK || (dbgmcu & 0x0FFFU) == 0U || dbgmcu == 0xFFFFFFFFUL) {
        /* Try H7 address on Cortex-M7 or fallback M347 */
        uint32_t alt = (part == 0xC27U) ? STM32_DBGMCU_H7 : STM32_DBGMCU_M347;
        uint32_t v2 = 0;
        if (rd32(hw, alt, &v2) == OMNI_OK && (v2 & 0x0FFFU) != 0U && v2 != 0xFFFFFFFFUL) {
            dbgmcu = v2;
        }
    }

    info->dbgmcu_idcode = dbgmcu;
    info->dev_id        = (uint16_t)(dbgmcu & 0x0FFFU);
    info->rev_id        = (uint16_t)((dbgmcu >> 16) & 0xFFFFU);

    const stm32_devid_entry_t *ent = lookup_devid(info->dev_id);
    if (ent) {
        info->family   = ent->family;
        info->flash_kb = ent->default_flash_kb;
        info->ram_kb   = ent->default_ram_kb;

        /* Read exact flash size register when possible */
        if (ent->flash_size_reg != 0U) {
            uint32_t fw = 0;
            uint32_t aligned = ent->flash_size_reg & ~3UL;
            if (rd32(hw, aligned, &fw) == OMNI_OK) {
                uint16_t fkb = (ent->flash_size_reg & 2U)
                                   ? (uint16_t)((fw >> 16) & 0xFFFFU)
                                   : (uint16_t)(fw & 0xFFFFU);
                if (fkb >= 8U && fkb <= 4096U) {
                    info->flash_kb = fkb;
                }
            }
        }
        snprintf(info->target_name, sizeof(info->target_name), "%s (%u KB)",
                 ent->name, (unsigned)info->flash_kb);
    } else if (hint != OMNI_JP_VENDOR_AUTO) {
        info->family = hint;
        snprintf(info->target_name, sizeof(info->target_name), "%s (DevID 0x%03X)",
                 stm32_family_name(hint), (unsigned)info->dev_id);
    } else {
        info->family = OMNI_JP_VENDOR_STM32F4;
        snprintf(info->target_name, sizeof(info->target_name), "STM32 %s (DevID 0x%03X)",
                 info->core_name, (unsigned)info->dev_id);
    }
}

static omni_status_t sjtag_rd32_adapter(void *hw, uint32_t addr, uint32_t *out_val)
{
    return omni_sjtag_mem_read32((omni_sjtag_t *)hw, addr, out_val);
}

static omni_status_t swd_rd32_adapter(void *hw, uint32_t addr, uint32_t *out_val)
{
    return omni_swd_mem_read32((omni_swd_t *)hw, addr, out_val);
}

/* STM32F2 / F4 / F7 sector geometry helper */
static bool f247_sector_info(omni_jp_vendor_t family, uint16_t dev_id,
                             uint32_t addr, uint32_t *out_start, uint32_t *out_size, uint8_t *out_snb)
{
    static const uint32_t sz_f4[12] = {
        16384U, 16384U, 16384U, 16384U, 65536U,
        131072U, 131072U, 131072U, 131072U, 131072U, 131072U, 131072U
    };
    static const uint32_t sz_f7_big[12] = {
        32768U, 32768U, 32768U, 32768U, 131072U,
        262144U, 262144U, 262144U, 262144U, 262144U, 262144U, 262144U
    };

    if (addr < 0x08000000UL || addr >= 0x08200000UL) return false;
    bool use_f7_big = (family == OMNI_JP_VENDOR_STM32F7 && dev_id != 0x452U);

    if (use_f7_big) {
        uint32_t off = addr - 0x08000000UL;
        uint32_t acc = 0;
        for (uint8_t s = 0; s < 12U; s++) {
            if (off < acc + sz_f7_big[s]) {
                if (out_start) *out_start = 0x08000000UL + acc;
                if (out_size)  *out_size  = sz_f7_big[s];
                if (out_snb)   *out_snb   = s;
                return true;
            }
            acc += sz_f7_big[s];
        }
        return false;
    }

    uint8_t  bank = (addr >= 0x08100000UL) ? 1U : 0U;
    uint32_t base = bank ? 0x08100000UL : 0x08000000UL;
    uint32_t off  = addr - base;
    uint32_t acc  = 0U;
    for (uint8_t s = 0; s < 12U; s++) {
        if (off < acc + sz_f4[s]) {
            if (out_start) *out_start = base + acc;
            if (out_size)  *out_size  = sz_f4[s];
            if (out_snb)   *out_snb   = bank ? (uint8_t)(16U + s) : s;
            return true;
        }
        acc += sz_f4[s];
    }
    return false;
}

static omni_status_t sj_f247_wait(omni_sjtag_t *sj, uint32_t timeout_ms)
{
    uint32_t elapsed = 0;
    while (elapsed < timeout_ms) {
        uint32_t sr = 0;
        omni_status_t st = omni_sjtag_mem_read32(sj, F4_FLASH_SR, &sr);
        if (st != OMNI_OK) return st;
        if ((sr & F4_FLASH_SR_BSY) == 0U) {
            if (sr & F4_FLASH_SR_ERRS) {
                (void)omni_sjtag_mem_write32(sj, F4_FLASH_SR, F4_FLASH_SR_ERRS);
                return OMNI_ERR_HW;
            }
            return OMNI_OK;
        }
        omni_sleep_ms(2U);
        elapsed += 2U;
    }
    return OMNI_ERR_TIMEOUT;
}

static omni_status_t sj_f247_unlock(omni_sjtag_t *sj)
{
    uint32_t cr = 0;
    omni_status_t st = omni_sjtag_mem_read32(sj, F4_FLASH_CR, &cr);
    if (st != OMNI_OK) return st;
    if (cr & F4_FLASH_CR_LOCK) {
        st = omni_sjtag_mem_write32(sj, F4_FLASH_KEYR, STM32_FLASH_KEY1);
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, F4_FLASH_KEYR, STM32_FLASH_KEY2);
        if (st != OMNI_OK) return st;
    }
    return omni_sjtag_mem_write32(sj, F4_FLASH_SR, F4_FLASH_SR_ERRS);
}

static omni_status_t sj_f013_wait(omni_sjtag_t *sj, uint32_t timeout_ms)
{
    uint32_t elapsed = 0;
    while (elapsed < timeout_ms) {
        uint32_t sr = 0;
        omni_status_t st = omni_sjtag_mem_read32(sj, F1_FLASH_SR, &sr);
        if (st != OMNI_OK) return st;
        if ((sr & F1_FLASH_SR_BSY) == 0U) {
            if (sr & F1_FLASH_SR_ERRS) {
                (void)omni_sjtag_mem_write32(sj, F1_FLASH_SR, F1_FLASH_SR_CLR);
                return OMNI_ERR_HW;
            }
            return OMNI_OK;
        }
        omni_sleep_ms(1U);
        elapsed += 1U;
    }
    return OMNI_ERR_TIMEOUT;
}

static omni_status_t sj_f013_unlock(omni_sjtag_t *sj)
{
    uint32_t cr = 0;
    omni_status_t st = omni_sjtag_mem_read32(sj, F1_FLASH_CR, &cr);
    if (st != OMNI_OK) return st;
    if (cr & F1_FLASH_CR_LOCK) {
        st = omni_sjtag_mem_write32(sj, F1_FLASH_KEYR, STM32_FLASH_KEY1);
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, F1_FLASH_KEYR, STM32_FLASH_KEY2);
        if (st != OMNI_OK) return st;
    }
    return omni_sjtag_mem_write32(sj, F1_FLASH_SR, F1_FLASH_SR_CLR);
}

static omni_status_t sj_g04l4_wait(omni_sjtag_t *sj, uint32_t timeout_ms)
{
    uint32_t elapsed = 0;
    while (elapsed < timeout_ms) {
        uint32_t sr = 0;
        omni_status_t st = omni_sjtag_mem_read32(sj, L4_FLASH_SR, &sr);
        if (st != OMNI_OK) return st;
        if ((sr & L4_FLASH_SR_BSY) == 0U) {
            if (sr & L4_FLASH_SR_ERRS) {
                (void)omni_sjtag_mem_write32(sj, L4_FLASH_SR, L4_FLASH_SR_ERRS);
                return OMNI_ERR_HW;
            }
            return OMNI_OK;
        }
        omni_sleep_ms(1U);
        elapsed += 1U;
    }
    return OMNI_ERR_TIMEOUT;
}

static omni_status_t sj_g04l4_unlock(omni_sjtag_t *sj)
{
    uint32_t cr = 0;
    omni_status_t st = omni_sjtag_mem_read32(sj, L4_FLASH_CR, &cr);
    if (st != OMNI_OK) return st;
    if (cr & L4_FLASH_CR_LOCK) {
        st = omni_sjtag_mem_write32(sj, L4_FLASH_KEYR, STM32_FLASH_KEY1);
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, L4_FLASH_KEYR, STM32_FLASH_KEY2);
        if (st != OMNI_OK) return st;
    }
    return omni_sjtag_mem_write32(sj, L4_FLASH_SR, L4_FLASH_SR_ERRS);
}

static bool is_f247_family(omni_jp_vendor_t f)
{
    return (f == OMNI_JP_VENDOR_STM32F4 || f == OMNI_JP_VENDOR_STM32F2 || f == OMNI_JP_VENDOR_STM32F7);
}

static bool is_f013_family(omni_jp_vendor_t f)
{
    return (f == OMNI_JP_VENDOR_STM32F1 || f == OMNI_JP_VENDOR_STM32F0 || f == OMNI_JP_VENDOR_STM32F3);
}

static bool is_g04l4_family(omni_jp_vendor_t f)
{
    return (f == OMNI_JP_VENDOR_STM32G0 || f == OMNI_JP_VENDOR_STM32G4 || f == OMNI_JP_VENDOR_STM32L4);
}

static uint32_t stm32_page_size_for(omni_jp_vendor_t family, uint16_t dev_id)
{
    const stm32_devid_entry_t *ent = lookup_devid(dev_id);
    if (ent && ent->page_size > 0U) return ent->page_size;
    if (family == OMNI_JP_VENDOR_STM32F1 || family == OMNI_JP_VENDOR_STM32F0) return 1024U;
    return 2048U;
}

static omni_status_t sj_erase_range(stm32_prog_ctx_t *ctx,
                                    omni_jp_vendor_t family,
                                    uint16_t dev_id,
                                    uint32_t addr,
                                    uint32_t len,
                                    bool mass_erase,
                                    uint32_t pct_start,
                                    uint32_t pct_end,
                                    uint64_t t0)
{
    omni_sjtag_t *sj = &ctx->sjtag;
    omni_status_t st = omni_sjtag_cpu_halt(sj);
    if (st != OMNI_OK) return st;

    if (is_f247_family(family)) {
        st = sj_f247_unlock(sj);
        if (st != OMNI_OK) return st;

        if (mass_erase) {
            emit_log(ctx, STM32_LOG_INFO, "Executing Mass Erase on %s...", stm32_family_name(family));
            emit_progress(ctx, STM32_PHASE_ERASING, pct_start, 10, 0, 0, 0, 0, 0.0,
                          calc_elapsed_ms(t0), "Mass erasing STM32 flash...");
            uint32_t cr = F4_FLASH_CR_MER | F4_FLASH_CR_PSIZE32;
            st = omni_sjtag_mem_write32(sj, F4_FLASH_CR, cr);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F4_FLASH_CR, cr | F4_FLASH_CR_STRT);
            if (st == OMNI_OK) st = sj_f247_wait(sj, 25000U);
            (void)omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_LOCK);
            if (st == OMNI_OK) {
                emit_progress(ctx, STM32_PHASE_ERASING, pct_end, 100, 0, 0, 0, 0, 0.0,
                              calc_elapsed_ms(t0), "Mass erase complete");
            }
            return st;
        }

        uint32_t mask = 0U;
        uint32_t total_sectors = 0U;
        uint64_t cur = addr, end = (uint64_t)addr + len;
        while (cur < end) {
            uint32_t s_start = 0, s_size = 0;
            uint8_t snb = 0;
            if (!f247_sector_info(family, dev_id, (uint32_t)cur, &s_start, &s_size, &snb)) {
                (void)omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_LOCK);
                return OMNI_ERR_INVALID_ARG;
            }
            uint8_t idx = (snb >= 16U) ? (uint8_t)(12U + (snb - 16U)) : snb;
            if (idx < 24U && (mask & (1UL << idx)) == 0U) {
                mask |= (1UL << idx);
                total_sectors++;
            }
            cur = (uint64_t)s_start + s_size;
        }

        uint32_t done_sectors = 0U;
        for (uint8_t idx = 0; idx < 24U && st == OMNI_OK; idx++) {
            if ((mask & (1UL << idx)) == 0U) continue;
            if (is_aborted(ctx)) { st = OMNI_ERR_IO; break; }
            uint8_t snb = (idx < 12U) ? idx : (uint8_t)(16U + (idx - 12U));
            emit_log(ctx, STM32_LOG_INFO, "  Erasing Flash Sector %u (SNB=%u) [%u/%u]...",
                     (unsigned)idx, (unsigned)snb, done_sectors + 1U, total_sectors);
            uint32_t ph = total_sectors ? (done_sectors * 100U) / total_sectors : 0U;
            uint32_t ov = pct_start + ((pct_end - pct_start) * ph) / 100U;
            emit_progress(ctx, STM32_PHASE_ERASING, ov, ph, 0U, 0U,
                          done_sectors + 1U, total_sectors, 0.0, calc_elapsed_ms(t0),
                          "Erasing sector %u (%u/%u)...", (unsigned)idx, done_sectors + 1U, total_sectors);

            uint32_t cr = F4_FLASH_CR_SER | F4_FLASH_CR_PSIZE32 | ((uint32_t)snb << 3);
            st = omni_sjtag_mem_write32(sj, F4_FLASH_CR, cr);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F4_FLASH_CR, cr | F4_FLASH_CR_STRT);
            if (st == OMNI_OK) st = sj_f247_wait(sj, 4000U);
            done_sectors++;
        }
        (void)omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_LOCK);
        if (st == OMNI_OK) {
            emit_progress(ctx, STM32_PHASE_ERASING, pct_end, 100, total_sectors, total_sectors,
                          total_sectors, total_sectors, 0.0, calc_elapsed_ms(t0),
                          "Erased %u sector(s)", total_sectors);
        }
        return st;
    }

    if (is_f013_family(family)) {
        st = sj_f013_unlock(sj);
        if (st != OMNI_OK) return st;

        if (mass_erase) {
            emit_log(ctx, STM32_LOG_INFO, "Executing Mass Erase on %s...", stm32_family_name(family));
            st = omni_sjtag_mem_write32(sj, F1_FLASH_CR, F1_FLASH_CR_MER);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_CR, F1_FLASH_CR_MER | F1_FLASH_CR_STRT);
            if (st == OMNI_OK) st = sj_f013_wait(sj, 15000U);
            (void)omni_sjtag_mem_write32(sj, F1_FLASH_CR, F1_FLASH_CR_LOCK);
            return st;
        }

        uint32_t psz   = stm32_page_size_for(family, dev_id);
        uint32_t p0    = addr & ~(psz - 1UL);
        uint32_t p1    = (addr + len - 1U) & ~(psz - 1UL);
        uint32_t total = ((p1 - p0) / psz) + 1U;
        uint32_t done  = 0U;

        emit_log(ctx, STM32_LOG_INFO, "  Erasing %u page(s) (%u B/page) @ 0x%08X..0x%08X...",
                 total, psz, p0, p1 + psz - 1U);
        for (uint32_t p = p0; st == OMNI_OK; p += psz) {
            if (is_aborted(ctx)) { st = OMNI_ERR_IO; break; }
            st = omni_sjtag_mem_write32(sj, F1_FLASH_CR, F1_FLASH_CR_PER);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_AR, p);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_CR, F1_FLASH_CR_PER | F1_FLASH_CR_STRT);
            if (st == OMNI_OK) st = sj_f013_wait(sj, 200U);
            done++;
            uint32_t ph = (done * 100U) / total;
            uint32_t ov = pct_start + ((pct_end - pct_start) * ph) / 100U;
            emit_progress(ctx, STM32_PHASE_ERASING, ov, ph, done * psz, total * psz,
                          done, total, 0.0, calc_elapsed_ms(t0),
                          "Erasing page %u/%u (0x%08X)...", done, total, p);
            if (p >= p1) break;
        }
        (void)omni_sjtag_mem_write32(sj, F1_FLASH_CR, F1_FLASH_CR_LOCK);
        return st;
    }

    if (is_g04l4_family(family)) {
        st = sj_g04l4_unlock(sj);
        if (st != OMNI_OK) return st;

        if (mass_erase) {
            emit_log(ctx, STM32_LOG_INFO, "Executing Mass Erase on %s...", stm32_family_name(family));
            st = omni_sjtag_mem_write32(sj, L4_FLASH_CR, L4_FLASH_CR_MER1);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, L4_FLASH_CR, L4_FLASH_CR_MER1 | L4_FLASH_CR_STRT);
            if (st == OMNI_OK) st = sj_g04l4_wait(sj, 15000U);
            (void)omni_sjtag_mem_write32(sj, L4_FLASH_CR, L4_FLASH_CR_LOCK);
            return st;
        }

        uint32_t psz   = 2048U;
        if (addr < 0x08000000UL) {
            (void)omni_sjtag_mem_write32(sj, L4_FLASH_CR, L4_FLASH_CR_LOCK);
            return OMNI_ERR_INVALID_ARG;
        }
        uint32_t first_pg = (addr - 0x08000000UL) / psz;
        uint32_t last_pg  = (addr + len - 1U - 0x08000000UL) / psz;
        uint32_t total    = (last_pg - first_pg) + 1U;
        uint32_t done     = 0U;

        emit_log(ctx, STM32_LOG_INFO, "  Erasing %u page(s) (2 KB/page) #%u..#%u...",
                 total, first_pg, last_pg);
        for (uint32_t pg = first_pg; st == OMNI_OK && pg <= last_pg; pg++) {
            if (is_aborted(ctx)) { st = OMNI_ERR_IO; break; }
            uint32_t cr = L4_FLASH_CR_PER | ((pg & 0xFFU) << 3);
            st = omni_sjtag_mem_write32(sj, L4_FLASH_CR, cr);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, L4_FLASH_CR, cr | L4_FLASH_CR_STRT);
            if (st == OMNI_OK) st = sj_g04l4_wait(sj, 200U);
            done++;
            uint32_t ph = (done * 100U) / total;
            uint32_t ov = pct_start + ((pct_end - pct_start) * ph) / 100U;
            emit_progress(ctx, STM32_PHASE_ERASING, ov, ph, done * psz, total * psz,
                          done, total, 0.0, calc_elapsed_ms(t0),
                          "Erasing page %u/%u...", done, total);
        }
        (void)omni_sjtag_mem_write32(sj, L4_FLASH_CR, L4_FLASH_CR_LOCK);
        return st;
    }

    emit_log(ctx, STM32_LOG_ERROR,
             "Direct SJTAG flash algorithm for %s is not built-in; switch to '--backend fw' (In-Firmware Programmer) for full STM32 family coverage.",
             stm32_family_name(family));
    return OMNI_ERR_UNSUPPORTED;
}

static omni_status_t sj_write_segment(stm32_prog_ctx_t *ctx,
                                      omni_jp_vendor_t family,
                                      uint16_t dev_id,
                                      uint32_t addr,
                                      const uint8_t *data,
                                      uint32_t len,
                                      uint32_t seg_idx,
                                      uint32_t total_segs,
                                      uint32_t global_offset,
                                      uint32_t global_total,
                                      uint32_t pct_start,
                                      uint32_t pct_end,
                                      uint64_t t_prog_start,
                                      uint64_t t_op_start)
{
    omni_sjtag_t *sj = &ctx->sjtag;
    omni_status_t st = OMNI_OK;

    if (is_f247_family(family)) {
        if ((addr & 3U) != 0U) return OMNI_ERR_INVALID_ARG;
        st = sj_f247_unlock(sj);
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_PG | F4_FLASH_CR_PSIZE32);
        if (st != OMNI_OK) {
            (void)omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_LOCK);
            return st;
        }

        uint32_t off = 0U;
        uint8_t pad[1024];
        while (off < len) {
            if (is_aborted(ctx)) { st = OMNI_ERR_IO; break; }
            uint32_t chunk = (len - off > 1024U) ? 1024U : (len - off);
            uint32_t wlen  = (chunk + 3U) & ~3U;
            memcpy(pad, data + off, chunk);
            if (wlen > chunk) memset(pad + chunk, 0xFF, wlen - chunk);

            st = omni_sjtag_mem_write(sj, addr + off, pad, wlen);
            if (st == OMNI_OK) st = sj_f247_wait(sj, 250U);
            if (st != OMNI_OK) break;

            off += chunk;
            uint32_t gdone = global_offset + off;
            uint32_t ph = global_total ? (uint32_t)((100ULL * gdone) / global_total) : 100U;
            uint32_t ov = pct_start + ((pct_end - pct_start) * ph) / 100U;
            double kbps = calc_kbps(gdone, t_prog_start);
            emit_progress(ctx, STM32_PHASE_PROGRAMMING, ov, ph, gdone, global_total,
                          seg_idx, total_segs, kbps, calc_elapsed_ms(t_op_start),
                          "Programming seg %u/%u @ 0x%08X", seg_idx, total_segs, addr + off);
        }
        (void)omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_LOCK);

        /* Preserve OmniPy Gen3 STLK marker when flashing an OmniPy STM32F429 board */
        if (st == OMNI_OK && dev_id == 0x419U && addr >= 0x08000000UL && addr < 0x08100000UL) {
            uint32_t hdr0 = 0, hdr1 = 0;
            if (omni_sjtag_mem_read32(sj, 0x0800C000UL, &hdr0) == OMNI_OK &&
                omni_sjtag_mem_read32(sj, 0x0800C004UL, &hdr1) == OMNI_OK &&
                hdr0 == 0x417700AAUL && hdr1 == 0x536F7475UL) {
                uint32_t apb1 = 0, pwrcr = 0;
                if (omni_sjtag_mem_read32(sj, 0x40023840UL, &apb1) == OMNI_OK)
                    (void)omni_sjtag_mem_write32(sj, 0x40023840UL, apb1 | (1UL << 28));
                if (omni_sjtag_mem_read32(sj, 0x40007000UL, &pwrcr) == OMNI_OK)
                    (void)omni_sjtag_mem_write32(sj, 0x40007000UL, pwrcr | (1UL << 8));
                (void)omni_sjtag_mem_write32(sj, 0x4000285CUL, 0x53544C4BUL);
            }
        }
        return st;
    }

    if (is_f013_family(family)) {
        if ((addr & 1U) != 0U) return OMNI_ERR_INVALID_ARG;
        st = sj_f013_unlock(sj);
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, F1_FLASH_CR, F1_FLASH_CR_PG);
        if (st != OMNI_OK) {
            (void)omni_sjtag_mem_write32(sj, F1_FLASH_CR, F1_FLASH_CR_LOCK);
            return st;
        }

        omni_sjtag_dap_op_t set_csw16 = { OMNI_DAP_OP_AP, 0, 0x00U, 0, 0x23000001UL, 0 };
        st = omni_sjtag_dap_batch(sj, &set_csw16, 1, NULL);

        uint32_t off = 0U;
        while (st == OMNI_OK && off < len) {
            if (is_aborted(ctx)) { st = OMNI_ERR_IO; break; }
            uint8_t b0 = data[off];
            uint8_t b1 = (off + 1U < len) ? data[off + 1U] : 0xFFU;
            uint16_t hw = (uint16_t)b0 | ((uint16_t)b1 << 8);
            uint32_t haddr = addr + off;
            uint32_t drw   = (haddr & 2U) ? ((uint32_t)hw << 16) : (uint32_t)hw;
            omni_sjtag_dap_op_t wops[2] = {
                { OMNI_DAP_OP_AP, 0, 0x04U, 0, haddr, 0 },
                { OMNI_DAP_OP_AP, 0, 0x0CU, 0, drw,   0 }
            };
            st = omni_sjtag_dap_batch(sj, wops, 2, NULL);
            if (st == OMNI_OK) st = sj_f013_wait(sj, 100U);
            off += (off + 2U <= len) ? 2U : 1U;
            if ((off & 0x7FU) == 0U || off >= len) {
                uint32_t gdone = global_offset + off;
                uint32_t ph = global_total ? (uint32_t)((100ULL * gdone) / global_total) : 100U;
                uint32_t ov = pct_start + ((pct_end - pct_start) * ph) / 100U;
                emit_progress(ctx, STM32_PHASE_PROGRAMMING, ov, ph, gdone, global_total,
                              seg_idx, total_segs, calc_kbps(gdone, t_prog_start),
                              calc_elapsed_ms(t_op_start),
                              "Programming seg %u/%u @ 0x%08X", seg_idx, total_segs, addr + off);
            }
        }

        omni_sjtag_dap_op_t set_csw32 = { OMNI_DAP_OP_AP, 0, 0x00U, 0, 0x23000012UL, 0 };
        (void)omni_sjtag_dap_batch(sj, &set_csw32, 1, NULL);
        (void)omni_sjtag_mem_write32(sj, F1_FLASH_CR, F1_FLASH_CR_LOCK);
        return st;
    }

    if (is_g04l4_family(family)) {
        if ((addr & 7U) != 0U) return OMNI_ERR_INVALID_ARG;
        st = sj_g04l4_unlock(sj);
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, L4_FLASH_CR, L4_FLASH_CR_PG);
        if (st != OMNI_OK) {
            (void)omni_sjtag_mem_write32(sj, L4_FLASH_CR, L4_FLASH_CR_LOCK);
            return st;
        }

        uint32_t off = 0U;
        while (st == OMNI_OK && off < len) {
            if (is_aborted(ctx)) { st = OMNI_ERR_IO; break; }
            uint8_t dw[8];
            memset(dw, 0xFF, sizeof(dw));
            uint32_t take = (len - off > 8U) ? 8U : (len - off);
            memcpy(dw, data + off, take);
            st = omni_sjtag_mem_write(sj, addr + off, dw, 8U);
            if (st == OMNI_OK) st = sj_g04l4_wait(sj, 100U);
            off += take;
            if ((off & 0xFFU) == 0U || off >= len) {
                uint32_t gdone = global_offset + off;
                uint32_t ph = global_total ? (uint32_t)((100ULL * gdone) / global_total) : 100U;
                uint32_t ov = pct_start + ((pct_end - pct_start) * ph) / 100U;
                emit_progress(ctx, STM32_PHASE_PROGRAMMING, ov, ph, gdone, global_total,
                              seg_idx, total_segs, calc_kbps(gdone, t_prog_start),
                              calc_elapsed_ms(t_op_start),
                              "Programming seg %u/%u @ 0x%08X", seg_idx, total_segs, addr + off);
            }
        }
        (void)omni_sjtag_mem_write32(sj, L4_FLASH_CR, L4_FLASH_CR_LOCK);
        return st;
    }

    return OMNI_ERR_UNSUPPORTED;
}

/* ============================================================================
 * GPIO Bit-Bang SWD Helpers (Zero-FW-Change Fallback)
 * ============================================================================ */
static omni_status_t gpio_swd_ensure_open(stm32_prog_ctx_t *ctx)
{
    if (ctx->swd_open) return OMNI_OK;
    omni_status_t st = omni_swd_init(&ctx->swd, ctx->dev, NULL);
    if (st == OMNI_OK) ctx->swd_open = true;
    return st;
}

static omni_status_t gpio_f4_wait(omni_swd_t *swd, uint32_t timeout_ms)
{
    uint32_t elapsed = 0;
    while (elapsed < timeout_ms) {
        uint32_t sr = 0;
        omni_status_t st = omni_swd_mem_read32(swd, F4_FLASH_SR, &sr);
        if (st != OMNI_OK) return st;
        if ((sr & F4_FLASH_SR_BSY) == 0U) {
            if (sr & F4_FLASH_SR_ERRS) {
                (void)omni_swd_mem_write32(swd, F4_FLASH_SR, F4_FLASH_SR_ERRS);
                return OMNI_ERR_HW;
            }
            return OMNI_OK;
        }
        omni_sleep_ms(5U);
        elapsed += 5U;
    }
    return OMNI_ERR_TIMEOUT;
}

/* ============================================================================
 * PROBE / DETECT CONNECTED STM32
 * ============================================================================ */
static uint8_t build_fw_flags(const stm32_prog_options_t *opts, bool include_prog_flags)
{
    uint8_t f = 0;
    if (include_prog_flags) {
        if (opts->erase)     f |= OMNI_JP_FLAG_ERASE;
        if (opts->verify)    f |= OMNI_JP_FLAG_VERIFY;
        if (opts->reset_run) f |= OMNI_JP_FLAG_RESET_RUN;
    }
    if (opts->use_srst)    f |= OMNI_JP_FLAG_USE_SRST;
    if (opts->use_port_k8) f |= OMNI_JP_FLAG_PORT_K8;
    return f;
}

omni_status_t stm32_prog_probe(stm32_prog_ctx_t *ctx,
                               const stm32_prog_options_t *opts_in,
                               stm32_target_info_t *out_info)
{
    if (!ctx || !ctx->connected) return OMNI_ERR_NOT_CONNECTED;

    stm32_prog_options_t opts;
    if (opts_in) opts = *opts_in;
    else stm32_prog_default_options(&opts);

    stm32_target_info_t info;
    memset(&info, 0, sizeof(info));
    uint64_t t0 = omni_monotonic_ms();

    emit_progress(ctx, STM32_PHASE_PROBING, 20, 20, 0, 0, 0, 0, 0.0, 0,
                  "Probing STM32 target (%s @ %u Hz)...",
                  stm32_iface_name(opts.iface), (unsigned)opts.freq_hz);
    emit_log(ctx, STM32_LOG_INFO, "Probing connected STM32 [%s | %s | %u Hz | family=%s]...",
             stm32_backend_name(ctx->active_backend),
             stm32_iface_name(opts.iface),
             (unsigned)opts.freq_hz,
             stm32_family_name(opts.family));

    omni_status_t st = OMNI_OK;

    if (ctx->active_backend == STM32_BACKEND_FW_VAULT) {
        omni_wire_jtag_prog_t probe;
        memset(&probe, 0, sizeof(probe));
        uint8_t flags = build_fw_flags(&opts, false);
        st = omni_jtag_prog_probe(ctx->dev,
                                  (omni_jp_iface_t)opts.iface,
                                  opts.family,
                                  opts.freq_hz,
                                  flags,
                                  &probe);
        if (st == OMNI_OK && probe.target_attached) {
            info.attached        = true;
            info.family          = (omni_jp_vendor_t)probe.detected_vendor;
            info.active_iface    = (stm32_iface_t)probe.iface;
            info.dpidr_or_idcode = probe.dpidr_or_idcode;
            info.ap_idr          = probe.ap_idr;
            info.cpuid           = probe.cpuid;
            info.dbgmcu_idcode   = probe.dev_id;
            info.dev_id          = (uint16_t)(probe.dev_id & 0x0FFFU);
            info.rev_id          = (uint16_t)((probe.dev_id >> 16) & 0xFFFFU);
            info.flash_kb        = probe.flash_kb;
            info.ram_kb          = probe.ram_kb;
            info.num_taps        = probe.num_taps;
            info.elapsed_ms      = probe.elapsed_ms ? probe.elapsed_ms : calc_elapsed_ms(t0);
            snprintf(info.core_name, sizeof(info.core_name), "%s", cpuid_to_core_name(info.cpuid));
            if (probe.target_name[0]) {
                snprintf(info.target_name, sizeof(info.target_name), "%s", probe.target_name);
            } else {
                snprintf(info.target_name, sizeof(info.target_name), "%s", stm32_family_name(info.family));
            }
        } else {
            const char *detail = probe.status_msg[0] ? probe.status_msg : omni_status_str(st);
            emit_log(ctx, STM32_LOG_ERROR,
                     "No STM32 target detected (%s). Check J4/J3 SWD/JTAG wiring, GND, and target VDD.",
                     detail);
            if (st == OMNI_OK) st = OMNI_ERR_NACK;
        }
    } else if (ctx->active_backend == STM32_BACKEND_SJTAG) {
        stm32_iface_t try_list[2] = { opts.iface, STM32_IFACE_JTAG };
        int try_cnt = 1;
        if (opts.iface == STM32_IFACE_AUTO) {
            try_list[0] = STM32_IFACE_SWD;
            try_list[1] = STM32_IFACE_JTAG;
            try_cnt = 2;
        }
        st = OMNI_ERR_NACK;
        for (int i = 0; i < try_cnt; i++) {
            st = sjtag_ensure_open(ctx, try_list[i], opts.freq_hz, opts.use_dma, opts.use_srst);
            if (st != OMNI_OK) continue;
            omni_sjtag_target_t stgt;
            memset(&stgt, 0, sizeof(stgt));
            st = omni_sjtag_connect(&ctx->sjtag, opts.use_srst, &stgt);
            if (st == OMNI_OK && stgt.attached) {
                info.attached        = true;
                info.active_iface    = try_list[i];
                info.dpidr_or_idcode = stgt.dpidr;
                info.ap_idr          = stgt.ap_idr;
                info.cpuid           = stgt.cpuid;
                info.num_taps        = 1U;
                info.elapsed_ms      = calc_elapsed_ms(t0);
                populate_stm32_id_from_mem(&info, sjtag_rd32_adapter, &ctx->sjtag, opts.family);
                break;
            }
        }
        if (st != OMNI_OK) {
            emit_log(ctx, STM32_LOG_ERROR,
                     "SJTAG target connect failed (%s). Verify J4.3=SWCLK/TCK, J4.4=SWDIO/TMS, J4.2=GND, and target power.",
                     omni_status_str(st));
        }
    } else if (ctx->active_backend == STM32_BACKEND_GPIO_SWD) {
        st = gpio_swd_ensure_open(ctx);
        if (st == OMNI_OK) {
            if (opts.use_srst) (void)omni_swd_pulse_srst(&ctx->swd, 20U);
            uint32_t dpidr = 0, ap_idr = 0;
            st = omni_swd_connect_target(&ctx->swd, &dpidr, &ap_idr);
            if (st == OMNI_OK) {
                info.attached        = true;
                info.active_iface    = STM32_IFACE_SWD;
                info.dpidr_or_idcode = dpidr;
                info.ap_idr          = ap_idr;
                info.num_taps        = 1U;
                info.elapsed_ms      = calc_elapsed_ms(t0);
                populate_stm32_id_from_mem(&info, swd_rd32_adapter, &ctx->swd, opts.family);
            } else {
                emit_log(ctx, STM32_LOG_ERROR,
                         "GPIO SWD target connect failed: %s (last ACK=0x%X).",
                         omni_status_str(st), (unsigned)ctx->swd.last_ack);
            }
        }
    } else if (ctx->active_backend == STM32_BACKEND_JLAYER) {
        char info_str[256] = {0}, scan_str[256] = {0};
        st = omni_jlayer_info(ctx->jlayer, info_str, sizeof(info_str));
        if (st == OMNI_OK) {
            (void)omni_jlayer_scan(ctx->jlayer, scan_str, sizeof(scan_str));
            info.attached     = true;
            info.active_iface = STM32_IFACE_JTAG;
            info.family       = (opts.family != OMNI_JP_VENDOR_AUTO) ? opts.family : OMNI_JP_VENDOR_STM32F4;
            info.elapsed_ms   = calc_elapsed_ms(t0);
            info.num_taps     = 1U;
            snprintf(info.core_name, sizeof(info.core_name), "Cortex-M4");

            /* Parse first 0xXXXXXXXX IDCODE if present in scan output */
            const char *hx = strstr(scan_str, "0x");
            if (!hx) hx = strstr(scan_str, "0X");
            if (hx) info.dpidr_or_idcode = (uint32_t)strtoul(hx, NULL, 16);

            /* Clean single-line target name */
            char clean[128];
            snprintf(clean, sizeof(clean), "%.127s", info_str[0] ? info_str : "STM32 (JLayer v1)");
            for (char *p = clean; *p; p++) {
                if (*p == '\r' || *p == '\n') *p = ' ';
            }
            snprintf(info.target_name, sizeof(info.target_name), "%.63s", clean);
            snprintf(info.extra_info, sizeof(info.extra_info), "%.191s", scan_str);
            if (strstr(clean, "429") || strstr(clean, "F4")) {
                info.family   = OMNI_JP_VENDOR_STM32F4;
                info.flash_kb = 2048U;
                info.ram_kb   = 256U;
            }
        } else {
            emit_log(ctx, STM32_LOG_ERROR, "JLayer probe failed: %s (%s)",
                     omni_status_str(st), omni_jlayer_last_error(ctx->jlayer));
        }
    }

    ctx->last_target = info;
    if (out_info) *out_info = info;

    if (st == OMNI_OK && info.attached) {
        emit_log(ctx, STM32_LOG_OK,
                 "STM32 Detected: %s | Core: %s | Iface: %s | DPIDR/ID: 0x%08X | AP_IDR: 0x%08X | CPUID: 0x%08X | DevID: 0x%03X | Flash: %u KB / RAM: %u KB (%u ms)",
                 info.target_name, info.core_name, stm32_iface_name(info.active_iface),
                 info.dpidr_or_idcode, info.ap_idr, info.cpuid,
                 (unsigned)info.dev_id, (unsigned)info.flash_kb, (unsigned)info.ram_kb,
                 (unsigned)info.elapsed_ms);
        emit_progress(ctx, STM32_PHASE_DONE, 100, 100, 0, 0, 0, 0, 0.0, info.elapsed_ms,
                      "Detected %s", info.target_name);
    } else {
        emit_progress(ctx, STM32_PHASE_ERROR, 0, 0, 0, 0, 0, 0, 0.0, calc_elapsed_ms(t0),
                      "Target not detected");
    }
    return st;
}

/* ============================================================================
 * FW VAULT BACKEND HELPERS (Upload + Async Program / Verify Polling)
 * ============================================================================ */
typedef struct {
    stm32_prog_ctx_t *ctx;
    uint32_t          pct_start;
    uint32_t          pct_end;
    uint64_t          t_upload;
    uint64_t          t_op;
    uint64_t          last_emit;
} fw_upload_progress_t;

static void fw_upload_cb(uint32_t done, uint32_t total, void *user)
{
    fw_upload_progress_t *u = (fw_upload_progress_t *)user;
    if (!u || !u->ctx) return;
    uint64_t now = omni_monotonic_ms();
    if (done < total && (now - u->last_emit) < 50U) return;
    u->last_emit = now;

    uint32_t ph = total ? (uint32_t)((100ULL * done) / total) : 100U;
    uint32_t ov = u->pct_start + ((u->pct_end - u->pct_start) * ph) / 100U;
    emit_progress(u->ctx, STM32_PHASE_UPLOADING, ov, ph, done, total, 1, 1,
                  calc_kbps(done, u->t_upload), calc_elapsed_ms(u->t_op),
                  "Staging image to OmniPy SPI Flash (%u/%u B)...", done, total);
}

static void make_vault_tag(const char *opt_tag, const char *source_label, char out_tag[OMNI_VAULT_TAG_LEN])
{
    const char *src = (opt_tag && opt_tag[0]) ? opt_tag : source_label;
    if (!src || !src[0]) {
        snprintf(out_tag, OMNI_VAULT_TAG_LEN, "stm32_fw");
        return;
    }
    /* Strip directory path if present */
    const char *slash = strrchr(src, '/');
    const char *bslash = strrchr(src, '\\');
    if (bslash && (!slash || bslash > slash)) slash = bslash;
    if (slash && slash[1]) src = slash + 1;

    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < OMNI_VAULT_TAG_LEN; i++) {
        char c = src[i];
        if (c == '.') break; /* strip extension */
        if (isalnum((unsigned char)c) || c == '_' || c == '-') out_tag[j++] = c;
        else out_tag[j++] = '_';
    }
    out_tag[j] = '\0';
    if (j == 0) snprintf(out_tag, OMNI_VAULT_TAG_LEN, "stm32_fw");
}

static stm32_phase_t map_fw_state(uint8_t state)
{
    switch (state) {
    case OMNI_JP_STATE_PROBING:     return STM32_PHASE_PROBING;
    case OMNI_JP_STATE_ERASING:     return STM32_PHASE_ERASING;
    case OMNI_JP_STATE_PROGRAMMING: return STM32_PHASE_PROGRAMMING;
    case OMNI_JP_STATE_VERIFYING:   return STM32_PHASE_VERIFYING;
    case OMNI_JP_STATE_DONE:        return STM32_PHASE_DONE;
    case OMNI_JP_STATE_ERROR:       return STM32_PHASE_ERROR;
    case OMNI_JP_STATE_ABORTED:     return STM32_PHASE_ABORTED;
    default:                        return STM32_PHASE_IDLE;
    }
}

static omni_status_t fw_run_async_job(stm32_prog_ctx_t *ctx,
                                      bool verify_only,
                                      const omni_fw_image_t *img,
                                      const char *source_label,
                                      const stm32_prog_options_t *opts,
                                      stm32_op_result_t *res,
                                      uint64_t t0)
{
    char tag[OMNI_VAULT_TAG_LEN];
    make_vault_tag(opts->vault_tag, source_label, tag);

    /* 1. Upload firmware image into OmniPy W25Q128 SPI Vault */
    omni_vault_entry_t meta, committed;
    memset(&meta, 0, sizeof(meta));
    memset(&committed, 0, sizeof(committed));
    meta.vendor_id        = (uint8_t)opts->family;
    meta.iface            = (uint8_t)opts->iface;
    meta.default_freq_hz  = opts->freq_hz ? opts->freq_hz : OMNI_JP_DEFAULT_FREQ_HZ;
    meta.total_size       = img->total_size;
    meta.target_base_addr = img->target_base_addr;
    meta.crc32            = img->crc32;
    meta.num_segments     = img->num_segments;
    memcpy(meta.segs, img->segs, sizeof(meta.segs));
    snprintf(meta.tag, sizeof(meta.tag), "%s", tag);

    emit_log(ctx, STM32_LOG_INFO,
             "Staging '%s' (%u B, %u segment(s), CRC32=0x%08X) to OmniPy SPI Vault...",
             tag, img->total_size, (unsigned)img->num_segments, img->crc32);

    fw_upload_progress_t up = { ctx, 5, 25, omni_monotonic_ms(), t0, 0 };
    omni_set_timeout_ms(ctx->dev, 8000U);
    omni_status_t st = omni_vault_upload(ctx->dev, &meta, img->data, img->total_size,
                                         fw_upload_cb, &up, &committed);
    omni_set_timeout_ms(ctx->dev, 4000U);
    if (st != OMNI_OK) {
        emit_log(ctx, STM32_LOG_ERROR, "SPI Vault upload failed: %s", omni_status_str(st));
        return st;
    }
    emit_log(ctx, STM32_LOG_OK,
             "Staged tag '%s' in Slot %u @ SPI 0x%08X (%.1f KB/s).",
             committed.tag, (unsigned)committed.slot_index, committed.spi_addr,
             calc_kbps(img->total_size, up.t_upload));

    if (is_aborted(ctx)) {
        res->aborted = true;
        return OMNI_ERR_IO;
    }

    /* 2. Launch async in-firmware STM32 programming / verification job */
    uint8_t flags = (uint8_t)(build_fw_flags(opts, !verify_only) | OMNI_JP_FLAG_ASYNC);
    if (verify_only) flags |= OMNI_JP_FLAG_VERIFY;

    omni_wire_jtag_prog_t stMsg;
    memset(&stMsg, 0, sizeof(stMsg));

    emit_log(ctx, STM32_LOG_INFO,
             "Launching in-firmware %s on STM32 (%s | %s | %u Hz)...",
             verify_only ? "VERIFY" : "PROGRAM",
             stm32_iface_name(opts->iface),
             stm32_family_name(opts->family),
             (unsigned)opts->freq_hz);

    if (verify_only) {
        st = omni_jtag_prog_verify_tag(ctx->dev, committed.tag, committed.slot_index,
                                       (omni_jp_iface_t)opts->iface, opts->family,
                                       opts->freq_hz, 0xFFU, flags, &stMsg);
    } else {
        st = omni_jtag_prog_tag(ctx->dev, committed.tag, committed.slot_index,
                                (omni_jp_iface_t)opts->iface, opts->family,
                                opts->freq_hz, 0xFFU, flags, &stMsg);
    }
    if (st != OMNI_OK) {
        emit_log(ctx, STM32_LOG_ERROR, "Failed to start firmware job: %s (%s)",
                 omni_status_str(st), stMsg.status_msg);
        return st;
    }

    /* 3. Poll firmware job status until terminal state */
    bool abort_sent = false;
    uint8_t prev_state = 0xFFU;
    uint64_t t_job = omni_monotonic_ms();

    while (stMsg.state != OMNI_JP_STATE_DONE &&
           stMsg.state != OMNI_JP_STATE_ERROR &&
           stMsg.state != OMNI_JP_STATE_ABORTED) {
        if (stMsg.state != prev_state) {
            emit_log(ctx, STM32_LOG_INFO, "Stage -> %s %s",
                     omni_jp_state_name(stMsg.state),
                     stMsg.status_msg[0] ? stMsg.status_msg : "");
            prev_state = stMsg.state;
        }

        uint32_t ph = (stMsg.bytes_total > 0U)
                          ? (uint32_t)((100ULL * stMsg.bytes_done) / stMsg.bytes_total)
                          : 0U;
        if (ph > 100U) ph = 100U;
        uint32_t ov = 25U;
        if (stMsg.state == OMNI_JP_STATE_PROBING)          ov = 28U;
        else if (stMsg.state == OMNI_JP_STATE_ERASING)     ov = 30U + (ph * 15U) / 100U;
        else if (stMsg.state == OMNI_JP_STATE_PROGRAMMING) ov = 45U + (ph * 40U) / 100U;
        else if (stMsg.state == OMNI_JP_STATE_VERIFYING)   ov = (verify_only ? 30U : 85U) +
                                                                (ph * (verify_only ? 68U : 13U)) / 100U;

        emit_progress(ctx, map_fw_state(stMsg.state), ov, ph,
                      stMsg.bytes_done, stMsg.bytes_total ? stMsg.bytes_total : img->total_size,
                      stMsg.current_seg + 1U, stMsg.total_segs ? stMsg.total_segs : img->num_segments,
                      calc_kbps(stMsg.bytes_done, t_job), calc_elapsed_ms(t0),
                      "%s%s%s", omni_jp_state_name(stMsg.state),
                      stMsg.status_msg[0] ? ": " : "", stMsg.status_msg);

        if (is_aborted(ctx) && !abort_sent) {
            abort_sent = true;
            res->aborted = true;
            emit_log(ctx, STM32_LOG_WARN, "Abort requested — sending ABORT to OmniPy firmware...");
            (void)omni_jtag_prog_abort(ctx->dev);
        }

        omni_sleep_ms(100U);
        omni_wire_jtag_prog_t cur;
        memset(&cur, 0, sizeof(cur));
        omni_status_t pst = omni_jtag_prog_status(ctx->dev, &cur);
        if (pst != OMNI_OK) {
            emit_log(ctx, STM32_LOG_ERROR, "Lost firmware status polling: %s", omni_status_str(pst));
            return pst;
        }
        stMsg = cur;
    }

    res->bytes_processed = stMsg.bytes_done ? stMsg.bytes_done : img->total_size;
    res->crc32_expected  = stMsg.crc32_expected ? stMsg.crc32_expected : img->crc32;
    res->crc32_actual    = stMsg.crc32_actual;
    if (stMsg.state == OMNI_JP_STATE_ABORTED) {
        res->aborted = true;
        return OMNI_ERR_IO;
    }
    if (stMsg.state == OMNI_JP_STATE_DONE && stMsg.status == 0) {
        return OMNI_OK;
    }
    emit_log(ctx, STM32_LOG_ERROR, "Firmware job failed (state=%s, rc=%d): %s",
             omni_jp_state_name(stMsg.state), (int)stMsg.status, stMsg.status_msg);
    return OMNI_ERR_HW;
}

/* ============================================================================
 * PROGRAM IMAGE / FILE
 * ============================================================================ */
static void log_image_info(stm32_prog_ctx_t *ctx, const omni_fw_image_t *img, const char *label)
{
    emit_log(ctx, STM32_LOG_INFO,
             "Firmware [%s] '%s': %u bytes (%.2f KB), %u segment(s), Base=0x%08X, CRC32=0x%08X",
             img->format_name, label ? label : "(memory)",
             img->total_size, (double)img->total_size / 1024.0,
             (unsigned)img->num_segments, img->target_base_addr, img->crc32);
    for (uint8_t s = 0; s < img->num_segments; s++) {
        emit_log(ctx, STM32_LOG_DEBUG,
                 "  Seg #%u [%s]: 0x%08X..0x%08X (%u B, CRC32=0x%08X)",
                 (unsigned)s, img->segs[s].name,
                 img->segs[s].target_addr,
                 img->segs[s].target_addr + img->segs[s].length - 1U,
                 img->segs[s].length, img->segs[s].crc32);
    }
}

omni_status_t stm32_prog_program_image(stm32_prog_ctx_t *ctx,
                                       const omni_fw_image_t *img,
                                       const char *source_label,
                                       const stm32_prog_options_t *opts_in,
                                       stm32_op_result_t *out_res)
{
    if (!ctx || !ctx->connected) return OMNI_ERR_NOT_CONNECTED;
    if (!img || !img->data || img->total_size == 0U || img->num_segments == 0U) return OMNI_ERR_INVALID_ARG;

    stm32_prog_options_t opts;
    if (opts_in) opts = *opts_in;
    else stm32_prog_default_options(&opts);

    stm32_op_result_t res;
    memset(&res, 0, sizeof(res));
    res.crc32_expected = img->crc32;
    uint64_t t0 = omni_monotonic_ms();

    log_image_info(ctx, img, source_label);
    emit_log(ctx, STM32_LOG_INFO,
             "Starting STM32 Program | Backend=%s | Erase=%s | Verify=%s | ResetRun=%s",
             stm32_backend_name(ctx->active_backend),
             opts.erase ? "yes" : "no",
             opts.verify ? "yes" : "no",
             opts.reset_run ? "yes" : "no");

    omni_status_t st = OMNI_OK;

    if (ctx->active_backend == STM32_BACKEND_FW_VAULT) {
        st = fw_run_async_job(ctx, false, img, source_label, &opts, &res, t0);
    } else if (ctx->active_backend == STM32_BACKEND_SJTAG) {
        /* 1. Connect & identify target */
        stm32_target_info_t tinfo;
        st = stm32_prog_probe(ctx, &opts, &tinfo);
        omni_jp_vendor_t eff_fam = (opts.family != OMNI_JP_VENDOR_AUTO) ? opts.family : tinfo.family;

        /* 2. Halt core */
        if (st == OMNI_OK) {
            emit_progress(ctx, STM32_PHASE_HALTING, 6, 50, 0, img->total_size,
                          0, img->num_segments, 0.0, calc_elapsed_ms(t0), "Halting STM32 core...");
            st = omni_sjtag_cpu_halt(&ctx->sjtag);
            if (st != OMNI_OK) emit_log(ctx, STM32_LOG_ERROR, "Failed to halt CPU: %s", omni_status_str(st));
        }

        /* 3. Erase all covered flash sectors/pages (deduplicated for F2/F4/F7) */
        if (st == OMNI_OK && opts.erase) {
            emit_log(ctx, STM32_LOG_INFO, "Phase [ERASE]: Erasing target flash regions...");
            if (is_f247_family(eff_fam)) {
                /* Collect bounding span or erase each segment's sectors */
                uint32_t erased_mask = 0U;
                st = sj_f247_unlock(&ctx->sjtag);
                if (st == OMNI_OK) {
                    uint32_t total_sec = 0U;
                    for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                        uint64_t cur = img->segs[s].target_addr;
                        uint64_t end = cur + img->segs[s].length;
                        while (cur < end) {
                            uint32_t ss = 0, ssz = 0; uint8_t snb = 0;
                            if (!f247_sector_info(eff_fam, tinfo.dev_id, (uint32_t)cur, &ss, &ssz, &snb)) {
                                st = OMNI_ERR_INVALID_ARG;
                                break;
                            }
                            uint8_t idx = (snb >= 16U) ? (uint8_t)(12U + (snb - 16U)) : snb;
                            if (idx < 24U && (erased_mask & (1UL << idx)) == 0U) {
                                erased_mask |= (1UL << idx);
                                total_sec++;
                            }
                            cur = (uint64_t)ss + ssz;
                        }
                    }
                    uint32_t done_sec = 0U;
                    for (uint8_t idx = 0; idx < 24U && st == OMNI_OK; idx++) {
                        if ((erased_mask & (1UL << idx)) == 0U) continue;
                        if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
                        uint8_t snb = (idx < 12U) ? idx : (uint8_t)(16U + (idx - 12U));
                        emit_log(ctx, STM32_LOG_INFO, "  Erasing sector %u (SNB=%u) [%u/%u]...",
                                 (unsigned)idx, (unsigned)snb, done_sec + 1U, total_sec);
                        uint32_t ph = total_sec ? (done_sec * 100U) / total_sec : 0U;
                        emit_progress(ctx, STM32_PHASE_ERASING, 8U + (ph * 14U) / 100U, ph,
                                      0U, 0U, done_sec + 1U, total_sec, 0.0,
                                      calc_elapsed_ms(t0), "Erasing sector %u (%u/%u)...",
                                      (unsigned)idx, done_sec + 1U, total_sec);
                        uint32_t cr = F4_FLASH_CR_SER | F4_FLASH_CR_PSIZE32 | ((uint32_t)snb << 3);
                        st = omni_sjtag_mem_write32(&ctx->sjtag, F4_FLASH_CR, cr);
                        if (st == OMNI_OK) st = omni_sjtag_mem_write32(&ctx->sjtag, F4_FLASH_CR, cr | F4_FLASH_CR_STRT);
                        if (st == OMNI_OK) st = sj_f247_wait(&ctx->sjtag, 4000U);
                        done_sec++;
                    }
                    (void)omni_sjtag_mem_write32(&ctx->sjtag, F4_FLASH_CR, F4_FLASH_CR_LOCK);
                }
            } else {
                for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                    uint32_t p0 = 8U + (uint32_t)((14U * s) / img->num_segments);
                    uint32_t p1 = 8U + (uint32_t)((14U * (s + 1U)) / img->num_segments);
                    st = sj_erase_range(ctx, eff_fam, tinfo.dev_id,
                                        img->segs[s].target_addr, img->segs[s].length,
                                        false, p0, p1, t0);
                }
            }
            if (st == OMNI_OK) emit_log(ctx, STM32_LOG_OK, "Flash erase complete.");
        }

        /* 4. Program all segments */
        if (st == OMNI_OK) {
            emit_log(ctx, STM32_LOG_INFO, "Phase [PROGRAM]: Writing %u bytes across %u segment(s)...",
                     img->total_size, (unsigned)img->num_segments);
            uint64_t t_prog = omni_monotonic_ms();
            uint32_t g_off = 0U;
            uint32_t p_end = opts.verify ? 78U : 95U;
            for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                const omni_vault_seg_t *seg = &img->segs[s];
                emit_log(ctx, STM32_LOG_INFO, "  Programming seg %u/%u [%s] @ 0x%08X (%u B)...",
                         (unsigned)(s + 1U), (unsigned)img->num_segments,
                         seg->name, seg->target_addr, seg->length);
                st = sj_write_segment(ctx, eff_fam, tinfo.dev_id,
                                      seg->target_addr, img->data + seg->data_offset, seg->length,
                                      (uint32_t)s + 1U, img->num_segments,
                                      g_off, img->total_size,
                                      22U, p_end, t_prog, t0);
                g_off += seg->length;
            }
            if (st == OMNI_OK) {
                res.bytes_processed = img->total_size;
                emit_log(ctx, STM32_LOG_OK, "Program write complete (%.1f KB/s).",
                         calc_kbps(img->total_size, t_prog));
            }
        }

        /* 5. Verify all segments via burst readback & CRC32 */
        if (st == OMNI_OK && opts.verify) {
            emit_log(ctx, STM32_LOG_INFO, "Phase [VERIFY]: Reading back %u bytes for IEEE CRC32 check...",
                     img->total_size);
            uint8_t *rb_all = (uint8_t *)malloc(img->total_size);
            if (!rb_all) {
                st = OMNI_ERR_IO;
            } else {
                uint64_t t_ver = omni_monotonic_ms();
                uint32_t g_done = 0U;
                for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                    const omni_vault_seg_t *seg = &img->segs[s];
                    uint32_t off = 0U;
                    while (off < seg->length && st == OMNI_OK) {
                        if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
                        uint32_t chunk = (seg->length - off > 1024U) ? 1024U : (seg->length - off);
                        st = omni_sjtag_mem_read(&ctx->sjtag, seg->target_addr + off,
                                                 rb_all + seg->data_offset + off, chunk);
                        if (st != OMNI_OK) break;
                        off += chunk;
                        g_done += chunk;
                        uint32_t ph = (uint32_t)((100ULL * g_done) / img->total_size);
                        emit_progress(ctx, STM32_PHASE_VERIFYING, 78U + (ph * 18U) / 100U, ph,
                                      g_done, img->total_size, (uint32_t)s + 1U, img->num_segments,
                                      calc_kbps(g_done, t_ver), calc_elapsed_ms(t0),
                                      "Verifying seg %u/%u...", (unsigned)(s + 1U), (unsigned)img->num_segments);
                    }
                }
                if (st == OMNI_OK) {
                    res.crc32_actual = omni_crc32_ieee(rb_all, img->total_size);
                    if (res.crc32_actual != img->crc32 || memcmp(rb_all, img->data, img->total_size) != 0) {
                        /* Locate first mismatch byte */
                        for (uint32_t i = 0; i < img->total_size; i++) {
                            if (rb_all[i] != img->data[i]) {
                                emit_log(ctx, STM32_LOG_ERROR,
                                         "Verify MISMATCH at offset 0x%X: expected=0x%02X got=0x%02X (CRC32 exp=0x%08X act=0x%08X)",
                                         i, img->data[i], rb_all[i], img->crc32, res.crc32_actual);
                                break;
                            }
                        }
                        st = OMNI_ERR_PROTOCOL;
                    } else {
                        emit_log(ctx, STM32_LOG_OK, "Verify PASS! CRC32=0x%08X (%.1f KB/s).",
                                 res.crc32_actual, calc_kbps(img->total_size, t_ver));
                    }
                }
                free(rb_all);
            }
        }

        /* 6. Reset & Run */
        if (st == OMNI_OK && opts.reset_run) {
            emit_progress(ctx, STM32_PHASE_RESETTING, 98, 50, img->total_size, img->total_size,
                          img->num_segments, img->num_segments, 0.0, calc_elapsed_ms(t0),
                          "Resetting & running STM32...");
            emit_log(ctx, STM32_LOG_INFO, "Resetting STM32 target to run firmware...");
            (void)omni_sjtag_cpu_reset(&ctx->sjtag, false, opts.use_srst);
        }
    } else if (ctx->active_backend == STM32_BACKEND_GPIO_SWD) {
        stm32_target_info_t tinfo;
        st = stm32_prog_probe(ctx, &opts, &tinfo);
        omni_jp_vendor_t eff_fam = (opts.family != OMNI_JP_VENDOR_AUTO) ? opts.family : tinfo.family;
        if (st == OMNI_OK && !is_f247_family(eff_fam)) {
            emit_log(ctx, STM32_LOG_ERROR,
                     "GPIO Bit-Bang SWD currently supports STM32F2/F4/F7; use '--backend fw' or '--backend sjtag' for %s.",
                     stm32_family_name(eff_fam));
            st = OMNI_ERR_UNSUPPORTED;
        }
        if (st == OMNI_OK) {
            emit_progress(ctx, STM32_PHASE_HALTING, 8, 50, 0, img->total_size, 0, img->num_segments,
                          0.0, calc_elapsed_ms(t0), "Resetting & halting STM32...");
            st = omni_swd_cortexm_reset_halt(&ctx->swd);
        }
        if (st == OMNI_OK && opts.erase) {
            st = omni_swd_mem_write32(&ctx->swd, F4_FLASH_KEYR, STM32_FLASH_KEY1);
            if (st == OMNI_OK) st = omni_swd_mem_write32(&ctx->swd, F4_FLASH_KEYR, STM32_FLASH_KEY2);
            if (st == OMNI_OK) st = omni_swd_mem_write32(&ctx->swd, F4_FLASH_SR, F4_FLASH_SR_ERRS);
            uint32_t mask = 0U, total_sec = 0U;
            for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                uint64_t cur = img->segs[s].target_addr, end = cur + img->segs[s].length;
                while (cur < end) {
                    uint32_t ss = 0, ssz = 0; uint8_t snb = 0;
                    if (!f247_sector_info(eff_fam, tinfo.dev_id, (uint32_t)cur, &ss, &ssz, &snb)) {
                        st = OMNI_ERR_INVALID_ARG;
                        break;
                    }
                    uint8_t idx = (snb >= 16U) ? (uint8_t)(12U + (snb - 16U)) : snb;
                    if (idx < 24U && (mask & (1UL << idx)) == 0U) {
                        mask |= (1UL << idx);
                        total_sec++;
                    }
                    cur = (uint64_t)ss + ssz;
                }
            }
            uint32_t done_sec = 0U;
            for (uint8_t idx = 0; idx < 24U && st == OMNI_OK; idx++) {
                if ((mask & (1UL << idx)) == 0U) continue;
                if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
                uint8_t snb = (idx < 12U) ? idx : (uint8_t)(16U + (idx - 12U));
                emit_log(ctx, STM32_LOG_INFO, "  Erasing sector %u [%u/%u]...",
                         (unsigned)idx, done_sec + 1U, total_sec);
                uint32_t ph = total_sec ? (done_sec * 100U) / total_sec : 0U;
                emit_progress(ctx, STM32_PHASE_ERASING, 10U + (ph * 15U) / 100U, ph,
                              0U, 0U, done_sec + 1U, total_sec, 0.0,
                              calc_elapsed_ms(t0), "Erasing sector %u (%u/%u)...",
                              (unsigned)idx, done_sec + 1U, total_sec);
                uint32_t cr = F4_FLASH_CR_SER | F4_FLASH_CR_PSIZE32 | ((uint32_t)snb << 3) | F4_FLASH_CR_STRT;
                st = omni_swd_mem_write32(&ctx->swd, F4_FLASH_CR, cr);
                if (st == OMNI_OK) st = gpio_f4_wait(&ctx->swd, 4000U);
                done_sec++;
            }
        }
        if (st == OMNI_OK) {
            uint64_t t_prog = omni_monotonic_ms();
            uint32_t g_done = 0U;
            st = omni_swd_mem_write32(&ctx->swd, F4_FLASH_CR, F4_FLASH_CR_PG | F4_FLASH_CR_PSIZE32);
            for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                const omni_vault_seg_t *seg = &img->segs[s];
                const uint8_t *sd = img->data + seg->data_offset;
                for (uint32_t off = 0U; off < seg->length && st == OMNI_OK; off += 4U) {
                    if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
                    uint8_t b[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
                    uint32_t take = (seg->length - off >= 4U) ? 4U : (seg->length - off);
                    memcpy(b, sd + off, take);
                    uint32_t w = (uint32_t)b[0] | ((uint32_t)b[1] << 8) |
                                 ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
                    st = omni_swd_mem_write32(&ctx->swd, seg->target_addr + off, w);
                    if (st == OMNI_OK) st = gpio_f4_wait(&ctx->swd, 200U);
                    g_done += take;
                    if ((g_done & 0x3FU) == 0U || g_done >= img->total_size) {
                        uint32_t ph = (uint32_t)((100ULL * g_done) / img->total_size);
                        emit_progress(ctx, STM32_PHASE_PROGRAMMING, 25U + (ph * 50U) / 100U, ph,
                                      g_done, img->total_size, (uint32_t)s + 1U, img->num_segments,
                                      calc_kbps(g_done, t_prog), calc_elapsed_ms(t0),
                                      "Programming via GPIO SWD (%u/%u B)...", g_done, img->total_size);
                    }
                }
            }
            (void)omni_swd_mem_write32(&ctx->swd, F4_FLASH_CR, F4_FLASH_CR_LOCK);
            res.bytes_processed = g_done;
        }
        if (st == OMNI_OK && opts.verify) {
            uint8_t *rb = (uint8_t *)malloc(img->total_size);
            if (!rb) st = OMNI_ERR_IO;
            else {
                uint64_t t_ver = omni_monotonic_ms();
                uint32_t g_done = 0U;
                for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                    const omni_vault_seg_t *seg = &img->segs[s];
                    for (uint32_t off = 0U; off < seg->length && st == OMNI_OK; off += 4U) {
                        if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
                        uint32_t w = 0;
                        st = omni_swd_mem_read32(&ctx->swd, seg->target_addr + off, &w);
                        if (st != OMNI_OK) break;
                        uint32_t take = (seg->length - off >= 4U) ? 4U : (seg->length - off);
                        uint8_t b[4] = { (uint8_t)w, (uint8_t)(w >> 8), (uint8_t)(w >> 16), (uint8_t)(w >> 24) };
                        memcpy(rb + seg->data_offset + off, b, take);
                        g_done += take;
                        if ((g_done & 0x3FU) == 0U || g_done >= img->total_size) {
                            uint32_t ph = (uint32_t)((100ULL * g_done) / img->total_size);
                            emit_progress(ctx, STM32_PHASE_VERIFYING, 75U + (ph * 22U) / 100U, ph,
                                          g_done, img->total_size, (uint32_t)s + 1U, img->num_segments,
                                          calc_kbps(g_done, t_ver), calc_elapsed_ms(t0),
                                          "Verifying (%u/%u B)...", g_done, img->total_size);
                        }
                    }
                }
                if (st == OMNI_OK) {
                    res.crc32_actual = omni_crc32_ieee(rb, img->total_size);
                    if (res.crc32_actual != img->crc32) {
                        emit_log(ctx, STM32_LOG_ERROR, "Verify CRC32 MISMATCH: exp=0x%08X got=0x%08X",
                                 img->crc32, res.crc32_actual);
                        st = OMNI_ERR_PROTOCOL;
                    } else {
                        emit_log(ctx, STM32_LOG_OK, "Verify PASS! CRC32=0x%08X", res.crc32_actual);
                    }
                }
                free(rb);
            }
        }
        if (st == OMNI_OK && opts.reset_run) {
            emit_progress(ctx, STM32_PHASE_RESETTING, 98, 50, img->total_size, img->total_size,
                          img->num_segments, img->num_segments, 0.0, calc_elapsed_ms(t0),
                          "Resetting & running STM32...");
            (void)omni_swd_cortexm_reset_run(&ctx->swd);
        }
    } else if (ctx->active_backend == STM32_BACKEND_JLAYER) {
        emit_progress(ctx, STM32_PHASE_HALTING, 5, 50, 0, img->total_size, 0, img->num_segments,
                      0.0, calc_elapsed_ms(t0), "Halting STM32 via JLayer...");
        st = omni_jlayer_cpu_halt(ctx->jlayer, NULL);
        if (st != OMNI_OK) {
            emit_log(ctx, STM32_LOG_ERROR, "JLayer CPU halt failed: %s (%s)",
                     omni_status_str(st), omni_jlayer_last_error(ctx->jlayer));
        }

        /* Erase each segment */
        if (st == OMNI_OK && opts.erase) {
            for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
                const omni_vault_seg_t *seg = &img->segs[s];
                uint32_t ph = (uint32_t)((100U * s) / img->num_segments);
                emit_log(ctx, STM32_LOG_INFO, "Erasing seg %u/%u [%s] @ 0x%08X (%u B)...",
                         (unsigned)(s + 1U), (unsigned)img->num_segments, seg->name,
                         seg->target_addr, seg->length);
                emit_progress(ctx, STM32_PHASE_ERASING, 8U + (ph * 14U) / 100U, ph,
                              0, img->total_size, (uint32_t)s + 1U, img->num_segments,
                              0.0, calc_elapsed_ms(t0), "Erasing seg %u/%u...",
                              (unsigned)(s + 1U), (unsigned)img->num_segments);
                st = omni_jlayer_flash_erase_range(ctx->jlayer, seg->target_addr, seg->length);
            }
            if (st == OMNI_OK) emit_log(ctx, STM32_LOG_OK, "JLayer flash erase complete.");
        }

        /* Write in 4 KB chunks for smooth progress bar & responsiveness */
        if (st == OMNI_OK) {
            uint64_t t_prog = omni_monotonic_ms();
            uint32_t g_done = 0U;
            uint32_t p_end = opts.verify ? 82U : 95U;
            const uint32_t chunk_sz = 4096U;
            for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                const omni_vault_seg_t *seg = &img->segs[s];
                emit_log(ctx, STM32_LOG_INFO, "Programming seg %u/%u [%s] @ 0x%08X (%u B)...",
                         (unsigned)(s + 1U), (unsigned)img->num_segments, seg->name,
                         seg->target_addr, seg->length);
                uint32_t off = 0U;
                while (off < seg->length && st == OMNI_OK) {
                    if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
                    uint32_t c = (seg->length - off > chunk_sz) ? chunk_sz : (seg->length - off);
                    st = omni_jlayer_flash_write(ctx->jlayer, seg->target_addr + off,
                                                 img->data + seg->data_offset + off, c);
                    if (st != OMNI_OK) break;
                    off += c;
                    g_done += c;
                    uint32_t ph = (uint32_t)((100ULL * g_done) / img->total_size);
                    uint32_t ov = 22U + ((p_end - 22U) * ph) / 100U;
                    emit_progress(ctx, STM32_PHASE_PROGRAMMING, ov, ph, g_done, img->total_size,
                                  (uint32_t)s + 1U, img->num_segments, calc_kbps(g_done, t_prog),
                                  calc_elapsed_ms(t0), "Programming seg %u/%u @ 0x%08X",
                                  (unsigned)(s + 1U), (unsigned)img->num_segments, seg->target_addr + off);
                }
            }
            res.bytes_processed = g_done;
            if (st == OMNI_OK) {
                emit_log(ctx, STM32_LOG_OK, "Program write complete (%u B, %.1f KB/s).",
                         g_done, calc_kbps(g_done, t_prog));
            }
        }

        /* Verify each segment via server-side IEEE CRC32 */
        if (st == OMNI_OK && opts.verify) {
            uint32_t v_done = 0U;
            uint32_t last_crc = 0U;
            for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                const omni_vault_seg_t *seg = &img->segs[s];
                uint32_t got_crc = 0U;
                st = omni_jlayer_flash_verify(ctx->jlayer, seg->target_addr, seg->length, &got_crc);
                if (st != OMNI_OK) break;
                v_done += seg->length;
                last_crc = got_crc;
                uint32_t ph = (uint32_t)((100ULL * v_done) / img->total_size);
                emit_progress(ctx, STM32_PHASE_VERIFYING, 82U + (ph * 14U) / 100U, ph,
                              v_done, img->total_size, (uint32_t)s + 1U, img->num_segments,
                              0.0, calc_elapsed_ms(t0), "Verified seg %u/%u CRC32=0x%08X",
                              (unsigned)(s + 1U), (unsigned)img->num_segments, got_crc);
                if (got_crc != seg->crc32) {
                    emit_log(ctx, STM32_LOG_ERROR,
                             "Seg %u [%s] CRC32 MISMATCH: expected=0x%08X target=0x%08X",
                             (unsigned)s, seg->name, seg->crc32, got_crc);
                    st = OMNI_ERR_PROTOCOL;
                } else {
                    emit_log(ctx, STM32_LOG_OK, "Seg %u [%s] Verify PASS (CRC32=0x%08X).",
                             (unsigned)s, seg->name, got_crc);
                }
            }
            res.crc32_actual = (img->num_segments == 1U) ? last_crc : img->crc32;
        }

        /* Reset & Run */
        if (st == OMNI_OK && opts.reset_run) {
            emit_progress(ctx, STM32_PHASE_RESETTING, 98, 50, img->total_size, img->total_size,
                          img->num_segments, img->num_segments, 0.0, calc_elapsed_ms(t0),
                          "Resetting & starting STM32...");
            omni_jlayer_regs_t regs;
            memset(&regs, 0, sizeof(regs));
            if (omni_jlayer_cpu_reset(ctx->jlayer, true, &regs) == OMNI_OK) {
                emit_log(ctx, STM32_LOG_INFO, "Reset-Halt PC=0x%08X SP=0x%08X -> Resuming CPU...",
                         regs.r[15], regs.r[13]);
            }
            (void)omni_jlayer_cpu_run(ctx->jlayer);
        }
    }

    res.status     = st;
    res.elapsed_ms = calc_elapsed_ms(t0);
    res.avg_kbps   = calc_kbps(res.bytes_processed, t0);

    if (res.aborted) {
        snprintf(res.summary, sizeof(res.summary), "Programming ABORTED by user after %u ms", res.elapsed_ms);
        emit_log(ctx, STM32_LOG_WARN, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_ABORTED, 0, 0, res.bytes_processed, img->total_size,
                      0, img->num_segments, res.avg_kbps, res.elapsed_ms, "%s", res.summary);
    } else if (st == OMNI_OK) {
        snprintf(res.summary, sizeof(res.summary),
                 "PROGRAM PASS — %u B in %u ms (%.1f KB/s, CRC32=0x%08X)",
                 res.bytes_processed, res.elapsed_ms, res.avg_kbps,
                 res.crc32_actual ? res.crc32_actual : res.crc32_expected);
        emit_log(ctx, STM32_LOG_OK, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_DONE, 100, 100, img->total_size, img->total_size,
                      img->num_segments, img->num_segments, res.avg_kbps, res.elapsed_ms,
                      "%s", res.summary);
    } else {
        snprintf(res.summary, sizeof(res.summary), "PROGRAM FAIL (%s) after %u ms",
                 omni_status_str(st), res.elapsed_ms);
        emit_log(ctx, STM32_LOG_ERROR, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_ERROR, 0, 0, res.bytes_processed, img->total_size,
                      0, img->num_segments, res.avg_kbps, res.elapsed_ms, "%s", res.summary);
    }

    if (out_res) *out_res = res;
    return st;
}

omni_status_t stm32_prog_program_file(stm32_prog_ctx_t *ctx,
                                      const char *file_path,
                                      const stm32_prog_options_t *opts_in,
                                      stm32_op_result_t *out_res)
{
    if (!ctx || !file_path || !file_path[0]) return OMNI_ERR_INVALID_ARG;
    stm32_prog_options_t opts;
    if (opts_in) opts = *opts_in;
    else stm32_prog_default_options(&opts);

    omni_fw_image_t img;
    char err[256] = {0};
    omni_status_t st = omni_fw_image_load_file(file_path, opts.base_addr, &img, err, sizeof(err));
    if (st != OMNI_OK) {
        emit_log(ctx, STM32_LOG_ERROR, "Failed to load firmware '%s': %s",
                 file_path, err[0] ? err : omni_status_str(st));
        if (out_res) {
            memset(out_res, 0, sizeof(*out_res));
            out_res->status = st;
            snprintf(out_res->summary, sizeof(out_res->summary), "Load failed: %.170s",
                     err[0] ? err : omni_status_str(st));
        }
        return st;
    }

    st = stm32_prog_program_image(ctx, &img, file_path, &opts, out_res);
    omni_fw_image_free(&img);
    return st;
}

/* ============================================================================
 * VERIFY IMAGE / FILE
 * ============================================================================ */
omni_status_t stm32_prog_verify_image(stm32_prog_ctx_t *ctx,
                                      const omni_fw_image_t *img,
                                      const stm32_prog_options_t *opts_in,
                                      stm32_op_result_t *out_res)
{
    if (!ctx || !ctx->connected) return OMNI_ERR_NOT_CONNECTED;
    if (!img || !img->data || img->total_size == 0U) return OMNI_ERR_INVALID_ARG;

    stm32_prog_options_t opts;
    if (opts_in) opts = *opts_in;
    else stm32_prog_default_options(&opts);

    stm32_op_result_t res;
    memset(&res, 0, sizeof(res));
    res.crc32_expected = img->crc32;
    uint64_t t0 = omni_monotonic_ms();
    omni_status_t st = OMNI_OK;

    emit_log(ctx, STM32_LOG_INFO, "Verifying %u bytes (%u segment(s), expected CRC32=0x%08X)...",
             img->total_size, (unsigned)img->num_segments, img->crc32);

    if (ctx->active_backend == STM32_BACKEND_FW_VAULT) {
        st = fw_run_async_job(ctx, true, img, "verify_img", &opts, &res, t0);
    } else if (ctx->active_backend == STM32_BACKEND_JLAYER) {
        uint32_t v_done = 0U, last_crc = 0U;
        for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
            const omni_vault_seg_t *seg = &img->segs[s];
            uint32_t got_crc = 0U;
            st = omni_jlayer_flash_verify(ctx->jlayer, seg->target_addr, seg->length, &got_crc);
            if (st != OMNI_OK) break;
            v_done += seg->length;
            last_crc = got_crc;
            uint32_t ph = (uint32_t)((100ULL * v_done) / img->total_size);
            emit_progress(ctx, STM32_PHASE_VERIFYING, ph, ph, v_done, img->total_size,
                          (uint32_t)s + 1U, img->num_segments, calc_kbps(v_done, t0),
                          calc_elapsed_ms(t0), "Verifying seg %u/%u...",
                          (unsigned)(s + 1U), (unsigned)img->num_segments);
            if (got_crc != seg->crc32) {
                emit_log(ctx, STM32_LOG_ERROR, "Seg %u CRC32 MISMATCH: exp=0x%08X got=0x%08X",
                         (unsigned)s, seg->crc32, got_crc);
                st = OMNI_ERR_PROTOCOL;
            }
        }
        res.bytes_processed = v_done;
        res.crc32_actual = (img->num_segments == 1U) ? last_crc : img->crc32;
    } else {
        /* Readback via SJTAG or GPIO_SWD */
        uint8_t *rb = (uint8_t *)malloc(img->total_size);
        if (!rb) st = OMNI_ERR_IO;
        else {
            uint32_t done = 0U;
            for (uint8_t s = 0; s < img->num_segments && st == OMNI_OK; s++) {
                const omni_vault_seg_t *seg = &img->segs[s];
                stm32_op_result_t rtmp;
                st = stm32_prog_read_memory(ctx, seg->target_addr, rb + seg->data_offset,
                                            seg->length, &opts, &rtmp);
                if (rtmp.aborted) res.aborted = true;
                done += rtmp.bytes_processed;
            }
            res.bytes_processed = done;
            if (st == OMNI_OK) {
                res.crc32_actual = omni_crc32_ieee(rb, img->total_size);
                if (res.crc32_actual != img->crc32 || memcmp(rb, img->data, img->total_size) != 0) {
                    emit_log(ctx, STM32_LOG_ERROR, "Verify MISMATCH: exp=0x%08X got=0x%08X",
                             img->crc32, res.crc32_actual);
                    st = OMNI_ERR_PROTOCOL;
                }
            }
            free(rb);
        }
    }

    res.status     = st;
    res.elapsed_ms = calc_elapsed_ms(t0);
    res.avg_kbps   = calc_kbps(res.bytes_processed, t0);
    if (res.aborted) {
        snprintf(res.summary, sizeof(res.summary), "Verify ABORTED after %u ms", res.elapsed_ms);
        emit_progress(ctx, STM32_PHASE_ABORTED, 0, 0, res.bytes_processed, img->total_size,
                      0, img->num_segments, res.avg_kbps, res.elapsed_ms, "%s", res.summary);
    } else if (st == OMNI_OK) {
        snprintf(res.summary, sizeof(res.summary), "VERIFY PASS — CRC32=0x%08X (%u B in %u ms)",
                 res.crc32_actual ? res.crc32_actual : img->crc32, res.bytes_processed, res.elapsed_ms);
        emit_log(ctx, STM32_LOG_OK, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_DONE, 100, 100, img->total_size, img->total_size,
                      img->num_segments, img->num_segments, res.avg_kbps, res.elapsed_ms, "%s", res.summary);
    } else {
        snprintf(res.summary, sizeof(res.summary), "VERIFY FAIL (%s)", omni_status_str(st));
        emit_log(ctx, STM32_LOG_ERROR, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_ERROR, 0, 0, res.bytes_processed, img->total_size,
                      0, img->num_segments, res.avg_kbps, res.elapsed_ms, "%s", res.summary);
    }

    if (out_res) *out_res = res;
    return st;
}

omni_status_t stm32_prog_verify_file(stm32_prog_ctx_t *ctx,
                                     const char *file_path,
                                     const stm32_prog_options_t *opts_in,
                                     stm32_op_result_t *out_res)
{
    if (!ctx || !file_path || !file_path[0]) return OMNI_ERR_INVALID_ARG;
    stm32_prog_options_t opts;
    if (opts_in) opts = *opts_in;
    else stm32_prog_default_options(&opts);

    omni_fw_image_t img;
    char err[256] = {0};
    omni_status_t st = omni_fw_image_load_file(file_path, opts.base_addr, &img, err, sizeof(err));
    if (st != OMNI_OK) {
        emit_log(ctx, STM32_LOG_ERROR, "Failed to load firmware '%s': %s",
                 file_path, err[0] ? err : omni_status_str(st));
        return st;
    }
    st = stm32_prog_verify_image(ctx, &img, &opts, out_res);
    omni_fw_image_free(&img);
    return st;
}

/* ============================================================================
 * ERASE FLASH
 * ============================================================================ */
omni_status_t stm32_prog_erase(stm32_prog_ctx_t *ctx,
                               uint32_t addr,
                               uint32_t length,
                               bool mass_erase,
                               const stm32_prog_options_t *opts_in,
                               stm32_op_result_t *out_res)
{
    if (!ctx || !ctx->connected) return OMNI_ERR_NOT_CONNECTED;
    stm32_prog_options_t opts;
    if (opts_in) opts = *opts_in;
    else stm32_prog_default_options(&opts);

    if (length == 0U && !mass_erase) length = 16384U;

    stm32_op_result_t res;
    memset(&res, 0, sizeof(res));
    uint64_t t0 = omni_monotonic_ms();
    omni_status_t st = OMNI_OK;

    emit_log(ctx, STM32_LOG_INFO, mass_erase ? "Erasing FULL STM32 flash (Mass Erase)..." :
             "Erasing STM32 flash @ 0x%08X (%u bytes)...", addr, length);
    emit_progress(ctx, STM32_PHASE_ERASING, 10, 10, 0, length, 1, 1, 0.0, 0,
                  mass_erase ? "Mass erasing STM32 flash..." : "Erasing flash @ 0x%08X...", addr);

    if (ctx->active_backend == STM32_BACKEND_FW_VAULT) {
        uint32_t elen = mass_erase ? (ctx->last_target.flash_kb ? ctx->last_target.flash_kb * 1024U : 1024U * 1024U) : length;
        omni_set_timeout_ms(ctx->dev, 30000U);
        st = omni_jtag_prog_erase(ctx->dev, (omni_jp_iface_t)opts.iface, opts.family,
                                  opts.freq_hz, addr, elen, build_fw_flags(&opts, false));
        omni_set_timeout_ms(ctx->dev, 4000U);
    } else if (ctx->active_backend == STM32_BACKEND_SJTAG) {
        stm32_target_info_t tinfo;
        st = stm32_prog_probe(ctx, &opts, &tinfo);
        omni_jp_vendor_t eff_fam = (opts.family != OMNI_JP_VENDOR_AUTO) ? opts.family : tinfo.family;
        if (st == OMNI_OK) {
            st = sj_erase_range(ctx, eff_fam, tinfo.dev_id, addr, length, mass_erase, 15U, 95U, t0);
        }
    } else if (ctx->active_backend == STM32_BACKEND_GPIO_SWD) {
        stm32_target_info_t tinfo;
        st = stm32_prog_probe(ctx, &opts, &tinfo);
        if (st == OMNI_OK) st = omni_swd_cortexm_reset_halt(&ctx->swd);
        if (st == OMNI_OK) st = omni_swd_mem_write32(&ctx->swd, F4_FLASH_KEYR, STM32_FLASH_KEY1);
        if (st == OMNI_OK) st = omni_swd_mem_write32(&ctx->swd, F4_FLASH_KEYR, STM32_FLASH_KEY2);
        if (st == OMNI_OK && mass_erase) {
            st = omni_swd_mem_write32(&ctx->swd, F4_FLASH_CR, F4_FLASH_CR_MER | F4_FLASH_CR_PSIZE32 | F4_FLASH_CR_STRT);
            if (st == OMNI_OK) st = gpio_f4_wait(&ctx->swd, 25000U);
        } else if (st == OMNI_OK) {
            uint64_t cur = addr, end = (uint64_t)addr + length;
            while (cur < end && st == OMNI_OK) {
                uint32_t ss = 0, ssz = 0; uint8_t snb = 0;
                if (!f247_sector_info(OMNI_JP_VENDOR_STM32F4, tinfo.dev_id, (uint32_t)cur, &ss, &ssz, &snb)) {
                    st = OMNI_ERR_INVALID_ARG;
                    break;
                }
                uint32_t cr = F4_FLASH_CR_SER | F4_FLASH_CR_PSIZE32 | ((uint32_t)snb << 3) | F4_FLASH_CR_STRT;
                st = omni_swd_mem_write32(&ctx->swd, F4_FLASH_CR, cr);
                if (st == OMNI_OK) st = gpio_f4_wait(&ctx->swd, 4000U);
                cur = (uint64_t)ss + ssz;
            }
        }
        (void)omni_swd_mem_write32(&ctx->swd, F4_FLASH_CR, F4_FLASH_CR_LOCK);
    } else if (ctx->active_backend == STM32_BACKEND_JLAYER) {
        st = omni_jlayer_cpu_halt(ctx->jlayer, NULL);
        if (st == OMNI_OK) {
            st = mass_erase ? omni_jlayer_flash_erase_all(ctx->jlayer)
                            : omni_jlayer_flash_erase_range(ctx->jlayer, addr, length);
        }
    }

    res.status     = st;
    res.elapsed_ms = calc_elapsed_ms(t0);
    if (st == OMNI_OK) {
        snprintf(res.summary, sizeof(res.summary), "ERASE PASS (%u ms)", res.elapsed_ms);
        emit_log(ctx, STM32_LOG_OK, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_DONE, 100, 100, length, length, 1, 1, 0.0, res.elapsed_ms, "%s", res.summary);
    } else {
        snprintf(res.summary, sizeof(res.summary), "ERASE FAIL (%s)", omni_status_str(st));
        emit_log(ctx, STM32_LOG_ERROR, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_ERROR, 0, 0, 0, length, 1, 1, 0.0, res.elapsed_ms, "%s", res.summary);
    }
    if (out_res) *out_res = res;
    return st;
}

/* ============================================================================
 * READ MEMORY / FLASH DUMP
 * ============================================================================ */
omni_status_t stm32_prog_read_memory(stm32_prog_ctx_t *ctx,
                                     uint32_t addr,
                                     uint8_t *out_buf,
                                     uint32_t length,
                                     const stm32_prog_options_t *opts_in,
                                     stm32_op_result_t *out_res)
{
    if (!ctx || !ctx->connected) return OMNI_ERR_NOT_CONNECTED;
    if (!out_buf || length == 0U) return OMNI_ERR_INVALID_ARG;

    stm32_prog_options_t opts;
    if (opts_in) opts = *opts_in;
    else stm32_prog_default_options(&opts);

    stm32_op_result_t res;
    memset(&res, 0, sizeof(res));
    uint64_t t0 = omni_monotonic_ms();
    omni_status_t st = OMNI_OK;

    emit_log(ctx, STM32_LOG_INFO, "Reading %u bytes from STM32 @ 0x%08X...", length, addr);

    if (ctx->active_backend == STM32_BACKEND_FW_VAULT) {
        uint8_t flags = build_fw_flags(&opts, false);
        uint32_t off = 0U;
        while (off < length && st == OMNI_OK) {
            if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
            uint16_t chunk = (uint16_t)((length - off > 256U) ? 256U : (length - off));
            st = omni_jtag_prog_read_mem(ctx->dev, (omni_jp_iface_t)opts.iface, opts.family,
                                         opts.freq_hz, addr + off, out_buf + off, chunk, flags);
            if (st != OMNI_OK) break;
            off += chunk;
            uint32_t ph = (uint32_t)((100ULL * off) / length);
            emit_progress(ctx, STM32_PHASE_READING, ph, ph, off, length, 1, 1,
                          calc_kbps(off, t0), calc_elapsed_ms(t0),
                          "Reading 0x%08X (%u/%u B)...", addr + off, off, length);
        }
        res.bytes_processed = off;
    } else if (ctx->active_backend == STM32_BACKEND_SJTAG) {
        if (!ctx->sjtag_open || !ctx->sjtag.target.attached) {
            st = sjtag_ensure_open(ctx, opts.iface, opts.freq_hz, opts.use_dma, opts.use_srst);
            if (st == OMNI_OK) st = omni_sjtag_connect(&ctx->sjtag, opts.use_srst, NULL);
        }
        uint32_t off = 0U;
        while (off < length && st == OMNI_OK) {
            if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
            uint32_t chunk = (length - off > 1024U) ? 1024U : (length - off);
            st = omni_sjtag_mem_read(&ctx->sjtag, addr + off, out_buf + off, chunk);
            if (st != OMNI_OK) break;
            off += chunk;
            uint32_t ph = (uint32_t)((100ULL * off) / length);
            emit_progress(ctx, STM32_PHASE_READING, ph, ph, off, length, 1, 1,
                          calc_kbps(off, t0), calc_elapsed_ms(t0),
                          "Reading 0x%08X (%u/%u B)...", addr + off, off, length);
        }
        res.bytes_processed = off;
    } else if (ctx->active_backend == STM32_BACKEND_GPIO_SWD) {
        st = gpio_swd_ensure_open(ctx);
        if (st == OMNI_OK && !ctx->last_target.attached) {
            st = omni_swd_connect_target(&ctx->swd, NULL, NULL);
        }
        uint32_t off = 0U;
        while (off < length && st == OMNI_OK) {
            if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
            uint32_t w = 0;
            st = omni_swd_mem_read32(&ctx->swd, addr + off, &w);
            if (st != OMNI_OK) break;
            uint32_t take = (length - off >= 4U) ? 4U : (length - off);
            uint8_t b[4] = { (uint8_t)w, (uint8_t)(w >> 8), (uint8_t)(w >> 16), (uint8_t)(w >> 24) };
            memcpy(out_buf + off, b, take);
            off += take;
            if ((off & 0x3FU) == 0U || off >= length) {
                uint32_t ph = (uint32_t)((100ULL * off) / length);
                emit_progress(ctx, STM32_PHASE_READING, ph, ph, off, length, 1, 1,
                              calc_kbps(off, t0), calc_elapsed_ms(t0),
                              "Reading 0x%08X (%u/%u B)...", addr + off, off, length);
            }
        }
        res.bytes_processed = off;
    } else if (ctx->active_backend == STM32_BACKEND_JLAYER) {
        uint32_t off = 0U;
        while (off < length && st == OMNI_OK) {
            if (is_aborted(ctx)) { res.aborted = true; st = OMNI_ERR_IO; break; }
            uint32_t chunk = (length - off > 4096U) ? 4096U : (length - off);
            st = (addr >= 0x08000000UL && addr < 0x10000000UL)
                     ? omni_jlayer_flash_read(ctx->jlayer, addr + off, out_buf + off, chunk)
                     : omni_jlayer_mem_read(ctx->jlayer, addr + off, out_buf + off, chunk);
            if (st != OMNI_OK) break;
            off += chunk;
            uint32_t ph = (uint32_t)((100ULL * off) / length);
            emit_progress(ctx, STM32_PHASE_READING, ph, ph, off, length, 1, 1,
                          calc_kbps(off, t0), calc_elapsed_ms(t0),
                          "Reading 0x%08X (%u/%u B)...", addr + off, off, length);
        }
        res.bytes_processed = off;
    }

    res.status     = st;
    res.elapsed_ms = calc_elapsed_ms(t0);
    res.avg_kbps   = calc_kbps(res.bytes_processed, t0);
    if (st == OMNI_OK) {
        res.crc32_actual = omni_crc32_ieee(out_buf, length);
        snprintf(res.summary, sizeof(res.summary),
                 "READ PASS — %u B @ 0x%08X (CRC32=0x%08X, %.1f KB/s)",
                 res.bytes_processed, addr, res.crc32_actual, res.avg_kbps);
        emit_log(ctx, STM32_LOG_OK, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_DONE, 100, 100, length, length, 1, 1,
                      res.avg_kbps, res.elapsed_ms, "%s", res.summary);
    } else if (res.aborted) {
        snprintf(res.summary, sizeof(res.summary), "READ ABORTED (%u/%u B)", res.bytes_processed, length);
        emit_log(ctx, STM32_LOG_WARN, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_ABORTED, 0, 0, res.bytes_processed, length, 1, 1,
                      res.avg_kbps, res.elapsed_ms, "%s", res.summary);
    } else {
        snprintf(res.summary, sizeof(res.summary), "READ FAIL (%s)", omni_status_str(st));
        emit_log(ctx, STM32_LOG_ERROR, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_ERROR, 0, 0, res.bytes_processed, length, 1, 1,
                      res.avg_kbps, res.elapsed_ms, "%s", res.summary);
    }
    if (out_res) *out_res = res;
    return st;
}

/* ============================================================================
 * RESET TARGET
 * ============================================================================ */
omni_status_t stm32_prog_reset(stm32_prog_ctx_t *ctx,
                               bool halt_after,
                               const stm32_prog_options_t *opts_in,
                               stm32_op_result_t *out_res)
{
    if (!ctx || !ctx->connected) return OMNI_ERR_NOT_CONNECTED;
    stm32_prog_options_t opts;
    if (opts_in) opts = *opts_in;
    else stm32_prog_default_options(&opts);

    stm32_op_result_t res;
    memset(&res, 0, sizeof(res));
    uint64_t t0 = omni_monotonic_ms();
    omni_status_t st = OMNI_OK;

    emit_log(ctx, STM32_LOG_INFO, "Resetting connected STM32 (%s)...",
             halt_after ? "Reset & Halt" : "Reset & Run");
    emit_progress(ctx, STM32_PHASE_RESETTING, 50, 50, 0, 0, 0, 0, 0.0, 0,
                  halt_after ? "Resetting & halting STM32..." : "Resetting & running STM32...");

    if (ctx->active_backend == STM32_BACKEND_FW_VAULT) {
        uint8_t flags = build_fw_flags(&opts, false);
        if (halt_after) flags |= OMNI_JP_FLAG_HALT;
        st = omni_jtag_prog_reset(ctx->dev, (omni_jp_iface_t)opts.iface, opts.freq_hz, flags);
    } else if (ctx->active_backend == STM32_BACKEND_SJTAG) {
        if (!ctx->sjtag_open) {
            st = sjtag_ensure_open(ctx, opts.iface, opts.freq_hz, opts.use_dma, opts.use_srst);
            if (st == OMNI_OK) st = omni_sjtag_connect(&ctx->sjtag, opts.use_srst, NULL);
        }
        if (st == OMNI_OK) st = omni_sjtag_cpu_reset(&ctx->sjtag, halt_after, opts.use_srst);
    } else if (ctx->active_backend == STM32_BACKEND_GPIO_SWD) {
        st = gpio_swd_ensure_open(ctx);
        if (st == OMNI_OK) {
            st = halt_after ? omni_swd_cortexm_reset_halt(&ctx->swd)
                            : omni_swd_cortexm_reset_run(&ctx->swd);
        }
    } else if (ctx->active_backend == STM32_BACKEND_JLAYER) {
        omni_jlayer_regs_t regs;
        memset(&regs, 0, sizeof(regs));
        st = omni_jlayer_cpu_reset(ctx->jlayer, halt_after, &regs);
        if (st == OMNI_OK && !halt_after) {
            (void)omni_jlayer_cpu_run(ctx->jlayer);
        }
    }

    res.status     = st;
    res.elapsed_ms = calc_elapsed_ms(t0);
    if (st == OMNI_OK) {
        snprintf(res.summary, sizeof(res.summary), "RESET OK (%s, %u ms)",
                 halt_after ? "Halted" : "Running", res.elapsed_ms);
        emit_log(ctx, STM32_LOG_OK, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_DONE, 100, 100, 0, 0, 0, 0, 0.0, res.elapsed_ms, "%s", res.summary);
    } else {
        snprintf(res.summary, sizeof(res.summary), "RESET FAIL (%s)", omni_status_str(st));
        emit_log(ctx, STM32_LOG_ERROR, "%s", res.summary);
        emit_progress(ctx, STM32_PHASE_ERROR, 0, 0, 0, 0, 0, 0, 0.0, res.elapsed_ms, "%s", res.summary);
    }
    if (out_res) *out_res = res;
    return st;
}
