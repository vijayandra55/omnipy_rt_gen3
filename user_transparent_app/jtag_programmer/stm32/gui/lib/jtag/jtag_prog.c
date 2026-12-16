#include "jtag_prog.h"
#include "jlayer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* Wire header sizes (must match firmware/app/wenp_jtag_prog.h) */
#define VAULT_HDR_SZ      44U
#define JTAG_PROG_HDR_SZ  172U

/* Vault opcodes */
enum {
    VOP_INFO         = 0,
    VOP_GET_SLOT     = 1,
    VOP_BEGIN_WRITE  = 2,
    VOP_WRITE_CHUNK  = 3,
    VOP_FINISH_WRITE = 4,
    VOP_READ_CHUNK   = 5,
    VOP_DELETE       = 6,
    VOP_SET_DEFAULT  = 7,
    VOP_VERIFY       = 8,
    VOP_FORMAT       = 9
};

/* JTAG programmer opcodes */
enum {
    JOP_PROBE        = 0,
    JOP_PROGRAM_TAG  = 1,
    JOP_PROGRAM_ADDR = 2,
    JOP_VERIFY_TAG   = 3,
    JOP_ERASE        = 4,
    JOP_RESET        = 5,
    JOP_READ_MEM     = 6,
    JOP_STATUS       = 7,
    JOP_ABORT        = 8
};

static omni_status_t map_fw_status(int32_t st)
{
    switch (st) {
    case   0: return OMNI_OK;
    case  -1: return OMNI_ERR_INVALID_ARG;
    case  -2: return OMNI_ERR_HW;
    case  -3: return OMNI_ERR_NACK;
    case  -4: return OMNI_ERR_HW;
    case  -5: return OMNI_ERR_IO;
    case  -6: return OMNI_ERR_PROTOCOL;
    case  -7: return OMNI_ERR_BUSY;
    case  -8: return OMNI_ERR_NACK;
    case  -9: return OMNI_ERR_HW;
    case -10: return OMNI_ERR_TIMEOUT;
    case -11: return OMNI_ERR_UNSUPPORTED;
    case -12: return OMNI_ERR_IO;
    case -13: return OMNI_ERR_PROTOCOL;
    default:  return OMNI_ERR_HW;
    }
}

const char *omni_jp_vendor_name(uint8_t vendor_id)
{
    switch (vendor_id) {
    case OMNI_JP_VENDOR_AUTO:         return "Auto-Detect";
    case OMNI_JP_VENDOR_STM32F4:      return "STM32F4xx (Cortex-M4)";
    case OMNI_JP_VENDOR_STM32F1:      return "STM32F1xx (Cortex-M3)";
    case OMNI_JP_VENDOR_NRF52:        return "Nordic nRF52 (Cortex-M4F)";
    case OMNI_JP_VENDOR_CORTEXM_RAM:  return "Generic Cortex-M (MEM-AP)";
    case OMNI_JP_VENDOR_RISCV_SBA:    return "RISC-V (Debug 0.13 JTAG)";
    case OMNI_JP_VENDOR_GENERIC_JTAG: return "Generic IEEE 1149.1 JTAG";
    case OMNI_JP_VENDOR_STM32F0:      return "STM32F0xx (Cortex-M0)";
    case OMNI_JP_VENDOR_STM32F2:      return "STM32F2xx (Cortex-M3)";
    case OMNI_JP_VENDOR_STM32F3:      return "STM32F3xx (Cortex-M4)";
    case OMNI_JP_VENDOR_STM32F7:      return "STM32F7xx (Cortex-M7)";
    case OMNI_JP_VENDOR_STM32G0:      return "STM32G0xx (Cortex-M0+)";
    case OMNI_JP_VENDOR_STM32G4:      return "STM32G4xx (Cortex-M4)";
    case OMNI_JP_VENDOR_STM32L0:      return "STM32L0xx (Cortex-M0+)";
    case OMNI_JP_VENDOR_STM32L1:      return "STM32L1xx (Cortex-M3)";
    case OMNI_JP_VENDOR_STM32L4:      return "STM32L4xx (Cortex-M4)";
    case OMNI_JP_VENDOR_STM32H7:      return "STM32H7xx (Cortex-M7)";
    case OMNI_JP_VENDOR_STM32L5:      return "STM32L5xx (Cortex-M33)";
    case OMNI_JP_VENDOR_STM32U5:      return "STM32U5xx (Cortex-M33)";
    case OMNI_JP_VENDOR_STM32H5:      return "STM32H5xx (Cortex-M33)";
    case OMNI_JP_VENDOR_STM32WB:      return "STM32WBxx (Cortex-M4)";
    case OMNI_JP_VENDOR_STM32WL:      return "STM32WLxx (Cortex-M4)";
    case OMNI_JP_VENDOR_STM32C0:      return "STM32C0xx (Cortex-M0+)";
    case OMNI_JP_VENDOR_STM32U0:      return "STM32U0xx (Cortex-M0+)";
    case OMNI_JP_VENDOR_STM32WBA:     return "STM32WBAxx (Cortex-M33)";
    default:                          return "Unknown";
    }
}

const char *omni_jp_iface_name(uint8_t iface)
{
    if (iface == OMNI_JP_IFACE_JTAG) return "JTAG";
    if (iface == OMNI_JP_IFACE_AUTO) return "AUTO";
    return "SWD";
}

