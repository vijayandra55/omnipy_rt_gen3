#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
  #ifndef _WIN32_WINNT
    #define _WIN32_WINNT 0x0600
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
  #endif
  #ifndef _DEFAULT_SOURCE
    #define _DEFAULT_SOURCE
  #endif
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "omni_transparent.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <errno.h>

#if defined(_WIN32) || defined(WIN32)
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #include <windows.h>
  typedef SOCKET           test_sock_t;
  typedef CRITICAL_SECTION test_mutex_t;
  typedef HANDLE           test_thread_t;
  typedef DWORD            test_thread_ret_t;
  #define TEST_THREAD_CC   WINAPI
  #define TEST_THREAD_OK   0UL
  #define TEST_INV_SOCK    INVALID_SOCKET
  #define TEST_SEND_FLAGS  0
  static inline void test_close_sock(test_sock_t s) { closesocket(s); }
  static inline void test_mutex_init(test_mutex_t *m) { InitializeCriticalSection(m); }
  static inline void test_mutex_lock(test_mutex_t *m) { EnterCriticalSection(m); }
  static inline void test_mutex_unlock(test_mutex_t *m) { LeaveCriticalSection(m); }
  static inline void test_mutex_destroy(test_mutex_t *m) { DeleteCriticalSection(m); }
  static inline bool test_thread_start(test_thread_t *t, DWORD (WINAPI *fn)(LPVOID), void *arg) {
      *t = CreateThread(NULL, 0, fn, arg, 0, NULL);
      return (*t != NULL);
  }
  static inline void test_thread_join(test_thread_t t) {
      if (t) { WaitForSingleObject(t, INFINITE); CloseHandle(t); }
  }
  static inline int test_poll_read(test_sock_t s, int timeout_ms) {
      fd_set rfds;
      FD_ZERO(&rfds);
      FD_SET(s, &rfds);
      struct timeval tv;
      tv.tv_sec  = timeout_ms / 1000;
      tv.tv_usec = (timeout_ms % 1000) * 1000;
      return select(0, &rfds, NULL, NULL, &tv);
  }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <unistd.h>
  #include <poll.h>
  #include <pthread.h>
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  typedef int             test_sock_t;
  typedef pthread_mutex_t test_mutex_t;
  typedef pthread_t       test_thread_t;
  typedef void *          test_thread_ret_t;
  #define TEST_THREAD_CC
  #define TEST_THREAD_OK  NULL
  #define TEST_INV_SOCK   (-1)
  #define TEST_SEND_FLAGS MSG_NOSIGNAL
  static inline void test_close_sock(test_sock_t s) { close(s); }
  static inline void test_mutex_init(test_mutex_t *m) { pthread_mutex_init(m, NULL); }
  static inline void test_mutex_lock(test_mutex_t *m) { pthread_mutex_lock(m); }
  static inline void test_mutex_unlock(test_mutex_t *m) { pthread_mutex_unlock(m); }
  static inline void test_mutex_destroy(test_mutex_t *m) { pthread_mutex_destroy(m); }
  static inline bool test_thread_start(test_thread_t *t, void *(*fn)(void *), void *arg) {
      return pthread_create(t, NULL, fn, arg) == 0;
  }
  static inline void test_thread_join(test_thread_t t) { pthread_join(t, NULL); }
  static inline int test_poll_read(test_sock_t s, int timeout_ms) {
      struct pollfd pfd = { s, POLLIN, 0 };
      return poll(&pfd, 1, timeout_ms);
  }
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

/* ============================================================================
 * Minimal Test Harness Macros
 * ============================================================================ */

static int g_tests_run    = 0;
static int g_tests_failed = 0;

