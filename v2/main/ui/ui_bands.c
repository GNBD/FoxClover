/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.1.0 — Extras > Bands: propagation & band condition board
 * (320x170, HMI_BANDS / HMI_BANDS_CONFIRM).
 *
 * Layout
 *   y  0..16   top bar (clock, "Bands", BLE / Wi-Fi / battery)
 *   y 19..33   summary: "B26 WINTER · SFI 105 · Kp 2 · R0" + right pills
 *              [R2!/G1! alert] [DAY/TWILIGHT/NIGHT] [overall GREAT..STORM]
 *   y 36..55   [ BC | HAM ] segmented toggle (cursor slot 0) + weather line
 *   y 58..152  9 band rows, two columns (left 5, right 4):
 *              band name + crisp rating badge (BEST/GOOD/FAIR/POOR/BAD)
 *   y ~160     hint line
 *
 * Navigation (safe — a stray press never retunes):
 *   turn : highlight toggle -> left column -> right column (wrap)
 *   press: on toggle -> switch BC / HAM instantly
 *          on a band -> confirmation sheet "Jump to 31m?" / "9580 kHz AM",
 *                       default button NO.  Only YES tunes.
 *   hold : back to Extras
 *
 * Data: solar.c SFI / Kp / R / S / G / PM2.5, weather.c location + current
 * condition, eibi_utc_now() + local time.  Offline values show "--".
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "display.h"
#include "ui.h"
#include "ui_int.h"
#include "ui_shell.h"
#include "app.h"
#include "hmi.h"
#include "band.h"
#include "eibi.h"
#include "solar.h"
#include "weather.h"
#include "lang.h"
#include "bands_model.h"

#define BD_SLOTS      10      /* 0 = BC/HAM toggle, 1..9 = band rows */
#define BD_ROWS       5       /* rows per column (left column) */

#define BD_SUM_Y      19
#define BD_PILL_H     14
#define BD_PILL_R     7

#define BD_TAB_X      8
#define BD_TAB_Y      36
#define BD_TAB_W      116
#define BD_TAB_H      19
#define BD_TAB_CW     55

#define BD_ROW_Y0     58
#define BD_ROW_P      19
#define BD_ROW_W      151
#define BD_ROW_H      18
#define BD_COL_LX     6
#define BD_COL_RX     163
#define BD_BADGE_W    46
#define BD_BADGE_H    14

static int  s_bd_set;         /* bands_set_t: 0 BC, 1 HAM */
static int  s_bd_cur;         /* cursor slot 0..9 */
static bool s_bd_yes;         /* confirmation selection; default false = NO */

/* ------------------------------------------------------------ 상태 모으기 */

static void bands_env_build(bands_cond_t *c, bands_env_t *env)
{
    memset(c, 0, sizeof(*c));
    int y = 0, mo = 1, d = 1, hh = 0, mm = 0;
    if (s_clock_set) {
        local_datetime(&y, &mo, &d, &hh, &mm);
    }
    int64_t utc = eibi_utc_now();
    c->year = y;
    c->month = mo;
    c->day = d;
    c->lat_deg = (double)weather_lat();
    c->lon_deg = (double)weather_lon();
    c->utc_min = (utc > 0) ? (int64_t)(utc / 60) : -1;
    c->have_sfi = solar_have_sfi();
    c->sfi = solar_sfi();
    c->have_kp = solar_have_kp();
    c->kp = (double)solar_kp();
    c->have_r = solar_have_r();
    c->r = solar_r();
    c->have_s = solar_have_s();
    c->s = solar_s();
    c->have_g = solar_have_g();
    c->g = solar_g();
    bands_compute_env(c, env);
}

/* ------------------------------------------------------------ 그리기 조각 */

static void bd_pill(int *right_x, int y, const char *text, uint16_t fg,
                    uint16_t bg)
{
    int tw = (int)display_text_width(text, DISPLAY_FONT_TINY);
    int w = tw + 12;
    *right_x -= w;
    display_fill_round_rect((int16_t)*right_x, (int16_t)y, (uint16_t)w,
                            (uint16_t)BD_PILL_H, BD_PILL_R, bg);
    display_draw_text((int16_t)(*right_x + w / 2), (int16_t)(y + 2), text,
                      DISPLAY_FONT_TINY, fg, bg, DISPLAY_DATUM_TC);
    *right_x -= 4;
}

