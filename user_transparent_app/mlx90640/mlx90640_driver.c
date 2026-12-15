#include "mlx90640_driver.h"
#include <math.h>
#include <string.h>

#define MLX_SCALEALPHA 0.000001f

static omni_status_t mlx_i2c_wr(mlx90640_ctx_t *ctx, const uint8_t *tx, size_t tx_len)
{
    return (ctx->i2c_bus == 2U)
           ? omni_i2c2_write(ctx->dev, ctx->i2c_addr, tx, tx_len)
           : omni_i2c1_write(ctx->dev, ctx->i2c_addr, tx, tx_len);
}

static omni_status_t mlx_i2c_wrrd(mlx90640_ctx_t *ctx, const uint8_t *tx, size_t tx_len,
                                  uint8_t *rx, size_t rx_len)
{
    return (ctx->i2c_bus == 2U)
           ? omni_i2c2_write_read(ctx->dev, ctx->i2c_addr, tx, tx_len, rx, rx_len)
           : omni_i2c1_write_read(ctx->dev, ctx->i2c_addr, tx, tx_len, rx, rx_len);
}

static omni_status_t mlx_read_reg(mlx90640_ctx_t *ctx, uint16_t reg, uint16_t *out_val)
{
    return (ctx->i2c_bus == 2U)
           ? omni_i2c2_read_reg16_be(ctx->dev, ctx->i2c_addr, reg, out_val)
           : omni_i2c1_read_reg16_be(ctx->dev, ctx->i2c_addr, reg, out_val);
}

static omni_status_t mlx_write_reg(mlx90640_ctx_t *ctx, uint16_t reg, uint16_t val)
{
    uint8_t buf[4] = {
        (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFFU),
        (uint8_t)(val >> 8), (uint8_t)(val & 0xFFU)
    };
    return mlx_i2c_wr(ctx, buf, 4);
}

static omni_status_t mlx_read_words(mlx90640_ctx_t *ctx, uint16_t start_addr,
                                    uint16_t *out_words, uint16_t total_words)
{
    const uint16_t chunk_words = 64U;
    uint8_t rx[128];
    for (uint16_t w = 0; w < total_words; w += chunk_words) {
        uint16_t n = (total_words - w > chunk_words) ? chunk_words : (uint16_t)(total_words - w);
        uint16_t addr = (uint16_t)(start_addr + w);
        uint8_t tx[2] = { (uint8_t)(addr >> 8), (uint8_t)(addr & 0xFFU) };
        omni_status_t st = mlx_i2c_wrrd(ctx, tx, 2, rx, (size_t)n * 2U);
        if (st != OMNI_OK) {
            st = mlx_i2c_wrrd(ctx, tx, 2, rx, (size_t)n * 2U); /* single retry */
        }
        if (st != OMNI_OK) return st;
        for (uint16_t j = 0; j < n; j++) {
            out_words[w + j] = (uint16_t)(((uint16_t)rx[2U * j] << 8) | rx[2U * j + 1U]);
        }
    }
    return OMNI_OK;
}

/* ============================================================================
 * Melexis MLX90640 Official Calibration Parameter Extraction
 * ============================================================================ */

