/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Design tokens for the dark UI themes (all dark, eye-safe):
 *
 *   Clover    (default)  grass green  #66C973 + lavender #BAACF0
 *   Lavender             soft lavender #BAACF0 on deep plum slate
 *   Blue                 crisp blue    #5FA8E8 on slate navy
 *   Amber                warm amber   #E8B04C on warm charcoal
 *
 * The tokens below are the Clover palette (index 0).  The other three
 * palettes live in ui_core.c (ui_theme_set) and fill the same runtime
 * ui_pal[] slots, so every screen follows the selected theme.
 *
 * RGB565 values are precomputed so the UI code never shifts channels at run time.
 * Pure white / black are kept only for the QR code (it needs maximum contrast).
 */
#pragma once

#include <stdint.h>

#define UI_SLATE_BG        0x08A3u   /* #0C141F */
#define UI_SLATE_PANEL     0x1106u   /* #152130 */
#define UI_SLATE_CELL      0x1947u   /* #1A2A3C */
#define UI_SLATE_HL        0x1988u   /* #1F3046 */
#define UI_SLATE_HSEL      0x19C6u   /* #1C3A30  selected card (green tinted) */
#define UI_SLATE_LINE      0x29EAu   /* #2A3E55 */
#define UI_SLATE_TRACK     0x2188u   /* #203247 */
#define UI_SLATE_FG        0xE77Eu   /* #E4ECF5 */
#define UI_SLATE_MUTED     0x8CD6u   /* #8A9BB3 */
#define UI_SLATE_ACC       0x664Eu   /* #66C973  grass green */
#define UI_SLATE_ACC_HI    0x8F13u   /* #8FE39B  lighter green (text on dark) */
#define UI_SLATE_GOLD      0xEE2Du   /* #E8C46A */
#define UI_SLATE_OK        0x664Eu   /* #66C973 */
#define UI_SLATE_WARN      0xED89u   /* #E9B04C */
#define UI_SLATE_RED       0xE34Du   /* #E56B6B */
#define UI_SLATE_BLUE      0x7D9Cu   /* #7DB2E0  calm sky (legacy blue spots) */

/* Secondary accent — soft lavender in the default theme. */
#define UI_SLATE_ACCENT_ALT    0xBD7Eu   /* #BAACF0 */
#define UI_SLATE_ACCENT_ALT_BG 0x2107u   /* #26223E  dark lavender tint */

/* Text drawn on top of the accent fill (dark navy, high contrast). */
#define UI_SLATE_ON_ACC    0x08A3u   /* #0C141F */

/* Runtime theme slots (set by ui_theme_set, index 0 = Clover). */
extern uint16_t ui_alt_color;        /* secondary accent */
extern uint16_t ui_alt_bg_color;     /* secondary accent tint background */
extern uint16_t ui_on_acc_color;     /* text on the accent fill */

/* Fixed accents (not part of the runtime layout palette so the 16-entry PAL
   line of existing .layout files stays valid). */
#define UI_ACCENT_ALT      (ui_alt_color)
#define UI_ACCENT_ALT_BG   (ui_alt_bg_color)
#define UI_ON_ACC          (ui_on_acc_color)

/* Display brand name shown on splash / About. Single source: rename here only. */
#define UI_BRAND_NAME      "FoxClover"
#define UI_BRAND_FOX       "Fox"
#define UI_BRAND_CLOVER    "Clover"

/* Fixed two-tone brand colours (independent of the selected theme). */
#define UI_BRAND_FOX_COL    0xBD7Eu   /* #BAACF0 lavender */
#define UI_BRAND_CLOVER_COL 0x664Eu   /* #66C973 grass green */

/* Theme count / names (index = stored theme value 0..3). */
#define UI_THEME_COUNT 4
