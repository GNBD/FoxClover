/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Weather app — Open-Meteo (no API key).
 *
 * FoxClover 2.2.5: four pages (NOW / 7-DAY / SPACE-DX / LOCATIONS) with a
 * 7-day forecast, pressure and rain probability, keyless IP auto-location
 * (first run / AUTO) and up to 10 saved locations in a new NVS key ("wxlist").
 * The existing "wxloc" setting (s_weather_location) stays 100% compatible:
 *   "" / "AUTO"  -> background IP geolocation (fallback: neutral Seoul)
 *   "lat,lon"    -> coordinates
 *   city name    -> Open-Meteo geocoding (captures country too)
 * The last good JSON is cached in /flash/weather.json.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>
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
#include "storage.h"
#include "ui.h"
#include "weather.h"
#include "lang.h"
#include "hmi.h"
#include "ui_shell.h"
#include "solar.h"
#include "weather_nav.h"

static const char *WX_TAG = "weather";

#define WX_STALE_MS  (10u * 60u * 1000u)
/* 2.2.11: a cache written by an older firmware (v2.2.9 JSON has no hourly /
   sunrise fields) is shown but refreshed again after this short delay
   instead of waiting the full 10 minutes. */
#define WX_OLD_CACHE_TTL_MS 20000u
#define WX_BUF      24576
#define WX_PAGES    6
#define WX_LOC_MAX  STORAGE_WX_LOC_MAX
#define WX_GEO_BUF  2048
#define WX_GEO_RETRY_MS 60000u

static volatile int  s_wx_state = 3;   /* 0 loading, 1 ok, 2 error */
static volatile bool s_wx_running;
static volatile bool s_wx_dirty;
static volatile bool s_wx_pending;   /* restart fetch when the old one ends */
static uint32_t      s_wx_ms;
static uint32_t      s_wx_gen;
static bool          s_wx_cached;
static volatile bool s_wx_cached_old; /* cached JSON predates the 6-page fields */

/* 마지막 요청이 왜 실패했는지 (화면 표시용 짧은 사유). */
static char          s_wx_why[24];

/* Neutral public default (Seoul). No personal coordinates in shared code. */
static char  s_place[40] = "SEOUL";
static char  s_country[32] = "Korea";
static float s_lat = 37.5665f;
static float s_lon = 126.9780f;

static char  s_temp[16] = "";
static char  s_feels[16] = "";
static char  s_cond[32] = "";
static char  s_hum[16] = "";
static char  s_wind[16] = "";
static char  s_press[12] = "";
static int   s_code;
static wx_day_t s_days[7];
static int       s_nd;
static int       s_frame;
static uint32_t  s_anim_ms;
static uint32_t  s_clock_ms;
static int       s_page;
/* 2.2.10: hidden menu instant shooting star request */
static bool      s_shoot_fire;
static uint32_t  s_shoot_ms;

/* ---- 2.2.10: extended forecast data (6-page weather) ---- */
static wx_view_t s_view;
static char  s_dew[16], s_vis[16], s_cloud[16], s_precip[16], s_uv[16], s_gust[16];
static bool  s_has_feels, s_has_hum, s_has_wind, s_has_deg, s_has_gust;
static bool  s_has_press, s_has_dew, s_has_vis, s_has_cloud, s_has_precip;
static bool  s_has_uv, s_has_temp;
static float s_temp_c, s_feels_c, s_hum_pct, s_wind_ms, s_gust_ms, s_press_hpa;
static float s_dew_c, s_vis_km, s_cloud_pct, s_precip_mm, s_uv_val;
static int   s_wind_deg, s_is_day = -1, s_press_trend;
static int   s_rise_min = -1, s_set_min = -1;
static wx_hour_t s_hours[WX_HOURS_VIEW];
static int   s_nh;
static float s_uv_max;
static bool  s_has_uv_max;

static int hm_to_min(const char *s)
{
    if (!s) {
        return -1;
    }
    const char *t = strchr(s, 'T');
    if (t) {
        s = t + 1;
    }
    int h = 0, m = 0;
    if (sscanf(s, "%d:%d", &h, &m) == 2 && h >= 0 && h < 24 && m >= 0 && m < 60) {
        return h * 60 + m;
    }
    return -1;
}

static void view_build(void)
{
    memset(&s_view, 0, sizeof(s_view));
    snprintf(s_view.temp, sizeof(s_view.temp), "%s", s_temp);
    snprintf(s_view.feels, sizeof(s_view.feels), "%s", s_feels);
    snprintf(s_view.cond, sizeof(s_view.cond), "%s", s_cond);
    snprintf(s_view.hum, sizeof(s_view.hum), "%s", s_hum);
    snprintf(s_view.wind, sizeof(s_view.wind), "%s", s_wind);
    snprintf(s_view.press, sizeof(s_view.press), "%s", s_press);
    snprintf(s_view.dew, sizeof(s_view.dew), "%s", s_dew);
    snprintf(s_view.vis, sizeof(s_view.vis), "%s", s_vis);
    snprintf(s_view.cloud, sizeof(s_view.cloud), "%s", s_cloud);
    snprintf(s_view.precip, sizeof(s_view.precip), "%s", s_precip);
    snprintf(s_view.uv, sizeof(s_view.uv), "%s", s_uv);
    snprintf(s_view.gust, sizeof(s_view.gust), "%s", s_gust);
    s_view.temp_c = s_temp_c;
    s_view.feels_c = s_feels_c;
    s_view.hum_pct = s_hum_pct;
    s_view.wind_ms = s_wind_ms;
    s_view.gust_ms = s_gust_ms;
    s_view.press_hpa = s_press_hpa;
    s_view.dew_c = s_dew_c;
    s_view.vis_km = s_vis_km;
    s_view.cloud_pct = s_cloud_pct;
    s_view.precip_mm = s_precip_mm;
    s_view.uv_val = s_uv_val;
    s_view.has_temp = s_has_temp;
    s_view.has_feels = s_has_feels;
    s_view.has_hum = s_has_hum;
    s_view.has_wind = s_has_wind;
    s_view.has_deg = s_has_deg;
    s_view.has_gust = s_has_gust;
    s_view.has_press = s_has_press;
    s_view.has_dew = s_has_dew;
    s_view.has_vis = s_has_vis;
    s_view.has_cloud = s_has_cloud;
    s_view.has_precip = s_has_precip;
    s_view.has_uv = s_has_uv;
    s_view.wind_deg = s_wind_deg;
    s_view.press_trend = s_press_trend;
    s_view.code = s_code;
    s_view.is_day = s_is_day;
    s_view.nd = s_nd;
    for (int i = 0; i < s_nd && i < WX_DAYS_VIEW; ++i) {
        s_view.days[i] = s_days[i];
    }
    s_view.nh = s_nh;
    for (int i = 0; i < s_nh && i < WX_HOURS_VIEW; ++i) {
        s_view.hours[i] = s_hours[i];
    }
    s_view.rise_min = s_rise_min;
    s_view.set_min = s_set_min;
    s_view.has_sun = (s_rise_min >= 0 && s_set_min >= 0 && s_set_min > s_rise_min);
    s_view.uv_max = s_uv_max;
    s_view.has_uv_max = s_has_uv_max;
}

