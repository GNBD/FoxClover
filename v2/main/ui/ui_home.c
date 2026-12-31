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

/* ------------------------------------------------------- 날씨 애니메이션 */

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

static void wx_sun(int cx, int cy, int frame)
{
    display_fill_round_rect((int16_t)(cx - 14), (int16_t)(cy - 14), 28, 28, 14,
                            UI_GOLD);
    /* 천천히 회전하는 광선 */
    static const int8_t dirs[8][2] = {
        {0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}
    };
    int phase = (frame / 12) & 1;
    for (int i = 0; i < 8; ++i) {
        int d = (i + phase) & 7;
        int x0 = cx + dirs[d][0] * 18;
        int y0 = cy + dirs[d][1] * 18;
        int x1 = cx + dirs[d][0] * 26;
        int y1 = cy + dirs[d][1] * 26;
        display_draw_line((int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1,
                          UI_GOLD);
        display_draw_line((int16_t)(x0 + 1), (int16_t)y0, (int16_t)(x1 + 1),
                          (int16_t)y1, UI_GOLD);
    }
}

static void wx_cloud(int cx, int cy, int drift, uint16_t col)
{
    display_fill_round_rect((int16_t)(cx - 26 + drift), (int16_t)(cy + 2), 26,
                            14, 7, col);
    display_fill_round_rect((int16_t)(cx - 12 + drift), (int16_t)(cy - 8), 30,
                            26, 13, col);
    display_fill_round_rect((int16_t)(cx + 12 + drift), (int16_t)(cy + 2), 20,
                            14, 7, col);
}

/* 작은 칸(24x16 등)용 압축 날씨 아이콘: 큰 58x40 아이콘을 작은 칸에 그려
   넘치던 것을 고쳤다. 칸 사각형으로 clip 해서 절대 밖으로 나가지 않는다. */
static void wx_compact_icon(int x, int y, int w, int h, int code)
{
    int kind = wx_kind_of(code);
    display_set_clip((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h);
    int cx = x + w / 2;
    int cy = y + h / 2;
    if (kind == WX_SUN) {
        display_fill_circle((int16_t)cx, (int16_t)cy, 4, UI_GOLD);
    } else if (kind == WX_FOG) {
        for (int i = 0; i < 3; ++i) {
            display_fill_rect((int16_t)(cx - 8), (int16_t)(y + 2 + i * 4), 16,
                              2, UI_MUTED);
        }
    } else {
        /* 구름 */
        display_fill_round_rect((int16_t)(cx - 9), (int16_t)(cy - 2), 18, 7, 3,
                                UI_MUTED);
        display_fill_circle((int16_t)(cx - 3), (int16_t)(cy - 3), 4, UI_MUTED);
        display_fill_circle((int16_t)(cx + 3), (int16_t)(cy - 2), 3, UI_MUTED);
        if (kind == WX_RAIN) {
            for (int i = 0; i < 3; ++i) {
                display_fill_rect((int16_t)(cx - 6 + i * 5), (int16_t)(y + h - 5),
                                  1, 4, UI_ACC_HI);
            }
        } else if (kind == WX_SNOW) {
            for (int i = 0; i < 3; ++i) {
                display_fill_rect((int16_t)(cx - 6 + i * 5), (int16_t)(y + h - 4),
                                  2, 2, UI_ACC_HI);
            }
        } else if (kind == WX_STORM) {
            display_fill_rect((int16_t)(cx - 1), (int16_t)(y + h - 5), 4, 2,
                              UI_GOLD);
            display_fill_rect((int16_t)(cx - 4), (int16_t)(y + h - 3), 3, 2,
                              UI_GOLD);
        }
    }
    display_clear_clip();
}

static void ui_draw_weather_icon(int x, int y, int w, int h, int code,
                                 int frame)
{
    int kind = wx_kind_of(code);
    int cx = x + w / 2;
    int cy = y + h / 2 - 2;
    if (kind == WX_SUN) {
        wx_sun(cx, cy, frame);
        return;
    }
    if (kind == WX_FOG) {
        for (int i = 0; i < 4; ++i) {
            int off = ((frame / 6) + i) % 5;
            display_fill_round_rect((int16_t)(cx - 26 + (off & 1) * 4),
                                    (int16_t)(cy - 12 + i * 8), 52 - (off & 1) * 8,
                                    4, 2, UI_MUTED);
        }
        return;
    }
    /* 구름: 좌우로 살짝 흐른다 */
    int drift = (frame / 8) % 6;
    if (drift > 3) {
        drift = 6 - drift;
    }
    drift -= 3;
    wx_cloud(cx, cy - 4, drift, UI_MUTED);
    if (kind == WX_RAIN) {
        for (int i = 0; i < 3; ++i) {
            int fy = ((frame / 2 + i * 4) % 12);
            display_fill_round_rect((int16_t)(cx - 16 + i * 12),
                                    (int16_t)(cy + 10 + fy), 2, 7, 1,
                                    UI_ACC_HI);
        }
    } else if (kind == WX_SNOW) {
        for (int i = 0; i < 3; ++i) {
            int fy = ((frame / 4 + i * 5) % 16);
            display_fill_round_rect((int16_t)(cx - 16 + i * 12),
                                    (int16_t)(cy + 8 + fy), 4, 4, 2,
                                    UI_ACC_HI);
        }
    } else if (kind == WX_STORM) {
        display_fill_rect((int16_t)(cx - 2), (int16_t)(cy + 6), 10, 3, UI_GOLD);
        display_fill_rect((int16_t)(cx - 6), (int16_t)(cy + 9), 6, 3, UI_GOLD);
        display_fill_rect((int16_t)(cx + 4), (int16_t)(cy + 12), 10, 3,
                          UI_GOLD);
        if ((frame % 20) < 3) {
            display_fill_rect((int16_t)(cx + 2), (int16_t)(cy + 2), 4, 6,
                              UI_GOLD);
        }
    }
}

/* --------------------------------------------------------- 날씨 화면 */
/* FoxClover 2.2.5: crisp card layout in theme colours (UI_BG / UI_PANEL /
   UI_LINE / UI_ACC / UI_ACC_HI / UI_FG / UI_MUTED / UI_WARN -> all 4 themes).
   Pages: 0 NOW · 1 7-DAY · 2 SPACE/DX · 3 LOCATIONS. */

static void wx_hint(const char *s)
{
    display_draw_text((int16_t)(UI_W / 2), UI_H - 10, s, DISPLAY_FONT_TINY,
                      UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

static void wx_metric(int x, int y, int w, int h, const char *label,
                      const char *value, uint16_t vcol)
{
    panel(x, y, w, h, 7, UI_PANEL, UI_LINE);
    display_draw_text((int16_t)(x + 6), (int16_t)(y + 6), label,
                      DISPLAY_FONT_TINY, UI_MUTED, UI_PANEL, DISPLAY_DATUM_TL);
    int lw = (int)display_text_width(label, DISPLAY_FONT_TINY);
    int vmax = w - 14 - lw;
    if (vmax < 12) {
        vmax = 12;
    }
    bool has = (value && value[0]);
    char vb[24];
    fit_text(vb, sizeof(vb), has ? value : "--", DISPLAY_FONT_TINY, vmax);
    display_draw_text((int16_t)(x + w - 6), (int16_t)(y + 6), vb,
                      DISPLAY_FONT_TINY, has ? vcol : UI_LINE, UI_PANEL,
                      DISPLAY_DATUM_TR);
}

static void wx_now_page(const char *temp, const char *cond, const char *feels,
                        const char *humidity, const char *wind,
                        const char *pressure, int code, int frame)
{
    panel(6, 34, 100, 70, 14, UI_PANEL, UI_LINE);
    ui_draw_weather_icon(6, 34, 100, 70, code, frame);

    display_font_t tf = DISPLAY_FONT_HERO;
    if (display_text_width(temp, tf) > 176) {
        tf = DISPLAY_FONT_TEXT48;
    }
    display_draw_text(314, 28, temp, tf, UI_FG, UI_BG, DISPLAY_DATUM_TR);
    char line[48];
    fit_text(line, sizeof(line), cond ? cond : "", DISPLAY_FONT_SMALL, 190);
    display_draw_text(314, 88, line, DISPLAY_FONT_SMALL, UI_ACC_HI, UI_BG,
                      DISPLAY_DATUM_TR);

    /* 3 x 2 metric cards: FEELS / HUM / WND / hPa / PM2.5 est / PM10 est */
    wx_metric(6, 108, 100, 22, tr("FEELS"), feels, UI_FG);
    wx_metric(110, 108, 100, 22, tr("HUM"), humidity, UI_FG);
    wx_metric(214, 108, 100, 22, tr("WND"), wind, UI_FG);
    wx_metric(6, 134, 100, 22, tr("hPa"), pressure, UI_FG);
    /* Air quality comes from the cached Open-Meteo model estimate (solar.c),
       never a live sensor: labelled "est" (model estimate). */
    bool hpm = solar_have_pm();
    char pm[16];
    const char *pm25 = NULL;
    const char *pm10 = NULL;
    if (hpm) {
        snprintf(pm, sizeof(pm), "%.0f", (double)solar_pm25());
        pm25 = pm;
    }
    wx_metric(110, 134, 100, 22, tr("PM2.5 est"), pm25, UI_ACC_HI);
    if (hpm) {
        snprintf(pm, sizeof(pm), "%.0f", (double)solar_pm10());
        pm10 = pm;
    }
    wx_metric(214, 134, 100, 22, tr("PM10 est"), pm10, UI_ACC_HI);
}

static void wx_days_page(const wx_day_t *days, int nd)
{
    if (!days || nd <= 0) {
        return;
    }
    if (nd > 7) {
        nd = 7;
    }
    for (int i = 0; i < nd; ++i) {
        int y = 33 + i * 18;
        panel(6, y, 308, 16, 6, UI_PANEL, (i == 0) ? UI_ACC : UI_LINE);
        display_draw_text(14, (int16_t)(y + 3), (i == 0) ? tr("TODAY") : days[i].day,
                          DISPLAY_FONT_TINY,
                          (i == 0) ? UI_ACC_HI : UI_MUTED, UI_PANEL,
                          DISPLAY_DATUM_TL);
        wx_compact_icon(72, y + 1, 26, 14, days[i].code);
        char tb[12];
        snprintf(tb, sizeof(tb), "%dC", days[i].tmax);
        display_draw_text(204, (int16_t)(y + 3), tb, DISPLAY_FONT_TINY, UI_FG,
                          UI_PANEL, DISPLAY_DATUM_TR);
        snprintf(tb, sizeof(tb), "%dC", days[i].tmin);
        display_draw_text(248, (int16_t)(y + 3), tb, DISPLAY_FONT_TINY,
                          UI_MUTED, UI_PANEL, DISPLAY_DATUM_TR);
        if (days[i].rain >= 0) {
            snprintf(tb, sizeof(tb), "%d%%", days[i].rain);
        } else {
            snprintf(tb, sizeof(tb), "--");
        }
        display_draw_text(306, (int16_t)(y + 3), tb, DISPLAY_FONT_TINY,
                          (days[i].rain >= 50) ? UI_ACC : UI_ACC_HI, UI_PANEL,
                          DISPLAY_DATUM_TR);
    }
}

static void wx_space_card(int x, int y, const char *label, const char *val,
                          uint16_t vcol, bool big)
{
    panel(x, y, 100, 58, 10, UI_PANEL, UI_LINE);
    display_draw_text((int16_t)(x + 8), (int16_t)(y + 6), label,
                      DISPLAY_FONT_TINY, UI_MUTED, UI_PANEL, DISPLAY_DATUM_TL);
    char vb[20];
    if (big) {
        fit_text(vb, sizeof(vb), val, DISPLAY_FONT_LARGE, 84);
        display_draw_text((int16_t)(x + 50), (int16_t)(y + 20), vb,
                          DISPLAY_FONT_LARGE, vcol, UI_PANEL, DISPLAY_DATUM_TC);
    } else {
        fit_text(vb, sizeof(vb), val, DISPLAY_FONT_SMALL, 88);
        display_draw_text((int16_t)(x + 50), (int16_t)(y + 30), vb,
                          DISPLAY_FONT_SMALL, vcol, UI_PANEL, DISPLAY_DATUM_TC);
    }
}

static void wx_space_page(void)
{
    char v[16];
    bool h;

    h = solar_have_sfi();
    if (h) {
        snprintf(v, sizeof(v), "%d", solar_sfi());
    } else {
        snprintf(v, sizeof(v), "--");
    }
    wx_space_card(6, 38, tr("SFI"), v, h ? UI_FG : UI_LINE, true);

    h = solar_have_kp();
    uint16_t kpc = UI_LINE;
    if (h) {
        snprintf(v, sizeof(v), "%.1f", (double)solar_kp());
        kpc = (solar_kp() >= 5.0f) ? UI_RED
            : (solar_kp() >= 4.0f) ? UI_WARN : UI_FG;
    } else {
        snprintf(v, sizeof(v), "--");
    }
    wx_space_card(110, 38, tr("Kp"), v, kpc, true);

    h = solar_have_r();
    if (h) {
        snprintf(v, sizeof(v), "%d", solar_r());
    } else {
        snprintf(v, sizeof(v), "--");
    }
    wx_space_card(214, 38, tr("R  BLACKOUT"), v, h ? UI_FG : UI_LINE, true);

    h = solar_have_s();
    if (h) {
        snprintf(v, sizeof(v), "%d", solar_s());
    } else {
        snprintf(v, sizeof(v), "--");
    }
    wx_space_card(6, 100, tr("S  RADIATION"), v, h ? UI_FG : UI_LINE, true);

    h = solar_have_g();
    if (h) {
        snprintf(v, sizeof(v), "%d", solar_g());
    } else {
        snprintf(v, sizeof(v), "--");
    }
    wx_space_card(110, 100, tr("G  GEOMAG"), v, h ? UI_FG : UI_LINE, true);

    wx_space_card(214, 100, tr("SOURCE"), tr("NOAA SWPC"), UI_MUTED, false);
}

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
        int y = 22 + i * 21;
        bool sel = (idx == cur);
        uint16_t fill = sel ? UI_HSEL : UI_PANEL;
        panel(6, y, 308, 19, 8, fill, sel ? UI_ACC : UI_LINE);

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
            snprintf(lbl, sizeof(lbl), "%s",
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
        display_draw_text(16, (int16_t)(y + 1), fb, DISPLAY_FONT_SMALL,
                          UI_FG, fill,
                          DISPLAY_DATUM_TL);
        if (tagw) {
            display_draw_text(304, (int16_t)(y + 5), tag, DISPLAY_FONT_TINY,
                              tagc, fill, DISPLAY_DATUM_TR);
        }
    }
    if (n == 0) {
        display_draw_text(16, 22 + 2 * 21 + 4, tr("No saved places"),
                          DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TL);
    }
}

void ui_draw_weather(const ui_state_t *s, int state, int page,
                     const char *place, const char *temp, const char *cond,
                     const char *feels, const char *humidity, const char *wind,
                     const char *pressure, int code,
                     const wx_day_t *days, int nd,
                     int frame, bool cached, const char *reason)
{
    (void)s;
    if (page < 0 || page >= 4) {
        page = 0;
    }
    display_fill_screen(UI_BG);

    char slot[8];
    snprintf(slot, sizeof(slot), "%d/4", page + 1);
    ui_topbar_draw("WEATHER", slot);

    char pl[48];
    fit_text(pl, sizeof(pl), (place && place[0]) ? place : "SEOUL",
             DISPLAY_FONT_TINY, 190);
    display_draw_text(10, 20, pl, DISPLAY_FONT_TINY, UI_ACC_HI, UI_BG,
                      DISPLAY_DATUM_TL);
    if (page == 3 && weather_geo_busy()) {
        display_draw_text(UI_W - 8, 20, tr("Locating..."), DISPLAY_FONT_TINY,
                          UI_ACC, UI_BG, DISPLAY_DATUM_TR);
    } else if (cached) {
        display_draw_text(UI_W - 8, 20, tr("CACHED"), DISPLAY_FONT_TINY, UI_WARN,
                          UI_BG, DISPLAY_DATUM_TR);
    } else if (state == 0 && page != 3) {
        display_draw_text(UI_W - 8, 20, "LOADING", DISPLAY_FONT_TINY,
                          UI_MUTED, UI_BG, DISPLAY_DATUM_TR);
    }
    display_fill_rect(0, 31, UI_W, 1, UI_LINE);

    if (page == 3) {
        wx_locations_page();
        wx_hint("turn: move   press: select   hold: del/back");
        return;
    }

    if (state == 0) {
        panel(6, 34, 100, 70, 14, UI_PANEL, UI_LINE);
        ui_draw_weather_icon(6, 34, 100, 70, 3, frame);
        display_draw_text(120, 48, "LOADING", DISPLAY_FONT_SMALL, UI_ACC_HI,
                          UI_BG, DISPLAY_DATUM_TL);
        display_draw_text(120, 70, "open-meteo.com", DISPLAY_FONT_TINY,
                          UI_MUTED, UI_BG, DISPLAY_DATUM_TL);
        for (int i = 0; i < 3; ++i) {
            display_fill_round_rect((int16_t)(120 + i * 16), 88, 8, 8, 4,
                                    ((frame / 4) % 3) == i ? UI_ACC
                                                           : UI_TRACK);
        }
        wx_hint("turn: page   press: place   hold: back");
        return;
    }
    if (state == 2) {
        panel(6, 34, 100, 70, 14, UI_PANEL, UI_LINE);
        ui_draw_weather_icon(6, 34, 100, 70, 3, 0);
        display_draw_text(120, 42, tr("NO DATA"), DISPLAY_FONT_SMALL, UI_WARN,
                          UI_BG, DISPLAY_DATUM_TL);
        char why[28];
        fit_text(why, sizeof(why),
                 (reason && reason[0]) ? reason : "no answer",
                 DISPLAY_FONT_TINY, 190);
        display_draw_text(120, 62, why, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TL);
        display_draw_text(120, 78, "press: place", DISPLAY_FONT_TINY,
                          UI_ACC_HI, UI_BG, DISPLAY_DATUM_TL);
        wx_hint("turn: page   hold: back");
        return;
    }

    if (page == 0) {
        wx_now_page(temp, cond, feels, humidity, wind, pressure, code, frame);
        wx_hint("turn: page   press: place   hold: back");
    } else if (page == 1) {
        if (nd > 0) {
            wx_days_page(days, nd);
        } else {
            display_draw_text((int16_t)(UI_W / 2), 82, tr("NO FORECAST"),
                              DISPLAY_FONT_SMALL, UI_MUTED, UI_BG,
                              DISPLAY_DATUM_TC);
        }
        wx_hint("turn: page   press: place   hold: back");
    } else {
        wx_space_page();
        wx_hint("turn: page   press: refresh   hold: back");
    }
}

/* 날씨 아이콘만 부분 갱신 (NOW 페이지 애니메이션 프레임마다 전체 화면을
   다시 그리지 않는다). */
void ui_weather_icon_redraw(int state, int page, int code, int frame)
{
    if (page != 0) {
        return;
    }
    if (state == 0) {
        display_fill_rect(118, 86, 64, 12, UI_BG);
        for (int i = 0; i < 3; ++i) {
            display_fill_round_rect((int16_t)(120 + i * 16), 88, 8, 8, 4,
                                    ((frame / 4) % 3) == i ? UI_ACC : UI_TRACK);
        }
        return;
    }
    if (state != 1) {
        return;
    }
    panel(6, 34, 100, 70, 14, UI_PANEL, UI_LINE);
    ui_draw_weather_icon(6, 34, 100, 70, code, frame);
}
