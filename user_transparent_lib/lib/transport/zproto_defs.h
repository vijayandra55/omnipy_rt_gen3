#ifndef OMNI_ZPROTO_DEFS_H
#define OMNI_ZPROTO_DEFS_H

/*
 * ============================================================================
 * OmniPy STM32F429 Gen3 (PCB wifi_omnipy_v105C) — Z-Protocol Wire Definitions
 *
 * Byte-for-byte verified against standard firmware headers:
 *   saag.h, wenp_gpio.h, wenp_uart.h, wenp_spi.h, wenp_i2c.h,
 *   wenp_adc.h, wenp_dac.h, wenp_mode.h
 *
 * Transport: Z-Layer UDP or Z-Layer TCP on Port 15555 (and USB-CDC serial).
 * ============================================================================
 */

#if defined(_WIN32) || defined(WIN32)
  #ifndef OMNI_PLATFORM_WIN32
    #define OMNI_PLATFORM_WIN32 1
  #endif
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #ifndef OMNI_PLATFORM_LINUX
    #define OMNI_PLATFORM_LINUX 1
  #endif
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef OMNI_PACK_BEGIN
  #if defined(_MSC_VER)
    #define OMNI_PACK_BEGIN __pragma(pack(push, 1))
    #define OMNI_PACK_END   __pragma(pack(pop))
    #define OMNI_PACKED
  #else
    #define OMNI_PACK_BEGIN
    #define OMNI_PACK_END
    #define OMNI_PACKED __attribute__((__packed__))
  #endif
#endif

/* Z-Layer Framing Constants */
#define OMNI_Z_DEFAULT_PORT     15555U
#define OMNI_Z_BROADCAST_PORT   15556U
#define OMNI_Z_HEADER_BYTE      0x55U
#define OMNI_Z_PKT_NORMAL       0x01U
#define OMNI_Z_PKT_ACK          0x02U
#define OMNI_Z_CRC_SEED         0xABCDU
#define OMNI_Z_MAX_PAYLOAD      1264U

/* Inner icomm_prop flags (uint16_t LE) */
#define OMNI_ICOMM_BROADCAST    (1U << 0)
#define OMNI_ICOMM_UNICAST      (1U << 1)
#define OMNI_ICOMM_ZLAYER       (1U << 2)
#define OMNI_ICOMM_RESPONSE     (1U << 3)
#define OMNI_ICOMM_LITTLE_END   (1U << 4)
#define OMNI_ICOMM_AUTOMATIC    (1U << 5)
#define OMNI_ICOMM_WIRELESS     (1U << 6)
#define OMNI_ICOMM_TCP          (1U << 7)

/* Standard Firmware Z-Protocol Opcodes (enum wendp in saag.h) */
#define OMNI_CMD_VERSION        0U
#define OMNI_CMD_OSDP_MASTER    23U   /* wenp_master */
#define OMNI_CMD_OSDP_SLAVE     24U   /* wenp_slave */
#define OMNI_CMD_I2C            28U   /* wenp_i2c */
#define OMNI_CMD_UART_READ      29U   /* wenp_uart_read */
#define OMNI_CMD_UART_WRITE     30U   /* wenp_uart_write */
#define OMNI_CMD_SET_ADC        34U   /* wenp_set_adc */
#define OMNI_CMD_GET_ADC        35U   /* wenp_get_adc */
#define OMNI_CMD_ADC_DATA       36U   /* wenp_adc_data */
#define OMNI_CMD_SET_DAC        37U   /* wenp_set_dac */
#define OMNI_CMD_DAC            38U   /* wenp_dac */
#define OMNI_CMD_LED            40U   /* wenp_led */
#define OMNI_CMD_WR_TTL_UART1   45U   /* wenp_wr_ttl_uart1 (USART1 PA9/PA10) */
#define OMNI_CMD_RD_TTL_UART1   46U   /* wenp_rd_ttl_uart1 (USART1 PA9/PA10) */
#define OMNI_CMD_WR_RS485       49U   /* wenp_wr_rs485     (USART2 PD5/PD6)  */
#define OMNI_CMD_RD_RS485       50U   /* wenp_rd_rs485     (USART2 PD5/PD6)  */
#define OMNI_CMD_BUZZER         63U   /* wenp_buzzer */
#define OMNI_CMD_RELAY          64U   /* wenp_relay */
#define OMNI_CMD_GPIO_DIR       78U   /* wenp_gpio_dir */
#define OMNI_CMD_GPIO_READ      79U   /* wenp_gpio_read */
#define OMNI_CMD_GPIO_WRITE     80U   /* wenp_gpio_write */
#define OMNI_CMD_IMU_REPORT     97U   /* wenp_imu_report */
#define OMNI_CMD_THRML_REPORT   98U   /* wenp_thrml_report */
#define OMNI_CMD_CARD_SLV_RDR   114U  /* wenp_card_slv_reader */
#define OMNI_CMD_CARD_MST_RDR   115U  /* wenp_card_mst_reader */
#define OMNI_CMD_SPI            150U  /* wenp_spi */
#define OMNI_CMD_SETHOST        160U  /* wenp_sethost */
#define OMNI_CMD_PERIPH_MODE    167U  /* WENP_CMD_PERIPH_MODE */
#define OMNI_CMD_DAC_WAVE       168U  /* WENP_CMD_DAC_WAVE */

