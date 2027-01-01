/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Non-fatal fullscreen error screen (HMI_ERROR), FoxClover 2.2.5.
 *
 * 2.2.10 redesign: calm, theme-linked (UI_BG / UI_PANEL / UI_LINE / UI_ACC /
 * UI_FG / UI_MUTED — all four themes), no black/red crash styling and no
 * emoji. A small circular "!" icon, a polite two-line message, then the Lua
 * error split into Where / Code / Message rows by ui_error_parse.h, and a
 * tiny (10 px) footer hint. The radio audio keeps playing and nothing is
 * dismissed until a fresh button press (no auto-dismiss).
 *
 * The message and source strings live in one lazily allocated PSRAM block
 * (0 B internal RAM .bss beyond a single pointer).
 *
 * This source file is licensed under the MIT License.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "esp_heap_caps.h"
#include "display.h"
#include "ui.h"
#include "ui_int.h"
#include "app.h"
#include "hmi.h"
#include "lang.h"
#include "ui_error_parse.h"

#define ERR_MSG_MAX 160
#define ERR_SRC_MAX 24
#define ERR_BUF_CAP (ERR_MSG_MAX + 1 + ERR_SRC_MAX + 1)

/* PSRAM: [message ERR_MSG_MAX+1][source ERR_SRC_MAX+1] */
static char *s_err_buf;

static char *err_msg(void)
{
    return s_err_buf;
}

static char *err_src(void)
{
    return s_err_buf + ERR_MSG_MAX + 1;
}

void ui_error_show(const char *source, const char *msg)
{
    if (!s_err_buf) {
        s_err_buf = (char *)heap_caps_malloc(
            ERR_BUF_CAP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_err_buf) {
            s_err_buf = (char *)malloc(ERR_BUF_CAP);
        }
    }
    if (!s_err_buf) {
        return;
    }
    snprintf(err_msg(), ERR_MSG_MAX + 1, "%s", msg ? msg : "");
    snprintf(err_src(), ERR_SRC_MAX + 1, "%s",
             (source && source[0]) ? source : tr("Error"));
    s_hmi = HMI_ERROR;
    s_nav_ms = now_ms();
    ui_error_draw();
}

static void err_row(int y, const char *label, const char *value, uint16_t col)
{
    display_draw_text(20, (int16_t)y, label, DISPLAY_FONT_TINY, UI_MUTED,
                      UI_PANEL, DISPLAY_DATUM_TL);
    char vb[80];
    /* 2.2.10: 10 px (Galmuri9 kr10) values keep three 15 px rows crisp and
       un-clipped (file + line fits in 240 px). */
    fit_text(vb, sizeof(vb), (value && value[0]) ? value : "-",
             DISPLAY_FONT_TINY, 240);
    display_draw_text(64, (int16_t)(y + 1), vb, DISPLAY_FONT_TINY, col, UI_PANEL,
                      DISPLAY_DATUM_TL);
}

void ui_error_draw(void)
{
    display_fill_screen(UI_BG);

    /* Minimal circular "!" icon (no text face, no emoji). */
    display_fill_circle(30, 46, 17, UI_ACC);
    display_fill_circle(30, 46, 14, UI_BG);
    display_fill_round_rect(28, 35, 4, 13, 2, UI_ACC_HI);
    display_fill_circle(30, 54, 2, UI_ACC_HI);

    /* Polite two-line message (tr() across all supported languages). */
    char mb[72];
    fit_text(mb, sizeof(mb), tr("The add-on hit a problem."),
             DISPLAY_FONT_SMALL, 258);
    display_draw_text(54, 30, mb, DISPLAY_FONT_SMALL, UI_FG, UI_BG,
                      DISPLAY_DATUM_TL);
    fit_text(mb, sizeof(mb), tr("It stopped for now."),
             DISPLAY_FONT_SMALL, 258);
    display_draw_text(54, 47, mb, DISPLAY_FONT_SMALL, UI_FG, UI_BG,
                      DISPLAY_DATUM_TL);

    display_fill_rect(12, 69, UI_W - 24, 1, UI_LINE);

    uier_parts_t p;
    uier_parse(s_err_buf ? err_src() : "", s_err_buf ? err_msg() : "", &p);

    panel(8, 78, 304, 62, 10, UI_PANEL, UI_LINE);
    err_row(86, tr("Where"), p.loc, UI_FG);
    err_row(101, tr("Code"), p.code, UI_ACC_HI);
    err_row(116, tr("Message"), p.detail, UI_FG);

    display_draw_text((int16_t)(UI_W / 2), 154,
                      tr("Press button to return to radio"),
                      DISPLAY_FONT_TINY, UI_MUTED, UI_BG, DISPLAY_DATUM_TC);
    display_flush();
}

/* Fresh button press: back to the radio screen. The radio was never muted. */
void ui_error_dismiss(void)
{
    page_radio();
}