#define EXPECT_TRUE(cond) do { \
    g_tests_run++; \
    if (!(cond)) { \
        fprintf(stderr, "  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_tests_failed++; \
    } \
} while (0)

#define EXPECT_EQ_INT(a, b) do { \
    long long _a = (long long)(a), _b = (long long)(b); \
    g_tests_run++; \
    if (_a != _b) { \
        fprintf(stderr, "  [FAIL] %s:%d: %s (%lld) != %s (%lld)\n", \
                __FILE__, __LINE__, #a, _a, #b, _b); \
        g_tests_failed++; \
    } \
} while (0)

#define EXPECT_EQ_U32(a, b) do { \
    uint32_t _a = (uint32_t)(a), _b = (uint32_t)(b); \
    g_tests_run++; \
    if (_a != _b) { \
        fprintf(stderr, "  [FAIL] %s:%d: %s (0x%08X) != %s (0x%08X)\n", \
                __FILE__, __LINE__, #a, (unsigned)_a, #b, (unsigned)_b); \
        g_tests_failed++; \
    } \
} while (0)

#define EXPECT_NEAR(a, b, tol) do { \
    double _a = (double)(a), _b = (double)(b), _t = (double)(tol); \
    g_tests_run++; \
    if (fabs(_a - _b) > _t) { \
        fprintf(stderr, "  [FAIL] %s:%d: |%s (%f) - %s (%f)| > %f\n", \
                __FILE__, __LINE__, #a, _a, #b, _b, _t); \
        g_tests_failed++; \
    } \
} while (0)

/* ============================================================================
 * Mock Simulated Hardware attached to Wiegand GPIO Port:
 *   Mode 0: Plain Wiegand GPIO
 *   Mode 1: Simulated ARM CoreSight SWD Target (STM32F429 Cortex-M4)
 *   Mode 2: Simulated 2-TAP IEEE 1149.1 JTAG Chain
 * ============================================================================ */

typedef enum {
    MOCK_GPIO_PLAIN = 0,
    MOCK_GPIO_SWD   = 1,
    MOCK_GPIO_JTAG  = 2
} mock_gpio_attach_t;

/* Simulated ARM CoreSight SWD Target State Machine */
typedef struct {
    enum {
        SWD_ST_IDLE = 0,
        SWD_ST_REQ_BITS,
        SWD_ST_TRN_H2T,
        SWD_ST_ACK,
        SWD_ST_RDATA,
        SWD_ST_RPAR,
        SWD_ST_TRN_T2H_AFTER_R,
        SWD_ST_TRN_T2H_BEFORE_W,
        SWD_ST_WDATA,
        SWD_ST_WPAR
    } state;
    uint32_t ones_run;
    uint8_t  req_byte;
    uint8_t  bit_idx;
    uint8_t  ap_ndp;
    uint8_t  rnw;
    uint8_t  reg_addr;
    uint32_t shift_word;
    uint8_t  shift_par;
    uint8_t  drive_bit;

    /* DP / AP / Memory state */
    uint32_t dp_ctrl_stat;
    uint32_t dp_select;
    uint32_t dp_rdbuff;
    uint32_t ap_csw;
    uint32_t ap_tar;
    uint32_t sram[64];       /* 0x20000000 .. 0x200000FF */
    uint32_t dhcsr;
    uint32_t dcrsr;
    uint32_t dcrdr;
    uint32_t demcr;
    uint32_t core_regs[16];
} mock_swd_target_t;

/* Simulated 2-TAP IEEE 1149.1 JTAG Chain */
typedef enum {
    TAP_TLR = 0, TAP_RTI,
    TAP_SEL_DR, TAP_CAP_DR, TAP_SH_DR, TAP_EX1_DR, TAP_PAU_DR, TAP_EX2_DR, TAP_UPD_DR,
    TAP_SEL_IR, TAP_CAP_IR, TAP_SH_IR, TAP_EX1_IR, TAP_PAU_IR, TAP_EX2_IR, TAP_UPD_IR
} jtag_tap_state_t;

typedef struct {
    jtag_tap_state_t st;
    uint64_t         ir_shift;
    uint64_t         ir_latched;
    uint64_t         dr_shift;
    uint64_t         dr_reg;
    uint8_t          tdo_out;
} mock_jtag_chain_t;

static uint8_t swd_parity32(uint32_t v)
{
    v ^= v >> 16; v ^= v >> 8; v ^= v >> 4; v ^= v >> 2; v ^= v >> 1;
    return (uint8_t)(v & 1U);
}

static void mock_swd_reset(mock_swd_target_t *s)
{
    memset(s, 0, sizeof(*s));
    s->state        = SWD_ST_IDLE;
    s->drive_bit    = 1U;
    s->dhcsr        = 0x00010000UL; /* S_REGRDY set */
    s->core_regs[0] = 0x11223344UL;
    s->core_regs[13]= 0x20020000UL;
    s->core_regs[15]= 0x08000180UL;
}

static uint32_t mock_swd_mem_read(mock_swd_target_t *s, uint32_t addr)
{
    if (addr == OMNI_CM_CPUID) return 0x410FC241UL; /* Cortex-M4 r0p1 */
    if (addr == OMNI_CM_DHCSR) return s->dhcsr | (1UL << 16);
    if (addr == OMNI_CM_DCRDR) return s->dcrdr;
    if (addr == OMNI_CM_DEMCR) return s->demcr;
    if (addr >= 0x20000000UL && addr < 0x20000100UL) {
        return s->sram[(addr - 0x20000000UL) / 4U];
    }
    return 0xA5A55A5AUL;
}

static void mock_swd_mem_write(mock_swd_target_t *s, uint32_t addr, uint32_t val)
{
    if (addr == OMNI_CM_DHCSR) {
        s->dhcsr = (val & 0x0000FFFFUL) | (1UL << 16);
        if (val & 2U) s->dhcsr |= (1UL << 17); /* S_HALT */
    } else if (addr == OMNI_CM_DEMCR) {
        s->demcr = val;
    } else if (addr == OMNI_CM_DCRDR) {
        s->dcrdr = val;
    } else if (addr == OMNI_CM_DCRSR) {
        uint8_t r = (uint8_t)(val & 0x0FU);
        if (val & (1UL << 16)) {
            s->core_regs[r] = s->dcrdr;
        } else {
            s->dcrdr = s->core_regs[r];
        }
    } else if (addr >= 0x20000000UL && addr < 0x20000100UL) {
        s->sram[(addr - 0x20000000UL) / 4U] = val;
    }
}

static uint32_t mock_swd_perform_read(mock_swd_target_t *s)
{
    if (!s->ap_ndp) {
        switch (s->reg_addr) {
        case OMNI_DP_REG_DPIDR:     return 0x2BA01477UL; /* STM32F4 SW-DP */
        case OMNI_DP_REG_CTRL_STAT: return s->dp_ctrl_stat | ((s->dp_ctrl_stat & 0x50000000UL) << 1);
        case OMNI_DP_REG_RDBUFF:    return s->dp_rdbuff;
        default:                    return 0U;
        }
    } else {
        uint32_t prev = s->dp_rdbuff;
        uint8_t bank  = (uint8_t)(s->dp_select & 0xF0U);
        uint8_t full  = (uint8_t)(bank | (s->reg_addr & 0x0CU));
        if (full == OMNI_AP_REG_IDR)      s->dp_rdbuff = 0x24770011UL; /* AHB-AP */
        else if (full == OMNI_AP_REG_CSW) s->dp_rdbuff = s->ap_csw;
        else if (full == OMNI_AP_REG_TAR) s->dp_rdbuff = s->ap_tar;
        else if (full == OMNI_AP_REG_DRW) s->dp_rdbuff = mock_swd_mem_read(s, s->ap_tar);
        else                              s->dp_rdbuff = 0U;
        return prev;
    }
}

static void mock_swd_perform_write(mock_swd_target_t *s, uint32_t val)
{
    if (!s->ap_ndp) {
        if (s->reg_addr == OMNI_DP_REG_CTRL_STAT) s->dp_ctrl_stat = val;
        else if (s->reg_addr == OMNI_DP_REG_SELECT) s->dp_select = val;
    } else {
        uint8_t bank = (uint8_t)(s->dp_select & 0xF0U);
        uint8_t full = (uint8_t)(bank | (s->reg_addr & 0x0CU));
        if (full == OMNI_AP_REG_CSW)      s->ap_csw = val;
        else if (full == OMNI_AP_REG_TAR) s->ap_tar = val;
        else if (full == OMNI_AP_REG_DRW) mock_swd_mem_write(s, s->ap_tar, val);
    }
}

/*
 * Advance mock SWD target on each SWCLK rising edge.
 * Note: omni_swd reads SWDIO BEFORE raising SWCLK! So `drive_bit` must hold
 * the bit for the NEXT host read cycle immediately after the preceding rising edge.
 */
static void mock_swd_on_swclk_rise(mock_swd_target_t *s, uint8_t swdio_in, bool host_drives)
{
    if (host_drives && swdio_in) s->ones_run++;
    else if (host_drives)        s->ones_run = 0;

    if (s->ones_run >= 50U) {
        s->state = SWD_ST_IDLE;
        s->drive_bit = 1U;
        return;
    }

    switch (s->state) {
    case SWD_ST_IDLE:
        if (host_drives && swdio_in == 1U) {
            s->req_byte = 1U;
            s->bit_idx  = 1U;
            s->state    = SWD_ST_REQ_BITS;
        }
        break;
    case SWD_ST_REQ_BITS:
        if (swdio_in) s->req_byte |= (uint8_t)(1U << s->bit_idx);
        s->bit_idx++;
        if (s->bit_idx == 8U) {
            /* Validate Start=1, Stop=0, Park=1 and parity */
            uint8_t ap_ndp = (s->req_byte >> 1) & 1U;
            uint8_t rnw    = (s->req_byte >> 2) & 1U;
            uint8_t a2     = (s->req_byte >> 3) & 1U;
            uint8_t a3     = (s->req_byte >> 4) & 1U;
            uint8_t par    = (s->req_byte >> 5) & 1U;
            uint8_t stop   = (s->req_byte >> 6) & 1U;
            uint8_t park   = (s->req_byte >> 7) & 1U;
            if (stop == 0U && park == 1U && par == ((ap_ndp ^ rnw ^ a2 ^ a3) & 1U)) {
                s->ap_ndp   = ap_ndp;
                s->rnw      = rnw;
                s->reg_addr = (uint8_t)((a2 << 2) | (a3 << 3));
                s->state    = SWD_ST_TRN_H2T;
            } else {
                s->state = SWD_ST_IDLE;
            }
        }
        break;
    case SWD_ST_TRN_H2T:
        /* Turnaround clock complete -> present ACK bit 0 (ACK_OK = 0b001 -> bit0=1) */
        s->bit_idx   = 0U;
        s->drive_bit = 1U; /* ACK bit 0 */
        s->state     = SWD_ST_ACK;
        break;
    case SWD_ST_ACK:
        /* Host just sampled ACK bit `bit_idx` before this rising edge */
        s->bit_idx++;
        if (s->bit_idx < 3U) {
            s->drive_bit = 0U; /* ACK bits 1 and 2 are 0 for OK=001 */
        } else {
            if (s->rnw) {
                s->shift_word = mock_swd_perform_read(s);
                s->shift_par  = swd_parity32(s->shift_word);
                s->bit_idx    = 0U;
                s->drive_bit  = (uint8_t)(s->shift_word & 1U);
                s->state      = SWD_ST_RDATA;
            } else {
                s->shift_word = 0U;
                s->bit_idx    = 0U;
                s->state      = SWD_ST_TRN_T2H_BEFORE_W;
            }
        }
        break;
    case SWD_ST_RDATA:
        s->bit_idx++;
        if (s->bit_idx < 32U) {
            s->drive_bit = (uint8_t)((s->shift_word >> s->bit_idx) & 1U);
        } else {
            s->drive_bit = s->shift_par;
            s->state     = SWD_ST_RPAR;
        }
        break;
    case SWD_ST_RPAR:
        s->drive_bit = 1U;
        s->state     = SWD_ST_TRN_T2H_AFTER_R;
        break;
    case SWD_ST_TRN_T2H_AFTER_R:
        s->state = SWD_ST_IDLE;
        break;
    case SWD_ST_TRN_T2H_BEFORE_W:
        s->shift_word = 0U;
        s->bit_idx    = 0U;
        s->state      = SWD_ST_WDATA;
        break;
    case SWD_ST_WDATA:
        if (swdio_in) s->shift_word |= (1UL << s->bit_idx);
        s->bit_idx++;
        if (s->bit_idx == 32U) s->state = SWD_ST_WPAR;
        break;
    case SWD_ST_WPAR:
        if (swdio_in == swd_parity32(s->shift_word)) {
            mock_swd_perform_write(s, s->shift_word);
        }
        s->state = SWD_ST_IDLE;
        break;
    }
}

/* Mock 2-TAP JTAG Chain: TAP0 = 0x4BA00477 (ARM CoreSight), TAP1 = 0x06419041 (STM32F429) */
static void mock_jtag_reset(mock_jtag_chain_t *j)
{
    memset(j, 0, sizeof(*j));
    j->st = TAP_TLR;
    j->ir_latched = 0x0EU; /* IDCODE */
    j->dr_reg     = 0x12345678ULL;
}

static void mock_jtag_on_tck_rise(mock_jtag_chain_t *j, uint8_t tms, uint8_t tdi)
{
    /* Sample/shift actions occur in current state at TCK rising edge;
     * per IEEE 1149.1, TDO changes only on TCK FALLING edge! */
    switch (j->st) {
    case TAP_TLR:
        j->ir_latched = 0x0EU;
        break;
    case TAP_CAP_IR:
        j->ir_shift = 0x05ULL; /* IEEE 1149.1 mandates LSBs = 01 */
        break;
    case TAP_SH_IR:
        j->ir_shift = (j->ir_shift >> 1) | ((uint64_t)(tdi & 1U) << 7);
        break;
    case TAP_UPD_IR:
        j->ir_latched = j->ir_shift & 0xFFULL;
        break;
    case TAP_CAP_DR:
        if (j->ir_latched == 0x0EU) {
            /* 64-bit concatenated IDCODE chain: TAP0 low 32b, TAP1 high 32b */
            j->dr_shift = ((uint64_t)0x06419041UL << 32) | (uint64_t)0x4BA00477UL;
        } else {
            j->dr_shift = j->dr_reg;
        }
        break;
    case TAP_SH_DR:
        j->dr_shift = (j->dr_shift >> 1) | ((uint64_t)(tdi & 1U) << 63);
        break;
    case TAP_UPD_DR:
        if (j->ir_latched != 0x0EU) {
            j->dr_reg = j->dr_shift >> 32; /* last 32 bits shifted into 64-bit register */
        }
        break;
    default:
        break;
    }

    /* Update next state per IEEE 1149.1 FSM */
    static const jtag_tap_state_t next_tms0[16] = {
        TAP_RTI, TAP_RTI,
        TAP_CAP_DR, TAP_SH_DR, TAP_SH_DR, TAP_PAU_DR, TAP_PAU_DR, TAP_SH_DR, TAP_RTI,
        TAP_CAP_IR, TAP_SH_IR, TAP_SH_IR, TAP_PAU_IR, TAP_PAU_IR, TAP_SH_IR, TAP_RTI
    };
    static const jtag_tap_state_t next_tms1[16] = {
        TAP_TLR, TAP_SEL_DR,
        TAP_SEL_IR, TAP_EX1_DR, TAP_EX1_DR, TAP_UPD_DR, TAP_EX2_DR, TAP_UPD_DR, TAP_SEL_DR,
        TAP_TLR,    TAP_EX1_IR, TAP_EX1_IR, TAP_UPD_IR, TAP_EX2_IR, TAP_UPD_IR, TAP_SEL_DR
    };
    j->st = tms ? next_tms1[j->st] : next_tms0[j->st];
}

static void mock_jtag_on_tck_fall(mock_jtag_chain_t *j)
{
    /* Per IEEE 1149.1: TDO updates on TCK falling edge */
    if (j->st == TAP_SH_IR)      j->tdo_out = (uint8_t)(j->ir_shift & 1ULL);
    else if (j->st == TAP_SH_DR) j->tdo_out = (uint8_t)(j->dr_shift & 1ULL);
}

/* ============================================================================
 * Mock OmniPy STM32F429 Board State (shared by UDP & TCP Z-Protocol Servers)
 * ============================================================================ */

typedef struct {
    test_mutex_t       mtx;
    volatile int       stop;
    uint16_t           udp_port;
    uint16_t           tcp_port;
    test_sock_t        udp_fd;
    test_sock_t        tcp_fd;
    test_thread_t      udp_thr;
    test_thread_t      tcp_thr;

    /* Simulated board peripheral state */
    uint8_t            board_mode;
    uint8_t            leds[6];
    uint8_t            relay_k1;
    uint8_t            buzzer;
    uint8_t            gpio_dir[10];
    uint8_t            gpio_val[10];
    mock_gpio_attach_t gpio_attach;
    mock_swd_target_t  swd;
    mock_jtag_chain_t  jtag;

    /* SPI Burst RX buffer */
    uint8_t            spi_burst_buf[OMNI_WIRE_SPI_BURST_MAX_BYTES];
    uint32_t           spi_burst_len;

    /* USART1 & USART2 (RS485) loopback FIFOs */
    uint8_t            usart1_buf[2048];
    size_t             usart1_len;
    uint32_t           usart1_baud;
    uint8_t            rs485_buf[2048];
    size_t             rs485_len;
    uint8_t            rs485_mode;

    /* I2C1 & I2C2 mock slave register banks */
    uint8_t            i2c1_regs[256];
    uint16_t           i2c1_reg16;
    uint8_t            i2c2_regs[256];

    /* DAC1 & DAC2 + Wavegen */
    uint16_t           dac_val[2];
    uint8_t            dac_wave_active;
    uint8_t            dac_wave_ch_mask;
    uint8_t            dac_wave_shape;
    uint32_t           dac_wave_freq_mhz;
    uint16_t           dac_wave_lut_len;
} mock_board_t;

static void mock_board_init(mock_board_t *b)
{
    memset(b, 0, sizeof(*b));
    test_mutex_init(&b->mtx);
    b->udp_fd = TEST_INV_SOCK;
    b->tcp_fd = TEST_INV_SOCK;
    b->usart1_baud = 115200U;
    b->i2c1_regs[0x75] = 0x71U; /* MPU9250 WHO_AM_I */
    b->i2c1_reg16      = 0x0006U; /* FLIR CCI STATUS ready */
    b->i2c2_regs[0x00] = 0x42U;
    mock_swd_reset(&b->swd);
    mock_jtag_reset(&b->jtag);
}

static size_t mock_handle_z_cmd(mock_board_t *b, uint16_t cmd,
                                const uint8_t *req_pay, uint16_t req_len,
                                uint8_t *resp_pay, size_t resp_cap)
{
    test_mutex_lock(&b->mtx);
    size_t rlen = 0;

    switch (cmd) {
    case OMNI_CMD_VERSION: {
        omni_wire_version_t v;
        memset(&v, 0, sizeof(v));
        snprintf(v.full_string, sizeof(v.full_string), "OmniPy-Mock-STM32F429 v1.4.2 (v105C)");
        snprintf(v.version, sizeof(v.version), "1.4.2");
        snprintf(v.cpu, sizeof(v.cpu), "STM32F429VIT6");
        v.verMajor = 1; v.verMinor = 4; v.verBgFix = 2; v.verBldNm = 105;
        rlen = sizeof(v);
        if (rlen <= resp_cap) memcpy(resp_pay, &v, rlen);
        break;
    }

    case OMNI_CMD_LED: {
        omni_wire_iwled_t m = {0, 0, 0, 0};
        if (req_len >= sizeof(m)) memcpy(&m, req_pay, sizeof(m));
        if (m.ledNum < 6U) {
            if (m.ledVal == 0U || m.ledVal == 1U) b->leds[m.ledNum] = m.ledVal;
            else if (m.ledVal == 2U) b->leds[m.ledNum] ^= 1U;
            m.ledVal = b->leds[m.ledNum];
        }
        rlen = sizeof(m);
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_RELAY: {
        omni_wire_iwled_t m = {0, 0, 0, 0};
        if (req_len >= sizeof(m)) memcpy(&m, req_pay, sizeof(m));
        if (m.ledVal == 0U || m.ledVal == 1U) b->relay_k1 = m.ledVal;
        else if (m.ledVal == 2U) b->relay_k1 ^= 1U;
        m.ledVal = b->relay_k1;
        rlen = sizeof(m);
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_BUZZER: {
        omni_wire_iwled_t m = {0, 0, 0, 0};
        if (req_len >= sizeof(m)) memcpy(&m, req_pay, sizeof(m));
        b->buzzer = m.ledVal;
        rlen = sizeof(m);
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_GPIO_DIR:
    case OMNI_CMD_GPIO_READ:
    case OMNI_CMD_GPIO_WRITE: {
        omni_wire_gpio_t m;
        memset(&m, 0, sizeof(m));
        if (req_len >= sizeof(m)) memcpy(&m, req_pay, sizeof(m));
        if (m.gpio_id >= 10U) {
            m.status = -1;
            snprintf(m.err_msg, sizeof(m.err_msg), "BADPIN");
        } else {
            uint8_t id = m.gpio_id;
            if (cmd == OMNI_CMD_GPIO_DIR) {
                b->gpio_dir[id] = m.dir;
                m.status = 0;
            } else if (cmd == OMNI_CMD_GPIO_WRITE) {
                uint8_t prev = b->gpio_val[id];
                if (m.val == 2U) b->gpio_val[id] ^= 1U;
                else             b->gpio_val[id] = m.val ? 1U : 0U;

                if (b->gpio_attach == MOCK_GPIO_SWD && id == OMNI_GPIO_WD0) {
                    if (prev == 0U && b->gpio_val[id] == 1U) {
                        bool host_out = (b->gpio_dir[OMNI_GPIO_WD1] == OMNI_GPIO_DIR_OUTPUT);
                        mock_swd_on_swclk_rise(&b->swd, b->gpio_val[OMNI_GPIO_WD1], host_out);
                    }
                } else if (b->gpio_attach == MOCK_GPIO_JTAG && id == OMNI_GPIO_WD0) {
                    if (prev == 0U && b->gpio_val[id] == 1U) {
                        mock_jtag_on_tck_rise(&b->jtag, b->gpio_val[OMNI_GPIO_WD1],
                                              b->gpio_val[OMNI_GPIO_RED_LED]);
                    } else if (prev == 1U && b->gpio_val[id] == 0U) {
                        mock_jtag_on_tck_fall(&b->jtag);
                    }
                }
                m.val    = b->gpio_val[id];
                m.status = 0;
            } else { /* READ */
                if (b->gpio_attach == MOCK_GPIO_SWD && id == OMNI_GPIO_WD1 &&
                    b->gpio_dir[id] != OMNI_GPIO_DIR_OUTPUT) {
                    m.val = b->swd.drive_bit;
                } else if (b->gpio_attach == MOCK_GPIO_JTAG && id == OMNI_GPIO_GRN_LED) {
                    m.val = b->jtag.tdo_out;
                } else {
                    m.val = b->gpio_val[id];
                }
                m.status = 0;
            }
        }
        rlen = sizeof(m);
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_WR_TTL_UART1:
    case OMNI_CMD_RD_TTL_UART1: {
        omni_wire_uart_t m;
        memset(&m, 0, sizeof(m));
        size_t cpy = (req_len < sizeof(m)) ? req_len : sizeof(m);
        memcpy(&m, req_pay, cpy);
        if (m.op == 0U) { /* WRITE -> loop back into RX buffer */
            uint16_t n = m.write_len;
            if (n > OMNI_WIRE_UART_MAX_DATA) n = OMNI_WIRE_UART_MAX_DATA;
            size_t avail_space = sizeof(b->usart1_buf) - b->usart1_len;
            if (n > avail_space) n = (uint16_t)avail_space;
            memcpy(b->usart1_buf + b->usart1_len, m.data, n);
            b->usart1_len += n;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data);
        } else if (m.op == 1U) { /* READ */
            uint16_t want = m.read_len;
            if (want > OMNI_WIRE_UART_MAX_DATA) want = OMNI_WIRE_UART_MAX_DATA;
            uint16_t n = (b->usart1_len < want) ? (uint16_t)b->usart1_len : want;
            if (n > 0) {
                memcpy(m.data, b->usart1_buf, n);
                memmove(b->usart1_buf, b->usart1_buf + n, b->usart1_len - n);
                b->usart1_len -= n;
            }
            m.read_len = n;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data) + n;
        } else if (m.op == 2U) { /* CONFIG */
            b->usart1_baud = m.baud;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data);
        } else if (m.op == 3U) { /* AVAIL */
            m.read_len = (uint16_t)b->usart1_len;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data);
        } else if (m.op == 4U) { /* FLUSH */
            b->usart1_len = 0;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data);
        }
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_WR_RS485:
    case OMNI_CMD_RD_RS485: {
        omni_wire_uart_t m;
        memset(&m, 0, sizeof(m));
        size_t cpy = (req_len < sizeof(m)) ? req_len : sizeof(m);
        memcpy(&m, req_pay, cpy);
        if (m.op == 0U) { /* WRITE -> simulate remote Modbus/RS485 reply by echoing XOR 0x01 */
            uint16_t n = m.write_len;
            if (n > OMNI_WIRE_UART_MAX_DATA) n = OMNI_WIRE_UART_MAX_DATA;
            b->rs485_len = 0;
            for (uint16_t i = 0; i < n && i < sizeof(b->rs485_buf); i++) {
                b->rs485_buf[i] = (uint8_t)(m.data[i] ^ 0x01U);
            }
            b->rs485_len = n;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data);
        } else if (m.op == 1U) { /* READ */
            uint16_t want = m.read_len;
            if (want > OMNI_WIRE_UART_MAX_DATA) want = OMNI_WIRE_UART_MAX_DATA;
            uint16_t n = (b->rs485_len < want) ? (uint16_t)b->rs485_len : want;
            if (n > 0) {
                memcpy(m.data, b->rs485_buf, n);
                memmove(b->rs485_buf, b->rs485_buf + n, b->rs485_len - n);
                b->rs485_len -= n;
            }
            m.read_len = n;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data) + n;
        } else if (m.op == 2U || m.op == 4U || m.op == 7U) {
            if (m.op == 4U) b->rs485_len = 0;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data);
        } else if (m.op == 3U) {
            m.read_len = (uint16_t)b->rs485_len;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data);
        } else if (m.op == 5U) { /* SET_MODE */
            b->rs485_mode = m.ext.osdp.mode;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data);
        } else if (m.op == 6U) { /* GET_MODE */
            m.ext.osdp.mode = b->rs485_mode;
            m.status = 0;
            rlen = offsetof(omni_wire_uart_t, data);
        }
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_SPI: {
        omni_wire_spi_t m;
        memset(&m, 0, sizeof(m));
        size_t cpy = (req_len < sizeof(m)) ? req_len : sizeof(m);
        memcpy(&m, req_pay, cpy);
        m.status = 0;
        if (m.op == 0U) { /* XFER: invert every byte to verify MOSI->MISO roundtrip */
            for (uint16_t i = 0; i < m.write_len && i < OMNI_WIRE_SPI_MAX_DATA; i++) {
                m.data[i] = (uint8_t)(m.data[i] ^ 0x5AU);
            }
            m.read_len = m.write_len;
            rlen = offsetof(omni_wire_spi_t, data) + m.read_len;
        } else if (m.op == 2U) { /* READ */
            for (uint16_t i = 0; i < m.read_len && i < OMNI_WIRE_SPI_MAX_DATA; i++) {
                m.data[i] = (uint8_t)(0xA0U + (i & 0x0FU));
            }
            rlen = offsetof(omni_wire_spi_t, data) + m.read_len;
        } else if (m.op == 3U) { /* WRITE_READ: return JEDEC-like ID based on bus */
            for (uint16_t i = 0; i < m.read_len && i < OMNI_WIRE_SPI_MAX_DATA; i++) {
                m.data[i] = (uint8_t)((m.bus == 3U ? 0x30U : 0x40U) + i);
            }
            rlen = offsetof(omni_wire_spi_t, data) + m.read_len;
        } else if (m.op == OMNI_WIRE_SPI_OP_BURST_CAPTURE) {
            omni_wire_spi_burst_cfg_t bcfg;
            memset(&bcfg, 0, sizeof(bcfg));
            if (m.write_len >= sizeof(bcfg)) memcpy(&bcfg, m.data, sizeof(bcfg));
            if (bcfg.total_bytes == 0U || bcfg.total_bytes > OMNI_WIRE_SPI_BURST_MAX_BYTES) {
                m.status = -4;
                rlen = offsetof(omni_wire_spi_t, data);
            } else {
                for (uint32_t i = 0; i < bcfg.total_bytes; i++) {
                    b->spi_burst_buf[i] = (uint8_t)((i * 7U + 0x13U) & 0xFFU);
                }
                if (bcfg.record_size >= 4U) {
                    uint32_t nrec = bcfg.total_bytes / bcfg.record_size;
                    for (uint32_t r = 0; r < nrec; r++) {
                        uint8_t *rp = b->spi_burst_buf + r * bcfg.record_size;
                        rp[0] = 0x00U;
                        rp[1] = (uint8_t)(r & 0xFFU);
                    }
                }
                b->spi_burst_len = bcfg.total_bytes;
                omni_wire_spi_burst_info_t binfo;
                binfo.captured_bytes  = bcfg.total_bytes;
                binfo.skipped_records = 3U;
                binfo.duration_us     = 18500U;
                binfo.total_records   = (bcfg.record_size > 0U) ? (bcfg.total_bytes / bcfg.record_size) : 0U;
                memcpy(m.data, &binfo, sizeof(binfo));
                m.read_len = (uint16_t)sizeof(binfo);
                rlen = offsetof(omni_wire_spi_t, data) + sizeof(binfo);
            }
        } else if (m.op == OMNI_WIRE_SPI_OP_BURST_READ) {
            uint32_t off = (uint32_t)m.data[0] | ((uint32_t)m.data[1] << 8) |
                           ((uint32_t)m.data[2] << 16) | ((uint32_t)m.data[3] << 24);
            if (off >= b->spi_burst_len || m.read_len > OMNI_WIRE_SPI_MAX_DATA) {
                m.status = -4;
                m.read_len = 0U;
                rlen = offsetof(omni_wire_spi_t, data);
            } else {
                uint32_t avail = b->spi_burst_len - off;
                uint16_t n = (m.read_len <= avail) ? m.read_len : (uint16_t)avail;
                memcpy(m.data, b->spi_burst_buf + off, n);
                m.read_len = n;
                rlen = offsetof(omni_wire_spi_t, data) + n;
            }
        } else {
            rlen = offsetof(omni_wire_spi_t, data);
        }
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_I2C: {
        omni_wire_i2c_t m;
        memset(&m, 0, sizeof(m));
        size_t cpy = (req_len < sizeof(m)) ? req_len : sizeof(m);
        memcpy(&m, req_pay, cpy);
        m.status = 0;
        if (m.op == 3U) { /* SCAN */
            if (m.bus == 1U) {
                m.data[0] = 0x2AU; m.data[1] = 0x33U; m.data[2] = 0x68U;
                m.read_len = 3U;
            } else {
                m.data[0] = 0x33U; m.data[1] = 0x48U;
                m.read_len = 2U;
            }
            rlen = offsetof(omni_wire_i2c_t, data) + m.read_len;
        } else if (m.op == 4U) { /* PROBE */
            bool ok = (m.bus == 1U && (m.addr == 0x2AU || m.addr == 0x33U || m.addr == 0x68U)) ||
                      (m.bus == 2U && (m.addr == 0x33U || m.addr == 0x48U));
            m.status = ok ? 0 : -1;
            rlen = offsetof(omni_wire_i2c_t, data);
        } else if (m.op == 0U) { /* WRITE */
            if (m.bus == 1U && m.write_len == 2U) {
                b->i2c1_regs[m.data[0]] = m.data[1];
            } else if (m.bus == 1U && m.write_len == 4U) {
                b->i2c1_reg16 = (uint16_t)(((uint16_t)m.data[2] << 8) | m.data[3]);
            } else if (m.bus == 2U && m.write_len == 2U) {
                b->i2c2_regs[m.data[0]] = m.data[1];
            }
            rlen = offsetof(omni_wire_i2c_t, data);
        } else if (m.op == 2U) { /* WRITE_READ */
            if (m.bus == 1U && m.write_len == 1U && m.read_len == 1U) {
                m.data[0] = b->i2c1_regs[m.data[0]];
            } else if (m.bus == 1U && m.write_len == 2U && m.read_len == 2U) {
                m.data[0] = (uint8_t)(b->i2c1_reg16 >> 8);
                m.data[1] = (uint8_t)(b->i2c1_reg16 & 0xFFU);
            } else if (m.bus == 2U && m.write_len == 1U && m.read_len == 1U) {
                m.data[0] = b->i2c2_regs[m.data[0]];
            } else {
                for (uint16_t i = 0; i < m.read_len; i++) m.data[i] = (uint8_t)(0xC0U + i);
            }
            rlen = offsetof(omni_wire_i2c_t, data) + m.read_len;
        } else if (m.op == 1U) { /* READ */
            for (uint16_t i = 0; i < m.read_len; i++) m.data[i] = (uint8_t)(0xD0U + i);
            rlen = offsetof(omni_wire_i2c_t, data) + m.read_len;
        } else { /* CONFIG */
            rlen = offsetof(omni_wire_i2c_t, data);
        }
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_GET_ADC: {
        omni_wire_adc_t m;
        memset(&m, 0, sizeof(m));
        size_t cpy = (req_len < sizeof(m)) ? req_len : sizeof(m);
        memcpy(&m, req_pay, cpy);
        m.status = 0;
        if (m.op == 0U) { /* RAW */
            m.val1 = 2048U; /* ~1.65V */
            m.val2 = 1024U; /* ~0.825V */
            rlen = offsetof(omni_wire_adc_t, data);
        } else if (m.op == 1U) { /* mV */
            m.val1 = 1650U;
            m.val2 = 825U;
            rlen = offsetof(omni_wire_adc_t, data);
        } else if (m.op == 2U) { /* BURST */
            uint16_t n = m.sample_count;
            if (n == 0 || n > OMNI_WIRE_ADC_MAX_SAMPLES) n = 16U;
            if (m.channel == 3U) {
                for (uint16_t i = 0; i + 1U < n; i += 2U) {
                    m.data[i]     = (uint16_t)(1000U + i);
                    m.data[i + 1] = (uint16_t)(2000U + i);
                }
            } else {
                uint16_t base = (m.channel == 1U) ? 1500U : 2500U;
                for (uint16_t i = 0; i < n; i++) m.data[i] = (uint16_t)(base + i);
            }
            m.sample_count = n;
            uint32_t rate = m.sample_rate_hz ? m.sample_rate_hz : 100000U;
            m.sample_rate_hz = rate;
            m.duration_us    = (uint32_t)(((uint64_t)n * 1000000ULL) / rate);
            rlen = offsetof(omni_wire_adc_t, data) + (size_t)n * sizeof(uint16_t);
        } else if (m.op == 3U) { /* INTERNAL TEMP */
            m.val1 = 3650U; /* 36.50 C */
            m.val2 = 1120U;
            rlen = offsetof(omni_wire_adc_t, data);
        }
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_DAC: {
        omni_wire_dac_t m;
        memset(&m, 0, sizeof(m));
        if (req_len >= sizeof(m)) memcpy(&m, req_pay, sizeof(m));
        if (m.op == 0U) { /* WRITE */
            if (m.channel & 1U) b->dac_val[0] = m.val1 & 0x0FFFU;
            if (m.channel & 2U) b->dac_val[1] = m.val2 & 0x0FFFU;
        }
        m.val1   = b->dac_val[0];
        m.val2   = b->dac_val[1];
        m.status = 0;
        rlen = sizeof(m);
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_DAC_WAVE: {
        omni_wire_dac_wave_t m;
        memset(&m, 0, sizeof(m));
        size_t cpy = (req_len < sizeof(m)) ? req_len : sizeof(m);
        memcpy(&m, req_pay, cpy);
        if (m.op == 0U) { /* START */
            b->dac_wave_active   = 1U;
            b->dac_wave_ch_mask |= (m.channel & 3U);
            b->dac_wave_shape    = m.shape;
            b->dac_wave_freq_mhz = m.freq_mhz;
            b->dac_wave_lut_len  = m.sample_count;
        } else if (m.op == 1U) { /* STOP */
            b->dac_wave_ch_mask &= (uint8_t)(~(m.channel & 3U));
            if (b->dac_wave_ch_mask == 0U) b->dac_wave_active = 0U;
        }
        m.flags          = (uint8_t)((b->dac_wave_active ? 1U : 0U) |
                                     ((b->dac_wave_ch_mask & 1U) ? 2U : 0U) |
                                     ((b->dac_wave_ch_mask & 2U) ? 4U : 0U));
        m.shape          = b->dac_wave_shape;
        m.freq_mhz       = b->dac_wave_freq_mhz;
        m.sample_rate_hz = 50000U;
        m.live_val1      = b->dac_val[0];
        m.live_val2      = b->dac_val[1];
        m.status         = 0;
        rlen = offsetof(omni_wire_dac_wave_t, samples);
        memcpy(resp_pay, &m, rlen);
        break;
    }

    case OMNI_CMD_PERIPH_MODE: {
        omni_wire_mode_t m;
        memset(&m, 0, sizeof(m));
        size_t cpy = (req_len < sizeof(m)) ? req_len : sizeof(m);
        memcpy(&m, req_pay, cpy);
        if (m.op == 0U) { /* GET */
            m.mode   = b->board_mode;
            m.status = 0;
            rlen = offsetof(omni_wire_mode_t, data);
            memcpy(resp_pay, &m, rlen);
        } else if (m.op == 1U) { /* SET */
            b->board_mode = m.mode;
            m.status      = 0;
            rlen = offsetof(omni_wire_mode_t, data);
            memcpy(resp_pay, &m, rlen);
        } else if (m.op == 7U) { /* FLIR_FRAME_CHUNK */
            uint8_t chunk = m.periph_id;
            m.status      = 0;
            m.mode        = 1U;
            m.period_ms   = 77U; /* frame_seq */
            m.data_len    = OMNI_FLIR_CHUNK_BYTES;
            m.reserved[0] = 2U;  /* Lepton 2.5 */
            m.reserved[1] = 1U;  /* vospi_live */
            m.reserved[2] = OMNI_FLIR_WIDTH;
            m.reserved[3] = OMNI_FLIR_HEIGHT;
            uint16_t fpa_dk = 30315U; /* 30.00 C */
            m.reserved[4] = (uint8_t)(fpa_dk & 0xFFU);
            m.reserved[5] = (uint8_t)(fpa_dk >> 8);
            memcpy(resp_pay, &m, 32U);
            uint8_t *dst = resp_pay + 32U;
            for (uint32_t i = 0; i < OMNI_FLIR_CHUNK_PIXELS; i++) {
                uint32_t idx = (uint32_t)chunk * OMNI_FLIR_CHUNK_PIXELS + i;
                uint16_t px  = (uint16_t)(29500U + (idx % 200U)); /* ~21.85..23.84 C in cK */
                dst[2U * i]      = (uint8_t)(px & 0xFFU);
                dst[2U * i + 1U] = (uint8_t)(px >> 8);
            }
            rlen = 32U + OMNI_FLIR_CHUNK_BYTES;
        }
        break;
    }

    default:
        break;
    }

    test_mutex_unlock(&b->mtx);
    return rlen;
}

static size_t build_mock_z_resp(uint8_t *out, uint16_t cmd, uint16_t mid,
                                const uint8_t *pay, uint16_t pay_len)
{
    uint16_t body_len  = (uint16_t)(8U + pay_len);
    uint16_t total_len = (uint16_t)(8U + body_len);
    out[8]  = (uint8_t)(cmd & 0xFFU);
    out[9]  = (uint8_t)(cmd >> 8);
    uint16_t icomm = OMNI_ICOMM_UNICAST | OMNI_ICOMM_ZLAYER | OMNI_ICOMM_RESPONSE;
    out[10] = (uint8_t)(icomm & 0xFFU);
    out[11] = (uint8_t)(icomm >> 8);
    out[12] = (uint8_t)(pay_len & 0xFFU);
    out[13] = (uint8_t)(pay_len >> 8);
    out[14] = 0;
    out[15] = 0;
    if (pay_len > 0) memcpy(out + 16, pay, pay_len);
    uint16_t crc = omni_zproto_crc16(out + 8, body_len);
    out[0] = OMNI_Z_HEADER_BYTE;
    out[1] = OMNI_Z_PKT_NORMAL;
    out[2] = (uint8_t)(mid >> 8);
    out[3] = (uint8_t)(mid & 0xFFU);
    out[4] = (uint8_t)(crc >> 8);
    out[5] = (uint8_t)(crc & 0xFFU);
    out[6] = (uint8_t)(total_len >> 8);
    out[7] = (uint8_t)(total_len & 0xFFU);
    return total_len;
}

static test_thread_ret_t TEST_THREAD_CC mock_udp_thread(void *arg)
{
    mock_board_t *b = (mock_board_t *)arg;
    uint8_t rx[2048], pay[1400], tx[1500];
    uint16_t resp_mid = 1;

    while (!b->stop) {
        if (test_poll_read(b->udp_fd, 20) <= 0) continue;

        struct sockaddr_in cli;
        socklen_t clen = sizeof(cli);
        int n = (int)recvfrom(b->udp_fd, (char *)rx, (int)sizeof(rx), 0, (struct sockaddr *)&cli, &clen);
        if (n < 8 || rx[0] != OMNI_Z_HEADER_BYTE) continue;
        if (rx[1] == OMNI_Z_PKT_ACK) continue;
        if (rx[1] != OMNI_Z_PKT_NORMAL || n < 16) continue;

        uint16_t mid   = (uint16_t)(((uint16_t)rx[2] << 8) | rx[3]);
        uint16_t crc   = (uint16_t)(((uint16_t)rx[4] << 8) | rx[5]);
        uint16_t plen  = (uint16_t)(((uint16_t)rx[6] << 8) | rx[7]);
        if (plen > (uint16_t)n || plen < 16U) continue;
        if (omni_zproto_crc16(rx + 8, plen - 8U) != crc) continue;

        /* Send Z-Layer ACK first */
        uint8_t ack[8] = { OMNI_Z_HEADER_BYTE, OMNI_Z_PKT_ACK, rx[2], rx[3], rx[4], rx[5], rx[6], rx[7] };
        (void)sendto(b->udp_fd, (const char *)ack, (int)sizeof(ack), 0, (struct sockaddr *)&cli, clen);

        uint16_t cmd     = (uint16_t)((uint16_t)rx[8] | ((uint16_t)rx[9] << 8));
        uint16_t req_len = (uint16_t)((uint16_t)rx[12] | ((uint16_t)rx[13] << 8));
        size_t rlen      = mock_handle_z_cmd(b, cmd, rx + 16, req_len, pay, sizeof(pay));
        size_t tlen      = build_mock_z_resp(tx, cmd, resp_mid++, pay, (uint16_t)rlen);
        (void)mid;
        (void)sendto(b->udp_fd, (const char *)tx, (int)tlen, 0, (struct sockaddr *)&cli, clen);
    }
    return TEST_THREAD_OK;
}

static bool tcp_send_all(test_sock_t fd, const uint8_t *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        int n = (int)send(fd, (const char *)(buf + sent), (int)(len - sent), TEST_SEND_FLAGS);
        if (n <= 0) return false;
        sent += (size_t)n;
    }
    return true;
}

static test_thread_ret_t TEST_THREAD_CC mock_tcp_thread(void *arg)
{
    mock_board_t *b = (mock_board_t *)arg;
    uint8_t pay[1400], tx[1500];
    uint16_t resp_mid = 1;

    while (!b->stop) {
        if (test_poll_read(b->tcp_fd, 20) <= 0) continue;

        test_sock_t cli = accept(b->tcp_fd, NULL, NULL);
        if (cli == TEST_INV_SOCK) continue;
        int nodelay = 1;
        setsockopt(cli, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));

        uint8_t buf[4096];
        size_t blen = 0;
        while (!b->stop) {
            int pr = test_poll_read(cli, 20);
            if (pr == 0) continue;
            if (pr < 0) break;
            int n = (int)recv(cli, (char *)(buf + blen), (int)(sizeof(buf) - blen), 0);
            if (n <= 0) break;
            blen += (size_t)n;

            while (blen >= 8U) {
                if (buf[0] != OMNI_Z_HEADER_BYTE) {
                    memmove(buf, buf + 1, blen - 1);
                    blen--;
                    continue;
                }
                if (buf[1] == OMNI_Z_PKT_ACK) {
                    memmove(buf, buf + 8, blen - 8);
                    blen -= 8;
                    continue;
                }
                uint16_t crc  = (uint16_t)(((uint16_t)buf[4] << 8) | buf[5]);
                uint16_t plen = (uint16_t)(((uint16_t)buf[6] << 8) | buf[7]);
                if (blen < plen) break;

                if (omni_zproto_crc16(buf + 8, plen - 8U) == crc) {
                    uint8_t ack[8] = { OMNI_Z_HEADER_BYTE, OMNI_Z_PKT_ACK,
                                       buf[2], buf[3], buf[4], buf[5], buf[6], buf[7] };
                    (void)tcp_send_all(cli, ack, sizeof(ack));

                    uint16_t cmd     = (uint16_t)((uint16_t)buf[8] | ((uint16_t)buf[9] << 8));
                    uint16_t req_len = (uint16_t)((uint16_t)buf[12] | ((uint16_t)buf[13] << 8));
                    size_t rlen      = mock_handle_z_cmd(b, cmd, buf + 16, req_len, pay, sizeof(pay));
                    size_t tlen      = build_mock_z_resp(tx, cmd, resp_mid++, pay, (uint16_t)rlen);
                    (void)tcp_send_all(cli, tx, tlen);
                }
                memmove(buf, buf + plen, blen - plen);
                blen -= plen;
            }
        }
        test_close_sock(cli);
    }
    return TEST_THREAD_OK;
}

