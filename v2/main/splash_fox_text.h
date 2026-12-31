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

/* ========================================================================
 * FoxClover 2.2.8: sparse glyph pixel caches + fast scene frame
 *
 * The wordmark and build number never move except for the wordmark's small
 * upward glide (dy 8..0), so each string is rasterised ONCE into a compact
 * list of non-transparent pixels: 9 bit x, 8 bit y, 4 bit alpha, 1 bit tone.
 * Drawing then just blends those pixels with the exact fx_px() math, no
 * glyph table lookup, no nibble decode, no empty-pixel scan per frame.
 * ===================================================================== */

#define FX_TPX_X_MASK    0x1FFu
#define FX_TPX_Y_SHIFT   9
#define FX_TPX_Y_MASK    0xFFu
#define FX_TPX_A_SHIFT   17
#define FX_TPX_A_MASK    0xFu
#define FX_TPX_COL_BIT   21u

typedef struct {
    uint32_t *px;      /* packed pixels; NULL for a count-only pass          */
    int       cap;     /* capacity of px[] in pixels                         */
    int       count;   /* pixels needed / stored                             */
    int       x0, y0, x1, y1;   /* bounding box of stored pixels (x1,y1 excl) */
} fx_text_cache_t;

static inline void fx_tc_reset(fx_text_cache_t *c, uint32_t *buf, int cap)
{
    c->px = buf;
    c->cap = buf ? cap : 0;
    c->count = 0;
    c->x0 = 1 << 30; c->y0 = 1 << 30;
    c->x1 = -1;      c->y1 = -1;
}

static inline void fx_tc_put(fx_text_cache_t *c, int x, int y, int a4, int colbit)
{
    if (x < c->x0) c->x0 = x;
    if (y < c->y0) c->y0 = y;
    if (x + 1 > c->x1) c->x1 = x + 1;
    if (y + 1 > c->y1) c->y1 = y + 1;
    if (c->px && c->count < c->cap) {
        c->px[c->count] = ((uint32_t)x & FX_TPX_X_MASK) |
                          (((uint32_t)y & FX_TPX_Y_MASK) << FX_TPX_Y_SHIFT) |
                          (((uint32_t)a4 & FX_TPX_A_MASK) << FX_TPX_A_SHIFT) |
                          (colbit ? (1u << FX_TPX_COL_BIT) : 0u);
    }
    c->count++;
}

/* rasterise one ASCII string exactly like fx_draw_text_alpha() visits it */
static inline void fx_tc_run(fx_text_cache_t *c, int w, int h, const aafont_t *f,
                             const char *s, int tx, int ty, int colbit)
{
    if (!f || !s) {
        return;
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
                int x = left + gx, y = top + gy;
                if ((unsigned)x >= (unsigned)w || (unsigned)y >= (unsigned)h) {
                    continue;
                }
                fx_tc_put(c, x, y, (int)a4, colbit);
            }
        }
        pen += (int)g->adv;
    }
}

/* two-tone wordmark cache: "Fox" (tone 0) + "Clover" (tone 1), y = 117 */
static inline void fx_tc_wordmark(fx_text_cache_t *c, uint32_t *buf, int cap,
                                  int w, int h)
{
    fx_tc_reset(c, buf, cap);
    int wf = fx_text_width(&aa_font_large, "Fox");
    int wc = fx_text_width(&aa_font_large, "Clover");
    int x0 = (w - (wf + wc)) / 2;
    fx_tc_run(c, w, h, &aa_font_large, "Fox", x0, 117, 0);
    fx_tc_run(c, w, h, &aa_font_large, "Clover", x0 + wf, 117, 1);
}

/* build number cache at y = 152 (aa_font_tiny, muted tone 0) */
static inline void fx_tc_build(fx_text_cache_t *c, uint32_t *buf, int cap,
                               int w, int h, const char *build_no)
{
    fx_tc_reset(c, buf, cap);
    if (!build_no || !build_no[0]) {
        return;
    }
    int bw = fx_text_width(&aa_font_tiny, build_no);
    fx_tc_run(c, w, h, &aa_font_tiny, build_no, (w - bw) / 2, 152, 0);
}

