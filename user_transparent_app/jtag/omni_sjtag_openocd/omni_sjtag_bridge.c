/*
 * ============================================================================
 * OmniPy Synthetic JTAG / SWD — OpenOCD Glue, GDB RSP Server & PC CLI
 *
 * Bridges PC tools (OpenOCD, arm-none-eabi-gdb / gdb-multiarch, CLI scripts)
 * over Wi-Fi Z-Protocol (Z-UDP / Z-TCP :15555) or USB-CDC to an OmniPy Gen3
 * board running the TIM8+DMA2 Software JTAG Core Library (WENP_CMD_SJTAG=175)
 * wired to any external target via the Wiegand Port (J4/J3).
 *
 * Modes:
 *   1. OpenOCD SWD Glue (--openocd-swd-pty /tmp/omni_sjtag_swd)
 *      Speaks OpenOCD 0.12.0 Bus Pirate Raw-Wire SWD protocol over a PTY,
 *      translating SWD reads/writes/resets directly into TIM8+DMA2 batched
 *      Z-Protocol RPCs!
 *   2. OpenOCD Remote-Bitbang Glue (--openocd-rbb-port 9824)
 *      Speaks OpenOCD `adapter driver remote_bitbang` TCP protocol (both
 *      4-wire IEEE 1149.1 JTAG and SWD), batching commands into single
 *      SJTAG_OP_BITBANG_BATCH Z-Protocol packets!
 *   3. Direct High-Speed GDB RSP Server (--gdb-port 3333)
 *      Connect `gdb-multiarch` / `arm-none-eabi-gdb` directly with
 *      `target remote :3333` for blazing-fast halt, stepi, breakpoints,
 *      registers, memory, and `load` flashing over Wi-Fi Z-Protocol!
 *   4. Direct CLI: probe, info, halt, step, run, reset, regs, read, flash, jtag-scan
 * ============================================================================
 */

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
  #ifndef _XOPEN_SOURCE
    #define _XOPEN_SOURCE 600
  #endif
  #ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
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
#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <time.h>

#if defined(_WIN32) || defined(WIN32)
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #include <windows.h>
  #ifdef _MSC_VER
    #pragma comment(lib, "ws2_32.lib")
  #endif
  typedef SOCKET sj_sock_t;
  #define SJ_INV_SOCK INVALID_SOCKET
  static inline void sj_close_sock(sj_sock_t s) { closesocket(s); }
  static inline int sj_strcasecmp(const char *a, const char *b) { return _stricmp(a, b); }
  static inline bool sj_last_eintr(void) { return false; }
  static inline void sj_print_sock_err(const char *label) {
      fprintf(stderr, "%s: WSA error %d\n", label, WSAGetLastError());
  }
  static inline int sj_sock_poll_read(sj_sock_t s, int timeout_ms) {
      fd_set rfds;
      FD_ZERO(&rfds);
      FD_SET(s, &rfds);
      struct timeval tv;
      if (timeout_ms < 0) timeout_ms = 0;
      tv.tv_sec  = timeout_ms / 1000;
      tv.tv_usec = (timeout_ms % 1000) * 1000;
      return select(0, &rfds, NULL, NULL, &tv);
  }
  static inline int sj_sock_recv(sj_sock_t s, void *buf, size_t len, int flags) {
      return recv(s, (char *)buf, (int)len, flags);
  }
  static bool sj_sock_write_all(sj_sock_t s, const uint8_t *buf, size_t len) {
      size_t sent = 0;
      while (sent < len) {
          int n = send(s, (const char *)(buf + sent), (int)(len - sent), 0);
          if (n <= 0) return false;
          sent += (size_t)n;
      }
      return true;
  }
  static uint64_t monotonic_ms(void) {
      return (uint64_t)GetTickCount64();
  }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <strings.h>
  #include <unistd.h>
  #include <fcntl.h>
  #include <termios.h>
  #include <poll.h>
  #include <sys/types.h>
  #include <sys/stat.h>
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  typedef int sj_sock_t;
  #define SJ_INV_SOCK (-1)
  static inline void sj_close_sock(sj_sock_t s) { close(s); }
  static inline int sj_strcasecmp(const char *a, const char *b) { return strcasecmp(a, b); }
  static inline bool sj_last_eintr(void) { return errno == EINTR; }
  static inline void sj_print_sock_err(const char *label) { perror(label); }
  static inline int sj_sock_poll_read(sj_sock_t s, int timeout_ms) {
      struct pollfd pfd = { s, POLLIN, 0 };
      return poll(&pfd, 1, timeout_ms);
  }
  static inline int sj_sock_recv(sj_sock_t s, void *buf, size_t len, int flags) {
      ssize_t n = recv(s, buf, len, flags);
      return (int)n;
  }
  static bool sj_sock_write_all(sj_sock_t s, const uint8_t *buf, size_t len) {
      size_t sent = 0;
      while (sent < len) {
          ssize_t n = send(s, buf + sent, len - sent, MSG_NOSIGNAL);
          if (n < 0) {
              if (errno == EINTR) continue;
              return false;
          }
          if (n == 0) return false;
          sent += (size_t)n;
      }
      return true;
  }
  static bool write_all_fd(int fd, const uint8_t *buf, size_t len) {
      size_t sent = 0;
      while (sent < len) {
          ssize_t n = write(fd, buf + sent, len - sent);
          if (n < 0) {
              if (errno == EINTR) continue;
              return false;
          }
          if (n == 0) return false;
          sent += (size_t)n;
      }
      return true;
  }
  static uint64_t monotonic_ms(void) {
      struct timespec ts;
      clock_gettime(CLOCK_MONOTONIC, &ts);
      return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
  }
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

static volatile sig_atomic_t g_stop = 0;
static void on_sig(int sig) { (void)sig; g_stop = 1; }

static bool read_exact_sock(sj_sock_t s, uint8_t *buf, size_t len, int timeout_ms)
{
    size_t got = 0;
    uint64_t deadline = monotonic_ms() + (uint64_t)(timeout_ms > 0 ? timeout_ms : 0);
    while (got < len && !g_stop) {
        uint64_t now = monotonic_ms();
        int rem = (now >= deadline) ? 0 : (int)(deadline - now);
        int pr = sj_sock_poll_read(s, rem);
        if (pr < 0) {
            if (sj_last_eintr()) continue;
            return false;
        }
        if (pr == 0) return false;
        int n = sj_sock_recv(s, buf + got, len - got, 0);
        if (n < 0) {
            if (sj_last_eintr()) continue;
            return false;
        }
        if (n == 0) return false;
        got += (size_t)n;
    }
    return got == len;
}

static void print_regs(const omni_sjtag_regs_t *r)
{
    for (int i = 0; i < 16; i += 4) {
        printf("  R%-2d=0x%08X  R%-2d=0x%08X  R%-2d=0x%08X  R%-2d=0x%08X\n",
               i, r->r[i], i + 1, r->r[i + 1], i + 2, r->r[i + 2], i + 3, r->r[i + 3]);
    }
    printf("  SP=0x%08X  LR=0x%08X  PC=0x%08X  xPSR=0x%08X\n",
           r->r[13], r->r[14], r->r[15], r->xpsr);
    printf("  MSP=0x%08X  PSP=0x%08X  DHCSR=0x%08X (%s)  INSN=0x%08X\n",
           r->msp, r->psp, r->dhcsr, (r->dhcsr & (1UL << 17)) ? "HALTED" : "RUNNING", r->insn);
}

static void print_info(const omni_sjtag_info_t *info)
{
    printf("[SJTAG] init=%u iface=%s freq=%u Hz (req=%u) CPOL=%u CPHA=%u order=%s\n"
           "        DMA=%s (capable=%u) xfers(dma=%u cpu=%u) total_bits=%u pins=0x%02X last_ack=%u\n",
           info->initialized,
           (info->cfg.iface == OMNI_SJTAG_IFACE_SWD) ? "SWD" :
           (info->cfg.iface == OMNI_SJTAG_IFACE_JTAG) ? "JTAG" : "BITBANG",
           info->actual_freq_hz, info->cfg.freq_hz,
           info->cfg.cpol, info->cfg.cpha,
           info->cfg.bit_order ? "MSB" : "LSB",
           info->cfg.use_dma ? "ON" : "OFF",
           info->dma_capable, info->dma_xfers, info->cpu_xfers,
           info->total_bits, info->pin_levels, info->last_ack);
}

static void cli_prog_cb(const char *phase, size_t done, size_t total, void *user)
{
    (void)user;
    if (total > 0) {
        fprintf(stderr, "\r  [%s] %zu / %zu (%zu%%)   ", phase, done, total, (done * 100U) / total);
        if (done >= total) fprintf(stderr, "\n");
    }
}

/* ============================================================================
 * MODE 1: OpenOCD 0.12.0 SWD Glue (Bus Pirate Raw-Wire Binary Protocol PTY)
 *
 * Works out-of-the-box with stock `/usr/bin/openocd`:
 *   adapter driver buspirate
 *   buspirate port /tmp/omni_sjtag_swd
 *   transport select swd
 *   source [find target/stm32f4x.cfg]
 * ============================================================================ */
