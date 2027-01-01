/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Hangul bitmap font lookup.
 */
#include <stddef.h>
#include "krfont.h"

#define KR_FIRST 0xAC00u
#define KR_LAST  0xD7A3u

extern const uint8_t kr16_bin_start[] asm("_binary_kr16_bin_start");
extern const uint8_t kr10_bin_start[] asm("_binary_kr10_bin_start");
extern const uint8_t cjk16_bin_start[] asm("_binary_cjk16_bin_start");

static inline uint16_t blob_u16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

/* Binary search in a sorted uint16 code point table that follows a uint16
   count header; returns the glyph index or -1. */
static int blob_find(const uint8_t *blob, uint32_t cp)
{
    if (!blob || cp > 0xFFFFu) {
        return -1;
    }
    int n = (int)blob_u16(blob);
    int lo = 0, hi = n - 1;
    const uint8_t *tab = blob + 2;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint16_t c = blob_u16(tab + mid * 2);
        if (c == (uint16_t)cp) {
            return mid;
        }
        if (c < (uint16_t)cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return -1;
}

const uint8_t *kr10_glyph(uint32_t cp)
{
    if (cp < 0xAC00u || cp > 0xD7A3u) {
        return 0;
    }
    int i = blob_find(kr10_bin_start, cp);
    if (i < 0) {
        return 0;
    }
    int n = (int)blob_u16(kr10_bin_start);
    return kr10_bin_start + 2 + (size_t)n * 2 + (size_t)i * KRFONT10_BYTES;
}

const uint8_t *cjk16_glyph(uint32_t cp)
{
    int i = blob_find(cjk16_bin_start, cp);
    if (i < 0) {
        return 0;
    }
    int n = (int)blob_u16(cjk16_bin_start);
    return cjk16_bin_start + 2 + (size_t)n * 2 + (size_t)i * KRFONT_BYTES;
}

const uint8_t *krfont16_glyph(uint32_t cp)
{
    if (cp < KR_FIRST || cp > KR_LAST) {
        return 0;
    }
    return kr16_bin_start + (cp - KR_FIRST) * KRFONT_BYTES;
}

uint32_t krfont_utf8_next(const char *s, int *len)
{
    const uint8_t *p = (const uint8_t *)s;
    if (p[0] < 0x80) {
        *len = 1;
        return p[0];
    }
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *len = 2;
        return ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 &&
        (p[2] & 0xC0) == 0x80) {
        *len = 3;
        return ((uint32_t)(p[0] & 0x0F) << 12) |
               ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
    }
    if ((p[0] & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80 &&
        (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
        *len = 4;
        return ((uint32_t)(p[0] & 0x07) << 18) |
               ((uint32_t)(p[1] & 0x3F) << 12) |
               ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
    }
    *len = 1;
    return 0xFFFD;
}