/* blend cached pixels into a swap565 buffer (identical to fx_px math) */
static inline void fx_tc_draw_sw(uint16_t *fb, int w, int h,
                                 const fx_text_cache_t *c, int dy,
                                 uint16_t col0, uint16_t col1, float alpha)
{
    if (!c->px || c->count <= 0 || alpha <= 0.003f) {
        return;
    }
    if (alpha > 1.0f) {
        alpha = 1.0f;
    }
    for (int i = 0; i < c->count; ++i) {
        uint32_t p = c->px[i];
        int x = (int)(p & FX_TPX_X_MASK);
        int y = (int)((p >> FX_TPX_Y_SHIFT) & FX_TPX_Y_MASK) + dy;
        int a4 = (int)((p >> FX_TPX_A_SHIFT) & FX_TPX_A_MASK);
        uint16_t col = (p & (1u << FX_TPX_COL_BIT)) ? col1 : col0;
        fx_px_sw(fb, w, h, x, y, col, alpha * (float)a4 / 15.0f);
    }
}

/* complete fast frame straight into a swap565 buffer (the display sprite).
 * full != 0 refreshes the whole screen (first frame, final resting frame).
 * Returns the half-open dirty rect that was refreshed; every pixel outside
 * it is untouched and already correct. */
static inline fx_rect_t fx_scene_draw(fx_scene_t *sc, uint16_t *dst, int t_ms,
                                      const fx_text_cache_t *word,
                                      const fx_text_cache_t *build,
                                      int full)
{
    int t = t_ms < 0 ? 0 : (t_ms > FX_T_TOTAL ? FX_T_TOTAL : t_ms);
    int baked_now = fx_scene_bake(sc, t);
    int w = sc->w, h = sc->h;
    uint16_t c_build = fx_hex565(FX_HEX_BUILD);
    uint16_t c_lav = fx_hex565(FX_HEX_LAVENDER);
    uint16_t c_clv = fx_hex565(FX_HEX_CLOVER);

    /* once settled, the two text layers are painted into bg (they sit above
       everything, and neither overlaps the arcs): afterwards they cost 0 */
    if (!(sc->tbaked & 1) && t >= FX_T_BUILD1 && build && build->px &&
        build->count > 0) {
        fx_tc_draw_sw(sc->bg, w, h, build, 0, c_build, c_build, 1.0f);
        sc->tbaked |= 1;
        baked_now |= 4;
    }
    if (!(sc->tbaked & 2) && t >= FX_T_WORD1 && word && word->px &&
        word->count > 0) {
        fx_tc_draw_sw(sc->bg, w, h, word, 0, c_lav, c_clv, 1.0f);
        sc->tbaked |= 2;
        baked_now |= 8;
    }

    fx_rect_t r;
    if (full) {
        r = fx_rect_make(0, 0, w, h);
    } else {
        r = fx_scene_overlay_rect(sc, t, baked_now & 3);
        if (build && build->count > 0 && (!(sc->tbaked & 1) || (baked_now & 4))) {
            r = fx_rect_union(r, fx_rect_make(build->x0, build->y0,
                                              build->x1 - build->x0,
                                              build->y1 - build->y0));
        }
        if (word && word->count > 0 &&
            ((fx_word_alpha(t) > 0.003f && !(sc->tbaked & 2)) || (baked_now & 8))) {
            /* cover the whole 8 px glide range so the rows the wordmark
               leaves behind while gliding up are restored from bg too */
            r = fx_rect_union(r, fx_rect_make(word->x0, word->y0,
                                              word->x1 - word->x0,
                                              word->y1 - word->y0 + 8));
        }
        r = fx_rect_clip(r, w, h);
    }

    /* background (+ baked layers), both buffers swap565 -> plain rows */
    if (!fx_rect_empty(r)) {
        for (int y = r.y; y < r.y + r.h; ++y) {
            memcpy(&dst[y * w + r.x], &sc->bg[y * w + r.x],
                   (size_t)r.w * sizeof(uint16_t));
        }
    }
    fx_scene_overlay(sc, dst, t);
    if (!(sc->tbaked & 1) && build && build->count > 0) {
        fx_tc_draw_sw(dst, w, h, build, 0, c_build, c_build, fx_build_alpha(t));
    }
    if (!(sc->tbaked & 2) && word && word->count > 0) {
        float wa = fx_word_alpha(t);
        if (wa > 0.003f) {
            fx_tc_draw_sw(dst, w, h, word, fx_word_dy(t), c_lav, c_clv, wa);
        }
    }
    return r;
}