#if defined(_WIN32) || defined(WIN32)
static int run_openocd_swd_pty(omni_sjtag_t *sj, const char *link_path, bool verbose)
{
    (void)sj;
    (void)link_path;
    (void)verbose;
    fprintf(stderr,
            "ERROR: --openocd-swd-pty requires Linux/POSIX PTY support.\n"
            "       On Windows, use --openocd-rbb-port 9824 (OpenOCD remote_bitbang TCP),\n"
            "       --gdb-port 3333 (direct GDB RSP server), or direct CLI commands.\n");
    return 1;
}
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
static bool bp_flush_wr_batch(omni_sjtag_t *sj,
                              omni_sjtag_swd_batch_op_t *batch,
                              size_t *cnt,
                              uint8_t *latched_err_ack,
                              bool verbose)
{
    if (*cnt == 0U) return true;
    size_t n = *cnt;
    size_t done = 0;
    omni_status_t st = omni_sjtag_swd_batch(sj, batch, n, &done);
    *cnt = 0U;
    if (st != OMNI_OK) {
        uint8_t bad_ack = 0x07U;
        if (done > 0U && done <= n && batch[done - 1U].ack != 1U) {
            bad_ack = batch[done - 1U].ack;
        }
        *latched_err_ack = bad_ack;
        if (verbose) {
            fprintf(stderr, "[BP-BATCH] FLUSH %zu ops -> %s (done=%zu, ack=%u)\n",
                    n, omni_status_str(st), done, (unsigned)bad_ack);
        }
        return false;
    }
    return true;
}

