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

void ui_draw_weather(const ui_state_t *s, int state, int page,
                     const char *city, const char *temp, const char *cond,
                     const char *feels, const char *humidity, const char *wind,
                     const wx_hour_t *hours, int nh,
                     const wx_day_t *days, int nd,
                     int frame, bool cached, const char *reason)
{
    display_fill_screen(UI_BG);

    ui_topbar_draw("WEATHER", NULL);

    if (city && city[0]) {
        char cb[40];
        fit_text(cb, sizeof(cb), city, DISPLAY_FONT_TINY, 200);
        display_draw_text(16, 20, cb, DISPLAY_FONT_TINY, UI_ACC_HI, UI_BG,
                          DISPLAY_DATUM_TL);
    }
    if (cached) {
        display_draw_text(UI_W - 8, 20, "CACHED", DISPLAY_FONT_TINY, UI_WARN,
                          UI_BG, DISPLAY_DATUM_TR);
    }
    display_fill_rect(0, 31, UI_W, 1, UI_LINE);

    if (state == 0) {
        panel(8, 38, 96, 88, 14, UI_PANEL, UI_LINE);
        ui_draw_weather_icon(8, 38, 96, 88, 3, frame);
        display_draw_text(120, 58, "LOADING", DISPLAY_FONT_SMALL, UI_ACC_HI,
                          UI_BG, DISPLAY_DATUM_TL);
        display_draw_text(120, 80, "open-meteo.com", DISPLAY_FONT_TINY,
                          UI_MUTED, UI_BG, DISPLAY_DATUM_TL);
        for (int i = 0; i < 3; ++i) {
            display_fill_round_rect((int16_t)(120 + i * 16), 100, 8, 8, 4,
                                    ((frame / 4) % 3) == i ? UI_ACC : UI_TRACK);
        }
        display_draw_text(UI_W / 2, UI_H - 24, "turn: page   hold: back",
                          DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TC);
        return;
    }
    if (state == 2) {
        panel(8, 38, 96, 88, 14, UI_PANEL, UI_LINE);
        ui_draw_weather_icon(8, 38, 96, 88, 3, 0);
        display_draw_text(120, 54, "NO DATA", DISPLAY_FONT_SMALL, UI_WARN,
                          UI_BG, DISPLAY_DATUM_TL);
        /* 실패 사유: "Wi-Fi off", "tls/conn", "http 404", "bad json" … */
        char why[28];
        fit_text(why, sizeof(why), (reason && reason[0]) ? reason : "no answer",
                 DISPLAY_FONT_TINY, 190);
        display_draw_text(120, 78, why, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TL);
        display_draw_text(120, 94, "press: place", DISPLAY_FONT_TINY,
                          UI_ACC_HI, UI_BG, DISPLAY_DATUM_TL);
        display_draw_text(UI_W / 2, UI_H - 24, "hold: back", DISPLAY_FONT_TINY,
                          UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
        return;
    }

    /* 현재 날씨: 왼쪽 아이콘 / 가운데 세부값 / 오른쪽 큰 온도
       아이콘 패널은 y 36..124 (높이 88) — 아래 NEXT HOURS(y 126) 와 겹치지 않는다. */
    panel(8, 36, 96, 88, 14, UI_PANEL, UI_LINE);
    int code = 0;
    if (hours && nh > 0) {
        code = hours[0].code;
    } else if (days && nd > 0) {
        code = days[0].code;
    }
    ui_draw_weather_icon(8, 36, 96, 88, code, frame);

    display_font_t tf = DISPLAY_FONT_HERO;
    if (display_text_width(temp, tf) > 128) {
        tf = DISPLAY_FONT_TEXT48;
    }
    display_draw_text(254, 32, temp, tf, UI_FG, UI_BG, DISPLAY_DATUM_TC);

    char line[48];
    fit_text(line, sizeof(line), cond ? cond : "", DISPLAY_FONT_SMALL, 124);
    display_draw_text(254, 90, line, DISPLAY_FONT_SMALL, UI_ACC_HI, UI_BG,
                      DISPLAY_DATUM_TC);

    snprintf(line, sizeof(line), "FEELS %s", feels && feels[0] ? feels : "-");
    fit_text(line, sizeof(line), line, DISPLAY_FONT_TINY, 68);
    display_draw_text(112, 44, line, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                      DISPLAY_DATUM_TL);
    snprintf(line, sizeof(line), "HUM %s", humidity ? humidity : "-");
    fit_text(line, sizeof(line), line, DISPLAY_FONT_TINY, 68);
    display_draw_text(112, 58, line, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                      DISPLAY_DATUM_TL);
    snprintf(line, sizeof(line), "WIND %s", wind ? wind : "-");
    fit_text(line, sizeof(line), line, DISPLAY_FONT_TINY, 68);
    display_draw_text(112, 72, line, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                      DISPLAY_DATUM_TL);

    /* 공기질: Open-Meteo air-quality (PM10 / PM2.5) — 캐시 없으면 -- */
    if (solar_have_pm()) {
        snprintf(line, sizeof(line), "PM10 %.0f", (double)solar_pm10());
        display_draw_text(112, 88, line, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TL);
        snprintf(line, sizeof(line), "PM2.5 %.0f", (double)solar_pm25());
        display_draw_text(112, 100, line, DISPLAY_FONT_TINY, UI_MUTED, UI_BG,
                          DISPLAY_DATUM_TL);
    } else {
        display_draw_text(112, 88, "PM10 --", DISPLAY_FONT_TINY, UI_LINE,
                          UI_BG, DISPLAY_DATUM_TL);
        display_draw_text(112, 100, "PM2.5 --", DISPLAY_FONT_TINY, UI_LINE,
                          UI_BG, DISPLAY_DATUM_TL);
    }

    /* 아래: 시간별 예보(0면) / 3일 예보(1면) */
    if (page == 0) {
        if (nh > 0) {
            display_draw_text(8, 126, "NEXT HOURS", DISPLAY_FONT_TINY,
                              UI_MUTED, UI_BG, DISPLAY_DATUM_TL);
            for (int i = 0; i < nh && i < 6; ++i) {
                int cw = 51;
                int x = 6 + i * cw;
                panel(x, 136, cw - 3, 22, 7, UI_PANEL, UI_LINE);
                display_draw_text((int16_t)(x + (cw - 3) / 2), 138,
                                  hours[i].hour, DISPLAY_FONT_TINY, UI_MUTED,
                                  UI_PANEL, DISPLAY_DATUM_TC);
                char tb[8];
                snprintf(tb, sizeof(tb), "%d", hours[i].temp);
                display_draw_text((int16_t)(x + (cw - 3) / 2), 148, tb,
                                  DISPLAY_FONT_TINY, UI_FG, UI_PANEL,
                                  DISPLAY_DATUM_TC);
            }
        }
    } else {
        display_draw_text(8, 126, "3-DAY FORECAST", DISPLAY_FONT_TINY,
                          UI_MUTED, UI_BG, DISPLAY_DATUM_TL);
        for (int i = 0; i < nd && i < 3; ++i) {
            int cw = 100;
            int x = 6 + i * 104;
            panel(x, 136, cw, 22, 7, UI_PANEL, UI_LINE);
            display_draw_text((int16_t)(x + 6), 139, days[i].day,
                              DISPLAY_FONT_TINY, UI_ACC_HI, UI_PANEL,
                              DISPLAY_DATUM_TL);
            char tb[20];
            snprintf(tb, sizeof(tb), "%d/%d", days[i].tmax, days[i].tmin);
            display_draw_text((int16_t)(x + cw - 34), 139, tb,
                              DISPLAY_FONT_TINY, UI_FG, UI_PANEL,
                              DISPLAY_DATUM_TR);
            /* 24x16 칸에 맞는 압축 아이콘 (예전에는 58x40 큰 아이콘을 그려 넘쳤다) */
            wx_compact_icon(x + cw - 30, 140, 24, 16, days[i].code);
        }
    }

    display_draw_text(UI_W / 2, UI_H - 10,
                      page == 0 ? "turn: 3-day   press: place   hold: back"
                                : "turn: now   press: place   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

/* 날씨 아이콘만 부분 갱신 (애니메이션 프레임마다 전체 화면을 다시 그리지 않는다). */
void ui_weather_icon_redraw(int state, int page, int code,
                            const wx_day_t *days, int nd, int frame)
{
    if (state == 0) {
        display_fill_rect(118, 98, 62, 12, UI_BG);
        for (int i = 0; i < 3; ++i) {
            display_fill_round_rect((int16_t)(120 + i * 16), 100, 8, 8, 4,
                                    ((frame / 4) % 3) == i ? UI_ACC : UI_TRACK);
        }
        return;
    }
    if (state != 1) {
        return;
    }
    if (page == 0) {
        panel(8, 36, 96, 88, 14, UI_PANEL, UI_LINE);
        ui_draw_weather_icon(8, 36, 96, 88, code, frame);
    } else if (days) {
        for (int i = 0; i < nd && i < 3; ++i) {
            int x = 6 + i * 104;
            display_fill_rect((int16_t)(x + 68), 139, 30, 18, UI_PANEL);
            wx_compact_icon(x + 70, 140, 24, 16, days[i].code);
        }
    }
}
