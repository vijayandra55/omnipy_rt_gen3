#include "sjtag.h"
#include "jtag_prog.h"
#include "jlayer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Wire Frame Layout (byte-for-byte match with firmware/app/wenp_sjtag.h)
 * ============================================================================ */
enum {
    SJ_OP_CONFIG        = 0,
    SJ_OP_GET_INFO      = 1,
    SJ_OP_DEINIT        = 2,
    SJ_OP_SET_PINS      = 3,
    SJ_OP_JTAG_SHIFT    = 4,
    SJ_OP_JTAG_SCAN     = 5,
    SJ_OP_SWD_SWITCH    = 6,
    SJ_OP_SWD_RAW       = 7,
    SJ_OP_DAP_BATCH     = 8,
    SJ_OP_BITBANG_BATCH = 9,
    SJ_OP_MEM_BURST     = 10,
    SJ_OP_REGS_READ     = 11,
    SJ_OP_SWD_BATCH     = 12
};

enum {
    SWD_RAW_TRANSFER    = 0,
    SWD_RAW_PHASE_A     = 1,
    SWD_RAW_PHASE_B_WR  = 2,
    SWD_RAW_PHASE_B_RD  = 3,
    SWD_RAW_WRITE_BYTES = 4,
    SWD_RAW_READ_BITS   = 5
};

OMNI_PACK_BEGIN
typedef struct OMNI_PACKED {
    uint8_t  op;
    uint8_t  flags;
    uint16_t data_len;
    int32_t  status;
    uint32_t param0;
    uint32_t param1;
    uint32_t param2;
    uint32_t param3;
    uint32_t actual_freq_hz;
    uint8_t  dma_used;
    uint8_t  last_ack;
    uint8_t  pin_levels;
    uint8_t  reserved0;
    uint32_t elapsed_us;
    uint8_t  reserved1[12];
    uint8_t  data[OMNI_SJTAG_MAX_DATA];
} sj_wire_msg_t;
OMNI_PACK_END

#define SJ_HDR_SIZE ((uint16_t)offsetof(sj_wire_msg_t, data))

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
_Static_assert(sizeof(omni_sjtag_config_t)       == 32,   "omni_sjtag_config_t wire size mismatch");
_Static_assert(sizeof(omni_sjtag_info_t)         == 64,   "omni_sjtag_info_t wire size mismatch");
_Static_assert(sizeof(omni_sjtag_dap_op_t)       == 12,   "omni_sjtag_dap_op_t wire size mismatch");
_Static_assert(sizeof(omni_sjtag_swd_batch_op_t) == 8,    "omni_sjtag_swd_batch_op_t wire size mismatch");
_Static_assert(sizeof(sj_wire_msg_t)             == 1200, "sj_wire_msg_t wire size mismatch");
#endif

/* Cortex-M CoreSight Debug & FPB Registers */
#define CM_CPUID            0xE000ED00UL
#define CM_AIRCR            0xE000ED0CUL
#define CM_DHCSR            0xE000EDF0UL
#define CM_DCRSR            0xE000EDF4UL
#define CM_DCRDR            0xE000EDF8UL
#define CM_DEMCR            0xE000EDFCUL
#define CM_FP_CTRL          0xE0002000UL
#define CM_FP_COMP(n)       (0xE0002008UL + ((uint32_t)(n) * 4U))

/* STM32 / nRF52 Identification & Flash Controller Registers */
#define STM32_DBGMCU_IDCODE 0xE0042000UL
#define STM32F4_FLASHSIZE   0x1FFF7A22UL
#define STM32F1_FLASHSIZE   0x1FFFF7E0UL
#define NRF52_FICR_PART     0x10000100UL
#define NRF52_FICR_FLASH    0x10000110UL
#define NRF52_FICR_RAM      0x1000010CUL

#define F4_FLASH_KEYR       0x40023C04UL
#define F4_FLASH_SR         0x40023C0CUL
#define F4_FLASH_CR         0x40023C10UL
#define F4_FLASH_SR_BSY     (1UL << 16)
#define F4_FLASH_SR_ERRS    0x000000F2UL
#define F4_FLASH_CR_PG      (1UL << 0)
#define F4_FLASH_CR_SER     (1UL << 1)
#define F4_FLASH_CR_PSIZE32 (2UL << 8)
#define F4_FLASH_CR_STRT    (1UL << 16)
#define F4_FLASH_CR_LOCK    (1UL << 31)

#define F1_FLASH_KEYR       0x40022004UL
#define F1_FLASH_SR         0x4002200CUL
#define F1_FLASH_CR         0x40022010UL
#define F1_FLASH_AR         0x40022014UL

#define NRF_NVMC_READY      0x4001E400UL
#define NRF_NVMC_CONFIG     0x4001E504UL
#define NRF_NVMC_ERASEPAGE  0x4001E508UL

static omni_status_t map_sj_status(int32_t fw_st)
{
    switch (fw_st) {
    case  0: return OMNI_OK;
    case -1: return OMNI_ERR_INVALID_ARG;
    case -2: return OMNI_ERR_NOT_CONNECTED;
    case -3: return OMNI_ERR_BUSY;
    case -4: return OMNI_ERR_NACK;
    case -5: return OMNI_ERR_HW;
    case -6: return OMNI_ERR_TIMEOUT;
    case -7: return OMNI_ERR_PROTOCOL;
    case -8: return OMNI_ERR_UNSUPPORTED;
    default: return OMNI_ERR_HW;
    }
}

static omni_status_t sj_rpc(omni_sjtag_t *sj, sj_wire_msg_t *req, sj_wire_msg_t *resp)
{
    if (!sj || !sj->dev || req->data_len > OMNI_SJTAG_MAX_DATA) return OMNI_ERR_INVALID_ARG;
    size_t tx_len = (size_t)SJ_HDR_SIZE + req->data_len;
    uint16_t rx_len = 0;
    memset(resp, 0, sizeof(*resp));
    omni_status_t st = omni_zproto_transact(sj->dev, OMNI_CMD_SJTAG,
                                            req, tx_len,
                                            OMNI_CMD_SJTAG,
                                            resp, sizeof(*resp), &rx_len, 0U);
    if (st != OMNI_OK) return st;
    if (rx_len < SJ_HDR_SIZE ||
        resp->data_len > OMNI_SJTAG_MAX_DATA ||
        ((size_t)SJ_HDR_SIZE + (size_t)resp->data_len) > (size_t)rx_len)
    {
        return OMNI_ERR_PROTOCOL;
    }
    sj->info.actual_freq_hz = resp->actual_freq_hz;
    sj->info.last_ack       = resp->last_ack;
    sj->info.pin_levels     = resp->pin_levels;
    return map_sj_status(resp->status);
}

/* ============================================================================
 * Default Config, Lifecycle & Remote Configuration
 * ============================================================================ */
omni_sjtag_config_t omni_sjtag_default_config(omni_sjtag_iface_t iface, uint32_t freq_hz)
{
    omni_sjtag_config_t c;
    memset(&c, 0, sizeof(c));
    c.freq_hz         = freq_hz ? freq_hz : OMNI_SJTAG_DEFAULT_FREQ_HZ;
    c.iface           = (uint8_t)iface;
    c.cpol            = 0U;
    c.cpha            = (iface == OMNI_SJTAG_IFACE_SWD) ? 0U : 1U;
    c.bit_order       = 0U;
    c.use_dma         = 1U;
    c.invert_mask     = 0U;
    c.flags           = OMNI_SJTAG_CFG_USE_SRST | OMNI_SJTAG_CFG_SRST_OD | OMNI_SJTAG_CFG_TDO_PULLUP;
    c.pin_tck         = 0U; /* WD0  / PE10 */
    c.pin_tms         = 1U; /* WD1  / PE9  */
    c.pin_tdi         = 2U; /* RED  / PE8  */
    c.pin_tdo         = 3U; /* GRN  / PE7  */
    c.pin_srst        = 4U; /* YEL  / PA3  */
    c.pin_trst        = OMNI_SJTAG_PIN_UNUSED;
    c.turnaround_clks = 1U;
    c.idle_clks       = 2U;
    c.wait_retries    = 255U;
    c.jtag_has_bs_tap = 0U;
    return c;
}

omni_status_t omni_sjtag_open(omni_sjtag_t *sj, omni_device_t *dev, const omni_sjtag_config_t *cfg)
{
    if (!sj || !dev) return OMNI_ERR_INVALID_ARG;
    memset(sj, 0, sizeof(*sj));
    sj->dev = dev;
    omni_sjtag_config_t c = cfg ? *cfg : omni_sjtag_default_config(OMNI_SJTAG_IFACE_SWD, OMNI_SJTAG_DEFAULT_FREQ_HZ);
    omni_status_t st = omni_sjtag_configure(sj, &c);
    if (st == OMNI_OK) sj->open = true;
    return st;
}

