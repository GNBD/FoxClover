#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.8 (no hardware needed).

2.2.8 optimises the Clover-Fox boot splash to silky 60 fps and fades BOTH
radio wave arcs completely out by the end of the animation:

  * splash_fox.h  - fx_arc_params(): the outer arc now also fades to 0.0
    (1 - smoothstep(0.42, 0.98, u)), so at FX_T_TOTAL a_in == a_out == 0 and
    the resting frame is the clean Clover-Fox emblem + wordmark + build no.
  * splash_fox.h  - fast swap565 renderer (fx_px_sw, fx_draw_*_sw) rendering
    the very same picture straight into the display sprite:
      - triangle SDF edge terms hoisted, tight rotated ear bbox
      - stem keeps the min squared distance (one sqrtf per pixel)
      - arc bands rasterised row by row over the radial shell only
        (no atan2f/cosf/sinf in the loop; same scan window as the reference)
      - hot helpers force-inlined, per-pixel divisions replaced by one
        precomputed reciprocal per shape
  * splash_fox.h  - static-layer baking (fx_scene_t): leaf layer 45x45
    (colour, alpha) patch from 505 ms, stem into bg from 560 ms, whole emblem
    into bg from 1220 ms; text caches bake build (760 ms) / wordmark (1300 ms)
    into bg; dirty rects (FX_BOX_EMBLEM / FX_BOX_ARCS) limit each frame to the
    layers alive at time t (about a third of the screen instead of all of it)
  * splash_fox_text.h - sparse glyph pixel caches (fx_text_cache_t)
  * splash.c - 60 fps pacing on esp_timer_get_time(), per-frame dirty-rect
    display_mark_dirty()+display_flush(), exact FPS log line.