static void extract_params(const uint16_t *ee, mlx90640_params_t *p)
{
    memset(p, 0, sizeof(*p));

    /* VDD */
    int16_t kVdd = (int16_t)((ee[51] & 0xFF00U) >> 8);
    if (kVdd > 127) kVdd -= 256;
    p->kVdd  = (int16_t)(kVdd * 32);
    int16_t vdd25 = (int16_t)(ee[51] & 0x00FFU);
    p->vdd25 = (int16_t)(((vdd25 - 256) << 5) - 8192);

    /* PTAT */
    float KvPTAT = (float)((ee[50] & 0xFC00U) >> 10);
    if (KvPTAT > 31.0f) KvPTAT -= 64.0f;
    p->KvPTAT = KvPTAT / 4096.0f;

    float KtPTAT = (float)(ee[50] & 0x03FFU);
    if (KtPTAT > 511.0f) KtPTAT -= 1024.0f;
    p->KtPTAT    = KtPTAT / 8.0f;
    p->vPTAT25   = ee[49];
    p->alphaPTAT = (float)(ee[16] & 0xF000U) / 16384.0f + 8.0f;

    /* Gain */
    int32_t g = (int32_t)ee[48];
    if (g > 32767) g -= 65536;
    p->gainEE = (int16_t)g;

    /* TGC & KsTa */
    float tgc = (float)(ee[60] & 0x00FFU);
    if (tgc > 127.0f) tgc -= 256.0f;
    p->tgc = tgc / 32.0f;

    float ksta = (float)((ee[60] & 0xFF00U) >> 8);
    if (ksta > 127.0f) ksta -= 256.0f;
    p->KsTa = ksta / 8192.0f;

    /* Resolution */
    uint8_t resEE = (uint8_t)((ee[56] & 0x3000U) >> 12);
    if (resEE == 3U && ee[56] == 0xFFFFU) resEE = 2U;
    p->resolutionEE = resEE;

    /* KsTo & corner temps */
    int16_t step = (int16_t)(((ee[63] & 0x3000U) >> 12) * 10U);
    p->ct[0] = -40;
    p->ct[1] = 0;
    p->ct[2] = (int16_t)(((ee[63] & 0x00F0U) >> 4) * (uint16_t)step);
    p->ct[3] = (int16_t)(p->ct[2] + (int16_t)(((ee[63] & 0x0F00U) >> 8) * (uint16_t)step));
    p->ct[4] = 400;

    float ksto_scale = (float)(1UL << ((ee[63] & 0x000FU) + 8U));
    float raw_ksto[4] = {
        (float)(ee[61] & 0x00FFU), (float)((ee[61] & 0xFF00U) >> 8),
        (float)(ee[62] & 0x00FFU), (float)((ee[62] & 0xFF00U) >> 8)
    };
    for (int i = 0; i < 4; i++) {
        if (raw_ksto[i] > 127.0f) raw_ksto[i] -= 256.0f;
        p->ksTo[i] = raw_ksto[i] / ksto_scale;
    }
    p->ksTo[4] = -0.0002f;

    /* Compensation pixel (CP) */
    uint8_t cpAlphaScale = (uint8_t)(((ee[32] & 0xF000U) >> 12) + 27U);
    int16_t off0 = (int16_t)(ee[58] & 0x03FFU);
    if (off0 > 511) off0 -= 1024;
    int16_t off1 = (int16_t)((ee[58] & 0xFC00U) >> 10);
    if (off1 > 31) off1 -= 64;
    p->cpOffset[0] = off0;
    p->cpOffset[1] = (int16_t)(off0 + off1);

    float a0 = (float)(ee[57] & 0x03FFU);
    if (a0 > 511.0f) a0 -= 1024.0f;
    a0 /= powf(2.0f, (float)cpAlphaScale);
    float a1 = (float)((ee[57] & 0xFC00U) >> 10);
    if (a1 > 31.0f) a1 -= 64.0f;
    a1 = (1.0f + a1 / 128.0f) * a0;
    p->cpAlpha[0] = a0;
    p->cpAlpha[1] = a1;

    float cpKta = (float)(ee[59] & 0x00FFU);
    if (cpKta > 127.0f) cpKta -= 256.0f;
    uint8_t ktaScale1 = (uint8_t)(((ee[56] & 0x00F0U) >> 4) + 8U);
    p->cpKta = cpKta / powf(2.0f, (float)ktaScale1);

    float cpKv = (float)((ee[59] & 0xFF00U) >> 8);
    if (cpKv > 127.0f) cpKv -= 256.0f;
    uint8_t kvScale = (uint8_t)((ee[56] & 0x0F00U) >> 8);
    p->cpKv = cpKv / powf(2.0f, (float)kvScale);

    /* Per-pixel Alpha */
    int accRow[24], accCol[32];
    float alphaTemp[MLX90640_PIXELS];
    uint8_t accRemScale = (uint8_t)(ee[32] & 0x000FU);
    uint8_t accColScale = (uint8_t)((ee[32] & 0x00F0U) >> 4);
    uint8_t accRowScale = (uint8_t)((ee[32] & 0x0F00U) >> 8);
    uint8_t alphaScale  = (uint8_t)(((ee[32] & 0xF000U) >> 12) + 30U);
    int alphaRef = (int)ee[33];

    for (int i = 0; i < 6; i++) {
        accRow[i * 4 + 0] = (int)(ee[34 + i] & 0x000FU);
        accRow[i * 4 + 1] = (int)((ee[34 + i] & 0x00F0U) >> 4);
        accRow[i * 4 + 2] = (int)((ee[34 + i] & 0x0F00U) >> 8);
        accRow[i * 4 + 3] = (int)((ee[34 + i] & 0xF000U) >> 12);
    }
    for (int i = 0; i < 24; i++) if (accRow[i] > 7) accRow[i] -= 16;

    for (int i = 0; i < 8; i++) {
        accCol[i * 4 + 0] = (int)(ee[40 + i] & 0x000FU);
        accCol[i * 4 + 1] = (int)((ee[40 + i] & 0x00F0U) >> 4);
        accCol[i * 4 + 2] = (int)((ee[40 + i] & 0x0F00U) >> 8);
        accCol[i * 4 + 3] = (int)((ee[40 + i] & 0xF000U) >> 12);
    }
    for (int i = 0; i < 32; i++) if (accCol[i] > 7) accCol[i] -= 16;

    for (int r = 0; r < 24; r++) {
        for (int c = 0; c < 32; c++) {
            int idx = r * 32 + c;
            float at = (float)((ee[64 + idx] & 0x03F0U) >> 4);
            if (at > 31.0f) at -= 64.0f;
            at *= (float)(1U << accRemScale);
            at = (float)(alphaRef + (accRow[r] << accRowScale) + (accCol[c] << accColScale)) + at;
            at /= powf(2.0f, (float)alphaScale);
            at -= p->tgc * (p->cpAlpha[0] + p->cpAlpha[1]) * 0.5f;
            alphaTemp[idx] = MLX_SCALEALPHA / at;
        }
    }
    float maxA = alphaTemp[0];
    for (int i = 1; i < 768; i++) if (alphaTemp[i] > maxA) maxA = alphaTemp[i];
    alphaScale = 0;
    while (maxA < 32767.4f && alphaScale < 30U) { maxA *= 2.0f; alphaScale++; }
    float aMult = powf(2.0f, (float)alphaScale);
    for (int i = 0; i < 768; i++) p->alpha[i] = (uint16_t)(alphaTemp[i] * aMult + 0.5f);
    p->alphaScale = alphaScale;

    /* Per-pixel Offset */
    int occRow[24], occCol[32];
    uint8_t occRemScale = (uint8_t)(ee[16] & 0x000FU);
    uint8_t occColScale = (uint8_t)((ee[16] & 0x00F0U) >> 4);
    uint8_t occRowScale = (uint8_t)((ee[16] & 0x0F00U) >> 8);
    int offsetRef = (int)ee[17];
    if (offsetRef > 32767) offsetRef -= 65536;

    for (int i = 0; i < 6; i++) {
        occRow[i * 4 + 0] = (int)(ee[18 + i] & 0x000FU);
        occRow[i * 4 + 1] = (int)((ee[18 + i] & 0x00F0U) >> 4);
        occRow[i * 4 + 2] = (int)((ee[18 + i] & 0x0F00U) >> 8);
        occRow[i * 4 + 3] = (int)((ee[18 + i] & 0xF000U) >> 12);
    }
    for (int i = 0; i < 24; i++) if (occRow[i] > 7) occRow[i] -= 16;

    for (int i = 0; i < 8; i++) {
        occCol[i * 4 + 0] = (int)(ee[24 + i] & 0x000FU);
        occCol[i * 4 + 1] = (int)((ee[24 + i] & 0x00F0U) >> 4);
        occCol[i * 4 + 2] = (int)((ee[24 + i] & 0x0F00U) >> 8);
        occCol[i * 4 + 3] = (int)((ee[24 + i] & 0xF000U) >> 12);
    }
    for (int i = 0; i < 32; i++) if (occCol[i] > 7) occCol[i] -= 16;

    for (int r = 0; r < 24; r++) {
        for (int c = 0; c < 32; c++) {
            int idx = r * 32 + c;
            int16_t off = (int16_t)((ee[64 + idx] & 0xFC00U) >> 10);
            if (off > 31) off -= 64;
            off = (int16_t)(off * (1 << occRemScale));
            p->offset[idx] = (int16_t)(offsetRef + (occRow[r] << occRowScale) + (occCol[c] << occColScale) + off);
        }
    }

    /* Kta pixel params */
    int8_t ktaRC[4];
    int v0 = (int)((ee[54] & 0xFF00U) >> 8); if (v0 > 127) v0 -= 256; ktaRC[0] = (int8_t)v0;
    int v2 = (int)(ee[54] & 0x00FFU);        if (v2 > 127) v2 -= 256; ktaRC[2] = (int8_t)v2;
    int v1 = (int)((ee[55] & 0xFF00U) >> 8); if (v1 > 127) v1 -= 256; ktaRC[1] = (int8_t)v1;
    int v3 = (int)(ee[55] & 0x00FFU);        if (v3 > 127) v3 -= 256; ktaRC[3] = (int8_t)v3;
    uint8_t ktaS1 = (uint8_t)(((ee[56] & 0x00F0U) >> 4) + 8U);
    uint8_t ktaS2 = (uint8_t)(ee[56] & 0x000FU);
    float ktaTemp[768];
    float ktaDiv = powf(2.0f, (float)ktaS1);
    for (int idx = 0; idx < 768; idx++) {
        int split = 2 * (idx / 32 - (idx / 64) * 2) + (idx % 2);
        float val = (float)((ee[64 + idx] & 0x000EU) >> 1);
        if (val > 3.0f) val -= 8.0f;
        val = (float)ktaRC[split] + val * (float)(1U << ktaS2);
        ktaTemp[idx] = val / ktaDiv;
    }
    float maxKta = fabsf(ktaTemp[0]);
    for (int i = 1; i < 768; i++) if (fabsf(ktaTemp[i]) > maxKta) maxKta = fabsf(ktaTemp[i]);
    if (maxKta == 0.0f) maxKta = 0.014f;
    ktaS1 = 0;
    while (maxKta < 63.4f && ktaS1 < 30U) { maxKta *= 2.0f; ktaS1++; }
    float ktaMul = powf(2.0f, (float)ktaS1);
    for (int i = 0; i < 768; i++) {
        float tv = ktaTemp[i] * ktaMul;
        p->kta[i] = (int8_t)(tv < 0.0f ? tv - 0.5f : tv + 0.5f);
    }
    p->ktaScale = ktaS1;

    /* Kv pixel params */
    int8_t kvT[4];
    int k0 = (int)((ee[52] & 0xF000U) >> 12); if (k0 > 7) k0 -= 16; kvT[0] = (int8_t)k0;
    int k2 = (int)((ee[52] & 0x0F00U) >> 8);  if (k2 > 7) k2 -= 16; kvT[2] = (int8_t)k2;
    int k1 = (int)((ee[52] & 0x00F0U) >> 4);  if (k1 > 7) k1 -= 16; kvT[1] = (int8_t)k1;
    int k3 = (int)(ee[52] & 0x000FU);         if (k3 > 7) k3 -= 16; kvT[3] = (int8_t)k3;
    float kvDiv = powf(2.0f, (float)kvScale);
    float kvTemp[768];
    for (int idx = 0; idx < 768; idx++) {
        int split = 2 * (idx / 32 - (idx / 64) * 2) + (idx % 2);
        kvTemp[idx] = (float)kvT[split] / kvDiv;
    }
    float maxKv = fabsf(kvTemp[0]);
    for (int i = 1; i < 768; i++) if (fabsf(kvTemp[i]) > maxKv) maxKv = fabsf(kvTemp[i]);
    if (maxKv == 0.0f) maxKv = 0.014f;
    kvScale = 0;
    while (maxKv < 63.4f && kvScale < 30U) { maxKv *= 2.0f; kvScale++; }
    float kvMul = powf(2.0f, (float)kvScale);
    for (int i = 0; i < 768; i++) {
        float tv = kvTemp[i] * kvMul;
        p->kv[i] = (int8_t)(tv < 0.0f ? tv - 0.5f : tv + 0.5f);
    }
    p->kvScale = kvScale;

    /* CILC */
    p->calibrationModeEE = (uint8_t)(((ee[10] & 0x0800U) >> 4) ^ 0x80U);
    float c0 = (float)(ee[53] & 0x003FU);         if (c0 > 31.0f) c0 -= 64.0f; p->ilChessC[0] = c0 / 16.0f;
    float c1 = (float)((ee[53] & 0x07C0U) >> 6);  if (c1 > 15.0f) c1 -= 32.0f; p->ilChessC[1] = c1 / 2.0f;
    float c2 = (float)((ee[53] & 0xF800U) >> 11); if (c2 > 15.0f) c2 -= 32.0f; p->ilChessC[2] = c2 / 8.0f;

    /* Broken / Outlier pixels */
    for (int i = 0; i < 5; i++) { p->brokenPixels[i] = 0xFFFFU; p->outlierPixels[i] = 0xFFFFU; }
    int bc = 0, oc = 0;
    for (int i = 0; i < 768 && bc < 5 && oc < 5; i++) {
        if (ee[64 + i] == 0U)            p->brokenPixels[bc++]  = (uint16_t)i;
        else if (ee[64 + i] & 0x0001U)   p->outlierPixels[oc++] = (uint16_t)i;
    }
}

