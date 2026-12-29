/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Extras > Where?  — compact offline DX map (320x170)
 *
 *   map box (x 6..212, y 20..120):
 *     - coarse continent outlines (offline, equirectangular)
 *     - day/night terminator curve (solar declination + subsolar longitude)
 *     - great-circle arc receiver -> matched EiBi transmitter site
 *     - receiver marker (accent) and transmitter marker (secondary accent)
 *   right column (x 218..314):
 *     - station / ITU + site code, distance (km) and bearing (deg)
 *     - NOAA SFI / Kp strip
 *
 * Offline-safe: without a matching EiBi database entry the screen still draws
 * the map, the grey line and cached SFI/Kp, with a NO MATCH note.
 *
 * This source file is licensed under the MIT License.
 */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include <math.h>

#include "display.h"
#include "ui.h"
#include "ui_int.h"
#include "ui_shell.h"
#include "app.h"
#include "hmi.h"
#include "eibi.h"
#include "solar.h"
#include "weather.h"
#include "dx_math.h"
#include "ui_where_sites.h"
#include "lang.h"

#define WX_X 6
#define WX_Y 20
#define WX_W 206
#define WX_H 100

static eibi_entry_t s_ent[8];
static int s_ent_n;
static uint16_t s_ent_freq;
static int64_t s_ent_utc_min = -1;
static int s_cur;

/* 사이트 좌표 조회: (ITU, site) → 표. 없으면 NULL. */
static const where_site_t *site_lookup(const char *itu, const char *site)
{
    if (!itu || !itu[0] || !site || !site[0]) {
        return NULL;
    }
    for (int i = 0; i < WHERE_SITE_COUNT; ++i) {
        if (strcasecmp(WHERE_SITES[i].itu, itu) == 0 &&
            strcasecmp(WHERE_SITES[i].site, site) == 0) {
            return &WHERE_SITES[i];
        }
    }
    /* 사이트 코드가 없거나 낯설면 ITU 국가 대표 좌표로 근사하지 않고
       '좌표 없음' 으로 둔다 (틀린 위치를 그리느니 안 그린다). */
    return NULL;
}

static void where_reload(int force)
{
    int64_t utc = eibi_utc_now();
    uint16_t f = (uint16_t)(s_ui.freq_hz / 1000);
    if (!force && f == s_ent_freq && utc / 60 == s_ent_utc_min) {
        return;
    }
    s_ent_freq = f;
    s_ent_utc_min = utc / 60;
    s_ent_n = 0;
    if (utc > 0) {
        s_ent_n = eibi_lookup_entries(f, utc, s_ent, 8);
    }
    if (s_cur >= s_ent_n) {
        s_cur = 0;
    }
}

static int map_x(float lon)
{
    return WX_X + (int)(dx_map_x((double)lon, (double)WX_W) + 0.5);
}

static int map_y(float lat)
{
    return WX_Y + (int)(dx_map_y((double)lat, (double)WX_H) + 0.5);
}

/* 대륙 외곽선 (거친 폴리라인, 위도/경도). 오프라인 내장. */
typedef struct {
    const int16_t *pts;   /* [lat, lon] pairs (deg) */
    uint8_t n;
} map_line_t;

