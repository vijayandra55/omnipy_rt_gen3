#ifndef JLAYER_PROTOCOL_HPP
#define JLAYER_PROTOCOL_HPP

#include <cstdint>
#include <cstddef>

/*
 * OmniPy JLayer v1 — Remote JTAG, Flash, Debugger & Debug6 UART Protocol
 * Default TCP Port: 15554 (external to ESP32 Z-Layer port 15555)
 *
 * Frame layout (all multi-byte integers little-endian):
 *   Offset  Size  Field
 *   0       2     magic       : 0x4A, 0x4C ("JL")
 *   2       1     version     : 0x01
 *   3       1     flags       : bit 0 = RESPONSE, bit 1 = EVENT, bit 2 = ERROR
 *   4       2     cmd         : JLayerCmd / JLayerEvent ID
 *   6       2     seq         : Request sequence number (echoed in response; 0 for events)
 *   8       4     payload_len : Length of payload in bytes (0 .. JLAYER_MAX_PAYLOAD)
 *   12      4     crc32       : IEEE 802.3 CRC32 over payload (0 if payload_len == 0)
 *   16      N     payload     : Command-specific binary/UTF-8 payload
 */

static constexpr uint8_t  JLAYER_MAGIC_0      = 0x4A; /* 'J' */
static constexpr uint8_t  JLAYER_MAGIC_1      = 0x4C; /* 'L' */
static constexpr uint8_t  JLAYER_VERSION      = 0x01;
static constexpr uint16_t JLAYER_DEFAULT_PORT = 15554;
static constexpr uint32_t JLAYER_MAX_PAYLOAD  = 2 * 1024 * 1024 + 64;

/* Frame flags */
static constexpr uint8_t JLAYER_FLAG_RESPONSE = 0x01;
static constexpr uint8_t JLAYER_FLAG_EVENT    = 0x02;
static constexpr uint8_t JLAYER_FLAG_ERROR    = 0x04;

/* Commands (Client -> Server, echoed in Response) */
enum JLayerCmd : uint16_t {
    /* Connection & discovery */
    JCMD_PING           = 0x0001,
    JCMD_INFO           = 0x0002,
    JCMD_JTAG_SCAN      = 0x0003,

    /* Internal Flash programming (0x08000000 .. 0x081FFFFF) */
    JCMD_FLASH_ERASE    = 0x0010, /* [u8 mode (0=all,1=sector,2=range)][u32 arg1][u32 arg2] */
    JCMD_FLASH_WRITE    = 0x0011, /* [u32 addr][raw bytes...] */
    JCMD_FLASH_VERIFY   = 0x0012, /* [u32 addr][u32 len] -> [u32 crc32] */
    JCMD_FLASH_READ     = 0x0013, /* [u32 addr][u32 len] -> [raw bytes...] */
    JCMD_FLASH_RESTORE  = 0x0014, /* Restore default 105C factory kernel & reset */

    /* Cortex-M4 CPU execution & registers */
    JCMD_CPU_HALT       = 0x0020, /* -> JLayerRegs */
    JCMD_CPU_RUN        = 0x0021, /* -> text OK */
    JCMD_CPU_RESET      = 0x0022, /* [u8 halt_after] -> JLayerRegs (if halt) or OK */
    JCMD_CPU_STEP       = 0x0023, /* [u32 count] -> JLayerRegs */
    JCMD_CPU_REGS_READ  = 0x0024, /* -> JLayerRegs */
    JCMD_CPU_REG_WRITE  = 0x0025, /* [u32 reg_id][u32 value] */
    JCMD_REG_WATCH      = 0x0026, /* [u32 interval_ms] (0=disable) */

    /* Hardware breakpoints */
    JCMD_BP_SET         = 0x0030, /* [u32 addr] -> [u32 aligned_addr] */
    JCMD_BP_DEL         = 0x0031, /* [u32 addr] -> [u32 aligned_addr] */
    JCMD_BP_CLEAR       = 0x0032, /* -> OK */
    JCMD_BP_LIST        = 0x0033, /* -> [u32 count][u32 addrs...] */

    /* Arbitrary memory & peripheral register access */
    JCMD_MEM_READ       = 0x0040, /* [u32 addr][u32 len] -> [raw bytes...] */
    JCMD_MEM_WRITE      = 0x0041, /* [u32 addr][raw bytes...] -> [u32 written] */

    /* Debug6 UART (USART6 @ 0x40011400) */
    JCMD_UART6_READ     = 0x0050, /* [u64 since_seq][u32 max_len] -> [u64 next_seq][raw bytes...] */
    JCMD_UART6_SUBSCRIBE= 0x0051, /* [u8 enable][u8 include_history] -> [u64 cur_seq] */
    JCMD_UART6_WRITE    = 0x0052, /* [raw bytes...] -> [u32 written] */
    JCMD_UART6_CLEAR    = 0x0053, /* -> OK */

    /* Raw JTAG / Boundary Scan / DAP passthrough */
    JCMD_RAW_JTAG       = 0x0060, /* [UTF-8 line] -> [UTF-8 reply] */

    /* Async Server -> Client push events (flags |= JLAYER_FLAG_EVENT) */
    JEVT_UART6_DATA     = 0x8001, /* [u64 seq][raw UART6 bytes...] */
    JEVT_CPU_STOPPED    = 0x8002, /* [JLayerRegs] */
    JEVT_REG_WATCH      = 0x8003, /* [JLayerRegs] */
};

/* Stop reason codes inside JLayerRegs */
enum JLayerStopReason : uint32_t {
    JSTOP_RUNNING    = 0,
    JSTOP_HALTED     = 1,
    JSTOP_STEP       = 2,
    JSTOP_BREAKPOINT = 3,
    JSTOP_RESET      = 4,
};

#pragma pack(push, 1)
struct JLayerHeader {
    uint8_t  magic[2];
    uint8_t  version;
    uint8_t  flags;
    uint16_t cmd;
    uint16_t seq;
    uint32_t payload_len;
    uint32_t crc32;
};

struct JLayerRegs {
    uint32_t r[16];       /* R0..R12, SP(R13), LR(R14), PC(R15) */
    uint32_t xpsr;
    uint32_t msp;
    uint32_t psp;
    uint32_t primask;
    uint32_t control;
    uint32_t insn;        /* 32-bit word fetched at PC */
    uint32_t halted;      /* 1 = halted/paused, 0 = running */
    uint32_t stop_reason; /* JLayerStopReason */
};
#pragma pack(pop)

static_assert(sizeof(JLayerHeader) == 16, "JLayerHeader must be 16 bytes");
static_assert(sizeof(JLayerRegs) == 96, "JLayerRegs must be 96 bytes");

inline uint32_t jlayer_crc32(const uint8_t *data, size_t len)
{
    if (!data || len == 0) {
        return 0;
    }
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        }
    }
    return ~crc;
}

#endif /* JLAYER_PROTOCOL_HPP */