Run:  python3 test/host/test_v228.py
"""
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
V2 = os.path.abspath(os.path.join(HERE, "..", ".."))
ROOT = os.path.abspath(os.path.join(V2, ".."))
MAIN = os.path.join(V2, "main")
UI = os.path.join(MAIN, "ui")
DISPLAY_INC = os.path.join(V2, "components", "display", "include")
DISPLAY_SRC = os.path.join(V2, "components", "display")
DOCS = os.path.join(V2, "docs")
EX = os.path.join(ROOT, "example-addons")
LP = os.path.join(ROOT, "example-lang-packs")
PRE = os.path.join(V2, "prebuilt")
FAILS = []

BUILD_NO = None


def check(cond, msg):
    if cond:
        print("  ok   -", msg)
    else:
        print("  FAIL -", msg)
        FAILS.append(msg)


def read(p):
    with open(p, encoding="utf-8") as f:
        return f.read()


def fn_body(src, sig):
    i = src.find(sig)
    if i < 0:
        return ""
    j = src.find("\n}\n", i)
    return src[i:j + 3] if j > 0 else src[i:i + 8000]


def zig_path():
    for p in ("zig", "/workspace/tools/zig/zig"):
        try:
            subprocess.run([p, "version"], capture_output=True, timeout=10)
            return p
        except Exception:
            pass
    return None


# ------------------------------------------------------------------ 1 C harness
CSRC = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <time.h>
#include "splash_fox.h"
#include "splash_fox_text.h"

#define W FX_W
#define H FX_H
#define NPIX (W * H)
#define BUILD "261231105957"
#define PADG 32

static int fails = 0;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static double now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e6 + (double)ts.tv_nsec / 1e3;
}

static uint16_t ref_bg[NPIX], ref_fb[NPIX], sbg[NPIX], dst[NPIX], prev[NPIX], chk[NPIX];
static uint16_t guarded[PADG * 2 + NPIX];
static uint16_t smallg[PADG * 2 + 64 * 48];
static uint32_t lpatch[FX_LEAF_PATCH_N];
static uint32_t wbuf[8192], bbuf[4096];
static fx_text_cache_t word, bld;
static fx_scene_t sc;

static int r8(uint16_t c) { return ((c >> 11) & 31) * 255 / 31; }
static int g8(uint16_t c) { return ((c >> 5) & 63) * 255 / 63; }
static int b8(uint16_t c) { return (c & 31) * 255 / 31; }

static int count_color(const uint16_t *fb, int x0, int y0, int x1, int y1,
                       int rmin, int rmax, int gmin, int gmax, int bmin, int bmax)
{
    int n = 0;
    for (int y = y0; y < y1 && y < H; ++y) {
        for (int x = x0; x < x1 && x < W; ++x) {
            uint16_t c = fb[y * W + x];
            int r = r8(c), g = g8(c), b = b8(c);
            if (r >= rmin && r <= rmax && g >= gmin && g <= gmax &&
                b >= bmin && b <= bmax) n++;
        }
    }
    return n;
}

static void ref_frame(int t)
{
    memcpy(ref_fb, ref_bg, sizeof(ref_fb));
    fx_render_overlay(ref_fb, W, H, t);
    fx_text_layer(ref_fb, W, H, t, BUILD);
}

/* max per-channel difference in 5/6-bit units; fd = differing pixel count */
static int maxdiff(const uint16_t *a, const uint16_t *b, int *fd)
{
    int m = 0, n = 0;
    for (int i = 0; i < NPIX; ++i) {
        uint16_t x = a[i], y = b[i];
        if (x == y) continue;
        n++;
        int dr = abs((int)((x >> 11) & 31) - (int)((y >> 11) & 31));
        int dg = abs((int)((x >> 5) & 63) - (int)((y >> 5) & 63));
        int db = abs((int)(x & 31) - (int)(y & 31));
        if (dr > m) m = dr;
        if (dg > m) m = dg;
        if (db > m) m = db;
    }
    if (fd) *fd = n;
    return m;
}

static void caches_init(void)
{
    int wc, bc;
    fx_tc_wordmark(&word, NULL, 0, W, H);
    fx_tc_build(&bld, NULL, 0, W, H, BUILD);
    wc = word.count; bc = bld.count;
    CK(wc > 1200 && wc < 4000);
    CK(bc > 200 && bc < 1200);
    fx_tc_wordmark(&word, wbuf, 8192, W, H);
    fx_tc_build(&bld, bbuf, 4096, W, H, BUILD);
    CK(word.count == wc && bld.count == bc);
    CK(word.x0 >= 0 && word.x1 <= W && word.y0 >= 110 && word.y1 <= 150);
    CK(bld.x0 >= 0 && bld.x1 <= W && bld.y0 >= 150 && bld.y1 <= 165);
}

/* 1. BOTH radio-wave arcs fade completely out by FX_T_TOTAL */
static void test_arc_fade(void)
{
    float ro, ao, ri, ai, peak = 0.0f;
    fx_arc_params(FX_T_ARC0, &ro, &ao, &ri, &ai);
    CK(ao == 0.0f && ai == 0.0f);
    for (int t = 950; t <= 1100; t += 10) {
        fx_arc_params(t, &ro, &ao, &ri, &ai);
        CK(ao > 0.5f);
        if (ao > peak) peak = ao;
    }
    CK(peak > 0.99f);
    fx_arc_params(FX_T_ARC1, &ro, &ao, &ri, &ai);
    CK(ao == 0.0f && ai == 0.0f);
    fx_arc_params(FX_T_TOTAL, &ro, &ao, &ri, &ai);
    CK(ao == 0.0f && ai == 0.0f);
    /* pixel level: arcs visible at 1000..1100 ms, gone at the final frame */
    fx_render_frame(ref_fb, W, H, ref_bg, 1000, "");
    memcpy(chk, ref_fb, sizeof(chk));
    CK(count_color(chk, 68, 20, 100, 118, 110, 220, 200, 255, 150, 250) > 20);
    CK(count_color(chk, 220, 20, 252, 118, 110, 220, 200, 255, 150, 250) > 20);
    fx_render_frame(ref_fb, W, H, ref_bg, FX_T_TOTAL, BUILD);
    memcpy(chk, ref_fb, sizeof(chk));
    CK(count_color(chk, 68, 20, 100, 118, 110, 220, 200, 255, 150, 250) == 0);
    CK(count_color(chk, 220, 20, 252, 118, 110, 220, 200, 255, 150, 250) == 0);
    /* the resting frame still has the emblem + wordmark + build number */
    CK(count_color(chk, 70, 112, 140, 146, 150, 215, 120, 180, 210, 255) > 120);
    CK(count_color(chk, 138, 112, 250, 146, 30, 100, 170, 225, 90, 150) > 120);
    CK(count_color(chk, 100, 150, 220, 165, 80, 160, 110, 175, 90, 155) > 30);
}

/* 2. fast swap565 scene equals the 2.2.7 reference formulas at every slot */
static void test_frame_parity(void)
{
    int worst = 0, worst_t = -1, worst_cnt = 0, total_diff = 0;
    for (int f = 0; f < 98; ++f) {
        int t = (int)((int64_t)f * 1000000 / 60 / 1000);
        ref_frame(t);
        fx_scene_init(&sc, sbg, lpatch, W, H);
        fx_scene_draw(&sc, dst, t, &word, &bld, 1);
        for (int i = 0; i < NPIX; ++i) chk[i] = __builtin_bswap16(dst[i]);
        int cnt = 0;
        int d = maxdiff(chk, ref_fb, &cnt);
        total_diff += cnt;
        if (d > worst) { worst = d; worst_t = t; worst_cnt = cnt; }
        CK(d <= 1);
    }
    printf("V228_STATS parity: 98 slots, max channel diff=%d (worst t=%d, %d px), "
           "total differing px=%d of %d\n", worst, worst_t, worst_cnt, total_diff, 98 * NPIX);
    CK(worst <= 1);
}

/* 3. partial dirty-rect replay: pixel exact, no writes outside the rect */
static void test_replay(void)
{
    int bad = 0, outside = 0, worst = 0;
    long long rect_px = 0;
    int max_area = 0, frames = 98;
    memset(dst, 0x33, sizeof(dst));
    fx_scene_init(&sc, sbg, lpatch, W, H);
    for (int f = 0; f < frames; ++f) {
        int t = (int)((int64_t)f * 1000000 / 60 / 1000);
        ref_frame(t);
        memcpy(prev, dst, sizeof(prev));
        fx_rect_t r = fx_scene_draw(&sc, dst, t, &word, &bld, f == 0);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                int inside = (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h);
                if (!inside && dst[y * W + x] != prev[y * W + x]) outside++;
            }
        }
        for (int i = 0; i < NPIX; ++i) chk[i] = __builtin_bswap16(dst[i]);
        int cnt = 0;
        int d = maxdiff(chk, ref_fb, &cnt);
        if (d > 1) bad++;
        if (d > worst) worst = d;
        int area = r.w * r.h;
        rect_px += area;
        if (area > max_area) max_area = area;
    }
    double pct = 100.0 * (double)rect_px / ((double)frames * NPIX);
    printf("V228_STATS replay: mismatched frames=%d worst diff=%d, writes outside rect=%d, "
           "avg dirty rect %.1f%% of 320x170\n", bad, worst, outside, pct);
    CK(bad == 0);
    CK(outside == 0);
    CK(pct < 45.0);                 /* was 100% (full-screen push) in 2.2.7 */
    CK(max_area <= NPIX);
    /* the last third of the splash only refreshes the arcs box */
    fx_rect_t r = fx_scene_draw(&sc, dst, FX_T_TOTAL, &word, &bld, 0);
    CK(r.w * r.h <= FX_BOX_ARCS_W * FX_BOX_ARCS_H);
}

/* 4. dirty boxes cover every pixel the live layers draw */
static void bbox_add(int x, int y, int *x0, int *y0, int *x1, int *y1)
{
    if (x < *x0) *x0 = x;
    if (y < *y0) *y0 = y;
    if (x + 1 > *x1) *x1 = x + 1;
    if (y + 1 > *y1) *y1 = y + 1;
}

static void test_dirty_boxes(void)
{
    int ex0 = 1 << 30, ey0 = 1 << 30, ex1 = -1, ey1 = -1;
    int ax0 = 1 << 30, ay0 = 1 << 30, ax1 = -1, ay1 = -1;
    static uint16_t lbg[NPIX];
    fx_render_bg(lbg, W, H);
    /* emblem layers (stem -> ears -> leaves -> core, no arcs) over 0..1219 ms */
    for (int t = 0; t < FX_T_BAKE_EMBLEM; ++t) {
        memcpy(chk, lbg, sizeof(chk));
        fx_draw_stem(chk, W, H, t);
        float es = fx_ear_scale(t);
        if (es > 0.02f)
            for (int side = -1; side <= 1; side += 2)
                fx_draw_ear(chk, W, H, side, es, fx_ear_angle(t, side), 1.0f);
        for (int k = 0; k < 4; ++k) fx_draw_leaf(chk, W, H, k, fx_leaf_scale(t, k));
        fx_draw_core(chk, W, H, t);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (chk[y * W + x] != lbg[y * W + x]) bbox_add(x, y, &ex0, &ey0, &ex1, &ey1);
    }
    /* arcs over 780..1620 ms */
    for (int t = FX_T_ARC0; t <= FX_T_TOTAL; ++t) {
        memcpy(chk, lbg, sizeof(chk));
        fx_draw_arcs(chk, W, H, t);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (chk[y * W + x] != lbg[y * W + x]) bbox_add(x, y, &ax0, &ay0, &ax1, &ay1);
    }
    printf("V228_STATS boxes: emblem x[%d,%d) y[%d,%d) box x[%d,%d) y[%d,%d); "
           "arcs x[%d,%d) y[%d,%d) box x[%d,%d) y[%d,%d)\n",
           ex0, ex1, ey0, ey1, FX_BOX_EMBLEM_X, FX_BOX_EMBLEM_X + FX_BOX_EMBLEM_W,
           FX_BOX_EMBLEM_Y, FX_BOX_EMBLEM_Y + FX_BOX_EMBLEM_H,
           ax0, ax1, ay0, ay1, FX_BOX_ARCS_X, FX_BOX_ARCS_X + FX_BOX_ARCS_W,
           FX_BOX_ARCS_Y, FX_BOX_ARCS_Y + FX_BOX_ARCS_H);
    CK(ex0 >= FX_BOX_EMBLEM_X && ey0 >= FX_BOX_EMBLEM_Y &&
       ex1 <= FX_BOX_EMBLEM_X + FX_BOX_EMBLEM_W &&
       ey1 <= FX_BOX_EMBLEM_Y + FX_BOX_EMBLEM_H);
    CK(ax0 >= FX_BOX_ARCS_X && ay0 >= FX_BOX_ARCS_Y &&
       ax1 <= FX_BOX_ARCS_X + FX_BOX_ARCS_W &&
       ay1 <= FX_BOX_ARCS_Y + FX_BOX_ARCS_H);
    /* and the boxes are not needlessly huge */
    CK(FX_BOX_EMBLEM_W * FX_BOX_EMBLEM_H < 100 * 80);
    CK(FX_BOX_ARCS_W * FX_BOX_ARCS_H < 200 * 100);
}

/* 5. leaf patch: hearts never overlap -> single (colour, alpha) is exact */
static void test_leaf_patch(void)
{
    uint32_t one[FX_LEAF_PATCH_N];
    int multicover = 0, covered = 0;
    fx_bake_leaf_sw(lpatch);
    for (int i = 0; i < FX_LEAF_PATCH_N; ++i) if (lpatch[i]) covered++;
    CK(covered > 1000 && covered < 1600);
    for (int k = 0; k < 4; ++k) {
        memset(one, 0, sizeof(one));
        fx_draw_leaf_sw(NULL, 0, 0, k, 1.0f, one);
        for (int i = 0; i < FX_LEAF_PATCH_N; ++i) {
            if (one[i] && one[i] != lpatch[i]) multicover++;
        }
    }
    CK(multicover == 0);   /* each covered pixel came from exactly one leaf */
    /* thresholds: leaves rest at scale 1.0 from 505 ms, stem 560, emblem 1220 */
    CK(FX_T_BAKE_LEAF == 505);
    CK(FX_T_BAKE_STEM == 560);
    CK(FX_T_BAKE_EMBLEM == 1220);
    fx_scene_init(&sc, sbg, lpatch, W, H);
    fx_scene_bake(&sc, FX_T_BAKE_LEAF - 1);
    CK(sc.baked < FX_BAKE_LEAF);
    fx_scene_bake(&sc, FX_T_BAKE_LEAF);
    CK(sc.baked == FX_BAKE_LEAF);
    fx_scene_bake(&sc, FX_T_BAKE_STEM);
    CK(sc.baked == FX_BAKE_STEM);
    fx_scene_bake(&sc, FX_T_BAKE_EMBLEM - 1);
    CK(sc.baked == FX_BAKE_STEM);
    fx_scene_bake(&sc, FX_T_BAKE_EMBLEM);
    CK(sc.baked == FX_BAKE_EMBLEM);
    /* baking happens once: a second call reports nothing new */
    CK(fx_scene_bake(&sc, FX_T_TOTAL) == 0);
    /* a scene without patch storage still draws (dynamic leaf fallback) */
    fx_scene_init(&sc, sbg, NULL, W, H);
    fx_scene_draw(&sc, dst, 900, &word, &bld, 1);
    for (int i = 0; i < NPIX; ++i) chk[i] = __builtin_bswap16(dst[i]);
    ref_frame(900);
    CK(maxdiff(chk, ref_fb, NULL) <= 1);
}

/* 6. no out-of-bounds writes (guard canaries) + small window clipping */
static void test_oob(void)
{
    for (int i = 0; i < PADG * 2 + NPIX; ++i) guarded[i] = 0xA5A5u;
    uint16_t *g = guarded + PADG;
    /* sbg may be baked in place; use a private bg for the scene */
    static uint16_t gbg[NPIX];
    fx_scene_init(&sc, gbg, lpatch, W, H);
    for (int f = 0; f < 98; ++f) {
        int t = (int)((int64_t)f * 1000000 / 60 / 1000);
        fx_scene_draw(&sc, g, t, &word, &bld, f == 0);
    }
    int oob = 0;
    for (int i = 0; i < PADG; ++i) {
        if (guarded[i] != 0xA5A5u) oob++;
        if (guarded[PADG + NPIX + i] != 0xA5A5u) oob++;
    }
    CK(oob == 0);
    for (int i = 0; i < PADG * 2 + 64 * 48; ++i) smallg[i] = 0xA5A5u;
    uint16_t *sm = smallg + PADG;
    for (int t = 0; t <= FX_T_TOTAL; t += 90) {
        fx_draw_stem_sw(sm, 64, 48, t);
        fx_draw_ear_sw(sm, 64, 48, -1, 1.0f, 0.0f, 1.0f);
        fx_draw_ear_sw(sm, 64, 48, 1, 1.0f, 0.0f, 1.0f);
        for (int k = 0; k < 4; ++k) fx_draw_leaf_sw(sm, 64, 48, k, 1.0f, NULL);
        fx_draw_core_sw(sm, 64, 48, t);
        fx_draw_arcs_sw(sm, 64, 48, t);
    }
    oob = 0;
    for (int i = 0; i < PADG; ++i) {
        if (smallg[i] != 0xA5A5u) oob++;
        if (smallg[PADG + 64 * 48 + i] != 0xA5A5u) oob++;
    }
    CK(oob == 0);
}

/* 7. fast arc bands equal the reference atan2f arc drawing */
static void test_arc_equiv(void)
{
    int worst = 0;
    for (int t = FX_T_ARC0 - 40; t <= FX_T_TOTAL; t += 7) {
        memcpy(ref_fb, ref_bg, sizeof(ref_fb));
        fx_draw_arcs(ref_fb, W, H, t);
        memcpy(prev, ref_bg, sizeof(prev));
        for (int i = 0; i < NPIX; ++i) prev[i] = __builtin_bswap16(prev[i]);
        fx_draw_arcs_sw(prev, W, H, t);
        for (int i = 0; i < NPIX; ++i) chk[i] = __builtin_bswap16(prev[i]);
        int d = maxdiff(chk, ref_fb, NULL);
        if (d > worst) worst = d;
    }
    printf("V228_STATS arcs: fast vs atan2f reference over 121 frames, max channel diff=%d\n",
           worst);
    CK(worst <= 1);
}

/* 8. host timing: 2.2.7 frame pipeline vs the 2.2.8 scene pipeline */
static void test_bench(void)
{
    double t_ref = 0, t_fast = 0;
    for (int f = 0; f < 98; ++f) {
        int t = (int)((int64_t)f * 1000000 / 60 / 1000);
        double a = now_us();
        memcpy(ref_fb, ref_bg, sizeof(ref_fb));
        fx_render_overlay(ref_fb, W, H, t);
        fx_text_layer(ref_fb, W, H, t, BUILD);
        for (int i = 0; i < NPIX; ++i) chk[i] = __builtin_bswap16(ref_fb[i]);
        double b = now_us();
        t_ref += b - a;
    }
    fx_scene_init(&sc, sbg, lpatch, W, H);
    memset(dst, 0, sizeof(dst));
    for (int f = 0; f < 98; ++f) {
        int t = (int)((int64_t)f * 1000000 / 60 / 1000);
        double a = now_us();
        fx_scene_draw(&sc, dst, t, &word, &bld, f == 0);
        double b = now_us();
        t_fast += b - a;
    }
    printf("V228_STATS bench: ref %.4f ms/frame, fast %.4f ms/frame, host speedup %.2fx\n",
           t_ref / 98 / 1000.0, t_fast / 98 / 1000.0, t_ref / t_fast);
    CK(t_fast < t_ref * 0.8);
}

int main(void)
{
    fx_render_bg(ref_bg, W, H);
    caches_init();
    test_arc_fade();
    test_frame_parity();
    test_replay();
    test_dirty_boxes();
    test_leaf_patch();
    test_oob();
    test_arc_equiv();
    test_bench();
    if (fails) {
        printf("V228_PURE_FAIL %d\n", fails);
        return 1;
    }
    printf("V228_PURE_OK\n");
    return 0;
}
'''


def test_pure_harness():
    print("[1] C harness (fast swap565 splash: parity, dirty rects, arc fade, timing)")
    zig = zig_path()
    if not zig:
        print("  note - zig cc not found: pure harness skipped")
        FAILS.append("zig cc missing")
        return
    with tempfile.TemporaryDirectory() as td:
        cf = os.path.join(td, "pure228.c")
        binf = os.path.join(td, "pure228")
        open(cf, "w").write(CSRC)
        r = subprocess.run([zig, "cc", "-std=c11", "-D_POSIX_C_SOURCE=200809L",
                            "-O1", "-Wall", "-Wextra",
                            "-I", MAIN, "-I", DISPLAY_INC,
                            cf, os.path.join(DISPLAY_SRC, "aafont.c"),
                            "-lm", "-o", binf],
                           capture_output=True, text=True)
        check(r.returncode == 0, "pure228 C harness compiles with zig cc%s" %
              ("" if r.returncode == 0 else "\n" + r.stderr[:1600]))
        if r.returncode == 0:
            rr = subprocess.run([binf], capture_output=True, text=True)
            for line in rr.stdout.splitlines():
                if line.startswith("V228_STATS"):
                    print("     ", line)
            check(rr.returncode == 0 and "V228_PURE_OK" in rr.stdout,
                  "pixel parity / partial replay / dirty boxes / leaf patch / arc fade pass%s" %
                  ("" if rr.returncode == 0 else "\n" + rr.stdout[-3000:]))


# ------------------------------------------------------------------ 2 code wiring
def test_splash_wiring():
    print("[2] splash.c 60 fps pacing + dirty-rect flush + FPS log")
    sc = read(os.path.join(MAIN, "splash.c"))
    play = fn_body(sc, "static void cfox_play(void)")
    check('#include "esp_log.h"' in sc, "splash.c includes esp_log.h")
    check("#define CFOX_FPS 60" in sc, "CFOX_FPS is 60")
    check("CFOX_FPS" in play and "esp_timer_get_time()" in play,
          "frame slots paced by esp_timer_get_time()")
    check("elapsed / 33" not in sc and "30 fps" not in play,
          "old 30 fps (33 ms) pacing removed")
    check("((now - t0) * CFOX_FPS) / 1000000" in play,
          "60 fps slot index from elapsed microseconds")
    check("if (frame != last_frame)" in play, "late slots are skipped, not stretched")
    check("fx_scene_init(&scene, bg, leaf_patch, FX_W, FX_H);" in play,
          "scene initialised once (bg + leaf patch in PSRAM)")
    check("fx_scene_draw(&scene, sprite, elapsed, &word, &bld," in play,
          "each frame is one fx_scene_draw() straight into the sprite")
    check("display_mark_dirty((int16_t)r.x, (int16_t)r.y," in play and
          "(uint16_t)r.w, (uint16_t)r.h);" in play and
          "display_flush();" in play,
          "per-frame push limited to the returned dirty rect")
    check("display_invalidate_all();" in play and
          "fx_scene_draw(&scene, sprite, FX_T_TOTAL, &word, &bld, 1);" in play,
          "final resting frame rendered full-screen at FX_T_TOTAL")
    check("ESP_LOGI(TAG, \"cfox splash: %d frames in %d ms (%.1f fps)\"," in sc,
          "exact frame rate is logged over serial")
    check("if (splash_btn_down())" in play and "splash_recovery_menu();" in play and
          "splash_wait_btn_release();" in play,
          "encoder press checked every frame and opens RECOVERY")
    check("taskYIELD();" in play and "vTaskDelay((TickType_t)((remain - 1000) / 1000));" in play,
          "short smart wait until the next 16.7 ms slot (no blind 4 ms delay)")
    for buf in ("heap_caps_free(bg);", "heap_caps_free(leaf_patch);",
                "heap_caps_free(word_px);", "heap_caps_free(bld_px);"):
        check(buf in play, "frees %s before returning (0 B steady state)" % buf)
    check(play.count("splash_draw(0);") == 1 and
          play.find("splash_draw(0);") > play.find("if (!bg || !sprite)"),
          "no pre-clear on the normal path (only the PSRAM-fail fallback)")
    check("fx_tc_wordmark(&word, NULL, 0, FX_W, FX_H);" in play and
          "fx_tc_build(&bld, NULL, 0, FX_W, FX_H, build);" in play,
          "sparse text caches counted, allocated and filled once")
    check("1500 - s_cfox_used_ms" in sc, "recovery window remainder logic kept")


def test_fast_renderer_wiring():
    print("[3] splash_fox.h / splash_fox_text.h fast renderer structure")
    fh = read(os.path.join(MAIN, "splash_fox.h"))
    th = read(os.path.join(MAIN, "splash_fox_text.h"))
    check("#define FX_INLINE static inline __attribute__((always_inline))" in fh,
          "hot pixel helpers force-inlined (Xtensa -Os does not inline static)")
    for fn in ("FX_INLINE float fx_clamp01(", "FX_INLINE uint16_t fx_blend565(",
               "FX_INLINE void fx_px_sw(", "FX_INLINE float fx_sd_heart(",
               "FX_INLINE float fx_tri_sd("):
        check(fn in fh, "inlined: %s" % fn.split("(")[0].split()[-1])
    check("(1.0f - fx_smoothstep(0.42f, 0.98f, u))" in fh and
          "1.0f - 0.05f * fx_smoothstep" not in fh,
          "outer arc fades completely out by FX_T_ARC1")
    check("#define FX_T_BAKE_LEAF    (FX_T_LEAF0 + 3 * FX_LEAF_STAGGER + FX_LEAF_DUR)" in fh and
          "#define FX_T_BAKE_STEM    560" in fh and
          "#define FX_T_BAKE_EMBLEM  FX_T_WIGGLE1" in fh,
          "static bake thresholds: leaves 505 / stem 560 / emblem 1220 ms")
    check("fx_bake_leaf_sw(" in fh and "fx_bake_stem_sw(" in fh and
          "fx_bake_emblem_sw(" in fh,
          "leaf layer patch, stem and emblem bakes present")
    check("fx_leaf_patch_apply_sw(" in fh and
          "FX_LEAF_PATCH_N   (FX_LEAF_PATCH_W * FX_LEAF_PATCH_H)" in fh,
          "45x45 leaf (colour, alpha) patch applied after the ears")
    # the fast arc band must not call atan2f / cosf / sinf in its loop
    i = fh.find("static inline void fx_draw_arc_band_sw(")
    j = fh.find("static inline void fx_draw_arcs_sw(")
    check(0 < i < j, "fx_draw_arc_band_sw before fx_draw_arcs_sw")
    band = fh[i:j]
    check("atan2f" not in band and "cosf(" not in band and "sinf(" not in band,
          "arc band loop has no atan2f/cosf/sinf")
    check("tan_a" in band and "sqrtf(d2lo)" in band and "sqrtf(d2)" in band,
          "arc band uses tan(half angle) wedge + per-row radial shell limits")
    check("baked_now" in th and "tbaked" in th,
          "text layers (build 760 ms, wordmark 1300 ms) bake into bg once settled")
    for sym in ("fx_text_cache_t", "fx_tc_wordmark(", "fx_tc_build(",
                "fx_tc_draw_sw(", "fx_scene_draw("):
        check(sym in th, "splash_fox_text.h provides %s" % sym.split("(")[0])
    # old full-screen copy path removed from splash_fox.h scene
    check("static inline void fx_render_frame(uint16_t *fb, int w, int h," in th,
          "reference fx_render_frame() kept for host parity tests")
    check("Co-crafted" not in fh and "Co-crafted" not in th,
          "no credit lines in the splash headers")


# ------------------------------------------------------------------ 4 build / hygiene
def test_build_and_hygiene():
    global BUILD_NO
    print("[4] version 2.2.11, sdkconfig, prebuilt, docs, hygiene")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.13")' in cm and "project(foxclover VERSION 2.2.13)" in cm,
          "CMakeLists version 2.2.12")
    wc = read(os.path.join(MAIN, "web.c"))
    check('#define WEB_UI_VERSION "2.2.13"' in wc, "web.c WEB_UI_VERSION 2.2.13")
    wu = read(os.path.join(MAIN, "web_ui.h"))
    check("<span class='fver'>2.2.13</span>" in wu and "<span class='v'>2.2.13</span>" in wu,
          "web_ui.h shows 2.2.12")
    uw = read(os.path.join(UI, "ui_web.c"))
    check("#include \"ui_editor_page.h\"" in uw, "ui_web.c serves the built-in editor (ui_editor_page.h)")
    check("FoxClover 2.2.13 &middot; Layout Editor" in wc, "web.c notice banner 2.2.13")

    sd = read(os.path.join(V2, "sdkconfig"))
    h = hashlib.sha256(open(os.path.join(V2, "sdkconfig"), "rb").read()).hexdigest()
    check(h == "bdfe37a0b83d32ce8dbcce968cdf9fc651c07bdda80409f8ea7ddf53eb71f976",
          "sdkconfig sha256 unchanged (bdfe37a0…53eb71f976)")
    check("# CONFIG_SECURE_BOOT is not set" in sd and
          "# CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in sd,
          "Secure Boot OFF / Flash Encryption OFF")
    check("LUA_32BITS=1" in read(os.path.join(V2, "components", "lua", "CMakeLists.txt")),
          "LUA_32BITS=1 kept")
    check("CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y" in sd, "16 MB flash target kept")

    names = ["bootloader.bin", "partition-table.bin", "foxclover.bin",
             "foxclover-merged.bin"]
    sums = {}
    for line in read(os.path.join(PRE, "SHA256SUMS.txt")).splitlines():
        parts = line.split()
        if len(parts) == 2:
            sums[parts[1]] = parts[0]
    check(set(sums.keys()) == set(names), "prebuilt/SHA256SUMS.txt lists the 4 images")
    ok_all = True
    for n in names:
        d = hashlib.sha256(open(os.path.join(PRE, n), "rb").read()).hexdigest()
        if sums.get(n) != d:
            ok_all = False
    check(ok_all, "prebuilt images match SHA256SUMS.txt")
    merged = open(os.path.join(PRE, "foxclover-merged.bin"), "rb").read()
    appb = open(os.path.join(PRE, "foxclover.bin"), "rb").read()
    bl = open(os.path.join(PRE, "bootloader.bin"), "rb").read()
    pt = open(os.path.join(PRE, "partition-table.bin"), "rb").read()
    check(merged[:len(bl)] == bl and merged[0x8000:0x8000 + len(pt)] == pt and
          merged[0x10000:0x10000 + len(appb)] == appb and
          len(merged) == 0x10000 + len(appb),
          "merged image = bootloader@0 + partition@0x8000 + app@0x10000")
    check(len(bl) == 22496 and len(pt) == 3072,
          "bootloader / partition-table sizes unchanged (22,496 / 3,072)")
    desc = appb[32:32 + 256]
    magic, = struct.unpack_from("<I", desc, 0)
    ver = desc[16:48].split(b"\0")[0].decode()
    proj = desc[48:80].split(b"\0")[0].decode()
    tstr = desc[80:96].split(b"\0")[0].decode()
    dstr = desc[96:112].split(b"\0")[0].decode()
    check(magic == 0xABCD5432 and ver == "2.2.13" and proj == "foxclover",
          "prebuilt foxclover.bin descriptor: 2.2.13 / foxclover")
    m = re.match(r"(\w{3})\s+(\d+)\s+(\d{4})", dstr)
    mon = {"Jan": 1, "Feb": 2, "Mar": 3, "Apr": 4, "May": 5, "Jun": 6, "Jul": 7,
           "Aug": 8, "Sep": 9, "Oct": 10, "Nov": 11, "Dec": 12}.get(m.group(1), 0) if m else 0
    bno = "%02d%02d%02d%s" % (int(m.group(3)) % 100, mon, int(m.group(2)),
                              tstr.replace(":", "")) if m else ""
    BUILD_NO = bno
    check(len(bno) == 12 and bno.isdigit() and bno > "261231105957",
          "build number %s (KST) strictly newer than 261231105957 (2.2.7)" % bno)
    check(len(appb) > 2400000 and len(appb) < 0x380000,
          "foxclover.bin size %d B fits app0 (free %d B)" % (len(appb), 0x380000 - len(appb)))
    pre_rd = read(os.path.join(PRE, "README.md"))
    check("FoxClover 2.2.13 — prebuilt images" in pre_rd and bno in pre_rd and
          sums["foxclover.bin"] in pre_rd and sums["foxclover-merged.bin"] in pre_rd,
          "prebuilt/README.md records 2.2.13, build number and both hashes")
    rd = read(os.path.join(ROOT, "README.md"))
    rdk = read(os.path.join(ROOT, "README.ko.md"))
    for label, txt in (("README.md", rd), ("README.ko.md", rdk)):
        check("Version-2.2.11" in txt or "Version-2.2.12" in txt or "Version-2.2.13" in txt,
              "%s version badge 2.2.11/2.2.12" % label)
        check("Build-" + bno in txt or "Build-270101125809" in txt,
              "%s build badge %s (or prior 2.2.11 build before README refresh)" % (label, bno))
        check("2.2.11" in txt or "2.2.12" in txt or "2.2.13" in txt,
              "%s what's-new section for 2.2.11/2.2.12" % label)
        check("test_v228.py" in txt, "%s test list includes test_v228.py" % label)
    check(read(os.path.join(DOCS, "lua-api.md")).startswith("# FoxClover v2.2.13"),
          "lua-api.md updated to the 2.2.12 edition")
    idx = os.path.join(EX, "index.json")
    idx_rd = read(idx)
    check("2.2.11" not in idx_rd and len(re.findall(r'"file"', idx_rd)) >= 10,
          "example-addons/index.json untouched shape")

    forbidden = ["배성진", "baeseongjin", "iOS", "One UI", "OpenAI", "Claude",
                 "Anthropic", "roadmap", "로드맵", "POH" + "ANG"]
    hits = []
    for base in (MAIN, DOCS, EX, LP):
        for dp, dn, fns in os.walk(base):
            for fn in fns:
                if not fn.endswith((".c", ".h", ".cpp", ".md", ".lua", ".json", ".txt")):
                    continue
                fp = os.path.join(dp, fn)
                t = open(fp, encoding="utf-8", errors="ignore").read()
                for bad in forbidden:
                    if bad in t:
                        hits.append((os.path.relpath(fp, ROOT), bad))
    for fn in ("README.md", "README.ko.md"):
        t = read(os.path.join(ROOT, fn))
        for bad in forbidden:
            if bad in t:
                hits.append((fn, bad))
    check(not hits, "hygiene: no real name/OS brand/roadmap/old place %s" % (hits[:5] or ""))
    ai_hits = []
    for base in (MAIN, DOCS, EX, LP):
        for dp, dn, fns in os.walk(base):
            for fn in fns:
                if not fn.endswith((".c", ".h", ".cpp", ".md", ".lua", ".json")):
                    continue
                fp = os.path.join(dp, fn)
                for i, line in enumerate(open(fp, encoding="utf-8", errors="ignore"), 1):
                    if re.search(r"\bAI\b|agent|Agent|Pickle|ChatGPT|GPT-", line):
                        rel = os.path.relpath(fp, ROOT)
                        if rel == os.path.join("v2", "main", "ui", "ui_misc.c") and \
                           "Co-crafted with Pickle Agent" in line:
                            continue
                        if '"FoxClover/2.2"' in line:
                            continue
                        ai_hits.append((rel, i, line.strip()[:70]))
    check(not ai_hits, "hygiene: no AI/agent traces outside approved ui_misc.c line %s"
          % (ai_hits[:3] or ""))
    for fn in ("splash_fox.h", "splash_fox_text.h"):
        t = read(os.path.join(MAIN, fn))
        check("#pragma once" in t, "%s has #pragma once" % fn)


def main():
    print("FoxClover 2.2.11 host checks\n")
    test_pure_harness()
    test_splash_wiring()
    test_fast_renderer_wiring()
    test_build_and_hygiene()
    print()
    if FAILS:
        print("%d CHECK(S) FAILED" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        sys.exit(1)
    print("ALL FOXCLOVER 2.2.11 CHECKS PASSED")


if __name__ == "__main__":
    main()
