#include "custom_app_hooks.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * 1. CUSTOMIZABLE QUICK-COMMAND MACRO PRESETS
 *    Edit, add, or replace these buttons for your own UART / RS485 device!
 * ============================================================================ */
static const omni_custom_preset_t s_default_presets[] = {
    {
        "AT Ping",
        "AT",
        false, OMNI_TERM_EOL_CRLF, OMNI_TERM_CRC_NONE,
        "Send standard AT attention command (TTL UART modem / ESP / BLE module)"
    },
    {
        "AT Info (ATI)",
        "ATI",
        false, OMNI_TERM_EOL_CRLF, OMNI_TERM_CRC_NONE,
        "Query device identification string"
    },
    {
        "SCPI *IDN?",
        "*IDN?",
        false, OMNI_TERM_EOL_LF, OMNI_TERM_CRC_NONE,
        "Query IEEE-488.2 / SCPI instrument identity"
    },
    {
        "Hello OmniPy",
        "Hello from OmniPy HyperTerminal!",
        false, OMNI_TERM_EOL_CRLF, OMNI_TERM_CRC_NONE,
        "Send test ASCII line"
    },
    {
        "Modbus FC03 (ID=1 Reg=0 Qty=4)",
        "01 03 00 00 00 04",
        true, OMNI_TERM_EOL_NONE, OMNI_TERM_CRC_MODBUS_LE,
        "RS485 Modbus RTU Read 4 Holding Registers from Slave 1 (CRC-16 auto-appended)"
    },
    {
        "Modbus FC04 (ID=1 Reg=0 Qty=2)",
        "01 04 00 00 00 02",
        true, OMNI_TERM_EOL_NONE, OMNI_TERM_CRC_MODBUS_LE,
        "RS485 Modbus RTU Read 2 Input Registers from Slave 1 (CRC-16 auto-appended)"
    },
    {
        "OSDP osdp_ID (PD=0)",
        "53 00 09 00 05 61 00",
        true, OMNI_TERM_EOL_NONE, OMNI_TERM_CRC_OSDP_LE,
        "RS485 SIA OSDP v2 osdp_ID request to PD address 0 (CRC-16 auto-appended)"
    },
    {
        "Custom Binary Frame",
        "AA 04 01 02 03 04",
        true, OMNI_TERM_EOL_NONE, OMNI_TERM_CRC_XOR8,
        "Example custom packet (0xAA header + len + payload + auto XOR8 checksum)"
    }
};

const omni_custom_preset_t *omni_custom_default_presets(size_t *out_count)
{
    if (out_count) {
        *out_count = sizeof(s_default_presets) / sizeof(s_default_presets[0]);
    }
    return s_default_presets;
}

void omni_custom_ctx_init(omni_custom_ctx_t *ctx, omni_custom_decoder_id_t mode)
{
    if (!ctx) return;
    memset(ctx, 0, sizeof(*ctx));
    ctx->mode = mode;
}

void omni_custom_ctx_reset(omni_custom_ctx_t *ctx)
{
    if (!ctx) return;
    ctx->len = 0U;
    ctx->frames_decoded = 0U;
}

/* ============================================================================
 * 2. BUILT-IN DECODER A: Line-Oriented ASCII / AT / SCPI / NMEA-0183
 * ============================================================================ */
static bool decode_line_ascii(omni_custom_ctx_t *ctx,
                              const uint8_t *rx, size_t rx_len,
                              char *out, size_t out_cap)
{
    size_t written = 0U;
    out[0] = '\0';

    for (size_t i = 0; i < rx_len; i++) {
        uint8_t c = rx[i];
        if (c == '\r') continue;
        if (c == '\n') {
            if (ctx->len == 0U) continue;
            ctx->buf[ctx->len] = '\0';
            const char *line = (const char *)ctx->buf;
            ctx->frames_decoded++;

            /* Check if line looks like an NMEA-0183 sentence ($...*HH) */
            const char *star = (line[0] == '$') ? strchr(line, '*') : NULL;
            if (star && star[1] && star[2]) {
                uint8_t calc = omni_term_checksum_xor((const uint8_t *)(line + 1),
                                                      (size_t)(star - (line + 1)));
                unsigned got = (unsigned)strtoul(star + 1, NULL, 16);
                int n = snprintf(out + written, out_cap - written,
                                 "[NMEA #%u | CS=%s (0x%02X)] %s\n",
                                 ctx->frames_decoded,
                                 (got == (unsigned)calc) ? "OK" : "BAD",
                                 (unsigned)calc, line);
                if (n > 0 && written + (size_t)n < out_cap) written += (size_t)n;
            } else {
                int n = snprintf(out + written, out_cap - written,
                                 "[LINE #%u | %zu B] %s\n",
                                 ctx->frames_decoded, ctx->len, line);
                if (n > 0 && written + (size_t)n < out_cap) written += (size_t)n;
            }
            ctx->len = 0U;
        } else if (ctx->len + 1U < sizeof(ctx->buf)) {
            ctx->buf[ctx->len++] = (c >= 32U && c <= 126U) ? c : (uint8_t)'.';
        } else {
            ctx->len = 0U;
        }
    }
    return (written > 0U);
}

/* ============================================================================
 * 3. BUILT-IN DECODER B: Modbus RTU Reply Frame Validator & Register Decoder
 * ============================================================================ */
