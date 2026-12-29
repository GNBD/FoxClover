/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Settings > Display > Theme — 2x2 visual theme picker (320x170, HMI_THEME)
 * with a slim full-width "Custom Layout" bar underneath (FoxClover 2.2.0).
 *
 * Each card is painted with ITS OWN theme palette (not the active one):
 *   - rounded panel fill + border (cursor card: accent border + outer ring)
 *   - mini two-tone FoxClover wordmark (same rule as the splash wordmark)
 *   - mini AFC pill in that theme's accent / hsel colours
 *   - theme name
 *   - 4 colour swatches: accent, alt, fg, muted
 *
 * Layout (320x170, top bar ends y=17, bottom hint at y=159):
 *   cards: x 10..156 | 164..310      y 20..73 | 78..131  (ring +/-2 px)
 *   bar  : x 10..310                 y 138..153 (ring 136..155)
 *
 * Cursor 0..3 = preset cards, 4 = Custom Layout bar.
 * Turn: move cursor (0..4 wrap)
 * Press: card -> apply theme live; bar -> open the /flash/ui .layout picker
 * Hold: back to the Display category (shell_return)
 *
 * Custom Layout picker (HMI_THEME_CUSTOM):
 *   Back (row 0) + every *.layout in /flash/ui (ui_runtime_list, alphabetical).
 *   Selecting one activates it (UI_THEME_CUSTOM) right away. No .layout files
 *   shows "No .layout in /ui" cleanly. Custom palettes keep the fixed
 *   two-tone "FoxClover" splash wordmark (splash_brand.h).
 *
 * This source file is licensed under the MIT License.
 */
#include <stdio.h>
#include <string.h>

#include "display.h"
#include "ui.h"
#include "ui_int.h"
#include "ui_shell.h"
#include "ui_tokens.h"
#include "ui_runtime.h"
#include "splash_brand.h"
#include "lang.h"
#include "app.h"
#include "hmi.h"

#define THP_COLS    2
#define THP_X0      10
#define THP_Y0      20
#define THP_GAP     5
#define THP_CARD_W  146
#define THP_CARD_H  53
#define THP_COUNT   4

/* Custom Layout bar (slim pill under the 2x2 grid) */
#define THP_CUSTOM  4
#define THP_BAR_X   10
#define THP_BAR_Y   138
#define THP_BAR_W   300
#define THP_BAR_H   15

/* 카드 내부 오프셋 */
#define THP_RING    2       /* 커서 고리 두께(카드 밖으로 2 px) */
#define THP_PAD     10
#define THP_SW_W    22
#define THP_SW_H    9
#define THP_SW_GAP  6
#define THP_SW_Y    (THP_CARD_H - 14)
#define THP_HINT_PAD 8

#define TC_MAX      32      /* /flash/ui 의 .layout 최대 목록 */

static int s_thp_cur;       /* 0..3 cards, 4 = Custom Layout bar */

/* Custom Layout picker state */
static char s_tc_names[TC_MAX][UI_RUNTIME_NAME_MAX + 1];
static int  s_tc_n;
static int  s_tc_cur;

static void thp_card_xy(int idx, int *x, int *y)
{
    int col = idx % THP_COLS;
    int row = (idx / THP_COLS) % 2;
    *x = THP_X0 + col * (THP_CARD_W + THP_GAP);
    *y = THP_Y0 + row * (THP_CARD_H + THP_GAP);
}

/* 미니 테마 워드마크: 스플래시 규칙과 동일 (Clover→"Clover", Lavender→"Fox",
   Blue/Amber→두 가지 색 "FoxClover", 여기서는 그 테마 색 사용) */
static void thp_wordmark(int idx, int x, int y)
{
    display_font_t f = DISPLAY_FONT_SMALL;
    uint16_t fill = ui_theme_pal(idx, UI_TS_PANEL);
    if (idx == SPLASH_THEME_CLOVER) {
        display_draw_text((int16_t)x, (int16_t)y, UI_BRAND_CLOVER, f,
                          UI_BRAND_CLOVER_COL, fill, DISPLAY_DATUM_TL);
        return;
    }
    if (idx == SPLASH_THEME_LAVENDER) {
        display_draw_text((int16_t)x, (int16_t)y, UI_BRAND_FOX, f,
                          UI_BRAND_FOX_COL, fill, DISPLAY_DATUM_TL);
        return;
    }
    int wa = (int)display_text_width(UI_BRAND_FOX, f);
    display_draw_text((int16_t)x, (int16_t)y, UI_BRAND_FOX, f,
                      UI_BRAND_FOX_COL, fill, DISPLAY_DATUM_TL);
    display_draw_text((int16_t)(x + wa), (int16_t)y, UI_BRAND_CLOVER, f,
                      ui_theme_pal(idx, UI_TS_ACC), fill, DISPLAY_DATUM_TL);
}