static bool mock_board_start(mock_board_t *b)
{
    mock_board_init(b);

    /* Ephemeral UDP socket */
    b->udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (b->udp_fd == TEST_INV_SOCK) return false;
    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family      = AF_INET;
    sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sin.sin_port        = 0;
    if (bind(b->udp_fd, (struct sockaddr *)&sin, sizeof(sin)) != 0) return false;
    socklen_t slen = sizeof(sin);
    getsockname(b->udp_fd, (struct sockaddr *)&sin, &slen);
    b->udp_port = ntohs(sin.sin_port);

    /* Ephemeral TCP socket */
    b->tcp_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (b->tcp_fd == TEST_INV_SOCK) return false;
    int one = 1;
    setsockopt(b->tcp_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof(one));
    sin.sin_port = 0;
    if (bind(b->tcp_fd, (struct sockaddr *)&sin, sizeof(sin)) != 0) return false;
    if (listen(b->tcp_fd, 4) != 0) return false;
    slen = sizeof(sin);
    getsockname(b->tcp_fd, (struct sockaddr *)&sin, &slen);
    b->tcp_port = ntohs(sin.sin_port);

    if (!test_thread_start(&b->udp_thr, mock_udp_thread, b)) return false;
    if (!test_thread_start(&b->tcp_thr, mock_tcp_thread, b)) return false;
    return true;
}