const char *omni_jp_state_name(uint8_t state)
{
    switch (state) {
    case OMNI_JP_STATE_IDLE:        return "IDLE";
    case OMNI_JP_STATE_PROBING:     return "PROBING";
    case OMNI_JP_STATE_ERASING:     return "ERASING";
    case OMNI_JP_STATE_PROGRAMMING: return "PROGRAMMING";
    case OMNI_JP_STATE_VERIFYING:   return "VERIFYING";
    case OMNI_JP_STATE_DONE:        return "DONE";
    case OMNI_JP_STATE_ERROR:       return "ERROR";
    case OMNI_JP_STATE_ABORTED:     return "ABORTED";
    default:                        return "UNKNOWN";
    }
}

/* ============================================================================
 * Multi-Format Firmware Loader (Intel HEX, S-Record, ELF32, Raw BIN)
 * ============================================================================ */

typedef struct {
    uint32_t addr;
    uint8_t *buf;
    uint32_t len;
    uint32_t cap;
} tmp_seg_t;

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int parse_hex_byte(const char *s)
{
    int hi = hex_nibble(s[0]);
    int lo = hex_nibble(s[1]);
    if (hi < 0 || lo < 0) return -1;
    return (hi << 4) | lo;
}

static bool tmp_seg_append(tmp_seg_t *segs, size_t *n_segs, size_t max_segs,
                           uint32_t addr, const uint8_t *data, uint32_t len)
{
    if (len == 0U) return true;
    /* Coalesce onto last segment if contiguous (or tiny <= 16 B alignment gap filled with 0xFF) */
    if (*n_segs > 0) {
        tmp_seg_t *last = &segs[*n_segs - 1];
        uint32_t end_addr = last->addr + last->len;
        if (addr >= end_addr && (addr - end_addr) <= 16U) {
            uint32_t gap = addr - end_addr;
            uint32_t need = last->len + gap + len;
            if (need > last->cap) {
                uint32_t ncap = last->cap ? last->cap * 2U : 4096U;
                while (ncap < need) ncap *= 2U;
                uint8_t *nb = (uint8_t *)realloc(last->buf, ncap);
                if (!nb) return false;
                last->buf = nb;
                last->cap = ncap;
            }
            if (gap > 0U) memset(last->buf + last->len, 0xFF, gap);
            memcpy(last->buf + last->len + gap, data, len);
            last->len = need;
            return true;
        }
    }
    if (*n_segs >= max_segs) return false;
    tmp_seg_t *s = &segs[*n_segs];
    uint32_t cap = (len < 4096U) ? 4096U : len;
    s->buf = (uint8_t *)malloc(cap);
    if (!s->buf) return false;
    memcpy(s->buf, data, len);
    s->addr = addr;
    s->len  = len;
    s->cap  = cap;
    (*n_segs)++;
    return true;
}

static void assign_default_seg_name(char out[OMNI_VAULT_SEG_NAME_LEN], size_t idx, uint32_t addr, size_t total)
{
    if (total == 1U) {
        snprintf(out, OMNI_VAULT_SEG_NAME_LEN, "MAIN");
    } else if (addr == 0x08000000UL || addr == 0x00000000UL) {
        snprintf(out, OMNI_VAULT_SEG_NAME_LEN, "BOOT");
    } else if (addr >= 0x0800C000UL && addr < 0x081E0000UL && idx == 1U) {
        snprintf(out, OMNI_VAULT_SEG_NAME_LEN, "APP");
    } else if (addr >= 0x1FFF0000UL && addr <= 0x1FFFFFFFUL) {
        snprintf(out, OMNI_VAULT_SEG_NAME_LEN, "OPT");
    } else if (addr >= 0x20000000UL && addr < 0x20100000UL) {
        snprintf(out, OMNI_VAULT_SEG_NAME_LEN, "SRAM");
    } else {
        snprintf(out, OMNI_VAULT_SEG_NAME_LEN, "SEG%u", (unsigned)idx);
    }
}

static bool finalize_tmp_segs(tmp_seg_t *segs, size_t n_segs, const char *fmt_name,
                              omni_fw_image_t *out_img)
{
    if (n_segs == 0 || n_segs > OMNI_VAULT_MAX_SEGS) return false;
    uint32_t total = 0U;
    for (size_t i = 0; i < n_segs; i++) {
        if (segs[i].len > OMNI_VAULT_DATA_SIZE - total) return false;
        total += segs[i].len;
    }
    if (total == 0U) return false;

    uint8_t *flat = (uint8_t *)malloc(total);
    if (!flat) return false;

    memset(out_img, 0, sizeof(*out_img));
    out_img->data = flat;
    out_img->total_size = total;
    out_img->num_segments = (uint8_t)n_segs;
    out_img->target_base_addr = segs[0].addr;
    snprintf(out_img->format_name, sizeof(out_img->format_name), "%s", fmt_name);

    uint32_t off = 0U;
    for (size_t i = 0; i < n_segs; i++) {
        memcpy(flat + off, segs[i].buf, segs[i].len);
        out_img->segs[i].target_addr = segs[i].addr;
        out_img->segs[i].data_offset = off;
        out_img->segs[i].length      = segs[i].len;
        out_img->segs[i].crc32       = omni_crc32_ieee(segs[i].buf, segs[i].len);
        assign_default_seg_name(out_img->segs[i].name, i, segs[i].addr, n_segs);
        off += segs[i].len;
    }
    out_img->crc32 = omni_crc32_ieee(flat, total);
    return true;
}