#define OMNI_IWLED_ERR_MODE_TAG 0xFEU

/* ============================================================================
 * Packed Wire Messages
 * ============================================================================ */

OMNI_PACK_BEGIN

/* 4-byte LED / Relay / Buzzer control packet (IWLED) */
typedef struct OMNI_PACKED {
    uint8_t ledNum;
    uint8_t ledVal;
    uint8_t ledMode;
    uint8_t ledCtrl;
} omni_wire_iwled_t;

/* 216-byte Version response (WENP_Version_Resp) */
typedef struct OMNI_PACKED {
    char     full_string[128];
    char     version[32];
    char     date[16];
    char     time[16];
    char     cpu[16];
    uint16_t verMajor;
    uint16_t verMinor;
    uint16_t verBgFix;
    uint16_t verBldNm;
} omni_wire_version_t;

/* 20-byte GPIO message (WENP_GPIO_Msg) */
typedef struct OMNI_PACKED {
    uint8_t  op;         /* 0=SET_DIR, 1=READ, 2=WRITE */
    uint8_t  gpio_id;    /* 0..5 = Wiegand port (J4/J3), 6..9 = FLIR MOD1 */
    uint8_t  dir;        /* 0=IN, 1=OUT_PP, 2=IN_PU, 3=IN_PD, 4=OUT_OD */
    uint8_t  val;        /* In: 0=LOW, 1=HIGH, 2=TOGGLE. Out: 0 or 1 */
    int32_t  status;     /* 0=OK, <0=error */
    uint32_t timestamp;  /* FreeRTOS tick ms */
    char     err_msg[8];
} omni_wire_gpio_t;

/* 34-byte header + 1024-byte payload = 1058-byte UART/RS485 message (WENP_UART_Msg) */
#define OMNI_WIRE_UART_MAX_DATA 1024U
typedef struct OMNI_PACKED {
    uint8_t  op;         /* 0=WRITE,1=READ,2=CONFIG,3=AVAIL,4=FLUSH,5=SET_MODE,6=GET_MODE,7=OSDP_CMD */
    uint8_t  port;       /* 1=USART1 TTL (PA9/PA10), 2=USART2 RS485 (PD5/PD6) */
    uint8_t  parity;     /* 0=None, 1=Even, 2=Odd */
    uint8_t  stop_bits;  /* 1 or 2 */
    uint32_t baud;       /* Baud rate (e.g. 9600, 115200, 921600) */
    uint8_t  word_len;   /* 8 or 9 */
    union {
        uint8_t reserved[5];
        struct OMNI_PACKED {
            uint8_t mode;       /* 0=Normal, 1=OSDP Master, 2=OSDP Slave */
            uint8_t osdp_addr;  /* OSDP PD address (0..126) */
            uint8_t osdp_flags; /* bit0: use_crc (1=CRC16, 0=Checksum) */
            uint8_t osdp_cmd;   /* OSDP command code */
            uint8_t osdp_seq;   /* Sub-command / sequence */
        } osdp;
    } ext;
    int32_t  status;
    uint16_t write_len;
    uint16_t read_len;
    uint16_t timeout_ms;
    uint32_t timestamp;
    char     err_msg[6];
    uint8_t  data[OMNI_WIRE_UART_MAX_DATA];
} omni_wire_uart_t;