const wx_view_t *weather_view(void)
{
    return &s_view;
}

/* true when the parsed forecast lacks the v2.2.10 fields (hourly slots and
 * sunrise/sunset) — i.e. it came from a v2.2.9 weather.json cache. */
static bool wx_view_is_legacy(void)
{
    return s_view.nh == 0 || !s_view.has_sun;
}

/* "Country, City" line for Weather header / Where? / Lua */
static char  s_place_line[80];

/* ---- 2.2.5: IP geolocation (AUTO) + saved locations (PSRAM only) ---- */
static bool          s_geo_loaded;
static volatile bool s_geo_running;
static volatile bool s_geo_want;      /* a detect is wanted */
static volatile bool s_geo_changed;   /* new result waiting for main loop */
static volatile bool s_geo_ok;        /* valid result (cache or fresh) */
static uint32_t      s_geo_try_ms;
static float         s_geo_lat = 37.5665f;
static float         s_geo_lon = 126.9780f;
static char          s_geo_city[40] = "SEOUL";
static char          s_geo_country[32] = "Korea";
static storage_wxlist_t *s_locs;      /* PSRAM */
static int           s_loc_cur;
static int           s_loc_top;
#define WX_LOC_ROWS 6

_Static_assert(sizeof(wx_loc_t) == sizeof(storage_wx_loc_t),
               "wx_loc_t layout must match storage_wx_loc_t");

static const char *wmo_text(int code)
{
    switch (code) {
    case 0:  return "CLEAR";
    case 1:  return "MAINLY CLEAR";
    case 2:  return "PARTLY CLOUDY";
    case 3:  return "OVERCAST";
    case 45: case 48: return "FOG";
    case 51: case 53: case 55: return "DRIZZLE";
    case 56: case 57: return "FREEZING DRIZZLE";
    case 61: return "LIGHT RAIN";
    case 63: return "RAIN";
    case 65: return "HEAVY RAIN";
    case 66: case 67: return "FREEZING RAIN";
    case 71: return "LIGHT SNOW";
    case 73: return "SNOW";
    case 75: return "HEAVY SNOW";
    case 77: return "SNOW GRAINS";
    case 80: return "SHOWERS";
    case 81: return "SHOWERS";
    case 82: return "HEAVY SHOWERS";
    case 85: case 86: return "SNOW SHOWERS";
    case 95: return "THUNDERSTORM";
    case 96: case 99: return "THUNDER + HAIL";
    default: return "UNKNOWN";
    }
}

/* ------------------------------------------------------------ JSON 조각 */

static const char *find_key(const char *p, const char *key)
{
    char pat[40];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    return strstr(p, pat);
}

static bool json_num(const char *p, const char *key, float *out)
{
    const char *k = find_key(p, key);
    if (!k) {
        return false;
    }
    const char *c = strchr(k, ':');
    if (!c) {
        return false;
    }
    ++c;
    while (*c == ' ' || *c == '\t' || *c == '\n' || *c == '\r') {
        ++c;
    }
    if (*c == '"') {
        ++c;                       /* get.geojs.io returns numeric strings */
    }
    char *end = NULL;
    float v = strtof(c, &end);
    if (end == c) {
        return false;
    }
    *out = v;
    return true;
}

static bool json_str(const char *p, const char *key, char *out, size_t n)
{
    if (!out || n == 0) {
        return false;
    }
    out[0] = '\0';
    const char *k = find_key(p, key);
    if (!k) {
        return false;
    }
    const char *c = strchr(k, ':');
    if (!c) {
        return false;
    }
    ++c;
    while (*c == ' ' || *c == '\t' || *c == '\n' || *c == '\r') {
        ++c;
    }
    if (*c != '"') {
        return false;
    }
    ++c;
    size_t o = 0;
    while (*c && *c != '"' && o + 1 < n) {
        if (*c == '\\' && c[1]) {
            ++c;
        }
        out[o++] = *c++;
    }
    out[o] = '\0';
    return o > 0;
}

static int json_array(const char *p, const char *key, float *out, int max)
{
    const char *k = find_key(p, key);
    if (!k) {
        return 0;
    }
    const char *c = strchr(k, '[');
    if (!c) {
        return 0;
    }
    ++c;
    int n = 0;
    while (n < max) {
        while (*c == ' ' || *c == ',') {
            ++c;
        }
        if (*c == ']' || *c == '\0') {
            break;
        }
        char *end = NULL;
        float v = strtof(c, &end);
        if (end == c) {
            break;
        }
        out[n++] = v;
        c = end;
    }
    return n;
}

static int json_str_array(const char *p, const char *key, char out[][20],
                          int max)
{
    const char *k = find_key(p, key);
    if (!k) {
        return 0;
    }
    const char *c = strchr(k, '[');
    if (!c) {
        return 0;
    }
    ++c;
    int n = 0;
    while (n < max) {
        while (*c == ' ' || *c == ',') {
            ++c;
        }
        if (*c == ']' || *c == '\0') {
            break;                     /* end of THIS array, never past it */
        }
        const char *q = strchr(c, '"');
        if (!q) {
            break;
        }
        const char *e = strchr(q + 1, '"');
        if (!e) {
            break;
        }
        size_t len = (size_t)(e - q - 1);
        if (len > 19) {
            len = 19;
        }
        memcpy(out[n], q + 1, len);
        out[n][len] = '\0';
        ++n;
        c = e + 1;
    }
    return n;
}

static void clean_ascii(char *s)
{
    for (; *s; ++s) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c > 0x7e) {
            *s = ' ';
        }
    }
}

/* Common short country names ("Korea, Busan" style). */
static void country_norm(const char *in, char *out, size_t n)
{
    if (!in || !in[0]) {
        if (out && n) {
            out[0] = '\0';
        }
        return;
    }
    if (strcasecmp(in, "South Korea") == 0 ||
        strcasecmp(in, "Republic of Korea") == 0) {
        in = "Korea";
    } else if (strcasecmp(in, "United States") == 0 ||
               strcasecmp(in, "United States of America") == 0) {
        in = "USA";
    } else if (strcasecmp(in, "United Kingdom") == 0) {
        in = "UK";
    }
    snprintf(out, n, "%s", in);
    clean_ascii(out);
}

