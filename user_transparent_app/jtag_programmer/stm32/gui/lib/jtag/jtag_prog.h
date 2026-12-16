#ifndef OMNI_JTAG_PROG_H
#define OMNI_JTAG_PROG_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — On-Board SPI Flash Image Vault (W25Q128)
 * & In-Firmware SWD / JTAG Mass Programmer API (Task 001)
 *
 * Works over USB-CDC (/dev/ttyACM*), Wi-Fi Z-UDP / Z-TCP (:15555), QEMU
 * zcm429f-105c, and Android Phone Emulator!
 *
 * Features:
 *   - Store up to 16 large tagged, multi-segment firmware images in OmniPy's
 *     unused 12.75 MB W25Q128 SPI3 Flash Vault (0x90240000..0x90EFFFFF).
 *   - Built-in multi-format file loader: Intel HEX (.hex), Motorola S-Record
 *     (.srec/.s19), ELF32 (.elf), and Raw Binary (.bin) — automatically splits
 *     non-contiguous address ranges into selectable segments!
 *   - Probe external target boards attached to OmniPy's Wiegand Port (J4/J3)
 *     at user-chosen frequency (10 kHz .. 4 MHz) over SWD or 4/5-wire JTAG.
 *   - Program saved Vault images (all or selected segments) OR raw W25Q128 SPI
 *     address pointers directly inside STM32F429 firmware with CRC32 verify!
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Z-Protocol Opcodes (matches firmware/app/wenp_jtag_prog.h) */
#define OMNI_CMD_FLASH_VAULT         173U
#define OMNI_CMD_JTAG_PROG           174U

/* Vault Geometry */
#define OMNI_VAULT_CAT_ADDR          0x90230000U
#define OMNI_VAULT_DATA_ADDR         0x90240000U
#define OMNI_VAULT_DATA_SIZE         0x00CC0000U /* 12.75 MB (204 x 64 KB blocks) */
#define OMNI_VAULT_BLOCK_SIZE        0x00010000U
#define OMNI_VAULT_MAX_SLOTS         16U
#define OMNI_VAULT_MAX_SEGS          8U
#define OMNI_VAULT_TAG_LEN           32U
#define OMNI_VAULT_SEG_NAME_LEN      8U
#define OMNI_VAULT_CHUNK_MAX         1024U
#define OMNI_VAULT_ENTRY_MAGIC       0x56454E54U
#define OMNI_VAULT_FORMAT_MAGIC      0xDEADBEEFU

#define OMNI_VAULT_FLAG_COMMITTED    (1U << 0)
#define OMNI_VAULT_FLAG_DEFAULT_BTN  (1U << 1)

/* Physical Debug Interface */
typedef enum {
    OMNI_JP_IFACE_SWD  = 0, /* 2/3-wire ARM CoreSight SWD (J4.3=SWCLK, J4.4=SWDIO, J3.3=nSRST) */
    OMNI_JP_IFACE_JTAG = 1, /* 4/5-wire IEEE 1149.1 JTAG  (J4.3=TCK, J4.4=TMS, J3.1=TDI, J3.2=TDO) */
    OMNI_JP_IFACE_AUTO = 2  /* Auto-detect interface on hardware (tries SWD then 4-wire JTAG) */
} omni_jp_iface_t;

/* External Target Vendor / Flash Algorithm */
typedef enum {
    OMNI_JP_VENDOR_AUTO         = 0,
    OMNI_JP_VENDOR_STM32F4      = 1,
    OMNI_JP_VENDOR_STM32F1      = 2,
    OMNI_JP_VENDOR_NRF52        = 3,
    OMNI_JP_VENDOR_CORTEXM_RAM  = 4,
    OMNI_JP_VENDOR_RISCV_SBA    = 5,
    OMNI_JP_VENDOR_GENERIC_JTAG = 6,
    OMNI_JP_VENDOR_STM32F0      = 7,
    OMNI_JP_VENDOR_STM32F2      = 8,
    OMNI_JP_VENDOR_STM32F3      = 9,
    OMNI_JP_VENDOR_STM32F7      = 10,
    OMNI_JP_VENDOR_STM32G0      = 11,
    OMNI_JP_VENDOR_STM32G4      = 12,
    OMNI_JP_VENDOR_STM32L0      = 13,
    OMNI_JP_VENDOR_STM32L1      = 14,
    OMNI_JP_VENDOR_STM32L4      = 15,
    OMNI_JP_VENDOR_STM32H7      = 16,
    OMNI_JP_VENDOR_STM32L5      = 17,
    OMNI_JP_VENDOR_STM32U5      = 18,
    OMNI_JP_VENDOR_STM32H5      = 19,
    OMNI_JP_VENDOR_STM32WB      = 20,
    OMNI_JP_VENDOR_STM32WL      = 21,
    OMNI_JP_VENDOR_STM32C0      = 22,
    OMNI_JP_VENDOR_STM32U0      = 23,
    OMNI_JP_VENDOR_STM32WBA     = 24
} omni_jp_vendor_t;