static uint16_t bd_rating_bg(bands_rating_t r)
{
    switch (r) {
    case BM_BEST: return UI_ACC;
    case BM_GOOD: return UI_ACCENT_ALT;
    case BM_FAIR: return UI_FG;
    case BM_POOR: return UI_GOLD;
    default:      return UI_RED;
    }
}

static uint16_t bd_overall_bg(bands_overall_t o)
{
    switch (o) {
    case BM_OV_GREAT: return UI_ACC;
    case BM_OV_GOOD:  return UI_ACCENT_ALT;
    case BM_OV_FAIR:  return UI_FG;
    case BM_OV_STORM: return UI_RED;
    default:          return UI_GOLD;
    }
}

static void bd_summary_draw(const bands_cond_t *c, const bands_env_t *env)
{
    /* ----- 왼쪽: "B26 WINTER · SFI 105 · Kp 2 · R0" (없는 값은 --) ----- */
    char season[24];
    bands_season_text(&env->season, tr("WINTER"), tr("SUMMER"), season,
                      sizeof(season));

    char sfi_s[8], kp_s[8], r_s[8];
    if (c->have_sfi) {
        snprintf(sfi_s, sizeof(sfi_s), "%d", c->sfi);
    } else {
        snprintf(sfi_s, sizeof(sfi_s), "--");
    }
    if (c->have_kp) {
        if (fabs(c->kp - round(c->kp)) < 0.05) {
            snprintf(kp_s, sizeof(kp_s), "%.0f", c->kp);
        } else {
            snprintf(kp_s, sizeof(kp_s), "%.1f", c->kp);
        }
    } else {
        snprintf(kp_s, sizeof(kp_s), "--");
    }
    if (c->have_r) {
        snprintf(r_s, sizeof(r_s), "%d", c->r);
    } else {
        snprintf(r_s, sizeof(r_s), "--");
    }
    char vals[56];
    snprintf(vals, sizeof(vals), "· SFI %s · Kp %s · R%s", sfi_s, kp_s, r_s);

    int x = 8;
    x += (int)display_draw_text((int16_t)x, (int16_t)(BD_SUM_Y + 2), season,
                                DISPLAY_FONT_TINY, UI_ACC_HI, UI_BG,
                                DISPLAY_DATUM_TL);
    display_draw_text((int16_t)(x + 4), (int16_t)(BD_SUM_Y + 2), vals,
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TL);

    /* ----- 오른쪽 알약: [경보] [낮/밤] [종합] ----- */
    int rx = UI_W - 8;
    bands_overall_t ov = bands_overall(env, (bands_set_t)s_bd_set);
    bd_pill(&rx, BD_SUM_Y, tr(bands_overall_name(ov)), UI_ON_ACC,
            bd_overall_bg(ov));

    const char *ph = tr(bands_phase_name(env->phase));
    uint16_t ph_fg = (env->phase == BM_PHASE_DAY) ? UI_GOLD
                   : (env->phase == BM_PHASE_TWILIGHT) ? UI_ACC
                                                      : UI_ACCENT_ALT;
    bd_pill(&rx, BD_SUM_Y, ph, ph_fg, UI_CELL);

    char al[16];
    al[0] = '\0';
    if (bands_r_alert(env)) {
        snprintf(al, sizeof(al), "R%u!", (unsigned)env->r);
    } else if (bands_g_alert(env)) {
        snprintf(al, sizeof(al), "G%u!", (unsigned)env->g);
    } else if (c->have_s && c->s >= 1) {
        snprintf(al, sizeof(al), "S%u!", (unsigned)c->s);
    }
    if (al[0]) {
        bd_pill(&rx, BD_SUM_Y, al, UI_ON_ACC, UI_RED);
    }
}