omni_status_t omni_sjtag_configure(omni_sjtag_t *sj, const omni_sjtag_config_t *cfg)
{
    if (!sj || !sj->dev || !cfg) return OMNI_ERR_INVALID_ARG;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op       = SJ_OP_CONFIG;
    req.data_len = (uint16_t)sizeof(*cfg);
    memcpy(req.data, cfg, sizeof(*cfg));
    omni_status_t st = sj_rpc(sj, &req, &resp);
    if (st == OMNI_OK && resp.data_len >= sizeof(omni_sjtag_info_t)) {
        memcpy(&sj->info, resp.data, sizeof(sj->info));
        sj->cfg = sj->info.cfg;
    }
    return st;
}

omni_status_t omni_sjtag_get_info(omni_sjtag_t *sj, omni_sjtag_info_t *out_info)
{
    if (!sj || !sj->dev) return OMNI_ERR_INVALID_ARG;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op = SJ_OP_GET_INFO;
    omni_status_t st = sj_rpc(sj, &req, &resp);
    if (st == OMNI_OK && resp.data_len >= sizeof(omni_sjtag_info_t)) {
        memcpy(&sj->info, resp.data, sizeof(sj->info));
        sj->cfg = sj->info.cfg;
        if (out_info) *out_info = sj->info;
    }
    return st;
}

omni_status_t omni_sjtag_close(omni_sjtag_t *sj)
{
    if (!sj || !sj->dev) return OMNI_ERR_INVALID_ARG;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op = SJ_OP_DEINIT;
    omni_status_t st = sj_rpc(sj, &req, &resp);
    sj->open = false;
    sj->target.attached = false;
    return st;
}

/* ============================================================================
 * Direct Pin / Reset Control & Low-Level Primitives
 * ============================================================================ */
omni_status_t omni_sjtag_set_pins(omni_sjtag_t *sj, uint32_t mask, uint32_t val,
                                  uint32_t pulse_ms, uint8_t *out_pins)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op     = SJ_OP_SET_PINS;
    req.param0 = mask;
    req.param1 = val;
    req.param2 = pulse_ms;
    omni_status_t st = sj_rpc(sj, &req, &resp);
    if (st == OMNI_OK && out_pins) *out_pins = resp.pin_levels;
    return st;
}

omni_status_t omni_sjtag_pulse_srst(omni_sjtag_t *sj, uint32_t hold_ms)
{
    return omni_sjtag_set_pins(sj, OMNI_SJTAG_PIN_BIT_SRST, 0U, hold_ms ? hold_ms : 20U, NULL);
}

omni_status_t omni_sjtag_jtag_scan(omni_sjtag_t *sj, bool send_swd_to_jtag,
                                   uint32_t *out_ids, size_t max_taps, size_t *out_count)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    if (out_count) *out_count = 0;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op     = SJ_OP_JTAG_SCAN;
    req.param0 = send_swd_to_jtag ? 1U : 0U;
    omni_status_t st = sj_rpc(sj, &req, &resp);
    if (st != OMNI_OK) return st;
    size_t n = resp.param0;
    if (n * 4U > resp.data_len) n = resp.data_len / 4U;
    if (out_ids && max_taps > 0) {
        size_t copy = (n < max_taps) ? n : max_taps;
        memcpy(out_ids, resp.data, copy * 4U);
    }
    if (out_count) *out_count = n;
    return OMNI_OK;
}

omni_status_t omni_sjtag_jtag_shift(omni_sjtag_t *sj, uint8_t mode, uint32_t num_bits,
                                    const uint8_t *tx, size_t tx_len, uint8_t *rx)
{
    if (!sj || !sj->open || num_bits == 0) return OMNI_ERR_INVALID_ARG;
    uint8_t mode_base = mode & 0x3FU;
    uint32_t max_bits = (mode_base == OMNI_SJTAG_SHIFT_RAW_TMS_TDI)
                        ? ((OMNI_SJTAG_MAX_DATA / 2U) * 8U)
                        : (OMNI_SJTAG_MAX_DATA * 8U);
    if (num_bits > max_bits || tx_len > OMNI_SJTAG_MAX_DATA) return OMNI_ERR_INVALID_ARG;
    size_t nbytes = (size_t)((num_bits + 7U) / 8U);
    if (tx && tx_len < ((mode_base == OMNI_SJTAG_SHIFT_RAW_TMS_TDI) ? (nbytes * 2U) : nbytes)) {
        return OMNI_ERR_INVALID_ARG;
    }
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op       = SJ_OP_JTAG_SHIFT;
    req.param0   = mode;
    req.param1   = num_bits;
    req.data_len = (uint16_t)tx_len;
    if (tx && tx_len > 0) memcpy(req.data, tx, tx_len);
    omni_status_t st = sj_rpc(sj, &req, &resp);
    if (st == OMNI_OK && rx && resp.data_len > 0) {
        size_t copy = (nbytes < resp.data_len) ? nbytes : resp.data_len;
        memcpy(rx, resp.data, copy);
    }
    return st;
}

omni_status_t omni_sjtag_swd_switch(omni_sjtag_t *sj, uint8_t seq_type, uint16_t custom_key)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op     = SJ_OP_SWD_SWITCH;
    req.param0 = seq_type;
    req.param1 = custom_key;
    return sj_rpc(sj, &req, &resp);
}

omni_status_t omni_sjtag_swd_transfer(omni_sjtag_t *sj, uint8_t hdr, uint32_t *val_inout,
                                      uint8_t *out_ack, uint8_t *out_par, bool no_retry)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op     = SJ_OP_SWD_RAW;
    req.flags  = no_retry ? 1U : 0U;
    req.param0 = SWD_RAW_TRANSFER;
    req.param1 = hdr;
    req.param2 = val_inout ? *val_inout : 0U;
    omni_status_t st = sj_rpc(sj, &req, &resp);
    if (out_ack) *out_ack = (uint8_t)(resp.param1 & 0x07U);
    if (out_par) *out_par = (uint8_t)(resp.param3 & 0x01U);
    if (st == OMNI_OK && val_inout) *val_inout = resp.param2;
    return st;
}

omni_status_t omni_sjtag_swd_phase_a(omni_sjtag_t *sj, uint8_t hdr, uint8_t *out_ack)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op     = SJ_OP_SWD_RAW;
    req.param0 = SWD_RAW_PHASE_A;
    req.param1 = hdr;
    omni_status_t st = sj_rpc(sj, &req, &resp);
    if (out_ack) *out_ack = (uint8_t)(resp.param1 & 0x07U);
    return st;
}

omni_status_t omni_sjtag_swd_phase_b_wr(omni_sjtag_t *sj, uint32_t data, uint8_t parity)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op     = SJ_OP_SWD_RAW;
    req.param0 = SWD_RAW_PHASE_B_WR;
    req.param1 = parity & 1U;
    req.param2 = data;
    return sj_rpc(sj, &req, &resp);
}

omni_status_t omni_sjtag_swd_phase_b_rd(omni_sjtag_t *sj, uint32_t *out_data, uint8_t *out_parity)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op     = SJ_OP_SWD_RAW;
    req.param0 = SWD_RAW_PHASE_B_RD;
    omni_status_t st = sj_rpc(sj, &req, &resp);
    if (st == OMNI_OK) {
        if (out_data)   *out_data   = resp.param2;
        if (out_parity) *out_parity = (uint8_t)(resp.param1 & 1U);
    }
    return st;
}

omni_status_t omni_sjtag_swd_write_bytes(omni_sjtag_t *sj, const uint8_t *bytes, uint32_t num_bits)
{
    if (!sj || !sj->open || !bytes || num_bits == 0 || num_bits > (OMNI_SJTAG_MAX_DATA * 8U)) {
        return OMNI_ERR_INVALID_ARG;
    }
    size_t nbytes = (size_t)((num_bits + 7U) / 8U);
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op       = SJ_OP_SWD_RAW;
    req.param0   = SWD_RAW_WRITE_BYTES;
    req.param1   = num_bits;
    req.data_len = (uint16_t)nbytes;
    memcpy(req.data, bytes, nbytes);
    return sj_rpc(sj, &req, &resp);
}