static float calc_vdd(const uint16_t *frame, const mlx90640_params_t *p)
{
    float vdd = (float)frame[810];
    if (vdd > 32767.0f) vdd -= 65536.0f;
    int resRAM = (frame[832] & 0x0C00U) >> 10;
    float corr = powf(2.0f, (float)p->resolutionEE) / powf(2.0f, (float)resRAM);
    return (corr * vdd - (float)p->vdd25) / (float)p->kVdd + 3.3f;
}

static float calc_ta(const uint16_t *frame, const mlx90640_params_t *p, float vdd)
{
    float ptat = (float)frame[800];
    if (ptat > 32767.0f) ptat -= 65536.0f;
    float ptatArt = (float)frame[768];
    if (ptatArt > 32767.0f) ptatArt -= 65536.0f;
    ptatArt = (ptat / (ptat * p->alphaPTAT + ptatArt)) * 262144.0f;
    float ta = (ptatArt / (1.0f + p->KvPTAT * (vdd - 3.3f)) - (float)p->vPTAT25);
    return ta / p->KtPTAT + 25.0f;
}

static void calc_to(const uint16_t *frame, const mlx90640_params_t *p,
                    float emissivity, float tr, float vdd, float ta, float *result)
{
    uint16_t subPage = frame[833];
    float ta4 = ta + 273.15f; ta4 = ta4 * ta4 * ta4 * ta4;
    float tr4 = tr + 273.15f; tr4 = tr4 * tr4 * tr4 * tr4;
    float taTr = tr4 - (tr4 - ta4) / emissivity;

    float ktaScale   = powf(2.0f, (float)p->ktaScale);
    float kvScale    = powf(2.0f, (float)p->kvScale);
    float alphaScale = powf(2.0f, (float)p->alphaScale);

    float alphaCorrR[4];
    alphaCorrR[0] = 1.0f / (1.0f + p->ksTo[0] * 40.0f);
    alphaCorrR[1] = 1.0f;
    alphaCorrR[2] = 1.0f + p->ksTo[1] * (float)p->ct[2];
    alphaCorrR[3] = alphaCorrR[2] * (1.0f + p->ksTo[2] * (float)(p->ct[3] - p->ct[2]));

    float gain = (float)frame[778];
    if (gain > 32767.0f) gain -= 65536.0f;
    gain = (float)p->gainEE / gain;

    uint8_t mode = (uint8_t)((frame[832] & 0x1000U) >> 5);
    float irCP[2] = { (float)frame[776], (float)frame[808] };
    for (int i = 0; i < 2; i++) {
        if (irCP[i] > 32767.0f) irCP[i] -= 65536.0f;
        irCP[i] *= gain;
    }
    float cpFactor = (1.0f + p->cpKta * (ta - 25.0f)) * (1.0f + p->cpKv * (vdd - 3.3f));
    irCP[0] -= (float)p->cpOffset[0] * cpFactor;
    if (mode == p->calibrationModeEE)
        irCP[1] -= (float)p->cpOffset[1] * cpFactor;
    else
        irCP[1] -= ((float)p->cpOffset[1] + p->ilChessC[0]) * cpFactor;

    for (int px = 0; px < 768; px++) {
        int ilPat = px / 32 - (px / 64) * 2;
        int chPat = ilPat ^ (px & 1);
        int convPat = ((px + 2) / 4 - (px + 3) / 4 + (px + 1) / 4 - px / 4) * (1 - 2 * ilPat);
        int pat = (mode == 0) ? ilPat : chPat;
        if (pat != (int)subPage) continue;

        float ir = (float)frame[px];
        if (ir > 32767.0f) ir -= 65536.0f;
        ir *= gain;

        float kta = (float)p->kta[px] / ktaScale;
        float kv  = (float)p->kv[px]  / kvScale;
        ir -= (float)p->offset[px] * (1.0f + kta * (ta - 25.0f)) * (1.0f + kv * (vdd - 3.3f));
        if (mode != p->calibrationModeEE) {
            ir += p->ilChessC[2] * (float)(2 * ilPat - 1) - p->ilChessC[1] * (float)convPat;
        }
        ir -= p->tgc * irCP[subPage];
        ir /= emissivity;

        float aComp = (MLX_SCALEALPHA * alphaScale / (float)p->alpha[px]) * (1.0f + p->KsTa * (ta - 25.0f));
        float sxArg = aComp * aComp * aComp * (ir + aComp * taTr);
        float Sx = (sxArg > 0.0f) ? (sqrtf(sqrtf(sxArg)) * p->ksTo[1]) : 0.0f;
        float toArg = ir / (aComp * (1.0f - p->ksTo[1] * 273.15f) + Sx) + taTr;
        float To = (toArg > 0.0f) ? (sqrtf(sqrtf(toArg)) - 273.15f) : (ta - 20.0f);

        int range = 0;
        if (To >= (float)p->ct[3])      range = 3;
        else if (To >= (float)p->ct[2]) range = 2;
        else if (To >= (float)p->ct[1]) range = 1;

        float toArg2 = ir / (aComp * alphaCorrR[range] * (1.0f + p->ksTo[range] * (To - (float)p->ct[range]))) + taTr;
        result[px] = (toArg2 > 0.0f) ? (sqrtf(sqrtf(toArg2)) - 273.15f) : To;
    }
}

