#if defined(_WIN32) || defined(WIN32)
  #ifndef _CRT_SECURE_NO_WARNINGS
    #define _CRT_SECURE_NO_WARNINGS
  #endif
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
#elif defined(__linux__) || defined(LINUX) || defined(__unix__) || defined(__APPLE__)
  /* POSIX / Linux */
#else
  #error "Unsupported platform: define WIN32 or LINUX"
#endif

#include "thermal_utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#if defined(_WIN32) || defined(WIN32)
  #include <windows.h>
  #ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
    #define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
  #endif
#endif

thermal_palette_t thermal_parse_palette(const char *name)
{
    if (!name) return THERMAL_PALETTE_CALIBRATED;
    if (strcmp(name, "dynamic") == 0)   return THERMAL_PALETTE_DYNAMIC;
    if (strcmp(name, "ironbow") == 0)   return THERMAL_PALETTE_IRONBOW;
    if (strcmp(name, "grayscale") == 0) return THERMAL_PALETTE_GRAYSCALE;
    return THERMAL_PALETTE_CALIBRATED;
}

const char *thermal_palette_name(thermal_palette_t p)
{
    switch (p) {
    case THERMAL_PALETTE_CALIBRATED: return "calibrated (0-102.3 C)";
    case THERMAL_PALETTE_DYNAMIC:    return "dynamic";
    case THERMAL_PALETTE_IRONBOW:    return "ironbow";
    case THERMAL_PALETTE_GRAYSCALE:  return "grayscale";
    default:                         return "calibrated";
    }
}

void thermal_compute_stats(const float *temps_c, uint16_t w, uint16_t h, thermal_stats_t *out)
{
    if (!temps_c || !out || w == 0 || h == 0) return;
    float mn = temps_c[0], mx = temps_c[0];
    double sum = 0.0;
    uint16_t mnx = 0, mny = 0, mxx = 0, mxy = 0;

    for (uint16_t y = 0; y < h; y++) {
        for (uint16_t x = 0; x < w; x++) {
            float v = temps_c[(size_t)y * w + x];
            sum += (double)v;
            if (v < mn) { mn = v; mnx = x; mny = y; }
            if (v > mx) { mx = v; mxx = x; mxy = y; }
        }
    }
    out->min_c    = mn;
    out->max_c    = mx;
    out->avg_c    = (float)(sum / (double)((size_t)w * h));
    out->center_c = temps_c[(size_t)(h / 2U) * w + (w / 2U)];
    out->min_x = mnx; out->min_y = mny;
    out->max_x = mxx; out->max_y = mxy;
}

static void openapp_jet_rgb(int idx, uint8_t *r, uint8_t *g, uint8_t *b)
{
    static const float stop_t[6] = { 0.0f, 0.2f, 0.4f, 0.6f, 0.8f, 1.0f };
    static const uint8_t stop_c[6][3] = {
        {   0,   0, 128 },
        {   0,   0, 255 },
        {   0, 255, 255 },
        { 255, 255,   0 },
        { 255,   0,   0 },
        { 128,   0,   0 }
    };
    if (idx < 0) idx = 0;
    if (idx > 1023) idx = 1023;
    float t = (float)idx / 1024.0f;
    for (int i = 0; i < 5; i++) {
        if (t <= stop_t[i + 1]) {
            float f = (t - stop_t[i]) / (stop_t[i + 1] - stop_t[i]);
            *r = (uint8_t)lroundf((float)stop_c[i][0] + f * (float)(stop_c[i + 1][0] - stop_c[i][0]));
            *g = (uint8_t)lroundf((float)stop_c[i][1] + f * (float)(stop_c[i + 1][1] - stop_c[i][1]));
            *b = (uint8_t)lroundf((float)stop_c[i][2] + f * (float)(stop_c[i + 1][2] - stop_c[i][2]));
            return;
        }
    }
    *r = 128; *g = 0; *b = 0;
}

void thermal_temp_to_rgb(float temp_c, float t_min, float t_max,
                         thermal_palette_t palette,
                         uint8_t *r, uint8_t *g, uint8_t *b)
{
    if (palette == THERMAL_PALETTE_CALIBRATED) {
        openapp_jet_rgb((int)(10.0f * temp_c), r, g, b);
        return;
    }
    float span = t_max - t_min;
    if (span < 0.1f) span = 0.1f;
    float norm = (temp_c - t_min) / span;
    if (norm < 0.0f) norm = 0.0f;
    if (norm > 1.0f) norm = 1.0f;

    if (palette == THERMAL_PALETTE_DYNAMIC) {
        openapp_jet_rgb((int)(norm * 1023.0f), r, g, b);
    } else if (palette == THERMAL_PALETTE_GRAYSCALE) {
        uint8_t v = (uint8_t)(norm * 255.0f);
        *r = v; *g = v; *b = v;
    } else {
        /* Ironbow */
        if (norm < 0.33f) {
            float f = norm / 0.33f;
            *r = (uint8_t)(f * 128.0f);
            *g = 0;
            *b = (uint8_t)(128.0f + f * 127.0f);
        } else if (norm < 0.66f) {
            float f = (norm - 0.33f) / 0.33f;
            *r = (uint8_t)(128.0f + f * 127.0f);
            *g = (uint8_t)(f * 200.0f);
            *b = (uint8_t)(255.0f * (1.0f - f));
        } else {
            float f = (norm - 0.66f) / 0.34f;
            *r = 255;
            *g = (uint8_t)(200.0f + f * 55.0f);
            *b = (uint8_t)(f * 255.0f);
        }
    }
}