static void bd_toggle_draw(bool cur0)
{
    display_fill_round_rect(BD_TAB_X, BD_TAB_Y, BD_TAB_W, BD_TAB_H, 9,
                            UI_PANEL);
    for (int i = 0; i < 2; ++i) {
        int x = BD_TAB_X + 2 + i * (BD_TAB_CW + 2);
        bool on = (i == s_bd_set);
        if (on) {
            display_fill_round_rect((int16_t)x, (int16_t)(BD_TAB_Y + 2),
                                    BD_TAB_CW, BD_TAB_H - 4, 8, UI_ACC);
        }
        display_draw_text((int16_t)(x + BD_TAB_CW / 2),
                          (int16_t)(BD_TAB_Y + BD_TAB_H / 2),
                          i ? "HAM" : "BC", DISPLAY_FONT_SMALL,
                          on ? UI_ON_ACC : (cur0 ? UI_FG : UI_MUTED),
                          on ? UI_ACC : UI_PANEL, DISPLAY_DATUM_MC);
    }
    display_draw_round_rect(BD_TAB_X, BD_TAB_Y, BD_TAB_W, BD_TAB_H, 9,
                            cur0 ? UI_ACC_HI : UI_LINE);
}

static void bd_weather_draw(void)
{
    char wt[32], wline[64];
    if (!weather_now_line(wt, sizeof(wt))) {
        return;             /* 최신 날씨 없음 → 줄을 비워 둔다 */
    }
    if (solar_have_pm()) {
        snprintf(wline, sizeof(wline), "%s · PM2.5 %.0f", wt,
                 (double)solar_pm25());
    } else {
        snprintf(wline, sizeof(wline), "%s", wt);
    }
    char fit[64];
    fit_text(fit, sizeof(fit), wline, DISPLAY_FONT_TINY, 178);
    display_draw_text(UI_W - 8, (int16_t)(BD_TAB_Y + 4), fit,
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TR);
}

static void bd_row_draw(const bands_env_t *env, const bands_entry_t *b,
                        int x, int y, bool cur)
{
    uint16_t fill = cur ? UI_HSEL : UI_PANEL;
    display_fill_round_rect((int16_t)x, (int16_t)y, BD_ROW_W, BD_ROW_H, 9,
                            fill);
    if (cur) {
        display_draw_round_rect((int16_t)x, (int16_t)y, BD_ROW_W, BD_ROW_H, 9,
                                UI_ACC);
    }
    display_draw_text((int16_t)(x + 10), (int16_t)(y + 1), b->name,
                      DISPLAY_FONT_SMALL, cur ? UI_ACC_HI : UI_FG, fill,
                      DISPLAY_DATUM_TL);

    bands_rating_t r = bands_rate(env, b);
    uint16_t bg = bd_rating_bg(r);
    int bx = x + BD_ROW_W - 8 - BD_BADGE_W;
    int by = y + (BD_ROW_H - BD_BADGE_H) / 2;
    display_fill_round_rect((int16_t)bx, (int16_t)by, BD_BADGE_W, BD_BADGE_H,
                            7, bg);
    char lbl[16];
    fit_text(lbl, sizeof(lbl), tr(bands_rating_name(r)), DISPLAY_FONT_TINY,
             BD_BADGE_W - 8);
    display_draw_text((int16_t)(bx + BD_BADGE_W / 2), (int16_t)(by + 2), lbl,
                      DISPLAY_FONT_TINY, UI_ON_ACC, bg, DISPLAY_DATUM_TC);
}

static void bd_row_xy(int band_idx, int *x, int *y)
{
    if (band_idx < BD_ROWS) {
        *x = BD_COL_LX;
        *y = BD_ROW_Y0 + band_idx * BD_ROW_P;
    } else {
        *x = BD_COL_RX;
        *y = BD_ROW_Y0 + (band_idx - BD_ROWS) * BD_ROW_P;
    }
}