omni_status_t omni_sjtag_bitbang_batch(omni_sjtag_t *sj, const uint8_t *cmds, size_t cmd_len,
                                       uint8_t *out_rx, size_t out_cap, size_t *out_rx_len)
{
    if (!sj || !sj->open || (!cmds && cmd_len > 0)) return OMNI_ERR_INVALID_ARG;
    if (out_rx_len) *out_rx_len = 0;

    size_t off = 0, rx_total = 0;
    while (off < cmd_len) {
        size_t chunk = cmd_len - off;
        if (chunk > OMNI_SJTAG_MAX_DATA) chunk = OMNI_SJTAG_MAX_DATA;
        sj_wire_msg_t req, resp;
        memset(&req, 0, sizeof(req));
        req.op       = SJ_OP_BITBANG_BATCH;
        req.data_len = (uint16_t)chunk;
        memcpy(req.data, cmds + off, chunk);
        omni_status_t st = sj_rpc(sj, &req, &resp);
        if (st != OMNI_OK) return st;
        if (resp.data_len > 0 && out_rx && rx_total < out_cap) {
            size_t avail = out_cap - rx_total;
            size_t copy  = (resp.data_len < avail) ? resp.data_len : avail;
            memcpy(out_rx + rx_total, resp.data, copy);
        }
        rx_total += resp.data_len;
        off += chunk;
    }
    if (out_rx_len) *out_rx_len = rx_total;
    return OMNI_OK;
}

omni_status_t omni_sjtag_dap_batch(omni_sjtag_t *sj, omni_sjtag_dap_op_t *ops,
                                   size_t count, size_t *out_done)
{
    if (!sj || !sj->open || !ops || count == 0) return OMNI_ERR_INVALID_ARG;
    const size_t max_per_pkt = OMNI_SJTAG_MAX_DATA / sizeof(omni_sjtag_dap_op_t);
    size_t off = 0, total_done = 0;

    while (off < count) {
        size_t chunk = count - off;
        if (chunk > max_per_pkt) chunk = max_per_pkt;
        sj_wire_msg_t req, resp;
        memset(&req, 0, sizeof(req));
        req.op       = SJ_OP_DAP_BATCH;
        req.data_len = (uint16_t)(chunk * sizeof(omni_sjtag_dap_op_t));
        memcpy(req.data, ops + off, req.data_len);
        omni_status_t st = sj_rpc(sj, &req, &resp);
        if (resp.data_len >= chunk * sizeof(omni_sjtag_dap_op_t)) {
            memcpy(ops + off, resp.data, chunk * sizeof(omni_sjtag_dap_op_t));
        }
        total_done += resp.param0;
        if (st != OMNI_OK) {
            if (out_done) *out_done = total_done;
            return st;
        }
        off += chunk;
    }
    if (out_done) *out_done = total_done;
    return OMNI_OK;
}

omni_status_t omni_sjtag_swd_batch(omni_sjtag_t *sj, omni_sjtag_swd_batch_op_t *ops,
                                   size_t count, size_t *out_done)
{
    if (!sj || !sj->open || !ops || count == 0) return OMNI_ERR_INVALID_ARG;
    const size_t max_per_pkt = OMNI_SJTAG_MAX_DATA / sizeof(omni_sjtag_swd_batch_op_t);
    size_t off = 0, total_done = 0;

    while (off < count) {
        size_t chunk = count - off;
        if (chunk > max_per_pkt) chunk = max_per_pkt;
        sj_wire_msg_t req, resp;
        memset(&req, 0, sizeof(req));
        req.op       = SJ_OP_SWD_BATCH;
        req.data_len = (uint16_t)(chunk * sizeof(omni_sjtag_swd_batch_op_t));
        memcpy(req.data, ops + off, req.data_len);
        omni_status_t st = sj_rpc(sj, &req, &resp);
        if (resp.data_len >= chunk * sizeof(omni_sjtag_swd_batch_op_t)) {
            memcpy(ops + off, resp.data, chunk * sizeof(omni_sjtag_swd_batch_op_t));
        }
        total_done += resp.param0;
        if (st != OMNI_OK) {
            if (out_done) *out_done = total_done;
            return st;
        }
        off += chunk;
    }
    if (out_done) *out_done = total_done;
    return OMNI_OK;
}

/* ============================================================================
 * Target Connection & Fast Burst Memory Access
 * ============================================================================ */
static omni_status_t sj_dap_attach_raw(omni_sjtag_t *sj, uint32_t *out_dpidr, uint32_t *out_ap_idr)
{
    uint32_t dpidr = 0;
    omni_status_t st;

    if (sj->cfg.iface == OMNI_SJTAG_IFACE_SWD) {
        st = omni_sjtag_swd_switch(sj, OMNI_SJTAG_SEQ_JTAG_TO_SWD, 0);
        if (st != OMNI_OK) return st;

        omni_sjtag_dap_op_t init_ops[4];
        memset(init_ops, 0, sizeof(init_ops));
        /* 0: Read DPIDR */
        init_ops[0].flags = OMNI_DAP_OP_READ; init_ops[0].reg_addr = 0x00U;
        /* 1: Write ABORT = 0x1E */
        init_ops[1].flags = OMNI_DAP_OP_ABORT; init_ops[1].reg_addr = 0x00U; init_ops[1].value = 0x1EU;
        /* 2: Write CTRL/STAT = 0x50000000 (CSYSPWRUPREQ | CDBGPWRUPREQ) */
        init_ops[2].flags = 0U; init_ops[2].reg_addr = 0x04U; init_ops[2].value = 0x50000000UL;
        /* 3: Read CTRL/STAT */
        init_ops[3].flags = OMNI_DAP_OP_READ; init_ops[3].reg_addr = 0x04U;
        st = omni_sjtag_dap_batch(sj, init_ops, 4, NULL);
        if (st != OMNI_OK) return st;
        dpidr = init_ops[0].value;
        if (dpidr == 0U || dpidr == 0xFFFFFFFFUL) return OMNI_ERR_NACK;
    } else {
        uint32_t ids[OMNI_SJTAG_MAX_TAPS] = {0};
        size_t n = 0;
        st = omni_sjtag_jtag_scan(sj, true, ids, OMNI_SJTAG_MAX_TAPS, &n);
        if (st != OMNI_OK || n == 0) return OMNI_ERR_NACK;
        dpidr = ids[0];

        omni_sjtag_dap_op_t pwr[2];
        memset(pwr, 0, sizeof(pwr));
        pwr[0].reg_addr = 0x04U; pwr[0].value = 0x50000032UL;
        pwr[1].reg_addr = 0x04U; pwr[1].value = 0x50000000UL;
        st = omni_sjtag_dap_batch(sj, pwr, 2, NULL);
        if (st != OMNI_OK) return st;
    }

    /* Poll power-up ack */
    uint32_t ctrl = 0;
    for (int i = 0; i < 30; i++) {
        omni_sjtag_dap_op_t rd = { OMNI_DAP_OP_READ, 0, 0x04U, 0, 0, 0 };
        st = omni_sjtag_dap_batch(sj, &rd, 1, NULL);
        if (st != OMNI_OK) return st;
        ctrl = rd.value;
        if ((ctrl & 0xA0000000UL) == 0xA0000000UL) break;
        omni_sleep_ms(1);
    }
    if ((ctrl & 0xA0000000UL) != 0xA0000000UL) return OMNI_ERR_TIMEOUT;

    /* Read AP0 IDR (0xFC) and configure CSW (0x23000012 = 32-bit auto-inc) */
    omni_sjtag_dap_op_t ap_ops[2];
    memset(ap_ops, 0, sizeof(ap_ops));
    ap_ops[0].flags = OMNI_DAP_OP_AP | OMNI_DAP_OP_READ; ap_ops[0].reg_addr = 0xFCU;
    ap_ops[1].flags = OMNI_DAP_OP_AP;                    ap_ops[1].reg_addr = 0x00U; ap_ops[1].value = 0x23000012UL;
    st = omni_sjtag_dap_batch(sj, ap_ops, 2, NULL);
    if (st != OMNI_OK) return st;

    if (out_dpidr)  *out_dpidr  = dpidr;
    if (out_ap_idr) *out_ap_idr = ap_ops[0].value;
    return OMNI_OK;
}

