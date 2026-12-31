/*
 * SPDX-License-Identifier: MIT
 * Copyright (c) miniradio Contributors
 * Copyright (c) 2026 GNBD
 *
 * FoxClover 2.2.6: Clover-Fox animated boot splash renderer (pure math,
 * host-testable, no ESP-IDF / display dependencies).
 *
 * Everything here works on a logical RGB565 320x170 framebuffer:
 *   fx_render_bg(fb, 320, 170)          static deep-forest dual-tone glow
 *   fx_render_overlay(fb, 320, 170, t)  stem, fox ears, clover leaves, core,
 *                                       expanding radio wave arcs at time t
 * The wordmark / build number text layer lives in splash_fox_text.h (it
 * needs the anti-aliased font tables).  splash.c copies the logical frame
 * into the existing PSRAM display sprite (byte-swapped RGB565) and flushes.
 *
 * Timeline (ms):
 *   leaves bloom   40..620   (per-leaf staggered ease_out_back)
 *   fox ears perk 460..780   (ease_out_back pop from behind the leaves)
 *   ear wiggle    760..1220  (decaying 2-cycle perk wiggle)
 *   radio arcs    780..1620  (dual symmetric arcs, inner pale + outer green;
 *                             both fade completely out to alpha 0 by 1620,
 *                             2.2.8 leaves the resting frame arc-free)
 *   wordmark      880..1300  (fade + upward glide; drawn by splash_fox_text.h)
 *   build number  60..760    (subtle fade-in, y=152)
 *   total         1620
 */
#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>

/* hot pixel helpers must be inlined even at -Os (Xtensa call8 is costly) */
#define FX_INLINE static inline __attribute__((always_inline))

#define FX_W 320
#define FX_H 170
#define FX_CX 160.0f
#define FX_CY 70.0f

/* ---- timeline (milliseconds) ---- */
#define FX_T_LEAF0   40
#define FX_T_LEAF1   620
#define FX_T_EAR0    460
#define FX_T_EAR1    780
#define FX_T_WIGGLE0 760
#define FX_T_WIGGLE1 1220
#define FX_T_ARC0    780
#define FX_T_ARC1    1620
#define FX_T_WORD0   880
#define FX_T_WORD1   1300
#define FX_T_BUILD0  60
#define FX_T_BUILD1  760
#define FX_T_TOTAL   1620

/* ---- palette (24-bit hex from the approved v3 design) ---- */
#define FX_HEX_BG          0x0A100Du  /* deep forest dark */
#define FX_HEX_LAVENDER    0xB698F8u  /* fox ears outer / "Fox" */
#define FX_HEX_LAV_HI      0xC6ACFCu  /* ear rim highlight */
#define FX_HEX_EAR_INNER   0xEEE4FFu  /* inner ear / inner arc */
#define FX_HEX_CLOVER      0x37C978u  /* clover petal A / "Clover" */
#define FX_HEX_CLOVER_LT   0x56E094u  /* clover petal B */
#define FX_HEX_CLOVER_HI   0x9CF5C2u  /* inner highlight / outer arc */
#define FX_HEX_STEM        0x229858u  /* curved stem */
#define FX_HEX_CORE        0xF4FAF6u  /* soft white core dot */
#define FX_HEX_BUILD       0x768C81u  /* muted build number */

/* ---- small float helpers ---- */
FX_INLINE float fx_clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

FX_INLINE float fx_clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

FX_INLINE float fx_smooth01(float t)
{
    t = fx_clamp01(t);
    return t * t * (3.0f - 2.0f * t);
}

FX_INLINE float fx_smoothstep(float e0, float e1, float x)
{
    if (e1 == e0) {
        return x >= e1 ? 1.0f : 0.0f;
    }
    return fx_smooth01((x - e0) / (e1 - e0));
}

static inline float fx_ease_out_cubic(float t)
{
    t = fx_clamp01(t);
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}

static inline float fx_ease_out_back(float t)
{
    t = fx_clamp01(t);
    const float c1 = 1.70158f;
    const float c3 = c1 + 1.0f;
    float u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}

/* 0..1 progress of t_ms inside [t0, t1] */
static inline float fx_phase(int t_ms, int t0, int t1)
{
    if (t1 <= t0) {
        return t_ms >= t1 ? 1.0f : 0.0f;
    }
    return fx_clamp01((float)(t_ms - t0) / (float)(t1 - t0));
}

/* ---- RGB565 helpers ---- */
/* 8-bit RGB -> rounded RGB565 */
FX_INLINE uint16_t fx_rgb565(int r, int g, int b)
{
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    uint16_t r5 = (uint16_t)((r * 31 + 127) / 255);
    uint16_t g6 = (uint16_t)((g * 63 + 127) / 255);
    uint16_t b5 = (uint16_t)((b * 31 + 127) / 255);
    return (uint16_t)((r5 << 11) | (g6 << 5) | b5);
}

FX_INLINE uint16_t fx_hex565(uint32_t hex)
{
    return fx_rgb565((int)((hex >> 16) & 0xFFu),
                     (int)((hex >> 8) & 0xFFu),
                     (int)(hex & 0xFFu));
}

/* alpha 0..256 blend of fg over bg (RGB565) */
FX_INLINE uint16_t fx_blend565(uint16_t bg, uint16_t fg, int a256)
{
    if (a256 <= 0) {
        return bg;
    }
    if (a256 >= 256) {
        return fg;
    }
    int br = (bg >> 11) & 31, bgc = (bg >> 5) & 63, bb = bg & 31;
    int fr = (fg >> 11) & 31, fgc = (fg >> 5) & 63, fb = fg & 31;
    int r = br + (((fr - br) * a256 + 128) >> 8);
    int g = bgc + (((fgc - bgc) * a256 + 128) >> 8);
    int b = bb + (((fb - bb) * a256 + 128) >> 8);
    return (uint16_t)((r << 11) | (g << 5) | b);
}

/* clipped alpha-blended pixel write (alpha 0..1) */
FX_INLINE void fx_px(uint16_t *fb, int w, int h, int x, int y,
                         uint16_t col, float alpha)
{
    if ((unsigned)x >= (unsigned)w || (unsigned)y >= (unsigned)h) {
        return;
    }
    int a = (int)(alpha * 256.0f + 0.5f);
    if (a <= 0) {
        return;
    }
    uint16_t *p = &fb[y * w + x];
    *p = fx_blend565(*p, col, a);
}

/* ---- signed distance primitives (pixels) ---- */
FX_INLINE float fx_sd_circle(float px, float py, float cx, float cy, float r)
{
    float dx = px - cx, dy = py - cy;
    return sqrtf(dx * dx + dy * dy) - r;
}