static void free_tmp_segs(tmp_seg_t *segs, size_t n_segs)
{
    for (size_t i = 0; i < n_segs; i++) free(segs[i].buf);
}

static bool parse_ihex(const uint8_t *raw, size_t raw_len, omni_fw_image_t *out_img,
                       char *err, size_t err_cap)
{
    tmp_seg_t segs[OMNI_VAULT_MAX_SEGS];
    memset(segs, 0, sizeof(segs));
    size_t n_segs = 0;
    uint32_t upper_addr = 0U;
    size_t pos = 0;
    uint32_t line_no = 0;

    while (pos < raw_len) {
        while (pos < raw_len && (raw[pos] == '\r' || raw[pos] == '\n' || raw[pos] == ' ' || raw[pos] == '\t'))
            pos++;
        if (pos >= raw_len) break;
        line_no++;
        if (raw[pos] != ':') {
            if (err) snprintf(err, err_cap, "IHEX line %u missing ':'", line_no);
            free_tmp_segs(segs, n_segs);
            return false;
        }
        pos++;
        size_t start = pos;
        while (pos < raw_len && raw[pos] != '\r' && raw[pos] != '\n') pos++;
        size_t llen = pos - start;
        if (llen < 10U || (llen & 1U) != 0U) {
            if (err) snprintf(err, err_cap, "IHEX line %u malformed length", line_no);
            free_tmp_segs(segs, n_segs);
            return false;
        }

        const char *ls = (const char *)(raw + start);
        int byte_cnt = parse_hex_byte(ls + 0);
        int addr_hi  = parse_hex_byte(ls + 2);
        int addr_lo  = parse_hex_byte(ls + 4);
        int rec_type = parse_hex_byte(ls + 6);
        if (byte_cnt < 0 || addr_hi < 0 || addr_lo < 0 || rec_type < 0 ||
            (size_t)(10 + byte_cnt * 2) > llen) {
            if (err) snprintf(err, err_cap, "IHEX line %u invalid hex digits", line_no);
            free_tmp_segs(segs, n_segs);
            return false;
        }

        uint8_t sum = (uint8_t)(byte_cnt + addr_hi + addr_lo + rec_type);
        uint8_t rec_data[256];
        for (int i = 0; i < byte_cnt; i++) {
            int b = parse_hex_byte(ls + 8 + i * 2);
            if (b < 0) { free_tmp_segs(segs, n_segs); return false; }
            rec_data[i] = (uint8_t)b;
            sum = (uint8_t)(sum + b);
        }
        int csum = parse_hex_byte(ls + 8 + byte_cnt * 2);
        if (csum < 0 || (uint8_t)(sum + csum) != 0U) {
            if (err) snprintf(err, err_cap, "IHEX line %u checksum mismatch", line_no);
            free_tmp_segs(segs, n_segs);
            return false;
        }

        uint32_t addr16 = ((uint32_t)addr_hi << 8) | (uint32_t)addr_lo;
        if (rec_type == 0x00) {
            if (!tmp_seg_append(segs, &n_segs, OMNI_VAULT_MAX_SEGS, upper_addr + addr16, rec_data, (uint32_t)byte_cnt)) {
                if (err) snprintf(err, err_cap, "IHEX exceeds max %u segments or OOM", OMNI_VAULT_MAX_SEGS);
                free_tmp_segs(segs, n_segs);
                return false;
            }
        } else if (rec_type == 0x01) {
            break;
        } else if (rec_type == 0x02 && byte_cnt >= 2) {
            upper_addr = (((uint32_t)rec_data[0] << 8) | rec_data[1]) << 4;
        } else if (rec_type == 0x04 && byte_cnt >= 2) {
            upper_addr = (((uint32_t)rec_data[0] << 8) | rec_data[1]) << 16;
        }
    }

    bool ok = finalize_tmp_segs(segs, n_segs, "IHEX", out_img);
    free_tmp_segs(segs, n_segs);
    if (!ok && err) snprintf(err, err_cap, "IHEX contained no valid data records");
    return ok;
}

