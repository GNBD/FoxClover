/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.6: Clover-Fox splash text layer (anti-aliased 4bpp fonts).
 *
 * Draws the two-tone wordmark ("Fox" in soft lavender #B698F8, "Clover" in
 * clover green #37C978) with the 880..1300 ms fade + upward glide, and the
 * muted build number at y=152 (tiny font).  Uses the firmware's own AA font
 * tables (aa_font_large / aa_font_tiny from the display component), so the
 * letters stay crisp while blending directly onto the animated frame.
 */
#pragma once

#include <stdint.h>
#include "splash_fox.h"
#include "aafont.h"

/* advance width of an ASCII string in font f */
static inline int fx_text_width(const aafont_t *f, const char *s)
{
    int w = 0;
    if (!f || !s) {
        return 0;
    }
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        const aaglyph_t *g = aa_lookup(f, (uint32_t)*p);
        if (g) {
            w += (int)g->adv;
        }
    }
    return w;
}

/* draw an ASCII string (top-left line box at tx,ty) with global alpha 0..1 */
static inline void fx_draw_text_alpha(uint16_t *fb, int w, int h,
                                      int tx, int ty, const aafont_t *f,
                                      const char *s, uint16_t fg, float alpha)
{
    if (!f || !s || alpha <= 0.003f) {
        return;
    }
    if (alpha > 1.0f) {
        alpha = 1.0f;
    }
    int baseline = ty + (int)f->ascent;
    int pen = tx;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        const aaglyph_t *g = aa_lookup(f, (uint32_t)*p);
        if (!g) {
            continue;
        }
        if (g->w == 0 || g->h == 0) {
            pen += (int)g->adv;
            continue;
        }
        const uint8_t *src = f->data + g->off;
        int rowbytes = ((int)g->w + 1) >> 1;
        int left = pen + (int)g->left;
        int top = baseline + (int)g->top;
        for (int gy = 0; gy < (int)g->h; ++gy) {
            const uint8_t *row = src + gy * rowbytes;
            for (int gx = 0; gx < (int)g->w; ++gx) {
                uint8_t byte = row[gx >> 1];
                unsigned a4 = (gx & 1) ? (byte & 0x0Fu) : (byte >> 4);
                if (a4 == 0) {
                    continue;
                }
                fx_px(fb, w, h, left + gx, top + gy, fg,
                      alpha * (float)a4 / 15.0f);
            }
        }
        pen += (int)g->adv;
    }
}

/* wordmark + build number layer for time t_ms */
static inline void fx_text_layer(uint16_t *fb, int w, int h, int t_ms,
                                 const char *build_no)
{
    /* build number: subtle muted fade-in at y=152 (aa_font_tiny) */
    if (build_no && build_no[0]) {
        float ba = fx_build_alpha(t_ms);
        int bw = fx_text_width(&aa_font_tiny, build_no);
        fx_draw_text_alpha(fb, w, h, (w - bw) / 2, 152, &aa_font_tiny,
                           build_no, fx_hex565(FX_HEX_BUILD), ba);
    }
    /* two-tone wordmark: "Fox" lavender + "Clover" clover green */
    float wa = fx_word_alpha(t_ms);
    if (wa > 0.003f) {
        int dy = fx_word_dy(t_ms);
        const aafont_t *f = &aa_font_large;
        const char *fox = "Fox";
        const char *clv = "Clover";
        int wf = fx_text_width(f, fox);
        int wc = fx_text_width(f, clv);
        int x0 = (w - (wf + wc)) / 2;
        int ty = 117 + dy;
        fx_draw_text_alpha(fb, w, h, x0, ty, f, fox,
                           fx_hex565(FX_HEX_LAVENDER), wa);
        fx_draw_text_alpha(fb, w, h, x0 + wf, ty, f, clv,
                           fx_hex565(FX_HEX_CLOVER), wa);
    }
}

/* complete frame: static background + overlay + text layer */
static inline void fx_render_frame(uint16_t *fb, int w, int h,
                                   const uint16_t *bg, int t_ms,
                                   const char *build_no)
{
    memcpy(fb, bg, (size_t)w * (size_t)h * sizeof(uint16_t));
    fx_render_overlay(fb, w, h, t_ms);
    fx_text_layer(fb, w, h, t_ms, build_no);
}