omni_status_t omni_sjtag_connect(omni_sjtag_t *sj, bool connect_under_reset,
                                 omni_sjtag_target_t *out_target)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    memset(&sj->target, 0, sizeof(sj->target));

    bool srst_held = false;
    if (connect_under_reset && (sj->cfg.flags & OMNI_SJTAG_CFG_USE_SRST)) {
        omni_sjtag_set_pins(sj, OMNI_SJTAG_PIN_BIT_SRST, 0U, 0U, NULL);
        omni_sleep_ms(15);
        srst_held = true;
    }

    uint32_t dpidr = 0, ap_idr = 0;
    omni_status_t st = sj_dap_attach_raw(sj, &dpidr, &ap_idr);
    if (st != OMNI_OK && srst_held) {
        omni_sjtag_set_pins(sj, OMNI_SJTAG_PIN_BIT_SRST, OMNI_SJTAG_PIN_BIT_SRST, 0U, NULL);
        omni_sleep_ms(10);
        srst_held = false;
        st = sj_dap_attach_raw(sj, &dpidr, &ap_idr);
    }
    if (st != OMNI_OK) {
        if (srst_held) omni_sjtag_set_pins(sj, OMNI_SJTAG_PIN_BIT_SRST, OMNI_SJTAG_PIN_BIT_SRST, 0U, NULL);
        return st;
    }

    if (srst_held) {
        /* Catch at Reset_Handler before releasing nSRST */
        omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F0003UL);
        omni_sjtag_mem_write32(sj, CM_DEMCR, 0x01000001UL);
        omni_sjtag_set_pins(sj, OMNI_SJTAG_PIN_BIT_SRST, OMNI_SJTAG_PIN_BIT_SRST, 0U, NULL);
        omni_sleep_ms(10);
    }

    sj->target.attached = true;
    sj->target.dpidr    = dpidr;
    sj->target.ap_idr   = ap_idr;

    uint32_t cpuid = 0, dbgmcu = 0;
    (void)omni_sjtag_mem_read32(sj, CM_CPUID, &cpuid);
    if (omni_sjtag_mem_read32(sj, STM32_DBGMCU_IDCODE, &dbgmcu) != OMNI_OK) {
        /* Non-STM32 cores may BusFault on 0xE0042000; clear sticky errors before FICR probe */
        dbgmcu = 0;
        if (sj->cfg.iface == OMNI_SJTAG_IFACE_SWD) {
            omni_sjtag_dap_op_t clr = { OMNI_DAP_OP_ABORT, 0, 0x00U, 0, 0x1EU, 0 };
            (void)omni_sjtag_dap_batch(sj, &clr, 1, NULL);
        } else {
            omni_sjtag_dap_op_t clr[2] = {
                { 0U, 0, 0x04U, 0, 0x50000032UL, 0 },
                { 0U, 0, 0x04U, 0, 0x50000000UL, 0 }
            };
            (void)omni_sjtag_dap_batch(sj, clr, 2, NULL);
        }
    }
    sj->target.cpuid  = cpuid;
    sj->target.dev_id = dbgmcu;

    uint16_t st_dev = (uint16_t)(dbgmcu & 0x0FFFU);
    if (st_dev == 0x419U || st_dev == 0x413U || st_dev == 0x423U ||
        st_dev == 0x431U || st_dev == 0x433U || st_dev == 0x421U) {
        uint32_t fw = 0;
        (void)omni_sjtag_mem_read32(sj, STM32F4_FLASHSIZE & ~3UL, &fw);
        uint16_t fkb = (uint16_t)((fw >> 16) & 0xFFFFU);
        if (fkb == 0 || fkb == 0xFFFFU) fkb = (st_dev == 0x419U) ? 2048U : 1024U;
        sj->target.family   = OMNI_SJTAG_TGT_STM32F4;
        sj->target.flash_kb = fkb;
        sj->target.ram_kb   = (st_dev == 0x419U) ? 256U : 192U;
        snprintf(sj->target.name, sizeof(sj->target.name), "%s (%uKB)",
                 (st_dev == 0x419U) ? "STM32F429/427" : "STM32F4xx", (unsigned)fkb);
    } else if (st_dev == 0x410U || st_dev == 0x412U || st_dev == 0x414U || st_dev == 0x418U) {
        uint32_t fw = 0;
        (void)omni_sjtag_mem_read32(sj, STM32F1_FLASHSIZE, &fw);
        uint16_t fkb = (uint16_t)(fw & 0xFFFFU);
        if (fkb == 0 || fkb == 0xFFFFU) fkb = 128U;
        sj->target.family   = OMNI_SJTAG_TGT_STM32F1;
        sj->target.flash_kb = fkb;
        sj->target.ram_kb   = 20U;
        snprintf(sj->target.name, sizeof(sj->target.name), "STM32F1xx (%uKB)", (unsigned)fkb);
    } else {
        uint32_t nrf = 0;
        if (omni_sjtag_mem_read32(sj, NRF52_FICR_PART, &nrf) == OMNI_OK &&
            (nrf == 0x52832UL || nrf == 0x52840UL || nrf == 0x52833UL || nrf == 0x52810UL)) {
            uint32_t fkb = 0, rkb = 0;
            (void)omni_sjtag_mem_read32(sj, NRF52_FICR_FLASH, &fkb);
            (void)omni_sjtag_mem_read32(sj, NRF52_FICR_RAM, &rkb);
            sj->target.family   = OMNI_SJTAG_TGT_NRF52;
            sj->target.dev_id   = nrf;
            sj->target.flash_kb = fkb;
            sj->target.ram_kb   = rkb;
            snprintf(sj->target.name, sizeof(sj->target.name), "Nordic nRF%X (%uKB)", nrf, fkb);
        } else {
            sj->target.family = OMNI_SJTAG_TGT_CORTEXM;
            snprintf(sj->target.name, sizeof(sj->target.name), "ARM Cortex-M (0x%08X)", cpuid);
        }
    }

    /* Discover Cortex-M FPB hardware breakpoint slots & revision (v1 vs v2) */
    uint32_t fp_ctrl = 0;
    if (omni_sjtag_mem_read32(sj, CM_FP_CTRL, &fp_ctrl) == OMNI_OK) {
        uint8_t ncode = (uint8_t)(((fp_ctrl >> 4) & 0x0FU) | (((fp_ctrl >> 12) & 0x07U) << 4));
        sj->fpb_num_code = (ncode > 6U) ? 6U : ncode;
        sj->fpb_rev      = (uint8_t)((fp_ctrl >> 28) & 0x0FU);
    } else {
        sj->fpb_num_code = 6U;
        sj->fpb_rev      = 0U;
    }

    if (out_target) *out_target = sj->target;
    return OMNI_OK;
}

omni_status_t omni_sjtag_mem_read(omni_sjtag_t *sj, uint32_t addr, uint8_t *buf, size_t len)
{
    if (!sj || !sj->open || !buf || len == 0) return OMNI_ERR_INVALID_ARG;
    if ((uint64_t)len > 0x100000000ULL || (uint64_t)addr + (uint64_t)len > 0x100000000ULL) {
        return OMNI_ERR_INVALID_ARG;
    }

    /* Handle unaligned head/tail cleanly via 32-bit aligned bursts using 64-bit bounds */
    uint64_t end_addr      = (uint64_t)addr + (uint64_t)len;
    uint64_t aligned_start = (uint64_t)addr & ~3ULL;
    uint64_t aligned_end   = (end_addr + 3ULL) & ~3ULL;
    if (aligned_end > 0x100000000ULL) return OMNI_ERR_INVALID_ARG;
    uint64_t cur = aligned_start;

    while (cur < aligned_end) {
        uint64_t rem   = aligned_end - cur;
        uint32_t chunk = (rem > 1024ULL) ? 1024U : (uint32_t)rem;
        sj_wire_msg_t req, resp;
        memset(&req, 0, sizeof(req));
        req.op     = SJ_OP_MEM_BURST;
        req.param0 = 0U; /* READ */
        req.param1 = (uint32_t)cur;
        req.param2 = chunk;
        req.param3 = 0U; /* AP0 */
        omni_status_t st = sj_rpc(sj, &req, &resp);
        if (st != OMNI_OK) return st;
        if (resp.data_len < chunk) return OMNI_ERR_PROTOCOL;

        for (uint32_t i = 0; i < chunk; i++) {
            uint64_t a = cur + i;
            if (a >= (uint64_t)addr && a < end_addr) {
                buf[a - (uint64_t)addr] = resp.data[i];
            }
        }
        cur += chunk;
    }
    return OMNI_OK;
}