/* iq's exact unsigned triangle SDF (negative inside) */
static inline float fx_sd_triangle(float px, float py,
                                   float ax, float ay, float bx, float by,
                                   float cx, float cy)
{
    float e0x = bx - ax, e0y = by - ay;
    float e1x = cx - bx, e1y = cy - by;
    float e2x = ax - cx, e2y = ay - cy;
    float v0x = px - ax, v0y = py - ay;
    float v1x = px - bx, v1y = py - by;
    float v2x = px - cx, v2y = py - cy;

    float t0 = fx_clamp01((v0x * e0x + v0y * e0y) / (e0x * e0x + e0y * e0y));
    float t1 = fx_clamp01((v1x * e1x + v1y * e1y) / (e1x * e1x + e1y * e1y));
    float t2 = fx_clamp01((v2x * e2x + v2y * e2y) / (e2x * e2x + e2y * e2y));
    float q0x = v0x - e0x * t0, q0y = v0y - e0y * t0;
    float q1x = v1x - e1x * t1, q1y = v1y - e1y * t1;
    float q2x = v2x - e2x * t2, q2y = v2y - e2y * t2;

    float s = (e0x * e2y - e0y * e2x) < 0.0f ? -1.0f : 1.0f;
    float d0 = q0x * q0x + q0y * q0y;
    float d1 = q1x * q1x + q1y * q1y;
    float d2 = q2x * q2x + q2y * q2y;
    float c0 = s * (v0x * e0y - v0y * e0x);
    float c1 = s * (v1x * e1y - v1y * e1x);
    float c2 = s * (v2x * e2y - v2y * e2x);

    float minx = d0 < d1 ? d0 : d1;
    minx = minx < d2 ? minx : d2;
    float minc = c0 < c1 ? c0 : c1;
    minc = minc < c2 ? minc : c2;
    float dist = sqrtf(minx);
    return minc > 0.0f ? -dist : dist;
}

/* iq's exact heart SDF, unit size (tip at origin, lobes toward +y) */
FX_INLINE float fx_sd_heart(float px, float py)
{
    if (px < 0.0f) {
        px = -px;
    }
    if (py + px > 1.0f) {
        float dx = px - 0.25f, dy = py - 0.75f;
        return sqrtf(dx * dx + dy * dy) - 0.35355339f;   /* sqrt(2)/4 */
    }
    float d1x = px, d1y = py - 1.0f;
    float a = px + py;
    if (a < 0.0f) {
        a = 0.0f;
    }
    float hx = 0.5f * a, hy = 0.5f * a;
    float d2x = px - hx, d2y = py - hy;
    float m = d1x * d1x + d1y * d1y;
    float n = d2x * d2x + d2y * d2y;
    float dist = sqrtf(m < n ? m : n);
    return (px - py >= 0.0f) ? dist : -dist;
}

/* distance to a circular arc on the right side (mirror x for the left):
 * circle radius r centred at origin, |atan2(py,px)| <= half_ang, round caps */
static inline float fx_sd_arc_side(float px, float py, float r, float half_ang)
{
    float len = sqrtf(px * px + py * py);
    float ang = atan2f(py, px);
    if (fabsf(ang) <= half_ang) {
        return fabsf(len - r);
    }
    float ex = r * cosf(half_ang);
    float ey = r * sinf(half_ang);
    float d1x = px - ex, d1y = py - ey;
    float d2x = px - ex, d2y = py + ey;
    float d1 = sqrtf(d1x * d1x + d1y * d1y);
    float d2 = sqrtf(d2x * d2x + d2y * d2y);
    return d1 < d2 ? d1 : d2;
}

/* ---- animation query helpers ---- */
#define FX_LEAF_STAGGER 55
#define FX_LEAF_DUR     300

static inline float fx_leaf_scale(int t_ms, int k)
{
    int start = FX_T_LEAF0 + k * FX_LEAF_STAGGER;
    if (t_ms <= start) {
        return 0.0f;
    }
    return fx_ease_out_back(fx_phase(t_ms, start, start + FX_LEAF_DUR));
}

static inline float fx_ear_scale(int t_ms)
{
    return fx_ease_out_back(fx_phase(t_ms, FX_T_EAR0, FX_T_EAR1));
}

static inline float fx_ear_angle(int t_ms, int side)
{
    if (t_ms <= FX_T_WIGGLE0 || t_ms >= FX_T_WIGGLE1) {
        return 0.0f;
    }
    float u = fx_phase(t_ms, FX_T_WIGGLE0, FX_T_WIGGLE1);
    float decay = expf(-3.2f * u) * (1.0f - u);
    return (float)side * 0.095f * decay * sinf(6.2831853f * 2.0f * u);
}

static inline float fx_word_alpha(int t_ms)
{
    return fx_ease_out_cubic(fx_phase(t_ms, FX_T_WORD0, FX_T_WORD1));
}

static inline int fx_word_dy(int t_ms)
{
    float e = fx_ease_out_cubic(fx_phase(t_ms, FX_T_WORD0, FX_T_WORD1));
    return (int)((1.0f - e) * 8.0f + 0.5f);
}

static inline float fx_build_alpha(int t_ms)
{
    return 0.35f + 0.65f * fx_smooth01(fx_phase(t_ms, FX_T_BUILD0, FX_T_BUILD1));
}

static inline float fx_core_alpha(int t_ms)
{
    return fx_smooth01(fx_phase(t_ms, 380, 620));
}

static inline float fx_stem_progress(int t_ms)
{
    return fx_ease_out_cubic(fx_phase(t_ms, 200, 560));
}

#define FX_ARC_HALF_ANGLE 0.52f   /* ±29.8° around horizontal (left/right) */

static inline void fx_arc_params(int t_ms, float *r_out, float *a_out,
                                 float *r_in, float *a_in)
{
    float u = fx_phase(t_ms, FX_T_ARC0, FX_T_ARC1);
    float e = fx_ease_out_cubic(u);
    float ro = 62.0f + 26.0f * e;
    float ao = fx_smoothstep(0.0f, 0.14f, u) *
               (1.0f - fx_smoothstep(0.42f, 0.98f, u));
    float ri = ro - 5.5f;
    float ai = fx_smoothstep(0.0f, 0.16f, u) *
               (1.0f - fx_smoothstep(0.45f, 0.85f, u));
    if (r_out) *r_out = ro;
    if (a_out) *a_out = ao;
    if (r_in) *r_in = ri;
    if (a_in) *a_in = ai;
}

/* ---- background: deep forest + dual-tone radial glow + ordered dither ---- */
static inline void fx_render_bg(uint16_t *fb, int w, int h)
{
    static const uint8_t bayer[16] = {
        0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5
    };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float r = 10.0f, g = 16.0f, b = 13.0f;
            float glow = 0.0f;
            float dx = (float)x - FX_CX;
            float dy = (float)y - 42.0f;
            float d = sqrtf(dx * dx + dy * dy);
            float t = 1.0f - d / 68.0f;
            if (t > 0.0f) {
                t = t * t * (3.0f - 2.0f * t);
                r += 0.16f * 182.0f * t;
                g += 0.16f * 152.0f * t;
                b += 0.16f * 248.0f * t;
                glow += t;
            }
            dy = (float)y - 84.0f;
            d = sqrtf(dx * dx + dy * dy);
            t = 1.0f - d / 95.0f;
            if (t > 0.0f) {
                t = t * t * (3.0f - 2.0f * t);
                r += 0.24f * 55.0f * t;
                g += 0.24f * 201.0f * t;
                b += 0.24f * 120.0f * t;
                glow += t;
            }
            /* ordered dither only where the glow varies (flat bg stays clean) */
            float dith = 0.0f;
            if (glow > 0.02f) {
                dith = ((float)bayer[((y & 3) << 2) | (x & 3)] + 0.5f) / 16.0f - 0.5f;
                if (glow < 0.15f) {
                    dith *= glow / 0.15f;
                }
            }
            int r8 = (int)fx_clampf(r + dith * 8.0f, 0.0f, 255.0f);
            int g8 = (int)fx_clampf(g + dith * 4.0f, 0.0f, 255.0f);
            int b8 = (int)fx_clampf(b + dith * 8.0f, 0.0f, 255.0f);
            fb[y * w + x] = fx_rgb565(r8, g8, b8);
        }
    }
}

