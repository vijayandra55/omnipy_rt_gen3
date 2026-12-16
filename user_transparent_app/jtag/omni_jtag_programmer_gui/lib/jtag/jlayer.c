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
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "jlayer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32) || defined(WIN32)
  #include <winsock2.h>
  #include <ws2tcpip.h>
  #ifdef _MSC_VER
    #pragma comment(lib, "ws2_32.lib")
  #endif
  typedef SOCKET jl_sock_t;
  #define JL_INV_SOCK INVALID_SOCKET
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  #include <unistd.h>
  #include <errno.h>
  #include <poll.h>
  #include <sys/types.h>
  #include <sys/socket.h>
  #include <netinet/in.h>
  #include <netinet/tcp.h>
  #include <arpa/inet.h>
  #include <netdb.h>
  typedef int jl_sock_t;
  #define JL_INV_SOCK (-1)
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#define JL_FLAG_RESPONSE 0x01U
#define JL_FLAG_EVENT    0x02U
#define JL_FLAG_ERROR    0x04U

#define JCMD_PING          0x0001U
#define JCMD_INFO          0x0002U
#define JCMD_JTAG_SCAN     0x0003U
#define JCMD_FLASH_ERASE   0x0010U
#define JCMD_FLASH_WRITE   0x0011U
#define JCMD_FLASH_VERIFY  0x0012U
#define JCMD_FLASH_READ    0x0013U
#define JCMD_FLASH_RESTORE 0x0014U
#define JCMD_CPU_HALT      0x0020U
#define JCMD_CPU_RUN       0x0021U
#define JCMD_CPU_RESET     0x0022U
#define JCMD_CPU_STEP      0x0023U
#define JCMD_CPU_REGS_READ 0x0024U
#define JCMD_BP_SET        0x0030U
#define JCMD_BP_CLEAR      0x0032U
#define JCMD_MEM_READ      0x0040U
#define JCMD_MEM_WRITE     0x0041U

struct omni_jlayer {
    jl_sock_t sock;
    uint16_t  seq;
    uint32_t  timeout_ms;
    char      last_err[256];
};

uint32_t omni_crc32_ieee(const uint8_t *data, size_t len)
{
    if (!data || len == 0) return 0U;
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1UL) ? ((crc >> 1) ^ 0xEDB88320UL) : (crc >> 1);
        }
    }
    return ~crc;
}

static void put_le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static uint16_t get_le16(const uint8_t *p) { return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }
static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool send_all(jl_sock_t s, const uint8_t *buf, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
#if defined(_WIN32) || defined(WIN32)
        int n = send(s, (const char *)(buf + sent), (int)(len - sent), 0);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        ssize_t n = send(s, buf + sent, len - sent, MSG_NOSIGNAL);
#endif
        if (n <= 0) return false;
        sent += (size_t)n;
    }
    return true;
}

static bool recv_exact(jl_sock_t s, uint8_t *buf, size_t len, uint32_t timeout_ms)
{
    size_t got = 0;
    while (got < len) {
#if defined(_WIN32) || defined(WIN32)
        fd_set rfds; FD_ZERO(&rfds); FD_SET(s, &rfds);
        struct timeval tv = { (long)(timeout_ms / 1000U), (long)((timeout_ms % 1000U) * 1000U) };
        if (select(0, &rfds, NULL, NULL, &tv) <= 0) return false;
        int n = recv(s, (char *)(buf + got), (int)(len - got), 0);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        struct pollfd pfd = { s, POLLIN, 0 };
        int pr = poll(&pfd, 1, (int)timeout_ms);
        if (pr <= 0) return false;
        ssize_t n = recv(s, buf + got, len - got, 0);
#endif
        if (n <= 0) return false;
        got += (size_t)n;
    }
    return true;
}