omni_status_t omni_sjtag_mem_write(omni_sjtag_t *sj, uint32_t addr, const uint8_t *buf, size_t len)
{
    if (!sj || !sj->open || !buf || len == 0) return OMNI_ERR_INVALID_ARG;
    if ((uint64_t)len > 0x100000000ULL || (uint64_t)addr + (uint64_t)len > 0x100000000ULL) {
        return OMNI_ERR_INVALID_ARG;
    }

    uint64_t end_addr      = (uint64_t)addr + (uint64_t)len;
    uint64_t aligned_start = (uint64_t)addr & ~3ULL;
    uint64_t aligned_end   = (end_addr + 3ULL) & ~3ULL;
    if (aligned_end > 0x100000000ULL) return OMNI_ERR_INVALID_ARG;
    uint64_t cur = aligned_start;

    while (cur < aligned_end) {
        uint64_t rem   = aligned_end - cur;
        uint32_t chunk = (rem > 1024ULL) ? 1024U : (uint32_t)rem;

        sj_wire_msg_t req, resp;
        memset(&req, 0, sizeof(req));
        req.op       = SJ_OP_MEM_BURST;
        req.param0   = 1U; /* WRITE */
        req.param1   = (uint32_t)cur;
        req.param2   = chunk;
        req.param3   = 0U;
        req.data_len = (uint16_t)chunk;

        /* Read-modify-write boundary words once each if start or end is unaligned */
        bool need_head = (cur < (uint64_t)addr);
        bool need_tail = (cur + chunk > end_addr);
        if (need_head) {
            uint32_t head = 0;
            omni_status_t st = omni_sjtag_mem_read32(sj, (uint32_t)cur, &head);
            if (st != OMNI_OK) return st;
            memcpy(req.data, &head, 4);
        }
        if (need_tail && !(need_head && chunk == 4U)) {
            uint32_t tail = 0;
            omni_status_t st = omni_sjtag_mem_read32(sj, (uint32_t)(cur + chunk - 4U), &tail);
            if (st != OMNI_OK) return st;
            memcpy(req.data + chunk - 4U, &tail, 4);
        }

        for (uint32_t i = 0; i < chunk; i++) {
            uint64_t a = cur + i;
            if (a >= (uint64_t)addr && a < end_addr) {
                req.data[i] = buf[a - (uint64_t)addr];
            }
        }

        omni_status_t st = sj_rpc(sj, &req, &resp);
        if (st != OMNI_OK) return st;
        cur += chunk;
    }
    return OMNI_OK;
}

omni_status_t omni_sjtag_mem_read32(omni_sjtag_t *sj, uint32_t addr, uint32_t *out_val)
{
    if (!out_val) return OMNI_ERR_INVALID_ARG;
    uint8_t b[4] = {0};
    omni_status_t st = omni_sjtag_mem_read(sj, addr & ~3UL, b, 4);
    if (st == OMNI_OK) {
        *out_val = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    }
    return st;
}

omni_status_t omni_sjtag_mem_write32(omni_sjtag_t *sj, uint32_t addr, uint32_t val)
{
    uint8_t b[4] = {
        (uint8_t)(val & 0xFFU),
        (uint8_t)((val >> 8) & 0xFFU),
        (uint8_t)((val >> 16) & 0xFFU),
        (uint8_t)((val >> 24) & 0xFFU)
    };
    return omni_sjtag_mem_write(sj, addr & ~3UL, b, 4);
}

/* ============================================================================
 * CPU Halt, Run, Single-Step, Reset, Registers & Hardware FPB Breakpoints
 * ============================================================================ */
omni_status_t omni_sjtag_cpu_is_halted(omni_sjtag_t *sj, bool *out_halted, uint32_t *out_dhcsr)
{
    uint32_t dhcsr = 0;
    omni_status_t st = omni_sjtag_mem_read32(sj, CM_DHCSR, &dhcsr);
    if (st != OMNI_OK) return st;
    if (out_dhcsr)  *out_dhcsr  = dhcsr;
    if (out_halted) *out_halted = ((dhcsr & (1UL << 17)) != 0U);
    return OMNI_OK;
}

omni_status_t omni_sjtag_cpu_halt(omni_sjtag_t *sj)
{
    omni_status_t st = omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F0003UL); /* C_DEBUGEN | C_HALT */
    if (st != OMNI_OK) return st;
    for (int i = 0; i < 40; i++) {
        bool halted = false;
        st = omni_sjtag_cpu_is_halted(sj, &halted, NULL);
        if (st != OMNI_OK) return st;
        if (halted) return OMNI_OK;
        omni_sleep_ms(1);
    }
    return OMNI_ERR_TIMEOUT;
}

omni_status_t omni_sjtag_cpu_run(omni_sjtag_t *sj)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    /* Preserve C_DEBUGEN=1 while debugging so software BKPT / watchpoints / DWT stay active;
     * only clear VC_CORERESET (bit 0) in DEMCR rather than wiping TRCENA or fault catches. */
    uint32_t demcr = 0;
    if (omni_sjtag_mem_read32(sj, CM_DEMCR, &demcr) == OMNI_OK && (demcr & 1UL) != 0U) {
        (void)omni_sjtag_mem_write32(sj, CM_DEMCR, demcr & ~1UL);
    }
    return omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F0001UL); /* C_DEBUGEN=1, C_HALT=0, C_MASKINTS=0 */
}

omni_status_t omni_sjtag_cpu_detach(omni_sjtag_t *sj)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    uint32_t demcr = 0;
    if (omni_sjtag_mem_read32(sj, CM_DEMCR, &demcr) == OMNI_OK && (demcr & 1UL) != 0U) {
        (void)omni_sjtag_mem_write32(sj, CM_DEMCR, demcr & ~1UL);
    }
    return omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F0000UL); /* Clear C_DEBUGEN & C_HALT */
}

omni_status_t omni_sjtag_cpu_step(omni_sjtag_t *sj, uint32_t steps, omni_sjtag_regs_t *out_regs)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    if (steps == 0) steps = 1;

    omni_status_t st = omni_sjtag_cpu_halt(sj);
    if (st != OMNI_OK) return st;

    for (uint32_t s = 0; s < steps; s++) {
        /* ARM Cortex-M architecture spec: set C_MASKINTS while halted before C_STEP */
        st = omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F000BUL); /* C_DEBUGEN | C_HALT | C_MASKINTS */
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F000DUL); /* C_DEBUGEN | C_STEP | C_MASKINTS */
        if (st != OMNI_OK) return st;

        bool halted = false;
        for (int w = 0; w < 50; w++) {
            st = omni_sjtag_cpu_is_halted(sj, &halted, NULL);
            if (st != OMNI_OK) return st;
            if (halted) break;
            omni_sleep_ms(1);
        }
        if (!halted) return OMNI_ERR_TIMEOUT;

        /* Unmask interrupts cleanly while staying halted */
        st = omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F0003UL);
        if (st != OMNI_OK) return st;
    }

    if (out_regs) {
        return omni_sjtag_regs_read(sj, out_regs);
    }
    return OMNI_OK;
}

omni_status_t omni_sjtag_cpu_reset(omni_sjtag_t *sj, bool halt_after, bool use_srst)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    omni_status_t st;

    if (use_srst && (sj->cfg.flags & OMNI_SJTAG_CFG_USE_SRST)) {
        if (halt_after) {
            omni_sjtag_set_pins(sj, OMNI_SJTAG_PIN_BIT_SRST, 0U, 0U, NULL);
            omni_sleep_ms(15);
            (void)sj_dap_attach_raw(sj, NULL, NULL);
            (void)omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F0003UL);
            (void)omni_sjtag_mem_write32(sj, CM_DEMCR, 0x01000001UL);
            omni_sjtag_set_pins(sj, OMNI_SJTAG_PIN_BIT_SRST, OMNI_SJTAG_PIN_BIT_SRST, 0U, NULL);
            omni_sleep_ms(10);
            return omni_sjtag_cpu_halt(sj);
        } else {
            (void)omni_sjtag_mem_write32(sj, CM_DEMCR, 0x00000000UL);
            (void)omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F0000UL);
            return omni_sjtag_pulse_srst(sj, 20U);
        }
    }

    if (halt_after) {
        st = omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F0003UL);
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, CM_DEMCR, 0x01000001UL); /* VC_CORERESET */
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, CM_AIRCR, 0x05FA0004UL); /* SYSRESETREQ */
        if (st != OMNI_OK) return st;
        omni_sleep_ms(15);
        st = omni_sjtag_cpu_halt(sj);
        (void)omni_sjtag_mem_write32(sj, CM_DEMCR, 0x00000000UL);
        return st;
    } else {
        (void)omni_sjtag_mem_write32(sj, CM_DEMCR, 0x00000000UL);
        (void)omni_sjtag_mem_write32(sj, CM_DHCSR, 0xA05F0000UL);
        st = omni_sjtag_mem_write32(sj, CM_AIRCR, 0x05FA0004UL);
        omni_sleep_ms(15);
        return st;
    }
}

