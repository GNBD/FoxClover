/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * NOAA SWPC solar indices (SFI / Kp) and Open-Meteo air quality
 * (PM10 / PM2.5) cache.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"

#include "app.h"
#include "net_bridge.h"
#include "flashfs.h"
#include "weather.h"
#include "solar.h"
#include "bands_model.h"

static const char *TAG = "solar";

#define SOLAR_TTL_MS   (45u * 60u * 1000u)
#define SOLAR_BUF      4096
#define SOLAR_CACHE    "prop.txt"

static bool  s_inited;
static bool  s_running;
static bool  s_force;
static bool  s_sol_dirty;
static uint32_t s_last_ms;

static bool  s_sol_have_sfi;
static int   s_sol_sfi;
static bool  s_sol_have_kp;
static float s_sol_kp;
static bool  s_sol_have_pm;
static float s_sol_pm10;
static float s_sol_pm25;
static bool  s_sol_have_r, s_sol_have_s, s_sol_have_g;
static int   s_sol_r, s_sol_s, s_sol_g;
static bool  s_sol_have_aqi;
static float s_sol_aqi;
static bool  s_sol_have_wind;
static float s_sol_wind;
static bool  s_sol_have_bt;
static float s_sol_bt;
static bool  s_sol_have_bz;
static float s_sol_bz;

static const char *URL_SFI =
    "https://services.swpc.noaa.gov/products/summary/10cm-flux.json";
static const char *URL_KP =
    "https://services.swpc.noaa.gov/products/noaa-planetary-k-index.json";
static const char *URL_SCALES =
    "https://services.swpc.noaa.gov/products/noaa-scales.json";
static const char *URL_WIND =
    "https://services.swpc.noaa.gov/products/summary/solar-wind-speed.json";
static const char *URL_MAG =
    "https://services.swpc.noaa.gov/products/summary/solar-wind-mag-field.json";

/* ------------------------------------------------------------- 파싱 */

static bool parse_sfi(const char *json)
{
    const char *k = strstr(json, "\"flux\"");
    if (!k) {
        return false;
    }
    const char *c = strchr(k, ':');
    if (!c) {
        return false;
    }
    float v = strtof(c + 1, NULL);
    if (v < 50 || v > 400) {
        return false;
    }
    s_sol_sfi = (int)lroundf(v);
    s_sol_have_sfi = true;
    return true;
}

static bool parse_kp(const char *json)
{
    /* 마지막 항목의 "Kp": 값 */
    const char *last = NULL;
    const char *p = json;
    while ((p = strstr(p, "\"Kp\"")) != NULL) {
        last = p;
        ++p;
    }
    if (!last) {
        return false;
    }
    const char *c = strchr(last, ':');
    if (!c) {
        return false;
    }
    float v = strtof(c + 1, NULL);
    if (v < 0 || v > 9.5f) {
        return false;
    }
    s_sol_kp = v;
    s_sol_have_kp = true;
    return true;
}

static bool parse_pm(const char *json)
{
    const char *cur = strstr(json, "\"current\"");
    const char *scope = cur ? cur : json;
    const char *k10 = strstr(scope, "\"pm10\"");
    const char *k25 = strstr(scope, "\"pm2_5\"");
    bool ok = false;
    if (k10) {
        const char *c = strchr(k10, ':');
        if (c) {
            float v = strtof(c + 1, NULL);
            if (v >= 0 && v < 5000) {
                s_sol_pm10 = v;
                ok = true;
            }
        }
    }
    if (k25) {
        const char *c = strchr(k25, ':');
        if (c) {
            float v = strtof(c + 1, NULL);
            if (v >= 0 && v < 5000) {
                s_sol_pm25 = v;
                ok = true;
            }
        }
    }
    const char *ka = strstr(scope, "\"us_aqi\"");
    if (ka) {
        const char *c = strchr(ka, ':');
        if (c) {
            float v = strtof(c + 1, NULL);
            if (v >= 0 && v < 1000) {
                s_sol_aqi = v;
                s_sol_have_aqi = true;
                ok = true;
            }
        }
    }
    if (ok) {
        s_sol_have_pm = true;
    }
    return ok;
}

static bool parse_wind(const char *json)
{
    const char *k = strstr(json, "\"proton_speed\"");
    if (!k) {
        return false;
    }
    const char *c = strchr(k, ':');
    if (!c) {
        return false;
    }
    float v = strtof(c + 1, NULL);
    if (v < 100 || v > 3000) {
        return false;
    }
    s_sol_wind = v;
    s_sol_have_wind = true;
    return true;
}