static bool parse_srec(const uint8_t *raw, size_t raw_len, omni_fw_image_t *out_img,
                       char *err, size_t err_cap)
{
    tmp_seg_t segs[OMNI_VAULT_MAX_SEGS];
    memset(segs, 0, sizeof(segs));
    size_t n_segs = 0;
    size_t pos = 0;

    while (pos < raw_len) {
        while (pos < raw_len && (raw[pos] == '\r' || raw[pos] == '\n' || raw[pos] == ' ' || raw[pos] == '\t'))
            pos++;
        if (pos >= raw_len) break;
        if (raw[pos] != 'S' || pos + 4 >= raw_len) {
            free_tmp_segs(segs, n_segs);
            if (err) snprintf(err, err_cap, "Invalid SREC record");
            return false;
        }
        char stype = (char)raw[pos + 1];
        size_t start = pos;
        while (pos < raw_len && raw[pos] != '\r' && raw[pos] != '\n') pos++;
        size_t llen = pos - start;
        const char *ls = (const char *)(raw + start);
        int cnt = parse_hex_byte(ls + 2);
        if (cnt < 3 || (size_t)(4 + cnt * 2) > llen) {
            free_tmp_segs(segs, n_segs);
            return false;
        }
        int addr_bytes = (stype == '1') ? 2 : (stype == '2') ? 3 : (stype == '3') ? 4 : 0;
        if (addr_bytes > 0 && cnt > addr_bytes + 1) {
            uint32_t addr = 0;
            for (int i = 0; i < addr_bytes; i++) {
                int b = parse_hex_byte(ls + 4 + i * 2);
                if (b < 0) { free_tmp_segs(segs, n_segs); return false; }
                addr = (addr << 8) | (uint32_t)b;
            }
            int dlen = cnt - addr_bytes - 1;
            uint8_t dbuf[256];
            for (int i = 0; i < dlen; i++) {
                int b = parse_hex_byte(ls + 4 + (addr_bytes + i) * 2);
                if (b < 0) { free_tmp_segs(segs, n_segs); return false; }
                dbuf[i] = (uint8_t)b;
            }
            if (!tmp_seg_append(segs, &n_segs, OMNI_VAULT_MAX_SEGS, addr, dbuf, (uint32_t)dlen)) {
                free_tmp_segs(segs, n_segs);
                return false;
            }
        }
    }

    bool ok = finalize_tmp_segs(segs, n_segs, "SREC", out_img);
    free_tmp_segs(segs, n_segs);
    if (!ok && err) snprintf(err, err_cap, "SREC contained no data");
    return ok;
}

static uint16_t rd_u16_le(const uint8_t *p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool parse_elf32(const uint8_t *raw, size_t raw_len, omni_fw_image_t *out_img,
                        char *err, size_t err_cap)
{
    if (raw_len < 52U || raw[4] != 1U || raw[5] != 1U) { /* 32-bit little-endian ELF */
        if (err) snprintf(err, err_cap, "Only 32-bit little-endian ELF supported");
        return false;
    }
    uint32_t phoff     = rd_u32_le(raw + 28);
    uint16_t phentsize = rd_u16_le(raw + 42);
    uint16_t phnum     = rd_u16_le(raw + 44);
    if (phentsize < 32U || phnum == 0U || (size_t)phoff + (size_t)phentsize * phnum > raw_len) {
        if (err) snprintf(err, err_cap, "Invalid ELF32 program header table");
        return false;
    }

    tmp_seg_t segs[OMNI_VAULT_MAX_SEGS];
    memset(segs, 0, sizeof(segs));
    size_t n_segs = 0;

    for (uint16_t i = 0; i < phnum; i++) {
        const uint8_t *ph = raw + phoff + (size_t)i * phentsize;
        uint32_t p_type   = rd_u32_le(ph + 0);
        uint32_t p_offset = rd_u32_le(ph + 4);
        uint32_t p_vaddr  = rd_u32_le(ph + 8);
        uint32_t p_paddr  = rd_u32_le(ph + 12);
        uint32_t p_filesz = rd_u32_le(ph + 16);
        if (p_type != 1U /* PT_LOAD */ || p_filesz == 0U) continue;
        if ((size_t)p_offset + (size_t)p_filesz > raw_len) continue;
        uint32_t load_addr = (p_paddr != 0U) ? p_paddr : p_vaddr;
        if (!tmp_seg_append(segs, &n_segs, OMNI_VAULT_MAX_SEGS, load_addr, raw + p_offset, p_filesz)) {
            free_tmp_segs(segs, n_segs);
            if (err) snprintf(err, err_cap, "ELF32 exceeds max %u loadable segments", OMNI_VAULT_MAX_SEGS);
            return false;
        }
    }

    bool ok = finalize_tmp_segs(segs, n_segs, "ELF32", out_img);
    free_tmp_segs(segs, n_segs);
    if (!ok && err) snprintf(err, err_cap, "ELF32 contained no PT_LOAD segments");
    return ok;
}

omni_status_t omni_fw_image_load_file(const char *path,
                                      uint32_t default_base_addr,
                                      omni_fw_image_t *out_img,
                                      char *err_buf, size_t err_cap)
{
    if (!path || !out_img) return OMNI_ERR_INVALID_ARG;
    memset(out_img, 0, sizeof(*out_img));
    if (err_buf && err_cap > 0) err_buf[0] = '\0';

    FILE *fp = fopen(path, "rb");
    if (!fp) {
        if (err_buf) snprintf(err_buf, err_cap, "Cannot open '%s'", path);
        return OMNI_ERR_IO;
    }
    fseek(fp, 0, SEEK_END);
    long fsz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (fsz <= 0 || fsz > 32 * 1024 * 1024) {
        fclose(fp);
        if (err_buf) snprintf(err_buf, err_cap, "Invalid file size (%ld bytes)", fsz);
        return OMNI_ERR_INVALID_ARG;
    }
    uint8_t *raw = (uint8_t *)malloc((size_t)fsz);
    if (!raw) {
        fclose(fp);
        return OMNI_ERR_IO;
    }
    if (fread(raw, 1, (size_t)fsz, fp) != (size_t)fsz) {
        free(raw);
        fclose(fp);
        return OMNI_ERR_IO;
    }
    fclose(fp);

    /* Auto-detect format by magic / header */
    bool ok = false;
    if (fsz >= 4 && raw[0] == 0x7F && raw[1] == 'E' && raw[2] == 'L' && raw[3] == 'F') {
        ok = parse_elf32(raw, (size_t)fsz, out_img, err_buf, err_cap);
    } else if (raw[0] == ':') {
        ok = parse_ihex(raw, (size_t)fsz, out_img, err_buf, err_cap);
    } else if (fsz >= 4 && raw[0] == 'S' && (raw[1] >= '0' && raw[1] <= '9')) {
        ok = parse_srec(raw, (size_t)fsz, out_img, err_buf, err_cap);
    } else {
        /* Raw binary */
        if ((uint32_t)fsz > OMNI_VAULT_DATA_SIZE) {
            if (err_buf) snprintf(err_buf, err_cap, "Binary exceeds 12.75 MB Vault capacity");
            ok = false;
        } else {
            out_img->data = raw;
            raw = NULL; /* Ownership transferred */
            out_img->total_size = (uint32_t)fsz;
            out_img->num_segments = 1U;
            out_img->target_base_addr = default_base_addr;
            out_img->crc32 = omni_crc32_ieee(out_img->data, out_img->total_size);
            out_img->segs[0].target_addr = default_base_addr;
            out_img->segs[0].data_offset = 0U;
            out_img->segs[0].length      = out_img->total_size;
            out_img->segs[0].crc32       = out_img->crc32;
            snprintf(out_img->segs[0].name, OMNI_VAULT_SEG_NAME_LEN, "MAIN");
            snprintf(out_img->format_name, sizeof(out_img->format_name), "BIN");
            ok = true;
        }
    }

    free(raw);
    return ok ? OMNI_OK : OMNI_ERR_PROTOCOL;
}

void omni_fw_image_free(omni_fw_image_t *img)
{
    if (!img) return;
    free(img->data);
    memset(img, 0, sizeof(*img));
}

/* ============================================================================
 * W25Q128 SPI3 Flash Vault Client API
 * ============================================================================ */

static omni_status_t vault_rpc(omni_device_t *dev,
                               const omni_wire_vault_t *req, uint16_t req_data_len,
                               omni_wire_vault_t *resp, uint32_t timeout_ms)
{
    uint16_t resp_len = 0;
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_FLASH_VAULT,
                                            req, VAULT_HDR_SZ + req_data_len,
                                            OMNI_CMD_FLASH_VAULT,
                                            resp, sizeof(*resp), &resp_len,
                                            timeout_ms);
    if (st != OMNI_OK) return st;
    if (resp_len < VAULT_HDR_SZ) return OMNI_ERR_PROTOCOL;
    return map_fw_status(resp->status);
}