omni_status_t omni_sjtag_reg_read(omni_sjtag_t *sj, uint8_t reg_idx, uint32_t *out_val)
{
    if (!sj || !sj->open || !out_val) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_sjtag_mem_write32(sj, CM_DCRSR, (uint32_t)(reg_idx & 0x1FU));
    if (st != OMNI_OK) return st;
    for (int i = 0; i < 20; i++) {
        uint32_t dhcsr = 0;
        st = omni_sjtag_mem_read32(sj, CM_DHCSR, &dhcsr);
        if (st != OMNI_OK) return st;
        if (dhcsr & (1UL << 16)) { /* S_REGRDY */
            return omni_sjtag_mem_read32(sj, CM_DCRDR, out_val);
        }
    }
    return OMNI_ERR_TIMEOUT;
}

omni_status_t omni_sjtag_reg_write(omni_sjtag_t *sj, uint8_t reg_idx, uint32_t val)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    omni_status_t st = omni_sjtag_mem_write32(sj, CM_DCRDR, val);
    if (st != OMNI_OK) return st;
    st = omni_sjtag_mem_write32(sj, CM_DCRSR, (1UL << 16) | (uint32_t)(reg_idx & 0x1FU));
    if (st != OMNI_OK) return st;
    for (int i = 0; i < 20; i++) {
        uint32_t dhcsr = 0;
        st = omni_sjtag_mem_read32(sj, CM_DHCSR, &dhcsr);
        if (st != OMNI_OK) return st;
        if (dhcsr & (1UL << 16)) return OMNI_OK;
    }
    return OMNI_ERR_TIMEOUT;
}

omni_status_t omni_sjtag_regs_read(omni_sjtag_t *sj, omni_sjtag_regs_t *out_regs)
{
    if (!sj || !sj->open || !out_regs) return OMNI_ERR_INVALID_ARG;
    memset(out_regs, 0, sizeof(*out_regs));

    /* Single atomic firmware RPC that verifies DHCSR.S_HALT and polls DHCSR.S_REGRDY per register */
    sj_wire_msg_t req, resp;
    memset(&req, 0, sizeof(req));
    req.op = SJ_OP_REGS_READ;
    omni_status_t st = sj_rpc(sj, &req, &resp);
    if (st != OMNI_OK) return st;
    if (resp.data_len < 22U * 4U) return OMNI_ERR_PROTOCOL;

    uint32_t vals[22];
    memcpy(vals, resp.data, sizeof(vals));
    for (int i = 0; i < 16; i++) out_regs->r[i] = vals[i];
    out_regs->xpsr    = vals[16];
    out_regs->msp     = vals[17];
    out_regs->psp     = vals[18];
    out_regs->special = vals[19];
    out_regs->dhcsr   = vals[20];
    out_regs->insn    = vals[21];
    return OMNI_OK;
}

omni_status_t omni_sjtag_bp_set(omni_sjtag_t *sj, uint32_t addr, int *out_slot)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    addr &= ~1UL; /* Clear Thumb bit */
    if (sj->fpb_rev == 0U && addr >= 0x20000000UL) {
        return OMNI_ERR_INVALID_ARG; /* FPB v1 covers Code region <0x20000000 */
    }

    int max_slots = sj->fpb_num_code ? (int)sj->fpb_num_code : 6;
    if (max_slots > 6) max_slots = 6;

    /* Check if already set or find free slot */
    int slot = -1;
    for (int i = 0; i < max_slots; i++) {
        if (sj->bp_used[i] && sj->bp_addrs[i] == addr) {
            if (out_slot) *out_slot = i;
            return OMNI_OK;
        }
        if (!sj->bp_used[i] && slot < 0) slot = i;
    }
    if (slot < 0) return OMNI_ERR_BUSY;

    /* Enable FPB unit: KEY(bit1)=1 | ENABLE(bit0)=1 -> 0x03 */
    omni_status_t st = omni_sjtag_mem_write32(sj, CM_FP_CTRL, 0x00000003UL);
    if (st != OMNI_OK) return st;

    /* FPB v1 (REV==0): REPLACE[31:30] + COMP[28:2] + ENABLE[0]
     * FPB v2 (REV>=1): full 32-bit BPADDR[31:1] + ENABLE[0] */
    uint32_t comp = (sj->fpb_rev >= 1U)
                    ? ((addr & ~1UL) | 1UL)
                    : (((addr & 2U) ? (2UL << 30) : (1UL << 30)) | (addr & 0x1FFFFFFCUL) | 1UL);
    st = omni_sjtag_mem_write32(sj, CM_FP_COMP(slot), comp);
    if (st != OMNI_OK) return st;

    sj->bp_used[slot]  = 1U;
    sj->bp_addrs[slot] = addr;
    if (out_slot) *out_slot = slot;
    return OMNI_OK;
}

omni_status_t omni_sjtag_bp_clear(omni_sjtag_t *sj, uint32_t addr)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    addr &= ~1UL;
    for (int i = 0; i < 6; i++) {
        if (sj->bp_used[i] && sj->bp_addrs[i] == addr) {
            omni_status_t st = omni_sjtag_mem_write32(sj, CM_FP_COMP(i), 0U);
            if (st == OMNI_OK) {
                sj->bp_used[i]  = 0U;
                sj->bp_addrs[i] = 0U;
            }
            return st;
        }
    }
    return OMNI_OK;
}

omni_status_t omni_sjtag_bp_clear_all(omni_sjtag_t *sj)
{
    if (!sj || !sj->open) return OMNI_ERR_INVALID_ARG;
    for (int i = 0; i < 6; i++) {
        (void)omni_sjtag_mem_write32(sj, CM_FP_COMP(i), 0U);
        sj->bp_used[i]  = 0U;
        sj->bp_addrs[i] = 0U;
    }
    return omni_sjtag_mem_write32(sj, CM_FP_CTRL, 0x00000002UL); /* KEY=1, ENABLE=0 */
}

/* ============================================================================
 * Direct PC-to-Target Flash Programming over Wi-Fi Z-Protocol / USB-CDC
 * ============================================================================ */
static uint32_t stm32f4_sector_info(uint32_t addr, uint32_t *out_start, uint32_t *out_size, uint8_t *out_snb)
{
    static const uint32_t sz[12] = {
        16384U, 16384U, 16384U, 16384U, 65536U,
        131072U, 131072U, 131072U, 131072U, 131072U, 131072U, 131072U
    };
    if (addr < 0x08000000UL || addr >= 0x08200000UL) return 0U;
    uint8_t  bank = (addr >= 0x08100000UL) ? 1U : 0U;
    uint32_t base = bank ? 0x08100000UL : 0x08000000UL;
    uint32_t off  = addr - base;
    uint32_t acc  = 0U;
    for (uint8_t s = 0; s < 12; s++) {
        if (off < acc + sz[s]) {
            if (out_start) *out_start = base + acc;
            if (out_size)  *out_size  = sz[s];
            if (out_snb)   *out_snb   = bank ? (uint8_t)(16U + s) : s;
            return 1U;
        }
        acc += sz[s];
    }
    return 0U;
}

static omni_status_t f4_wait_flash(omni_sjtag_t *sj, uint32_t timeout_ms)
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
        omni_sleep_ms(2);
        elapsed += 2;
    }
    return OMNI_ERR_TIMEOUT;
}

static omni_status_t f4_unlock(omni_sjtag_t *sj)
{
    uint32_t cr = 0;
    omni_status_t st = omni_sjtag_mem_read32(sj, F4_FLASH_CR, &cr);
    if (st != OMNI_OK) return st;
    if (cr & F4_FLASH_CR_LOCK) {
        st = omni_sjtag_mem_write32(sj, F4_FLASH_KEYR, 0x45670123UL);
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, F4_FLASH_KEYR, 0xCDEF89ABUL);
        if (st != OMNI_OK) return st;
    }
    return omni_sjtag_mem_write32(sj, F4_FLASH_SR, F4_FLASH_SR_ERRS);
}

static uint32_t f1_page_size(const omni_sjtag_t *sj)
{
    uint16_t st_dev = (uint16_t)(sj->target.dev_id & 0x0FFFUL);
    return (st_dev == 0x414U || st_dev == 0x418U) ? 2048UL : 1024UL;
}

static omni_status_t f1_wait_flash(omni_sjtag_t *sj, uint32_t timeout_ms)
{
    uint32_t elapsed = 0;
    while (elapsed < timeout_ms) {
        uint32_t sr = 0;
        omni_status_t st = omni_sjtag_mem_read32(sj, F1_FLASH_SR, &sr);
        if (st != OMNI_OK) return st;
        if ((sr & 1UL) == 0U) {
            if ((sr & 0x14UL) != 0U) { /* PGERR | WRPRTERR */
                (void)omni_sjtag_mem_write32(sj, F1_FLASH_SR, 0x34UL);
                return OMNI_ERR_HW;
            }
            return OMNI_OK;
        }
        omni_sleep_ms(1);
        elapsed += 1;
    }
    return OMNI_ERR_TIMEOUT;
}