static omni_status_t jl_transact(omni_jlayer_t *jl, uint16_t cmd,
                                 const uint8_t *req_payload, uint32_t req_len,
                                 uint8_t **out_payload, uint32_t *out_len)
{
    if (!jl || jl->sock == JL_INV_SOCK) return OMNI_ERR_NOT_CONNECTED;
    if (out_payload) *out_payload = NULL;
    if (out_len) *out_len = 0;

    uint16_t seq = ++jl->seq;
    if (seq == 0) seq = ++jl->seq;

    uint8_t hdr[16];
    hdr[0] = 'J'; hdr[1] = 'L';
    hdr[2] = 1U;  hdr[3] = 0U;
    put_le16(hdr + 4, cmd);
    put_le16(hdr + 6, seq);
    put_le32(hdr + 8, req_len);
    put_le32(hdr + 12, req_len ? omni_crc32_ieee(req_payload, req_len) : 0U);

    if (!send_all(jl->sock, hdr, 16) || (req_len > 0 && !send_all(jl->sock, req_payload, req_len))) {
        snprintf(jl->last_err, sizeof(jl->last_err), "JLayer TCP send failed");
        return OMNI_ERR_IO;
    }

    for (;;) {
        uint8_t rhdr[16];
        if (!recv_exact(jl->sock, rhdr, 16, jl->timeout_ms)) {
            snprintf(jl->last_err, sizeof(jl->last_err), "JLayer response timeout");
            return OMNI_ERR_TIMEOUT;
        }
        if (rhdr[0] != 'J' || rhdr[1] != 'L') {
            snprintf(jl->last_err, sizeof(jl->last_err), "JLayer invalid magic");
            return OMNI_ERR_PROTOCOL;
        }
        uint8_t  rflags = rhdr[3];
        uint16_t rseq   = get_le16(rhdr + 6);
        uint32_t rlen   = get_le32(rhdr + 8);
        uint32_t rcrc   = get_le32(rhdr + 12);

        if (rlen > 4U * 1024U * 1024U) return OMNI_ERR_PROTOCOL;
        uint8_t *rpay = NULL;
        if (rlen > 0) {
            rpay = (uint8_t *)malloc(rlen + 1U);
            if (!rpay) return OMNI_ERR_IO;
            if (!recv_exact(jl->sock, rpay, rlen, jl->timeout_ms)) {
                free(rpay);
                return OMNI_ERR_TIMEOUT;
            }
            rpay[rlen] = '\0';
            if (omni_crc32_ieee(rpay, rlen) != rcrc) {
                free(rpay);
                snprintf(jl->last_err, sizeof(jl->last_err), "JLayer response CRC32 mismatch");
                return OMNI_ERR_PROTOCOL;
            }
        }

        /* Skip async server events while waiting for our synchronous response */
        if (rflags & JL_FLAG_EVENT) {
            free(rpay);
            continue;
        }

        if (rseq != seq) {
            free(rpay);
            continue;
        }

        if (rflags & JL_FLAG_ERROR) {
            snprintf(jl->last_err, sizeof(jl->last_err), "%s",
                     (rpay && rlen > 0) ? (const char *)rpay : "JLayer remote error");
            free(rpay);
            return OMNI_ERR_HW;
        }

        if (out_payload) *out_payload = rpay;
        else free(rpay);
        if (out_len) *out_len = rlen;
        return OMNI_OK;
    }
}

omni_jlayer_t *omni_jlayer_connect(const char *host, uint16_t port, uint32_t timeout_ms)
{
    if (!host || !host[0]) return NULL;
    if (port == 0) port = OMNI_JLAYER_DEFAULT_PORT;

#if defined(_WIN32) || defined(WIN32)
    static bool wsa = false;
    if (!wsa) { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); wsa = true; }
#endif

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char port_s[16];
    snprintf(port_s, sizeof(port_s), "%u", (unsigned)port);
    if (getaddrinfo(host, port_s, &hints, &res) != 0 || !res) return NULL;

    jl_sock_t s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == JL_INV_SOCK) { freeaddrinfo(res); return NULL; }
#if defined(_WIN32) || defined(WIN32)
    if (connect(s, res->ai_addr, (int)res->ai_addrlen) != 0) {
        closesocket(s);
        freeaddrinfo(res);
        return NULL;
    }
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
    if (connect(s, res->ai_addr, res->ai_addrlen) != 0) {
        close(s);
        freeaddrinfo(res);
        return NULL;
    }
#endif
    freeaddrinfo(res);

    int one = 1;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));

    omni_jlayer_t *jl = (omni_jlayer_t *)calloc(1, sizeof(omni_jlayer_t));
    if (!jl) {
#if defined(_WIN32) || defined(WIN32)
        closesocket(s);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        close(s);
#endif
        return NULL;
    }
    jl->sock       = s;
    jl->timeout_ms = timeout_ms ? timeout_ms : 10000U;
    return jl;
}

void omni_jlayer_disconnect(omni_jlayer_t *jl)
{
    if (!jl) return;
    if (jl->sock != JL_INV_SOCK) {
#if defined(_WIN32) || defined(WIN32)
        closesocket(jl->sock);
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
        close(jl->sock);
#endif
        jl->sock = JL_INV_SOCK;
    }
    free(jl);
}

const char *omni_jlayer_last_error(const omni_jlayer_t *jl)
{
    return jl ? jl->last_err : "NULL jlayer handle";
}