static void url_encode(const char *src, char *dst, size_t n)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t o = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p && o + 3 < n;
         ++p) {
        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
            (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.') {
            dst[o++] = (char)*p;
        } else if (*p == ' ') {
            dst[o++] = '+';
        } else {
            dst[o++] = '%';
            dst[o++] = hex[*p >> 4];
            dst[o++] = hex[*p & 0x0f];
        }
    }
    dst[o] = '\0';
}

/* --------------------------------------------------------------- 전송 */

typedef struct {
    char *buf;
    int cap;
    int len;
} wx_acc_t;

static void wx_bridge_cb(const uint8_t *data, int len, void *ctx)
{
    wx_acc_t *a = (wx_acc_t *)ctx;
    int room = a->cap - 1 - a->len;
    if (len > room) {
        len = room;
    }
    if (len > 0) {
        memcpy(a->buf + a->len, data, len);
        a->len += len;
    }
}

/* STA 로 직접 GET. 실패하면 s_wx_why 에 짧은 사유를 남긴다.
   2.2.11: ESP-IDF 의 buffer_size_tx 기본값은 512 B (DEFAULT_HTTP_BUF_SIZE)
   인데, 요청 첫 줄 "GET /v1/forecast?... HTTP/1.1\r\n" 이 이미 512 B
   (523 B URL 기준) 라 esp_http_client_open 이 "Out of buffer" 로
   실패했다. RX/TX 모두 2048 B 로 잡는다. */
static int wx_sta_get(const char *url, char *buf, int cap)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 12000,
        .buffer_size = 2048,
        .buffer_size_tx = 2048,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        snprintf(s_wx_why, sizeof(s_wx_why), "bad url");
        return 0;
    }
    int len = 0;
    esp_err_t err = esp_http_client_open(c, 0);
    if (err != ESP_OK) {
        snprintf(s_wx_why, sizeof(s_wx_why), "tls/conn");
        ESP_LOGW(WX_TAG, "open %s failed (%d)", url, (int)err);
        esp_http_client_cleanup(c);
        return 0;
    }
    /* chunked 응답이면 0, 길이를 알면 그 길이 — 음수만 실패다.
       본문 읽기는 esp_http_client_read 가 chunked 디코딩까지 처리한다. */
    int64_t hdr = esp_http_client_fetch_headers(c);
    int status = esp_http_client_get_status_code(c);
    if (hdr < 0) {
        snprintf(s_wx_why, sizeof(s_wx_why), "header");
    } else if (status != 200) {
        snprintf(s_wx_why, sizeof(s_wx_why), "http %d", status);
    } else {
        int n = 0;
        while (len < cap - 1 &&
               (n = esp_http_client_read(c, buf + len, cap - 1 - len)) > 0) {
            len += n;
        }
        if (len <= 0) {
            snprintf(s_wx_why, sizeof(s_wx_why), "no body");
        }
    }
    ESP_LOGI(WX_TAG, "GET %s -> %d, %d bytes", url, status, len);
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return len;
}

/* Wi-Fi STA 가 살아 있으면 항상 STA 로 먼저 받는다. HTTPS 가 막히면
   (TLS 메모리/인증서) 같은 요청을 http 로 한 번 더 한다: Open-Meteo 는
   https/http 두 주소 모두 같은 JSON 을 준다.
   2.2.11: 앱 BLE 브리지(net_bridge)는 "BRQ,<id>,<url>" 한 줄이 210 B 라
   예보 URL(523 B)을 실을 수 없다. 예전에는 브리지가 붙어 있으면 STA 가
   켜져 있어도 브리지를 먼저 타서 항상 캐시에 머물렀다. 이제 브리지는
   STA 가 없을 때, 또는 STA 가 실패하고 URL 이 BRQ 한 줄에 들어갈 때만
   (짧은 IP 지오로케이션 주소 등) 쓴다. */
static int wx_get(const char *url, char *buf, int cap)
{
    int len = 0;
    s_wx_why[0] = '\0';
    bool sta = s_sta_connected && (s_wifi_mode == 2 || s_wifi_mode == 3);
    if (sta) {
        len = wx_sta_get(url, buf, cap);
        if (len <= 0 && strncmp(url, "https://", 8) == 0) {
            char why1[sizeof(s_wx_why)];
            snprintf(why1, sizeof(why1), "%s", s_wx_why);
            char alt[768];
            int an = snprintf(alt, sizeof(alt), "http://%s", url + 8);
            if (an < 0 || an >= (int)sizeof(alt)) {
                ESP_LOGE(WX_TAG, "http fallback URL too long (%d >= %u)", an,
                         (unsigned)sizeof(alt));
                an = -1;
            }
            int n2 = (an >= 0) ? wx_sta_get(alt, buf, cap) : 0;
            if (n2 > 0) {
                ESP_LOGW(WX_TAG, "https failed (%s), used http", why1);
                len = n2;
                s_wx_why[0] = '\0';
            }
        }
    }
    if (len <= 0 && net_bridge_available()) {
        if (strlen(url) <= NET_BRIDGE_URL_MAX) {
            char sta_why[sizeof(s_wx_why)];
            snprintf(sta_why, sizeof(sta_why), "%s", s_wx_why);
            wx_acc_t acc = { buf, cap, 0 };
            int got = net_bridge_fetch(url, wx_bridge_cb, &acc, 15000);
            if (got > 0 && acc.len > 0) {
                len = acc.len;
                s_wx_why[0] = '\0';
            } else if (sta && sta_why[0]) {
                snprintf(s_wx_why, sizeof(s_wx_why), "%s", sta_why);
            } else if (!sta) {
                snprintf(s_wx_why, sizeof(s_wx_why), "bridge");
            }
        } else if (!sta) {
            snprintf(s_wx_why, sizeof(s_wx_why), "bridge url");
        }
    } else if (len <= 0 && !sta) {
        snprintf(s_wx_why, sizeof(s_wx_why), "Wi-Fi off");
    }
    if (len > 0) {
        buf[len] = '\0';
    } else {
        buf[0] = '\0';
    }
    return len;
}

static bool net_ready(void)
{
    return net_bridge_available() ||
           (s_sta_connected && (s_wifi_mode == 2 || s_wifi_mode == 3));
}