static int run_openocd_swd_pty(omni_sjtag_t *sj, const char *link_path, bool verbose)
{
    int master = posix_openpt(O_RDWR | O_NOCTTY);
    if (master < 0) { perror("posix_openpt"); return 1; }
    if (grantpt(master) != 0 || unlockpt(master) != 0) { perror("unlockpt"); close(master); return 1; }

    char *sname = ptsname(master);
    if (!sname) { perror("ptsname"); close(master); return 1; }

    int slave = open(sname, O_RDWR | O_NOCTTY);
    if (slave < 0) { perror("open slave pty"); close(master); return 1; }
    struct termios tio;
    if (tcgetattr(slave, &tio) == 0) {
        tio.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON);
        tio.c_oflag &= ~OPOST;
        tio.c_lflag &= ~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
        tio.c_cflag &= ~(CSIZE | PARENB);
        tio.c_cflag |= CS8;
        tcsetattr(slave, TCSANOW, &tio);
    }

    bool created_link = false;
    if (link_path && link_path[0]) {
        char tmp_link[512];
        int tl = snprintf(tmp_link, sizeof(tmp_link), "%s.tmp.%ld", link_path, (long)getpid());
        if (tl <= 0 || (size_t)tl >= sizeof(tmp_link)) {
            fprintf(stderr, "ERROR: PTY link path too long\n");
            close(slave); close(master);
            return 1;
        }
        unlink(tmp_link);
        if (symlink(sname, tmp_link) != 0) {
            perror("symlink");
            close(slave); close(master);
            return 1;
        }
        if (rename(tmp_link, link_path) != 0) {
            perror("rename symlink");
            unlink(tmp_link);
            close(slave); close(master);
            return 1;
        }
        created_link = true;
    }

    printf("[OPENOCD-SWD] Bus Pirate SWD PTY ready: %s -> %s\n",
           (link_path && link_path[0]) ? link_path : sname, sname);
    printf("[OPENOCD-SWD] Run: openocd -f openocd_omni_swd.cfg\n");
    fflush(stdout);

    enum { BP_INIT = 0, BP_BBIO = 1, BP_RAW = 2 } state = BP_INIT;
    uint32_t cached_rd_val         = 0;
    uint8_t  cached_rd_par         = 0;
    bool     has_cached_rd         = false;
    bool     pending_wr            = false;
    bool     wr_defer_hdr          = false;
    uint8_t  wr_defer_hdr_byte     = 0;
    uint8_t  last_sync_wr_hdr      = 0;
    bool     just_switched         = false;
    bool     last_was_idle         = false;
    bool     orundetect            = false;
    bool     pending_orun_dummy_wr = false;
    bool     pending_orun_dummy_rd = false;
    int      last_srst             = 1;

    /* High-speed SWD write pipeline (144 ops = 1 full 1200 B Z-Protocol packet!) */
    omni_sjtag_swd_batch_op_t wr_batch[144];
    size_t   wr_batch_cnt    = 0;
    uint8_t  latched_err_ack = 0;
    uint64_t stat_batched_wr = 0, stat_flushes = 0, stat_sync_rd = 0, stat_sync_wr = 0;

    /* Persistent RX accumulation buffer eliminates PTY chunk fragmentation bugs */
    uint8_t acc[1024];
    size_t  acc_len = 0;

    while (!g_stop) {
        struct pollfd pfd = { master, POLLIN, 0 };
        int pr = poll(&pfd, 1, (wr_batch_cnt > 0U) ? 10 : 200);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) {
            /* Idle timeout: flush any buffered writes so hardware stays up to date */
            if (wr_batch_cnt > 0) {
                (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose);
            }
            continue;
        }

        if (acc_len >= sizeof(acc)) acc_len = 0; /* Safety guard */
        ssize_t n = read(master, acc + acc_len, sizeof(acc) - acc_len);
        if (n <= 0) {
            if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            omni_sleep_ms(10);
            continue;
        }
        acc_len += (size_t)n;

        if (verbose) {
            fprintf(stderr, "[BP-RX st=%d n=%zd acc=%zu]", (int)state, n, acc_len);
            for (size_t k = 0; k < acc_len && k < 24; k++) fprintf(stderr, " %02x", acc[k]);
            fprintf(stderr, "\n");
        }

        size_t i = 0;
        while (i < acc_len) {
            uint8_t b = acc[i];
            size_t avail = acc_len - i;

            if (state == BP_INIT) {
                while (i < acc_len && acc[i] == 0x00U) i++;
                const uint8_t r[5] = {'B','B','I','O','1'};
                write_all_fd(master, r, 5);
                state = BP_BBIO;
                continue;
            }

            if (state == BP_BBIO) {
                i++;
                if (b == 0x00U) {
                    const uint8_t r[5] = {'B','B','I','O','1'};
                    write_all_fd(master, r, 5);
                } else if (b == 0x05U) {
                    const uint8_t r[4] = {'R','A','W','1'};
                    write_all_fd(master, r, 4);
                    state = BP_RAW;
                } else if (b == 0x0FU) {
                    uint8_t ok = 0x01U;
                    write_all_fd(master, &ok, 1);
                    state = BP_INIT;
                }
                continue;
            }

            /* BP_RAW mode */
            if (b == 0x00U) {
                (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose);
                i++;
                const uint8_t r[5] = {'B','B','I','O','1'};
                write_all_fd(master, r, 5);
                state = BP_BBIO;
                has_cached_rd = false;
                pending_wr = false;
                wr_defer_hdr = false;
                pending_orun_dummy_wr = false;
                pending_orun_dummy_rd = false;
                latched_err_ack = 0;
                continue;
            }
            if (b == 0x0FU) {
                (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose);
                i++;
                uint8_t ok = 0x01U;
                write_all_fd(master, &ok, 1);
                state = BP_INIT;
                continue;
            }

            /* Speed (0x60..0x6F) & Config (0x80..0x8F) */
            if ((b & 0xF0U) == 0x60U || (b & 0xF0U) == 0x80U) {
                i++;
                uint8_t ok = 0x01U;
                write_all_fd(master, &ok, 1);
                continue;
            }

            /* Peripheral/Pin control (0x40..0x4F): bit 1 = AUX = nSRST */
            if ((b & 0xF0U) == 0x40U) {
                (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose);
                i++;
                int srst_high = (b & 0x02U) ? 1 : 0;
                if (srst_high != last_srst && (sj->cfg.flags & OMNI_SJTAG_CFG_USE_SRST)) {
                    (void)omni_sjtag_set_pins(sj, OMNI_SJTAG_PIN_BIT_SRST,
                                              srst_high ? OMNI_SJTAG_PIN_BIT_SRST : 0U, 0U, NULL);
                    last_srst = srst_high;
                }
                uint8_t ok = 0x01U;
                write_all_fd(master, &ok, 1);
                continue;
            }

            /* SWD Request Header: starts with 0x10 <hdr> where (hdr & 0xC1) == 0x81.
             * Distinguish READ (RnW=1: 5 bytes `10 <hdr> 07 07 07`) vs
             * WRITE (RnW=0: 7 bytes `10 <hdr> 07 07 07 07 07`) unambiguously via RnW bit! */
            if (b == 0x10U) {
                if (avail < 2U) break; /* Wait for <hdr> byte */
                uint8_t hdr = acc[i + 1U];
                if ((hdr & 0xC1U) == 0x81U) {
                    bool is_rd = ((hdr & 0x04U) != 0U);
                    size_t need = is_rd ? 5U : 7U;
                    /* Verify trailing 0x07 markers if available; wait if truncated */
                    bool looks_like_swd = true;
                    for (size_t k = 2U; k < avail && k < need; k++) {
                        if (acc[i + k] != 0x07U) { looks_like_swd = false; break; }
                    }
                    if (looks_like_swd && avail < need) {
                        break; /* Incomplete SWD header frame; wait for remaining PTY bytes */
                    }
                    if (looks_like_swd) {
                        i += need;
                        pending_orun_dummy_wr = false;
                        pending_orun_dummy_rd = false;
                        just_switched = false;
                        last_was_idle = false;

                        if (is_rd) {
                            /* Flush any queued writes before reading so target state is exact */
                            if (wr_batch_cnt > 0U) { stat_flushes++; (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose); }
                            stat_sync_rd++;
                            uint32_t val = 0;
                            uint8_t  ack = 0x07U, par = 0;
                            omni_status_t st = omni_sjtag_swd_transfer(sj, hdr, &val, &ack, &par, true);
                            if (st != OMNI_OK && ack == 1U) ack = 0x07U;
                            /* If a prior batched write failed and this isn't DP.CTRL/STAT, surface it */
                            if (latched_err_ack != 0U) {
                                if (hdr != 0xA5U && ack == 1U) ack = latched_err_ack;
                                latched_err_ack = 0U;
                            }
                            cached_rd_val         = val;
                            cached_rd_par         = par;
                            has_cached_rd         = (ack == 1U);
                            pending_orun_dummy_rd = (ack != 1U && orundetect);
                            pending_wr            = false;
                            wr_defer_hdr          = false;
                            uint8_t rsp[5] = {
                                0x01U, 0x01U,
                                (uint8_t)(ack & 1U),
                                (uint8_t)((ack >> 1) & 1U),
                                (uint8_t)((ack >> 2) & 1U)
                            };
                            write_all_fd(master, rsp, 5);
                            continue;
                        } else {
                            /* SWD WRITE: pipeline AP writes (0xA3/0x8B/0xBB) & DP_SELECT (0xB1) */
                            bool batchable = (latched_err_ack == 0U) &&
                                             (((hdr & 0x06U) == 0x02U) || (hdr == 0xB1U));
                            if (batchable) {
                                has_cached_rd     = false;
                                pending_wr        = true;
                                wr_defer_hdr      = true;
                                wr_defer_hdr_byte = hdr;
                                uint8_t rsp[7] = { 0x01U, 0x01U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U };
                                write_all_fd(master, rsp, 7);
                                continue;
                            }
                            /* Synchronous SWD WRITE (DP_ABORT, DP_CTRLSTAT, or post-error recovery) */
                            if (wr_batch_cnt > 0U) { stat_flushes++; (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose); }
                            stat_sync_wr++;
                            if (hdr == 0x81U) latched_err_ack = 0U; /* DP_ABORT clears error state */
                            uint8_t ack = 0x07U;
                            omni_status_t st = omni_sjtag_swd_phase_a(sj, hdr, &ack);
                            if (st != OMNI_OK && ack == 1U) ack = 0x07U;
                            has_cached_rd         = false;
                            pending_wr            = (ack == 1U);
                            wr_defer_hdr          = false;
                            last_sync_wr_hdr      = hdr;
                            pending_orun_dummy_wr = (ack != 1U && orundetect);
                            uint8_t rsp[7] = {
                                0x01U, 0x01U,
                                (uint8_t)(ack & 1U),
                                (uint8_t)((ack >> 1) & 1U),
                                (uint8_t)((ack >> 2) & 1U),
                                0x00U, 0x00U
                            };
                            write_all_fd(master, rsp, 7);
                            continue;
                        }
                    }
                }
            }

            /* SWD READ Payload: 06 06 06 06 07 [20..2F] */
            if (b == 0x06U && (has_cached_rd || pending_orun_dummy_rd)) {
                if (avail < 5U) break; /* Wait for all 5 bytes */
                if (acc[i + 1U] == 0x06U && acc[i + 2U] == 0x06U &&
                    acc[i + 3U] == 0x06U && acc[i + 4U] == 0x07U) {
                    bool has_ticks = (avail >= 6U && (acc[i + 5U] & 0xF0U) == 0x20U);
                    i += has_ticks ? 6U : 5U;
                    if (pending_orun_dummy_rd) {
                        /* Firmware TRANSFER already clocked 33 overrun dummy bits */
                        pending_orun_dummy_rd = false;
                        cached_rd_val = 0U;
                        cached_rd_par = 0U;
                    } else if (!has_cached_rd) {
                        (void)omni_sjtag_swd_phase_b_rd(sj, &cached_rd_val, &cached_rd_par);
                    }
                    has_cached_rd = false;
                    uint8_t rsp[6] = {
                        (uint8_t)(cached_rd_val & 0xFFU),
                        (uint8_t)((cached_rd_val >> 8) & 0xFFU),
                        (uint8_t)((cached_rd_val >> 16) & 0xFFU),
                        (uint8_t)((cached_rd_val >> 24) & 0xFFU),
                        cached_rd_par,
                        0x01U
                    };
                    write_all_fd(master, rsp, has_ticks ? 6U : 5U);
                    continue;
                }
            }

            /* Bulk Write (0x10..0x1F): (nbytes = (b & 0x0F) + 1) */
            if ((b & 0xF0U) == 0x10U) {
                size_t cnt = (size_t)(b & 0x0FU) + 1U;
                if (avail < 1U + cnt) break; /* Wait for full bulk payload */
                const uint8_t *payload = acc + i + 1U;
                i += 1U + cnt;

                if (pending_wr && cnt == 5U) {
                    uint32_t wval = (uint32_t)payload[0] | ((uint32_t)payload[1] << 8) |
                                    ((uint32_t)payload[2] << 16) | ((uint32_t)payload[3] << 24);
                    uint8_t  par  = payload[4] & 1U;
                    if (wr_defer_hdr) {
                        wr_batch[wr_batch_cnt].hdr    = wr_defer_hdr_byte;
                        wr_batch[wr_batch_cnt].ack    = 0U;
                        wr_batch[wr_batch_cnt].parity = par;
                        wr_batch[wr_batch_cnt].flags  = 1U; /* no WAIT retry under ORUNDETECT */
                        wr_batch[wr_batch_cnt].data   = wval;
                        wr_batch_cnt++;
                        stat_batched_wr++;
                        wr_defer_hdr = false;
                        pending_wr   = false;
                        if (wr_batch_cnt >= (sizeof(wr_batch) / sizeof(wr_batch[0]))) {
                            stat_flushes++;
                            (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose);
                        }
                    } else {
                        if (last_sync_wr_hdr == 0xA9U) {
                            orundetect = ((wval & 1UL) != 0U);
                        }
                        if (omni_sjtag_swd_phase_b_wr(sj, wval, par) != OMNI_OK) {
                            latched_err_ack = 0x07U;
                        }
                        pending_wr = false;
                    }
                } else if (pending_orun_dummy_wr && cnt == 5U) {
                    /* Firmware PHASE_A already clocked 33 overrun dummy bits */
                    pending_orun_dummy_wr = false;
                } else if (cnt == 1U && payload[0] == 0x00U && !just_switched) {
                    /* OpenOCD sends a single 10 00 (8 idle clocks) after EVERY SWD write
                     * (which STM32 already clocks via cfg.idle_clks=8), and a SECOND 10 00
                     * at the end of a write-only queue. Keep batching across the first 10 00;
                     * flush immediately on the second consecutive 10 00 (or on any READ/10ms idle). */
                    if (last_was_idle && wr_batch_cnt > 0U) {
                        stat_flushes++;
                        (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose);
                    }
                    last_was_idle = true;
                } else {
                    last_was_idle = false;
                    (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose);
                    (void)omni_sjtag_swd_write_bytes(sj, payload, (uint32_t)(cnt * 8U));
                    just_switched = (cnt >= 8U);
                    if (just_switched) {
                        orundetect = false;
                        latched_err_ack = 0U;
                    }
                }

                uint8_t acks[17];
                memset(acks, 0x01, cnt + 1U);
                write_all_fd(master, acks, cnt + 1U);
                continue;
            }

            /* Clock ticks (0x20..0x2F) */
            if ((b & 0xF0U) == 0x20U) {
                i++;
                uint8_t ok = 0x01U;
                write_all_fd(master, &ok, 1);
                continue;
            }
            if ((b & 0xF0U) == 0x30U) {
                if (avail < 2U) break; /* Wait for data byte */
                uint8_t bits = (uint8_t)((b & 0x0FU) + 1U);
                uint8_t val  = acc[i + 1U];
                i += 2U;
                (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose);
                (void)omni_sjtag_swd_write_bytes(sj, &val, bits);
                uint8_t ok = 0x01U;
                write_all_fd(master, &ok, 1);
                continue;
            }
            if (b == 0x06U || b == 0x07U) {
                i++;
                uint8_t z = 0x00U;
                write_all_fd(master, &z, 1);
                continue;
            }

            /* Unrecognized single-byte command: ack 0x01 */
            i++;
            uint8_t ok = 0x01U;
            write_all_fd(master, &ok, 1);
        }

        /* Compact unconsumed partial frame bytes to front of acc[] */
        if (i > 0 && i < acc_len) {
            memmove(acc, acc + i, acc_len - i);
            acc_len -= i;
        } else if (i >= acc_len) {
            acc_len = 0;
        }
    }

    if (wr_batch_cnt > 0U) { stat_flushes++; (void)bp_flush_wr_batch(sj, wr_batch, &wr_batch_cnt, &latched_err_ack, verbose); }
    printf("[OPENOCD-SWD] Stats: batched_wr=%llu flushes=%llu (avg=%.1f) sync_rd=%llu sync_wr=%llu\n",
           (unsigned long long)stat_batched_wr, (unsigned long long)stat_flushes,
           stat_flushes ? ((double)stat_batched_wr / (double)stat_flushes) : 0.0,
           (unsigned long long)stat_sync_rd, (unsigned long long)stat_sync_wr);
    fflush(stdout);
    if (created_link && link_path && link_path[0]) {
        char target_buf[256];
        ssize_t rl = readlink(link_path, target_buf, sizeof(target_buf) - 1U);
        if (rl > 0) {
            target_buf[rl] = '\0';
            if (strcmp(target_buf, sname) == 0) unlink(link_path);
        }
    }
    close(slave);
    close(master);
    return 0;
}
#endif