/* ---- curved stem: quadratic bezier (160,80)-(160,91)-(166,99) ---- */
static inline void fx_draw_stem(uint16_t *fb, int w, int h, int t_ms)
{
    float prog = fx_stem_progress(t_ms);
    if (prog <= 0.01f) {
        return;
    }
    const int SEGS = 10;
    float px[SEGS + 1], py[SEGS + 1];
    for (int i = 0; i <= SEGS; ++i) {
        float u = (float)i / (float)SEGS;
        float mu = 1.0f - u;
        px[i] = FX_CX + 2.0f * u * mu * 0.0f + 6.0f * u * u;
        py[i] = 80.0f + 2.0f * u * mu * 11.0f + 19.0f * u * u;
    }
    int last = (int)(prog * (float)SEGS + 0.999f);
    if (last > SEGS) last = SEGS;
    uint16_t col = fx_hex565(FX_HEX_STEM);
    for (int y = (int)(FX_CY + 7.0f); y <= (int)(FX_CY + 32.0f); ++y) {
        for (int x = (int)(FX_CX - 4.0f); x <= (int)(FX_CX + 11.0f); ++x) {
            float best = 1e9f;
            for (int i = 0; i < last; ++i) {
                float ax = px[i], ay = py[i];
                float bx = px[i + 1], by = py[i + 1];
                float ex = bx - ax, ey = by - ay;
                float vx = (float)x - ax, vy = (float)y - ay;
                float len2 = ex * ex + ey * ey;
                float u = len2 > 0.0f ? fx_clamp01((vx * ex + vy * ey) / len2) : 0.0f;
                float qx = vx - ex * u, qy = vy - ey * u;
                float dd = sqrtf(qx * qx + qy * qy);
                if (dd < best) {
                    best = dd;
                }
            }
            /* partial last segment: clip by progress */
            float cov = fx_clamp01(0.5f - (best - 1.55f));
            if (cov > 0.0f) {
                fx_px(fb, w, h, x, y, col, cov * 0.95f);
            }
        }
    }
}

/* ---- fox ears: compact wide rounded triangles angled ~30° outward ---- */
static inline void fx_draw_ear(uint16_t *fb, int w, int h, int side,
                               float scale, float angle, float alpha)
{
    if (scale <= 0.02f || alpha <= 0.001f) {
        return;
    }
    float s = scale;
    float rise = (scale < 1.0f ? (1.0f - scale) * 8.0f : 0.0f);
    float bx = FX_CX + (float)side * 18.0f;
    float by = FX_CY - 12.0f + rise;
    float ca = cosf(-angle), sa = sinf(-angle);

    /* outer + inner ear triangles in local px (at scale 1): vertical outer
       edge, slanted inner edge, rounded corners via the SDF offset below */
    float t0x = (float)side * 8.5f,  t0y = -19.5f;   /* tip */
    float t1x = (float)side * 8.5f,  t1y = 0.5f;     /* outer base */
    float t2x = -(float)side * 5.5f, t2y = 0.5f;     /* inner base */
    float gx = (t0x + t1x + t2x) / 3.0f;
    float gy = (t0y + t1y + t2y) / 3.0f;
    const float k = 0.50f;
    float i0x = gx + (t0x - gx) * k + (t0x - gx) * 0.08f;
    float i0y = gy + (t0y - gy) * k + (t0y - gy) * 0.08f;
    float i1x = gx + (t1x - gx) * k + (t1x - gx) * 0.08f;
    float i1y = gy + (t1y - gy) * k + (t1y - gy) * 0.08f;
    float i2x = gx + (t2x - gx) * k + (t2x - gx) * 0.08f;
    float i2y = gy + (t2y - gy) * k + (t2y - gy) * 0.08f;

    float rad = 32.0f * s + 4.0f;
    int x0 = (int)floorf(bx - rad), x1 = (int)ceilf(bx + rad);
    int y0 = (int)floorf(by - 26.0f * s - 4.0f), y1 = (int)ceilf(by + 9.0f * s + 4.0f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= w) x1 = w - 1;
    if (y1 >= h) y1 = h - 1;

    uint16_t c_base = fx_hex565(FX_HEX_LAVENDER);
    uint16_t c_rim  = fx_hex565(FX_HEX_LAV_HI);
    uint16_t c_in   = fx_hex565(FX_HEX_EAR_INNER);
    float inv = 1.0f / (s < 0.05f ? 0.05f : s);

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            float dx = (float)x - bx, dy = (float)y - by;
            float lx = (dx * ca - dy * sa) * inv;   /* rotate by -angle then unscale */
            float ly = (dx * sa + dy * ca) * inv;
            float d = fx_sd_triangle(lx, ly, t0x, t0y, t1x, t1y, t2x, t2y) - 2.5f;
            float ds = d * s;
            float cov = fx_clamp01(0.5f - ds);
            if (cov <= 0.0f) {
                continue;
            }
            float rim = fx_clamp01(1.0f + d / 2.2f) * 0.85f;
            uint16_t col = fx_blend565(c_base, c_rim, (int)(rim * 256.0f + 0.5f));
            fx_px(fb, w, h, x, y, col, cov * alpha);
            float di = fx_sd_triangle(lx, ly, i0x, i0y, i1x, i1y, i2x, i2y) - 0.7f;
            float covi = fx_clamp01(0.5f - di * s);
            if (covi > 0.0f) {
                fx_px(fb, w, h, x, y, c_in, covi * alpha);
            }
        }
    }
}

/* ---- four-leaf clover: 4 heart petals + inner highlight + core dot ---- */
static inline void fx_draw_leaf(uint16_t *fb, int w, int h, int k,
                                float scale)
{
    if (scale <= 0.02f) {
        return;
    }
    float sx = (k & 1) ? 1.0f : -1.0f;
    float sy = (k & 2) ? 1.0f : -1.0f;
    float ox = sx * 0.70710678f, oy = sy * 0.70710678f;
    float f = 0.55f + 0.45f * fx_clampf(scale, 0.0f, 1.15f);
    float cx = FX_CX + ox * 14.4f * f;
    float cy = FX_CY + oy * 14.4f * f;
    float S = 18.5f * scale;
    float tip = 12.0f * scale;

    uint16_t c_base = fx_hex565((k == 0 || k == 3) ? FX_HEX_CLOVER
                                                  : FX_HEX_CLOVER_LT);
    uint16_t c_hi = fx_hex565(FX_HEX_CLOVER_HI);

    float ext = 13.5f * fx_clampf(scale, 0.0f, 1.15f) + 3.0f;
    int x0 = (int)floorf(cx - ext), x1 = (int)ceilf(cx + ext);
    int y0 = (int)floorf(cy - ext), y1 = (int)ceilf(cy + ext);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= w) x1 = w - 1;
    if (y1 >= h) y1 = h - 1;

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            float lx = (float)x - cx, ly = (float)y - cy;
            float u = lx * ox + ly * oy;
            float v = -lx * oy + ly * ox;
            float hx = v / S;
            float hy = (u + tip) / S;
            float d = fx_sd_heart(hx, hy) * S;
            float cov = fx_clamp01(0.5f - d);
            if (cov <= 0.0f) {
                continue;
            }
            float rcx = (float)x - FX_CX, rcy = (float)y - FX_CY;
            float rc = sqrtf(rcx * rcx + rcy * rcy);
            float hl = fx_smoothstep(14.0f, 10.5f, rc);
            uint16_t col = fx_blend565(c_base, c_hi, (int)(hl * 256.0f + 0.5f));
            fx_px(fb, w, h, x, y, col, cov);
        }
    }
}