/* --------------------------------------------------------------- 파싱 */

static void parse_forecast(char *json)
{
    float v = 0;
    /* 이전 응답의 값이 남지 않게 먼저 비운다 (깨진 JSON → NO DATA + 사유). */
    s_temp[0] = '\0';
    s_cond[0] = '\0';
    s_feels[0] = '\0';
    s_hum[0] = '\0';
    s_wind[0] = '\0';
    s_press[0] = '\0';
    s_dew[0] = s_vis[0] = s_cloud[0] = s_precip[0] = s_uv[0] = s_gust[0] = '\0';
    s_has_feels = s_has_hum = s_has_wind = s_has_deg = s_has_gust = false;
    s_has_press = s_has_dew = s_has_vis = s_has_cloud = s_has_precip = false;
    s_has_uv = s_has_temp = s_has_uv_max = false;
    s_code = 0;
    s_nd = 0;
    s_nh = 0;
    s_is_day = -1;
    s_press_trend = 0;
    s_rise_min = s_set_min = -1;
    s_uv_max = 0;
    s_wind_deg = 0;
    const char *cur = find_key(json, "current");
    const char *daily = find_key(json, "daily");

    if (!cur || !daily || !json_num(cur, "temperature_2m", &v)) {
        return;
    }
    s_temp_c = v;
    s_has_temp = true;
    snprintf(s_temp, sizeof(s_temp), "%dC", (int)lroundf(v));
    if (json_num(cur, "apparent_temperature", &v)) {
        s_feels_c = v;
        s_has_feels = true;
        snprintf(s_feels, sizeof(s_feels), "%dC", (int)lroundf(v));
    }
    if (json_num(cur, "relative_humidity_2m", &v)) {
        s_hum_pct = v;
        s_has_hum = true;
        snprintf(s_hum, sizeof(s_hum), "%d%%", (int)lroundf(v));
    }
    if (json_num(cur, "wind_speed_10m", &v)) {
        s_wind_ms = v;
        s_has_wind = true;
        snprintf(s_wind, sizeof(s_wind), "%.1f m/s", (double)v);
    }
    if (json_num(cur, "wind_direction_10m", &v)) {
        s_wind_deg = (int)lroundf(v);
        s_has_deg = true;
    }
    if (json_num(cur, "wind_gusts_10m", &v)) {
        s_gust_ms = v;
        s_has_gust = true;
        snprintf(s_gust, sizeof(s_gust), "%d", (int)lroundf(v * 3.6f));
    }
    if (json_num(cur, "pressure_msl", &v)) {
        s_press_hpa = v;
        s_has_press = true;
        snprintf(s_press, sizeof(s_press), "%d", (int)lroundf(v));
    }
    if (json_num(cur, "dew_point_2m", &v)) {
        s_dew_c = v;
        s_has_dew = true;
        snprintf(s_dew, sizeof(s_dew), "%d°", (int)lroundf(v));
    }
    if (json_num(cur, "visibility", &v)) {
        s_vis_km = v / 1000.0f;
        s_has_vis = true;
        snprintf(s_vis, sizeof(s_vis), "%.1f km", (double)s_vis_km);
    }
    if (json_num(cur, "cloud_cover", &v)) {
        s_cloud_pct = v;
        s_has_cloud = true;
        snprintf(s_cloud, sizeof(s_cloud), "%d%%", (int)lroundf(v));
    }
    if (json_num(cur, "precipitation", &v)) {
        s_precip_mm = v;
        s_has_precip = true;
        snprintf(s_precip, sizeof(s_precip), "%.1f mm", (double)v);
    }
    if (json_num(cur, "uv_index", &v)) {
        s_uv_val = v;
        s_has_uv = true;
        snprintf(s_uv, sizeof(s_uv), "%.0f", (double)v);
    }
    if (json_num(cur, "weather_code", &v)) {
        s_code = (int)lroundf(v);
    }
    if (json_num(cur, "is_day", &v)) {
        s_is_day = ((int)lroundf(v) != 0) ? 1 : 0;
    }
    snprintf(s_cond, sizeof(s_cond), "%s", wmo_text(s_code));

    /* 7일 예보: 날짜 라벨은 TODAY / MM/DD, 최고·최저, 날씨코드, 강수확률 */
    char dtimes[8][20];
    float dmax[8], dmin[8], dcode[8], dprecip[8];
    int ndt = json_str_array(daily, "time", dtimes, 7);
    int nmax = json_array(daily, "temperature_2m_max", dmax, 7);
    int nmin = json_array(daily, "temperature_2m_min", dmin, 7);
    int ncod = json_array(daily, "weather_code", dcode, 7);
    int npr = json_array(daily, "precipitation_probability_max", dprecip, 7);
    int n = nmax;
    if (nmin < n) { n = nmin; }
    if (ncod < n) { n = ncod; }
    if (ndt < n) { n = ndt; }
    if (n > 7) { n = 7; }
    s_nd = 0;
    for (int i = 0; i < n; ++i) {
        const char *d = dtimes[i];
        if (i == 0) {
            snprintf(s_days[s_nd].day, sizeof(s_days[0].day), "TODAY");
        } else if (strlen(d) >= 10) {
            snprintf(s_days[s_nd].day, sizeof(s_days[0].day), "%c%c/%c%c",
                     d[5], d[6], d[8], d[9]);
        } else {
            snprintf(s_days[s_nd].day, sizeof(s_days[0].day), "%.7s", d);
        }
        s_days[s_nd].tmax = (int)lroundf(dmax[i]);
        s_days[s_nd].tmin = (int)lroundf(dmin[i]);
        s_days[s_nd].code = (int)lroundf(dcode[i]);
        int pr = -1;
        if (i < npr) {
            pr = (int)lroundf(dprecip[i]);
            if (pr < 0) { pr = 0; }
            if (pr > 100) { pr = 100; }
        }
        s_days[s_nd].rain = pr;
        ++s_nd;
    }

    /* ---- 2.2.10: sunrise / sunset / UV max / hourly ---- */
    char rise[8][20], set_[8][20];
    int nr = json_str_array(daily, "sunrise", rise, 7);
    int ns = json_str_array(daily, "sunset", set_, 7);
    if (nr > 0) {
        s_rise_min = hm_to_min(rise[0]);
    }
    if (ns > 0) {
        s_set_min = hm_to_min(set_[0]);
    }
    float uvm[8];
    int nuvm = json_array(daily, "uv_index_max", uvm, 7);
    if (nuvm > 0) {
        s_uv_max = uvm[0];
        s_has_uv_max = true;
        if (!s_has_uv) {
            s_uv_val = uvm[0];
            s_has_uv = true;
            snprintf(s_uv, sizeof(s_uv), "%.0f", (double)uvm[0]);
        }
    }
    const char *hl = find_key(json, "hourly");
    if (hl) {
        char htimes[12][20];
        float ht[12], hp[12], hpr[12];
        int nht = json_str_array(hl, "time", htimes, 12);
        int nt = json_array(hl, "temperature_2m", ht, 12);
        int np = json_array(hl, "precipitation_probability", hp, 12);
        int nprs = json_array(hl, "pressure_msl", hpr, 12);
        int n = nht;
        if (nt < n) { n = nt; }
        if (n > WX_HOURS_VIEW) { n = WX_HOURS_VIEW; }
        s_nh = 0;
        for (int i = 0; i < n; ++i) {
            int hm = hm_to_min(htimes[i]);
            if (hm < 0) {
                continue;
            }
            wx_hour_t *h = &s_hours[s_nh++];
            h->valid = true;
            snprintf(h->hm, sizeof(h->hm), "%02d", hm / 60);
            h->temp_c = ht[i];
            int pr = -1;
            if (i < np) {
                pr = (int)lroundf(hp[i]);
                if (pr < 0) { pr = 0; }
                if (pr > 100) { pr = 100; }
            }
            h->precip_pct = pr;
        }
        if (nprs >= 4) {
            float d = hpr[3] - hpr[0];
            if (d > 0.7f) {
                s_press_trend = 1;
            } else if (d < -0.7f) {
                s_press_trend = -1;
            }
        }
    }
    view_build();
    clean_ascii(s_place);
    clean_ascii(s_country);
    clean_ascii(s_temp);
    clean_ascii(s_cond);
    clean_ascii(s_feels);
    clean_ascii(s_hum);
    clean_ascii(s_wind);
    clean_ascii(s_press);
}