static const int16_t LINE_NA[] = {
    71,-156, 70,-140, 68,-110, 60,-94, 58,-78, 50,-56, 45,-64, 38,-75, 30,-81,
    25,-80, 22,-90, 18,-96, 16,-92, 10,-84, 8,-77, 9,-79, 13,-87, 16,-100, 22,-106,
    30,-116, 40,-124, 48,-128, 58,-138, 62,-150, 66,-166
};
static const int16_t LINE_SA[] = {
    11,-75, 10,-66, 6,-60, 0,-50, -5,-35, -12,-38, -23,-43, -30,-50, -40,-62,
    -50,-69, -55,-73, -50,-75, -38,-73, -20,-70, -10,-78, 0,-80, 8,-78
};
static const int16_t LINE_AF[] = {
    35,-6, 37,10, 33,12, 31,32, 12,44, 12,51, 2,45, -10,40, -25,35, -34,26,
    -34,18, -22,14, -8,13, 5,9, 15,-17, 28,-13, 33,-8
};
static const int16_t LINE_EU[] = {
    71,28, 68,45, 65,60, 55,68, 48,60, 45,38, 42,28, 37,15, 40,0, 44,-9, 48,-4,
    55,-2, 58,5, 62,6, 70,20
};
static const int16_t LINE_AS[] = {
    68,60, 70,100, 72,140, 68,170, 60,164, 52,142, 42,132, 35,128, 30,122, 22,114,
    10,105, 8,100, 16,94, 22,90, 20,80, 8,78, 24,68, 26,56, 36,48, 42,42, 48,52,
    56,58, 62,60, 68,60
};
static const int16_t LINE_AU[] = {
    -12,131, -18,142, -27,153, -38,146, -39,140, -32,115, -22,114, -16,124
};
static const int16_t LINE_GL[] = {
    60,-45, 70,-50, 82,-38, 80,-18, 72,-22, 62,-42, 60,-45
};

static const map_line_t MAP_LINES[] = {
    { LINE_NA, (uint8_t)(sizeof(LINE_NA) / 2) },
    { LINE_SA, (uint8_t)(sizeof(LINE_SA) / 2) },
    { LINE_AF, (uint8_t)(sizeof(LINE_AF) / 2) },
    { LINE_EU, (uint8_t)(sizeof(LINE_EU) / 2) },
    { LINE_AS, (uint8_t)(sizeof(LINE_AS) / 2) },
    { LINE_AU, (uint8_t)(sizeof(LINE_AU) / 2) },
    { LINE_GL, (uint8_t)(sizeof(LINE_GL) / 2) },
};
#define MAP_LINE_COUNT ((int)(sizeof(MAP_LINES) / sizeof(MAP_LINES[0])))

static void draw_map_lines(void)
{
    for (int i = 0; i < MAP_LINE_COUNT; ++i) {
        const map_line_t *l = &MAP_LINES[i];
        for (int k = 0; k + 1 < l->n; ++k) {
            int lat1 = l->pts[k * 2], lon1 = l->pts[k * 2 + 1];
            int lat2 = l->pts[k * 2 + 2], lon2 = l->pts[k * 2 + 3];
            int dlon = lon2 - lon1;
            if (dlon > 180) { lon2 -= 360; }
            if (dlon < -180) { lon2 += 360; }
            display_draw_line((int16_t)map_x((float)lon1), (int16_t)map_y((float)lat1),
                              (int16_t)map_x((float)lon2), (int16_t)map_y((float)lat2),
                              UI_LINE);
        }
    }
}

static void draw_terminator(double subsolar_lon, double decl)
{
    int prev_x = 0, prev_y = 0;
    bool have_prev = false;
    for (int lon = -180; lon <= 180; lon += 4) {
        double lat = dx_terminator_lat_deg((double)lon, subsolar_lon, decl);
        int x = map_x((float)lon);
        int y = map_y((float)lat);
        if (y < WX_Y) { y = WX_Y; }
        if (y > WX_Y + WX_H) { y = WX_Y + WX_H; }
        if (have_prev) {
            display_draw_line((int16_t)prev_x, (int16_t)prev_y, (int16_t)x,
                              (int16_t)y, UI_WARN);
        }
        prev_x = x;
        prev_y = y;
        have_prev = true;
    }
}