static inline void fx_draw_core(uint16_t *fb, int w, int h, int t_ms)
{
    float a = fx_core_alpha(t_ms);
    if (a <= 0.001f) {
        return;
    }
    uint16_t col = fx_hex565(FX_HEX_CORE);
    uint16_t hi = fx_hex565(FX_HEX_CLOVER_HI);
    for (int y = (int)FX_CY - 7; y <= (int)FX_CY + 7; ++y) {
        for (int x = (int)FX_CX - 7; x <= (int)FX_CX + 7; ++x) {
            float d = fx_sd_circle((float)x, (float)y, FX_CX, FX_CY, 2.6f);
            float cov = fx_clamp01(0.5f - d);
            if (cov > 0.0f) {
                fx_px(fb, w, h, x, y, col, cov * a);
            } else {
                float g = fx_clamp01(1.0f - (d + 2.6f) / 3.5f) * 0.30f;
                if (g > 0.0f) {
                    fx_px(fb, w, h, x, y, hi, g * a);
                }
            }
        }
    }
}

/* ---- dual symmetric expanding radio wave arcs ---- */
static inline void fx_draw_arcs(uint16_t *fb, int w, int h, int t_ms)
{
    float r_out, a_out, r_in, a_in;
    fx_arc_params(t_ms, &r_out, &a_out, &r_in, &a_in);
    if (a_out <= 0.001f && a_in <= 0.001f) {
        return;
    }
    uint16_t c_out = fx_hex565(FX_HEX_CLOVER_HI);
    uint16_t c_in = fx_hex565(FX_HEX_EAR_INNER);
    int ymax = (int)(r_out * sinf(FX_ARC_HALF_ANGLE)) + 3;
    int xlo = (int)(r_out * cosf(FX_ARC_HALF_ANGLE)) - 3;
    int xhi = (int)r_out + 4;
    if (ymax > h / 2) ymax = h / 2;
    for (int y = (int)FX_CY - ymax; y <= (int)FX_CY + ymax; ++y) {
        if (y < 0 || y >= h) continue;
        for (int xsgn = -1; xsgn <= 1; xsgn += 2) {
            for (int xo = xlo; xo <= xhi; ++xo) {
                int x = (int)FX_CX + xsgn * xo;
                if (x < 0 || x >= w) continue;
                float px = (float)xo;
                float py = (float)y - FX_CY;
                if (a_in > 0.001f) {
                    float di = fx_sd_arc_side(px, py, r_in, FX_ARC_HALF_ANGLE) - 0.90f;
                    float cov = fx_clamp01(0.5f - di);
                    if (cov > 0.0f) {
                        fx_px(fb, w, h, x, y, c_in, cov * a_in);
                    }
                }
                if (a_out > 0.001f) {
                    float dout = fx_sd_arc_side(px, py, r_out, FX_ARC_HALF_ANGLE) - 1.00f;
                    float cov = fx_clamp01(0.5f - dout);
                    if (cov > 0.0f) {
                        fx_px(fb, w, h, x, y, c_out, cov * a_out);
                    }
                }
            }
        }
    }
}

/* ---- overlay (everything except the text layer) ---- */
static inline void fx_render_overlay(uint16_t *fb, int w, int h, int t_ms)
{
    if (t_ms < 0) t_ms = 0;
    if (t_ms > FX_T_TOTAL) t_ms = FX_T_TOTAL;

    fx_draw_stem(fb, w, h, t_ms);

    float es = fx_ear_scale(t_ms);
    if (es > 0.02f) {
        for (int side = -1; side <= 1; side += 2) {
            fx_draw_ear(fb, w, h, side, es, fx_ear_angle(t_ms, side), 1.0f);
        }
    }

    for (int k = 0; k < 4; ++k) {
        fx_draw_leaf(fb, w, h, k, fx_leaf_scale(t_ms, k));
    }
    fx_draw_core(fb, w, h, t_ms);
    fx_draw_arcs(fb, w, h, t_ms);
}

/* full pure frame without text (background + overlay) */
static inline void fx_render_frame_notext(uint16_t *fb, int w, int h,
                                          const uint16_t *bg, int t_ms)
{
    memcpy(fb, bg, (size_t)w * (size_t)h * sizeof(uint16_t));
    fx_render_overlay(fb, w, h, t_ms);
}

/* ========================================================================
 * FoxClover 2.2.8: fast swap565 scene renderer for the Clover-Fox splash
 *
 * Everything above stays the bit-exact reference (logical RGB565 formulas).
 * The functions below render the very same picture straight into the display
 * sprite, which stores swap565 words (byte-swapped logical RGB565), so the
 * per-frame PSRAM copy is gone and the same math is evaluated only once.
 *
 *   fx_px_sw()                same blend as fx_px(), on a swap565 buffer
 *   fx_draw_*_sw()            same geometry / colours as fx_draw_*(), but
 *                             - triangle SDF edge terms hoisted (no per-pixel
 *                               edge reconstruction), tight ear bbox
 *                             - stem keeps the minimum *squared* distance and
 *                               calls sqrtf() once per pixel
 *                             - arc bands are rasterised row by row over the
 *                               radial shell only: no atan2f/cosf/sinf and
 *                               ~2/3 fewer pixels than the full wedge box
 *   fx_scene_t                static-layer baking: the stem (settled at
 *                             560 ms) and the whole emblem (ears settled and
 *                             wiggle finished at 1220 ms) are painted into
 *                             the background buffer once, in live z-order
 *   fx_rect_t                 dirty rects: only the union of the layers live
 *                             at time t is copied / drawn / flushed
 * ===================================================================== */

/* ---- swap565 pixel write: identical math to fx_px() ---- */
FX_INLINE void fx_px_sw(uint16_t *fb, int w, int h, int x, int y,
                            uint16_t col, float alpha)
{
    if ((unsigned)x >= (unsigned)w || (unsigned)y >= (unsigned)h) {
        return;
    }
    int a = (int)(alpha * 256.0f + 0.5f);
    if (a <= 0) {
        return;
    }
    uint16_t *p = &fb[y * w + x];
    *p = __builtin_bswap16(fx_blend565(__builtin_bswap16(*p), col, a));
}

/* background rendered once, stored as swap565 (same pixels as fx_render_bg) */
static inline void fx_render_bg_sw(uint16_t *fb, int w, int h)
{
    fx_render_bg(fb, w, h);
    int n = w * h;
    for (int i = 0; i < n; ++i) {
        fb[i] = __builtin_bswap16(fb[i]);
    }
}

static inline float fx_min3f(float a, float b, float c)
{
    float m = a < b ? a : b;
    return m < c ? m : c;
}

static inline float fx_max3f(float a, float b, float c)
{
    float m = a > b ? a : b;
    return m > c ? m : c;
}