/* 30-byte header + 1024-byte payload = 1054-byte SPI message (WENP_SPI_Msg) */
#define OMNI_WIRE_SPI_MAX_DATA            1024U
#define OMNI_WIRE_SPI_OP_XFER             0U
#define OMNI_WIRE_SPI_OP_WRITE            1U
#define OMNI_WIRE_SPI_OP_READ             2U
#define OMNI_WIRE_SPI_OP_WRITE_READ       3U
#define OMNI_WIRE_SPI_OP_CONFIG           4U
#define OMNI_WIRE_SPI_OP_BURST_CAPTURE    5U /* Continuous HW-timed SPI RX burst into STM32 buffer (<=16KB) */
#define OMNI_WIRE_SPI_OP_BURST_READ       6U /* Read back <=1024 B slice from STM32 SPI burst buffer */
#define OMNI_WIRE_SPI_FLAG_NO_CS          (1U << 0)
#define OMNI_WIRE_SPI_BURST_MAX_BYTES     16384U
#define OMNI_WIRE_SPI_BURST_FLAG_RETRIGGER     (1U << 0)
#define OMNI_WIRE_SPI_BURST_FLAG_SKIP_IDLE_BUS (1U << 1)

typedef struct OMNI_PACKED {
    uint8_t  op;         /* 0=XFER, 1=WRITE, 2=READ, 3=WRITE_READ, 4=CONFIG, 5=BURST_CAPTURE, 6=BURST_READ */
    uint8_t  bus;        /* 1=HW SPI4 (U3 PE11-14), 2/3=HW SPI3 (MOD1 PA15,PB3-5) */
    uint8_t  mode;       /* 0..3: (CPOL<<1)|CPHA */
    uint8_t  baud_div;   /* 0=Div2..7=Div256 */
    int32_t  status;
    uint16_t write_len;
    uint16_t read_len;
    uint16_t timeout_ms;
    uint32_t timestamp;
    uint32_t clock_hz;   /* Target SCK Hz (>0 overrides baud_div) */
    uint16_t flags;      /* OMNI_WIRE_SPI_FLAG_* (0=default auto-CS) */
    char     err_msg[6];
    uint8_t  data[OMNI_WIRE_SPI_MAX_DATA];
} omni_wire_spi_t;

/* 32-byte SPI Burst Capture configuration (WENP_SPI_BurstCfg) */
typedef struct OMNI_PACKED {
    uint32_t total_bytes;     /* Total bytes to capture into burst buffer (1..16384) */
    uint16_t record_size;     /* Fixed record size in bytes (0 = continuous raw byte burst) */
    uint16_t pre_cs_high_ms;  /* Optional idle delay (ms) with CS HIGH before CS LOW (0..500) */
    uint16_t max_skip;        /* Max skipped/non-matching records before aborting with timeout */
    uint16_t match_offset;    /* Byte offset within each record for start/skip pattern match */
    uint8_t  start_len;       /* 0..4 bytes: wait until (rec[off+i] & start_mask[i]) == start_val[i] */
    uint8_t  skip_len;        /* 0..4 bytes: discard records where (rec[off+i] & skip_mask[i]) == skip_val[i] */
    uint8_t  flags;           /* OMNI_WIRE_SPI_BURST_FLAG_* bitmask */
    uint8_t  reserved;
    uint8_t  start_mask[4];   /* Bitmask for start-of-burst trigger pattern */
    uint8_t  start_val[4];    /* Expected masked bytes for start-of-burst trigger */
    uint8_t  skip_mask[4];    /* Bitmask for idle/filler record skip pattern */
    uint8_t  skip_val[4];     /* Expected masked bytes for idle/filler record skip */
} omni_wire_spi_burst_cfg_t;

/* 16-byte SPI Burst Capture result (WENP_SPI_BurstInfo) */
typedef struct OMNI_PACKED {
    uint32_t captured_bytes;  /* Valid bytes stored in STM32 burst buffer */
    uint32_t skipped_records; /* Records discarded while waiting for start or skipping idle */
    uint32_t duration_us;     /* Active SPI clocking time in microseconds */
    uint32_t total_records;   /* Number of records stored (0 for raw byte burst) */
} omni_wire_spi_burst_info_t;