static bool parse_mag(const char *json)
{
    bool ok = false;
    const char *kb = strstr(json, "\"bt\"");
    if (kb) {
        const char *c = strchr(kb, ':');
        if (c) {
            float v = strtof(c + 1, NULL);
            if (v >= 0 && v < 200) {
                s_sol_bt = v;
                s_sol_have_bt = true;
                ok = true;
            }
        }
    }
    const char *kz = strstr(json, "\"bz_gsm\"");
    if (kz) {
        const char *c = strchr(kz, ':');
        if (c) {
            float v = strtof(c + 1, NULL);
            if (v > -200 && v < 200) {
                s_sol_bz = v;
                s_sol_have_bz = true;
                ok = true;
            }
        }
    }
    return ok;
}

/* R/S/G scales: pure parser lives in bands_model.h (host-tested). */
static bool parse_scales(const char *json)
{
    bands_scales_t sc;
    if (!bands_parse_scales(json, &sc)) {
        return false;
    }
    bool ok = false;
    if (sc.r >= 0 && sc.r <= 5) {
        s_sol_r = sc.r;
        s_sol_have_r = true;
        ok = true;
    }
    if (sc.s >= 0 && sc.s <= 5) {
        s_sol_s = sc.s;
        s_sol_have_s = true;
        ok = true;
    }
    if (sc.g >= 0 && sc.g <= 5) {
        s_sol_g = sc.g;
        s_sol_have_g = true;
        ok = true;
    }
    return ok;
}

/* ------------------------------------------------------------- 캐시 */

static void solar_cache_load(void)
{
    if (!flashfs_ready()) {
        return;
    }
    char buf[256];
    size_t len = 0;
    if (!flashfs_read_file(SOLAR_CACHE, buf, sizeof(buf), &len) || len == 0) {
        return;
    }
    char line[64];
    const char *p = buf;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n < sizeof(line)) {
            memcpy(line, p, n);
            line[n] = '\0';
            float v = 0;
            unsigned long ms = 0;
            int iv = -1;
            if (sscanf(line, "sfi=%f", &v) == 1 && v >= 50 && v <= 400) {
                s_sol_sfi = (int)lroundf(v);
                s_sol_have_sfi = true;
            } else if (sscanf(line, "kp=%f", &v) == 1 && v >= 0 && v <= 9.5f) {
                s_sol_kp = v;
                s_sol_have_kp = true;
            } else if (sscanf(line, "pm10=%f", &v) == 1 && v >= 0) {
                s_sol_pm10 = v;
                s_sol_have_pm = true;
            } else if (sscanf(line, "pm25=%f", &v) == 1 && v >= 0) {
                s_sol_pm25 = v;
                s_sol_have_pm = true;
            } else if (sscanf(line, "ms=%lu", &ms) == 1) {
                s_last_ms = (uint32_t)ms;
            } else if (sscanf(line, "r=%d", &iv) == 1 && iv >= 0 && iv <= 5) {
                s_sol_r = iv;
                s_sol_have_r = true;
            } else if (sscanf(line, "s=%d", &iv) == 1 && iv >= 0 && iv <= 5) {
                s_sol_s = iv;
                s_sol_have_s = true;
            } else if (sscanf(line, "g=%d", &iv) == 1 && iv >= 0 && iv <= 5) {
                s_sol_g = iv;
                s_sol_have_g = true;
            } else if (sscanf(line, "aqi=%f", &v) == 1 && v >= 0) {
                s_sol_aqi = v;
                s_sol_have_aqi = true;
            } else if (sscanf(line, "wind=%f", &v) == 1 && v >= 100) {
                s_sol_wind = v;
                s_sol_have_wind = true;
            } else if (sscanf(line, "bt=%f", &v) == 1 && v >= 0) {
                s_sol_bt = v;
                s_sol_have_bt = true;
            } else if (sscanf(line, "bz=%f", &v) == 1 && v > -200) {
                s_sol_bz = v;
                s_sol_have_bz = true;
            }
        }
        if (!e) {
            break;
        }
        p = e + 1;
    }
}