omni_status_t omni_vault_get_info(omni_device_t *dev, omni_vault_info_t *out_info)
{
    if (!dev || !out_info) return OMNI_ERR_INVALID_ARG;
    omni_wire_vault_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op = VOP_INFO;
    omni_status_t st = vault_rpc(dev, &req, 0, &resp, 4000U);
    out_info->jedec_id         = resp.offset;
    out_info->pool_used_bytes  = resp.param1;
    out_info->pool_free_bytes  = resp.param2;
    out_info->pool_total_bytes = resp.param3;
    out_info->slot_mask        = resp.flags;
    out_info->slot_count       = (uint8_t)resp.chunk_crc16;
    out_info->default_slot     = resp.slot_index;
    return st;
}

omni_status_t omni_vault_get_slot(omni_device_t *dev, uint8_t slot_index, omni_vault_entry_t *out_entry)
{
    if (!dev || !out_entry || slot_index >= OMNI_VAULT_MAX_SLOTS) return OMNI_ERR_INVALID_ARG;
    omni_wire_vault_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op = VOP_GET_SLOT;
    req.slot_index = slot_index;
    omni_status_t st = vault_rpc(dev, &req, 0, &resp, 3000U);
    if (st != OMNI_OK) return st;
    if (resp.data_len < sizeof(omni_vault_entry_t)) return OMNI_ERR_PROTOCOL;
    memcpy(out_entry, resp.data, sizeof(*out_entry));
    return OMNI_OK;
}

omni_status_t omni_vault_find_tag(omni_device_t *dev, const char *tag, omni_vault_entry_t *out_entry)
{
    if (!dev || !tag || !tag[0] || !out_entry) return OMNI_ERR_INVALID_ARG;
    omni_wire_vault_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op = VOP_GET_SLOT;
    req.slot_index = 0xFFU;
    size_t tlen = strlen(tag);
    if (tlen >= OMNI_VAULT_TAG_LEN) tlen = OMNI_VAULT_TAG_LEN - 1U;
    memcpy(req.data, tag, tlen + 1U);
    req.data_len = (uint16_t)(tlen + 1U);
    omni_status_t st = vault_rpc(dev, &req, req.data_len, &resp, 3000U);
    if (st != OMNI_OK) return st;
    if (resp.data_len < sizeof(omni_vault_entry_t)) return OMNI_ERR_PROTOCOL;
    memcpy(out_entry, resp.data, sizeof(*out_entry));
    return OMNI_OK;
}