/* ---- stem: one sqrtf per pixel (minimum of squared distances) ---- */
static inline void fx_draw_stem_sw(uint16_t *fb, int w, int h, int t_ms)
{
    float prog = fx_stem_progress(t_ms);
    if (prog <= 0.01f) {
        return;
    }
    const int SEGS = 10;
    float px[SEGS + 1], py[SEGS + 1];
    for (int i = 0; i <= SEGS; ++i) {
        float u = (float)i / (float)SEGS;
        float mu = 1.0f - u;
        px[i] = FX_CX + 2.0f * u * mu * 0.0f + 6.0f * u * u;
        py[i] = 80.0f + 2.0f * u * mu * 11.0f + 19.0f * u * u;
    }
    int last = (int)(prog * (float)SEGS + 0.999f);
    if (last > SEGS) last = SEGS;
    float ax[SEGS], ay[SEGS], ex[SEGS], ey[SEGS], len2s[SEGS];
    for (int i = 0; i < last; ++i) {
        ax[i] = px[i];
        ay[i] = py[i];
        ex[i] = px[i + 1] - px[i];
        ey[i] = py[i + 1] - py[i];
        float len2 = ex[i] * ex[i] + ey[i] * ey[i];
        len2s[i] = len2 > 0.0f ? 1.0f / len2 : 0.0f;   /* 1 / len^2 */
    }
    uint16_t col = fx_hex565(FX_HEX_STEM);
    int x0 = (int)(FX_CX - 4.0f), x1 = (int)(FX_CX + 11.0f);
    int y0 = (int)(FX_CY + 7.0f), y1 = (int)(FX_CY + 32.0f);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= w) x1 = w - 1;
    if (y1 >= h) y1 = h - 1;
    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            float best2 = 1e9f;
            for (int i = 0; i < last; ++i) {
                float inv2 = len2s[i];
                float vx = (float)x - ax[i], vy = (float)y - ay[i];
                float u = inv2 > 0.0f
                    ? fx_clamp01((vx * ex[i] + vy * ey[i]) * inv2) : 0.0f;
                float qx = vx - ex[i] * u, qy = vy - ey[i] * u;
                float dd = qx * qx + qy * qy;
                if (dd < best2) {
                    best2 = dd;
                }
            }
            float best = sqrtf(best2);
            float cov = fx_clamp01(0.5f - (best - 1.55f));
            if (cov > 0.0f) {
                fx_px_sw(fb, w, h, x, y, col, cov * 0.95f);
            }
        }
    }
}

/* ---- triangle SDF with hoisted edge terms (same value as fx_sd_triangle) ---- */
typedef struct {
    float ax, ay, bx, by, cx, cy;
    float e0x, e0y, e1x, e1y, e2x, e2y;
    float il0, il1, il2;   /* 1 / |e|^2, precomputed once per triangle */
    float sgn;
} fx_tri_t;

static inline void fx_tri_setup(fx_tri_t *t, float ax, float ay,
                                float bx, float by, float cx, float cy)
{
    t->ax = ax; t->ay = ay;
    t->bx = bx; t->by = by;
    t->cx = cx; t->cy = cy;
    t->e0x = bx - ax; t->e0y = by - ay;
    t->e1x = cx - bx; t->e1y = cy - by;
    t->e2x = ax - cx; t->e2y = ay - cy;
    t->il0 = 1.0f / (t->e0x * t->e0x + t->e0y * t->e0y);
    t->il1 = 1.0f / (t->e1x * t->e1x + t->e1y * t->e1y);
    t->il2 = 1.0f / (t->e2x * t->e2x + t->e2y * t->e2y);
    t->sgn = (t->e0x * t->e2y - t->e0y * t->e2x) < 0.0f ? -1.0f : 1.0f;
}

FX_INLINE float fx_tri_sd(const fx_tri_t *t, float px, float py)
{
    float v0x = px - t->ax, v0y = py - t->ay;
    float v1x = px - t->bx, v1y = py - t->by;
    float v2x = px - t->cx, v2y = py - t->cy;
    float t0 = fx_clamp01((v0x * t->e0x + v0y * t->e0y) * t->il0);
    float t1 = fx_clamp01((v1x * t->e1x + v1y * t->e1y) * t->il1);
    float t2 = fx_clamp01((v2x * t->e2x + v2y * t->e2y) * t->il2);
    float q0x = v0x - t->e0x * t0, q0y = v0y - t->e0y * t0;
    float q1x = v1x - t->e1x * t1, q1y = v1y - t->e1y * t1;
    float q2x = v2x - t->e2x * t2, q2y = v2y - t->e2y * t2;
    float d0 = q0x * q0x + q0y * q0y;
    float d1 = q1x * q1x + q1y * q1y;
    float d2 = q2x * q2x + q2y * q2y;
    float c0 = t->sgn * (v0x * t->e0y - v0y * t->e0x);
    float c1 = t->sgn * (v1x * t->e1y - v1y * t->e1x);
    float c2 = t->sgn * (v2x * t->e2y - v2y * t->e2x);
    float minx = d0 < d1 ? d0 : d1;
    minx = minx < d2 ? minx : d2;
    float minc = c0 < c1 ? c0 : c1;
    minc = minc < c2 ? minc : c2;
    float dist = sqrtf(minx);
    return minc > 0.0f ? -dist : dist;
}

/* ---- fox ear: hoisted triangle terms + tight rotated bounding box ---- */
static inline void fx_draw_ear_sw(uint16_t *fb, int w, int h, int side,
                                  float scale, float angle, float alpha)
{
    if (scale <= 0.02f || alpha <= 0.001f) {
        return;
    }
    float s = scale;
    float rise = (scale < 1.0f ? (1.0f - scale) * 8.0f : 0.0f);
    float bx = FX_CX + (float)side * 18.0f;
    float by = FX_CY - 12.0f + rise;
    float ca = cosf(-angle), sa = sinf(-angle);

    float t0x = (float)side * 8.5f,  t0y = -19.5f;   /* tip */
    float t1x = (float)side * 8.5f,  t1y = 0.5f;     /* outer base */
    float t2x = -(float)side * 5.5f, t2y = 0.5f;     /* inner base */
    float gx = (t0x + t1x + t2x) / 3.0f;
    float gy = (t0y + t1y + t2y) / 3.0f;
    const float k = 0.50f;
    float i0x = gx + (t0x - gx) * k + (t0x - gx) * 0.08f;
    float i0y = gy + (t0y - gy) * k + (t0y - gy) * 0.08f;
    float i1x = gx + (t1x - gx) * k + (t1x - gx) * 0.08f;
    float i1y = gy + (t1y - gy) * k + (t1y - gy) * 0.08f;
    float i2x = gx + (t2x - gx) * k + (t2x - gx) * 0.08f;
    float i2y = gy + (t2y - gy) * k + (t2y - gy) * 0.08f;

    fx_tri_t tri_o, tri_i;
    fx_tri_setup(&tri_o, t0x, t0y, t1x, t1y, t2x, t2y);
    fx_tri_setup(&tri_i, i0x, i0y, i1x, i1y, i2x, i2y);

    uint16_t c_base = fx_hex565(FX_HEX_LAVENDER);
    uint16_t c_rim  = fx_hex565(FX_HEX_LAV_HI);
    uint16_t c_in   = fx_hex565(FX_HEX_EAR_INNER);
    float inv = 1.0f / (s < 0.05f ? 0.05f : s);

    /* tight world bbox: local triangle box grown by the SDF radius 2.5 plus
       the 0.5/s anti-alias band, rotated/scaled back around (bx, by). */
    float e = 2.5f + 0.5f / s + 0.05f;
    float lx0 = fx_min3f(t0x, t1x, t2x) - e, lx1 = fx_max3f(t0x, t1x, t2x) + e;
    float ly0 = fx_min3f(t0y, t1y, t2y) - e, ly1 = fx_max3f(t0y, t1y, t2y) + e;
    float wx0 = 0.0f, wx1 = 0.0f, wy0 = 0.0f, wy1 = 0.0f;
    for (int ci = 0; ci < 4; ++ci) {
        float lx = (ci & 1) ? lx1 : lx0;
        float ly = (ci & 2) ? ly1 : ly0;
        float wxo = s * (ca * lx + sa * ly);
        float wyo = s * (-sa * lx + ca * ly);
        if (ci == 0 || wxo < wx0) wx0 = wxo;
        if (ci == 0 || wxo > wx1) wx1 = wxo;
        if (ci == 0 || wyo < wy0) wy0 = wyo;
        if (ci == 0 || wyo > wy1) wy1 = wyo;
    }
    int x0 = (int)floorf(bx + wx0), x1 = (int)ceilf(bx + wx1);
    int y0 = (int)floorf(by + wy0), y1 = (int)ceilf(by + wy1);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= w) x1 = w - 1;
    if (y1 >= h) y1 = h - 1;

    for (int y = y0; y <= y1; ++y) {
        float dy = (float)y - by;
        for (int x = x0; x <= x1; ++x) {
            float dx = (float)x - bx;
            float lx = (dx * ca - dy * sa) * inv;
            float ly = (dx * sa + dy * ca) * inv;
            float d = fx_tri_sd(&tri_o, lx, ly) - 2.5f;
            float cov = fx_clamp01(0.5f - d * s);
            if (cov <= 0.0f) {
                continue;
            }
            float rim = fx_clamp01(1.0f + d * (1.0f / 2.2f)) * 0.85f;
            uint16_t col = fx_blend565(c_base, c_rim, (int)(rim * 256.0f + 0.5f));
            fx_px_sw(fb, w, h, x, y, col, cov * alpha);
            float di = fx_tri_sd(&tri_i, lx, ly) - 0.7f;
            float covi = fx_clamp01(0.5f - di * s);
            if (covi > 0.0f) {
                fx_px_sw(fb, w, h, x, y, c_in, covi * alpha);
            }
        }
    }
}