static omni_status_t jl_text_cmd(omni_jlayer_t *jl, uint16_t cmd, char *out_reply, size_t cap)
{
    uint8_t *pay = NULL;
    uint32_t len = 0;
    omni_status_t st = jl_transact(jl, cmd, NULL, 0, &pay, &len);
    if (st == OMNI_OK && out_reply && cap > 0) {
        snprintf(out_reply, cap, "%s", pay ? (const char *)pay : "");
    }
    free(pay);
    return st;
}

static void unpack_regs(const uint8_t *pay, omni_jlayer_regs_t *out)
{
    for (int i = 0; i < 16; i++) out->r[i] = get_le32(pay + (size_t)i * 4U);
    out->xpsr        = get_le32(pay + 64);
    out->msp         = get_le32(pay + 68);
    out->psp         = get_le32(pay + 72);
    out->primask     = get_le32(pay + 76);
    out->control     = get_le32(pay + 80);
    out->insn        = get_le32(pay + 84);
    out->halted      = get_le32(pay + 88);
    out->stop_reason = get_le32(pay + 92);
}

omni_status_t omni_jlayer_ping(omni_jlayer_t *jl, char *out_reply, size_t cap)
{
    return jl_text_cmd(jl, JCMD_PING, out_reply, cap);
}

omni_status_t omni_jlayer_info(omni_jlayer_t *jl, char *out_reply, size_t cap)
{
    return jl_text_cmd(jl, JCMD_INFO, out_reply, cap);
}

omni_status_t omni_jlayer_scan(omni_jlayer_t *jl, char *out_reply, size_t cap)
{
    return jl_text_cmd(jl, JCMD_JTAG_SCAN, out_reply, cap);
}

omni_status_t omni_jlayer_flash_erase_all(omni_jlayer_t *jl)
{
    uint8_t req[9] = { 0 };
    return jl_transact(jl, JCMD_FLASH_ERASE, req, sizeof(req), NULL, NULL);
}

omni_status_t omni_jlayer_flash_erase_range(omni_jlayer_t *jl, uint32_t addr, uint32_t len)
{
    uint8_t req[9];
    req[0] = 2U; /* range erase */
    put_le32(req + 1, addr);
    put_le32(req + 5, len);
    return jl_transact(jl, JCMD_FLASH_ERASE, req, sizeof(req), NULL, NULL);
}

omni_status_t omni_jlayer_flash_write(omni_jlayer_t *jl, uint32_t addr, const uint8_t *data, size_t len)
{
    if (!jl || (!data && len > 0)) return OMNI_ERR_INVALID_ARG;
    const size_t chunk_max = 16384U;
    uint8_t *pkt = (uint8_t *)malloc(4U + chunk_max);
    if (!pkt) return OMNI_ERR_IO;

    size_t off = 0;
    while (off < len) {
        size_t chunk = (len - off > chunk_max) ? chunk_max : (len - off);
        put_le32(pkt, addr + (uint32_t)off);
        memcpy(pkt + 4, data + off, chunk);
        omni_status_t st = jl_transact(jl, JCMD_FLASH_WRITE, pkt, (uint32_t)(4U + chunk), NULL, NULL);
        if (st != OMNI_OK) { free(pkt); return st; }
        off += chunk;
    }
    free(pkt);
    return OMNI_OK;
}

omni_status_t omni_jlayer_flash_verify(omni_jlayer_t *jl, uint32_t addr, uint32_t len, uint32_t *out_crc32)
{
    if (!jl || !out_crc32) return OMNI_ERR_INVALID_ARG;
    uint8_t req[8];
    put_le32(req, addr);
    put_le32(req + 4, len);
    uint8_t *pay = NULL; uint32_t rlen = 0;
    omni_status_t st = jl_transact(jl, JCMD_FLASH_VERIFY, req, sizeof(req), &pay, &rlen);
    if (st == OMNI_OK) {
        if (!pay || rlen < 4U) { free(pay); return OMNI_ERR_PROTOCOL; }
        *out_crc32 = get_le32(pay);
    }
    free(pay);
    return st;
}

omni_status_t omni_jlayer_flash_read(omni_jlayer_t *jl, uint32_t addr, uint8_t *buf, uint32_t len)
{
    if (!jl || (!buf && len > 0)) return OMNI_ERR_INVALID_ARG;
    uint8_t req[8];
    put_le32(req, addr);
    put_le32(req + 4, len);
    uint8_t *pay = NULL; uint32_t rlen = 0;
    omni_status_t st = jl_transact(jl, JCMD_FLASH_READ, req, sizeof(req), &pay, &rlen);
    if (st == OMNI_OK) {
        if (rlen < len) { free(pay); return OMNI_ERR_PROTOCOL; }
        if (len > 0) memcpy(buf, pay, len);
    }
    free(pay);
    return st;
}

