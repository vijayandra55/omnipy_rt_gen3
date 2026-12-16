#ifndef STM32_PROG_ENGINE_H
#define STM32_PROG_ENGINE_H

/*
 * ============================================================================
 * OmniPy STM32 JTAG / SWD Programmer — Shared End-User Core Engine
 *
 * Cross-platform C11 engine for programming any connected STM32 microcontroller
 * via an OmniPy Gen3 board or Remote JLayer v1 server using the bundled
 * self-contained `omni_stm32_sdk.h`:
 *
 *   1. In-Firmware Programmer + W25Q128 SPI Vault (CMD 174 + 173)
 *      - All 20 STM32 families (F0/F1/F2/F3/F4/F7/G0/G4/L0/L1/L4/L5/H5/H7/
 *        U0/U5/C0/WB/WL/WBA), Auto/SWD/JTAG, J4/J3 or K8 header, 10kHz..4MHz
 *   2. Direct Synthetic JTAG/SWD Streaming (CMD 175, TIM8+DMA2)
 *      - Direct PC-to-STM32 burst streaming (no SPI Vault staging), SWD/JTAG,
 *        supports STM32F0/F1/F2/F3/F4/F7/G0/G4/L4 up to 4 MHz
 *   3. Wiegand GPIO Bit-Bang SWD (standard firmware fallback, zero FW changes)
 *      - Supports STM32F4 / STM32F1 over J4.3=SWCLK, J4.4=SWDIO, J3.3=nSRST
 *   4. JLayer v1 Remote JTAG (TCP:15554)
 *      - Full-speed programming for OmniPy Virtual Board / Remote JTAG bridges
 *
 * Provides structured real-time progress callbacks (stage, overall %, stage %,
 * bytes, throughput KB/s, elapsed ms) and structured timestamped logging, plus
 * clean user cancellation/abort support.
 * ============================================================================
 */

#include "omni_stm32_sdk.h"

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Programming Backend Selector */
typedef enum {
    STM32_BACKEND_AUTO     = 0, /* Auto-select: JLayer for jlayer://, else FW->SJTAG->GPIO_SWD */
    STM32_BACKEND_FW_VAULT = 1, /* In-firmware programmer + W25Q128 SPI3 Vault (CMD 174/173) */
    STM32_BACKEND_SJTAG    = 2, /* Direct TIM8+DMA2 synthetic JTAG/SWD streaming (CMD 175) */
    STM32_BACKEND_GPIO_SWD = 3, /* Zero-FW-change Wiegand GPIO bit-bang SWD (swd.h) */
    STM32_BACKEND_JLAYER   = 4  /* High-speed JLayer v1 Remote JTAG TCP (:15554) */
} stm32_backend_t;

/* Debug Wire Interface */
typedef enum {
    STM32_IFACE_SWD  = OMNI_JP_IFACE_SWD,
    STM32_IFACE_JTAG = OMNI_JP_IFACE_JTAG,
    STM32_IFACE_AUTO = OMNI_JP_IFACE_AUTO
} stm32_iface_t;

/* Structured Operation Stages */
typedef enum {
    STM32_PHASE_IDLE = 0,
    STM32_PHASE_CONNECTING,
    STM32_PHASE_PROBING,
    STM32_PHASE_UPLOADING,
    STM32_PHASE_HALTING,
    STM32_PHASE_ERASING,
    STM32_PHASE_PROGRAMMING,
    STM32_PHASE_VERIFYING,
    STM32_PHASE_READING,
    STM32_PHASE_RESETTING,
    STM32_PHASE_DONE,
    STM32_PHASE_ERROR,
    STM32_PHASE_ABORTED
} stm32_phase_t;

/* Structured Log Severity Levels */
typedef enum {
    STM32_LOG_DEBUG = 0,
    STM32_LOG_INFO  = 1,
    STM32_LOG_OK    = 2,
    STM32_LOG_WARN  = 3,
    STM32_LOG_ERROR = 4
} stm32_log_level_t;