/* ---- clover heart leaf (same math as fx_draw_leaf, swap565) ---- */
/* leaf layer cache geometry (the four hearts never overlap: every covered
   pixel belongs to exactly one leaf, so one (colour, alpha) entry per pixel
   reproduces the sequential blend bit for bit) */
#define FX_LEAF_PATCH_X   138
#define FX_LEAF_PATCH_Y   48
#define FX_LEAF_PATCH_W   45
#define FX_LEAF_PATCH_H   45
#define FX_LEAF_PATCH_N   (FX_LEAF_PATCH_W * FX_LEAF_PATCH_H)

/* draw leaf k; with patch != NULL just capture (col | a256 << 16) instead */
FX_INLINE void fx_draw_leaf_sw(uint16_t *fb, int w, int h, int k,
                                   float scale, uint32_t *patch)
{
    if (scale <= 0.02f) {
        return;
    }
    float sx = (k & 1) ? 1.0f : -1.0f;
    float sy = (k & 2) ? 1.0f : -1.0f;
    float ox = sx * 0.70710678f, oy = sy * 0.70710678f;
    float f = 0.55f + 0.45f * fx_clampf(scale, 0.0f, 1.15f);
    float cx = FX_CX + ox * 14.4f * f;
    float cy = FX_CY + oy * 14.4f * f;
    float S = 18.5f * scale;
    float tip = 12.0f * scale;

    uint16_t c_base = fx_hex565((k == 0 || k == 3) ? FX_HEX_CLOVER
                                                  : FX_HEX_CLOVER_LT);
    uint16_t c_hi = fx_hex565(FX_HEX_CLOVER_HI);
    float invS = 1.0f / S;

    float ext = 13.5f * fx_clampf(scale, 0.0f, 1.15f) + 3.0f;
    int x0 = (int)floorf(cx - ext), x1 = (int)ceilf(cx + ext);
    int y0 = (int)floorf(cy - ext), y1 = (int)ceilf(cy + ext);
    if (patch) {
        if (x0 < FX_LEAF_PATCH_X) x0 = FX_LEAF_PATCH_X;
        if (y0 < FX_LEAF_PATCH_Y) y0 = FX_LEAF_PATCH_Y;
        if (x1 > FX_LEAF_PATCH_X + FX_LEAF_PATCH_W - 1) x1 = FX_LEAF_PATCH_X + FX_LEAF_PATCH_W - 1;
        if (y1 > FX_LEAF_PATCH_Y + FX_LEAF_PATCH_H - 1) y1 = FX_LEAF_PATCH_Y + FX_LEAF_PATCH_H - 1;
    } else {
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 >= w) x1 = w - 1;
        if (y1 >= h) y1 = h - 1;
    }

    for (int y = y0; y <= y1; ++y) {
        for (int x = x0; x <= x1; ++x) {
            float lx = (float)x - cx, ly = (float)y - cy;
            float u = lx * ox + ly * oy;
            float v = -lx * oy + ly * ox;
            float hx = v * invS;
            float hy = (u + tip) * invS;
            float d = fx_sd_heart(hx, hy) * S;
            float cov = fx_clamp01(0.5f - d);
            if (cov <= 0.0f) {
                continue;
            }
            float rcx = (float)x - FX_CX, rcy = (float)y - FX_CY;
            float rc = sqrtf(rcx * rcx + rcy * rcy);
            float hl = fx_smooth01((rc - 14.0f) * (1.0f / (10.5f - 14.0f)));
            uint16_t col = fx_blend565(c_base, c_hi, (int)(hl * 256.0f + 0.5f));
            if (patch) {
                int a256 = (int)(cov * 256.0f + 0.5f);
                if (a256 > 0) {
                    patch[(y - FX_LEAF_PATCH_Y) * FX_LEAF_PATCH_W +
                          (x - FX_LEAF_PATCH_X)] = (uint32_t)col | ((uint32_t)a256 << 16);
                }
            } else {
                fx_px_sw(fb, w, h, x, y, col, cov);
            }
        }
    }
}

/* ---- core dot (same math as fx_draw_core, swap565) ---- */
static inline void fx_draw_core_sw(uint16_t *fb, int w, int h, int t_ms)
{
    float a = fx_core_alpha(t_ms);
    if (a <= 0.001f) {
        return;
    }
    uint16_t col = fx_hex565(FX_HEX_CORE);
    uint16_t hi = fx_hex565(FX_HEX_CLOVER_HI);
    for (int y = (int)FX_CY - 7; y <= (int)FX_CY + 7; ++y) {
        for (int x = (int)FX_CX - 7; x <= (int)FX_CX + 7; ++x) {
            float d = fx_sd_circle((float)x, (float)y, FX_CX, FX_CY, 2.6f);
            float cov = fx_clamp01(0.5f - d);
            if (cov > 0.0f) {
                fx_px_sw(fb, w, h, x, y, col, cov * a);
            } else {
                float g = fx_clamp01(1.0f - (d + 2.6f) / 3.5f) * 0.30f;
                if (g > 0.0f) {
                    fx_px_sw(fb, w, h, x, y, hi, g * a);
                }
            }
        }
    }
}

/* ---- one radio arc (both sides) over its radial shell only ----
 * Same coverage as fx_sd_arc_side(px, py, r, FX_ARC_HALF_ANGLE) with no
 * atan2f/cosf/sinf: px >= 0 always, so |atan2(py,px)| <= half is
 * |py| <= px * tan(half); the round caps are handled by the endpoint branch.
 */