static void solar_cache_save(void)
{
    if (!flashfs_ready()) {
        return;
    }
    char buf[320];
    int n = snprintf(buf, sizeof(buf),
                     "sfi=%d\nkp=%.2f\npm10=%.1f\npm25=%.1f\nms=%lu\n"
                     "r=%d\ns=%d\ng=%d\naqi=%.0f\nwind=%.0f\nbt=%.1f\nbz=%.1f\n",
                     s_sol_sfi, (double)s_sol_kp, (double)s_sol_pm10, (double)s_sol_pm25,
                     (unsigned long)s_last_ms,
                     s_sol_have_r ? s_sol_r : -1,
                     s_sol_have_s ? s_sol_s : -1,
                     s_sol_have_g ? s_sol_g : -1,
                     s_sol_have_aqi ? (double)s_sol_aqi : -1.0,
                     s_sol_have_wind ? (double)s_sol_wind : -1.0,
                     s_sol_have_bt ? (double)s_sol_bt : -1.0,
                     s_sol_have_bz ? (double)s_sol_bz : 999.0);
    if (n > 0) {
        flashfs_write_file(SOLAR_CACHE, buf, (size_t)n, false);
    }
}

/* ------------------------------------------------------------- HTTP */

static int solar_http_get(const char *url, char *buf, int cap)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 10000,
        .buffer_size = 1024,
        .buffer_size_tx = 1024,   /* 2.2.11: IDF default TX buffer is 512 B */
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        return 0;
    }
    int len = 0;
    if (esp_http_client_open(c, 0) == ESP_OK) {
        esp_http_client_fetch_headers(c);
        int status = esp_http_client_get_status_code(c);
        if (status == 200) {
            int n;
            while (len < cap - 1 &&
                   (n = esp_http_client_read(c, buf + len, cap - 1 - len)) > 0) {
                len += n;
            }
        }
        esp_http_client_close(c);
    }
    esp_http_client_cleanup(c);
    if (len > 0) {
        buf[len] = '\0';
    } else if (cap > 0) {
        buf[0] = '\0';
    }
    return len;
}

typedef struct {
    char *buf;
    int cap;
    int len;
} solar_acc_t;

static void solar_bridge_cb(const uint8_t *data, int len, void *ctx)
{
    solar_acc_t *a = (solar_acc_t *)ctx;
    int room = a->cap - 1 - a->len;
    if (len > room) {
        len = room;
    }
    if (len > 0) {
        memcpy(a->buf + a->len, data, len);
        a->len += len;
    }
}

static int solar_get(const char *url, char *buf, int cap)
{
    if (s_sta_connected && (s_wifi_mode == 2 || s_wifi_mode == 3)) {
        return solar_http_get(url, buf, cap);
    }
    if (net_bridge_available()) {
        solar_acc_t acc = { buf, cap, 0 };
        int got = net_bridge_fetch(url, solar_bridge_cb, &acc, 12000);
        if (got > 0) {
            buf[acc.len] = '\0';
            return acc.len;
        }
    }
    if (cap > 0) {
        buf[0] = '\0';
    }
    return 0;
}

static void solar_task(void *arg)
{
    (void)arg;
    char *buf = (char *)heap_caps_malloc(SOLAR_BUF, MALLOC_CAP_SPIRAM);
    if (!buf) {
        buf = (char *)malloc(SOLAR_BUF);
    }
    bool got_any = false;
    bool net = (s_sta_connected && (s_wifi_mode == 2 || s_wifi_mode == 3)) ||
               net_bridge_available();
    if (buf && net) {
        if (solar_get(URL_SFI, buf, SOLAR_BUF) > 0 && parse_sfi(buf)) {
            got_any = true;
        }
        if (solar_get(URL_KP, buf, SOLAR_BUF) > 0 && parse_kp(buf)) {
            got_any = true;
        }
        if (solar_get(URL_SCALES, buf, SOLAR_BUF) > 0 && parse_scales(buf)) {
            got_any = true;
        }
        if (solar_get(URL_WIND, buf, SOLAR_BUF) > 0 && parse_wind(buf)) {
            got_any = true;
        }
        if (solar_get(URL_MAG, buf, SOLAR_BUF) > 0 && parse_mag(buf)) {
            got_any = true;
        }
        char aq[240];
        int an = snprintf(aq, sizeof(aq),
                 "https://air-quality-api.open-meteo.com/v1/air-quality?"
                 "latitude=%.4f&longitude=%.4f&current=pm10,pm2_5,us_aqi",
                 (double)weather_lat(), (double)weather_lon());
        if (an < 0 || an >= (int)sizeof(aq)) {
            ESP_LOGW(TAG, "air-quality URL too long (%d >= %u)", an,
                     (unsigned)sizeof(aq));
        } else if (solar_get(aq, buf, SOLAR_BUF) > 0 && parse_pm(buf)) {
            got_any = true;
        }
    }
    if (buf) {
        heap_caps_free(buf);
    }
    if (got_any) {
        s_last_ms = now_ms();
        solar_cache_save();
        s_sol_dirty = true;
        ESP_LOGI(TAG, "SFI %d Kp %.2f R%d S%d G%d PM10 %.1f PM2.5 %.1f",
                 s_sol_sfi, (double)s_sol_kp, s_sol_r, s_sol_s, s_sol_g,
                 (double)s_sol_pm10, (double)s_sol_pm25);
    } else {
        ESP_LOGW(TAG, "solar/aq fetch failed (net=%d)", (int)net);
    }
    s_running = false;
    vTaskDelete(NULL);
}