/* 도시 이름이면 Open-Meteo 지오코딩으로 좌표를 찾는다 (country 도 함께). */
static bool geocode_place(const char *name)
{
    char enc[96];
    char url[256];
    char *buf = (char *)heap_caps_malloc(WX_BUF, MALLOC_CAP_SPIRAM);
    if (!buf) {
        buf = (char *)malloc(WX_BUF);
    }
    if (!buf) {
        return false;
    }
    url_encode(name, enc, sizeof(enc));
    int n = snprintf(url, sizeof(url),
             "https://geocoding-api.open-meteo.com/v1/search?name=%s&count=1"
             "&language=en&format=json", enc);
    if (n < 0 || n >= (int)sizeof(url)) {
        ESP_LOGE(WX_TAG, "geocode URL too long (%d >= %u)", n,
                 (unsigned)sizeof(url));
        heap_caps_free(buf);
        return false;
    }
    bool ok = false;
    if (wx_get(url, buf, WX_BUF) > 0) {
        float la = 0, lo = 0;
        if (json_num(buf, "latitude", &la) && json_num(buf, "longitude", &lo)) {
            s_lat = la;
            s_lon = lo;
            char nm[40] = "", co[40] = "";
            if (json_str(buf, "name", nm, sizeof(nm))) {
                snprintf(s_place, sizeof(s_place), "%.39s", nm);
            } else {
                snprintf(s_place, sizeof(s_place), "%.39s", name);
            }
            clean_ascii(s_place);
            if (json_str(buf, "country", co, sizeof(co))) {
                country_norm(co, s_country, sizeof(s_country));
            } else {
                s_country[0] = '\0';
            }
            ok = true;
        }
    }
    heap_caps_free(buf);
    return ok;
}

static void set_seoul(void)
{
    s_lat = 37.5665f;
    s_lon = 126.9780f;
    snprintf(s_place, sizeof(s_place), "SEOUL");
    snprintf(s_country, sizeof(s_country), "Korea");
}

static void weather_task(void *arg)
{
    uint32_t gen = (uint32_t)(uintptr_t)arg;
    char url[768];

    /* 위치 문자열: AUTO/빈 값이면 IP 결과(없으면 서울 기본값), "lat,lon" 이면
       좌표, "SEOUL" 은 서울, 다른 도시 이름은 지오코딩. */
    if (s_weather_location[0] == '\0' ||
        strcasecmp(s_weather_location, "AUTO") == 0) {
        /* s_lat/s_lon/s_place/s_country 는 geo 결과가 반영된 현재 값 */
    } else if (strchr(s_weather_location, ',')) {
        float la = 0, lo = 0;
        if (sscanf(s_weather_location, "%f,%f", &la, &lo) == 2 &&
            fabsf(la) <= 90 && fabsf(lo) <= 180) {
            s_lat = la;
            s_lon = lo;
            snprintf(s_place, sizeof(s_place), "%.39s", s_weather_location);
            clean_ascii(s_place);
            s_country[0] = '\0';
        } else {
            set_seoul();
        }
    } else if (strcmp(s_weather_location, "SEOUL") == 0) {
        set_seoul();
    } else {
        if (!geocode_place(s_weather_location)) {
            set_seoul();
        }
    }

    int un = snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
             "&current=temperature_2m,apparent_temperature,"
             "relative_humidity_2m,weather_code,wind_speed_10m,pressure_msl,"
             "wind_direction_10m,wind_gusts_10m,cloud_cover,visibility,"
             "dew_point_2m,precipitation,uv_index,is_day"
             "&hourly=temperature_2m,precipitation_probability,pressure_msl"
             "&forecast_hours=12"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,"
             "precipitation_probability_max,sunrise,sunset,uv_index_max"
             "&wind_speed_unit=ms&timezone=auto&forecast_days=7",
             s_lat, s_lon);
    bool url_ok = (un > 0 && un < (int)sizeof(url));
    if (!url_ok) {
        snprintf(s_wx_why, sizeof(s_wx_why), "url long");
        ESP_LOGE(WX_TAG, "forecast URL too long (%d >= %u)", un,
                 (unsigned)sizeof(url));
    }

    char *buf = (char *)heap_caps_malloc(WX_BUF, MALLOC_CAP_SPIRAM);
    if (!buf) {
        buf = (char *)malloc(WX_BUF);
    }
    bool ok = false;
    bool from_cache = false;
    if (buf) {
        int got = url_ok ? wx_get(url, buf, WX_BUF) : 0;
        if (got > 0) {
            parse_forecast(buf);
            if (s_temp[0]) {
                ok = true;
                if (flashfs_ready() &&
                    !flashfs_write_file("weather.json", buf, (size_t)got,
                                        false)) {
                    ESP_LOGW(WX_TAG, "weather.json cache write failed");
                }
            } else {
                snprintf(s_wx_why, sizeof(s_wx_why), "bad json");
                ESP_LOGW(WX_TAG, "open-meteo %d bytes, parse failed", got);
            }
        } else {
            ESP_LOGW(WX_TAG, "open-meteo failed: %s", s_wx_why);
        }
        heap_caps_free(buf);
    } else {
        snprintf(s_wx_why, sizeof(s_wx_why), "no memory");
    }

    if (!ok && flashfs_ready()) {
        /* 마지막 성공 응답으로 화면을 채운다 */
        char *cache = (char *)heap_caps_malloc(WX_BUF, MALLOC_CAP_SPIRAM);
        if (!cache) {
            cache = (char *)malloc(WX_BUF);
        }
        if (cache) {
            size_t len = 0;
            if (flashfs_read_file("weather.json", cache, WX_BUF, &len) &&
                len > 0) {
                parse_forecast(cache);
                if (s_temp[0]) {
                    ok = true;
                    from_cache = true;
                }
            }
            heap_caps_free(cache);
        }
    }

    if (gen == s_wx_gen) {
        if (ok) {
            s_wx_state = 1;
            s_wx_ms = now_ms();
            s_wx_cached = from_cache;
            s_wx_cached_old = from_cache && wx_view_is_legacy();
            if (s_wx_cached_old) {
                ESP_LOGI(WX_TAG, "legacy cache (no hourly) — quick refresh queued");
            }
        } else {
            s_wx_state = 2;
            s_wx_cached_old = false;
        }
        s_wx_dirty = true;
    }
    s_wx_running = false;
    vTaskDelete(NULL);
}