/* 미니 AFC 알약 (그 테마의 accent / hsel 색) */
static void thp_afc_pill(int idx, int x, int y)
{
    const int w = 36;
    const int h = 14;
    uint16_t fill = ui_theme_pal(idx, UI_TS_HSEL);
    uint16_t fg = ui_theme_pal(idx, UI_TS_ACC_HI);
    uint16_t dot = ui_theme_pal(idx, UI_TS_ACC);
    display_fill_round_rect((int16_t)x, (int16_t)y, (uint16_t)w,
                            (uint16_t)h, 7, fill);
    display_fill_circle((int16_t)(x + 8), (int16_t)(y + h / 2), 2, dot);
    display_draw_text((int16_t)(x + 14), (int16_t)(y + 2), "AFC",
                      DISPLAY_FONT_TINY, fg, fill, DISPLAY_DATUM_TL);
}

/* 카드 하나를 통째로 그린다 (커서 카드가 아니면 이전 고리까지 지운다) */
static void thp_card_draw(int idx, bool cur)
{
    if (idx < 0 || idx >= THP_COUNT) {
        return;
    }
    int x, y;
    thp_card_xy(idx, &x, &y);

    /* 카드 + 커서 고리 영역을 현재 화면 배경으로 먼저 지운다 */
    display_fill_rect((int16_t)(x - THP_RING), (int16_t)(y - THP_RING),
                      (uint16_t)(THP_CARD_W + THP_RING * 2),
                      (uint16_t)(THP_CARD_H + THP_RING * 2), UI_BG);

    uint16_t panel = ui_theme_pal(idx, UI_TS_PANEL);
    uint16_t acc = ui_theme_pal(idx, UI_TS_ACC);
    uint16_t line = ui_theme_pal(idx, UI_TS_LINE);
    uint16_t fg = ui_theme_pal(idx, UI_TS_FG);
    uint16_t muted = ui_theme_pal(idx, UI_TS_MUTED);
    uint16_t alt = ui_theme_pal(idx, UI_TS_ALT);

    /* 라운드 패널 + 테두리 (+ 커서 바깥 고리) */
    display_fill_round_rect((int16_t)x, (int16_t)y, THP_CARD_W, THP_CARD_H,
                            12, panel);
    display_draw_round_rect((int16_t)x, (int16_t)y, THP_CARD_W, THP_CARD_H,
                            12, cur ? acc : line);
    if (cur) {
        display_draw_round_rect((int16_t)(x - THP_RING), (int16_t)(y - THP_RING),
                                THP_CARD_W + THP_RING * 2,
                                THP_CARD_H + THP_RING * 2, 14, acc);
    }

    /* 윗줄: 미니 워드마크 (왼쪽) + 미니 AFC 알약 (오른쪽) */
    thp_wordmark(idx, x + THP_PAD, y + 4);
    thp_afc_pill(idx, x + THP_CARD_W - THP_PAD - 36, y + 5);

    /* 가운데: 테마 이름 */
    char name[16];
    fit_text(name, sizeof(name), ui_theme_def_name(idx),
             DISPLAY_FONT_SMALL, THP_CARD_W - THP_PAD * 2);
    display_draw_text((int16_t)(x + THP_PAD), (int16_t)(y + 21), name,
                      DISPLAY_FONT_SMALL, fg, panel, DISPLAY_DATUM_TL);

    /* 아랫줄: 색 스와치 4개 (accent, alt, fg, muted) — 가로 가운데 정렬 */
    const int sw_total = 4 * THP_SW_W + 3 * THP_SW_GAP;
    int sx = x + (THP_CARD_W - sw_total) / 2;
    int sy = y + THP_SW_Y;
    const uint16_t sw[4] = { acc, alt, fg, muted };
    for (int i = 0; i < 4; ++i) {
        display_fill_round_rect((int16_t)(sx + i * (THP_SW_W + THP_SW_GAP)),
                                (int16_t)sy, THP_SW_W, THP_SW_H, 4, sw[i]);
    }
}

static int tc_scan(void)
{
    s_tc_n = ui_runtime_list(s_tc_names, TC_MAX);
    if (s_tc_n < 0) {
        s_tc_n = 0;
    }
    if (s_tc_n > TC_MAX) {
        s_tc_n = TC_MAX;
    }
    return s_tc_n;
}