/* Firmware Programmer Job State */
typedef enum {
    OMNI_JP_STATE_IDLE        = 0,
    OMNI_JP_STATE_PROBING     = 1,
    OMNI_JP_STATE_ERASING     = 2,
    OMNI_JP_STATE_PROGRAMMING = 3,
    OMNI_JP_STATE_VERIFYING   = 4,
    OMNI_JP_STATE_DONE        = 5,
    OMNI_JP_STATE_ERROR       = 6,
    OMNI_JP_STATE_ABORTED     = 7
} omni_jp_state_t;

/* Operation Flags */
#define OMNI_JP_FLAG_ERASE        (1U << 0)
#define OMNI_JP_FLAG_VERIFY       (1U << 1)
#define OMNI_JP_FLAG_RESET_RUN    (1U << 2)
#define OMNI_JP_FLAG_ASYNC        (1U << 3)
#define OMNI_JP_FLAG_HALT         (1U << 4)
#define OMNI_JP_FLAG_USE_SRST     (1U << 5)
#define OMNI_JP_FLAG_PORT_K8      (1U << 6) /* Use on-board K6/K8 header (PA14/PA13/PA15/PB3) instead of Wiegand J4/J3 */

#define OMNI_JP_DEFAULT_FREQ_HZ   500000U
#define OMNI_JP_MIN_FREQ_HZ       10000U
#define OMNI_JP_MAX_FREQ_HZ       4000000U

/* Packed Wire Structures (byte-for-byte identical to firmware wenp_jtag_prog.h) */
OMNI_PACK_BEGIN

typedef struct OMNI_PACKED {
    uint32_t target_addr;
    uint32_t data_offset;
    uint32_t length;
    uint32_t crc32;
    char     name[OMNI_VAULT_SEG_NAME_LEN];
} omni_vault_seg_t;

typedef struct OMNI_PACKED {
    uint32_t         magic;
    uint8_t          slot_index;
    uint8_t          vendor_id;
    uint8_t          iface;
    uint8_t          num_segments;
    uint32_t         flags;
    uint32_t         default_freq_hz;
    uint32_t         spi_addr;
    uint32_t         alloc_size;
    uint32_t         total_size;
    uint32_t         target_base_addr;
    uint32_t         crc32;
    char             tag[OMNI_VAULT_TAG_LEN];
    omni_vault_seg_t segs[OMNI_VAULT_MAX_SEGS];
    uint32_t         entry_crc;
} omni_vault_entry_t;

typedef struct OMNI_PACKED {
    uint8_t  op;
    uint8_t  slot_index;
    uint16_t data_len;
    uint16_t chunk_crc16;
    uint16_t flags;
    int32_t  status;
    uint32_t offset;
    uint32_t param1;
    uint32_t param2;
    uint32_t param3;
    uint32_t timestamp;
    char     err_msg[12];
    uint8_t  data[OMNI_VAULT_CHUNK_MAX];
} omni_wire_vault_t;

typedef struct OMNI_PACKED {
    uint8_t  op;
    uint8_t  iface;
    uint8_t  vendor_id;
    uint8_t  slot_index;
    uint8_t  seg_mask;
    uint8_t  flags;
    uint8_t  state;
    uint8_t  target_attached;
    int32_t  status;
    uint32_t freq_hz;
    uint32_t spi_addr;
    uint32_t target_addr;
    uint32_t length;
    uint32_t bytes_done;
    uint32_t bytes_total;
    uint32_t crc32_expected;
    uint32_t crc32_actual;
    uint32_t elapsed_ms;
    uint8_t  detected_vendor;
    uint8_t  current_seg;
    uint8_t  total_segs;
    uint8_t  num_taps;
    uint32_t dpidr_or_idcode;
    uint32_t ap_idr;
    uint32_t cpuid;
    uint32_t dev_id;
    uint16_t flash_kb;
    uint16_t ram_kb;
    uint16_t data_len;
    uint16_t reserved;
    char     tag[OMNI_VAULT_TAG_LEN];
    char     target_name[32];
    char     status_msg[32];
    uint8_t  data[256];
} omni_wire_jtag_prog_t;

OMNI_PACK_END

OMNI_STATIC_ASSERT(sizeof(omni_vault_seg_t)      == 24,   "omni_vault_seg_t must be 24 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_vault_entry_t)    == 264,  "omni_vault_entry_t must be 264 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_vault_t)     == 1068, "omni_wire_vault_t must be 1068 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_jtag_prog_t) == 428,  "omni_wire_jtag_prog_t must be 428 bytes");

/* Vault Summary Info */
typedef struct {
    uint32_t jedec_id;
    uint32_t pool_used_bytes;
    uint32_t pool_free_bytes;
    uint32_t pool_total_bytes;
    uint16_t slot_mask;
    uint8_t  slot_count;
    uint8_t  default_slot;
} omni_vault_info_t;