static void weather_start(bool force)
{
    if (s_wx_running) {
        return;
    }
    uint32_t ttl = s_wx_cached_old ? WX_OLD_CACHE_TTL_MS : WX_STALE_MS;
    if (!force && s_wx_state == 1 && (uint32_t)(now_ms() - s_wx_ms) < ttl) {
        return;
    }
    /* 2.2.11: refreshing a legacy cache is silent — the cached screen stays
       up until the new response arrives (no LOADING flash every 20 s). */
    bool keep = (!force && s_wx_state == 1 && s_wx_cached_old);
    if (!keep) {
        s_wx_state = 0;
        s_wx_cached = false;
        s_wx_why[0] = '\0';
    }
    s_wx_running = true;
    ++s_wx_gen;
    uint32_t gen = s_wx_gen;
    if (xTaskCreate(weather_task, "weather", 7168,
                    (void *)(uintptr_t)gen, 4, NULL) != pdPASS) {
        s_wx_running = false;
        if (!keep) {
            s_wx_state = 2;
        }
        snprintf(s_wx_why, sizeof(s_wx_why), "no memory");
    }
}

/* ------------------------------------------------- IP 지오로케일 (2.2.5) */

static bool loc_is_auto(const char *loc)
{
    return !loc || loc[0] == '\0' || strcasecmp(loc, "AUTO") == 0;
}

bool weather_is_auto(void)
{
    return loc_is_auto(s_weather_location);
}

bool weather_geo_busy(void)
{
    return s_geo_running;
}

/* keyless IP API 응답에서 country / city / lat / lon 을 뽑는다 */
static bool geo_parse(const char *json, char *city, size_t cn, char *country,
                      size_t con, float *lat, float *lon)
{
    float la = 0, lo = 0;
    if (!json_num(json, "latitude", &la) ||
        !json_num(json, "longitude", &lo)) {
        return false;
    }
    if (!(la >= -90.0f && la <= 90.0f && lo >= -180.0f && lo <= 180.0f)) {
        return false;
    }
    if (la == 0.0f && lo == 0.0f) {
        return false;
    }
    char c[40] = "", co[40] = "";
    json_str(json, "city", c, sizeof(c));
    json_str(json, "country", co, sizeof(co));
    if (!c[0] && !co[0]) {
        return false;
    }
    clean_ascii(c);
    clean_ascii(co);
    if (c[0]) {
        snprintf(city, cn, "%s", c);
    } else {
        snprintf(city, cn, "%.2f,%.2f", (double)la, (double)lo);
    }
    if (co[0]) {
        country_norm(co, country, con);
    } else if (country && con) {
        country[0] = '\0';
    }
    *lat = la;
    *lon = lo;
    return true;
}

/* /flash/wxgeo.txt: "Country|City|lat|lon" — IP 결과 캐시 (오프라인 부팅용) */
static bool geo_cache_load(void)
{
    if (!flashfs_ready()) {
        return false;
    }
    char *buf = (char *)heap_caps_malloc(192, MALLOC_CAP_SPIRAM);
    if (!buf) {
        buf = (char *)malloc(192);
    }
    if (!buf) {
        return false;
    }
    size_t len = 0;
    bool ok = false;
    if (flashfs_read_file("wxgeo.txt", buf, 192, &len) && len > 0) {
        char co[40] = "", c[40] = "";
        float la = 0, lo = 0;
        if (sscanf(buf, "%39[^|]|%39[^|]|%f|%f", co, c, &la, &lo) == 4 &&
            la >= -90.0f && la <= 90.0f && lo >= -180.0f && lo <= 180.0f &&
            c[0]) {
            country_norm(co, s_geo_country, sizeof(s_geo_country));
            snprintf(s_geo_city, sizeof(s_geo_city), "%s", c);
            clean_ascii(s_geo_city);
            s_geo_lat = la;
            s_geo_lon = lo;
            ok = true;
        }
    }
    heap_caps_free(buf);
    return ok;
}

static void geo_cache_save(void)
{
    if (!flashfs_ready()) {
        return;
    }
    char b[160];
    int n = snprintf(b, sizeof(b), "%s|%s|%.5f|%.5f\n", s_geo_country,
                     s_geo_city, (double)s_geo_lat, (double)s_geo_lon);
    if (n > 0 && n < (int)sizeof(b)) {
        flashfs_write_file("wxgeo.txt", b, (size_t)n, false);
    }
}