bool thermal_save_csv(const char *path, const float *temps_c, uint16_t w, uint16_t h)
{
    FILE *fp = fopen(path, "w");
    if (!fp) return false;
    for (uint16_t y = 0; y < h; y++) {
        for (uint16_t x = 0; x < w; x++) {
            fprintf(fp, "%s%.2f", (x > 0) ? "," : "", temps_c[(size_t)y * w + x]);
        }
        fputc('\n', fp);
    }
    fclose(fp);
    return true;
}

bool thermal_save_ppm(const char *path, const float *temps_c, uint16_t w, uint16_t h,
                      thermal_palette_t palette, uint16_t scale)
{
    if (scale == 0) scale = 1;
    thermal_stats_t st;
    thermal_compute_stats(temps_c, w, h, &st);

    FILE *fp = fopen(path, "wb");
    if (!fp) return false;
    uint32_t out_w = (uint32_t)w * scale;
    uint32_t out_h = (uint32_t)h * scale;
    fprintf(fp, "P6\n%u %u\n255\n", out_w, out_h);

    uint8_t *row = (uint8_t *)malloc((size_t)out_w * 3U);
    if (!row) { fclose(fp); return false; }

    for (uint16_t y = 0; y < h; y++) {
        for (uint16_t x = 0; x < w; x++) {
            uint8_t r, g, b;
            thermal_temp_to_rgb(temps_c[(size_t)y * w + x], st.min_c, st.max_c, palette, &r, &g, &b);
            for (uint16_t sx = 0; sx < scale; sx++) {
                size_t idx = ((size_t)x * scale + sx) * 3U;
                row[idx] = r; row[idx + 1] = g; row[idx + 2] = b;
            }
        }
        for (uint16_t sy = 0; sy < scale; sy++) {
            fwrite(row, 1, (size_t)out_w * 3U, fp);
        }
    }
    free(row);
    fclose(fp);
    return true;
}

static void bmp_put_le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void bmp_put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

bool thermal_save_bmp(const char *path, const float *temps_c, uint16_t w, uint16_t h,
                      thermal_palette_t palette, uint16_t scale)
{
    if (scale == 0) scale = 1;
    thermal_stats_t st;
    thermal_compute_stats(temps_c, w, h, &st);

    uint32_t out_w = (uint32_t)w * scale;
    uint32_t out_h = (uint32_t)h * scale;
    uint32_t stride = ((out_w * 3U) + 3U) & ~3U;
    uint32_t img_sz = stride * out_h;
    uint32_t file_sz = 54U + img_sz;

    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    bmp_put_le32(hdr + 2, file_sz);
    bmp_put_le32(hdr + 10, 54U);
    bmp_put_le32(hdr + 14, 40U);
    bmp_put_le32(hdr + 18, out_w);
    bmp_put_le32(hdr + 22, out_h);
    bmp_put_le16(hdr + 26, 1U);
    bmp_put_le16(hdr + 28, 24U);
    bmp_put_le32(hdr + 34, img_sz);

    FILE *fp = fopen(path, "wb");
    if (!fp) return false;
    fwrite(hdr, 1, sizeof(hdr), fp);

    uint8_t *row = (uint8_t *)calloc(1, stride);
    if (!row) { fclose(fp); return false; }

    /* BMP stores rows bottom-up in BGR order */
    for (int y = (int)h - 1; y >= 0; y--) {
        for (uint16_t x = 0; x < w; x++) {
            uint8_t r, g, b;
            thermal_temp_to_rgb(temps_c[(size_t)y * w + x], st.min_c, st.max_c, palette, &r, &g, &b);
            for (uint16_t sx = 0; sx < scale; sx++) {
                size_t idx = ((size_t)x * scale + sx) * 3U;
                row[idx] = b; row[idx + 1] = g; row[idx + 2] = r;
            }
        }
        for (uint16_t sy = 0; sy < scale; sy++) {
            fwrite(row, 1, stride, fp);
        }
    }
    free(row);
    fclose(fp);
    return true;
}

void thermal_print_ansi(const float *temps_c, uint16_t w, uint16_t h,
                        thermal_palette_t palette, uint16_t step_x, uint16_t step_y)
{
#if defined(_WIN32) || defined(WIN32)
    static bool s_vt_enabled = false;
    if (!s_vt_enabled) {
        HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        if (h_out != INVALID_HANDLE_VALUE && GetConsoleMode(h_out, &mode)) {
            SetConsoleMode(h_out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
        s_vt_enabled = true;
    }
#endif
    if (step_x == 0) step_x = 1;
    if (step_y == 0) step_y = 1;
    thermal_stats_t st;
    thermal_compute_stats(temps_c, w, h, &st);

    for (uint16_t y = 0; y < h; y += step_y) {
        fputs("  ", stdout);
        for (uint16_t x = 0; x < w; x += step_x) {
            uint8_t r, g, b;
            thermal_temp_to_rgb(temps_c[(size_t)y * w + x], st.min_c, st.max_c, palette, &r, &g, &b);
            printf("\033[48;2;%u;%u;%um  ", r, g, b);
        }
        fputs("\033[0m\n", stdout);
    }
}