static void fix_bad_pixels(const uint16_t *list, float *to)
{
    for (int i = 0; i < 5 && list[i] != 0xFFFFU; i++) {
        uint16_t idx = list[i];
        uint8_t row = (uint8_t)(idx / 32U);
        uint8_t col = (uint8_t)(idx % 32U);
        if (row > 0 && row < 23 && col > 0 && col < 31) {
            to[idx] = 0.25f * (to[idx - 33] + to[idx - 31] + to[idx + 31] + to[idx + 33]);
        } else if (idx > 0) {
            to[idx] = to[idx - 1];
        }
    }
}

omni_status_t mlx90640_init(mlx90640_ctx_t *ctx, omni_device_t *dev,
                            uint8_t i2c_bus, uint8_t i2c_addr,
                            mlx90640_rate_t refresh_rate)
{
    if (!ctx || !dev) return OMNI_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->dev      = dev;
    ctx->i2c_bus  = (i2c_bus == 2U) ? 2U : 1U;
    ctx->i2c_addr = i2c_addr ? i2c_addr : MLX90640_DEFAULT_ADDR;
    for (int i = 0; i < (int)MLX90640_PIXELS; i++) ctx->temps_c[i] = 25.0f;

    /* Configure I2C bus to 400 kHz Fast Mode */
    if (ctx->i2c_bus == 2U) omni_i2c2_open(dev, 400000U, false);
    else                    omni_i2c1_open(dev, 400000U, false);

    bool present = false;
    omni_status_t st = (ctx->i2c_bus == 2U)
                       ? omni_i2c2_probe(dev, ctx->i2c_addr, &present)
                       : omni_i2c1_probe(dev, ctx->i2c_addr, &present);
    if (st != OMNI_OK) return st;
    if (!present) return OMNI_ERR_NACK;

    /* Dump 832 words of factory calibration EEPROM (0x2400..0x273F) */
    uint16_t ee[832];
    st = mlx_read_words(ctx, 0x2400U, ee, 832U);
    if (st != OMNI_OK) return st;
    extract_params(ee, &ctx->params);

    /* Configure Control Register 1 (0x800D): Chess mode + subpage + refresh rate */
    uint16_t ctrl = 0x1901U;
    mlx_read_reg(ctx, 0x800DU, &ctrl);
    uint8_t res = (ctx->params.resolutionEE <= 3U) ? ctx->params.resolutionEE : 2U;
    ctrl = (uint16_t)((ctrl & 0xE070U) | (((uint16_t)refresh_rate & 0x07U) << 7) |
                      (((uint16_t)res & 0x03U) << 10) | 0x1001U);
    ctrl &= (uint16_t)~0x0008U;
    st = mlx_write_reg(ctx, 0x800DU, ctrl);
    if (st != OMNI_OK) return st;

    mlx_write_reg(ctx, 0x8000U, 0x0030U); /* Clear status */
    ctx->initialized = true;
    return OMNI_OK;
}