static bool decode_modbus_rtu(omni_custom_ctx_t *ctx,
                              const uint8_t *rx, size_t rx_len,
                              char *out, size_t out_cap)
{
    if (rx_len < 5U) return false;
    uint16_t got_crc = (uint16_t)((uint16_t)rx[rx_len - 2U] | ((uint16_t)rx[rx_len - 1U] << 8));
    uint16_t exp_crc = omni_term_crc16_modbus(rx, rx_len - 2U);
    if (got_crc != exp_crc) {
        snprintf(out, out_cap,
                 "[MODBUS] %zu B received — CRC mismatch (got 0x%04X, expected 0x%04X)\n",
                 rx_len, (unsigned)got_crc, (unsigned)exp_crc);
        return true;
    }

    ctx->frames_decoded++;
    uint8_t slave = rx[0];
    uint8_t fc    = rx[1];

    if ((fc & 0x80U) != 0U) {
        snprintf(out, out_cap,
                 "[MODBUS #%u | CRC OK] Slave=%u EXCEPTION FC=0x%02X Code=0x%02X\n",
                 ctx->frames_decoded, (unsigned)slave, (unsigned)(fc & 0x7FU), (unsigned)rx[2]);
        return true;
    }

    if ((fc == 0x03U || fc == 0x04U) && rx_len >= (size_t)(5U + rx[2])) {
        uint8_t bcnt = rx[2];
        size_t pos = 0U;
        int n = snprintf(out + pos, out_cap - pos,
                         "[MODBUS #%u | CRC OK] Slave=%u FC=0x%02X (%u regs):",
                         ctx->frames_decoded, (unsigned)slave, (unsigned)fc, (unsigned)(bcnt / 2U));
        if (n > 0) pos += (size_t)n;
        for (uint8_t i = 0; i < (uint8_t)(bcnt / 2U) && pos + 24U < out_cap; i++) {
            uint16_t val = (uint16_t)(((uint16_t)rx[3U + 2U * i] << 8) | rx[4U + 2U * i]);
            n = snprintf(out + pos, out_cap - pos, " R%u=%u(0x%04X)",
                         (unsigned)i, (unsigned)val, (unsigned)val);
            if (n > 0) pos += (size_t)n;
        }
        if (pos + 2U < out_cap) { out[pos++] = '\n'; out[pos] = '\0'; }
        return true;
    }

    snprintf(out, out_cap,
             "[MODBUS #%u | CRC OK] Slave=%u FC=0x%02X (%zu bytes)\n",
             ctx->frames_decoded, (unsigned)slave, (unsigned)fc, rx_len);
    return true;
}

/* ============================================================================
 * 4. USER CUSTOM PROTOCOL TEMPLATE — EDIT THIS FUNCTION FOR YOUR OWN APP!
 *
 *    Example implemented below:
 *      - Binary packet: [0xAA] [LEN] [PAYLOAD...] [XOR8]
 *      - Or ASCII key=value lines like "TEMP=24.5,HUM=52"
 *    Replace with your own sensor / PLC / proprietary protocol parser!
 * ============================================================================ */
static bool decode_user_custom(omni_custom_ctx_t *ctx,
                               omni_term_port_t port,
                               const uint8_t *rx, size_t rx_len,
                               char *out, size_t out_cap)
{
    /* Example 1: Binary framed packet starting with 0xAA: [0xAA][LEN][DATA...][XOR] */
    if (rx_len >= 3U && rx[0] == 0xAAU) {
        uint8_t pay_len = rx[1];
        if (rx_len >= (size_t)(3U + pay_len)) {
            uint8_t calc_xor = omni_term_checksum_xor(rx, (size_t)(2U + pay_len));
            uint8_t got_xor  = rx[2U + pay_len];
            ctx->frames_decoded++;
            snprintf(out, out_cap,
                     "[CUSTOM BIN #%u | %s] Header=0xAA Len=%u XOR=%s (0x%02X)\n",
                     ctx->frames_decoded, omni_term_port_name(port),
                     (unsigned)pay_len,
                     (calc_xor == got_xor) ? "OK" : "BAD",
                     (unsigned)got_xor);
            return true;
        }
    }

    /* Example 2: Fallback to ASCII key=value / text line extraction */
    return decode_line_ascii(ctx, rx, rx_len, out, out_cap);
}

bool omni_custom_on_rx(omni_custom_ctx_t *ctx,
                       omni_term_port_t port,
                       const uint8_t *rx, size_t rx_len,
                       char *decoded_out, size_t decoded_cap)
{
    if (!ctx || !rx || rx_len == 0U || !decoded_out || decoded_cap == 0U) {
        return false;
    }
    decoded_out[0] = '\0';

    switch (ctx->mode) {
    case OMNI_DECODER_LINE_ASCII:
        return decode_line_ascii(ctx, rx, rx_len, decoded_out, decoded_cap);
    case OMNI_DECODER_MODBUS_RTU:
        return decode_modbus_rtu(ctx, rx, rx_len, decoded_out, decoded_cap);
    case OMNI_DECODER_USER_CUSTOM:
        return decode_user_custom(ctx, port, rx, rx_len, decoded_out, decoded_cap);
    case OMNI_DECODER_NONE:
    default:
        return false;
    }
}
