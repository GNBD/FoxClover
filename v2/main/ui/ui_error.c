/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Non-fatal fullscreen error screen (HMI_ERROR), FoxClover 2.2.5.
 *
 * Styled after the boot crash report (main.c crash_report_screen): black
 * background, red header, white wrapped message lines, muted close hint.
 * Unlike the boot report it is NOT fatal: the radio audio keeps playing and
 * nothing is dismissed until a fresh button press (no auto-dismiss).
 *
 * Used first for add-on errors (main.c addons_take_done): an add-on that
 * ended with s_app_error now lands here instead of a 600 ms toast clipped to
 * 39 characters. The helper ui_error_show() is generic so other non-fatal
 * errors can reuse the same screen.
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
#include "ui_error_wrap.h"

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

/* Width of a substring in pixels with the SMALL font */
static int err_measure(const char *s, int len)
{
    char b[UI_ERROR_LINE_CAP];
    if (len < 0) {
        len = 0;
    }
    if (len > UI_ERROR_LINE_CAP - 1) {
        len = UI_ERROR_LINE_CAP - 1;
    }
    memcpy(b, s, (size_t)len);
    b[len] = '\0';
    return (int)display_text_width(b, DISPLAY_FONT_SMALL);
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

void ui_error_draw(void)
{
    display_fill_screen(0x0000);

    display_draw_text((int16_t)(UI_W / 2), 4, "! ERROR !", DISPLAY_FONT_TINY,
                      0xF800, 0x0000, DISPLAY_DATUM_TC);

    if (s_err_buf) {
        char sb[ERR_SRC_MAX + 1];
        snprintf(sb, sizeof(sb), "%s", err_src());
        display_draw_text((int16_t)(UI_W / 2), 16, sb, DISPLAY_FONT_SMALL,
                          0xF800, 0x0000, DISPLAY_DATUM_TC);
    }
    display_fill_rect(16, 36, UI_W - 32, 1, 0xF800);

    if (s_err_buf) {
        char lines[UI_ERROR_WRAP_LINES][UI_ERROR_LINE_CAP];
        int n = uier_wrap(err_msg(), UI_W - 20, err_measure, lines,
                          UI_ERROR_WRAP_LINES);
        for (int i = 0; i < n; ++i) {
            display_draw_text(10, (int16_t)(44 + i * 18), lines[i],
                              DISPLAY_FONT_SMALL, 0xFFFF, 0x0000,
                              DISPLAY_DATUM_TL);
        }
    }

    display_draw_text((int16_t)(UI_W / 2), 156, tr("Press button to close"),
                      DISPLAY_FONT_TINY, 0x8410, 0x0000, DISPLAY_DATUM_TC);
    display_flush();
}

/* Fresh button press: back to the radio screen. The radio was never muted. */
void ui_error_dismiss(void)
{
    page_radio();
}