/* 슬림 Custom Layout 바: 왼쪽 이름, 오른쪽 활성 .layout 이름 / 개수 안내 */
static void thp_bar_draw(bool cur)
{
    /* 이전 커서 고리까지 지운다 */
    display_fill_rect((int16_t)(THP_BAR_X - THP_RING),
                      (int16_t)(THP_BAR_Y - THP_RING),
                      (uint16_t)(THP_BAR_W + THP_RING * 2),
                      (uint16_t)(THP_BAR_H + THP_RING * 2), UI_BG);

    uint16_t fill = cur ? UI_HSEL : UI_PANEL;
    display_fill_round_rect((int16_t)THP_BAR_X, (int16_t)THP_BAR_Y,
                            (uint16_t)THP_BAR_W, (uint16_t)THP_BAR_H, 7, fill);
    display_draw_round_rect((int16_t)THP_BAR_X, (int16_t)THP_BAR_Y,
                            (uint16_t)THP_BAR_W, (uint16_t)THP_BAR_H, 7,
                            cur ? UI_ACC : UI_LINE);
    if (cur) {
        display_draw_round_rect((int16_t)(THP_BAR_X - THP_RING),
                                (int16_t)(THP_BAR_Y - THP_RING),
                                (uint16_t)(THP_BAR_W + THP_RING * 2),
                                (uint16_t)(THP_BAR_H + THP_RING * 2), 9,
                                UI_ACC);
    }

    display_draw_text((int16_t)(THP_BAR_X + 10),
                      (int16_t)(THP_BAR_Y + 4), "Custom Layout",
                      DISPLAY_FONT_TINY, cur ? UI_ACC_HI : UI_FG, fill,
                      DISPLAY_DATUM_TL);

    int n = tc_scan();
    char right[32];
    if (s_theme == UI_THEME_CUSTOM && ui_runtime_active_name()[0]) {
        snprintf(right, sizeof(right), "%s", ui_runtime_active_name());
    } else if (n > 0) {
        snprintf(right, sizeof(right), "%d layout%s", n, n == 1 ? "" : "s");
    } else {
        snprintf(right, sizeof(right), "no .layout");
    }
    char fit[32];
    fit_text(fit, sizeof(fit), right, DISPLAY_FONT_TINY, 150);
    display_draw_text((int16_t)(THP_BAR_X + THP_BAR_W - 10),
                      (int16_t)(THP_BAR_Y + 4), fit, DISPLAY_FONT_TINY,
                      cur ? UI_FG : UI_MUTED, fill, DISPLAY_DATUM_TR);
}