omni_status_t omni_vault_list(omni_device_t *dev,
                              omni_vault_entry_t *out_entries, size_t max_entries,
                              size_t *out_count)
{
    if (!dev || !out_entries || !out_count) return OMNI_ERR_INVALID_ARG;
    *out_count = 0;
    omni_vault_info_t info;
    omni_status_t st = omni_vault_get_info(dev, &info);
    if (st != OMNI_OK) return st;

    size_t n = 0;
    for (uint8_t i = 0; i < OMNI_VAULT_MAX_SLOTS && n < max_entries; i++) {
        if ((info.slot_mask & (1U << i)) == 0U) continue;
        if (omni_vault_get_slot(dev, i, &out_entries[n]) == OMNI_OK) {
            n++;
        }
    }
    *out_count = n;
    return OMNI_OK;
}

omni_status_t omni_vault_upload(omni_device_t *dev,
                                const omni_vault_entry_t *meta,
                                const uint8_t *payload, uint32_t payload_len,
                                omni_progress_cb_t progress_cb, void *user_data,
                                omni_vault_entry_t *out_committed)
{
    if (!dev || !meta || !payload || payload_len == 0U) return OMNI_ERR_INVALID_ARG;

    omni_vault_entry_t m = *meta;
    m.total_size = payload_len;
    m.crc32      = omni_crc32_ieee(payload, payload_len);

    /* 1. BEGIN_WRITE: allocate slot & contiguous 64 KB blocks */
    omni_wire_vault_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op       = VOP_BEGIN_WRITE;
    req.data_len = (uint16_t)sizeof(m);
    memcpy(req.data, &m, sizeof(m));

    omni_status_t st = vault_rpc(dev, &req, req.data_len, &resp, 8000U);
    if (st != OMNI_OK) return st;
    uint8_t slot = resp.slot_index;

    /* 2. Stream 1024-byte chunks with CRC16 check & automatic retry */
    uint32_t off = 0U;
    while (off < payload_len) {
        uint16_t chunk = (uint16_t)((payload_len - off > OMNI_VAULT_CHUNK_MAX)
                                    ? OMNI_VAULT_CHUNK_MAX : (payload_len - off));
        memset(&req, 0, sizeof(req));
        req.op          = VOP_WRITE_CHUNK;
        req.slot_index  = slot;
        req.offset      = off;
        req.data_len    = chunk;
        req.chunk_crc16 = omni_zproto_crc16(payload + off, chunk);
        memcpy(req.data, payload + off, chunk);

        /* First touch of a 64 KB block triggers a ~150-400ms block erase on real W25Q128 */
        st = OMNI_ERR_TIMEOUT;
        for (int tries = 0; tries < 3; tries++) {
            memset(&resp, 0, sizeof(resp));
            st = vault_rpc(dev, &req, chunk, &resp, 8000U);
            if (st == OMNI_OK) break;
        }
        if (st != OMNI_OK) return st;

        off += chunk;
        if (progress_cb) progress_cb(off, payload_len, user_data);
    }

    /* 3. FINISH_WRITE: board verifies full IEEE CRC32 in W25Q128 & commits catalog sector */
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op         = VOP_FINISH_WRITE;
    req.slot_index = slot;
    req.param3     = m.crc32;

    uint32_t fin_timeout = 10000U + (payload_len / 200U);
    if (fin_timeout > 60000U) fin_timeout = 60000U;
    st = vault_rpc(dev, &req, 0, &resp, fin_timeout);
    if (st != OMNI_OK) return st;

    if (out_committed && resp.data_len >= sizeof(omni_vault_entry_t)) {
        memcpy(out_committed, resp.data, sizeof(*out_committed));
    }
    return OMNI_OK;
}

omni_status_t omni_vault_read(omni_device_t *dev,
                              uint8_t slot_or_0xff, uint32_t spi_addr,
                              uint32_t offset, uint8_t *out_buf, uint32_t length,
                              omni_progress_cb_t progress_cb, void *user_data)
{
    if (!dev || !out_buf || length == 0U) return OMNI_ERR_INVALID_ARG;
    uint32_t done = 0U;
    while (done < length) {
        uint16_t want = (uint16_t)((length - done > OMNI_VAULT_CHUNK_MAX)
                                   ? OMNI_VAULT_CHUNK_MAX : (length - done));
        omni_wire_vault_t req, resp;
        memset(&req, 0, sizeof(req));
        memset(&resp, 0, sizeof(resp));
        req.op         = VOP_READ_CHUNK;
        req.slot_index = slot_or_0xff;
        req.offset     = offset + done;
        req.param1     = spi_addr;
        req.param2     = want;
        omni_status_t st = vault_rpc(dev, &req, 0, &resp, 5000U);
        if (st != OMNI_OK) return st;
        if (resp.data_len == 0U) break;
        uint16_t copy_n = (resp.data_len <= want) ? resp.data_len : want;
        memcpy(out_buf + done, resp.data, copy_n);
        done += copy_n;
        if (progress_cb) progress_cb(done, length, user_data);
    }
    return OMNI_OK;
}