/* Live Progress Snapshot */
typedef struct {
    stm32_phase_t phase;
    uint32_t      overall_percent;  /* 0..100 overall operation progress */
    uint32_t      phase_percent;    /* 0..100 current phase progress */
    uint32_t      bytes_done;
    uint32_t      bytes_total;
    uint32_t      current_seg;      /* 1-based current segment index */
    uint32_t      total_segs;
    double        speed_kbps;       /* Live throughput in KB/s */
    uint32_t      elapsed_ms;
    char          status_text[128];
} stm32_progress_t;

/* Detected STM32 Target Information */
typedef struct {
    bool             attached;
    omni_jp_vendor_t family;        /* OMNI_JP_VENDOR_STM32* */
    stm32_iface_t    active_iface;
    uint32_t         dpidr_or_idcode;
    uint32_t         ap_idr;
    uint32_t         cpuid;
    uint32_t         dbgmcu_idcode;
    uint16_t         dev_id;
    uint16_t         rev_id;
    uint32_t         flash_kb;
    uint32_t         ram_kb;
    uint8_t          num_taps;
    uint32_t         elapsed_ms;
    char             core_name[32];
    char             target_name[64];
    char             extra_info[192];
} stm32_target_info_t;

/* Programmer Configuration Options */
typedef struct {
    stm32_backend_t  backend;
    stm32_iface_t    iface;
    omni_jp_vendor_t family;          /* OMNI_JP_VENDOR_AUTO or OMNI_JP_VENDOR_STM32* */
    uint32_t         freq_hz;         /* 10 kHz .. 4 MHz (default 500 kHz) */
    uint32_t         base_addr;       /* Default 0x08000000 for raw .bin */
    bool             erase;           /* Erase before programming (default true) */
    bool             verify;          /* Verify CRC32 after programming (default true) */
    bool             reset_run;       /* Reset & run target after programming (default true) */
    bool             use_srst;        /* Use nSRST pin / connect under reset */
    bool             use_port_k8;     /* FW backend: use K6/K8 header instead of J4/J3 */
    bool             use_dma;         /* SJTAG backend: enable TIM8+DMA2 acceleration */
    char             vault_tag[OMNI_VAULT_TAG_LEN]; /* Optional SPI Vault tag for FW backend */
} stm32_prog_options_t;

/* Final Operation Result Summary */
typedef struct {
    omni_status_t status;
    bool          aborted;
    uint32_t      bytes_processed;
    uint32_t      crc32_expected;
    uint32_t      crc32_actual;
    uint32_t      elapsed_ms;
    double        avg_kbps;
    char          summary[192];
} stm32_op_result_t;

/* Detected Serial / USB Port Entry */
typedef struct {
    char device_path[128];
    char display_label[192];
    bool is_omnipy;
} stm32_serial_port_t;

/* STM32 Family Descriptor */
typedef struct {
    omni_jp_vendor_t vendor_id;
    const char      *cli_key;      /* e.g. "f4", "f1", "h7", "auto" */
    const char      *display_name; /* e.g. "STM32F4xx (Cortex-M4)" */
    const char      *core_name;
} stm32_family_desc_t;

/* Callback Prototypes */
typedef void (*stm32_progress_cb_t)(const stm32_progress_t *progress, void *user_data);
typedef void (*stm32_log_cb_t)(stm32_log_level_t level, const char *message, void *user_data);
typedef bool (*stm32_abort_cb_t)(void *user_data);

/* Active Programmer Session Handle */
typedef struct {
    bool                connected;
    stm32_backend_t     requested_backend;
    stm32_backend_t     active_backend;
    char                uri[256];
    char                board_version[128];
    char                transport_name[32];

    omni_device_t      *dev;
    omni_jlayer_t      *jlayer;
    omni_sjtag_t        sjtag;
    bool                sjtag_open;
    omni_swd_t          swd;
    bool                swd_open;

    stm32_target_info_t last_target;

    stm32_progress_cb_t progress_cb;
    stm32_log_cb_t      log_cb;
    stm32_abort_cb_t    abort_cb;
    void               *cb_user;
} stm32_prog_ctx_t;

