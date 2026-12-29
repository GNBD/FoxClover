/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Settings > Display > Theme — 2x2 visual theme picker (320x170, HMI_THEME).
 *
 * Each card is painted with ITS OWN theme palette (not the active one):
 *   - rounded panel fill + border (cursor card: accent border + outer ring)
 *   - mini two-tone FoxClover wordmark (same rule as the splash wordmark)
 *   - mini AFC pill in that theme's accent / hsel colours
 *   - theme name
 *   - 4 colour swatches: accent, alt, fg, muted
 *
 * Layout: 2 columns x 2 rows. The outer cursor ring extends 2 px beyond a
 * card, so the grid keeps >= 2 px to the top bar (y >= 18) and the bottom
 * hint line (y <= 158):
 *   x: 10..156 | 164..310      y: 22..84 | 92..154
 *
 * Turn: move cursor (0..3 wrap, only the two changed cards redraw)
 * Press: apply live (theme_apply_index → ui_theme_set + mark_change) and
 *        redraw the picker in the new theme with a short toast
 * Hold: back to the Display category (shell_return)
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
#include "splash_brand.h"
#include "lang.h"
#include "app.h"
#include "hmi.h"

#define THP_COLS    2
#define THP_X0      10
#define THP_Y0      22
#define THP_GAP     8
#define THP_CARD_W  146
#define THP_CARD_H  62
#define THP_COUNT   4

/* 카드 내부 오프셋 */
#define THP_RING    2       /* 커서 고리 두께(카드 밖으로 2 px) */
#define THP_PAD     10
#define THP_SW_W    22
#define THP_SW_H    9
#define THP_SW_GAP  6
#define THP_SW_Y    (THP_CARD_H - THP_HINT_PAD - THP_SW_H)
#define THP_HINT_PAD 8

static int s_thp_cur;       /* 0..3 */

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
    thp_wordmark(idx, x + THP_PAD, y + 5);
    thp_afc_pill(idx, x + THP_CARD_W - THP_PAD - 36, y + 6);

    /* 가운데: 테마 이름 */
    char name[16];
    fit_text(name, sizeof(name), ui_theme_def_name(idx),
             DISPLAY_FONT_SMALL, THP_CARD_W - THP_PAD * 2);
    display_draw_text((int16_t)(x + THP_PAD), (int16_t)(y + 26), name,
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

void theme_pick_draw(void)
{
    display_fill_screen(UI_BG);
    ui_topbar_draw(tr("Theme"), NULL);
    for (int i = 0; i < THP_COUNT; ++i) {
        thp_card_draw(i, i == s_thp_cur);
    }
    display_draw_text(UI_W / 2, UI_H - 11,
                      "turn: move   press: apply   hold: back",
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
}

void theme_pick_open(void)
{
    /* 커스텀 .layout(6) 처럼 0..3 밖이면 첫 카드에 커서를 둔다
       (저장값 자체는 건드리지 않는다 — 사용자가 고를 때만 바꾼다). */
    s_thp_cur = (s_theme < THP_COUNT) ? (int)s_theme : 0;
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
    s_thp_cur = wrap(s_thp_cur + d, THP_COUNT);
    if (s_thp_cur == prev) {
        return;
    }
    /* 바뀐 두 카드만 다시 그린다 */
    thp_card_draw(prev, false);
    thp_card_draw(s_thp_cur, true);
}

void theme_pick_press(void)
{
    s_nav_ms = now_ms();
    int idx = s_thp_cur;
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