static inline void fx_draw_arc_band_sw(uint16_t *fb, int w, int h,
                                       float r, float thick, float alpha,
                                       uint16_t col, float ca, float sa,
                                       float tan_a, int xlim_lo, int xlim_hi,
                                       int ylim_lo, int ylim_hi)
{
    const float ex = r * ca;
    const float ey = r * sa;
    const float lim = thick + 0.75f;   /* cov > 0 needs |len - r| < thick+0.5 */
    const float rlo = (r - lim > 0.0f) ? (r - lim) : 0.0f;
    const float rhi = r + lim;
    const float r2hi = rhi * rhi;
    const float r2lo = rlo * rlo;
    int y0 = (int)(FX_CY - rhi) - 1;
    int y1 = (int)(FX_CY + rhi) + 1;
    if (y0 < ylim_lo) y0 = ylim_lo;
    if (y1 > ylim_hi) y1 = ylim_hi;
    if (y0 < 0) y0 = 0;
    if (y1 >= h) y1 = h - 1;
    for (int y = y0; y <= y1; ++y) {
        float py = (float)y - FX_CY;
        float apy = fabsf(py);
        float d2 = r2hi - py * py;
        if (d2 <= 0.0f) {
            continue;
        }
        float xhi_f = sqrtf(d2);
        float xlo_f = 0.0f;
        float d2lo = r2lo - py * py;
        if (d2lo > 0.0f) {
            xlo_f = sqrtf(d2lo);
        }
        float wx = (apy - 2.5f) / tan_a;   /* wedge limit incl. round-cap margin */
        if (wx > xlo_f) xlo_f = wx;
        int xa = (int)xlo_f;
        int xb = (int)xhi_f + 1;
        if (xa < xlim_lo) xa = xlim_lo;
        if (xb > xlim_hi) xb = xlim_hi;
        for (int xo = xa; xo <= xb; ++xo) {
            float px = (float)xo;
            float sd;
            if (apy <= px * tan_a) {
                sd = fabsf(sqrtf(px * px + py * py) - r);
            } else {
                float dx = px - ex;
                float dya = py - ey, dyb = py + ey;
                float d1 = sqrtf(dx * dx + dya * dya);
                float d2c = sqrtf(dx * dx + dyb * dyb);
                sd = d1 < d2c ? d1 : d2c;
            }
            float cov = fx_clamp01(0.5f - (sd - thick));
            if (cov <= 0.0f) {
                continue;
            }
            float a = cov * alpha;
            fx_px_sw(fb, w, h, (int)FX_CX + xo, y, col, a);
            fx_px_sw(fb, w, h, (int)FX_CX - xo, y, col, a);
        }
    }
}

/* ---- dual symmetric expanding radio wave arcs (swap565, fast) ---- */
static inline void fx_draw_arcs_sw(uint16_t *fb, int w, int h, int t_ms)
{
    float r_out, a_out, r_in, a_in;
    fx_arc_params(t_ms, &r_out, &a_out, &r_in, &a_in);
    if (a_out <= 0.001f && a_in <= 0.001f) {
        return;
    }
    const float ca = cosf(FX_ARC_HALF_ANGLE);
    const float sa = sinf(FX_ARC_HALF_ANGLE);
    const float tan_a = sa / ca;
    /* same scan window as fx_draw_arcs() (the 2.2.7 reference clips the
       arc ends at xlo/xhi/ymax; keep the identical window for pixel parity) */
    int ymax = (int)(r_out * sa) + 3;
    int xlo = (int)(r_out * ca) - 3;
    int xhi = (int)r_out + 4;
    if (ymax > h / 2) ymax = h / 2;
    int ylo_w = (int)FX_CY - ymax, yhi_w = (int)FX_CY + ymax;
    if (a_in > 0.001f) {
        fx_draw_arc_band_sw(fb, w, h, r_in, 0.90f, a_in,
                            fx_hex565(FX_HEX_EAR_INNER), ca, sa, tan_a,
                            xlo, xhi, ylo_w, yhi_w);
    }
    if (a_out > 0.001f) {
        fx_draw_arc_band_sw(fb, w, h, r_out, 1.00f, a_out,
                            fx_hex565(FX_HEX_CLOVER_HI), ca, sa, tan_a,
                            xlo, xhi, ylo_w, yhi_w);
    }
}

/* ---- static-layer baking + dirty rects ----
 * FX_T_BAKE_LEAF   : all four hearts are exactly scale 1.0 from 505 ms on
 *                    (last leaf: 40 + 3*55 + 300) -> captured once as a
 *                    45x45 (colour, alpha) patch, applied after the ears so
 *                    the live z-order stays stem -> ears -> leaves -> core.
 * FX_T_BAKE_STEM   : fx_stem_progress() is exactly 1.0 from 560 ms on.
 * FX_T_BAKE_EMBLEM : ear pop ends at 780 ms and the wiggle is exactly 0 from
 *                    1220 ms (FX_T_WIGGLE1), core alpha is 1.0 since 620 ms
 *                    -> the whole emblem is static and painted into bg.
 */
#define FX_T_BAKE_LEAF    (FX_T_LEAF0 + 3 * FX_LEAF_STAGGER + FX_LEAF_DUR)
#define FX_T_BAKE_STEM    560
#define FX_T_BAKE_EMBLEM  FX_T_WIGGLE1

#define FX_BAKE_NONE      0
#define FX_BAKE_LEAF      1
#define FX_BAKE_STEM      2
#define FX_BAKE_EMBLEM    3

/* dirty boxes (x, y, w, h) that cover every pixel the live layers touch;
   test_v228 replays every 60 fps slot and fails if any pixel escapes. */
#define FX_BOX_EMBLEM_X   112
#define FX_BOX_EMBLEM_Y   30
#define FX_BOX_EMBLEM_W   97
#define FX_BOX_EMBLEM_H   73
#define FX_BOX_ARCS_X     66
#define FX_BOX_ARCS_Y     22
#define FX_BOX_ARCS_W     189
#define FX_BOX_ARCS_H     97

typedef struct {
    int x, y, w, h;            /* half-open pixel rect */
} fx_rect_t;

static inline fx_rect_t fx_rect_make(int x, int y, int w, int h)
{
    fx_rect_t r = { x, y, w, h };
    return r;
}

static inline int fx_rect_empty(fx_rect_t r)
{
    return r.w <= 0 || r.h <= 0;
}

static inline fx_rect_t fx_rect_union(fx_rect_t a, fx_rect_t b)
{
    if (fx_rect_empty(a)) return b;
    if (fx_rect_empty(b)) return a;
    int x0 = a.x < b.x ? a.x : b.x;
    int y0 = a.y < b.y ? a.y : b.y;
    int ax1 = a.x + a.w, bx1 = b.x + b.w;
    int ay1 = a.y + a.h, by1 = b.y + b.h;
    int x1 = ax1 > bx1 ? ax1 : bx1;
    int y1 = ay1 > by1 ? ay1 : by1;
    return fx_rect_make(x0, y0, x1 - x0, y1 - y0);
}