/* ============================================================================
 * Helpers & Tables
 * ============================================================================ */
void stm32_prog_default_options(stm32_prog_options_t *opts);
void stm32_prog_init(stm32_prog_ctx_t *ctx,
                     stm32_progress_cb_t progress_cb,
                     stm32_log_cb_t log_cb,
                     stm32_abort_cb_t abort_cb,
                     void *cb_user);

const stm32_family_desc_t *stm32_family_table(size_t *out_count);
const char                *stm32_family_name(omni_jp_vendor_t vendor_id);
bool                       stm32_parse_family(const char *str, omni_jp_vendor_t *out_vendor);

const char *stm32_backend_name(stm32_backend_t backend);
bool        stm32_parse_backend(const char *str, stm32_backend_t *out_backend);

const char *stm32_iface_name(stm32_iface_t iface);
bool        stm32_parse_iface(const char *str, stm32_iface_t *out_iface);

const char *stm32_phase_name(stm32_phase_t phase);
const char *stm32_log_level_str(stm32_log_level_t level);

size_t stm32_enumerate_serial_ports(stm32_serial_port_t *out_ports, size_t max_ports);
bool   stm32_parse_freq_hz(const char *str, uint32_t *out_hz);

/* ============================================================================
 * Connection Lifecycle
 * ============================================================================ */
omni_status_t stm32_prog_connect(stm32_prog_ctx_t *ctx,
                                 const char *uri,
                                 stm32_backend_t backend);
void          stm32_prog_disconnect(stm32_prog_ctx_t *ctx);

/* ============================================================================
 * High-Level STM32 Programmer Operations
 * ============================================================================ */
omni_status_t stm32_prog_probe(stm32_prog_ctx_t *ctx,
                               const stm32_prog_options_t *opts,
                               stm32_target_info_t *out_info);

omni_status_t stm32_prog_program_image(stm32_prog_ctx_t *ctx,
                                       const omni_fw_image_t *img,
                                       const char *source_label,
                                       const stm32_prog_options_t *opts,
                                       stm32_op_result_t *out_res);

omni_status_t stm32_prog_program_file(stm32_prog_ctx_t *ctx,
                                      const char *file_path,
                                      const stm32_prog_options_t *opts,
                                      stm32_op_result_t *out_res);

omni_status_t stm32_prog_verify_image(stm32_prog_ctx_t *ctx,
                                      const omni_fw_image_t *img,
                                      const stm32_prog_options_t *opts,
                                      stm32_op_result_t *out_res);

omni_status_t stm32_prog_verify_file(stm32_prog_ctx_t *ctx,
                                     const char *file_path,
                                     const stm32_prog_options_t *opts,
                                     stm32_op_result_t *out_res);

omni_status_t stm32_prog_erase(stm32_prog_ctx_t *ctx,
                               uint32_t addr,
                               uint32_t length,
                               bool mass_erase,
                               const stm32_prog_options_t *opts,
                               stm32_op_result_t *out_res);

omni_status_t stm32_prog_read_memory(stm32_prog_ctx_t *ctx,
                                     uint32_t addr,
                                     uint8_t *out_buf,
                                     uint32_t length,
                                     const stm32_prog_options_t *opts,
                                     stm32_op_result_t *out_res);

omni_status_t stm32_prog_reset(stm32_prog_ctx_t *ctx,
                               bool halt_after,
                               const stm32_prog_options_t *opts,
                               stm32_op_result_t *out_res);

#ifdef __cplusplus
}
#endif

#endif /* STM32_PROG_ENGINE_H */