/* 24-byte header + 1024-byte payload = 1048-byte I2C message (WENP_I2C_Msg) */
#define OMNI_WIRE_I2C_MAX_DATA 1024U
#define OMNI_WIRE_I2C_FLAG_10BIT       (1U << 0)
#define OMNI_WIRE_I2C_FLAG_ADDR_HI_SH  1U
#define OMNI_WIRE_I2C_FLAG_MEM_ADDR_8  (1U << 3)
#define OMNI_WIRE_I2C_FLAG_MEM_ADDR_16 (1U << 4)
typedef struct OMNI_PACKED {
    uint8_t  op;         /* 0=WRITE, 1=READ, 2=WRITE_READ, 3=SCAN, 4=PROBE, 5=CONFIG */
    uint8_t  bus;        /* 1=I2C1 (PB6/PB7), 2=I2C2 (PB10/PB11) */
    uint8_t  addr;       /* 7-bit address (or low 8 bits of 10-bit address) */
    uint8_t  flags;      /* OMNI_WIRE_I2C_FLAG_* */
    int32_t  status;
    uint16_t write_len;
    uint16_t read_len;
    uint16_t timeout_ms;
    uint32_t timestamp;
    char     err_msg[6];
    uint8_t  data[OMNI_WIRE_I2C_MAX_DATA];
} omni_wire_i2c_t;

/* 32-byte header + 1024-byte payload = 1056-byte ADC message (WENP_ADC_Msg) */
#define OMNI_WIRE_ADC_MAX_SAMPLES 512U
typedef struct OMNI_PACKED {
    uint8_t  op;             /* 0=READ_RAW, 1=READ_VOLTAGE(mV), 2=BURST_READ, 3=READ_TEMP */
    uint8_t  channel;        /* 1=ADC1 (PC0), 2=ADC2 (PC1), 3=Both */
    int32_t  status;
    uint16_t val1;           /* ADC1 raw/mV (or signed temp*100 for READ_TEMP) */
    uint16_t val2;           /* ADC2 raw/mV (or raw temp sensor value) */
    uint16_t sample_count;   /* Valid samples in data[] */
    uint32_t timestamp;
    uint32_t sample_rate_hz; /* In: target Hz (0=max); Out: actual measured Hz */
    uint32_t duration_us;    /* Out: measured burst capture duration in us */
    uint16_t flags;          /* Reserved (0) */
    char     err_msg[6];
    uint16_t data[OMNI_WIRE_ADC_MAX_SAMPLES];
} omni_wire_adc_t;

/* 22-byte static DAC message (WENP_DAC_Msg) */
typedef struct OMNI_PACKED {
    uint8_t  op;         /* 0=WRITE, 1=READ, 2=START, 3=STOP */
    uint8_t  channel;    /* 1=DAC1 (PA4), 2=DAC2 (PA5), 3=Both */
    int32_t  status;
    uint16_t val1;       /* 12-bit (0..4095) */
    uint16_t val2;       /* 12-bit (0..4095) */
    uint32_t timestamp;
    char     err_msg[8];
} omni_wire_dac_t;

/* 48-byte header + 256x uint16 = 560-byte DAC Waveform message (WENP_DAC_WaveMsg) */
#define OMNI_WIRE_DAC_WAVE_MAX_SAMPLES 256U
typedef struct OMNI_PACKED {
    uint8_t  op;             /* 0=START, 1=STOP, 2=STATUS */
    uint8_t  channel;        /* 1=DAC1 (PA4), 2=DAC2 (PA5), 3=Both */
    uint8_t  shape;          /* 0=DC,1=SINE,2=SQUARE,3=TRIANGLE,4=SAWTOOTH,5=REV_SAW,6=CUSTOM */
    uint8_t  flags;          /* bit0:ACTIVE, bit1:CH1_RUN, bit2:CH2_RUN */
    uint32_t freq_mhz;       /* Frequency in millihertz (1000000 = 1000.000 Hz) */
    uint16_t amp_mv;         /* Peak-to-peak amplitude in mV (0..3300) */
    uint16_t offset_mv;      /* DC center offset in mV (0..3300) */
    uint16_t duty_x10;       /* Square duty cycle in 0.1% (1..999; 0 -> 500) */
    uint16_t phase_deg_x10;  /* Phase offset in 0.1 deg (0..3599) */
    uint32_t duration_ms;    /* 0=continuous, >0=auto-stop after ms */
    uint32_t sample_rate_hz; /* Out: actual TIM6 DDS rate Hz */
    int32_t  status;
    uint32_t timestamp;
    uint16_t sample_count;   /* Custom LUT length (2..256) */
    uint16_t live_val1;      /* Out: live DAC1 register (0..4095) */
    uint16_t live_val2;      /* Out: live DAC2 register (0..4095) */
    uint16_t reserved;
    char     err_msg[8];
    uint16_t samples[OMNI_WIRE_DAC_WAVE_MAX_SAMPLES];
} omni_wire_dac_wave_t;

