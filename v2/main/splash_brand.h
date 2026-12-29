/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Pure splash wordmark rules shared by the firmware (ui_core.c) and the host
 * test (test/host/test_splash_brand.py). No hardware or UI dependencies.
 *
 *   0 Clover   -> "Clover"    single colour, clover green #66C973
 *   1 Lavender -> "Fox"       single colour, lavender     #BAACF0
 *   2 Blue     -> "FoxClover" two-tone, Fox #BAACF0 + Clover theme accent #5FA8E8
 *   3 Amber    -> "FoxClover" two-tone, Fox #BAACF0 + Clover theme accent #E8B04C
 *   other (custom .layout palette, 6) -> "FoxClover" fixed two-tone
 *                                        (#BAACF0 + #66C973)
 */
#pragma once

#include <stdbool.h>

#include "ui_tokens.h"

#define SPLASH_THEME_CLOVER   0
#define SPLASH_THEME_LAVENDER 1
#define SPLASH_THEME_BLUE     2
#define SPLASH_THEME_AMBER    3

/* Wordmark text for a theme index (0..3, anything else = custom palette). */
static inline const char *splash_word(int theme)
{
    switch (theme) {
    case SPLASH_THEME_CLOVER:   return UI_BRAND_CLOVER;
    case SPLASH_THEME_LAVENDER: return UI_BRAND_FOX;
    case SPLASH_THEME_BLUE:
    case SPLASH_THEME_AMBER:    return UI_BRAND_NAME;
    default:                    return UI_BRAND_NAME;   /* custom palette */
    }
}

/* Single-colour wordmark: Clover -> green "Clover", Lavender -> lavender "Fox". */
static inline bool splash_single_word(int theme)
{
    return theme == SPLASH_THEME_CLOVER || theme == SPLASH_THEME_LAVENDER;
}

/* Two-tone with the Clover half in the selected theme's primary accent
   (Blue / Amber only; custom palettes keep the fixed brand two-tone). */
static inline bool splash_theme_two_tone(int theme)
{
    return theme == SPLASH_THEME_BLUE || theme == SPLASH_THEME_AMBER;
}

/* FoxClover 2.1.0 — left-to-right colour wipe replacing the old loading bar.
   The wordmark is brushed in muted grey across its whole width, then the
   theme colours are painted on top inside a clip rectangle whose width grows
   with pct (0..100):
       clip x = word_x .. word_x + word_w * pct / 100
   Monotonic, works for 3-letter "Fox", 6-letter "Clover" and 9-letter
   "FoxClover" alike. Returns the clip width in pixels (0..word_w). */
static inline int splash_wipe_clip_w(int word_w, int pct)
{
    if (word_w <= 0 || pct <= 0) {
        return 0;
    }
    if (pct >= 100) {
        return word_w;
    }
    int w = (word_w * pct) / 100;
    if (w < 0) {
        w = 0;
    }
    if (w > word_w) {
        w = word_w;
    }
    return w;
}
