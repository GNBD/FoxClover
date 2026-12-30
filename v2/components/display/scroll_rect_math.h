/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * Pure pixel-scroll helper for display_scroll_rect() / Lua mr.scroll_rect()
 * (FoxClover 2.2.2). No ESP-IDF or LovyanGFX headers so the host test can
 * compile and exercise the exact bounds/shift math.
 *
 * Pixels are 16-bit words (swap565 raw sprite words in the firmware). Positive
 * dx moves content right, positive dy moves content down; vacated pixels are
 * filled with raw_fill. The rectangle is clamped to [0,sw) x [0,sh).
 * |dx| >= w or |dy| >= h fills the whole clamped rectangle.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int x0;
    int y0;
    int x1;
    int y1;
} scroll_rect_t;

static inline bool scroll_rect_clamp(int16_t x, int16_t y, uint16_t w,
                                     uint16_t h, int sw, int sh,
                                     scroll_rect_t *r)
{
    if (!r || w == 0 || h == 0) {
        return false;
    }
    int32_t x0 = x;
    int32_t y0 = y;
    int32_t x1 = (int32_t)x + (int32_t)w;
    int32_t y1 = (int32_t)y + (int32_t)h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > sw) x1 = sw;
    if (y1 > sh) y1 = sh;
    if (x0 >= x1 || y0 >= y1) {
        return false;
    }
    r->x0 = (int)x0;
    r->y0 = (int)y0;
    r->x1 = (int)x1;
    r->y1 = (int)y1;
    return true;
}

static inline void scroll_rect_apply(uint16_t *buf, int stride, int sw, int sh,
                                     int16_t x, int16_t y, uint16_t w,
                                     uint16_t h, int16_t dx, int16_t dy,
                                     uint16_t raw_fill)
{
    scroll_rect_t r;
    if (!buf || stride <= 0 || !scroll_rect_clamp(x, y, w, h, sw, sh, &r)) {
        return;
    }
    const int rx = r.x0;
    const int ry = r.y0;
    const int rw = r.x1 - r.x0;
    const int rh = r.y1 - r.y0;

    /* vertical shift first (whole rows) */
    const int vdy = (int)dy;
    if (vdy >= rh || vdy <= -rh) {
        for (int row = 0; row < rh; ++row) {
            uint16_t *dst = buf + (size_t)(ry + row) * stride + rx;
            for (int col = 0; col < rw; ++col) {
                dst[col] = raw_fill;
            }
        }
    } else if (vdy > 0) {
        for (int row = rh - 1; row >= vdy; --row) {
            uint16_t *dst = buf + (size_t)(ry + row) * stride + rx;
            const uint16_t *src =
                buf + (size_t)(ry + row - vdy) * stride + rx;
            memmove(dst, src, (size_t)rw * sizeof(uint16_t));
        }
        for (int row = 0; row < vdy; ++row) {
            uint16_t *dst = buf + (size_t)(ry + row) * stride + rx;
            for (int col = 0; col < rw; ++col) {
                dst[col] = raw_fill;
            }
        }
    } else if (vdy < 0) {
        const int ady = -vdy;
        for (int row = 0; row < rh - ady; ++row) {
            uint16_t *dst = buf + (size_t)(ry + row) * stride + rx;
            const uint16_t *src =
                buf + (size_t)(ry + row + ady) * stride + rx;
            memmove(dst, src, (size_t)rw * sizeof(uint16_t));
        }
        for (int row = rh - ady; row < rh; ++row) {
            uint16_t *dst = buf + (size_t)(ry + row) * stride + rx;
            for (int col = 0; col < rw; ++col) {
                dst[col] = raw_fill;
            }
        }
    }

    /* horizontal shift within each row */
    const int hdx = (int)dx;
    if (hdx != 0) {
        for (int row = 0; row < rh; ++row) {
            uint16_t *line = buf + (size_t)(ry + row) * stride + rx;
            if (hdx >= rw || hdx <= -rw) {
                for (int col = 0; col < rw; ++col) {
                    line[col] = raw_fill;
                }
            } else if (hdx > 0) {
                memmove(line + hdx, line,
                        (size_t)(rw - hdx) * sizeof(uint16_t));
                for (int col = 0; col < hdx; ++col) {
                    line[col] = raw_fill;
                }
            } else {
                const int adx = -hdx;
                memmove(line, line + adx,
                        (size_t)(rw - adx) * sizeof(uint16_t));
                for (int col = rw - adx; col < rw; ++col) {
                    line[col] = raw_fill;
                }
            }
        }
    }
}