void bands_redraw(void)
{
    bands_cond_t c;
    bands_env_t env;
    bands_env_build(&c, &env);

    display_fill_screen(UI_BG);
    ui_topbar_draw(tr("Bands"), NULL);

    bd_summary_draw(&c, &env);
    bd_toggle_draw(s_bd_cur == 0);
    bd_weather_draw();

    int n = 0;
    const bands_entry_t *t = bands_table((bands_set_t)s_bd_set, &n);
    for (int i = 0; i < n; ++i) {
        int x, y;
        bd_row_xy(i, &x, &y);
        bd_row_draw(&env, &t[i], x, y, (s_bd_cur == i + 1));
    }

    display_draw_text(UI_W / 2, UI_H - 9,
                      tr("turn: move   press: open   hold: back"),
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

/* ------------------------------------------------------------ 확인 시트 */

static int bd_sel_index(int count)
{
    int idx = s_bd_cur - 1;
    if (idx < 0) {
        idx = 0;
    }
    if (idx >= count) {
        idx = count - 1;
    }
    return idx;
}

static const char *bd_mode_name(uint8_t mode)
{
    switch (mode) {
    case BM_MODE_LSB: return "LSB";
    case BM_MODE_USB: return "USB";
    default:          return "AM";
    }
}

void bands_confirm_redraw(void)
{
    int n = 0;
    const bands_entry_t *t = bands_table((bands_set_t)s_bd_set, &n);
    const bands_entry_t *b = &t[bd_sel_index(n)];
    char title[48], msg[40];
    snprintf(title, sizeof(title), "%s %s?", tr("Jump to"), b->name);
    snprintf(msg, sizeof(msg), "%u kHz  %s", (unsigned)b->freq_khz,
             bd_mode_name(b->mode));
    /* 기본 선택 = NO. 확인 시트에서만 라디오를 바꾼다. */
    ui_draw_confirm(title, msg, s_bd_yes);
}

/* 확인 후 YES: 주파수 + 모드 + 밴드 동기화 후 라디오 화면으로 복귀. */
static void bands_jump(const bands_entry_t *b)
{
    uint32_t hz = (uint32_t)b->freq_khz * 1000u;
    int idx = band_index_for_freq(hz);
    if (idx < 0) {
        idx = (int)s_ui.band_idx;
    }
    s_ui.band_idx = (uint8_t)idx;
    s_ui.mode = (radio_mode_t)b->mode;
    s_ui.freq_hz = band_clamp_freq(idx, hz);
    sync_step();
    radio_apply();
    mark_change();
    s_tune_save_pending = true;
    s_tune_save_ms = now_ms();
    s_nav_ms = now_ms();
    page_radio();
    s_freq_dirty = false;
}

/* ------------------------------------------------------------ 공개 동작 */

void bands_open(void)
{
    s_bd_cur = 0;
    s_nav_ms = now_ms();
    solar_kick();               /* SFI/Kp/R/S/G 최신값 요청 (백그라운드) */
    s_hmi = HMI_BANDS;
    ui_invalidate_noflush();
    bands_redraw();
}

void bands_move(int d)
{
    if (d == 0) {
        return;
    }
    s_nav_ms = now_ms();
    int nc = (s_bd_cur + d) % BD_SLOTS;
    if (nc < 0) {
        nc += BD_SLOTS;
    }
    s_bd_cur = nc;
    bands_redraw();
}

void bands_press(void)
{
    s_nav_ms = now_ms();
    if (s_bd_cur == 0) {
        s_bd_set ^= 1;          /* BC <-> HAM 즉시 전환 */
        bands_redraw();
        return;
    }
    /* 밴드 행: 바로 튜닝하지 않고 확인 시트 (기본 NO) */
    s_bd_yes = false;
    s_hmi = HMI_BANDS_CONFIRM;
    bands_confirm_redraw();
}

void bands_back(void)
{
    shell_return();
}

void bands_confirm_move(int d)
{
    if (d == 0) {
        return;
    }
    s_nav_ms = now_ms();
    s_bd_yes = !s_bd_yes;
    bands_confirm_redraw();
}

void bands_confirm_press(void)
{
    s_nav_ms = now_ms();
    if (!s_bd_yes) {            /* NO (기본) → 라디오를 건드리지 않고 복귀 */
        s_hmi = HMI_BANDS;
        bands_redraw();
        return;
    }
    int n = 0;
    const bands_entry_t *t = bands_table((bands_set_t)s_bd_set, &n);
    int idx = bd_sel_index(n);
    s_hmi = HMI_BANDS;
    bands_jump(&t[idx]);
}

void bands_confirm_back(void)
{
    s_nav_ms = now_ms();
    s_hmi = HMI_BANDS;
    bands_redraw();
}