/* ============================================================================
 * MODE 2: OpenOCD `remote_bitbang` TCP Server (JTAG + SWD)
 *
 * Works out-of-the-box with stock `/usr/bin/openocd`:
 *   adapter driver remote_bitbang
 *   remote_bitbang host 127.0.0.1
 *   remote_bitbang port 9824
 * ============================================================================ */
static sj_sock_t make_tcp_listener(uint16_t port)
{
    sj_sock_t s = socket(AF_INET, SOCK_STREAM, 0);
    if (s == SJ_INV_SOCK) return SJ_INV_SOCK;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof(one));
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port        = htons(port);
    if (bind(s, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(s, 2) != 0) {
        sj_close_sock(s);
        return SJ_INV_SOCK;
    }
    return s;
}

static int run_openocd_rbb_server(omni_sjtag_t *sj, uint16_t port, bool verbose)
{
    sj_sock_t srv = make_tcp_listener(port);
    if (srv == SJ_INV_SOCK) { sj_print_sock_err("rbb listen"); return 1; }
    printf("[OPENOCD-RBB] Listening on 127.0.0.1:%u (OpenOCD remote_bitbang JTAG/SWD)\n", port);
    fflush(stdout);

    while (!g_stop) {
        if (sj_sock_poll_read(srv, 200) <= 0) continue;
        sj_sock_t cli = accept(srv, NULL, NULL);
        if (cli == SJ_INV_SOCK) continue;
        int one = 1;
        setsockopt(cli, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
        printf("[OPENOCD-RBB] Client connected.\n");
        fflush(stdout);

        uint8_t cmd_buf[OMNI_SJTAG_MAX_DATA];
        uint8_t rx_buf[OMNI_SJTAG_MAX_DATA];
        while (!g_stop) {
            int pr = sj_sock_poll_read(cli, 200);
            if (pr == 0) continue;
            if (pr < 0) {
                if (sj_last_eintr()) continue;
                break;
            }
            int n = sj_sock_recv(cli, cmd_buf, sizeof(cmd_buf), 0);
            if (n <= 0) break;

            bool quit = false;
            for (int i = 0; i < n; i++) {
                if (cmd_buf[i] == 'Q') { quit = true; n = i; break; }
            }
            if (n > 0) {
                size_t rx_len = 0;
                omni_status_t st = omni_sjtag_bitbang_batch(sj, cmd_buf, (size_t)n,
                                                            rx_buf, sizeof(rx_buf), &rx_len);
                if (verbose || st != OMNI_OK) {
                    fprintf(stderr, "[RBB] batch %d cmds -> %zu reads (st=%s)\n",
                            n, rx_len, omni_status_str(st));
                }
                if (st != OMNI_OK) break; /* Never desynchronize OpenOCD bitbang stream */
                if (rx_len > 0 && !sj_sock_write_all(cli, rx_buf, rx_len)) break;
            }
            if (quit) break;
        }
        sj_close_sock(cli);
        printf("[OPENOCD-RBB] Client disconnected.\n");
        fflush(stdout);
    }
    sj_close_sock(srv);
    return 0;
}

/* ============================================================================
 * MODE 3: Direct High-Speed GDB Remote Serial Protocol (RSP) Server
 *
 * Connect with `gdb-multiarch` / `arm-none-eabi-gdb`:
 *   target remote 127.0.0.1:3333
 * Supports: halt, stepi, continue, Ctrl-C, hardware FPB breakpoints,
 *           registers, memory read/write, `load` flash programming, `monitor`.
 * ============================================================================ */
static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void put_hex_u32_le(char *dst, uint32_t v)
{
    static const char hx[] = "0123456789abcdef";
    for (int i = 0; i < 4; i++) {
        uint8_t b = (uint8_t)((v >> (i * 8)) & 0xFFU);
        dst[i * 2]     = hx[b >> 4];
        dst[i * 2 + 1] = hx[b & 0x0F];
    }
}

static bool get_hex_u32_le_checked(const char *src, size_t avail, uint32_t *out)
{
    if (avail < 8U) return false;
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) {
        int hi = hex_nibble(src[i * 2]);
        int lo = hex_nibble(src[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        v |= ((uint32_t)((hi << 4) | lo) << (i * 8));
    }
    *out = v;
    return true;
}

static bool gdb_send_pkt(sj_sock_t fd, const char *payload)
{
    size_t len = strlen(payload);
    uint8_t csum = 0;
    for (size_t i = 0; i < len; i++) csum += (uint8_t)payload[i];
    char *frame = (char *)malloc(len + 8);
    if (!frame) return false;
    int flen = snprintf(frame, len + 8, "$%s#%02x", payload, (unsigned)csum);
    bool ok = (flen > 0) && sj_sock_write_all(fd, (const uint8_t *)frame, (size_t)flen);
    free(frame);
    return ok;
}

static int gdb_recv_pkt(sj_sock_t fd, char *out, size_t cap, bool *out_ctrl_c)
{
    if (out_ctrl_c) *out_ctrl_c = false;
    while (!g_stop) {
        uint8_t ch = 0;
        while (!g_stop) {
            int pr = sj_sock_poll_read(fd, 200);
            if (pr == 0) continue;
            if (pr < 0) {
                if (sj_last_eintr()) continue;
                return -1;
            }
            int n = sj_sock_recv(fd, &ch, 1, 0);
            if (n < 0 && sj_last_eintr()) continue;
            if (n <= 0) return -1;
            if (ch == 0x03U) {
                if (out_ctrl_c) *out_ctrl_c = true;
                return 0;
            }
            if (ch == '$') break;
        }
        if (g_stop) return -1;

        size_t  pos      = 0;
        uint8_t sum      = 0;
        bool    overflow = false;
        while (!g_stop) {
            if (!read_exact_sock(fd, &ch, 1, 5000)) return -1;
            if (ch == '#') break;
            sum = (uint8_t)(sum + ch);
            if (pos + 1U < cap) out[pos++] = (char)ch;
            else overflow = true;
        }
        out[pos] = '\0';
        uint8_t csum_hex[2];
        if (!read_exact_sock(fd, csum_hex, 2, 2000)) return -1;
        int hi = hex_nibble((char)csum_hex[0]);
        int lo = hex_nibble((char)csum_hex[1]);
        if (overflow || hi < 0 || lo < 0 || ((uint8_t)((hi << 4) | lo) != sum)) {
            uint8_t nack = '-';
            if (!sj_sock_write_all(fd, &nack, 1)) return -1;
            continue;
        }
        uint8_t ack = '+';
        if (!sj_sock_write_all(fd, &ack, 1)) return -1;
        return (int)pos;
    }
    return -1;
}

static const char GDB_TARGET_XML[] =
    "<?xml version=\"1.0\"?>"
    "<!DOCTYPE target SYSTEM \"gdb-target.dtd\">"
    "<target><architecture>arm</architecture>"
    "<feature name=\"org.gnu.gdb.arm.m-profile\">"
    "<reg name=\"r0\" bitsize=\"32\" regnum=\"0\"/>"
    "<reg name=\"r1\" bitsize=\"32\"/>"
    "<reg name=\"r2\" bitsize=\"32\"/>"
    "<reg name=\"r3\" bitsize=\"32\"/>"
    "<reg name=\"r4\" bitsize=\"32\"/>"
    "<reg name=\"r5\" bitsize=\"32\"/>"
    "<reg name=\"r6\" bitsize=\"32\"/>"
    "<reg name=\"r7\" bitsize=\"32\"/>"
    "<reg name=\"r8\" bitsize=\"32\"/>"
    "<reg name=\"r9\" bitsize=\"32\"/>"
    "<reg name=\"r10\" bitsize=\"32\"/>"
    "<reg name=\"r11\" bitsize=\"32\"/>"
    "<reg name=\"r12\" bitsize=\"32\"/>"
    "<reg name=\"sp\" bitsize=\"32\" type=\"data_ptr\"/>"
    "<reg name=\"lr\" bitsize=\"32\"/>"
    "<reg name=\"pc\" bitsize=\"32\" type=\"code_ptr\"/>"
    "<reg name=\"xpsr\" bitsize=\"32\" regnum=\"25\"/>"
    "</feature></target>";

static void gdb_build_memmap_xml(const omni_sjtag_target_t *tgt, char *out, size_t cap)
{
    static const char hdr[] =
        "<?xml version=\"1.0\"?>"
        "<!DOCTYPE memory-map PUBLIC \"+//IDN gnu.org//DTD GDB Memory Map V1.0//EN\" \"http://sourceware.org/gdb/gdb-memory-map.dtd\">"
        "<memory-map>";
    if (tgt->family == OMNI_SJTAG_TGT_STM32F4) {
        bool dual_bank = (tgt->flash_kb > 1024U);
        snprintf(out, cap,
                 "%s"
                 "<memory type=\"ram\" start=\"0x10000000\" length=\"0x10000\"/>"
                 "<memory type=\"ram\" start=\"0x20000000\" length=\"0x%X\"/>"
                 "<memory type=\"flash\" start=\"0x08000000\" length=\"0x10000\"><property name=\"blocksize\">0x4000</property></memory>"
                 "<memory type=\"flash\" start=\"0x08010000\" length=\"0x10000\"><property name=\"blocksize\">0x10000</property></memory>"
                 "<memory type=\"flash\" start=\"0x08020000\" length=\"0xE0000\"><property name=\"blocksize\">0x20000</property></memory>"
                 "%s</memory-map>",
                 hdr,
                 (tgt->ram_kb >= 256U) ? 0x30000U : 0x20000U,
                 dual_bank
                 ? "<memory type=\"flash\" start=\"0x08100000\" length=\"0x10000\"><property name=\"blocksize\">0x4000</property></memory>"
                   "<memory type=\"flash\" start=\"0x08110000\" length=\"0x10000\"><property name=\"blocksize\">0x10000</property></memory>"
                   "<memory type=\"flash\" start=\"0x08120000\" length=\"0xE0000\"><property name=\"blocksize\">0x20000</property></memory>"
                 : "");
    } else if (tgt->family == OMNI_SJTAG_TGT_STM32F1) {
        uint16_t st_dev = (uint16_t)(tgt->dev_id & 0x0FFFUL);
        uint32_t psz    = (st_dev == 0x414U || st_dev == 0x418U) ? 0x800U : 0x400U;
        uint32_t flen   = (tgt->flash_kb ? tgt->flash_kb : 128U) * 1024U;
        uint32_t rlen   = (tgt->ram_kb ? tgt->ram_kb : 20U) * 1024U;
        snprintf(out, cap,
                 "%s"
                 "<memory type=\"ram\" start=\"0x20000000\" length=\"0x%X\"/>"
                 "<memory type=\"flash\" start=\"0x08000000\" length=\"0x%X\"><property name=\"blocksize\">0x%X</property></memory>"
                 "</memory-map>",
                 hdr, rlen, flen, psz);
    } else if (tgt->family == OMNI_SJTAG_TGT_NRF52) {
        uint32_t flen = (tgt->flash_kb ? tgt->flash_kb : 512U) * 1024U;
        uint32_t rlen = (tgt->ram_kb ? tgt->ram_kb : 64U) * 1024U;
        snprintf(out, cap,
                 "%s"
                 "<memory type=\"ram\" start=\"0x20000000\" length=\"0x%X\"/>"
                 "<memory type=\"flash\" start=\"0x00000000\" length=\"0x%X\"><property name=\"blocksize\">0x1000</property></memory>"
                 "</memory-map>",
                 hdr, rlen, flen);
    } else {
        snprintf(out, cap,
                 "%s<memory type=\"ram\" start=\"0x00000000\" length=\"0xFFFFFFFF\"/></memory-map>",
                 hdr);
    }
}

static void gdb_send_xfer(sj_sock_t fd, const char *doc, const char *annex_off_len)
{
    const char *colon = strchr(annex_off_len, ':');
    if (!colon) { gdb_send_pkt(fd, "E01"); return; }
    unsigned long off = 0, len = 0;
    if (sscanf(colon + 1, "%lx,%lx", &off, &len) != 2) { gdb_send_pkt(fd, "E01"); return; }
    size_t dlen = strlen(doc);
    if (off >= dlen) { gdb_send_pkt(fd, "l"); return; }
    size_t rem = dlen - off;
    size_t n   = (len < rem) ? len : rem;
    if (n > 1800) n = 1800;
    char *out = (char *)malloc(n + 2);
    if (!out) { gdb_send_pkt(fd, "E01"); return; }
    out[0] = (off + n >= dlen) ? 'l' : 'm';
    memcpy(out + 1, doc + off, n);
    out[n + 1] = '\0';
    gdb_send_pkt(fd, out);
    free(out);
}

static void gdb_send_hex_text(sj_sock_t fd, const char *txt)
{
    static const char hx[] = "0123456789abcdef";
    size_t n = strlen(txt);
    char *out = (char *)malloc(n * 2 + 2);
    if (!out) { gdb_send_pkt(fd, "E01"); return; }
    for (size_t i = 0; i < n; i++) {
        out[i * 2]     = hx[((uint8_t)txt[i]) >> 4];
        out[i * 2 + 1] = hx[((uint8_t)txt[i]) & 0x0F];
    }
    out[n * 2] = '\0';
    gdb_send_pkt(fd, out);
    free(out);
}

static int run_gdb_server(omni_sjtag_t *sj, uint16_t port, bool verbose)
{
    omni_sjtag_target_t tgt;
    omni_status_t st = omni_sjtag_connect(sj, false, &tgt);
    if (st != OMNI_OK) {
        fprintf(stderr, "[GDB] Target connect failed: %s\n", omni_status_str(st));
        return 1;
    }
    printf("[GDB] Attached target: %s (DPIDR=0x%08X, CPUID=0x%08X)\n",
           tgt.name, tgt.dpidr, tgt.cpuid);

    sj_sock_t srv = make_tcp_listener(port);
    if (srv == SJ_INV_SOCK) { sj_print_sock_err("gdb listen"); return 1; }
    printf("[GDB] RSP server listening on 127.0.0.1:%u\n", port);
    printf("[GDB] Connect with: gdb-multiarch -ex \"target remote 127.0.0.1:%u\"\n", port);
    fflush(stdout);

    char memmap_xml[1536];
    gdb_build_memmap_xml(&tgt, memmap_xml, sizeof(memmap_xml));

    char pkt[4096];
    while (!g_stop) {
        if (sj_sock_poll_read(srv, 200) <= 0) continue;
        sj_sock_t cli = accept(srv, NULL, NULL);
        if (cli == SJ_INV_SOCK) continue;
        int one = 1;
        setsockopt(cli, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
        printf("[GDB] Client connected — halting target.\n");
        fflush(stdout);
        (void)omni_sjtag_cpu_halt(sj);

        while (!g_stop) {
            bool ctrl_c = false;
            int plen = gdb_recv_pkt(cli, pkt, sizeof(pkt), &ctrl_c);
            if (plen < 0) break;
            if (ctrl_c) {
                (void)omni_sjtag_cpu_halt(sj);
                gdb_send_pkt(cli, "S02");
                continue;
            }
            if (verbose) fprintf(stderr, "[GDB-RX] %.*s\n", plen > 120 ? 120 : plen, pkt);

            if (pkt[0] == '?') {
                gdb_send_pkt(cli, "S05");
            } else if (strncmp(pkt, "qSupported", 10) == 0) {
                gdb_send_pkt(cli, "PacketSize=f80;qXfer:features:read+;qXfer:memory-map:read+;vContSupported+");
            } else if (strncmp(pkt, "qXfer:features:read:target.xml:", 31) == 0) {
                gdb_send_xfer(cli, GDB_TARGET_XML, pkt + 30);
            } else if (strncmp(pkt, "qXfer:memory-map:read::", 23) == 0) {
                gdb_send_xfer(cli, memmap_xml, pkt + 22);
            } else if (strcmp(pkt, "qAttached") == 0) {
                gdb_send_pkt(cli, "1");
            } else if (strcmp(pkt, "qC") == 0) {
                gdb_send_pkt(cli, "QC1");
            } else if (strcmp(pkt, "qfThreadInfo") == 0) {
                gdb_send_pkt(cli, "m1");
            } else if (strcmp(pkt, "qsThreadInfo") == 0) {
                gdb_send_pkt(cli, "l");
            } else if (pkt[0] == 'H') {
                gdb_send_pkt(cli, "OK");
            } else if (pkt[0] == 'g') {
                omni_sjtag_regs_t regs;
                if (omni_sjtag_regs_read(sj, &regs) == OMNI_OK) {
                    char out[17 * 8 + 2];
                    for (int i = 0; i < 16; i++) put_hex_u32_le(out + i * 8, regs.r[i]);
                    put_hex_u32_le(out + 16 * 8, regs.xpsr);
                    out[17 * 8] = '\0';
                    gdb_send_pkt(cli, out);
                } else {
                    gdb_send_pkt(cli, "E01");
                }
            } else if (pkt[0] == 'G') {
                size_t hex_len = (size_t)(plen > 1 ? plen - 1 : 0);
                if (hex_len == 0 || (hex_len % 8U) != 0U) {
                    gdb_send_pkt(cli, "E01");
                } else {
                    size_t nreg = hex_len / 8U;
                    bool ok = true;
                    for (size_t i = 0; i < nreg && i < 17 && ok; i++) {
                        uint32_t v = 0;
                        if (!get_hex_u32_le_checked(pkt + 1 + i * 8, hex_len - i * 8, &v)) {
                            ok = false;
                            break;
                        }
                        if (omni_sjtag_reg_write(sj, (uint8_t)i, v) != OMNI_OK) ok = false;
                    }
                    gdb_send_pkt(cli, ok ? "OK" : "E01");
                }
            } else if (pkt[0] == 'p') {
                char *endp = NULL;
                unsigned long rn = strtoul(pkt + 1, &endp, 16);
                if (!endp || *endp != '\0') {
                    gdb_send_pkt(cli, "E01");
                } else if (rn <= 15UL || rn == 25UL) {
                    uint8_t cm_rn = (rn == 25UL) ? 16U : (uint8_t)rn;
                    uint32_t v = 0;
                    if (omni_sjtag_reg_read(sj, cm_rn, &v) == OMNI_OK) {
                        char out[10];
                        put_hex_u32_le(out, v);
                        out[8] = '\0';
                        gdb_send_pkt(cli, out);
                    } else {
                        gdb_send_pkt(cli, "E01");
                    }
                } else {
                    gdb_send_pkt(cli, ""); /* Unsupported register number */
                }
            } else if (pkt[0] == 'P') {
                const char *eq = strchr(pkt + 1, '=');
                if (eq) {
                    char *endp = NULL;
                    unsigned long rn = strtoul(pkt + 1, &endp, 16);
                    uint32_t v = 0;
                    size_t val_len = (size_t)((pkt + plen) - (eq + 1));
                    if (endp == eq && (rn <= 15UL || rn == 25UL) &&
                        get_hex_u32_le_checked(eq + 1, val_len, &v)) {
                        uint8_t cm_rn = (rn == 25UL) ? 16U : (uint8_t)rn;
                        gdb_send_pkt(cli, (omni_sjtag_reg_write(sj, cm_rn, v) == OMNI_OK) ? "OK" : "E01");
                    } else {
                        gdb_send_pkt(cli, "E01");
                    }
                } else {
                    gdb_send_pkt(cli, "E01");
                }
            } else if (pkt[0] == 'm') {
                unsigned long addr = 0, len = 0;
                if (sscanf(pkt + 1, "%lx,%lx", &addr, &len) != 2) {
                    gdb_send_pkt(cli, "E01");
                } else {
                    if (len > 1024) len = 1024;
                    uint8_t mbuf[1024];
                    if (len == 0) {
                        gdb_send_pkt(cli, "");
                    } else if (omni_sjtag_mem_read(sj, (uint32_t)addr, mbuf, len) == OMNI_OK) {
                        static const char hx[] = "0123456789abcdef";
                        char out[2050];
                        for (unsigned long i = 0; i < len; i++) {
                            out[i * 2]     = hx[mbuf[i] >> 4];
                            out[i * 2 + 1] = hx[mbuf[i] & 0x0F];
                        }
                        out[len * 2] = '\0';
                        gdb_send_pkt(cli, out);
                    } else {
                        gdb_send_pkt(cli, "E01");
                    }
                }
            } else if (pkt[0] == 'M') {
                unsigned long addr = 0, len = 0;
                const char *colon = strchr(pkt + 1, ':');
                size_t hex_avail = colon ? (size_t)((pkt + plen) - (colon + 1)) : 0;
                if (colon && sscanf(pkt + 1, "%lx,%lx", &addr, &len) == 2 &&
                    len <= 1024 && hex_avail >= len * 2UL) {
                    uint8_t mbuf[1024];
                    bool hex_ok = true;
                    for (unsigned long i = 0; i < len; i++) {
                        int hi = hex_nibble(colon[1 + i * 2]);
                        int lo = hex_nibble(colon[1 + i * 2 + 1]);
                        if (hi < 0 || lo < 0) { hex_ok = false; break; }
                        mbuf[i] = (uint8_t)((hi << 4) | lo);
                    }
                    if (!hex_ok) {
                        gdb_send_pkt(cli, "E01");
                    } else {
                        omni_status_t wst = (len == 0) ? OMNI_OK : omni_sjtag_mem_write(sj, (uint32_t)addr, mbuf, len);
                        gdb_send_pkt(cli, (wst == OMNI_OK) ? "OK" : "E01");
                    }
                } else {
                    gdb_send_pkt(cli, "E01");
                }
            } else if (pkt[0] == 's' || strncmp(pkt, "vCont;s", 7) == 0) {
                omni_status_t sst = OMNI_OK;
                if (pkt[0] == 's' && pkt[1] != '\0') {
                    char *endp = NULL;
                    unsigned long new_pc = strtoul(pkt + 1, &endp, 16);
                    if (endp && *endp == '\0') {
                        sst = omni_sjtag_reg_write(sj, 15, (uint32_t)new_pc);
                    } else {
                        sst = OMNI_ERR_INVALID_ARG;
                    }
                }
                if (sst == OMNI_OK) sst = omni_sjtag_cpu_step(sj, 1, NULL);
                gdb_send_pkt(cli, (sst == OMNI_OK) ? "S05" : "E01");
            } else if (pkt[0] == 'c' || strncmp(pkt, "vCont;c", 7) == 0) {
                omni_status_t cst = OMNI_OK;
                if (pkt[0] == 'c' && pkt[1] != '\0') {
                    char *endp = NULL;
                    unsigned long new_pc = strtoul(pkt + 1, &endp, 16);
                    if (endp && *endp == '\0') {
                        cst = omni_sjtag_reg_write(sj, 15, (uint32_t)new_pc);
                    } else {
                        cst = OMNI_ERR_INVALID_ARG;
                    }
                }
                if (cst != OMNI_OK) {
                    gdb_send_pkt(cli, "E01");
                    continue;
                }
                (void)omni_sjtag_cpu_run(sj);
                /* Poll target halt status OR Ctrl-C from GDB client (MSG_PEEK avoids eating '$') */
                bool stopped = false;
                bool client_closed = false;
                while (!g_stop && !stopped) {
                    int pr = sj_sock_poll_read(cli, 25);
                    if (pr > 0) {
                        uint8_t b = 0;
                        int r = sj_sock_recv(cli, &b, 1, MSG_PEEK);
                        if (r <= 0) { client_closed = true; stopped = true; break; }
                        if (b == 0x03U) {
                            (void)sj_sock_recv(cli, &b, 1, 0); /* Consume Ctrl-C */
                            (void)omni_sjtag_cpu_halt(sj);
                            gdb_send_pkt(cli, "S02");
                            stopped = true;
                            break;
                        }
                        if (b == '$') {
                            /* GDB sent a packet while running; halt and leave '$' in socket for main loop */
                            (void)omni_sjtag_cpu_halt(sj);
                            stopped = true;
                            break;
                        }
                        (void)sj_sock_recv(cli, &b, 1, 0); /* Discard stray '+'/'-' ack */
                    }
                    bool halted = false;
                    if (omni_sjtag_cpu_is_halted(sj, &halted, NULL) == OMNI_OK && halted) {
                        gdb_send_pkt(cli, "S05");
                        stopped = true;
                    }
                }
                if (client_closed) break;
            } else if (strcmp(pkt, "vCont?") == 0) {
                gdb_send_pkt(cli, "vCont;c;s");
            } else if (pkt[0] == 'Z' && (pkt[1] == '0' || pkt[1] == '1') && pkt[2] == ',') {
                unsigned long addr = 0;
                if (sscanf(pkt + 3, "%lx", &addr) == 1) {
                    omni_status_t bst = omni_sjtag_bp_set(sj, (uint32_t)addr, NULL);
                    gdb_send_pkt(cli, (bst == OMNI_OK) ? "OK" : "E01");
                } else {
                    gdb_send_pkt(cli, "E01");
                }
            } else if (pkt[0] == 'z' && (pkt[1] == '0' || pkt[1] == '1') && pkt[2] == ',') {
                unsigned long addr = 0;
                if (sscanf(pkt + 3, "%lx", &addr) == 1) {
                    omni_status_t bst = omni_sjtag_bp_clear(sj, (uint32_t)addr);
                    gdb_send_pkt(cli, (bst == OMNI_OK) ? "OK" : "E01");
                } else {
                    gdb_send_pkt(cli, "E01");
                }
            } else if (strncmp(pkt, "vFlashErase:", 12) == 0) {
                unsigned long addr = 0, len = 0;
                if (sscanf(pkt + 12, "%lx,%lx", &addr, &len) == 2 && len > 0) {
                    omni_status_t est = omni_sjtag_flash_erase(sj, (uint32_t)addr, (uint32_t)len);
                    gdb_send_pkt(cli, (est == OMNI_OK) ? "OK" : "E01");
                } else {
                    gdb_send_pkt(cli, "E01");
                }
            } else if (strncmp(pkt, "vFlashWrite:", 12) == 0) {
                unsigned long addr = 0;
                const char *colon = strchr(pkt + 12, ':');
                if (colon) {
                    char *endp = NULL;
                    addr = strtoul(pkt + 12, &endp, 16);
                    if (endp != colon) {
                        gdb_send_pkt(cli, "E01");
                        continue;
                    }
                    /* Unescape GDB binary payload (0x7d escapes next byte ^ 0x20); reject overflow */
                    uint8_t bin[4096];
                    size_t  blen = 0;
                    const char *p = colon + 1;
                    const char *end = pkt + plen;
                    bool decode_ok = true;
                    while (p < end) {
                        if (blen >= sizeof(bin)) { decode_ok = false; break; }
                        uint8_t c = (uint8_t)*p++;
                        if (c == 0x7DU) {
                            if (p >= end) { decode_ok = false; break; }
                            c = (uint8_t)((*p++) ^ 0x20U);
                        }
                        bin[blen++] = c;
                    }
                    if (!decode_ok) {
                        gdb_send_pkt(cli, "E01");
                    } else {
                        omni_status_t wst = (blen == 0) ? OMNI_OK : omni_sjtag_flash_write(sj, (uint32_t)addr, bin, blen, NULL, NULL);
                        gdb_send_pkt(cli, (wst == OMNI_OK) ? "OK" : "E01");
                    }
                } else {
                    gdb_send_pkt(cli, "E01");
                }
            } else if (strcmp(pkt, "vFlashDone") == 0) {
                gdb_send_pkt(cli, "OK");
            } else if (strncmp(pkt, "qRcmd,", 6) == 0) {
                char mcmd[256] = {0};
                size_t hex_bytes = (size_t)(plen > 6 ? plen - 6 : 0);
                if ((hex_bytes & 1U) != 0U) {
                    gdb_send_pkt(cli, "E01");
                    continue;
                }
                size_t hlen = hex_bytes / 2U;
                if (hlen >= sizeof(mcmd)) hlen = sizeof(mcmd) - 1;
                bool hex_ok = true;
                for (size_t i = 0; i < hlen; i++) {
                    int hi = hex_nibble(pkt[6 + i * 2]);
                    int lo = hex_nibble(pkt[6 + i * 2 + 1]);
                    if (hi < 0 || lo < 0) { hex_ok = false; break; }
                    mcmd[i] = (char)((hi << 4) | lo);
                }
                if (!hex_ok) {
                    gdb_send_pkt(cli, "E01");
                    continue;
                }
                char reply[256] = {0};
                if (strstr(mcmd, "reset halt")) {
                    omni_sjtag_cpu_reset(sj, true, false);
                    snprintf(reply, sizeof(reply), "Target reset and halted.\n");
                } else if (strstr(mcmd, "reset run") || strcmp(mcmd, "reset") == 0) {
                    omni_sjtag_cpu_reset(sj, false, false);
                    snprintf(reply, sizeof(reply), "Target reset and running.\n");
                } else if (strcmp(mcmd, "halt") == 0) {
                    omni_sjtag_cpu_halt(sj);
                    snprintf(reply, sizeof(reply), "Target halted.\n");
                } else if (strstr(mcmd, "info") || strstr(mcmd, "dma")) {
                    omni_sjtag_info_t info;
                    omni_sjtag_get_info(sj, &info);
                    snprintf(reply, sizeof(reply),
                             "Target=%s | SJTAG freq=%uHz DMA=%u (dma_xfers=%u cpu_xfers=%u bits=%u)\n",
                             sj->target.name, info.actual_freq_hz, info.cfg.use_dma,
                             info.dma_xfers, info.cpu_xfers, info.total_bits);
                } else {
                    snprintf(reply, sizeof(reply), "Monitor cmds: reset halt | reset run | halt | info | dma\n");
                }
                gdb_send_hex_text(cli, reply);
            } else if (pkt[0] == 'D' || pkt[0] == 'k') {
                (void)omni_sjtag_bp_clear_all(sj);
                (void)omni_sjtag_cpu_detach(sj);
                if (pkt[0] == 'D') gdb_send_pkt(cli, "OK");
                break;
            } else {
                gdb_send_pkt(cli, "");
            }
        }
        sj_close_sock(cli);
        printf("[GDB] Client disconnected.\n");
        fflush(stdout);
    }

    sj_close_sock(srv);
    return 0;
}

static void usage(const char *prog)
{
    printf("OmniPy Synthetic JTAG / SWD — OpenOCD Glue, GDB Server & PC CLI\n\n"
           "Usage: %s [options] <command>\n\n"
           "Options:\n"
           "  --target <uri>          zudp://192.168.0.8:15555 | ztcp://... | serial:///dev/ttyACM1\n"
           "  --iface <swd|jtag>      Protocol interface (default: swd)\n"
           "  --freq <hz>             Clock frequency 1000..4000000 Hz (default: 1000000)\n"
           "  --cpol <0|1>            Clock idle polarity (default: 0)\n"
           "  --cpha <0|1>            Sample phase (default: 0 for SWD, 1 for JTAG)\n"
           "  --invert <hex>          Signal invert bitmask (bit0=TCK,1=TMS,2=TDI,3=TDO,4=SRST)\n"
           "  --msb                   MSB-first bit order (default: LSB-first)\n"
           "  --dma <0|1>             Enable STM32 TIM8+DMA2 waveform pacing (default: 1)\n"
           "  --srst <0|1>            Enable nSRST pin control (default: 1)\n"
           "  --verbose               Log bridge protocol traffic\n\n"
           "Server / Glue Commands:\n"
           "  --openocd-swd-pty <path>  Start OpenOCD 0.12.0 Bus Pirate SWD PTY glue (e.g. /tmp/omni_sjtag_swd)\n"
           "  --openocd-rbb-port <port> Start OpenOCD remote_bitbang TCP glue (default port: 9824)\n"
           "  --gdb-port <port>         Start direct high-speed GDB RSP server (default port: 3333)\n\n"
           "Direct CLI Commands:\n"
           "  probe                   Connect & identify target + print TIM8+DMA2 telemetry\n"
           "  jtag-scan               Scan IEEE 1149.1 JTAG TAP IDCODEs\n"
           "  halt | run | regs       Halt target, resume running, or dump all Cortex-M4 registers\n"
           "  step [N]                Single-step N instructions and display updated PC & regs\n"
           "  reset [halt]            Reset target (optionally halted at Reset_Handler)\n"
           "  read <hex_addr> <len>   Hex dump target memory via 1 KB DMA burst\n"
           "  flash <file> [hex_addr] Program .bin/.hex/.elf/.srec directly from PC over Z-Protocol\n",
           prog);
}

int main(int argc, char **argv)
{
    signal(SIGINT,  on_sig);
    signal(SIGTERM, on_sig);
#if defined(_WIN32) || defined(WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "ERROR: WSAStartup failed\n");
        return 1;
    }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    signal(SIGPIPE, SIG_IGN);
#endif

    const char *uri       = "zudp://192.168.0.8:15555";
    omni_sjtag_iface_t iface = OMNI_SJTAG_IFACE_SWD;
    uint32_t freq_hz      = 1000000U;
    int cpol = 0, cpha = -1, use_dma = 1, use_srst = 1, msb = 0;
    uint8_t invert_mask   = 0U;
    bool verbose          = false;

    const char *swd_pty   = NULL;
    int rbb_port          = 0;
    int gdb_port          = 0;
    int cmd_idx           = -1;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--target") == 0 && i + 1 < argc) { uri = argv[++i]; }
        else if (strcmp(argv[i], "--iface") == 0 && i + 1 < argc) {
            const char *s = argv[++i];
            if (sj_strcasecmp(s, "jtag") == 0) iface = OMNI_SJTAG_IFACE_JTAG;
            else if (sj_strcasecmp(s, "swd") == 0) iface = OMNI_SJTAG_IFACE_SWD;
            else { fprintf(stderr, "ERROR: Invalid --iface '%s' (expected swd or jtag)\n", s); return 1; }
        }
        else if (strcmp(argv[i], "--freq") == 0 && i + 1 < argc) { freq_hz = (uint32_t)strtoul(argv[++i], NULL, 0); }
        else if (strcmp(argv[i], "--cpol") == 0 && i + 1 < argc) { cpol = atoi(argv[++i]); }
        else if (strcmp(argv[i], "--cpha") == 0 && i + 1 < argc) { cpha = atoi(argv[++i]); }
        else if (strcmp(argv[i], "--invert") == 0 && i + 1 < argc) { invert_mask = (uint8_t)strtoul(argv[++i], NULL, 0); }
        else if (strcmp(argv[i], "--msb") == 0) { msb = 1; }
        else if (strcmp(argv[i], "--dma") == 0 && i + 1 < argc) { use_dma = atoi(argv[++i]); }
        else if (strcmp(argv[i], "--srst") == 0 && i + 1 < argc) { use_srst = atoi(argv[++i]); }
        else if (strcmp(argv[i], "--verbose") == 0) { verbose = true; }
        else if (strcmp(argv[i], "--openocd-swd-pty") == 0 && i + 1 < argc) { swd_pty = argv[++i]; }
        else if (strcmp(argv[i], "--openocd-rbb-port") == 0 && i + 1 < argc) {
            rbb_port = atoi(argv[++i]);
            if (rbb_port < 1 || rbb_port > 65535) { fprintf(stderr, "ERROR: Invalid --openocd-rbb-port\n"); return 1; }
        }
        else if (strcmp(argv[i], "--gdb-port") == 0 && i + 1 < argc) {
            gdb_port = atoi(argv[++i]);
            if (gdb_port < 1 || gdb_port > 65535) { fprintf(stderr, "ERROR: Invalid --gdb-port\n"); return 1; }
        }
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) { usage(argv[0]); return 0; }
        else if (argv[i][0] != '-') { cmd_idx = i; break; }
    }

    if (!swd_pty && rbb_port == 0 && gdb_port == 0 && cmd_idx < 0) {
        usage(argv[0]);
        return 1;
    }

    omni_device_t *dev = omni_connect(uri);
    if (!dev) {
        fprintf(stderr, "ERROR: Failed to connect to OmniPy at %s\n", uri);
        return 1;
    }
    omni_set_timeout_ms(dev, 5000);

    omni_sjtag_config_t cfg = omni_sjtag_default_config(iface, freq_hz);
    if (swd_pty) cfg.idle_clks = 8U; /* Full 8 idle SWCLKs per transfer for OpenOCD ORUNDETECT=1 AHB-AP settle */
    cfg.cpol        = (uint8_t)(cpol ? 1 : 0);
    if (cpha >= 0) cfg.cpha = (uint8_t)(cpha ? 1 : 0);
    cfg.bit_order   = (uint8_t)(msb ? 1 : 0);
    cfg.use_dma     = (uint8_t)(use_dma ? 1 : 0);
    cfg.invert_mask = invert_mask;
    if (!use_srst) cfg.flags &= (uint8_t)~OMNI_SJTAG_CFG_USE_SRST;

    omni_sjtag_t sj;
    omni_status_t st = omni_sjtag_open(&sj, dev, &cfg);
    if (st != OMNI_OK) {
        fprintf(stderr, "ERROR: omni_sjtag_open failed: %s\n", omni_status_str(st));
        omni_disconnect(dev);
        return 1;
    }

    int ret = 0;
    if (swd_pty) {
        ret = run_openocd_swd_pty(&sj, swd_pty, verbose);
    } else if (rbb_port > 0) {
        ret = run_openocd_rbb_server(&sj, (uint16_t)rbb_port, verbose);
    } else if (gdb_port > 0) {
        ret = run_gdb_server(&sj, (uint16_t)gdb_port, verbose);
    } else {
        const char *cmd = argv[cmd_idx];
        if (strcmp(cmd, "probe") == 0) {
            omni_sjtag_target_t tgt;
            st = omni_sjtag_connect(&sj, false, &tgt);
            printf("Connect: %s\n", omni_status_str(st));
            if (st == OMNI_OK) {
                printf("Target : %s\n  DPIDR=0x%08X  AP_IDR=0x%08X  CPUID=0x%08X  DEVID=0x%08X  Flash=%uKB  RAM=%uKB\n",
                       tgt.name, tgt.dpidr, tgt.ap_idr, tgt.cpuid, tgt.dev_id, tgt.flash_kb, tgt.ram_kb);
            } else {
                ret = 2;
            }
            omni_sjtag_info_t info;
            if (omni_sjtag_get_info(&sj, &info) == OMNI_OK) print_info(&info);
        } else if (strcmp(cmd, "jtag-scan") == 0) {
            uint32_t ids[OMNI_SJTAG_MAX_TAPS] = {0};
            size_t n = 0;
            st = omni_sjtag_jtag_scan(&sj, true, ids, OMNI_SJTAG_MAX_TAPS, &n);
            printf("JTAG scan: %s (taps=%zu)\n", omni_status_str(st), n);
            for (size_t k = 0; k < n; k++) {
                omni_jtag_idcode_t dec;
                omni_jtag_decode_idcode(ids[k], &dec);
                printf("  TAP[%zu]: 0x%08X (%s, part=0x%04X, rev=%u)\n",
                       k, ids[k], omni_jtag_vendor_name(dec.manufacturer_id), dec.part_number, dec.version);
            }
            omni_sjtag_info_t info;
            if (omni_sjtag_get_info(&sj, &info) == OMNI_OK) print_info(&info);
        } else if (strcmp(cmd, "halt") == 0) {
            st = omni_sjtag_connect(&sj, false, NULL);
            if (st == OMNI_OK) st = omni_sjtag_cpu_halt(&sj);
            printf("Halt: %s\n", omni_status_str(st));
            omni_sjtag_regs_t r;
            if (st == OMNI_OK && omni_sjtag_regs_read(&sj, &r) == OMNI_OK) print_regs(&r);
        } else if (strcmp(cmd, "run") == 0) {
            st = omni_sjtag_connect(&sj, false, NULL);
            if (st == OMNI_OK) st = omni_sjtag_cpu_detach(&sj);
            printf("Run (detached): %s\n", omni_status_str(st));
        } else if (strcmp(cmd, "regs") == 0) {
            st = omni_sjtag_connect(&sj, false, NULL);
            omni_sjtag_regs_t r;
            if (st == OMNI_OK) st = omni_sjtag_regs_read(&sj, &r);
            if (st == OMNI_OK) print_regs(&r);
            else if (st == OMNI_ERR_BUSY) { printf("Target CPU is running (halt first to read core registers).\n"); ret = 2; }
            else { printf("Regs error: %s\n", omni_status_str(st)); ret = 2; }
        } else if (strcmp(cmd, "step") == 0) {
            uint32_t steps = (cmd_idx + 1 < argc) ? (uint32_t)strtoul(argv[cmd_idx + 1], NULL, 0) : 1U;
            st = omni_sjtag_connect(&sj, false, NULL);
            omni_sjtag_regs_t r;
            if (st == OMNI_OK) st = omni_sjtag_cpu_step(&sj, steps, &r);
            printf("Step %u: %s\n", steps, omni_status_str(st));
            if (st == OMNI_OK) print_regs(&r);
            else ret = 2;
        } else if (strcmp(cmd, "reset") == 0) {
            bool halt = (cmd_idx + 1 < argc && sj_strcasecmp(argv[cmd_idx + 1], "halt") == 0);
            st = omni_sjtag_connect(&sj, false, NULL);
            if (st == OMNI_OK) st = omni_sjtag_cpu_reset(&sj, halt, false);
            printf("Reset (%s): %s\n", halt ? "halt" : "run", omni_status_str(st));
            omni_sjtag_regs_t r;
            if (st == OMNI_OK && halt && omni_sjtag_regs_read(&sj, &r) == OMNI_OK) print_regs(&r);
        } else if (strcmp(cmd, "read") == 0 && cmd_idx + 2 < argc) {
            uint32_t addr = (uint32_t)strtoul(argv[cmd_idx + 1], NULL, 0);
            size_t   len  = (size_t)strtoul(argv[cmd_idx + 2], NULL, 0);
            if (len > 4096) len = 4096;
            uint8_t *rb = (uint8_t *)calloc(1, len);
            st = omni_sjtag_connect(&sj, false, NULL);
            if (st == OMNI_OK) st = omni_sjtag_mem_read(&sj, addr, rb, len);
            if (st == OMNI_OK) {
                for (size_t off = 0; off < len; off += 16) {
                    printf("0x%08X:", addr + (uint32_t)off);
                    for (size_t j = 0; j < 16 && off + j < len; j++) printf(" %02X", rb[off + j]);
                    printf("\n");
                }
            } else { printf("Read error: %s\n", omni_status_str(st)); ret = 2; }
            free(rb);
        } else if (strcmp(cmd, "flash") == 0 && cmd_idx + 1 < argc) {
            const char *file = argv[cmd_idx + 1];
            uint32_t base = (cmd_idx + 2 < argc) ? (uint32_t)strtoul(argv[cmd_idx + 2], NULL, 0) : 0x08000000UL;
            omni_sjtag_target_t tgt;
            st = omni_sjtag_connect(&sj, false, &tgt);
            if (st == OMNI_OK) {
                printf("Flashing '%s' -> %s @ 0x%08X ...\n", file, tgt.name, base);
                st = omni_sjtag_flash_program_file(&sj, file, base, true, true, cli_prog_cb, NULL);
            }
            printf("Flash result: %s\n", omni_status_str(st));
            omni_sjtag_info_t info;
            if (omni_sjtag_get_info(&sj, &info) == OMNI_OK) print_info(&info);
            if (st != OMNI_OK) ret = 2;
        } else {
            usage(argv[0]);
            ret = 1;
        }
    }

    omni_sjtag_close(&sj);
    omni_disconnect(dev);
#if defined(_WIN32) || defined(WIN32)
    WSACleanup();
#endif
    return ret;
}