static omni_status_t nrf_wait_nvmc(omni_sjtag_t *sj, uint32_t timeout_ms)
{
    uint32_t elapsed = 0;
    while (elapsed < timeout_ms) {
        uint32_t rdy = 0;
        omni_status_t st = omni_sjtag_mem_read32(sj, NRF_NVMC_READY, &rdy);
        if (st != OMNI_OK) return st;
        if (rdy & 1UL) return OMNI_OK;
        omni_sleep_ms(1);
        elapsed += 1;
    }
    return OMNI_ERR_TIMEOUT;
}

static omni_status_t f4_erase_sector_mask(omni_sjtag_t *sj, uint32_t sector_mask)
{
    if (sector_mask == 0U) return OMNI_OK;
    omni_status_t st = f4_unlock(sj);
    if (st != OMNI_OK) return st;
    for (uint8_t s = 0; s < 24U && st == OMNI_OK; s++) {
        if ((sector_mask & (1UL << s)) == 0U) continue;
        uint8_t snb = (s < 12U) ? s : (uint8_t)(16U + (s - 12U));
        uint32_t cr = F4_FLASH_CR_SER | F4_FLASH_CR_PSIZE32 | ((uint32_t)snb << 3);
        st = omni_sjtag_mem_write32(sj, F4_FLASH_CR, cr);
        if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F4_FLASH_CR, cr | F4_FLASH_CR_STRT);
        if (st == OMNI_OK) st = f4_wait_flash(sj, 4000U);
    }
    (void)omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_LOCK);
    return st;
}

omni_status_t omni_sjtag_flash_erase(omni_sjtag_t *sj, uint32_t addr, uint32_t len)
{
    if (!sj || !sj->open || len == 0) return OMNI_ERR_INVALID_ARG;
    if (addr > (0xFFFFFFFFUL - (len - 1U))) return OMNI_ERR_INVALID_ARG;
    if (!sj->target.attached) {
        omni_status_t st = omni_sjtag_connect(sj, false, NULL);
        if (st != OMNI_OK) return st;
    }
    omni_status_t st = omni_sjtag_cpu_halt(sj);
    if (st != OMNI_OK) return st;

    if (sj->target.family == OMNI_SJTAG_TGT_STM32F4) {
        uint64_t cur = addr, end = (uint64_t)addr + len;
        uint32_t mask = 0U;
        while (cur < end) {
            uint32_t s_start = 0, s_size = 0;
            uint8_t  snb = 0;
            if (!stm32f4_sector_info((uint32_t)cur, &s_start, &s_size, &snb)) return OMNI_ERR_INVALID_ARG;
            uint8_t idx = (snb >= 16U) ? (uint8_t)(12U + (snb - 16U)) : snb;
            if (idx < 24U) mask |= (1UL << idx);
            cur = (uint64_t)s_start + s_size;
        }
        return f4_erase_sector_mask(sj, mask);
    }

    if (sj->target.family == OMNI_SJTAG_TGT_STM32F1) {
        uint32_t cr = 0;
        st = omni_sjtag_mem_read32(sj, F1_FLASH_CR, &cr);
        if (st != OMNI_OK) return st;
        if (cr & (1UL << 7)) {
            st = omni_sjtag_mem_write32(sj, F1_FLASH_KEYR, 0x45670123UL);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_KEYR, 0xCDEF89ABUL);
        }
        if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_SR, 0x34UL);
        uint32_t psz   = f1_page_size(sj);
        uint32_t start = addr & ~(psz - 1UL);
        uint32_t last  = (addr + len - 1U) & ~(psz - 1UL);
        for (uint32_t p = start; st == OMNI_OK; p += psz) {
            st = omni_sjtag_mem_write32(sj, F1_FLASH_CR, (1UL << 1));
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_AR, p);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_CR, (1UL << 1) | (1UL << 6));
            if (st == OMNI_OK) st = f1_wait_flash(sj, 200U);
            if (p >= last) break;
        }
        (void)omni_sjtag_mem_write32(sj, F1_FLASH_CR, (1UL << 7)); /* Lock */
        return st;
    }

    if (sj->target.family == OMNI_SJTAG_TGT_NRF52) {
        st = omni_sjtag_mem_write32(sj, NRF_NVMC_CONFIG, 2U);
        if (st == OMNI_OK) st = nrf_wait_nvmc(sj, 200U);
        uint32_t start = addr & ~4095UL;
        uint32_t last  = (addr + len - 1U) & ~4095UL;
        for (uint32_t p = start; st == OMNI_OK; p += 4096U) {
            st = omni_sjtag_mem_write32(sj, NRF_NVMC_ERASEPAGE, p);
            if (st == OMNI_OK) st = nrf_wait_nvmc(sj, 200U);
            if (p >= last) break;
        }
        (void)omni_sjtag_mem_write32(sj, NRF_NVMC_CONFIG, 0U);
        (void)nrf_wait_nvmc(sj, 200U);
        return st;
    }

    return OMNI_ERR_UNSUPPORTED;
}

omni_status_t omni_sjtag_flash_write(omni_sjtag_t *sj, uint32_t addr, const uint8_t *data, size_t len,
                                     omni_sjtag_progress_cb_t cb, void *user)
{
    if (!sj || !sj->open || !data || len == 0) return OMNI_ERR_INVALID_ARG;
    if ((uint64_t)len > 0x100000000ULL || (uint64_t)addr + (uint64_t)len > 0x100000000ULL) {
        return OMNI_ERR_INVALID_ARG;
    }
    if (!sj->target.attached) {
        omni_status_t st = omni_sjtag_connect(sj, false, NULL);
        if (st != OMNI_OK) return st;
    }
    omni_status_t st = omni_sjtag_cpu_halt(sj);
    if (st != OMNI_OK) return st;

    if (sj->target.family == OMNI_SJTAG_TGT_STM32F4) {
        if ((addr & 3U) != 0U) return OMNI_ERR_INVALID_ARG;
        st = f4_unlock(sj);
        if (st != OMNI_OK) return st;
        st = omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_PG | F4_FLASH_CR_PSIZE32);
        if (st != OMNI_OK) {
            (void)omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_LOCK);
            return st;
        }

        /* Stream 1024-byte (256-word) chunks via SJTAG_OP_MEM_BURST! */
        size_t off = 0;
        uint8_t pad[1024];
        while (off < len) {
            size_t chunk = len - off;
            if (chunk > 1024U) chunk = 1024U;
            size_t wlen = (chunk + 3U) & ~3U;
            memcpy(pad, data + off, chunk);
            if (wlen > chunk) memset(pad + chunk, 0xFF, wlen - chunk);

            st = omni_sjtag_mem_write(sj, addr + (uint32_t)off, pad, wlen);
            if (st == OMNI_OK) st = f4_wait_flash(sj, 200U);
            if (st != OMNI_OK) {
                (void)omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_LOCK);
                return st;
            }
            off += chunk;
            if (cb) cb("Program", off, len, user);
        }
        (void)omni_sjtag_mem_write32(sj, F4_FLASH_CR, F4_FLASH_CR_LOCK);

        /* Set OmniPy Gen3 STLK marker ONLY when STM32F429 Bank 1 holds OmniPy Gen3 header */
        if ((sj->target.dev_id & 0x0FFFUL) == 0x419UL && addr >= 0x08000000UL && addr < 0x08100000UL) {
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
        return OMNI_OK;
    }

    if (sj->target.family == OMNI_SJTAG_TGT_STM32F1) {
        if ((addr & 1U) != 0U) return OMNI_ERR_INVALID_ARG;
        uint32_t cr = 0;
        st = omni_sjtag_mem_read32(sj, F1_FLASH_CR, &cr);
        if (st == OMNI_OK && (cr & (1UL << 7)) != 0U) {
            st = omni_sjtag_mem_write32(sj, F1_FLASH_KEYR, 0x45670123UL);
            if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_KEYR, 0xCDEF89ABUL);
        }
        if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_SR, 0x34UL);
        if (st == OMNI_OK) st = omni_sjtag_mem_write32(sj, F1_FLASH_CR, 1UL); /* PG */
        if (st != OMNI_OK) {
            (void)omni_sjtag_mem_write32(sj, F1_FLASH_CR, (1UL << 7));
            return st;
        }

        /* STM32F1 requires 16-bit half-word AHB-AP writes (CSW.SIZE = 001) */
        omni_sjtag_dap_op_t set_csw16 = { OMNI_DAP_OP_AP, 0, 0x00U, 0, 0x23000001UL, 0 };
        st = omni_sjtag_dap_batch(sj, &set_csw16, 1, NULL);

        size_t off = 0;
        while (st == OMNI_OK && off < len) {
            uint8_t b0 = data[off];
            uint8_t b1 = (off + 1U < len) ? data[off + 1U] : 0xFFU;
            uint16_t hw = (uint16_t)b0 | ((uint16_t)b1 << 8);
            uint32_t haddr = addr + (uint32_t)off;
            uint32_t drw   = (haddr & 2U) ? ((uint32_t)hw << 16) : (uint32_t)hw;
            omni_sjtag_dap_op_t wops[2] = {
                { OMNI_DAP_OP_AP, 0, 0x04U, 0, haddr, 0 },
                { OMNI_DAP_OP_AP, 0, 0x0CU, 0, drw,   0 }
            };
            st = omni_sjtag_dap_batch(sj, wops, 2, NULL);
            if (st == OMNI_OK) st = f1_wait_flash(sj, 100U);
            off += (off + 2U <= len) ? 2U : 1U;
            if (cb && ((off & 0xFFU) == 0U || off >= len)) cb("Program", off, len, user);
        }

        omni_sjtag_dap_op_t set_csw32 = { OMNI_DAP_OP_AP, 0, 0x00U, 0, 0x23000012UL, 0 };
        (void)omni_sjtag_dap_batch(sj, &set_csw32, 1, NULL);
        (void)omni_sjtag_mem_write32(sj, F1_FLASH_CR, (1UL << 7)); /* Lock */
        return st;
    }

    if (sj->target.family == OMNI_SJTAG_TGT_NRF52) {
        if ((addr & 3U) != 0U) return OMNI_ERR_INVALID_ARG;
        st = omni_sjtag_mem_write32(sj, NRF_NVMC_CONFIG, 1U);
        if (st == OMNI_OK) st = nrf_wait_nvmc(sj, 200U);
        if (st != OMNI_OK) return st;
        size_t off = 0;
        uint8_t pad[1024];
        while (off < len) {
            size_t chunk = (len - off > 1024U) ? 1024U : (len - off);
            size_t wlen  = (chunk + 3U) & ~3U;
            memcpy(pad, data + off, chunk);
            if (wlen > chunk) memset(pad + chunk, 0xFF, wlen - chunk);
            st = omni_sjtag_mem_write(sj, addr + (uint32_t)off, pad, wlen);
            if (st == OMNI_OK) st = nrf_wait_nvmc(sj, 200U);
            if (st != OMNI_OK) break;
            off += chunk;
            if (cb) cb("Program", off, len, user);
        }
        (void)omni_sjtag_mem_write32(sj, NRF_NVMC_CONFIG, 0U);
        (void)nrf_wait_nvmc(sj, 200U);
        return st;
    }

    /* Generic SRAM / Cortex-M RAM load fallback */
    return omni_sjtag_mem_write(sj, addr, data, len);
}

