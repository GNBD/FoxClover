/*
 * SPDX-License-Identifier: MIT
 *
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Home / setup welcome / clock / weather screens.
 *
 * This source file is licensed under the MIT License.
 */
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <stdlib.h>
#include <math.h>
#include "display.h"
#include "ui.h"
#include "ui_custom.h"
#include "ui_runtime.h"
#include "eibi.h"
#include "solar.h"
#include "ui_int.h"
#include "lang.h"
#include "app.h"

void ui_draw_setup_welcome(const char *name, const char *version,
                           int step, int total, int selected)
{
    (void)name;
    (void)version;
    display_fill_screen(UI_BG);

    /* 두 가지 색 브랜드(Fox + Clover) 가운데 + 단계 표시 */
    ui_draw_brand(UI_W / 2, 6, (int)DISPLAY_FONT_SMALL, UI_BG);
    char b[16];
    snprintf(b, sizeof(b), "%d/%d", step, total);
    display_draw_text(UI_W - 12, 10, b, DISPLAY_FONT_TINY, UI_ACC_HI, UI_BG,
                      DISPLAY_DATUM_TR);
    display_fill_rect(12, 24, UI_W - 24, 1, UI_LINE);

    display_fill_round_rect(10, 34, 3, 26, 1, UI_ACC);
    display_draw_text(20, 32, "SETUP", DISPLAY_FONT_LARGE, UI_FG, UI_BG,
                      DISPLAY_DATUM_TL);

    for (int i = 0; i < 2; ++i) {
        int x = 12;
        int w = UI_W - 24;
        int y = 76 + i * 30;
        bool cur = (i == selected);
        if (cur) {
            display_fill_round_rect((int16_t)x, (int16_t)y, (uint16_t)w,
                                    26, 7, UI_PANEL);
            display_draw_text((int16_t)(x + w - 10), (int16_t)(y + 8), ">",
                              DISPLAY_FONT_TINY, UI_ACC_HI, UI_PANEL,
                              DISPLAY_DATUM_TR);
        } else {
            display_fill_rect((int16_t)x, (int16_t)(y + 26),
                              (uint16_t)w, 1, UI_LINE);
        }
        display_draw_text((int16_t)(x + 12), (int16_t)(y + 5),
                          tr(i == 0 ? "Start setup" : "Skip setup"),
                          DISPLAY_FONT_SMALL,
                          cur ? UI_FG : UI_MUTED,
                          cur ? UI_PANEL : UI_BG, DISPLAY_DATUM_TL);
    }

    display_draw_text(12, 140, "WEB SETUP", DISPLAY_FONT_TINY, UI_MUTED,
                      UI_BG, DISPLAY_DATUM_TL);
    display_draw_text(UI_W - 12, 140, "192.168.4.1", DISPLAY_FONT_TINY,
                      UI_ACC_HI, UI_BG, DISPLAY_DATUM_TR);

    display_draw_text(UI_W / 2, 154, "turn: select   press: ok",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    bar(12, 164, UI_W - 24, 2, step, total, UI_ACC);
}

void ui_draw_clock(const ui_state_t *s)
{
    (void)s;
    display_fill_screen(UI_BG);

    ui_topbar_draw("CLOCK", NULL);

    display_font_t f = DISPLAY_FONT_HERO;
    if (display_text_width(s->clock, f) > 300) {
        f = DISPLAY_FONT_DIGIT;
    }
    display_draw_text(UI_W / 2, 34, s->clock, f, UI_FG, UI_BG,
                      DISPLAY_DATUM_TC);

    if (s->date[0]) {
        display_draw_text(UI_W / 2, 104, s->date, DISPLAY_FONT_SMALL,
                          UI_ACC_HI, UI_BG, DISPLAY_DATUM_TC);
    }
    display_draw_text(UI_W / 2, 126, "LOCAL TIME", DISPLAY_FONT_TINY,
                      UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    display_draw_text(UI_W / 2, 160, "hold: settings",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

/* ------------------------------------------------------- 날씨 (2.2.10)
 * Six pages, theme-linked (cards / borders / accent / text all use the active
 * theme tokens; only the NOW sky strip y=18..80 keeps natural time/weather
 * gradient colours):
 *   0 NOW          animated sky strip + city/temp/H-L/feels + HOURLY 8 slots
 *                  + 3 tiles (FINE DUST / WIND / HUMIDITY)
 *   1 7-DAY        blue->orange temperature-range gradient bars
 *   2 DETAILS      2x3 professional cards
 *   3 SUN & SPACE  sunrise->sunset arc + Kp / F10.7 / scales / solar wind
 *   4 HF BANDS NOW MUF/LUF + 10 bands x 5-bar signal strip + verdict
 *   5 LOCATIONS    AUTO IP + Add City + up to 10 saved (y=35 start, no overlap)
 * ------------------------------------------------------------------------- */

enum { WX_SUN = 0, WX_CLOUD, WX_RAIN, WX_SNOW, WX_STORM, WX_FOG };

static int wx_kind_of(int code)
{
    if (code == 0 || code == 1) {
        return WX_SUN;
    }
    if (code == 2 || code == 3) {
        return WX_CLOUD;
    }
    if (code == 45 || code == 48) {
        return WX_FOG;
    }
    if (code >= 51 && code <= 67) {
        return (code >= 61) ? WX_RAIN : WX_CLOUD;
    }
    if (code >= 71 && code <= 77) {
        return WX_SNOW;
    }
    if (code >= 80 && code <= 82) {
        return WX_RAIN;
    }
    if (code >= 85 && code <= 86) {
        return WX_SNOW;
    }
    if (code >= 95) {
        return WX_STORM;
    }
    return WX_CLOUD;
}

static uint16_t wx_rgb(int r, int g, int b)
{
    return (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3));
}

/* display_draw_rgb565() is a raw blit into the PSRAM display sprite (same
 * format display_read_rect() returns): LovyanGFX stores 16-bit sprite pixels
 * as swap565_t, i.e. the byte-swapped (big-endian) form of a logical RGB565
 * colour.  A host-order RGB565 cache pushed without this swap reaches the
 * panel byte-swapped (blue sky turns into pink / green stripes), so every colour
 * written into the sky gradient cache goes through wx_swap565(). */
static uint16_t wx_swap565(uint16_t rgb565)
{
    return (uint16_t)(((rgb565 & 0x00FFu) << 8) | ((rgb565 & 0xFF00u) >> 8));
}

/* local time from the top-bar clock ("HH:MM") in minutes, else noon */
static int wx_now_minutes(void)
{
    int h = 12, m = 0;
    if (s_ui.clock[0] && sscanf(s_ui.clock, "%d:%d", &h, &m) == 2) {
        if (h < 0 || h > 23 || m < 0 || m > 59) {
            h = 12;
            m = 0;
        }
    }
    return h * 60 + m;
}

static void wx_hint(const char *s)
{
    display_draw_text((int16_t)(UI_W / 2), UI_H - 10, s, DISPLAY_FONT_TINY,
                      UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

/* ---------------------------------------------------------- sky strip */
#define SKY_X 4
#define SKY_Y 18
#define SKY_W 312
#define SKY_H 63

static uint16_t *s_sky_cache;      /* PSRAM: SKY_W x SKY_H swap565 gradient words */
static int       s_sky_key = -1;
/* centre of the open gap between the hero temperature (left) and the
   condition / H-L / feels block (right), inside the sky strip y 18..80 */
#define WX_ICON_X 150

static bool wx_is_night(const wx_view_t *v)
{
    if (v && v->is_day >= 0) {
        return v->is_day == 0;
    }
    int m = wx_now_minutes();
    return (m < 7 * 60 || m >= 18 * 60);
}

static void wx_sky_palette(const wx_view_t *v, int *rtop, int *gtop, int *btop,
                           int *rbot, int *gbot, int *bbot, int *key)
{
    int kind = wx_kind_of(v ? v->code : 0);
    bool night = wx_is_night(v);
    int k = (night ? 0 : 16) | kind;
    *key = k;
    if (night) {
        *rtop = 8; *gtop = 10; *btop = 34;
        *rbot = 40; *gbot = 34; *bbot = 86;
        return;
    }
    if (kind == WX_RAIN || kind == WX_STORM || kind == WX_FOG) {
        *rtop = 46; *gtop = 58; *btop = 90;
        *rbot = 100; *gbot = 110; *bbot = 142;
    } else if (kind == WX_SNOW) {
        *rtop = 88; *gtop = 112; *btop = 160;
        *rbot = 172; *gbot = 188; *bbot = 224;
    } else if (kind == WX_CLOUD) {
        *rtop = 56; *gtop = 96; *btop = 162;
        *rbot = 144; *gbot = 172; *bbot = 220;
    } else {
        *rtop = 32; *gtop = 96; *btop = 194;
        *rbot = 132; *gbot = 188; *bbot = 246;
    }
}

static uint16_t wx_sky_color_at(const wx_view_t *v, int y)
{
    int rt, gt, bt, rb, gb, bb2, key;
    wx_sky_palette(v, &rt, &gt, &bt, &rb, &gb, &bb2, &key);
    int band = (y - SKY_Y) / 8;
    if (band < 0) band = 0;
    if (band > 7) band = 7;
    int r = rt + (rb - rt) * band / 7;
    int g = gt + (gb - gt) * band / 7;
    int b = bt + (bb2 - bt) * band / 7;
    return wx_rgb(r, g, b);
}

static bool wx_sky_build_cache(const wx_view_t *v)
{
    int rt, gt, bt, rb, gb, bb2, key;
    wx_sky_palette(v, &rt, &gt, &bt, &rb, &gb, &bb2, &key);
    if (!s_sky_cache) {
        s_sky_cache = (uint16_t *)heap_caps_malloc(
            (size_t)SKY_W * SKY_H * 2u,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_sky_cache) {
            return false;
        }
        s_sky_key = -1;
    }
    if (s_sky_key == key) {
        return true;
    }
    for (int y = 0; y < SKY_H; ++y) {
        int band = y / 8;
        if (band > 7) band = 7;
        uint16_t c = wx_swap565(wx_rgb(rt + (rb - rt) * band / 7,
                                      gt + (gb - gt) * band / 7,
                                      bt + (bb2 - bt) * band / 7));
        uint16_t *row = s_sky_cache + (size_t)y * SKY_W;
        for (int x = 0; x < SKY_W; ++x) {
            row[x] = c;
        }
    }
    s_sky_key = key;
    return true;
}

static void wx_cloud(int x, int y, int w, uint16_t col)
{
    display_fill_round_rect((int16_t)x, (int16_t)(y + 5), (uint16_t)w, 12, 6, col);
    display_fill_round_rect((int16_t)(x + w * 22 / 100), (int16_t)y,
                            (uint16_t)(w * 50 / 100), 14, 7, col);
}

static void wx_sky_base(const wx_view_t *v)
{
    display_fill_rect(0, SKY_Y, UI_W, SKY_H, UI_BG);
    if (wx_sky_build_cache(v)) {
        display_draw_rgb565(SKY_X, SKY_Y, SKY_W, SKY_H, s_sky_cache);
    } else {
        for (int i = 0; i < 8; ++i) {
            int y = SKY_Y + i * 8;
            int h = (i == 7) ? (SKY_Y + SKY_H - y) : 8;
            display_fill_rect(SKY_X, (int16_t)y, SKY_W, (uint16_t)h,
                              wx_sky_color_at(v, y + 4));
        }
    }
}

static void wx_sky_meteor(int cyc, int seed)
{
    int sx = 60 + (seed * 67) % 170 + cyc * 7;
    int sy = 26 + (seed * 23) % 20 + cyc * 2;
    display_draw_line((int16_t)sx, (int16_t)sy, (int16_t)(sx - 22),
                      (int16_t)(sy - 8), 0xFFFF);
    display_draw_line((int16_t)sx, (int16_t)(sy + 1), (int16_t)(sx - 14),
                      (int16_t)(sy - 4), 0xBD7E);
    display_fill_rect((int16_t)(sx - 1), (int16_t)(sy - 1), 3, 3, 0xFFFF);
}

static void wx_sky_anim(const wx_view_t *v, int frame)
{
    if (frame < 0) {
        frame = 0;
    }
    int kind = wx_kind_of(v ? v->code : 0);
    bool night = wx_is_night(v);
    display_set_clip(SKY_X, SKY_Y, SKY_W, SKY_H);

    if (night && (kind == WX_SUN || kind == WX_CLOUD)) {
        /* 15 stars: each holds a spot ~5 s then jumps (staggered) */
        for (int i = 1; i <= 15; ++i) {
            int cyc = (frame + i * 20) / 300;
            unsigned h = (unsigned)cyc * 104729u + (unsigned)i * 7919u;
            int x = SKY_X + 2 + (int)(h % (SKY_W - 4));
            int y = 22 + (int)((h >> 8) % 50u);
            display_fill_rect((int16_t)x, (int16_t)y, 1, 1, 0xFFFF);
        }
        /* moon sits in the open centre gap, clear of the left temperature
           and the right-aligned condition / H-L / feels block */
        display_fill_circle(WX_ICON_X, 46, 11, wx_rgb(242, 240, 218));
        display_fill_circle(WX_ICON_X + 7, 42, 9, wx_sky_color_at(v, 42));
        /* one shooting star every ~10 s, 14 frames long */
        int cyc = frame % 600;
        if (cyc < 14) {
            wx_sky_meteor(cyc, frame / 600);
        }
    } else if (!night && kind == WX_SUN) {
        /* sun in the open centre gap (never behind the white H/L text) */
        display_fill_circle(WX_ICON_X, 49, 15, wx_rgb(255, 224, 140));
        display_fill_circle(WX_ICON_X, 49, 11, wx_rgb(255, 214, 120));
        display_fill_circle(WX_ICON_X, 49, 7, wx_rgb(255, 240, 190));
    }
    if (v && v->shoot_valid && frame >= v->shoot_frame &&
        frame < v->shoot_frame + 14) {
        wx_sky_meteor(frame - v->shoot_frame, frame / 600 + 7);
    }

    if (kind == WX_CLOUD || kind == WX_RAIN || kind == WX_SNOW ||
        kind == WX_STORM) {
        int drift = (frame / 12) % 56;
        uint16_t col = night ? wx_rgb(58, 62, 96)
                     : ((kind == WX_STORM) ? wx_rgb(86, 94, 122)
                                           : wx_rgb(234, 240, 252));
        wx_cloud(-36 + drift, 24, 84, col);
        wx_cloud(140 + drift / 2, 20, 70, col);
        wx_cloud(238 - drift / 3, 38, 76, col);
    }
    if (kind == WX_RAIN || kind == WX_STORM) {
        uint16_t sky = wx_rgb(110, 190, 248);
        for (int i = 1; i <= 32; ++i) {
            int x = SKY_X + ((i * 37) % (SKY_W - 4)) + 2;
            int y0 = (i * 19) % 34;
            int vv = 7 + (i % 4) * 2;
            int y = 44 + ((y0 + (frame * vv) / 8) % 34);
            display_draw_line((int16_t)x, (int16_t)y, (int16_t)(x - 2),
                              (int16_t)(y + 6), sky);
        }
        if (kind == WX_STORM && (frame % 120) < 8) {
            uint16_t gold = wx_rgb(255, 214, 120);
            display_draw_line(170, 48, 161, 64, gold);
            display_draw_line(161, 64, 172, 64, gold);
            display_draw_line(172, 64, 163, 78, gold);
        }
    } else if (kind == WX_SNOW) {
        for (int i = 1; i <= 24; ++i) {
            int x0 = (i * 43) % (SKY_W - 8) + SKY_X + 2;
            int y0 = (i * 17) % 36;
            int vv = 1 + (i % 3);
            int y = 42 + ((y0 + (frame * vv) / 8) % 36);
            int x = x0 + (int)(sinf(((float)frame * 0.06f + (float)i) * 0.35f) * 4.0f);
            display_fill_rect((int16_t)x, (int16_t)y, 3, 3, 0xFFFF);
        }
    } else if (kind == WX_FOG) {
        uint16_t fog = wx_rgb(206, 214, 236);
        for (int i = 0; i < 3; ++i) {
            int off = (((frame / 3) * 2 + i * 22) % 44) - 22;
            display_fill_rect((int16_t)(10 + off), (int16_t)(48 + i * 11),
                              300, 4, fog);
        }
    }
    display_clear_clip();
}

static void wx_sky_overlay(const wx_view_t *v, const char *place)
{
    int rt, gt, bt, rb, gb, bb2, key;
    wx_sky_palette(v, &rt, &gt, &bt, &rb, &gb, &bb2, &key);
    int mr_ = (rt + rb) / 2, mg_ = (gt + gb) / 2, mb_ = (bt + bb2) / 2;
    int lum = (mr_ * 30 + mg_ * 59 + mb_ * 11) / 100;
    uint16_t fg = (lum > 150) ? 0x08A3 : 0xFFFF;
    uint16_t sub = (lum > 150) ? 0x18C3 : 0xD6FE;

    char pl[48];
    fit_text(pl, sizeof(pl), (place && place[0]) ? place : "SEOUL",
             DISPLAY_FONT_TINY, 150);
    display_draw_text_alpha(14, 24, pl, DISPLAY_FONT_TINY, fg,
                            DISPLAY_DATUM_TL);
    char tb2[16];
    if (v && v->has_temp) {
        snprintf(tb2, sizeof(tb2), "%d°", (int)lroundf(v->temp_c));
    } else {
        snprintf(tb2, sizeof(tb2), "--°");
    }
    /* temp big (LARGE = 32 px) at left */
    display_draw_text_alpha(14, 42, tb2, DISPLAY_FONT_LARGE, fg,
                            DISPLAY_DATUM_TL);
    char cb[40];
    fit_text(cb, sizeof(cb), (v && v->cond[0]) ? tr(v->cond) : "", DISPLAY_FONT_SMALL,
             140);
    display_draw_text_alpha(308, 26, cb, DISPLAY_FONT_SMALL, fg,
                            DISPLAY_DATUM_TR);
    char hl[40] = "";
    int tmax = -999, tmin = 999;
    if (v) {
        for (int i = 0; i < v->nd; ++i) {
            if (v->days[i].tmax > tmax) tmax = v->days[i].tmax;
            if (v->days[i].tmin < tmin) tmin = v->days[i].tmin;
        }
    }
    if (tmax == -999) {
        tmax = 0;
        tmin = 0;
    }
    snprintf(hl, sizeof(hl), "H %d°  L %d°", tmax, tmin);
    display_draw_text_alpha(308, 42, hl, DISPLAY_FONT_TINY, sub,
                            DISPLAY_DATUM_TR);
    if (v && v->has_feels) {
        snprintf(hl, sizeof(hl), "feels %d°", (int)lroundf(v->feels_c));
    } else {
        snprintf(hl, sizeof(hl), "feels --");
    }
    display_draw_text_alpha(308, 53, hl, DISPLAY_FONT_TINY, sub,
                            DISPLAY_DATUM_TR);
    display_draw_round_rect(SKY_X, SKY_Y, SKY_W, SKY_H, 9, UI_LINE);
}

/* Redraw only the NOW sky strip (dirty rect y=18..80) for a 60 fps frame. */
void ui_weather_sky_redraw(const wx_view_t *v, int frame)
{
    wx_sky_base(v);
    wx_sky_anim(v, frame);
    wx_sky_overlay(v, weather_place());
    display_flush();
}

static const char *wx_dir8(int deg)
{
    static const char *const d[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    int i = (int)((((deg % 360) + 360 + 22) / 45) % 8);
    return d[i];
}

static const char *wx_dust_grade(float pm25, uint16_t *col)
{
    if (pm25 <= 15.0f) {
        *col = UI_ACC_HI;
        return tr("GOOD");
    }
    if (pm25 <= 35.0f) {
        *col = UI_GOLD;
        return tr("FAIR");
    }
    if (pm25 <= 75.0f) {
        *col = UI_RED;
        return tr("BAD");
    }
    *col = UI_RED;
    return tr("VERY BAD");
}

/* 2.2.11: the FINE DUST card shows the US AQI number, so its grade must use
 * the US AQI bands (0-50 GOOD, 51-100 FAIR, 101-150 BAD, 151+ VERY BAD).
 * PM2.5 bands stay as the fallback when no AQI value is available. */
static const char *wx_dust_grade_auto(uint16_t *col)
{
    if (solar_have_aqi()) {
        float a = solar_us_aqi();
        if (a <= 50.0f) {
            *col = UI_ACC_HI;
            return tr("GOOD");
        }
        if (a <= 100.0f) {
            *col = UI_GOLD;
            return tr("FAIR");
        }
        if (a <= 150.0f) {
            *col = UI_RED;
            return tr("BAD");
        }
        *col = UI_RED;
        return tr("VERY BAD");
    }
    return wx_dust_grade(solar_pm25(), col);
}

static const char *wx_cond_short(int code)
{
    switch (wx_kind_of(code)) {
    case WX_SUN:   return tr("CLEAR");
    case WX_RAIN:  return tr("RAIN");
    case WX_SNOW:  return tr("SNOW");
    case WX_STORM: return tr("STORM");
    case WX_FOG:   return tr("FOG");
    default:       return tr("CLOUDY");
    }
}

/* ---------------------------------------------------------- NOW body */
static void wx_now_body(const wx_view_t *v)
{
    /* HOURLY card: 8 slots */
    panel(6, 84, 308, 40, 9, UI_PANEL, UI_LINE);
    display_draw_text(16, 87, tr("HOURLY"), DISPLAY_FONT_TINY, UI_MUTED,
                      UI_PANEL, DISPLAY_DATUM_TL);
    for (int i = 0; i < WX_HOURS_VIEW; ++i) {
        int cx = 34 + i * 36;
        if (i < v->nh) {
            const wx_hour_t *h = &v->hours[i];
            char t[8];
            if (i == 0) {
                snprintf(t, sizeof(t), "%s", tr("Now"));
            } else {
                snprintf(t, sizeof(t), "%s", h->hm);
            }
            display_draw_text((int16_t)cx, 97, t, DISPLAY_FONT_TINY, UI_FG,
                              UI_PANEL, DISPLAY_DATUM_TC);
            uint16_t dc = (h->precip_pct >= 50) ? UI_BLUE
                        : (h->precip_pct >= 20) ? UI_ACCENT_ALT : UI_GOLD;
            display_fill_circle((int16_t)cx, 110, 3, dc);
            snprintf(t, sizeof(t), "%d°", (int)lroundf(h->temp_c));
            display_draw_text((int16_t)cx, 113, t, DISPLAY_FONT_TINY, UI_FG,
                              UI_PANEL, DISPLAY_DATUM_TC);
        } else {
            display_draw_text((int16_t)cx, 102, "--", DISPLAY_FONT_TINY,
                              UI_LINE, UI_PANEL, DISPLAY_DATUM_TC);
        }
    }

    /* bottom tiles: FINE DUST / WIND / HUMIDITY */
    struct { const char *label; char val[32]; uint16_t col; } tl[3];
    uint16_t gc = UI_MUTED;
    bool hpm = solar_have_pm();
    if (hpm) {
        const char *g = wx_dust_grade_auto(&gc);
        if (solar_have_aqi()) {
            snprintf(tl[0].val, sizeof(tl[0].val), "%s  AQI %d", g,
                     (int)lroundf(solar_us_aqi()));
        } else {
            snprintf(tl[0].val, sizeof(tl[0].val), "%s  PM2.5 %d", g,
                     (int)lroundf(solar_pm25()));
        }
        tl[0].col = gc;
    } else {
        snprintf(tl[0].val, sizeof(tl[0].val), "--");
        tl[0].col = UI_MUTED;
    }
    tl[0].label = tr("FINE DUST");
    if (v->has_wind) {
        snprintf(tl[1].val, sizeof(tl[1].val), "%d km/h %s",
                 (int)lroundf(v->wind_ms * 3.6f),
                 v->has_deg ? wx_dir8(v->wind_deg) : "");
        tl[1].col = UI_ACC_HI;
    } else {
        snprintf(tl[1].val, sizeof(tl[1].val), "--");
        tl[1].col = UI_MUTED;
    }
    tl[1].label = tr("WIND");
    if (v->has_hum) {
        if (v->has_dew) {
            snprintf(tl[2].val, sizeof(tl[2].val), "%d%%  dew %d°",
                     (int)lroundf(v->hum_pct), (int)lroundf(v->dew_c));
        } else {
            snprintf(tl[2].val, sizeof(tl[2].val), "%d%%",
                     (int)lroundf(v->hum_pct));
        }
        tl[2].col = UI_BLUE;
    } else {
        snprintf(tl[2].val, sizeof(tl[2].val), "--");
        tl[2].col = UI_MUTED;
    }
    tl[2].label = tr("HUMIDITY");

    static const int tx[3] = { 8, 111, 214 };
    for (int i = 0; i < 3; ++i) {
        int x = tx[i];
        panel(x, 127, 98, 28, 8, UI_PANEL, UI_LINE);
        char lb[20];
        fit_text(lb, sizeof(lb), tl[i].label, DISPLAY_FONT_TINY, 84);
        display_draw_text((int16_t)(x + 8), 130, lb, DISPLAY_FONT_TINY,
                          UI_MUTED, UI_PANEL, DISPLAY_DATUM_TL);
        char vb[32];
        fit_text(vb, sizeof(vb), tl[i].val, DISPLAY_FONT_TINY, 84);
        display_draw_text((int16_t)(x + 8), 141, vb, DISPLAY_FONT_TINY,
                          tl[i].col, UI_PANEL, DISPLAY_DATUM_TL);
    }
}

/* ---------------------------------------------------------- 7-DAY */
static void wx_days_page(const wx_view_t *v)
{
    if (!v || v->nd <= 0) {
        display_draw_text((int16_t)(UI_W / 2), 82, tr("NO FORECAST"),
                          DISPLAY_FONT_SMALL, UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TC);
        return;
    }
    int nd = v->nd > WX_DAYS_VIEW ? WX_DAYS_VIEW : v->nd;
    float lo = 999, hi = -999;
    for (int i = 0; i < nd; ++i) {
        if (v->days[i].tmin < lo) lo = (float)v->days[i].tmin;
        if (v->days[i].tmax > hi) hi = (float)v->days[i].tmax;
    }
    if (hi - lo < 2.0f) {
        hi = lo + 2.0f;
    }
    panel(6, 22, 308, 134, 10, UI_PANEL, UI_LINE);
    for (int i = 0; i < nd; ++i) {
        const wx_day_t *d = &v->days[i];
        int y = 28 + i * 18;
        char lb[12];
        if (i == 0) {
            snprintf(lb, sizeof(lb), "%s", tr("TODAY"));
        } else {
            snprintf(lb, sizeof(lb), "%s", d->day);
        }
        display_draw_text(14, (int16_t)(y + 3), lb, DISPLAY_FONT_TINY,
                          (i == 0) ? UI_ACC_HI : UI_FG, UI_PANEL,
                          DISPLAY_DATUM_TL);
        char cb[16];
        fit_text(cb, sizeof(cb), wx_cond_short(d->code), DISPLAY_FONT_TINY, 58);
        display_draw_text(54, (int16_t)(y + 3), cb, DISPLAY_FONT_TINY,
                          UI_MUTED, UI_PANEL, DISPLAY_DATUM_TL);
        char pb[12];
        if (d->rain >= 0) {
            snprintf(pb, sizeof(pb), "%d%%", d->rain);
        } else {
            snprintf(pb, sizeof(pb), "--");
        }
        display_draw_text(146, (int16_t)(y + 3), pb, DISPLAY_FONT_TINY,
                          UI_BLUE, UI_PANEL, DISPLAY_DATUM_TR);
        /* temperature-range bar: blue -> orange gradient */
        const int bx = 154, bw = 78;
        display_fill_round_rect((int16_t)bx, (int16_t)(y + 5), (uint16_t)bw, 5,
                                2, UI_TRACK);
        int x1 = bx + (int)(bw * ((float)d->tmin - lo) / (hi - lo));
        int x2 = bx + (int)(bw * ((float)d->tmax - lo) / (hi - lo));
        if (x2 - x1 < 5) {
            x2 = x1 + 5;
        }
        if (x2 > bx + bw) {
            x2 = bx + bw;
        }
        int segs = (x2 - x1) / 6;
        if (segs < 1) {
            segs = 1;
        }
        for (int sg = 0; sg < segs; ++sg) {
            float t = (segs == 1) ? 0.5f : (float)sg / (float)(segs - 1);
            int r = 90 + (int)(165 * t);
            int g = 195 - (int)(45 * t);
            int b = 248 - (int)(190 * t);
            int sx = x1 + sg * 6;
            if (sx + 6 > bx + bw) {
                break;
            }
            display_fill_round_rect((int16_t)sx, (int16_t)(y + 5), 6, 5, 2,
                                    wx_rgb(r, g, b));
        }
        char tb[16];
        snprintf(tb, sizeof(tb), "%d°/%d°", d->tmin, d->tmax);
        display_draw_text(306, (int16_t)(y + 3), tb, DISPLAY_FONT_TINY,
                          UI_FG, UI_PANEL, DISPLAY_DATUM_TR);
    }
}

/* ---------------------------------------------------------- DETAILS */
static void wx_dcard(int x, int y, const char *label, const char *value,
                     const char *sub, uint16_t col)
{
    panel(x, y, 150, 42, 9, UI_PANEL, UI_LINE);
    char lb[24];
    fit_text(lb, sizeof(lb), label, DISPLAY_FONT_TINY, 134);
    display_draw_text((int16_t)(x + 10), (int16_t)(y + 3), lb, DISPLAY_FONT_TINY,
                      UI_MUTED, UI_PANEL, DISPLAY_DATUM_TL);
    char vb[32];
    fit_text(vb, sizeof(vb), (value && value[0]) ? value : "--",
             DISPLAY_FONT_SMALL, 130);
    display_draw_text((int16_t)(x + 10), (int16_t)(y + 13), vb,
                      DISPLAY_FONT_SMALL, col, UI_PANEL, DISPLAY_DATUM_TL);
    char sb[40];
    fit_text(sb, sizeof(sb), (sub && sub[0]) ? sub : "", DISPLAY_FONT_TINY, 132);
    display_draw_text((int16_t)(x + 142), (int16_t)(y + 29), sb,
                      DISPLAY_FONT_TINY, UI_MUTED, UI_PANEL, DISPLAY_DATUM_TR);
}

static void wx_details_page(const wx_view_t *v)
{
    char val[32], sub[48];
    int tmax = 0, tmin = 0;
    if (v->nd > 0) {
        tmax = v->days[0].tmax;
        tmin = v->days[0].tmin;
    }
    /* FEELS LIKE */
    if (v->has_feels) {
        snprintf(val, sizeof(val), "%d°", (int)lroundf(v->feels_c));
    } else {
        snprintf(val, sizeof(val), "--");
    }
    snprintf(sub, sizeof(sub), "H %d°  L %d°", tmax, tmin);
    wx_dcard(8, 22, tr("FEELS LIKE"), val, sub, UI_GOLD);

    /* FINE DUST */
    uint16_t gc = UI_MUTED;
    if (solar_have_pm()) {
        const char *g = wx_dust_grade_auto(&gc);
        if (solar_have_aqi()) {
            snprintf(val, sizeof(val), "%s AQI %d", g, (int)lroundf(solar_us_aqi()));
        } else {
            snprintf(val, sizeof(val), "%s", g);
        }
        snprintf(sub, sizeof(sub), "PM2.5 %d  PM10 %d",
                 (int)lroundf(solar_pm25()), (int)lroundf(solar_pm10()));
    } else {
        snprintf(val, sizeof(val), "--");
        snprintf(sub, sizeof(sub), "PM2.5 --  PM10 --");
        gc = UI_MUTED;
    }
    wx_dcard(162, 22, tr("FINE DUST"), val, sub, gc);

    /* WIND / GUST */
    if (v->has_wind) {
        snprintf(val, sizeof(val), "%d km/h", (int)lroundf(v->wind_ms * 3.6f));
        if (v->has_gust) {
            snprintf(sub, sizeof(sub), "%s gust %d",
                     v->has_deg ? wx_dir8(v->wind_deg) : "--",
                     (int)lroundf(v->gust_ms * 3.6f));
        } else {
            snprintf(sub, sizeof(sub), "%s",
                     v->has_deg ? wx_dir8(v->wind_deg) : "--");
        }
    } else {
        snprintf(val, sizeof(val), "--");
        snprintf(sub, sizeof(sub), "--");
    }
    wx_dcard(8, 66, tr("WIND"), val, sub, UI_ACC_HI);

    /* HUMIDITY / DEW */
    if (v->has_hum) {
        snprintf(val, sizeof(val), "%d%%", (int)lroundf(v->hum_pct));
        if (v->has_dew) {
            snprintf(sub, sizeof(sub), "dew %d°", (int)lroundf(v->dew_c));
        } else {
            snprintf(sub, sizeof(sub), "dew --");
        }
    } else {
        snprintf(val, sizeof(val), "--");
        snprintf(sub, sizeof(sub), "dew --");
    }
    wx_dcard(162, 66, tr("HUMIDITY"), val, sub, UI_BLUE);

    /* VISIBILITY / CLOUD */
    if (v->has_vis) {
        snprintf(val, sizeof(val), "%.1f km", (double)v->vis_km);
    } else {
        snprintf(val, sizeof(val), "--");
    }
    if (v->has_cloud) {
        snprintf(sub, sizeof(sub), "cloud %d%%", (int)lroundf(v->cloud_pct));
    } else {
        snprintf(sub, sizeof(sub), "cloud --");
    }
    wx_dcard(8, 110, tr("VISIBILITY"), val, sub, UI_ACCENT_ALT);

    /* PRESSURE / UV / RAIN */
    if (v->has_press) {
        const char *ar = (v->press_trend > 0) ? "^"
                       : (v->press_trend < 0) ? "v" : "-";
        snprintf(val, sizeof(val), "%d hPa %s", (int)lroundf(v->press_hpa), ar);
    } else {
        snprintf(val, sizeof(val), "--");
    }
    {
        int uv = v->has_uv ? (int)lroundf(v->uv_val) : -1;
        char uvb[12];
        if (uv >= 0) {
            snprintf(uvb, sizeof(uvb), "%d", uv);
        } else {
            snprintf(uvb, sizeof(uvb), "--");
        }
        if (v->has_precip) {
            snprintf(sub, sizeof(sub), "UV %s  rain %.1fmm", uvb,
                     (double)v->precip_mm);
        } else {
            snprintf(sub, sizeof(sub), "UV %s  rain --", uvb);
        }
    }
    wx_dcard(162, 110, tr("PRESSURE"), val, sub, UI_ACCENT_ALT);
}

/* ---------------------------------------------------------- SUN & SPACE */
static void wx_scard(int x, int y, const char *label, const char *value,
                     const char *sub, uint16_t col)
{
    panel(x, y, 150, 38, 9, UI_PANEL, UI_LINE);
    char lb[24];
    fit_text(lb, sizeof(lb), label, DISPLAY_FONT_TINY, 134);
    display_draw_text((int16_t)(x + 10), (int16_t)(y + 2), lb, DISPLAY_FONT_TINY,
                      UI_MUTED, UI_PANEL, DISPLAY_DATUM_TL);
    char vb[24];
    fit_text(vb, sizeof(vb), (value && value[0]) ? value : "--",
             DISPLAY_FONT_SMALL, 130);
    display_draw_text((int16_t)(x + 10), (int16_t)(y + 11), vb,
                      DISPLAY_FONT_SMALL, col, UI_PANEL, DISPLAY_DATUM_TL);
    char sb[32];
    fit_text(sb, sizeof(sb), (sub && sub[0]) ? sub : "", DISPLAY_FONT_TINY, 132);
    display_draw_text((int16_t)(x + 142), (int16_t)(y + 27), sb,
                      DISPLAY_FONT_TINY, UI_MUTED, UI_PANEL, DISPLAY_DATUM_TR);
}

static void wx_space_page(const wx_view_t *v)
{
    char val[48], sub[32];
    panel(6, 22, 308, 52, 9, UI_PANEL, UI_LINE);
    display_draw_text(14, 26, tr("SUN PATH"), DISPLAY_FONT_TINY, UI_MUTED,
                      UI_PANEL, DISPLAY_DATUM_TL);
    if (v->has_sun) {
        snprintf(val, sizeof(val), "%02d:%02d - %02d:%02d",
                 v->rise_min / 60, v->rise_min % 60,
                 v->set_min / 60, v->set_min % 60);
    } else {
        snprintf(val, sizeof(val), "--:-- - --:--");
    }
    display_draw_text(306, 26, val, DISPLAY_FONT_TINY, UI_GOLD, UI_PANEL,
                      DISPLAY_DATUM_TR);
    /* arc: center (160,64), rx=118, ry=22 */
    const int cx = 160, cy = 64, rx = 118, ry = 22;
    int px = 0, py = 0;
    for (int i = 0; i <= 24; ++i) {
        float a = 3.14159265f * (1.0f - (float)i / 24.0f);
        int x = cx + (int)lroundf(cosf(a) * (float)rx);
        int y = cy - (int)lroundf(sinf(a) * (float)ry);
        if (i > 0) {
            display_draw_line((int16_t)px, (int16_t)py, (int16_t)x,
                              (int16_t)y, UI_TRACK);
        }
        px = x;
        py = y;
    }
    display_draw_line(38, cy, 282, cy, UI_LINE);
    if (v->has_sun) {
        int nowm = wx_now_minutes();
        float frac = (float)(nowm - v->rise_min) /
                     (float)(v->set_min - v->rise_min);
        if (frac < 0.0f) frac = 0.0f;
        if (frac > 1.0f) frac = 1.0f;
        float a = 3.14159265f * (1.0f - frac);
        int sx = cx + (int)lroundf(cosf(a) * (float)rx);
        int sy = cy - (int)lroundf(sinf(a) * (float)ry);
        display_fill_circle((int16_t)sx, (int16_t)sy, 6, UI_GOLD);
        display_fill_circle((int16_t)sx, (int16_t)sy, 3, wx_rgb(255, 240, 190));
    }

    /* KP INDEX */
    bool hkp = solar_have_kp();
    uint16_t kpc = UI_MUTED;
    if (hkp) {
        float kp = solar_kp();
        snprintf(val, sizeof(val), "%.2f", (double)kp);
        kpc = (kp >= 5.0f) ? UI_RED : (kp >= 4.0f) ? UI_GOLD : UI_ACC_HI;
        snprintf(sub, sizeof(sub), "%s",
                 tr(kp >= 5.0f ? "KP STORM"
                               : (kp >= 4.0f ? "KP ACTIVE" : "KP QUIET")));
    } else {
        snprintf(val, sizeof(val), "--");
        snprintf(sub, sizeof(sub), "--");
    }
    wx_scard(8, 78, tr("KP INDEX"), val, sub, kpc);

    /* F10.7 SOLAR FLUX */
    bool hsfi = solar_have_sfi();
    if (hsfi) {
        snprintf(val, sizeof(val), "%d sfu", solar_sfi());
        snprintf(sub, sizeof(sub), "10.7cm");
    } else {
        snprintf(val, sizeof(val), "--");
        snprintf(sub, sizeof(sub), "10.7cm");
    }
    wx_scard(162, 78, tr("F10.7 SOLAR FLUX"), val, sub, hsfi ? UI_GOLD : UI_MUTED);

    /* NOAA SCALES */
    bool hr = solar_have_r(), hs = solar_have_s(), hg = solar_have_g();
    char r1[4] = "-", s1[4] = "-", g1[4] = "-";
    if (hr) snprintf(r1, sizeof(r1), "%d", solar_r());
    if (hs) snprintf(s1, sizeof(s1), "%d", solar_s());
    if (hg) snprintf(g1, sizeof(g1), "%d", solar_g());
    snprintf(val, sizeof(val), "R%s S%s G%s", r1, s1, g1);
    snprintf(sub, sizeof(sub), "%s", tr("radio/solar/geo"));
    wx_scard(8, 118, tr("NOAA SCALES"), val, sub,
             (hr || hs || hg) ? UI_ACC_HI : UI_MUTED);

    /* SOLAR WIND (speed + Bt/Bz, fetched from NOAA summaries) */
    bool hw = solar_have_wind(), hb = solar_have_bt(), hz = solar_have_bz();
    if (hw) {
        snprintf(val, sizeof(val), "%d km/s", (int)lroundf(solar_wind_km_s()));
    } else {
        snprintf(val, sizeof(val), "--");
    }
    if (hb || hz) {
        snprintf(sub, sizeof(sub), "Bt %.1f  Bz %.0f",
                 hb ? (double)solar_bt() : 0.0,
                 hz ? (double)solar_bz() : 0.0);
    } else {
        snprintf(sub, sizeof(sub), "%s", tr("no data"));
    }
    wx_scard(162, 118, tr("SOLAR WIND"), val, sub,
             hw ? UI_BLUE : UI_MUTED);
}

/* ---------------------------------------------------------- HF BANDS NOW */
static void wx_bands_page(const wx_view_t *v)
{
    static const struct { const char *nm; float f; } BANDS[10] = {
        { "160m", 1.9f }, { "80m", 3.6f }, { "60m", 5.35f }, { "40m", 7.1f },
        { "30m", 10.1f }, { "20m", 14.2f }, { "17m", 18.1f }, { "15m", 21.2f },
        { "12m", 24.9f }, { "10m", 28.5f },
    };
    float flux = solar_have_sfi() ? (float)solar_sfi() : 100.0f;
    float kp = solar_have_kp() ? solar_kp() : 2.0f;
    int nowm = wx_now_minutes();
    int rise = (v && v->has_sun) ? v->rise_min : 7 * 60;
    int set_ = (v && v->has_sun) ? v->set_min : 18 * 60;
    bool daylight = nowm > rise && nowm < set_;
    bool twilight = abs(nowm - rise) < 60 || abs(nowm - set_) < 60;
    float muf, luf;
    if (daylight) {
        muf = 7.0f + flux / 12.0f;
        luf = 4.5f + flux / 55.0f;
    } else if (twilight) {
        muf = 6.0f + flux / 16.0f;
        luf = 3.0f;
    } else {
        muf = 5.0f + flux / 25.0f;
        luf = 1.8f;
    }
    if (kp > 3.0f) {
        muf -= (kp - 3.0f) * 1.3f;
    }
    if (muf < 4.0f) muf = 4.0f;
    if (muf > 32.0f) muf = 32.0f;
    if (kp > 4.0f) {
        luf += (kp - 4.0f) * 0.9f;
    }
    const char *phase = daylight ? tr("day") : (twilight ? tr("grayline") : tr("night"));
    char hb[48];
    snprintf(hb, sizeof(hb), "MUF ~%.0f MHz  LUF ~%.1f MHz  %s",
             (double)muf, (double)luf, phase);
    display_draw_text(12, 24, hb, DISPLAY_FONT_TINY, UI_ACC_HI, UI_BG,
                      DISPLAY_DATUM_TL);

    static const char *const kScore[6] = {
        "closed", "poor", "weak", "fair", "good", "great"
    };
    for (int i = 0; i < 10; ++i) {
        float f = BANDS[i].f;
        int score;
        if (f > muf * 1.08f) score = 0;
        else if (f > muf) score = 2;
        else if (f < luf * 0.75f) score = 1;
        else if (f < luf) score = 3;
        else score = 5;
        if (score == 5 && f > muf * 0.92f) score = 4;
        if (twilight && f <= 7.1f && score > 0 && score < 5) score++;
        if (kp >= 6.0f && f >= 14.0f && score >= 2) score -= 2;
        if (score < 0) score = 0;
        if (score > 5) score = 5;
        int col = (i < 5) ? 0 : 1;
        int row = (i < 5) ? i : (i - 5);
        int x = 14 + col * 156;
        int y = 42 + row * 19;
        display_draw_text((int16_t)x, (int16_t)(y + 2), BANDS[i].nm,
                          DISPLAY_FONT_TINY, UI_FG, UI_BG, DISPLAY_DATUM_TL);
        for (int seg = 1; seg <= 5; ++seg) {
            uint16_t c = UI_TRACK;
            if (seg <= score) {
                c = (score >= 4) ? UI_ACC_HI : (score >= 2 ? UI_GOLD : UI_RED);
            }
            display_fill_round_rect((int16_t)(x + 40 + (seg - 1) * 11),
                                    (int16_t)(y + 3), 9, 6, 2, c);
        }
        display_draw_text((int16_t)(x + 100), (int16_t)(y + 2),
                          tr(kScore[score]), DISPLAY_FONT_TINY, UI_MUTED,
                          UI_BG, DISPLAY_DATUM_TL);
    }

    const char *verdict;
    uint16_t vcol;
    if (kp >= 7.0f) {
        verdict = "HF: storm, bands disturbed"; vcol = UI_RED;
    } else if (kp >= 5.0f) {
        verdict = "HF: poor, geomagnetic storm"; vcol = UI_RED;
    } else if (kp >= 4.0f) {
        verdict = "HF: fair, active field"; vcol = UI_GOLD;
    } else if (flux >= 150.0f) {
        verdict = "HF: great, high bands open"; vcol = UI_ACC_HI;
    } else if (flux >= 110.0f) {
        verdict = "HF: good, try 20m / 17m"; vcol = UI_ACC_HI;
    } else if (flux >= 85.0f) {
        verdict = "HF: fair, try 40m / 20m"; vcol = UI_BLUE;
    } else {
        verdict = "HF: quiet sun, low bands"; vcol = UI_BLUE;
    }
    panel(6, 136, 308, 20, 7, UI_PANEL, UI_LINE);
    char vv[48];
    fit_text(vv, sizeof(vv), tr(verdict), DISPLAY_FONT_TINY, 296);
    display_draw_text((int16_t)(UI_W / 2), 143, vv, DISPLAY_FONT_TINY, vcol,
                      UI_PANEL, DISPLAY_DATUM_TC);
}

/* ---------------------------------------------------------- LOCATIONS */
static void wx_locations_page(void)
{
    int n = weather_loc_count();
    int total = 2 + n;
    int cur = weather_loc_cursor();
    int top = weather_loc_top();
    if (top > cur) {
        top = cur;
    }
    if (cur >= top + 6) {
        top = cur - 5;
    }
    if (top < 0) {
        top = 0;
    }

    for (int i = 0; i < 6; ++i) {
        int idx = top + i;
        if (idx >= total) {
            break;
        }
        int y = 35 + i * 19;
        bool sel = (idx == cur);
        uint16_t fill = sel ? UI_HSEL : UI_PANEL;
        panel(6, y, 308, 17, 7, fill, sel ? UI_ACC : UI_LINE);

        char lbl[40];
        const char *tag = "";
        uint16_t tagc = UI_ACC_HI;
        bool active = false;
        if (idx == 0) {
            snprintf(lbl, sizeof(lbl), "%s", tr("Current Location (IP)"));
            active = weather_is_auto();
            tag = active ? tr("ACTIVE") : "IP";
            tagc = active ? UI_ACC_HI : UI_MUTED;
        } else if (idx == 1) {
            snprintf(lbl, sizeof(lbl), "%s", tr("+ Add City"));
            tag = "KEYPAD";
            tagc = UI_MUTED;
        } else {
            const wx_loc_t *it = weather_loc_at(idx - 2);
            snprintf(lbl, sizeof(lbl), "%.39s",
                     (it && it->name[0]) ? it->name : (it ? it->loc : "?"));
            active = (!weather_is_auto() && it &&
                      strcasecmp(it->loc, s_weather_location) == 0);
            tag = active ? tr("ACTIVE") : "";
            tagc = UI_ACC_HI;
        }
        int tagw = tag[0] ? (int)display_text_width(tag, DISPLAY_FONT_TINY) + 10
                          : 0;
        char fb[40];
        fit_text(fb, sizeof(fb), lbl, DISPLAY_FONT_SMALL, 292 - tagw - 8);
        display_draw_text(16, (int16_t)(y + 0), fb, DISPLAY_FONT_SMALL,
                          UI_FG, fill, DISPLAY_DATUM_TL);
        if (tagw) {
            display_draw_text(304, (int16_t)(y + 4), tag, DISPLAY_FONT_TINY,
                              tagc, fill, DISPLAY_DATUM_TR);
        }
    }
    if (n == 0) {
        display_draw_text(16, 35 + 2 * 19 + 2, tr("No saved places"),
                          DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TL);
    }
}

/* ---------------------------------------------------------- top level */

/* 2.2.11: right-aligned CACHED badge that also shows WHY the live fetch
   failed: "CACHED" in the warning colour plus a muted " (tls/conn)" tail.
   The reason is shortened (and finally dropped) only when the whole badge
   would not fit in maxw. Returns the pixel width drawn (0 = nothing). */
static int wx_cached_badge(int xr, int y, uint16_t fill, int maxw,
                           const char *reason)
{
    char head[24];
    snprintf(head, sizeof(head), "%s", tr("CACHED"));
    int hw = (int)display_text_width(head, DISPLAY_FONT_TINY);
    char tail[40];
    tail[0] = '\0';
    int tw = 0;
    if (reason && reason[0]) {
        size_t rn = strlen(reason);
        if (rn > 20) {
            rn = 20;
        }
        snprintf(tail, sizeof(tail), " (%.*s)", (int)rn, reason);
        tw = (int)display_text_width(tail, DISPLAY_FONT_TINY);
        while (rn > 0 && hw + tw > maxw) {
            --rn;
            snprintf(tail, sizeof(tail), " (%.*s)", (int)rn, reason);
            tw = (int)display_text_width(tail, DISPLAY_FONT_TINY);
        }
        if (rn == 0 || hw + tw > maxw) {
            tail[0] = '\0';
            tw = 0;
        }
    }
    if (tw > 0) {
        display_draw_text((int16_t)xr, (int16_t)y, tail, DISPLAY_FONT_TINY,
                          UI_MUTED, fill, DISPLAY_DATUM_TR);
    }
    display_draw_text((int16_t)(xr - tw), (int16_t)y, head, DISPLAY_FONT_TINY,
                      UI_WARN, fill, DISPLAY_DATUM_TR);
    return hw + tw;
}

void ui_draw_weather(const ui_state_t *s, int state, int page,
                     const wx_view_t *v, const char *place,
                     int frame, bool cached, const char *reason)
{
    (void)s;
    if (page < 0 || page >= 6) {
        page = 0;
    }
    display_fill_screen(UI_BG);

    char slot[8];
    snprintf(slot, sizeof(slot), "%d/6", page + 1);
    ui_topbar_draw("WEATHER", slot);

    if (page == 5) {
        /* 2.2.11: draw the cached badge first (it may carry a reason) so the
           place label can be shortened to leave room — no overlap. */
        int bw = 0;
        if (weather_geo_busy()) {
            bw = (int)display_text_width(tr("Locating..."), DISPLAY_FONT_TINY);
            display_draw_text(UI_W - 8, 20, tr("Locating..."), DISPLAY_FONT_TINY,
                              UI_ACC, UI_BG, DISPLAY_DATUM_TR);
        } else if (cached) {
            bw = wx_cached_badge(UI_W - 8, 20, UI_BG, 170, reason);
        }
        int pw = 190;
        if (bw > 0 && UI_W - 20 - bw - 10 < pw) {
            pw = UI_W - 20 - bw - 10;
        }
        if (pw < 40) {
            pw = 40;
        }
        char pl[48];
        fit_text(pl, sizeof(pl), (place && place[0]) ? place : "SEOUL",
                 DISPLAY_FONT_TINY, pw);
        display_draw_text(10, 20, pl, DISPLAY_FONT_TINY, UI_ACC_HI, UI_BG,
                          DISPLAY_DATUM_TL);
        display_fill_rect(0, 31, UI_W, 1, UI_LINE);
        wx_locations_page();
        wx_hint("turn: move   press: select   hold: del/back");
        return;
    }

    if (state != 1) {
        /* loading (0) / no data (2) */
        panel(6, 30, 308, 110, 14, UI_PANEL, UI_LINE);
        if (state == 0) {
            /* 2.2.11: centred loading card — 3 compact dots (r=5) cycling
               0,1,2 at UI_W/2, LOADING and the source line centred under it. */
            int cx = UI_W / 2;
            int phase = (frame / 4) % 3;
            for (int i = 0; i < 3; ++i) {
                int dx = (i - 1) * 22;
                uint16_t c = (i == phase) ? UI_ACC : UI_TRACK;
                display_fill_circle((int16_t)(cx + dx), 70, 5, c);
            }
            display_draw_text((int16_t)cx, 94, tr("LOADING"), DISPLAY_FONT_SMALL,
                              UI_ACC_HI, UI_PANEL, DISPLAY_DATUM_TC);
            display_draw_text((int16_t)cx, 114, "open-meteo.com", DISPLAY_FONT_TINY,
                              UI_MUTED, UI_PANEL, DISPLAY_DATUM_TC);
        } else {
            char why[40];
            fit_text(why, sizeof(why),
                     (reason && reason[0]) ? reason : "no answer",
                     DISPLAY_FONT_TINY, 240);
            display_draw_text(UI_W / 2, 62, tr("NO DATA"), DISPLAY_FONT_SMALL,
                              UI_WARN, UI_PANEL, DISPLAY_DATUM_TC);
            display_draw_text(UI_W / 2, 84, why, DISPLAY_FONT_TINY, UI_MUTED,
                              UI_PANEL, DISPLAY_DATUM_TC);
            display_draw_text(UI_W / 2, 104, "press: place", DISPLAY_FONT_TINY,
                              UI_ACC_HI, UI_PANEL, DISPLAY_DATUM_TC);
        }
        wx_hint("turn: page   hold: back");
        return;
    }

    if (page == 0) {
        wx_sky_base(v);
        wx_sky_anim(v, frame);
        wx_sky_overlay(v, place);
        wx_now_body(v);
        if (cached) {
            wx_cached_badge(UI_W - 8, 88, UI_PANEL, 200, reason);
        }
        wx_hint("turn: page   press: place   hold: back");
    } else if (page == 1) {
        wx_days_page(v);
        wx_hint("turn: page   press: place   hold: back");
    } else if (page == 2) {
        wx_details_page(v);
        wx_hint("turn: page   press: place   hold: back");
    } else if (page == 3) {
        wx_space_page(v);
        wx_hint("turn: page   press: refresh   hold: back");
    } else {
        wx_bands_page(v);
        wx_hint("turn: page   press: place   hold: back");
    }
}

/* Loading dots animation hook (kept for weather_poll). */
void ui_weather_icon_redraw(int state, int page, int code, int frame)
{
    (void)state;
    (void)page;
    (void)code;
    (void)frame;
    weather_redraw();
}