void theme_pick_draw(void)
{
    display_fill_screen(UI_BG);
    ui_topbar_draw(tr("Theme"), NULL);
    for (int i = 0; i < THP_COUNT; ++i) {
        thp_card_draw(i, i == s_thp_cur);
    }
    thp_bar_draw(s_thp_cur == THP_CUSTOM);
    display_draw_text(UI_W / 2, UI_H - 11,
                      "turn: move   press: apply   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

void theme_pick_open(void)
{
    /* 커스텀 .layout(6) 처럼 0..3 밖이면 Custom Layout 바에 커서를 둔다
       (저장값 자체는 건드리지 않는다 — 사용자가 고를 때만 바꾼다). */
    if (s_theme < THP_COUNT) {
        s_thp_cur = (int)s_theme;
    } else if (s_theme == UI_THEME_CUSTOM) {
        s_thp_cur = THP_CUSTOM;
    } else {
        s_thp_cur = 0;
    }
    s_hmi = HMI_THEME;
    s_nav_ms = now_ms();
    ui_invalidate_noflush();
    theme_pick_draw();
}

void theme_pick_move(int d)
{
    if (d == 0) {
        return;
    }
    s_nav_ms = now_ms();
    int prev = s_thp_cur;
    s_thp_cur = wrap(s_thp_cur + d, THP_COUNT + 1);
    if (s_thp_cur == prev) {
        return;
    }
    /* 바뀐 카드/바만 다시 그린다 */
    if (prev < THP_COUNT) {
        thp_card_draw(prev, false);
    } else if (prev == THP_CUSTOM) {
        thp_bar_draw(false);
    }
    if (s_thp_cur < THP_COUNT) {
        thp_card_draw(s_thp_cur, true);
    } else {
        thp_bar_draw(true);
    }
}

void theme_pick_press(void)
{
    s_nav_ms = now_ms();
    int idx = s_thp_cur;
    if (idx == THP_CUSTOM) {
        /* /flash/ui 의 .layout 자동 목록 (ui_runtime_list, 알파벳순) */
        theme_custom_open();
        return;
    }
    /* 라이브 적용: 커스텀 런타임 해제 + s_theme + ui_theme_set + mark_change */
    theme_apply_index(idx);
    ui_invalidate_noflush();
    theme_pick_draw();
    toast(ui_theme_def_name(idx));
}

void theme_pick_back(void)
{
    shell_return();
}

/* ------------------------------------------- Custom Layout 목록 (HMI_THEME_CUSTOM) */

#define TC_ROWS  4
#define TC_RH    30
#define TC_GAP   3
#define TC_Y0    24

static void tc_draw(void)
{
    display_fill_screen(UI_BG);
    int total = 1 + s_tc_n;            /* row 0 = Back */
    int pages = (total + TC_ROWS - 1) / TC_ROWS;
    int page = s_tc_cur / TC_ROWS;
    char right[16];
    if (pages > 1) {
        snprintf(right, sizeof(right), "%d/%d", page + 1, pages);
    } else {
        right[0] = '\0';
    }
    ui_topbar_draw(tr("Custom UI"), right[0] ? right : NULL);

    int top = page * TC_ROWS;
    for (int i = 0; i < TC_ROWS; ++i) {
        int idx = top + i;
        if (idx >= total) {
            break;
        }
        int y = TC_Y0 + i * (TC_RH + TC_GAP);
        bool cur = (idx == s_tc_cur);
        uint16_t fill = cur ? UI_HSEL : UI_PANEL;
        display_fill_round_rect(6, (int16_t)y, UI_W - 12, TC_RH, 12, fill);
        if (cur) {
            display_draw_round_rect(6, (int16_t)y, UI_W - 12, TC_RH, 12, UI_ACC);
        }
        const char *label = (idx == 0) ? tr("Back") : s_tc_names[idx - 1];
        bool active = (idx > 0 && s_theme == UI_THEME_CUSTOM &&
                       strcmp(s_tc_names[idx - 1], ui_runtime_active_name()) == 0);
        char lbl[32];
        fit_text(lbl, sizeof(lbl), label, DISPLAY_FONT_SMALL, UI_W - 110);
        display_draw_text(22, (int16_t)(y + 7), lbl, DISPLAY_FONT_SMALL,
                          cur ? UI_ACC_HI : UI_FG, fill, DISPLAY_DATUM_TL);
        if (active) {
            display_draw_text(UI_W - 18, (int16_t)(y + 10), tr("active"),
                              DISPLAY_FONT_TINY, UI_OK, fill, DISPLAY_DATUM_TR);
        } else if (idx == 0) {
            display_draw_text(UI_W - 18, (int16_t)(y + 10), "layout files",
                              DISPLAY_FONT_TINY, UI_MUTED, fill,
                              DISPLAY_DATUM_TR);
        }
    }

    if (s_tc_n == 0) {
        display_draw_text(UI_W / 2, 86, tr("No .layout in /ui"),
                          DISPLAY_FONT_SMALL, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    }

    display_draw_text(UI_W / 2, UI_H - 10,
                      "turn: move   press: apply   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

void theme_custom_open(void)
{
    tc_scan();
    s_tc_cur = 0;                      /* Back 부터 */
    s_hmi = HMI_THEME_CUSTOM;
    s_nav_ms = now_ms();
    ui_invalidate_noflush();
    tc_draw();
}

void theme_custom_draw(void)
{
    tc_draw();
}

void theme_custom_move(int d)
{
    if (d == 0) {
        return;
    }
    s_nav_ms = now_ms();
    int total = 1 + s_tc_n;
    s_tc_cur = wrap(s_tc_cur + d, total);
    tc_draw();
}

void theme_custom_press(void)
{
    s_nav_ms = now_ms();
    if (s_tc_cur <= 0 || s_tc_cur > s_tc_n) {
        theme_pick_open();             /* Back (또는 빈 목록) */
        return;
    }
    const char *name = s_tc_names[s_tc_cur - 1];
    if (ui_runtime_activate(name)) {
        s_theme = UI_THEME_CUSTOM;
        ui_runtime_apply_theme();
        mark_change();
        theme_pick_open();
        toast("LAYOUT APPLIED");
    } else {
        tc_draw();
        toast("LAYOUT FAILED");
    }
}

void theme_custom_back(void)
{
    theme_pick_open();
}