/* Multi-Format Loaded Firmware Image (HEX / ELF / SREC / BIN) */
typedef struct {
    uint8_t          *data;            /* Concatenated raw segment payload bytes */
    uint32_t          total_size;
    uint32_t          crc32;
    uint32_t          target_base_addr;
    uint8_t           num_segments;
    omni_vault_seg_t  segs[OMNI_VAULT_MAX_SEGS];
    char              format_name[16]; /* "IHEX", "ELF32", "SREC", "BIN" */
} omni_fw_image_t;

typedef void (*omni_progress_cb_t)(uint32_t done, uint32_t total, void *user_data);

/* ============================================================================
 * Multi-Format Firmware Image Loader (Intel HEX / ELF32 / SREC / Raw BIN)
 * ============================================================================ */
omni_status_t omni_fw_image_load_file(const char *path,
                                      uint32_t default_base_addr,
                                      omni_fw_image_t *out_img,
                                      char *err_buf, size_t err_cap);
void          omni_fw_image_free(omni_fw_image_t *img);

/* ============================================================================
 * External W25Q128 SPI3 Flash Image Vault Client API
 * ============================================================================ */
omni_status_t omni_vault_get_info(omni_device_t *dev, omni_vault_info_t *out_info);
omni_status_t omni_vault_get_slot(omni_device_t *dev, uint8_t slot_index, omni_vault_entry_t *out_entry);
omni_status_t omni_vault_find_tag(omni_device_t *dev, const char *tag, omni_vault_entry_t *out_entry);
omni_status_t omni_vault_list(omni_device_t *dev,
                              omni_vault_entry_t *out_entries, size_t max_entries,
                              size_t *out_count);

omni_status_t omni_vault_upload(omni_device_t *dev,
                                const omni_vault_entry_t *meta,
                                const uint8_t *payload, uint32_t payload_len,
                                omni_progress_cb_t progress_cb, void *user_data,
                                omni_vault_entry_t *out_committed);

omni_status_t omni_vault_read(omni_device_t *dev,
                              uint8_t slot_or_0xff, uint32_t spi_addr,
                              uint32_t offset, uint8_t *out_buf, uint32_t length,
                              omni_progress_cb_t progress_cb, void *user_data);

omni_status_t omni_vault_verify(omni_device_t *dev, uint8_t slot_index, uint32_t *out_crc32);
omni_status_t omni_vault_delete(omni_device_t *dev, uint8_t slot_index);
omni_status_t omni_vault_set_default(omni_device_t *dev, uint8_t slot_index);
omni_status_t omni_vault_format(omni_device_t *dev);

/* ============================================================================
 * In-Firmware JTAG / SWD External Target Programmer API
 * ============================================================================ */
omni_status_t omni_jtag_prog_probe(omni_device_t *dev,
                                   omni_jp_iface_t iface,
                                   omni_jp_vendor_t vendor_hint,
                                   uint32_t freq_hz,
                                   uint8_t flags,
                                   omni_wire_jtag_prog_t *out_probe);

omni_status_t omni_jtag_prog_tag(omni_device_t *dev,
                                 const char *tag, uint8_t slot_index,
                                 omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                 uint32_t freq_hz, uint8_t seg_mask, uint8_t flags,
                                 omni_wire_jtag_prog_t *out_result);

omni_status_t omni_jtag_prog_spi_addr(omni_device_t *dev,
                                      uint32_t spi_addr, uint32_t length, uint32_t target_addr,
                                      omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                      uint32_t freq_hz, uint8_t flags,
                                      omni_wire_jtag_prog_t *out_result);

omni_status_t omni_jtag_prog_verify_tag(omni_device_t *dev,
                                        const char *tag, uint8_t slot_index,
                                        omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                        uint32_t freq_hz, uint8_t seg_mask, uint8_t flags,
                                        omni_wire_jtag_prog_t *out_result);

omni_status_t omni_jtag_prog_erase(omni_device_t *dev,
                                   omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                   uint32_t freq_hz, uint32_t target_addr, uint32_t length,
                                   uint8_t flags);

omni_status_t omni_jtag_prog_reset(omni_device_t *dev,
                                   omni_jp_iface_t iface, uint32_t freq_hz, uint8_t flags);

omni_status_t omni_jtag_prog_read_mem(omni_device_t *dev,
                                      omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                      uint32_t freq_hz, uint32_t target_addr,
                                      uint8_t *out_buf, uint16_t length, uint8_t flags);

omni_status_t omni_jtag_prog_status(omni_device_t *dev, omni_wire_jtag_prog_t *out_status);
omni_status_t omni_jtag_prog_abort(omni_device_t *dev);

/* Human-readable helpers */
const char   *omni_jp_vendor_name(uint8_t vendor_id);
const char   *omni_jp_iface_name(uint8_t iface);
const char   *omni_jp_state_name(uint8_t state);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_JTAG_PROG_H */