/* 32-byte header + 128-byte data = 160-byte Mode/FLIR message (WENP_MODE_Msg) */
#define OMNI_WIRE_MODE_MAX_DATA 128U
#define OMNI_FLIR_WIDTH         80U
#define OMNI_FLIR_HEIGHT        60U
#define OMNI_FLIR_CHUNK_ROWS    6U
#define OMNI_FLIR_CHUNK_PIXELS  (OMNI_FLIR_WIDTH * OMNI_FLIR_CHUNK_ROWS) /* 480 */
#define OMNI_FLIR_CHUNK_BYTES   (OMNI_FLIR_CHUNK_PIXELS * 2U)            /* 960 */
#define OMNI_FLIR_NUM_CHUNKS    10U

typedef struct OMNI_PACKED {
    uint8_t  op;          /* 0=GET,1=SET,2=GET_ALL,3=MOD_START,4=MOD_STOP,5=MOD_CAP,6=RESET,7=FLIR_CHUNK */
    uint8_t  periph_id;   /* 0..12, 0xFF=ALL, or chunk_idx 0..9 for op=7 */
    uint8_t  mode;        /* 0=STANDARD (legacy 1 aliases to 0), 2=PYTHON, 3=MODULE */
    uint8_t  module_id;   /* 0=NONE,1=FLIR,2=IMU9250,3=MLX90640,4=OSDP,5=NRF24,6=LCD1602,7=WIEGAND */
    uint16_t period_ms;
    uint16_t data_len;
    int32_t  status;
    uint32_t timestamp;
    uint8_t  flags;       /* bit0: force/fresh capture, bit1: I2C2 bus hint */
    uint8_t  reserved[7];
    char     err_msg[8];
    uint8_t  data[OMNI_WIRE_MODE_MAX_DATA];
} omni_wire_mode_t;

/* 56-byte FLIR module summary report (WENP_FLIR_Report) */
typedef struct OMNI_PACKED {
    uint8_t  initialized;
    uint8_t  cci_online;
    uint8_t  cci_addr;
    uint8_t  source_mode;
    uint16_t valid_packets;
    uint16_t crc_errors;
    uint16_t min_raw;
    uint16_t max_raw;
    uint16_t avg_raw;
    uint16_t center_raw;
    uint8_t  min_x;
    uint8_t  min_y;
    uint8_t  max_x;
    uint8_t  max_y;
    float    min_temp_c;
    float    max_temp_c;
    float    avg_temp_c;
    float    center_temp_c;
    float    fpa_temp_c;
    uint32_t frame_seq;
    uint32_t total_frame_us;
    uint32_t spi_kbps;
    uint32_t timestamp;
} omni_wire_flir_report_t;

OMNI_PACK_END

/* Compile-time wire layout assertions (C11 / C++11) */
#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
  #define OMNI_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#elif defined(__cplusplus) && __cplusplus >= 201103L
  #define OMNI_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
  #define OMNI_STATIC_ASSERT(cond, msg)
#endif

OMNI_STATIC_ASSERT(sizeof(omni_wire_iwled_t)       == 4,    "IWLED must be 4 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_version_t)     == 216,  "WENP_Version_Resp must be 216 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_gpio_t)        == 20,   "WENP_GPIO_Msg must be 20 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_uart_t)        == 1058, "WENP_UART_Msg must be 1058 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_spi_t)         == 1054, "WENP_SPI_Msg must be 1054 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_spi_burst_cfg_t)  == 32, "WENP_SPI_BurstCfg must be 32 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_spi_burst_info_t) == 16, "WENP_SPI_BurstInfo must be 16 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_i2c_t)         == 1048, "WENP_I2C_Msg must be 1048 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_adc_t)         == 1056, "WENP_ADC_Msg must be 1056 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_dac_t)         == 22,   "WENP_DAC_Msg must be 22 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_dac_wave_t)    == 560,  "WENP_DAC_WaveMsg must be 560 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_mode_t)        == 160,  "WENP_MODE_Msg must be 160 bytes");
OMNI_STATIC_ASSERT(sizeof(omni_wire_flir_report_t) == 56,   "WENP_FLIR_Report must be 56 bytes");

#ifdef __cplusplus
}
#endif

#endif /* OMNI_ZPROTO_DEFS_H */