static omni_status_t read_subpage_ram(mlx90640_ctx_t *ctx, uint16_t frame[834])
{
    uint16_t status_reg = 0;
    bool ready = false;
    for (int retry = 0; retry < 50; retry++) {
        if (mlx_read_reg(ctx, 0x8000U, &status_reg) == OMNI_OK && (status_reg & 0x0008U)) {
            ready = true;
            break;
        }
        omni_sleep_ms(15U);
    }
    if (!ready) return OMNI_ERR_TIMEOUT;

    mlx_write_reg(ctx, 0x8000U, 0x0030U);

    omni_status_t st = mlx_read_words(ctx, 0x0400U, frame, 768U);
    if (st != OMNI_OK) return st;
    st = mlx_read_words(ctx, 0x0700U, frame + 768U, 64U);
    if (st != OMNI_OK) return st;
    st = mlx_read_reg(ctx, 0x800DU, &frame[832]);
    if (st != OMNI_OK) return st;
    frame[833] = status_reg & 0x0001U;
    return OMNI_OK;
}

omni_status_t mlx90640_capture_frame(mlx90640_ctx_t *ctx, float emissivity,
                                     float out_temps_c[MLX90640_PIXELS])
{
    if (!ctx || !ctx->initialized || !out_temps_c) return OMNI_ERR_INVALID_ARG;
    if (emissivity <= 0.05f || emissivity > 1.0f) emissivity = 0.95f;

    uint16_t frame[834];
    bool seen[2] = { false, false };
    for (int attempt = 0; attempt < 4 && !(seen[0] && seen[1]); attempt++) {
        omni_status_t st = read_subpage_ram(ctx, frame);
        if (st != OMNI_OK) return st;
        ctx->vdd  = calc_vdd(frame, &ctx->params);
        ctx->ta_c = calc_ta(frame, &ctx->params, ctx->vdd);
        float tr  = ctx->ta_c - 8.0f; /* Reflected temperature (Melexis datasheet open-air approx) */
        calc_to(frame, &ctx->params, emissivity, tr, ctx->vdd, ctx->ta_c, ctx->temps_c);
        seen[frame[833] & 1U] = true;
    }
    if (!seen[0] && !seen[1]) return OMNI_ERR_TIMEOUT;

    fix_bad_pixels(ctx->params.brokenPixels, ctx->temps_c);
    fix_bad_pixels(ctx->params.outlierPixels, ctx->temps_c);
    memcpy(out_temps_c, ctx->temps_c, sizeof(ctx->temps_c));
    return OMNI_OK;
}
