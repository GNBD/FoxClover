/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Design tokens for the single dark "Slate" palette.
 *
 * One eye-safe dark theme for every screen:
 *   base surface  #0C141F  deep slate navy
 *   card surface  #152130  soft slate card
 *   primary text  #E4ECF5  calm off-white (no pure #FFFFFF glare)
 *   accent        #66C973  grass green (replaces all harsh cyan)
 *   secondary     #BAACF0  soft lavender (sparingly)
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

/* Secondary accent — soft lavender, used sparingly (page counter, Pro/RF
   badge, soft highlights); NEVER the primary selection/active accent. */
#define UI_SLATE_ACCENT_ALT    0xBD7Eu   /* #BAACF0 */
#define UI_SLATE_ACCENT_ALT_BG 0x2107u   /* #26223E  dark lavender tint */

/* Text drawn on top of the grass-green accent fill (dark navy, high contrast). */
#define UI_SLATE_ON_ACC    0x08A3u   /* #0C141F */

/* Fixed accents (not part of the runtime layout palette so the 16-entry PAL
   line of existing .layout files stays valid). */
#define UI_ACCENT_ALT      ((uint16_t)UI_SLATE_ACCENT_ALT)
#define UI_ACCENT_ALT_BG   ((uint16_t)UI_SLATE_ACCENT_ALT_BG)
#define UI_ON_ACC          ((uint16_t)UI_SLATE_ON_ACC)

/* Display brand name shown on splash / About. Single source: rename here only. */
#define UI_BRAND_NAME      "FoxClover"