static inline fx_rect_t fx_rect_clip(fx_rect_t r, int w, int h)
{
    if (fx_rect_empty(r)) return fx_rect_make(0, 0, 0, 0);
    int x0 = r.x < 0 ? 0 : r.x;
    int y0 = r.y < 0 ? 0 : r.y;
    int x1 = r.x + r.w > w ? w : r.x + r.w;
    int y1 = r.y + r.h > h ? h : r.y + r.h;
    if (x1 <= x0 || y1 <= y0) return fx_rect_make(0, 0, 0, 0);
    return fx_rect_make(x0, y0, x1 - x0, y1 - y0);
}

typedef struct {
    uint16_t *bg;          /* PSRAM swap565 background, baked in place        */
    uint32_t *leaf_patch;  /* optional FX_LEAF_PATCH_N swap565 col | a256<<16 */
    int       w, h;
    int       baked;       /* FX_BAKE_*                                       */
    int       tbaked;      /* bit0 build number, bit1 wordmark baked into bg  */
} fx_scene_t;

static inline void fx_scene_init(fx_scene_t *sc, uint16_t *bg,
                                 uint32_t *leaf_patch, int w, int h)
{
    sc->bg = bg;
    sc->leaf_patch = leaf_patch;
    sc->w = w;
    sc->h = h;
    sc->baked = FX_BAKE_NONE;
    sc->tbaked = 0;
    fx_render_bg_sw(bg, w, h);
}

/* apply the captured leaf layer onto fb (exact single-blend per pixel) */
static inline void fx_leaf_patch_apply_sw(uint16_t *fb, int w, int h,
                                          const uint32_t *patch)
{
    for (int py = 0; py < FX_LEAF_PATCH_H; ++py) {
        int y = FX_LEAF_PATCH_Y + py;
        if ((unsigned)y >= (unsigned)h) continue;
        const uint32_t *row = patch + py * FX_LEAF_PATCH_W;
        for (int px = 0; px < FX_LEAF_PATCH_W; ++px) {
            uint32_t e = row[px];
            if (e == 0) continue;
            int x = FX_LEAF_PATCH_X + px;
            if ((unsigned)x >= (unsigned)w) continue;
            uint16_t *p = &fb[y * w + x];
            uint16_t v = __builtin_bswap16(*p);
            v = fx_blend565(v, (uint16_t)(e & 0xFFFFu), (int)(e >> 16));
            *p = __builtin_bswap16(v);
        }
    }
}

/* paint the settled stem into bg (same draw call as the live frame) */
static inline void fx_bake_stem_sw(uint16_t *bg, int w, int h)
{
    fx_draw_stem_sw(bg, w, h, FX_T_BAKE_STEM);
}

/* paint the settled emblem into bg in live z-order: ears (scale 1, angle 0),
   the four leaves (patch when available) and the core dot; the stem was
   baked earlier and stays underneath */
static inline void fx_bake_emblem_sw(uint16_t *bg, int w, int h,
                                     const uint32_t *leaf_patch)
{
    fx_draw_ear_sw(bg, w, h, -1, 1.0f, 0.0f, 1.0f);
    fx_draw_ear_sw(bg, w, h,  1, 1.0f, 0.0f, 1.0f);
    if (leaf_patch) {
        fx_leaf_patch_apply_sw(bg, w, h, leaf_patch);
    } else {
        for (int k = 0; k < 4; ++k) {
            fx_draw_leaf_sw(bg, w, h, k, 1.0f, NULL);
        }
    }
    fx_draw_core_sw(bg, w, h, FX_T_BAKE_EMBLEM);
}

/* capture the leaf layer once all four hearts rest at scale 1.0 */
static inline void fx_bake_leaf_sw(uint32_t *patch)
{
    memset(patch, 0, (size_t)FX_LEAF_PATCH_N * sizeof(uint32_t));
    for (int k = 0; k < 4; ++k) {
        fx_draw_leaf_sw(NULL, 0, 0, k, 1.0f, patch);
    }
}

/* bake settled static groups into bg; returns bitmask of what happened now
 * (0x1 emblem box needs a refresh, 0x2 arcs) */
static inline int fx_scene_bake(fx_scene_t *sc, int t_ms)
{
    int did = 0;
    if (sc->baked < FX_BAKE_LEAF && sc->leaf_patch &&
        t_ms >= FX_T_BAKE_LEAF) {
        fx_bake_leaf_sw(sc->leaf_patch);
        sc->baked = FX_BAKE_LEAF;
    }
    if (sc->baked < FX_BAKE_STEM && t_ms >= FX_T_BAKE_STEM) {
        if (sc->baked < FX_BAKE_LEAF) {
            sc->baked = FX_BAKE_LEAF;      /* no patch storage: keep drawing */
        }
        fx_bake_stem_sw(sc->bg, sc->w, sc->h);
        sc->baked = FX_BAKE_STEM;
        did |= 1;
    }
    if (sc->baked < FX_BAKE_EMBLEM && t_ms >= FX_T_BAKE_EMBLEM) {
        if (sc->baked < FX_BAKE_STEM) {
            fx_bake_stem_sw(sc->bg, sc->w, sc->h);
        }
        fx_bake_emblem_sw(sc->bg, sc->w, sc->h,
                          sc->baked >= FX_BAKE_LEAF ? sc->leaf_patch : NULL);
        sc->baked = FX_BAKE_EMBLEM;
        did |= 1;
    }
    return did;
}

/* live layers for time t, drawn on top of the (possibly baked) background */
static inline void fx_scene_overlay(const fx_scene_t *sc, uint16_t *dst, int t_ms)
{
    if (t_ms < 0) t_ms = 0;
    if (t_ms > FX_T_TOTAL) t_ms = FX_T_TOTAL;
    int w = sc->w, h = sc->h;
    if (sc->baked < FX_BAKE_STEM) {
        fx_draw_stem_sw(dst, w, h, t_ms);
    }
    if (sc->baked < FX_BAKE_EMBLEM) {
        float es = fx_ear_scale(t_ms);
        if (es > 0.02f) {
            for (int side = -1; side <= 1; side += 2) {
                fx_draw_ear_sw(dst, w, h, side, es,
                               fx_ear_angle(t_ms, side), 1.0f);
            }
        }
        if (sc->baked >= FX_BAKE_LEAF && sc->leaf_patch) {
            fx_leaf_patch_apply_sw(dst, w, h, sc->leaf_patch);
        } else {
            for (int k = 0; k < 4; ++k) {
                fx_draw_leaf_sw(dst, w, h, k, fx_leaf_scale(t_ms, k), NULL);
            }
        }
        fx_draw_core_sw(dst, w, h, t_ms);
    }
    fx_draw_arcs_sw(dst, w, h, t_ms);
}

/* bounding box of the live layers (no text) at time t */
static inline fx_rect_t fx_scene_overlay_rect(const fx_scene_t *sc, int t_ms,
                                              int baked_now)
{
    fx_rect_t r = fx_rect_make(0, 0, 0, 0);
    if (sc->baked < FX_BAKE_EMBLEM || (baked_now & 1)) {
        r = fx_rect_union(r, fx_rect_make(FX_BOX_EMBLEM_X, FX_BOX_EMBLEM_Y,
                                          FX_BOX_EMBLEM_W, FX_BOX_EMBLEM_H));
    }
    if (t_ms >= FX_T_ARC0) {
        r = fx_rect_union(r, fx_rect_make(FX_BOX_ARCS_X, FX_BOX_ARCS_Y,
                                          FX_BOX_ARCS_W, FX_BOX_ARCS_H));
    }
    return fx_rect_clip(r, sc->w, sc->h);
}