static void mock_board_stop(mock_board_t *b)
{
    b->stop = 1;
    test_thread_join(b->udp_thr);
    test_thread_join(b->tcp_thr);
    if (b->udp_fd != TEST_INV_SOCK) test_close_sock(b->udp_fd);
    if (b->tcp_fd != TEST_INV_SOCK) test_close_sock(b->tcp_fd);
    test_mutex_destroy(&b->mtx);
}

/* ============================================================================
 * Mock JLayer v1 Remote JTAG TCP Server
 * ============================================================================ */

typedef struct {
    volatile int  stop;
    test_sock_t   listen_fd;
    uint16_t      port;
    test_thread_t thr;
    uint8_t      flash[4096];
    uint8_t      sram[1024];
    uint32_t     pc;
    uint32_t     halted;
} mock_jlayer_srv_t;

static void put_le16_m(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put_le32_m(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint16_t get_le16_m(const uint8_t *p) { return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t get_le32_m(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool recv_exact_m(test_sock_t fd, uint8_t *buf, size_t len, volatile int *stop)
{
    size_t got = 0;
    while (got < len && !(*stop)) {
        int pr = test_poll_read(fd, 20);
        if (pr == 0) continue;
        if (pr < 0) return false;
        int n = (int)recv(fd, (char *)(buf + got), (int)(len - got), 0);
        if (n <= 0) return false;
        got += (size_t)n;
    }
    return got == len;
}

static void jl_send_resp(test_sock_t fd, uint16_t cmd, uint16_t seq, const uint8_t *pay, uint32_t len)
{
    uint8_t hdr[16];
    hdr[0] = 'J'; hdr[1] = 'L'; hdr[2] = 1U; hdr[3] = 0x01U; /* RESPONSE */
    put_le16_m(hdr + 4, cmd);
    put_le16_m(hdr + 6, seq);
    put_le32_m(hdr + 8, len);
    put_le32_m(hdr + 12, len ? omni_crc32_ieee(pay, len) : 0U);
    (void)tcp_send_all(fd, hdr, 16);
    if (len > 0) (void)tcp_send_all(fd, pay, len);
}

static void pack_mock_regs(mock_jlayer_srv_t *s, uint8_t out[96])
{
    memset(out, 0, 96);
    put_le32_m(out + 13 * 4, 0x20020000UL);
    put_le32_m(out + 14 * 4, 0x08000121UL);
    put_le32_m(out + 15 * 4, s->pc);
    put_le32_m(out + 64, 0x01000000UL); /* xPSR */
    put_le32_m(out + 68, 0x20020000UL); /* MSP */
    put_le32_m(out + 84, 0xBF00BF00UL); /* NOP */
    put_le32_m(out + 88, s->halted);
    put_le32_m(out + 92, s->halted ? 1U : 0U);
}

static test_thread_ret_t TEST_THREAD_CC mock_jlayer_thread(void *arg)
{
    mock_jlayer_srv_t *s = (mock_jlayer_srv_t *)arg;
    while (!s->stop) {
        if (test_poll_read(s->listen_fd, 20) <= 0) continue;
        test_sock_t cli = accept(s->listen_fd, NULL, NULL);
        if (cli == TEST_INV_SOCK) continue;
        int nodelay = 1;
        setsockopt(cli, IPPROTO_TCP, TCP_NODELAY, (const char *)&nodelay, sizeof(nodelay));

        while (!s->stop) {
            uint8_t hdr[16];
            if (!recv_exact_m(cli, hdr, 16, &s->stop)) break;
            if (hdr[0] != 'J' || hdr[1] != 'L') break;
            uint16_t cmd = get_le16_m(hdr + 4);
            uint16_t seq = get_le16_m(hdr + 6);
            uint32_t len = get_le32_m(hdr + 8);
            uint8_t *pay = len ? (uint8_t *)malloc(len) : NULL;
            if (len && (!pay || !recv_exact_m(cli, pay, len, &s->stop))) { free(pay); break; }

            if (cmd == 0x0001U) {
                const char *r = "PONG";
                jl_send_resp(cli, cmd, seq, (const uint8_t *)r, (uint32_t)strlen(r));
            } else if (cmd == 0x0002U) {
                const char *r = "STM32F429VIT6 Flash=2MB SRAM=256KB";
                jl_send_resp(cli, cmd, seq, (const uint8_t *)r, (uint32_t)strlen(r));
            } else if (cmd == 0x0003U) {
                const char *r = "TAP0=0x4BA00477 (ARM) TAP1=0x06419041 (STM32F429)";
                jl_send_resp(cli, cmd, seq, (const uint8_t *)r, (uint32_t)strlen(r));
            } else if (cmd == 0x0010U) { /* ERASE */
                memset(s->flash, 0xFF, sizeof(s->flash));
                jl_send_resp(cli, cmd, seq, NULL, 0);
            } else if (cmd == 0x0011U && len >= 4U) { /* FLASH_WRITE */
                uint32_t addr = get_le32_m(pay);
                uint32_t off  = (addr >= 0x08000000UL) ? (addr - 0x08000000UL) : addr;
                uint32_t n    = len - 4U;
                if (off + n <= sizeof(s->flash)) memcpy(s->flash + off, pay + 4, n);
                jl_send_resp(cli, cmd, seq, NULL, 0);
            } else if (cmd == 0x0012U && len >= 8U) { /* FLASH_VERIFY */
                uint32_t addr = get_le32_m(pay);
                uint32_t n    = get_le32_m(pay + 4);
                uint32_t off  = (addr >= 0x08000000UL) ? (addr - 0x08000000UL) : addr;
                uint32_t crc  = (off + n <= sizeof(s->flash)) ? omni_crc32_ieee(s->flash + off, n) : 0U;
                uint8_t out[4]; put_le32_m(out, crc);
                jl_send_resp(cli, cmd, seq, out, 4);
            } else if (cmd == 0x0013U && len >= 8U) { /* FLASH_READ */
                uint32_t addr = get_le32_m(pay);
                uint32_t n    = get_le32_m(pay + 4);
                uint32_t off  = (addr >= 0x08000000UL) ? (addr - 0x08000000UL) : addr;
                if (off + n <= sizeof(s->flash)) jl_send_resp(cli, cmd, seq, s->flash + off, n);
                else jl_send_resp(cli, cmd, seq, NULL, 0);
            } else if (cmd == 0x0014U) { /* FLASH_RESTORE */
                jl_send_resp(cli, cmd, seq, NULL, 0);
            } else if (cmd == 0x0020U) { /* CPU_HALT */
                s->halted = 1U;
                uint8_t regs[96]; pack_mock_regs(s, regs);
                jl_send_resp(cli, cmd, seq, regs, 96);
            } else if (cmd == 0x0021U) { /* CPU_RUN */
                s->halted = 0U;
                jl_send_resp(cli, cmd, seq, NULL, 0);
            } else if (cmd == 0x0022U) { /* CPU_RESET */
                s->pc     = 0x08000100UL;
                s->halted = (len >= 1U && pay[0]) ? 1U : 0U;
                uint8_t regs[96]; pack_mock_regs(s, regs);
                jl_send_resp(cli, cmd, seq, regs, 96);
            } else if (cmd == 0x0023U && len >= 4U) { /* CPU_STEP */
                uint32_t cnt = get_le32_m(pay);
                s->pc += cnt * 2U;
                s->halted = 1U;
                uint8_t regs[96]; pack_mock_regs(s, regs);
                jl_send_resp(cli, cmd, seq, regs, 96);
            } else if (cmd == 0x0024U) { /* CPU_REGS */
                uint8_t regs[96]; pack_mock_regs(s, regs);
                jl_send_resp(cli, cmd, seq, regs, 96);
            } else if (cmd == 0x0030U || cmd == 0x0032U) { /* BP_SET / BP_CLEAR */
                jl_send_resp(cli, cmd, seq, NULL, 0);
            } else if (cmd == 0x0040U && len >= 8U) { /* MEM_READ */
                uint32_t addr = get_le32_m(pay);
                uint32_t n    = get_le32_m(pay + 4);
                uint32_t off  = (addr >= 0x20000000UL) ? (addr - 0x20000000UL) : 0U;
                if (off + n <= sizeof(s->sram)) jl_send_resp(cli, cmd, seq, s->sram + off, n);
                else jl_send_resp(cli, cmd, seq, NULL, 0);
            } else if (cmd == 0x0041U && len >= 4U) { /* MEM_WRITE */
                uint32_t addr = get_le32_m(pay);
                uint32_t off  = (addr >= 0x20000000UL) ? (addr - 0x20000000UL) : 0U;
                uint32_t n    = len - 4U;
                if (off + n <= sizeof(s->sram)) memcpy(s->sram + off, pay + 4, n);
                jl_send_resp(cli, cmd, seq, NULL, 0);
            }
            free(pay);
        }
        test_close_sock(cli);
    }
    return TEST_THREAD_OK;
}

static bool mock_jlayer_start(mock_jlayer_srv_t *s)
{
    memset(s, 0, sizeof(*s));
    memset(s->flash, 0xFF, sizeof(s->flash));
    s->pc = 0x08000100UL;
    s->listen_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (s->listen_fd == TEST_INV_SOCK) return false;
    int one = 1;
    setsockopt(s->listen_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof(one));
    struct sockaddr_in sin;
    memset(&sin, 0, sizeof(sin));
    sin.sin_family      = AF_INET;
    sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sin.sin_port        = 0;
    if (bind(s->listen_fd, (struct sockaddr *)&sin, sizeof(sin)) != 0) return false;
    if (listen(s->listen_fd, 4) != 0) return false;
    socklen_t slen = sizeof(sin);
    getsockname(s->listen_fd, (struct sockaddr *)&sin, &slen);
    s->port = ntohs(sin.sin_port);
    return test_thread_start(&s->thr, mock_jlayer_thread, s);
}

static void mock_jlayer_stop(mock_jlayer_srv_t *s)
{
    s->stop = 1;
    test_thread_join(s->thr);
    if (s->listen_fd != TEST_INV_SOCK) test_close_sock(s->listen_fd);
}

/* ============================================================================
 * Test Suites
 * ============================================================================ */

static void test_pure_codecs_and_helpers(void)
{
    printf("[1/4] Pure unit tests (codecs, prescalers, CRC, IDCODE)...\n");

    /* IEEE CRC32 standard test vector */
    const uint8_t vec[] = "123456789";
    EXPECT_EQ_U32(omni_crc32_ieee(vec, 9), 0xCBF43926UL);

    /* Z-Protocol CRC16 */
    const uint8_t zb[] = { 1, 2, 3, 4 };
    EXPECT_EQ_INT(omni_zproto_crc16(zb, 4), (OMNI_Z_CRC_SEED + 10) & 0xFFFFU);

    /* SPI3 (42 MHz APB1) & SPI4 (84 MHz APB2) prescaler math */
    uint32_t actual = 0;
    uint8_t div3 = omni_spi_calc_prescaler(OMNI_SPI3_PCLK_HZ, 5250000U, &actual);
    EXPECT_EQ_INT(div3, OMNI_SPI_DIV_8);
    EXPECT_EQ_U32(actual, 5250000U);

    uint8_t div4 = omni_spi_calc_prescaler(OMNI_SPI4_PCLK_HZ, 10500000U, &actual);
    EXPECT_EQ_INT(div4, OMNI_SPI_DIV_8);
    EXPECT_EQ_U32(actual, 10500000U);

    /* Wiegand-26 */
    uint64_t w26 = omni_wiegand_encode_26(142U, 45678U);
    omni_wiegand_card_t card;
    EXPECT_TRUE(omni_wiegand_decode_26(w26, &card));
    EXPECT_TRUE(card.parity_ok);
    EXPECT_EQ_U32(card.facility_code, 142U);
    EXPECT_EQ_U32(card.card_number, 45678U);
    /* Corrupt 1 bit -> parity MUST fail */
    EXPECT_TRUE(!omni_wiegand_decode_26(w26 ^ (1ULL << 10), &card));

    /* Wiegand-34 */
    uint64_t w34 = omni_wiegand_encode_34(0x1234U, 0xABCDU);
    EXPECT_TRUE(omni_wiegand_decode_34(w34, &card));
    EXPECT_EQ_U32(card.facility_code, 0x1234U);
    EXPECT_EQ_U32(card.card_number, 0xABCDU);
    EXPECT_TRUE(!omni_wiegand_decode_34(w34 ^ 1ULL, &card));

    /* Wiegand-35 Corporate 1000 */
    uint64_t w35 = omni_wiegand_encode_35_corp1000(0x3ABU, 0x54321UL);
    EXPECT_TRUE(omni_wiegand_decode_35_corp1000(w35, &card));
    EXPECT_EQ_U32(card.facility_code, 0x3ABU);
    EXPECT_EQ_U32(card.card_number, 0x54321UL);
    EXPECT_TRUE(!omni_wiegand_decode_35_corp1000(w35 ^ (1ULL << 34), &card));

    /* Wiegand-37 H10304 */
    uint64_t w37 = omni_wiegand_encode_37(0x55AAU, 0x3ABCDUL);
    EXPECT_TRUE(omni_wiegand_decode_37(w37, &card));
    EXPECT_EQ_U32(card.facility_code, 0x55AAU);
    EXPECT_EQ_U32(card.card_number, 0x3ABCDUL);
    EXPECT_TRUE(!omni_wiegand_decode_37(w37 ^ (1ULL << 5), &card));

    /* Auto-decode dispatcher */
    EXPECT_TRUE(omni_wiegand_decode(w26, 26U, &card));
    EXPECT_EQ_U32(card.card_number, 45678U);

    /* JTAG IDCODE decoder */
    omni_jtag_idcode_t id;
    omni_jtag_decode_idcode(0x4BA00477UL, &id);
    EXPECT_EQ_U32(id.version, 4U);
    EXPECT_EQ_U32(id.part_number, 0xBA00U);
    EXPECT_EQ_U32(id.manufacturer_id, 0x23BU);
    EXPECT_TRUE(strstr(omni_jtag_vendor_name(id.manufacturer_id), "ARM") != NULL);
}

static void run_all_peripherals_over_transport(omni_device_t *dev, mock_board_t *board, const char *label)
{
    printf("  -> Exercising all peripherals over %s...\n", label);

    /* Version & Mode */
    char ver[128] = {0};
    EXPECT_EQ_INT(omni_get_version(dev, ver, sizeof(ver)), OMNI_OK);
    EXPECT_TRUE(strstr(ver, "STM32F429") != NULL);

    EXPECT_EQ_INT(omni_set_board_mode(dev, OMNI_MODE_PYTHON), OMNI_OK);
    omni_board_mode_t bm = OMNI_MODE_STANDARD;
    EXPECT_EQ_INT(omni_get_board_mode(dev, &bm), OMNI_OK);
    EXPECT_EQ_INT(bm, OMNI_MODE_PYTHON);
    EXPECT_EQ_INT(omni_set_board_mode(dev, OMNI_MODE_STANDARD), OMNI_OK);
    EXPECT_EQ_INT(omni_get_board_mode(dev, &bm), OMNI_OK);
    EXPECT_EQ_INT(bm, OMNI_MODE_STANDARD);

    /* LED & Buzzer */
    uint8_t lst = 0;
    EXPECT_EQ_INT(omni_led_set(dev, 2U, 1U, &lst), OMNI_OK);
    EXPECT_EQ_INT(lst, 1U);
    EXPECT_EQ_INT(omni_led_set(dev, 2U, 2U, &lst), OMNI_OK);
    EXPECT_EQ_INT(lst, 0U);
    EXPECT_EQ_INT(omni_buzzer_set(dev, 1U), OMNI_OK);
    EXPECT_EQ_INT(omni_buzzer_set(dev, 0U), OMNI_OK);

    /* GPIO (Wiegand Port J4/J3 ONLY: pins 0..5) */
    board->gpio_attach = MOCK_GPIO_PLAIN;
    EXPECT_EQ_INT(omni_gpio_set_dir(dev, (omni_gpio_pin_t)6, OMNI_GPIO_DIR_OUTPUT), OMNI_ERR_INVALID_ARG);
    EXPECT_EQ_INT(omni_gpio_write(dev, (omni_gpio_pin_t)9, OMNI_GPIO_HIGH, NULL), OMNI_ERR_INVALID_ARG);
    EXPECT_EQ_INT(omni_gpio_read(dev, (omni_gpio_pin_t)6, &lst), OMNI_ERR_INVALID_ARG);

    for (int p = 0; p < OMNI_GPIO_PIN_COUNT; p++) {
        EXPECT_EQ_INT(omni_gpio_set_dir(dev, (omni_gpio_pin_t)p, OMNI_GPIO_DIR_OUTPUT), OMNI_OK);
        EXPECT_EQ_INT(omni_gpio_write(dev, (omni_gpio_pin_t)p, (p & 1) ? OMNI_GPIO_HIGH : OMNI_GPIO_LOW, NULL), OMNI_OK);
    }
    uint8_t mask = 0;
    EXPECT_EQ_INT(omni_gpio_read_port_mask(dev, &mask), OMNI_OK);
    EXPECT_EQ_INT(mask, 0x2AU); /* bits 1, 3, 5 HIGH */
    EXPECT_EQ_INT(omni_gpio_toggle(dev, OMNI_GPIO_WD0, &lst), OMNI_OK);
    EXPECT_EQ_INT(lst, 1U);

    /* MOD1 Expansion Header GPIO (IDs 6..9) */
    EXPECT_EQ_INT(omni_mod1_gpio_write(dev, (omni_mod1_gpio_pin_t)0, OMNI_GPIO_HIGH, NULL), OMNI_ERR_INVALID_ARG);
    EXPECT_EQ_INT(omni_mod1_gpio_set_dir(dev, OMNI_MOD1_GPIO_VSYNC, OMNI_GPIO_DIR_INPUT_PULLDOWN), OMNI_OK);
    EXPECT_EQ_INT(omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_CS, OMNI_GPIO_HIGH, &lst), OMNI_OK);
    EXPECT_EQ_INT(lst, 1U);
    EXPECT_EQ_INT(omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_PWDN, OMNI_GPIO_HIGH, NULL), OMNI_OK);
    EXPECT_EQ_INT(omni_mod1_gpio_write(dev, OMNI_MOD1_GPIO_RESET, OMNI_GPIO_HIGH, NULL), OMNI_OK);
    EXPECT_EQ_INT(omni_mod1_gpio_read(dev, OMNI_MOD1_GPIO_RESET, &lst), OMNI_OK);
    EXPECT_EQ_INT(lst, 1U);

    /* USART1 TTL UART (PA9/PA10 on K3) */
    EXPECT_EQ_INT(omni_usart1_open(dev, 921600U, 8, 1, OMNI_UART_PARITY_NONE), OMNI_OK);
    EXPECT_EQ_INT(omni_usart1_flush(dev), OMNI_OK);
    EXPECT_EQ_INT(omni_usart1_write_str(dev, "Hello-USART1"), OMNI_OK);
    uint16_t avail = 0;
    EXPECT_EQ_INT(omni_usart1_available(dev, &avail), OMNI_OK);
    EXPECT_EQ_INT(avail, 12);
    uint8_t rxu[32] = {0};
    size_t rdn = 0;
    EXPECT_EQ_INT(omni_usart1_read(dev, rxu, sizeof(rxu), 100, &rdn), OMNI_OK);
    EXPECT_EQ_INT(rdn, 12);
    EXPECT_TRUE(memcmp(rxu, "Hello-USART1", 12) == 0);
    EXPECT_EQ_INT(omni_usart1_loopback_test(dev, 115200U), OMNI_OK);

    /* RS485 USART2 (PD5/PD6 on J2) + OSDP */
    EXPECT_EQ_INT(omni_rs485_usart2_open(dev, 19200U, 8, 1, OMNI_UART_PARITY_EVEN), OMNI_OK);
    const uint8_t mb_req[] = { 0x01, 0x03, 0x00, 0x00, 0x00, 0x02 };
    uint8_t mb_rsp[16] = {0};
    size_t mb_n = 0;
    EXPECT_EQ_INT(omni_rs485_usart2_transact(dev, mb_req, sizeof(mb_req), mb_rsp, sizeof(mb_rsp), 100, &mb_n), OMNI_OK);
    EXPECT_EQ_INT(mb_n, (int)sizeof(mb_req));
    EXPECT_EQ_INT(mb_rsp[0], 0x00);
    EXPECT_EQ_INT(mb_rsp[1], 0x02);
    EXPECT_EQ_INT(omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_OSDP_MASTER, 0U, true, 9600U), OMNI_OK);
    omni_rs485_mode_t rmode = OMNI_RS485_MODE_NORMAL;
    EXPECT_EQ_INT(omni_rs485_usart2_get_mode(dev, &rmode), OMNI_OK);
    EXPECT_EQ_INT(rmode, OMNI_RS485_MODE_OSDP_MASTER);
    EXPECT_EQ_INT(omni_rs485_usart2_osdp_cmd(dev, 0x60U, NULL, 0), OMNI_OK);
    EXPECT_EQ_INT(omni_rs485_usart2_set_mode(dev, OMNI_RS485_MODE_NORMAL, 0U, true, 9600U), OMNI_OK);

    /* Relay K1 (PD7 / J6) */
    omni_relay_state_t rstate = OMNI_RELAY_OPEN;
    EXPECT_EQ_INT(omni_relay_k1_on(dev), OMNI_OK);
    EXPECT_EQ_INT(omni_relay_k1_get_state(dev, &rstate), OMNI_OK);
    EXPECT_EQ_INT(rstate, OMNI_RELAY_CLOSED);
    EXPECT_EQ_INT(omni_relay_k1_toggle(dev, &rstate), OMNI_OK);
    EXPECT_EQ_INT(rstate, OMNI_RELAY_OPEN);
    EXPECT_EQ_INT(omni_relay_k1_pulse_ms(dev, 5U), OMNI_OK);
    EXPECT_EQ_INT(omni_relay_k1_get_state(dev, &rstate), OMNI_OK);
    EXPECT_EQ_INT(rstate, OMNI_RELAY_OPEN);

    /* SPI3 (MOD1/J10/J11, APB1 42 MHz) & SPI4 (U3, APB2 84 MHz) */
    omni_spi3_t spi3;
    EXPECT_EQ_INT(omni_spi3_open(&spi3, dev, OMNI_SPI_MODE_3, 5250000U), OMNI_OK);
    EXPECT_EQ_U32(spi3.actual_clock_hz, 5250000U);
    const uint8_t stx[4] = { 0x11, 0x22, 0x33, 0x44 };
    uint8_t srx[4] = {0};
    EXPECT_EQ_INT(omni_spi3_xfer(&spi3, stx, srx, 4), OMNI_OK);
    EXPECT_EQ_INT(srx[0], 0x11 ^ 0x5A);
    EXPECT_EQ_INT(srx[3], 0x44 ^ 0x5A);
    EXPECT_EQ_INT(omni_spi3_write_read(&spi3, stx, 1, srx, 3), OMNI_OK);
    EXPECT_EQ_INT(srx[0], 0x30);

    /* SPI3 Framed Burst Capture + Readback (60 x 164 = 9840 B) */
    omni_spi_burst_cfg_t bcfg;
    memset(&bcfg, 0, sizeof(bcfg));
    bcfg.total_bytes    = 60U * 164U;
    bcfg.record_size    = 164U;
    bcfg.pre_cs_high_ms = 0U;
    bcfg.max_skip       = 1500U;
    bcfg.start_len      = 2U;
    bcfg.start_mask[0]  = 0x0FU; bcfg.start_mask[1] = 0xFFU;
    bcfg.skip_len       = 1U;
    bcfg.skip_mask[0]   = 0x0FU; bcfg.skip_val[0]   = 0x0FU;
    bcfg.flags          = OMNI_SPI_BURST_FLAG_RETRIGGER | OMNI_SPI_BURST_FLAG_SKIP_IDLE_BUS;
    omni_spi_burst_info_t spi_binfo;
    uint32_t bts = 0;
    EXPECT_EQ_INT(omni_spi3_burst_capture(&spi3, &bcfg, &spi_binfo, 0U, &bts), OMNI_OK);
    EXPECT_EQ_U32(spi_binfo.captured_bytes, 9840U);
    EXPECT_EQ_U32(spi_binfo.total_records, 60U);
    uint8_t burst_rx[9840];
    memset(burst_rx, 0, sizeof(burst_rx));
    EXPECT_EQ_INT(omni_spi3_burst_read_all(&spi3, sizeof(burst_rx), burst_rx, 984U), OMNI_OK);
    EXPECT_EQ_INT(burst_rx[0], 0x00);
    EXPECT_EQ_INT(burst_rx[1], 0x00);
    EXPECT_EQ_INT(burst_rx[59U * 164U + 0U], 0x00);
    EXPECT_EQ_INT(burst_rx[59U * 164U + 1U], 59);

    omni_spi4_t spi4;
    EXPECT_EQ_INT(omni_spi4_open(&spi4, dev, OMNI_SPI_MODE_0, 10500000U), OMNI_OK);
    EXPECT_EQ_U32(spi4.actual_clock_hz, 10500000U);
    EXPECT_EQ_INT(omni_spi4_write_read(&spi4, stx, 1, srx, 3), OMNI_OK);
    EXPECT_EQ_INT(srx[0], 0x40);

    /* I2C1 (PB6/PB7) & I2C2 (PB10/PB11) */
    EXPECT_EQ_INT(omni_i2c1_open(dev, 400000U, false), OMNI_OK);
    uint8_t addrs[16] = {0}; size_t cnt = 0;
    EXPECT_EQ_INT(omni_i2c1_scan(dev, addrs, 16, &cnt), OMNI_OK);
    EXPECT_EQ_INT(cnt, 3);
    bool present = false;
    EXPECT_EQ_INT(omni_i2c1_probe(dev, 0x2AU, &present), OMNI_OK);
    EXPECT_TRUE(present);
    uint8_t r8 = 0;
    EXPECT_EQ_INT(omni_i2c1_read_reg8(dev, 0x68U, 0x75U, &r8), OMNI_OK);
    EXPECT_EQ_INT(r8, 0x71U);
    EXPECT_EQ_INT(omni_i2c1_write_reg8(dev, 0x68U, 0x10U, 0xABU), OMNI_OK);
    EXPECT_EQ_INT(omni_i2c1_read_reg8(dev, 0x68U, 0x10U, &r8), OMNI_OK);
    EXPECT_EQ_INT(r8, 0xABU);
    uint16_t r16 = 0;
    EXPECT_EQ_INT(omni_i2c1_write_reg16_be(dev, 0x2AU, 0x0002U, 0xCAFEU), OMNI_OK);
    EXPECT_EQ_INT(omni_i2c1_read_reg16_be(dev, 0x2AU, 0x0002U, &r16), OMNI_OK);
    EXPECT_EQ_INT(r16, 0xCAFEU);

    EXPECT_EQ_INT(omni_i2c2_open(dev, 100000U, false), OMNI_OK);
    EXPECT_EQ_INT(omni_i2c2_scan(dev, addrs, 16, &cnt), OMNI_OK);
    EXPECT_EQ_INT(cnt, 2);
    EXPECT_EQ_INT(omni_i2c2_read_reg8(dev, 0x48U, 0x00U, &r8), OMNI_OK);
    EXPECT_EQ_INT(r8, 0x42U);

    /* ADC1 (PC0), ADC2 (PC1), Dual Burst & Internal Temp */
    omni_adc1_t adc1; omni_adc2_t adc2;
    EXPECT_EQ_INT(omni_adc1_open(&adc1, dev, 50000U, 3.3f), OMNI_OK);
    EXPECT_EQ_INT(omni_adc2_open(&adc2, dev, 25000U, 3.3f), OMNI_OK);
    uint16_t raw = 0, mv = 0; float volts = 0.0f, temp_c = 0.0f;
    EXPECT_EQ_INT(omni_adc1_read_raw(&adc1, &raw), OMNI_OK);
    EXPECT_EQ_INT(raw, 2048);
    EXPECT_EQ_INT(omni_adc1_read_mv(&adc1, &mv), OMNI_OK);
    EXPECT_EQ_INT(mv, 1650);
    EXPECT_EQ_INT(omni_adc2_read_voltage(&adc2, &volts), OMNI_OK);
    EXPECT_NEAR(volts, 0.825f, 0.01f);
    EXPECT_EQ_INT(omni_adc1_read_temp_c(&adc1, &temp_c), OMNI_OK);
    EXPECT_NEAR(temp_c, 36.50f, 0.05f);

    uint16_t b1[32] = {0}, b2[32] = {0};
    omni_adc_burst_info_t binfo;
    EXPECT_EQ_INT(omni_adc1_capture_burst(&adc1, b1, 16U, &binfo), OMNI_OK);
    EXPECT_EQ_INT(binfo.count, 16);
    EXPECT_EQ_U32(binfo.actual_rate_hz, 50000U);
    EXPECT_EQ_INT(b1[0], 1500);
    EXPECT_EQ_INT(omni_adc_dual_read_burst(dev, b1, b2, 8U, 20000U, &binfo), OMNI_OK);
    EXPECT_EQ_INT(b1[0], 1000);
    EXPECT_EQ_INT(b2[0], 2000);

    /* DAC1 (PA4) & DAC2 (PA5): Static Discrete + TIM6 DDS Waveforms */
    EXPECT_EQ_INT(omni_dac1_start(dev), OMNI_OK);
    EXPECT_EQ_INT(omni_dac2_start(dev), OMNI_OK);
    EXPECT_EQ_INT(omni_dac1_write_raw(dev, 1234U), OMNI_OK);
    EXPECT_EQ_INT(omni_dac2_write_mv(dev, 1650U), OMNI_OK);
    EXPECT_EQ_INT(omni_dac1_read_raw(dev, &raw), OMNI_OK);
    EXPECT_EQ_INT(raw, 1234U);
    EXPECT_EQ_INT(omni_dac2_read_raw(dev, &raw), OMNI_OK);
    EXPECT_NEAR((float)raw, 2047.5f, 2.0f);

    EXPECT_EQ_INT(omni_dac1_wave_sine(dev, 1000.0f, 2.0f, 1.65f), OMNI_OK);
    omni_dac_wave_status_t wst;
    EXPECT_EQ_INT(omni_dac1_wave_status(dev, &wst), OMNI_OK);
    EXPECT_TRUE(wst.active && wst.ch1_running);
    EXPECT_EQ_INT(wst.shape, OMNI_DAC_WAVE_SINE);
    EXPECT_NEAR(wst.freq_hz, 1000.0f, 0.01f);
    EXPECT_EQ_U32(wst.dds_sample_rate_hz, 50000U);

    uint16_t lut[64];
    for (int i = 0; i < 64; i++) lut[i] = (uint16_t)(i * 64);
    EXPECT_EQ_INT(omni_dac2_wave_custom(dev, 250.0f, lut, 64U, 90.0f, 0U), OMNI_OK);
    EXPECT_EQ_INT(omni_dac2_wave_status(dev, &wst), OMNI_OK);
    EXPECT_TRUE(wst.active && wst.ch2_running);
    EXPECT_EQ_INT(wst.shape, OMNI_DAC_WAVE_CUSTOM);
    EXPECT_EQ_INT(omni_dac_dual_wave_stop(dev), OMNI_OK);
    EXPECT_EQ_INT(omni_dac1_wave_status(dev, &wst), OMNI_OK);
    EXPECT_TRUE(!wst.active);

    /* Wiegand Port Feedback & Transmit */
    EXPECT_EQ_INT(omni_wiegand_init_tx(dev), OMNI_OK);
    EXPECT_EQ_INT(omni_wiegand_set_green_led(dev, true, true), OMNI_OK);
    EXPECT_EQ_INT(omni_wiegand_set_green_led(dev, false, true), OMNI_OK);
    EXPECT_EQ_INT(omni_wiegand_send_bits_gpio(dev, 0x05ULL, 4U), OMNI_OK);

    /* FLIR 80x60 10-chunk Full-Frame Pull */
    static uint16_t flir_px[OMNI_FLIR_WIDTH * OMNI_FLIR_HEIGHT];
    omni_flir_frame_meta_t fmeta;
    EXPECT_EQ_INT(omni_flir_pull_frame(dev, flir_px, &fmeta), OMNI_OK);
    EXPECT_EQ_INT(fmeta.frame_seq, 77);
    EXPECT_EQ_INT(fmeta.width, 80);
    EXPECT_EQ_INT(fmeta.height, 60);
    EXPECT_EQ_INT(fmeta.vospi_live, 1);
    EXPECT_NEAR(fmeta.fpa_temp_c, 30.0f, 0.05f);
    EXPECT_EQ_INT(flir_px[0], 29500U);
    EXPECT_EQ_INT(flir_px[4799], 29500U + (4799U % 200U));
}

static void test_swd_and_jtag_over_wiegand_gpio(omni_device_t *dev, mock_board_t *board)
{
    printf("[3/4] Bit-banged ARM SWD & IEEE 1149.1 JTAG over Z-Protocol Wiegand GPIO...\n");

    /* Part A: Live ARM CoreSight SWD Target */
    test_mutex_lock(&board->mtx);
    mock_swd_reset(&board->swd);
    board->gpio_attach = MOCK_GPIO_SWD;
    test_mutex_unlock(&board->mtx);

    omni_swd_t swd;
    EXPECT_EQ_INT(omni_swd_init(&swd, dev, NULL), OMNI_OK);
    uint32_t dpidr = 0, ap_idr = 0;
    EXPECT_EQ_INT(omni_swd_connect_target(&swd, &dpidr, &ap_idr), OMNI_OK);
    EXPECT_EQ_U32(dpidr, 0x2BA01477UL);
    EXPECT_EQ_U32(ap_idr, 0x24770011UL);

    uint32_t cpuid = 0;
    EXPECT_EQ_INT(omni_swd_cortexm_read_cpuid(&swd, &cpuid), OMNI_OK);
    EXPECT_EQ_U32(cpuid, 0x410FC241UL);

    EXPECT_EQ_INT(omni_swd_mem_write32(&swd, 0x20000010UL, 0xDEADBEEFUL), OMNI_OK);
    uint32_t memv = 0;
    EXPECT_EQ_INT(omni_swd_mem_read32(&swd, 0x20000010UL, &memv), OMNI_OK);
    EXPECT_EQ_U32(memv, 0xDEADBEEFUL);

    EXPECT_EQ_INT(omni_swd_cortexm_halt(&swd), OMNI_OK);
    uint32_t pc = 0;
    EXPECT_EQ_INT(omni_swd_cortexm_read_reg(&swd, 15U, &pc), OMNI_OK);
    EXPECT_EQ_U32(pc, 0x08000180UL);
    EXPECT_EQ_INT(omni_swd_cortexm_write_reg(&swd, 0U, 0xCAFEBABEUL), OMNI_OK);
    uint32_t r0 = 0;
    EXPECT_EQ_INT(omni_swd_cortexm_read_reg(&swd, 0U, &r0), OMNI_OK);
    EXPECT_EQ_U32(r0, 0xCAFEBABEUL);
    EXPECT_EQ_INT(omni_swd_deinit(&swd), OMNI_OK);

    /* Part B: Live 2-TAP IEEE 1149.1 JTAG Chain */
    test_mutex_lock(&board->mtx);
    mock_jtag_reset(&board->jtag);
    board->gpio_attach = MOCK_GPIO_JTAG;
    test_mutex_unlock(&board->mtx);

    omni_jtag_t jtag;
    EXPECT_EQ_INT(omni_jtag_init(&jtag, dev, NULL), OMNI_OK);
    omni_jtag_idcode_t taps[4];
    size_t tap_cnt = 0;
    EXPECT_EQ_INT(omni_jtag_scan_chain(&jtag, taps, 4, &tap_cnt), OMNI_OK);
    EXPECT_EQ_INT(tap_cnt, 2);
    if (tap_cnt >= 2) {
        EXPECT_EQ_U32(taps[0].idcode, 0x4BA00477UL);
        EXPECT_EQ_U32(taps[1].idcode, 0x06419041UL);
    }

    uint64_t ir_out = 0xFFFFFFFFFFFFFFFFULL, dr_out = 0xFFFFFFFFFFFFFFFFULL;
    EXPECT_EQ_INT(omni_jtag_shift_ir_u64(&jtag, 0x10ULL, 8U, &ir_out), OMNI_OK);
    EXPECT_EQ_U32((uint32_t)(ir_out >> 32), 0U);
    EXPECT_EQ_U32((uint32_t)(ir_out & 0x03U), 0x01U); /* IEEE 1149.1 Capture-IR LSBs */
    EXPECT_EQ_INT(omni_jtag_shift_dr_u64(&jtag, 0xBEEFCAFEULL, 32U, &dr_out), OMNI_OK);
    EXPECT_EQ_U32((uint32_t)(dr_out >> 32), 0U);
    EXPECT_EQ_U32((uint32_t)dr_out, 0x12345678UL);
    EXPECT_EQ_INT(omni_jtag_shift_dr_u64(&jtag, 0ULL, 32U, &dr_out), OMNI_OK);
    EXPECT_EQ_U32((uint32_t)(dr_out >> 32), 0U);
    EXPECT_EQ_U32((uint32_t)dr_out, 0xBEEFCAFEUL);
    EXPECT_EQ_INT(omni_jtag_deinit(&jtag), OMNI_OK);
}

static void test_jlayer_remote_jtag(void)
{
    printf("[4/4] High-speed JLayer v1 Remote JTAG TCP client...\n");

    mock_jlayer_srv_t srv;
    EXPECT_TRUE(mock_jlayer_start(&srv));

    omni_jlayer_t *jl = omni_jlayer_connect("127.0.0.1", srv.port, 2000U);
    EXPECT_TRUE(jl != NULL);
    if (jl) {
        char buf[128] = {0};
        EXPECT_EQ_INT(omni_jlayer_ping(jl, buf, sizeof(buf)), OMNI_OK);
        EXPECT_TRUE(strcmp(buf, "PONG") == 0);
        EXPECT_EQ_INT(omni_jlayer_info(jl, buf, sizeof(buf)), OMNI_OK);
        EXPECT_TRUE(strstr(buf, "STM32F429") != NULL);
        EXPECT_EQ_INT(omni_jlayer_scan(jl, buf, sizeof(buf)), OMNI_OK);
        EXPECT_TRUE(strstr(buf, "0x4BA00477") != NULL);

        uint8_t img[512];
        for (size_t i = 0; i < sizeof(img); i++) img[i] = (uint8_t)((i * 37U + 13U) & 0xFFU);

        EXPECT_EQ_INT(omni_jlayer_flash_erase_range(jl, 0x08000000UL, sizeof(img)), OMNI_OK);
        EXPECT_EQ_INT(omni_jlayer_flash_write(jl, 0x08000000UL, img, sizeof(img)), OMNI_OK);
        uint32_t remote_crc = 0;
        EXPECT_EQ_INT(omni_jlayer_flash_verify(jl, 0x08000000UL, sizeof(img), &remote_crc), OMNI_OK);
        EXPECT_EQ_U32(remote_crc, omni_crc32_ieee(img, sizeof(img)));

        uint8_t rdb[512] = {0};
        EXPECT_EQ_INT(omni_jlayer_flash_read(jl, 0x08000000UL, rdb, sizeof(rdb)), OMNI_OK);
        EXPECT_TRUE(memcmp(img, rdb, sizeof(img)) == 0);

        omni_jlayer_regs_t regs;
        EXPECT_EQ_INT(omni_jlayer_cpu_reset(jl, true, &regs), OMNI_OK);
        EXPECT_EQ_U32(regs.halted, 1U);
        EXPECT_EQ_U32(regs.r[15], 0x08000100UL);
        EXPECT_EQ_INT(omni_jlayer_cpu_step(jl, 3U, &regs), OMNI_OK);
        EXPECT_EQ_U32(regs.r[15], 0x08000106UL);
        EXPECT_EQ_INT(omni_jlayer_bp_set(jl, 0x08000200UL), OMNI_OK);
        EXPECT_EQ_INT(omni_jlayer_bp_clear(jl), OMNI_OK);

        const uint8_t mw[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
        uint8_t mr[8] = {0};
        EXPECT_EQ_INT(omni_jlayer_mem_write(jl, 0x20000020UL, mw, sizeof(mw)), OMNI_OK);
        EXPECT_EQ_INT(omni_jlayer_mem_read(jl, 0x20000020UL, mr, sizeof(mr)), OMNI_OK);
        EXPECT_TRUE(memcmp(mw, mr, sizeof(mw)) == 0);

        EXPECT_EQ_INT(omni_jlayer_cpu_run(jl), OMNI_OK);
        EXPECT_EQ_INT(omni_jlayer_flash_restore(jl), OMNI_OK);
        omni_jlayer_disconnect(jl);
    }

    mock_jlayer_stop(&srv);
}

static void write_ihex_record(FILE *f, uint8_t rec_type, uint16_t addr, const uint8_t *data, uint8_t len)
{
    uint8_t csum = len + (uint8_t)(addr >> 8) + (uint8_t)(addr & 0xFFU) + rec_type;
    fprintf(f, ":%02X%04X%02X", (unsigned)len, (unsigned)addr, (unsigned)rec_type);
    for (uint8_t i = 0; i < len; i++) {
        fprintf(f, "%02X", (unsigned)data[i]);
        csum = (uint8_t)(csum + data[i]);
    }
    fprintf(f, "%02X\n", (unsigned)((uint8_t)(0U - csum)));
}

static void write_srec_s3(FILE *f, uint32_t addr, const uint8_t *data, uint8_t len)
{
    uint8_t count = (uint8_t)(len + 5U);
    uint8_t sum = count +
                  (uint8_t)((addr >> 24) & 0xFFU) +
                  (uint8_t)((addr >> 16) & 0xFFU) +
                  (uint8_t)((addr >> 8)  & 0xFFU) +
                  (uint8_t)(addr & 0xFFU);
    fprintf(f, "S3%02X%08X", (unsigned)count, (unsigned)addr);
    for (uint8_t i = 0; i < len; i++) {
        fprintf(f, "%02X", (unsigned)data[i]);
        sum = (uint8_t)(sum + data[i]);
    }
    fprintf(f, "%02X\n", (unsigned)(~sum & 0xFFU));
}

static void test_make_temp_path(char *out, size_t cap, const char *filename)
{
#if defined(_WIN32) || defined(WIN32)
    char tmp_dir[256];
    DWORD n = GetTempPathA((DWORD)sizeof(tmp_dir), tmp_dir);
    if (n > 0 && n < sizeof(tmp_dir)) {
        snprintf(out, cap, "%s%s", tmp_dir, filename);
        return;
    }
    snprintf(out, cap, "%s", filename);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    snprintf(out, cap, "/tmp/%s", filename);
#endif
}

static void test_fw_image_loader_and_vault_wire(void)
{
    printf("[5/5] Multi-format firmware loader (IHEX / SREC / ELF32 / BIN) & Vault wire...\n");

    EXPECT_EQ_INT(sizeof(omni_vault_seg_t), 24);
    EXPECT_EQ_INT(sizeof(omni_vault_entry_t), 264);
    EXPECT_EQ_INT(sizeof(omni_wire_vault_t), 1068);
    EXPECT_EQ_INT(sizeof(omni_wire_jtag_prog_t), 428);
    EXPECT_TRUE(strstr(omni_jp_vendor_name(OMNI_JP_VENDOR_STM32F4), "STM32F4") != NULL);
    EXPECT_TRUE(strcmp(omni_jp_iface_name(OMNI_JP_IFACE_SWD), "SWD") == 0);
    EXPECT_TRUE(strcmp(omni_jp_iface_name(OMNI_JP_IFACE_JTAG), "JTAG") == 0);

    uint8_t seg0[32], seg1[48];
    for (size_t i = 0; i < sizeof(seg0); i++) seg0[i] = (uint8_t)(0xA0U + i);
    for (size_t i = 0; i < sizeof(seg1); i++) seg1[i] = (uint8_t)(0x10U + i * 3U);

    char err[128] = {0};

    /* 1. Multi-segment Intel HEX (.hex) */
    char hex_path[320];
    test_make_temp_path(hex_path, sizeof(hex_path), "omni_test_multi.hex");
    FILE *f = fopen(hex_path, "wb");
    EXPECT_TRUE(f != NULL);
    if (f) {
        uint8_t ela0[2] = { 0x08, 0x00 };
        write_ihex_record(f, 0x04, 0x0000, ela0, 2);
        write_ihex_record(f, 0x00, 0x0000, seg0, 16);
        write_ihex_record(f, 0x00, 0x0010, seg0 + 16, 16);
        /* Non-contiguous gap (>4KB) -> splits into SEG1 at 0x0800C000 */
        write_ihex_record(f, 0x00, 0xC000, seg1, 16);
        write_ihex_record(f, 0x00, 0xC010, seg1 + 16, 16);
        write_ihex_record(f, 0x00, 0xC020, seg1 + 32, 16);
        write_ihex_record(f, 0x01, 0x0000, NULL, 0);
        fclose(f);

        omni_fw_image_t img;
        EXPECT_EQ_INT(omni_fw_image_load_file(hex_path, 0x08000000UL, &img, err, sizeof(err)), OMNI_OK);
        EXPECT_TRUE(strcmp(img.format_name, "IHEX") == 0);
        EXPECT_EQ_INT(img.num_segments, 2);
        EXPECT_EQ_U32(img.total_size, (uint32_t)(sizeof(seg0) + sizeof(seg1)));
        if (img.num_segments == 2) {
            EXPECT_EQ_U32(img.segs[0].target_addr, 0x08000000UL);
            EXPECT_EQ_U32(img.segs[0].length, (uint32_t)sizeof(seg0));
            EXPECT_EQ_U32(img.segs[0].crc32, omni_crc32_ieee(seg0, sizeof(seg0)));
            EXPECT_TRUE(memcmp(img.data + img.segs[0].data_offset, seg0, sizeof(seg0)) == 0);

            EXPECT_EQ_U32(img.segs[1].target_addr, 0x0800C000UL);
            EXPECT_EQ_U32(img.segs[1].length, (uint32_t)sizeof(seg1));
            EXPECT_EQ_U32(img.segs[1].crc32, omni_crc32_ieee(seg1, sizeof(seg1)));
            EXPECT_TRUE(memcmp(img.data + img.segs[1].data_offset, seg1, sizeof(seg1)) == 0);
        }
        omni_fw_image_free(&img);
        remove(hex_path);
    }

    /* 2. Multi-segment Motorola S-Record (.srec) */
    char srec_path[320];
    test_make_temp_path(srec_path, sizeof(srec_path), "omni_test_multi.srec");
    f = fopen(srec_path, "wb");
    EXPECT_TRUE(f != NULL);
    if (f) {
        fprintf(f, "S00600004844521B\n");
        write_srec_s3(f, 0x08000000UL, seg0, 32);
        write_srec_s3(f, 0x08020000UL, seg1, 48);
        fprintf(f, "S70508000000F2\n");
        fclose(f);

        omni_fw_image_t img;
        EXPECT_EQ_INT(omni_fw_image_load_file(srec_path, 0x08000000UL, &img, err, sizeof(err)), OMNI_OK);
        EXPECT_TRUE(strcmp(img.format_name, "SREC") == 0);
        EXPECT_EQ_INT(img.num_segments, 2);
        if (img.num_segments == 2) {
            EXPECT_EQ_U32(img.segs[0].target_addr, 0x08000000UL);
            EXPECT_EQ_U32(img.segs[1].target_addr, 0x08020000UL);
            EXPECT_TRUE(memcmp(img.data + img.segs[0].data_offset, seg0, sizeof(seg0)) == 0);
            EXPECT_TRUE(memcmp(img.data + img.segs[1].data_offset, seg1, sizeof(seg1)) == 0);
        }
        omni_fw_image_free(&img);
        remove(srec_path);
    }

    /* 3. Multi-segment ELF32 (.elf) */
    char elf_path[320];
    test_make_temp_path(elf_path, sizeof(elf_path), "omni_test_multi.elf");
    f = fopen(elf_path, "wb");
    EXPECT_TRUE(f != NULL);
    if (f) {
        uint8_t elf[512];
        memset(elf, 0, sizeof(elf));
        /* ELF32 little-endian ARM header (52 bytes) */
        elf[0] = 0x7F; elf[1] = 'E'; elf[2] = 'L'; elf[3] = 'F';
        elf[4] = 1; /* ELFCLASS32 */
        elf[5] = 1; /* ELFDATA2LSB */
        elf[6] = 1; /* EV_CURRENT */
        /* e_phoff = 52 (offset 28) */
        elf[28] = 52;
        /* e_phentsize = 32 (offset 42), e_phnum = 2 (offset 44) */
        elf[42] = 32;
        elf[44] = 2;
        /* Program Header 0 @ 52: PT_LOAD, offset=128, vaddr/paddr=0x08000000, filesz=32 */
        uint32_t ph0[8] = { 1U, 128U, 0x08000000UL, 0x08000000UL, 32U, 32U, 5U, 4U };
        uint32_t ph1[8] = { 1U, 256U, 0x08010000UL, 0x08010000UL, 48U, 48U, 6U, 4U };
        memcpy(elf + 52, ph0, sizeof(ph0));
        memcpy(elf + 84, ph1, sizeof(ph1));
        memcpy(elf + 128, seg0, sizeof(seg0));
        memcpy(elf + 256, seg1, sizeof(seg1));
        fwrite(elf, 1, sizeof(elf), f);
        fclose(f);

        omni_fw_image_t img;
        EXPECT_EQ_INT(omni_fw_image_load_file(elf_path, 0x08000000UL, &img, err, sizeof(err)), OMNI_OK);
        EXPECT_TRUE(strcmp(img.format_name, "ELF32") == 0);
        EXPECT_EQ_INT(img.num_segments, 2);
        if (img.num_segments == 2) {
            EXPECT_EQ_U32(img.segs[0].target_addr, 0x08000000UL);
            EXPECT_EQ_U32(img.segs[1].target_addr, 0x08010000UL);
            EXPECT_EQ_U32(img.segs[0].crc32, omni_crc32_ieee(seg0, sizeof(seg0)));
            EXPECT_EQ_U32(img.segs[1].crc32, omni_crc32_ieee(seg1, sizeof(seg1)));
        }
        omni_fw_image_free(&img);
        remove(elf_path);
    }

    /* 4. Raw BIN (.bin) */
    char bin_path[320];
    test_make_temp_path(bin_path, sizeof(bin_path), "omni_test_raw.bin");
    f = fopen(bin_path, "wb");
    EXPECT_TRUE(f != NULL);
    if (f) {
        fwrite(seg1, 1, sizeof(seg1), f);
        fclose(f);

        omni_fw_image_t img;
        EXPECT_EQ_INT(omni_fw_image_load_file(bin_path, 0x08040000UL, &img, err, sizeof(err)), OMNI_OK);
        EXPECT_TRUE(strcmp(img.format_name, "BIN") == 0);
        EXPECT_EQ_INT(img.num_segments, 1);
        EXPECT_EQ_U32(img.target_base_addr, 0x08040000UL);
        EXPECT_EQ_U32(img.crc32, omni_crc32_ieee(seg1, sizeof(seg1)));
        omni_fw_image_free(&img);
        remove(bin_path);
    }
}

int main(void)
{
#if defined(_WIN32) || defined(WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "WSAStartup failed\n");
        return 1;
    }
#endif
    setvbuf(stdout, NULL, _IONBF, 0);
    printf("=== OmniPy Transparent Library Automated Test Suite ===\n");

    test_pure_codecs_and_helpers();

    mock_board_t board;
    EXPECT_TRUE(mock_board_start(&board));

    printf("[2/5] Full peripheral matrix over Z-UDP and Z-TCP loopback...\n");
    char uri_udp[64], uri_tcp[64];
    snprintf(uri_udp, sizeof(uri_udp), "zudp://127.0.0.1:%u", (unsigned)board.udp_port);
    snprintf(uri_tcp, sizeof(uri_tcp), "ztcp://127.0.0.1:%u", (unsigned)board.tcp_port);

    omni_device_t *dev_udp = omni_connect(uri_udp);
    EXPECT_TRUE(dev_udp != NULL);
    if (dev_udp) {
        EXPECT_EQ_INT(omni_get_protocol(dev_udp), OMNI_PROTO_Z_UDP);
        run_all_peripherals_over_transport(dev_udp, &board, "Z-UDP");
        omni_disconnect(dev_udp);
    }

    omni_device_t *dev_tcp = omni_connect(uri_tcp);
    EXPECT_TRUE(dev_tcp != NULL);
    if (dev_tcp) {
        EXPECT_EQ_INT(omni_get_protocol(dev_tcp), OMNI_PROTO_Z_TCP);
        run_all_peripherals_over_transport(dev_tcp, &board, "Z-TCP");
        test_swd_and_jtag_over_wiegand_gpio(dev_tcp, &board);
        omni_disconnect(dev_tcp);
    }

    mock_board_stop(&board);

    test_jlayer_remote_jtag();
    test_fw_image_loader_and_vault_wire();

    printf("=== Summary: %d assertions executed, %d failed ===\n", g_tests_run, g_tests_failed);
#if defined(_WIN32) || defined(WIN32)
    WSACleanup();
#endif
    return (g_tests_failed == 0) ? 0 : 1;
}
