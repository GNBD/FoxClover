/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.13 — Add-ons action sheet geometry (320 x 170 LCD).
 * Pure header: the same numbers draw the sheet and are checked offscreen
 * by the host test (rows never touch the top bar 0..17 or the bottom hint
 * line 156..170).
 */
#pragma once

#include <stdbool.h>

#define ADDONS_SHEET_W        320
#define ADDONS_SHEET_H        170
#define ADDONS_SHEET_ROWS     6
#define ADDONS_SHEET_TOP      18     /* first usable row after the top bar */
#define ADDONS_SHEET_LEFT     24
#define ADDONS_SHEET_PANEL_Y  18
#define ADDONS_SHEET_PANEL_W  272
#define ADDONS_SHEET_PANEL_H  136
#define ADDONS_SHEET_BTN_X    32
#define ADDONS_SHEET_BTN_W    256
#define ADDONS_SHEET_ROW_Y0   22
#define ADDONS_SHEET_ROW_PITCH 22
#define ADDONS_SHEET_ROW_H    18
#define ADDONS_HINT_Y         160    /* centred bottom hint line (8 px) */
#define ADDONS_HINT_TOP       (ADDONS_HINT_Y - 4)   /* 156 */

static inline int addons_sheet_row_y(int i)
{
    return ADDONS_SHEET_ROW_Y0 + i * ADDONS_SHEET_ROW_PITCH;
}

/* True when every one of the 6 buttons sits below the top bar, above the
   hint line, inside the panel and never overlaps the previous button. */
static inline bool addons_sheet_layout_ok(void)
{
    if (ADDONS_SHEET_PANEL_Y < ADDONS_SHEET_TOP) {
        return false;
    }
    if (ADDONS_SHEET_PANEL_Y + ADDONS_SHEET_PANEL_H > ADDONS_HINT_TOP) {
        return false;
    }
    int prev_bottom = ADDONS_SHEET_TOP;
    for (int i = 0; i < ADDONS_SHEET_ROWS; ++i) {
        int y = addons_sheet_row_y(i);
        if (y < prev_bottom) {
            return false;
        }
        if (y + ADDONS_SHEET_ROW_H > ADDONS_SHEET_PANEL_Y + ADDONS_SHEET_PANEL_H) {
            return false;
        }
        if (y + ADDONS_SHEET_ROW_H > ADDONS_HINT_TOP) {
            return false;
        }
        prev_bottom = y + ADDONS_SHEET_ROW_H;
    }
    return true;
}