static void weather_geo_task(void *arg)
{
    (void)arg;
    static const char *const urls[] = {
        "https://ipwho.is/",
        "https://get.geojs.io/v1/ip/geo.json",
    };
    char *buf = (char *)heap_caps_malloc(WX_GEO_BUF, MALLOC_CAP_SPIRAM);
    if (!buf) {
        buf = (char *)malloc(WX_GEO_BUF);
    }
    bool ok = false;
    if (buf) {
        for (size_t i = 0; i < sizeof(urls) / sizeof(urls[0]) && !ok; ++i) {
            if (wx_get(urls[i], buf, WX_GEO_BUF) <= 0) {
                continue;
            }
            char city[40] = "", country[40] = "";
            float la = 0, lo = 0;
            if (geo_parse(buf, city, sizeof(city), country, sizeof(country),
                          &la, &lo)) {
                snprintf(s_geo_city, sizeof(s_geo_city), "%s", city);
                snprintf(s_geo_country, sizeof(s_geo_country), "%.31s", country);
                s_geo_lat = la;
                s_geo_lon = lo;
                s_geo_ok = true;
                geo_cache_save();
                ok = true;
                ESP_LOGI(WX_TAG, "ip geo ok: %s, %s (%.3f, %.3f)",
                         s_geo_country, s_geo_city, (double)la, (double)lo);
            }
        }
        heap_caps_free(buf);
    } else {
        ESP_LOGW(WX_TAG, "ip geo: no memory");
    }
    if (ok) {
        s_geo_changed = true;
    }
    s_geo_running = false;
    vTaskDelete(NULL);
}

/* main loop / weather_poll 에서 매번 호출: AUTO 일 때만 배경 감지 */
static void geo_poll(void)
{
    if (!s_geo_loaded) {
        s_geo_loaded = true;
        if (geo_cache_load()) {
            s_geo_ok = true;
        }
        if (loc_is_auto(s_weather_location)) {
            if (s_geo_ok) {
                s_lat = s_geo_lat;
                s_lon = s_geo_lon;
                snprintf(s_place, sizeof(s_place), "%s", s_geo_city);
                snprintf(s_country, sizeof(s_country), "%s", s_geo_country);
            } else {
                set_seoul();
                s_geo_want = true;   /* 첫 부팅: 인터넷이 되면 배경 감지 */
            }
        }
    }
    if (!loc_is_auto(s_weather_location)) {
        return;
    }
    if (s_geo_changed) {
        s_geo_changed = false;
        s_geo_want = false;
        if (s_geo_ok) {
            s_lat = s_geo_lat;
            s_lon = s_geo_lon;
            snprintf(s_place, sizeof(s_place), "%s", s_geo_city);
            snprintf(s_country, sizeof(s_country), "%s", s_geo_country);
            weather_location_changed();
            s_wx_pending = true;       /* 이전 요청이 끝난 뒤 새 좌표로 다시 */
            weather_start(true);
            if (s_hmi == HMI_WEATHER) {
                weather_redraw();
            }
        }
    }
    if (s_geo_want && !s_geo_running && net_ready() &&
        (s_geo_try_ms == 0 ||
         (uint32_t)(now_ms() - s_geo_try_ms) >= WX_GEO_RETRY_MS)) {
        s_geo_try_ms = now_ms();
        s_geo_running = true;
        if (xTaskCreate(weather_geo_task, "wxgeo", 7168, NULL, 3, NULL) !=
            pdPASS) {
            s_geo_running = false;
        }
    }
}

void weather_geo_redetect(void)
{
    s_geo_want = true;
    s_geo_try_ms = 0;               /* 쿨다운 무시하고 바로 시도 */
    geo_poll();
}

/* ------------------------------------------------- 저장된 위치 목록 (PSRAM) */