/* ------------------------------------------------------------- 공개 API */

static void solar_ensure_init(void)
{
    if (!s_inited) {
        s_inited = true;
        solar_cache_load();
    }
}

void solar_init(void)
{
    solar_ensure_init();
}

void solar_kick(void)
{
    solar_ensure_init();
    s_force = true;
}

bool solar_take_dirty(void)
{
    bool d = s_sol_dirty;
    s_sol_dirty = false;
    return d;
}

void solar_poll(void)
{
    solar_ensure_init();
    if (s_running) {
        return;
    }
    if (!s_force && s_last_ms &&
        (uint32_t)(now_ms() - s_last_ms) < SOLAR_TTL_MS) {
        return;
    }
    /* Wi-Fi STA/AP+STA 또는 BLE 브리지가 있을 때만 */
    bool net = (s_sta_connected && (s_wifi_mode == 2 || s_wifi_mode == 3)) ||
               net_bridge_available();
    if (!net) {
        return;
    }
    s_force = false;
    s_running = true;
    if (xTaskCreate(solar_task, "solar", 7168, NULL, 3, NULL) != pdPASS) {
        s_running = false;
    }
}

bool solar_have_sfi(void) { solar_ensure_init(); return s_sol_have_sfi; }
int  solar_sfi(void)      { solar_ensure_init(); return s_sol_sfi; }
bool solar_have_kp(void)  { solar_ensure_init(); return s_sol_have_kp; }
float solar_kp(void)      { solar_ensure_init(); return s_sol_kp; }
bool solar_have_pm(void)  { solar_ensure_init(); return s_sol_have_pm; }
float solar_pm10(void)    { solar_ensure_init(); return s_sol_pm10; }
float solar_pm25(void)    { solar_ensure_init(); return s_sol_pm25; }
bool solar_have_r(void)   { solar_ensure_init(); return s_sol_have_r; }
int  solar_r(void)        { solar_ensure_init(); return s_sol_r; }
bool solar_have_s(void)   { solar_ensure_init(); return s_sol_have_s; }
int  solar_s(void)        { solar_ensure_init(); return s_sol_s; }
bool solar_have_g(void)   { solar_ensure_init(); return s_sol_have_g; }
int  solar_g(void)        { solar_ensure_init(); return s_sol_g; }
bool  solar_have_aqi(void) { solar_ensure_init(); return s_sol_have_aqi; }
float solar_us_aqi(void)   { solar_ensure_init(); return s_sol_aqi; }
bool  solar_have_wind(void) { solar_ensure_init(); return s_sol_have_wind; }
float solar_wind_km_s(void) { solar_ensure_init(); return s_sol_wind; }
bool  solar_have_bt(void)  { solar_ensure_init(); return s_sol_have_bt; }
float solar_bt(void)       { solar_ensure_init(); return s_sol_bt; }
bool  solar_have_bz(void)  { solar_ensure_init(); return s_sol_have_bz; }
float solar_bz(void)       { solar_ensure_init(); return s_sol_bz; }

void solar_pm_line(char *out, size_t n)
{
    solar_ensure_init();
    if (!out || n == 0) {
        return;
    }
    if (s_sol_have_pm) {
        snprintf(out, n, "PM10 %.0f  PM2.5 %.0f", (double)s_sol_pm10,
                 (double)s_sol_pm25);
    } else {
        snprintf(out, n, "PM10 --  PM2.5 --");
    }
}

void solar_sfi_kp_line(char *out, size_t n)
{
    solar_ensure_init();
    if (!out || n == 0) {
        return;
    }
    char a[12] = "--";
    char b[12] = "--";
    if (s_sol_have_sfi) {
        snprintf(a, sizeof(a), "%d", s_sol_sfi);
    }
    if (s_sol_have_kp) {
        snprintf(b, sizeof(b), "%.1f", (double)s_sol_kp);
    }
    snprintf(out, n, "SFI %s  Kp %s", a, b);
}