omni_status_t omni_vault_verify(omni_device_t *dev, uint8_t slot_index, uint32_t *out_crc32)
{
    if (!dev || slot_index >= OMNI_VAULT_MAX_SLOTS) return OMNI_ERR_INVALID_ARG;
    omni_wire_vault_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op = VOP_VERIFY;
    req.slot_index = slot_index;
    omni_status_t st = vault_rpc(dev, &req, 0, &resp, 20000U);
    if (out_crc32) *out_crc32 = resp.param3;
    return st;
}

omni_status_t omni_vault_delete(omni_device_t *dev, uint8_t slot_index)
{
    if (!dev || slot_index >= OMNI_VAULT_MAX_SLOTS) return OMNI_ERR_INVALID_ARG;
    omni_wire_vault_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op = VOP_DELETE;
    req.slot_index = slot_index;
    return vault_rpc(dev, &req, 0, &resp, 5000U);
}

omni_status_t omni_vault_set_default(omni_device_t *dev, uint8_t slot_index)
{
    if (!dev || slot_index >= OMNI_VAULT_MAX_SLOTS) return OMNI_ERR_INVALID_ARG;
    omni_wire_vault_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op = VOP_SET_DEFAULT;
    req.slot_index = slot_index;
    return vault_rpc(dev, &req, 0, &resp, 5000U);
}

omni_status_t omni_vault_format(omni_device_t *dev)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    omni_wire_vault_t req, resp;
    memset(&req, 0, sizeof(req));
    memset(&resp, 0, sizeof(resp));
    req.op = VOP_FORMAT;
    req.param1 = OMNI_VAULT_FORMAT_MAGIC;
    return vault_rpc(dev, &req, 0, &resp, 10000U);
}

/* ============================================================================
 * In-Firmware JTAG / SWD Programmer Client API
 * ============================================================================ */

static omni_status_t jtag_prog_rpc(omni_device_t *dev,
                                   const omni_wire_jtag_prog_t *req,
                                   omni_wire_jtag_prog_t *resp,
                                   uint32_t timeout_ms)
{
    uint16_t resp_len = 0;
    omni_wire_jtag_prog_t tmp;
    omni_wire_jtag_prog_t *dst = resp ? resp : &tmp;
    memset(dst, 0, sizeof(*dst));
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_JTAG_PROG,
                                            req, JTAG_PROG_HDR_SZ + req->data_len,
                                            OMNI_CMD_JTAG_PROG,
                                            dst, sizeof(*dst), &resp_len,
                                            timeout_ms);
    if (st != OMNI_OK) return st;
    if (resp_len < JTAG_PROG_HDR_SZ) return OMNI_ERR_PROTOCOL;
    return map_fw_status(dst->status);
}

omni_status_t omni_jtag_prog_probe(omni_device_t *dev,
                                   omni_jp_iface_t iface,
                                   omni_jp_vendor_t vendor_hint,
                                   uint32_t freq_hz,
                                   uint8_t flags,
                                   omni_wire_jtag_prog_t *out_probe)
{
    if (!dev || !out_probe) return OMNI_ERR_INVALID_ARG;
    omni_wire_jtag_prog_t req;
    memset(&req, 0, sizeof(req));
    req.op        = JOP_PROBE;
    req.iface     = (uint8_t)iface;
    req.vendor_id = (uint8_t)vendor_hint;
    req.freq_hz   = freq_hz ? freq_hz : OMNI_JP_DEFAULT_FREQ_HZ;
    req.flags     = flags;
    return jtag_prog_rpc(dev, &req, out_probe, 6000U);
}

omni_status_t omni_jtag_prog_tag(omni_device_t *dev,
                                 const char *tag, uint8_t slot_index,
                                 omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                 uint32_t freq_hz, uint8_t seg_mask, uint8_t flags,
                                 omni_wire_jtag_prog_t *out_result)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    omni_wire_jtag_prog_t req;
    memset(&req, 0, sizeof(req));
    req.op         = JOP_PROGRAM_TAG;
    req.iface      = (uint8_t)iface;
    req.vendor_id  = (uint8_t)vendor_id;
    req.slot_index = slot_index;
    req.seg_mask   = seg_mask ? seg_mask : 0xFFU;
    req.flags      = flags;
    req.freq_hz    = freq_hz ? freq_hz : OMNI_JP_DEFAULT_FREQ_HZ;
    if (tag && tag[0]) snprintf(req.tag, sizeof(req.tag), "%s", tag);
    uint32_t to_ms = (flags & OMNI_JP_FLAG_ASYNC) ? 5000U : 60000U;
    return jtag_prog_rpc(dev, &req, out_result, to_ms);
}

omni_status_t omni_jtag_prog_spi_addr(omni_device_t *dev,
                                      uint32_t spi_addr, uint32_t length, uint32_t target_addr,
                                      omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                      uint32_t freq_hz, uint8_t flags,
                                      omni_wire_jtag_prog_t *out_result)
{
    if (!dev || length == 0U) return OMNI_ERR_INVALID_ARG;
    omni_wire_jtag_prog_t req;
    memset(&req, 0, sizeof(req));
    req.op          = JOP_PROGRAM_ADDR;
    req.iface       = (uint8_t)iface;
    req.vendor_id   = (uint8_t)vendor_id;
    req.slot_index  = 0xFFU;
    req.flags       = flags;
    req.freq_hz     = freq_hz ? freq_hz : OMNI_JP_DEFAULT_FREQ_HZ;
    req.spi_addr    = spi_addr;
    req.target_addr = target_addr;
    req.length      = length;
    uint32_t to_ms = (flags & OMNI_JP_FLAG_ASYNC) ? 5000U : 60000U;
    return jtag_prog_rpc(dev, &req, out_result, to_ms);
}