static storage_wxlist_t *wxlist(void)
{
    if (!s_locs) {
        s_locs = (storage_wxlist_t *)heap_caps_calloc(
            1, sizeof(storage_wxlist_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_locs) {
            s_locs = (storage_wxlist_t *)calloc(1, sizeof(storage_wxlist_t));
        }
        if (s_locs) {
            s_locs->magic = STORAGE_MAGIC_WXLIST;
            if (storage_load_wxlist(s_locs) != ESP_OK) {
                s_locs->count = 0;
            }
        }
    }
    return s_locs;
}

int weather_loc_count(void)
{
    storage_wxlist_t *l = wxlist();
    return l ? (int)l->count : 0;
}

const wx_loc_t *weather_loc_at(int i)
{
    storage_wxlist_t *l = wxlist();
    if (!l || i < 0 || i >= (int)l->count) {
        return NULL;
    }
    return (const wx_loc_t *)&l->item[i];
}

int weather_loc_cursor(void) { return s_loc_cur; }
int weather_loc_top(void) { return s_loc_top; }

bool weather_list_add(const char *loc, const char *label)
{
    if (!loc || !loc[0]) {
        return false;
    }
    storage_wxlist_t *l = wxlist();
    if (!l) {
        return false;
    }
    for (int i = 0; i < (int)l->count; ++i) {
        if (strcasecmp(l->item[i].loc, loc) == 0) {
            return true;            /* 이미 있음 */
        }
    }
    if (l->count >= WX_LOC_MAX) {
        return false;
    }
    snprintf(l->item[l->count].loc, sizeof(l->item[0].loc), "%s", loc);
    snprintf(l->item[l->count].name, sizeof(l->item[0].name), "%s",
             (label && label[0]) ? label : loc);
    clean_ascii(l->item[l->count].name);
    ++l->count;
    storage_save_wxlist(l);
    return true;
}

static void loc_delete(int idx)
{
    storage_wxlist_t *l = wxlist();
    if (!l || idx < 0 || idx >= (int)l->count) {
        return;
    }
    for (int i = idx; i + 1 < (int)l->count; ++i) {
        l->item[i] = l->item[i + 1];
    }
    --l->count;
    memset(&l->item[l->count], 0, sizeof(l->item[0]));
    storage_save_wxlist(l);
    int total = 2 + (int)l->count;
    if (s_loc_cur >= total) {
        s_loc_cur = total - 1;
    }
    if (s_loc_top > s_loc_cur) {
        s_loc_top = s_loc_cur;
    } else if (s_loc_cur >= s_loc_top + WX_LOC_ROWS) {
        s_loc_top = s_loc_cur - WX_LOC_ROWS + 1;
    }
}

bool weather_list_delete(int i)
{
    storage_wxlist_t *l = wxlist();
    if (!l || i < 0 || i >= (int)l->count) {
        return false;
    }
    loc_delete(i);
    return true;
}

/* 선택한 위치를 weather_location 에 반영 (Weather/Where?/Lua 즉시) */
static void loc_select(const char *loc)
{
    if (!loc || !loc[0]) {
        return;
    }
    snprintf(s_weather_location, sizeof(s_weather_location), "%s", loc);
    storage_save_weather_location(s_weather_location);
    s_weather_mode = 1;
    weather_set_mode(1);
    weather_location_changed();
    mark_change();
    weather_open();
}

/* ------------------------------------------------------------ 공개 API */

bool weather_list_select(int i)
{
    const wx_loc_t *it = weather_loc_at(i);
    if (!it) {
        return false;
    }
    loc_select(it->loc);
    return true;
}

const char *weather_city(void)
{
    return s_place;
}

const char *weather_country(void)
{
    return s_country;
}

const char *weather_place(void)
{
    if (s_country[0] && strcasecmp(s_country, s_place) != 0) {
        snprintf(s_place_line, sizeof(s_place_line), "%s, %s", s_country,
                 s_place);
    } else {
        snprintf(s_place_line, sizeof(s_place_line), "%s", s_place);
    }
    return s_place_line;
}

void weather_redraw(void)
{
    ui_draw_weather(&s_ui, s_wx_state, s_page, &s_view, weather_place(),
                    s_frame, s_wx_cached, s_wx_why);
}

void weather_open(void)
{
    s_hmi = HMI_WEATHER;
    s_nav_ms = now_ms();
    s_anim_ms = now_ms();
    s_clock_ms = now_ms();
    geo_poll();
    weather_start(false);
    solar_kick();
    weather_redraw();
}

void weather_set_mode(int mode)
{
    (void)mode;
}

void weather_page_move(int d)
{
    if (d == 0) {
        return;
    }
    storage_wxlist_t *l = wxlist();
    int total = 2 + (l ? (int)l->count : 0);
    weather_nav_t nav = { s_page, s_loc_cur, s_loc_top };
    weather_nav_move(&nav, d, total);
    s_page = nav.page;
    s_loc_cur = nav.loc_cur;
    s_loc_top = nav.loc_top;
    if (s_page == 3) {
        solar_kick();               /* SUN & SPACE 페이지: 우주날씨 갱신 요청 */
    }
    weather_redraw();
}

/* 페이지별 press 동작: LOCATIONS = 행 선택, SPACE = 새로고침, NOW/7-DAY = 위치 입력 */
void weather_press(void)
{
    s_nav_ms = now_ms();
    if (s_page == 5) {
        if (s_loc_cur == 0) {
            /* Current Location (IP): AUTO 로 두고 IP 재감지 */
            snprintf(s_weather_location, sizeof(s_weather_location), "AUTO");
            storage_save_weather_location(s_weather_location);
            if (s_geo_ok) {
                s_lat = s_geo_lat;
                s_lon = s_geo_lon;
                snprintf(s_place, sizeof(s_place), "%s", s_geo_city);
                snprintf(s_country, sizeof(s_country), "%s", s_geo_country);
            }
            weather_location_changed();
            weather_geo_redetect();
            s_weather_mode = 0;
            weather_open();
            toast(tr("Locating..."));
            return;
        }
        if (s_loc_cur == 1) {
            open_weather_keypad();  /* + Add City */
            return;
        }
        const wx_loc_t *it = weather_loc_at(s_loc_cur - 2);
        if (it) {
            loc_select(it->loc);
        }
        return;
    }
    if (s_page == 3) {
        solar_kick();
        toast("REFRESH");
        weather_redraw();
        return;
    }
    open_weather_keypad();
}

void weather_long_press(void)
{
    s_nav_ms = now_ms();
    if (s_page == 5 && s_loc_cur >= 2) {
        storage_wxlist_t *l = wxlist();
        int idx = s_loc_cur - 2;
        if (l && idx < (int)l->count) {
            loc_delete(idx);
            toast(tr("Deleted"));
            weather_redraw();
            return;
        }
    }
    app_back();
}

void weather_refresh(void)
{
    weather_start(true);
    solar_kick();
    weather_redraw();
}

void weather_location_changed(void)
{
    s_wx_state = 0;
    s_wx_ms = 0;
    s_wx_cached_old = false;
    ++s_wx_gen;
    s_wx_dirty = true;
}

float weather_lat(void) { return s_lat; }

float weather_lon(void) { return s_lon; }

bool weather_now_line(char *out, size_t n)
{
    if (out && n > 0) {
        out[0] = '\0';
    }
    if (!out || n == 0 || s_wx_state != 1 || s_wx_ms == 0 || !s_temp[0]) {
        return false;
    }
    if ((uint32_t)(now_ms() - s_wx_ms) >= WX_STALE_MS) {
        return false;
    }
    if (s_cond[0]) {
        snprintf(out, n, "%s  %s", s_temp, s_cond);
    } else {
        snprintf(out, n, "%s", s_temp);
    }
    return true;
}

void weather_shoot_now(void)
{
    s_shoot_ms = now_ms();
    s_shoot_fire = true;
}

void weather_poll(void)
{
    geo_poll();
    if (s_shoot_fire) {
        s_shoot_fire = false;
        s_view.shoot_frame = s_frame + 1;
        s_view.shoot_valid = true;
    }
    if (s_view.shoot_valid && s_frame > s_view.shoot_frame + 20) {
        s_view.shoot_valid = false;
    }
    if (s_wx_pending && !s_wx_running) {
        s_wx_pending = false;
        weather_start(true);
    }
    if (s_hmi == HMI_WEATHER && !s_wx_running) {
        /* 위치 변경 등으로 이전 요청이 버려졌으면 새 gen 으로 다시 요청 */
        if (s_wx_state == 0) {
            weather_start(false);
        } else if (s_wx_state == 1 && s_wx_cached_old) {
            weather_start(false);    /* 20 s retry of a legacy cache */
        }
    }
    if (s_hmi == HMI_WEATHER) {
        uint32_t nm = now_ms();
        if (s_page == 0 && s_wx_state == 1 && s_anim_on) {
            /* 2.2.10: NOW sky strip (y 18..80) at ~60 fps dirty-rect only */
            if ((uint32_t)(nm - s_anim_ms) >= 16u) {
                s_anim_ms = nm;
                ++s_frame;
                ui_weather_sky_redraw(&s_view, s_frame);
            }
            /* one full redraw per second for the top-bar clock */
            if ((uint32_t)(nm - s_clock_ms) >= 1000u) {
                s_clock_ms = nm;
                weather_redraw();
            }
        } else if (s_page == 0 && s_wx_state != 1 && s_anim_on) {
            if ((uint32_t)(nm - s_anim_ms) >= 120u) {
                s_anim_ms = nm;
                ++s_frame;
                ui_weather_icon_redraw(s_wx_state, s_page, s_code, s_frame);
            }
        }
    }
    if (s_wx_dirty) {
        s_wx_dirty = false;
        if (s_hmi == HMI_WEATHER) {
            weather_redraw();
        }
    }
}