omni_status_t omni_jlayer_flash_restore(omni_jlayer_t *jl)
{
    return jl_transact(jl, JCMD_FLASH_RESTORE, NULL, 0, NULL, NULL);
}

omni_status_t omni_jlayer_cpu_halt(omni_jlayer_t *jl, omni_jlayer_regs_t *out_regs)
{
    uint8_t *pay = NULL; uint32_t rlen = 0;
    omni_status_t st = jl_transact(jl, JCMD_CPU_HALT, NULL, 0, &pay, &rlen);
    if (st == OMNI_OK && out_regs && pay && rlen >= 96U) unpack_regs(pay, out_regs);
    free(pay);
    return st;
}

omni_status_t omni_jlayer_cpu_run(omni_jlayer_t *jl)
{
    return jl_transact(jl, JCMD_CPU_RUN, NULL, 0, NULL, NULL);
}

omni_status_t omni_jlayer_cpu_reset(omni_jlayer_t *jl, bool halt_after, omni_jlayer_regs_t *out_regs)
{
    uint8_t req = halt_after ? 1U : 0U;
    uint8_t *pay = NULL; uint32_t rlen = 0;
    omni_status_t st = jl_transact(jl, JCMD_CPU_RESET, &req, 1U, &pay, &rlen);
    if (st == OMNI_OK && halt_after && out_regs && pay && rlen >= 96U) unpack_regs(pay, out_regs);
    free(pay);
    return st;
}

omni_status_t omni_jlayer_cpu_step(omni_jlayer_t *jl, uint32_t count, omni_jlayer_regs_t *out_regs)
{
    uint8_t req[4];
    put_le32(req, count ? count : 1U);
    uint8_t *pay = NULL; uint32_t rlen = 0;
    omni_status_t st = jl_transact(jl, JCMD_CPU_STEP, req, sizeof(req), &pay, &rlen);
    if (st == OMNI_OK && out_regs && pay && rlen >= 96U) unpack_regs(pay, out_regs);
    free(pay);
    return st;
}

omni_status_t omni_jlayer_cpu_regs(omni_jlayer_t *jl, omni_jlayer_regs_t *out_regs)
{
    if (!out_regs) return OMNI_ERR_INVALID_ARG;
    uint8_t *pay = NULL; uint32_t rlen = 0;
    omni_status_t st = jl_transact(jl, JCMD_CPU_REGS_READ, NULL, 0, &pay, &rlen);
    if (st == OMNI_OK) {
        if (!pay || rlen < 96U) { free(pay); return OMNI_ERR_PROTOCOL; }
        unpack_regs(pay, out_regs);
    }
    free(pay);
    return st;
}

omni_status_t omni_jlayer_bp_set(omni_jlayer_t *jl, uint32_t addr)
{
    uint8_t req[4];
    put_le32(req, addr);
    return jl_transact(jl, JCMD_BP_SET, req, sizeof(req), NULL, NULL);
}

omni_status_t omni_jlayer_bp_clear(omni_jlayer_t *jl)
{
    return jl_transact(jl, JCMD_BP_CLEAR, NULL, 0, NULL, NULL);
}

omni_status_t omni_jlayer_mem_read(omni_jlayer_t *jl, uint32_t addr, uint8_t *buf, uint32_t len)
{
    if (!jl || (!buf && len > 0)) return OMNI_ERR_INVALID_ARG;
    uint8_t req[8];
    put_le32(req, addr);
    put_le32(req + 4, len);
    uint8_t *pay = NULL; uint32_t rlen = 0;
    omni_status_t st = jl_transact(jl, JCMD_MEM_READ, req, sizeof(req), &pay, &rlen);
    if (st == OMNI_OK) {
        if (rlen < len) { free(pay); return OMNI_ERR_PROTOCOL; }
        if (len > 0) memcpy(buf, pay, len);
    }
    free(pay);
    return st;
}

omni_status_t omni_jlayer_mem_write(omni_jlayer_t *jl, uint32_t addr, const uint8_t *data, uint32_t len)
{
    if (!jl || (!data && len > 0)) return OMNI_ERR_INVALID_ARG;
    uint8_t *req = (uint8_t *)malloc(4U + len);
    if (!req) return OMNI_ERR_IO;
    put_le32(req, addr);
    if (len > 0) memcpy(req + 4, data, len);
    omni_status_t st = jl_transact(jl, JCMD_MEM_WRITE, req, 4U + len, NULL, NULL);
    free(req);
    return st;
}