omni_status_t omni_jtag_prog_verify_tag(omni_device_t *dev,
                                        const char *tag, uint8_t slot_index,
                                        omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                        uint32_t freq_hz, uint8_t seg_mask, uint8_t flags,
                                        omni_wire_jtag_prog_t *out_result)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    omni_wire_jtag_prog_t req;
    memset(&req, 0, sizeof(req));
    req.op         = JOP_VERIFY_TAG;
    req.iface      = (uint8_t)iface;
    req.vendor_id  = (uint8_t)vendor_id;
    req.slot_index = slot_index;
    req.seg_mask   = seg_mask ? seg_mask : 0xFFU;
    req.flags      = flags;
    req.freq_hz    = freq_hz ? freq_hz : OMNI_JP_DEFAULT_FREQ_HZ;
    if (tag && tag[0]) snprintf(req.tag, sizeof(req.tag), "%s", tag);
    uint32_t to_ms = (flags & OMNI_JP_FLAG_ASYNC) ? 5000U : 60000U;
    return jtag_prog_rpc(dev, &req, out_result, to_ms);
}

omni_status_t omni_jtag_prog_erase(omni_device_t *dev,
                                   omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                   uint32_t freq_hz, uint32_t target_addr, uint32_t length,
                                   uint8_t flags)
{
    if (!dev || length == 0U) return OMNI_ERR_INVALID_ARG;
    omni_wire_jtag_prog_t req;
    memset(&req, 0, sizeof(req));
    req.op          = JOP_ERASE;
    req.iface       = (uint8_t)iface;
    req.vendor_id   = (uint8_t)vendor_id;
    req.freq_hz     = freq_hz ? freq_hz : OMNI_JP_DEFAULT_FREQ_HZ;
    req.target_addr = target_addr;
    req.length      = length;
    req.flags       = flags;
    return jtag_prog_rpc(dev, &req, NULL, 30000U);
}

omni_status_t omni_jtag_prog_reset(omni_device_t *dev,
                                   omni_jp_iface_t iface, uint32_t freq_hz, uint8_t flags)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    omni_wire_jtag_prog_t req;
    memset(&req, 0, sizeof(req));
    req.op      = JOP_RESET;
    req.iface   = (uint8_t)iface;
    req.freq_hz = freq_hz ? freq_hz : OMNI_JP_DEFAULT_FREQ_HZ;
    req.flags   = flags;
    return jtag_prog_rpc(dev, &req, NULL, 5000U);
}

omni_status_t omni_jtag_prog_read_mem(omni_device_t *dev,
                                      omni_jp_iface_t iface, omni_jp_vendor_t vendor_id,
                                      uint32_t freq_hz, uint32_t target_addr,
                                      uint8_t *out_buf, uint16_t length, uint8_t flags)
{
    if (!dev || !out_buf || length == 0U || length > 256U) return OMNI_ERR_INVALID_ARG;
    omni_wire_jtag_prog_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op          = JOP_READ_MEM;
    req.iface       = (uint8_t)iface;
    req.vendor_id   = (uint8_t)vendor_id;
    req.freq_hz     = freq_hz ? freq_hz : OMNI_JP_DEFAULT_FREQ_HZ;
    req.target_addr = target_addr;
    req.length      = length;
    req.flags       = flags;
    omni_status_t st = jtag_prog_rpc(dev, &req, &resp, 6000U);
    if (st != OMNI_OK) return st;
    uint16_t cpy = (resp.data_len < length) ? resp.data_len : length;
    memcpy(out_buf, resp.data, cpy);
    return OMNI_OK;
}

omni_status_t omni_jtag_prog_status(omni_device_t *dev, omni_wire_jtag_prog_t *out_status)
{
    if (!dev || !out_status) return OMNI_ERR_INVALID_ARG;
    omni_wire_jtag_prog_t req;
    memset(&req, 0, sizeof(req));
    req.op = JOP_STATUS;

    uint16_t resp_len = 0;
    memset(out_status, 0, sizeof(*out_status));
    omni_status_t st = omni_zproto_transact(dev, OMNI_CMD_JTAG_PROG,
                                            &req, JTAG_PROG_HDR_SZ,
                                            OMNI_CMD_JTAG_PROG,
                                            out_status, sizeof(*out_status), &resp_len,
                                            3000U);
    if (st != OMNI_OK) return st;
    if (resp_len < JTAG_PROG_HDR_SZ) return OMNI_ERR_PROTOCOL;
    return OMNI_OK;
}

omni_status_t omni_jtag_prog_abort(omni_device_t *dev)
{
    if (!dev) return OMNI_ERR_INVALID_ARG;
    omni_wire_jtag_prog_t req;
    memset(&req, 0, sizeof(req));
    req.op = JOP_ABORT;
    return jtag_prog_rpc(dev, &req, NULL, 3000U);
}