omni_status_t omni_sjtag_flash_verify(omni_sjtag_t *sj, uint32_t addr, const uint8_t *expected, size_t len,
                                      uint32_t *out_exp_crc, uint32_t *out_act_crc)
{
    if (!sj || !sj->open || !expected || len == 0) return OMNI_ERR_INVALID_ARG;
    uint8_t *rb = (uint8_t *)malloc(len);
    if (!rb) return OMNI_ERR_IO;

    omni_status_t st = omni_sjtag_mem_read(sj, addr, rb, len);
    if (st != OMNI_OK) { free(rb); return st; }

    uint32_t exp_crc = omni_crc32_ieee(expected, len);
    uint32_t act_crc = omni_crc32_ieee(rb, len);
    if (out_exp_crc) *out_exp_crc = exp_crc;
    if (out_act_crc) *out_act_crc = act_crc;

    bool match = (exp_crc == act_crc && memcmp(expected, rb, len) == 0);
    free(rb);
    return match ? OMNI_OK : OMNI_ERR_PROTOCOL;
}

omni_status_t omni_sjtag_flash_program_file(omni_sjtag_t *sj, const char *path, uint32_t base_addr,
                                            bool verify, bool reset_run,
                                            omni_sjtag_progress_cb_t cb, void *user)
{
    if (!sj || !sj->open || !path) return OMNI_ERR_INVALID_ARG;
    omni_fw_image_t img;
    char err[128] = {0};
    omni_status_t st = omni_fw_image_load_file(path, base_addr, &img, err, sizeof(err));
    if (st != OMNI_OK) return st;

    if (!sj->target.attached) {
        st = omni_sjtag_connect(sj, false, NULL);
        if (st != OMNI_OK) { omni_fw_image_free(&img); return st; }
    }
    st = omni_sjtag_cpu_halt(sj);

    /* Pass 1: Deduplicated erase across ALL segments before programming any segment */
    if (st == OMNI_OK) {
        if (sj->target.family == OMNI_SJTAG_TGT_STM32F4) {
            uint32_t mask = 0U;
            for (uint8_t s = 0; s < img.num_segments && st == OMNI_OK; s++) {
                uint32_t sa = img.segs[s].target_addr, sl = img.segs[s].length;
                if (sl == 0U) continue;
                if (sa > (0xFFFFFFFFUL - (sl - 1U))) { st = OMNI_ERR_INVALID_ARG; break; }
                uint64_t cur = sa, end = (uint64_t)sa + sl;
                while (cur < end) {
                    uint32_t s_start = 0, s_size = 0;
                    uint8_t snb = 0;
                    if (!stm32f4_sector_info((uint32_t)cur, &s_start, &s_size, &snb)) {
                        st = OMNI_ERR_INVALID_ARG;
                        break;
                    }
                    uint8_t idx = (snb >= 16U) ? (uint8_t)(12U + (snb - 16U)) : snb;
                    if (idx < 24U) mask |= (1UL << idx);
                    cur = (uint64_t)s_start + s_size;
                }
            }
            if (st == OMNI_OK) {
                if (cb) cb("Erase", 0, 1, user);
                st = f4_erase_sector_mask(sj, mask);
                if (cb && st == OMNI_OK) cb("Erase", 1, 1, user);
            }
        } else if (sj->target.family == OMNI_SJTAG_TGT_STM32F1 || sj->target.family == OMNI_SJTAG_TGT_NRF52) {
            uint32_t psz = (sj->target.family == OMNI_SJTAG_TGT_STM32F1) ? f1_page_size(sj) : 4096UL;
            for (uint8_t s = 0; s < img.num_segments && st == OMNI_OK; s++) {
                uint32_t sa = img.segs[s].target_addr, sl = img.segs[s].length;
                if (sl == 0U) continue;
                if (sa > (0xFFFFFFFFUL - (sl - 1U))) { st = OMNI_ERR_INVALID_ARG; break; }
                if (cb) cb("Erase", s, img.num_segments, user);
                uint32_t p0 = sa & ~(psz - 1UL), p1 = (sa + sl - 1U) & ~(psz - 1UL);
                for (uint32_t p = p0; st == OMNI_OK; p += psz) {
                    bool dup = false;
                    for (uint8_t prev = 0; prev < s; prev++) {
                        if (img.segs[prev].length == 0U) continue;
                        uint32_t pa0 = img.segs[prev].target_addr & ~(psz - 1UL);
                        uint32_t pa1 = (img.segs[prev].target_addr + img.segs[prev].length - 1U) & ~(psz - 1UL);
                        if (p >= pa0 && p <= pa1) { dup = true; break; }
                    }
                    if (!dup) st = omni_sjtag_flash_erase(sj, p, psz);
                    if (p >= p1) break;
                }
            }
        }
    }

    /* Pass 2: Program & verify all segments */
    for (uint8_t s = 0; s < img.num_segments && st == OMNI_OK; s++) {
        uint32_t saddr = img.segs[s].target_addr;
        uint32_t slen  = img.segs[s].length;
        if (slen == 0U) continue;
        const uint8_t *sdata = img.data + img.segs[s].data_offset;
        st = omni_sjtag_flash_write(sj, saddr, sdata, slen, cb, user);
        if (st != OMNI_OK) break;
        if (verify) {
            if (cb) cb("Verify", s, img.num_segments, user);
            st = omni_sjtag_flash_verify(sj, saddr, sdata, slen, NULL, NULL);
            if (st != OMNI_OK) break;
        }
    }

    omni_fw_image_free(&img);
    if (st == OMNI_OK && reset_run) {
        (void)omni_sjtag_cpu_reset(sj, false, (sj->cfg.flags & OMNI_SJTAG_CFG_USE_SRST) != 0);
    }
    return st;
}
