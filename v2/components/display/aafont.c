/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * 4bpp anti-aliased fonts (Liberation Sans Bold, SIL OFL 1.1).
 */
#include "aafont.h"
#include "aafont_data.h"

const aafont_t aa_font_tiny  = k_font_tiny;
const aafont_t aa_font_small = k_font_small;
const aafont_t aa_font_large = k_font_large;
const aafont_t aa_font_hero  = k_font_hero;

const aaglyph_t *aa_lookup(const aafont_t *f, uint32_t cp)
{
    if (!f || cp > 0xFFFFu) {
        return 0;
    }
    int lo = 0;
    int hi = (int)f->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint16_t c = f->cps[mid];
        if (c == (uint16_t)cp) {
            return &f->glyphs[mid];
        }
        if (c < (uint16_t)cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return 0;
}
