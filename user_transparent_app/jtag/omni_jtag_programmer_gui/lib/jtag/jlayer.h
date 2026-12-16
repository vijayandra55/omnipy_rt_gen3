#ifndef OMNI_JLAYER_H
#define OMNI_JLAYER_H

/*
 * ============================================================================
 * OmniPy Transparent User Library — High-Speed Remote JTAG Client (JLayer v1)
 *
 * Connects over TCP Port 15554 (JLayer v1 framed binary protocol with IEEE
 * CRC32) to an OmniPy Remote JTAG Server / Virtual Board / JTAG Bridge for
 * full-speed Flash erase/program/verify, CPU halt/run/reset/step, register
 * inspection, breakpoints, memory access, and Debug6 UART streaming.
 * ============================================================================
 */

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "../transport/ztransport.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OMNI_JLAYER_DEFAULT_PORT 15554U

typedef struct omni_jlayer omni_jlayer_t;

typedef struct {
    uint32_t r[16];       /* R0..R12, SP(13), LR(14), PC(15) */
    uint32_t xpsr;
    uint32_t msp;
    uint32_t psp;
    uint32_t primask;
    uint32_t control;
    uint32_t insn;        /* Instruction word at PC */
    uint32_t halted;      /* 1 = halted, 0 = running */
    uint32_t stop_reason; /* 0=RUNNING, 1=HALTED, 2=STEP, 3=BREAKPOINT, 4=RESET */
} omni_jlayer_regs_t;

omni_jlayer_t *omni_jlayer_connect(const char *host, uint16_t port, uint32_t timeout_ms);
void           omni_jlayer_disconnect(omni_jlayer_t *jl);
const char    *omni_jlayer_last_error(const omni_jlayer_t *jl);

/* Discovery & JTAG Chain */
omni_status_t  omni_jlayer_ping(omni_jlayer_t *jl, char *out_reply, size_t cap);
omni_status_t  omni_jlayer_info(omni_jlayer_t *jl, char *out_reply, size_t cap);
omni_status_t  omni_jlayer_scan(omni_jlayer_t *jl, char *out_reply, size_t cap);

/* Flash Programming */
omni_status_t  omni_jlayer_flash_erase_all(omni_jlayer_t *jl);
omni_status_t  omni_jlayer_flash_erase_range(omni_jlayer_t *jl, uint32_t addr, uint32_t len);
omni_status_t  omni_jlayer_flash_write(omni_jlayer_t *jl, uint32_t addr, const uint8_t *data, size_t len);
omni_status_t  omni_jlayer_flash_verify(omni_jlayer_t *jl, uint32_t addr, uint32_t len, uint32_t *out_crc32);
omni_status_t  omni_jlayer_flash_read(omni_jlayer_t *jl, uint32_t addr, uint8_t *buf, uint32_t len);
omni_status_t  omni_jlayer_flash_restore(omni_jlayer_t *jl);

/* CPU & Memory Control */
omni_status_t  omni_jlayer_cpu_halt(omni_jlayer_t *jl, omni_jlayer_regs_t *out_regs);
omni_status_t  omni_jlayer_cpu_run(omni_jlayer_t *jl);
omni_status_t  omni_jlayer_cpu_reset(omni_jlayer_t *jl, bool halt_after, omni_jlayer_regs_t *out_regs);
omni_status_t  omni_jlayer_cpu_step(omni_jlayer_t *jl, uint32_t count, omni_jlayer_regs_t *out_regs);
omni_status_t  omni_jlayer_cpu_regs(omni_jlayer_t *jl, omni_jlayer_regs_t *out_regs);
omni_status_t  omni_jlayer_bp_set(omni_jlayer_t *jl, uint32_t addr);
omni_status_t  omni_jlayer_bp_clear(omni_jlayer_t *jl);
omni_status_t  omni_jlayer_mem_read(omni_jlayer_t *jl, uint32_t addr, uint8_t *buf, uint32_t len);
omni_status_t  omni_jlayer_mem_write(omni_jlayer_t *jl, uint32_t addr, const uint8_t *data, uint32_t len);

/* IEEE 802.3 CRC32 helper (matches JLayer flash_verify) */
uint32_t       omni_crc32_ieee(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* OMNI_JLAYER_H */