void ui_draw_where(int cursor, int count, const char *name, int matched,
                   const char *place, float tx_lat, float tx_lon,
                   int have_tx, int dirty)
{
    (void)dirty;
    display_fill_screen(UI_BG);

    char right[16];
    if (count > 1 && matched) {
        snprintf(right, sizeof(right), "%d/%d", cursor + 1, count);
    } else {
        right[0] = '\0';
    }
    ui_topbar_draw(tr("Where?"), right[0] ? right : (const char *)tr("DX map"));

    /* ---- 지도 상자 ---- */
    display_fill_round_rect(WX_X, WX_Y, WX_W, WX_H, 8, UI_PANEL);
    display_draw_round_rect(WX_X, WX_Y, WX_W, WX_H, 8, UI_LINE);
    display_set_clip(WX_X + 1, WX_Y + 1, WX_W - 2, WX_H - 2);

    draw_map_lines();

    /* 회색선(주야 경계) */
    double utc = (double)eibi_utc_now();
    if (utc < 0) {
        utc = 0;
    }
    double utc_hours = fmod(utc, 86400.0) / 3600.0;
    int64_t days = (int64_t)(utc / 86400.0);
    int yy, mm, dd;
    civil_from_days(days, &yy, &mm, &dd);
    int doy = (int)(days - days_from_civil(yy, 1, 1)) + 1;
    if (doy < 1) { doy = 1; }
    if (doy > 366) { doy = 366; }
    double decl = dx_solar_decl_deg(doy);
    double sub_lon = dx_subsolar_lon_deg(utc_hours);
    draw_terminator(sub_lon, decl);

    /* 수신지 → 송신지 대권 호 */
    float rx_lat = weather_lat();
    float rx_lon = weather_lon();
    if (s_clock_set && have_tx) {
        const int SEG = 28;
        int pxl = 0, pyl = 0;
        bool hp = false;
        for (int i = 0; i <= SEG; ++i) {
            double f = (double)i / (double)SEG;
            double la, lo;
            dx_gc_point((double)rx_lat, (double)rx_lon, (double)tx_lat,
                        (double)tx_lon, f, &la, &lo);
            int x = map_x((float)lo);
            int y = map_y((float)la);
            if (hp) {
                display_draw_line((int16_t)pxl, (int16_t)pyl, (int16_t)x,
                                  (int16_t)y, UI_ACC);
            }
            pxl = x;
            pyl = y;
            hp = true;
        }
    }

    /* 수신지 마커 (초록 점) */
    if (s_clock_set) {
        int rx = map_x(rx_lon);
        int ry = map_y(rx_lat);
        display_fill_circle((int16_t)rx, (int16_t)ry, 3, UI_ACC);
        display_fill_circle((int16_t)rx, (int16_t)ry, 1, UI_BG);
    }
    /* 송신지 마커 (보조색 점 + 고리) */
    if (have_tx) {
        int tx = map_x(tx_lon);
        int ty = map_y(tx_lat);
        display_draw_circle((int16_t)tx, (int16_t)ty, 5, UI_ACCENT_ALT);
        display_fill_circle((int16_t)tx, (int16_t)ty, 2, UI_ACCENT_ALT);
    }
    display_clear_clip();

    /* 밤/낮 표시 점 (회색선 색) */
    display_draw_text(WX_X + 4, WX_Y + WX_H - 11, tr("grey line"),
                      DISPLAY_FONT_TINY, UI_WARN, UI_PANEL, DISPLAY_DATUM_TL);

    /* ---- 오른쪽 정보 ---- */
    int rx0 = 218;
    int maxw = UI_W - rx0 - 6;
    char line[64];
    if (matched && name && name[0]) {
        fit_text(line, sizeof(line), name, DISPLAY_FONT_SMALL, maxw);
        display_draw_text((int16_t)rx0, 22, line, DISPLAY_FONT_SMALL, UI_ACC_HI,
                          UI_BG, DISPLAY_DATUM_TL);
        if (s_ent_n > 0 && s_cur >= 0 && s_cur < s_ent_n) {
            const eibi_entry_t *e = &s_ent[s_cur];
            snprintf(line, sizeof(line), "%s %s", e->itu, e->site);
            display_draw_text((int16_t)rx0, 40, line, DISPLAY_FONT_TINY,
                              UI_MUTED, UI_BG, DISPLAY_DATUM_TL);
        }
        if (have_tx) {
            double km = dx_gc_distance_km((double)rx_lat, (double)rx_lon,
                                          (double)tx_lat, (double)tx_lon);
            double brg = dx_gc_bearing_deg((double)rx_lat, (double)rx_lon,
                                           (double)tx_lat, (double)tx_lon);
            snprintf(line, sizeof(line), "%.0f km", km);
            display_draw_text((int16_t)rx0, 54, line, DISPLAY_FONT_TINY, UI_FG,
                              UI_BG, DISPLAY_DATUM_TL);
            snprintf(line, sizeof(line), "BRG %.0f deg", brg);
            display_draw_text((int16_t)rx0, 66, line, DISPLAY_FONT_TINY, UI_FG,
                              UI_BG, DISPLAY_DATUM_TL);
        } else {
            display_draw_text((int16_t)rx0, 54, tr("no coordinates"),
                              DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                              DISPLAY_DATUM_TL);
        }
    } else {
        /* 구버전 EiBi DB(v2 형식 등)는 읽지 않는다: "No station match" 로
           오해하게 두지 말고 재다운로드를 안내한다. */
        bool old_db = eibi_db_old();
        fit_text(line, sizeof(line),
                 old_db ? tr("OLD DB - DOWNLOAD AGAIN")
                        : tr("No station match"),
                 DISPLAY_FONT_SMALL, maxw);
        display_draw_text((int16_t)rx0, 22, line, DISPLAY_FONT_SMALL,
                          old_db ? UI_WARN : UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TL);
        snprintf(line, sizeof(line), "%u kHz", (unsigned)(s_ui.freq_hz / 1000));
        display_draw_text((int16_t)rx0, 40, line, DISPLAY_FONT_TINY, UI_MUTED,
                          UI_BG, DISPLAY_DATUM_TL);
    }

    /* 위치 이름 */
    if (place && place[0]) {
        fit_text(line, sizeof(line), place, DISPLAY_FONT_TINY, maxw);
        display_draw_text((int16_t)rx0, 88, line, DISPLAY_FONT_TINY, UI_MUTED,
                          UI_BG, DISPLAY_DATUM_TL);
    }

    /* NOAA SFI / Kp 스트립 */
    solar_sfi_kp_line(line, sizeof(line));
    display_fill_round_rect((int16_t)rx0, 104, (uint16_t)maxw, 14, 6,
                            UI_PANEL);
    display_draw_text((int16_t)(rx0 + 4), 107, line, DISPLAY_FONT_TINY,
                      UI_ACC_HI, UI_PANEL, DISPLAY_DATUM_TL);

    /* 하단 안내 */
    display_draw_text(UI_W / 2, UI_H - 10,
                      tr("turn: station   press: refresh   hold: back"),
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

/* 현재 후보에 맞는 정보를 모아 그린다. */
void where_redraw(void)
{
    where_reload(1);
    const char *name = NULL;
    float tlat = 0, tlon = 0;
    int have_tx = 0;
    int matched = 0;
    if (s_ent_n > 0 && s_cur >= 0 && s_cur < s_ent_n) {
        const eibi_entry_t *e = &s_ent[s_cur];
        name = e->station;
        matched = 1;
        const where_site_t *st = site_lookup(e->itu, e->site);
        if (st) {
            tlat = (float)st->lat;
            tlon = (float)st->lon;
            have_tx = 1;
        }
    }
    ui_draw_where(s_cur, s_ent_n, name, matched, s_weather_location, tlat,
                  tlon, have_tx, 0);
}

void where_open(void)
{
    s_cur = 0;
    s_ent_freq = 0;
    s_hmi = HMI_WHERE;
    s_nav_ms = now_ms();
    solar_kick();
    ui_invalidate_noflush();
    where_redraw();
}

void where_move(int d)
{
    if (d == 0) {
        return;
    }
    s_nav_ms = now_ms();
    where_reload(0);
    if (s_ent_n > 1) {
        s_cur = (s_cur + d + s_ent_n) % s_ent_n;
    }
    where_redraw();
}

void where_press(void)
{
    s_nav_ms = now_ms();
    solar_kick();
    toast("REFRESH");
    where_redraw();
}

void where_back(void)
{
    shell_return();
}
