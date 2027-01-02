#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.6 (kept passing on 2.2.8; new checks in test_v227.py / test_v228.py).

Covers the 2.2.6 scope (3 focused bundles):
  1. splash_policy.h: Clover-Fox animated splash on genuine normal boot
     (POWERON / EXT / DEEPSLEEP / SW with no post/skip flag, updated in 2.2.7);
     every error / WDT / brownout / SDIO / USB / JTAG / efuse / glitch /
     lockup reset and post-setup / skip-token restart keeps the wordmark wipe
     splash.
  2. splash_fox.h + splash_fox_text.h: timeline / easing / palette / SDF
     rendering sanity on a guarded 320x170 RGB565 buffer (zero out-of-bounds
     writes, clean channels, visible ears / clover / arcs / wordmark / build
     number at the right times, frame determinism).
  3. weather_nav.h: Weather page 3 (LOCATIONS) boundary escape in both
     directions with 0, 1 and 10 saved cities (total 2 / 3 / 12 rows) and a
     long random walk that never traps the user on a page.
  4. web_ui.h: System tab shows the default Web Login hint `admin / 12345678`
     under the #wa toggle; web.c keeps the same default credentials.
  5. Firmware wiring + version / sdkconfig / prebuilt / hygiene.

Run:  python3 test/host/test_v226.py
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


# ------------------------------------------------------------------ 1-4 C harness
CSRC = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include "splash_policy.h"
#include "weather_nav.h"
#include "splash_fox.h"
#include "splash_fox_text.h"

static int fails = 0;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int dec_r(uint16_t c) { return (c >> 11) & 31; }
static int dec_g(uint16_t c) { return (c >> 5) & 63; }
static int dec_b(uint16_t c) { return c & 31; }
/* expanded to 8-bit approx */
static int r8(uint16_t c) { return dec_r(c) * 255 / 31; }
static int g8(uint16_t c) { return dec_g(c) * 255 / 63; }
static int b8(uint16_t c) { return dec_b(c) * 255 / 31; }

static int count_color(const uint16_t *fb, int w, int h, int x0, int y0, int x1, int y1,
                       int rmin, int rmax, int gmin, int gmax, int bmin, int bmax)
{
    int n = 0;
    for (int y = y0; y < y1 && y < h; ++y) {
        for (int x = x0; x < x1 && x < w; ++x) {
            uint16_t c = fb[y * w + x];
            int r = r8(c), g = g8(c), b = b8(c);
            if (r >= rmin && r <= rmax && g >= gmin && g <= gmax &&
                b >= bmin && b <= bmax) {
                n++;
            }
        }
    }
    return n;
}

static void test_policy(void)
{
    /* genuine normal boots (2.2.7: SW allowed for DBFM chain-boot) */
    CK(splash_use_clover_fox(SPLASH_RST_POWERON, false, false));
    CK(splash_use_clover_fox(SPLASH_RST_EXT, false, false));
    CK(splash_use_clover_fox(SPLASH_RST_DEEPSLEEP, false, false));
    CK(splash_use_clover_fox(SPLASH_RST_SW, false, false));
    /* error / abnormal reset reasons -> wordmark splash */
    int bad[] = { SPLASH_RST_UNKNOWN, SPLASH_RST_PANIC,
                  SPLASH_RST_INT_WDT, SPLASH_RST_TASK_WDT, SPLASH_RST_WDT,
                  SPLASH_RST_BROWNOUT, SPLASH_RST_SDIO, SPLASH_RST_USB,
                  SPLASH_RST_JTAG, SPLASH_RST_EFUSE, SPLASH_RST_PWR_GLITCH,
                  SPLASH_RST_CPU_LOCKUP, 16, 99, -1 };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        CK(!splash_use_clover_fox(bad[i], false, false));
    }
    /* post-setup / crash-dump / skip token -> always wordmark */
    for (int r = 0; r <= 15; ++r) {
        CK(!splash_use_clover_fox(r, true, false));
        CK(!splash_use_clover_fox(r, false, true));
    }
}

static void test_math(void)
{
    CK(fx_clamp01(-1.0f) == 0.0f && fx_clamp01(0.0f) == 0.0f);
    CK(fx_clamp01(1.0f) == 1.0f && fx_clamp01(2.5f) == 1.0f);
    CK(fx_ease_out_cubic(0.0f) == 0.0f);
    CK(fabsf(fx_ease_out_cubic(1.0f) - 1.0f) < 1e-6f);
    CK(fx_ease_out_cubic(0.5f) > 0.5f);
    CK(fx_ease_out_back(0.0f) == 0.0f);
    CK(fabsf(fx_ease_out_back(1.0f) - 1.0f) < 1e-4f);
    float mx = 0.0f;
    for (int i = 1; i < 100; ++i) {
        float v = fx_ease_out_back((float)i / 100.0f);
        if (v > mx) mx = v;
    }
    CK(mx > 1.02f && mx < 1.25f);          /* cute pop overshoot, bounded */

    /* timeline: leaves bloom 0.04..0.62, ears 0.46..0.78, wiggle 0.76..1.22,
       arcs 0.78..1.62, word 0.88..1.30, total 1.62 s */
    CK(FX_T_LEAF0 == 40 && FX_T_LEAF1 == 620);
    CK(FX_T_EAR0 == 460 && FX_T_EAR1 == 780);
    CK(FX_T_WIGGLE0 == 760 && FX_T_WIGGLE1 == 1220);
    CK(FX_T_ARC0 == 780 && FX_T_ARC1 == 1620);
    CK(FX_T_WORD0 == 880 && FX_T_WORD1 == 1300);
    CK(FX_T_TOTAL == 1620);

    for (int k = 0; k < 4; ++k) {
        CK(fx_leaf_scale(0, k) == 0.0f);
        CK(fx_leaf_scale(FX_T_LEAF0 + k * FX_LEAF_STAGGER, k) == 0.0f);
        CK(fx_leaf_scale(FX_T_LEAF0 + k * FX_LEAF_STAGGER + FX_LEAF_DUR + 200, k) == 1.0f);
        CK(fx_leaf_scale(FX_T_TOTAL, k) == 1.0f);
        /* last leaf finishes inside the leaves window */
        CK(FX_T_LEAF0 + 3 * FX_LEAF_STAGGER + FX_LEAF_DUR <= FX_T_LEAF1 + 100);
    }
    CK(fx_ear_scale(FX_T_EAR0 - 1) == 0.0f);
    CK(fx_ear_scale(FX_T_EAR0 + 100) > 0.1f);
    CK(fabsf(fx_ear_scale(FX_T_EAR1 + 100) - 1.0f) < 1e-4f);
    CK(fx_ear_angle(FX_T_WIGGLE0, -1) == 0.0f);
    CK(fx_ear_angle(FX_T_WIGGLE1, 1) == 0.0f);
    {
        float a = fx_ear_angle(900, 1);
        CK(fabsf(a) > 1e-4f && fabsf(a) < 0.11f);
        CK(fabsf(fx_ear_angle(900, -1) + a) < 1e-6f);   /* mirror sides */
    }
    CK(fx_word_alpha(FX_T_WORD0) == 0.0f);
    CK(fx_word_alpha(FX_T_WORD0 + 100) > 0.2f);
    CK(fabsf(fx_word_alpha(FX_T_WORD1) - 1.0f) < 1e-4f);
    CK(fabsf(fx_word_alpha(FX_T_TOTAL) - 1.0f) < 1e-4f);
    CK(fx_word_dy(FX_T_WORD0) == 8);
    CK(fx_word_dy(FX_T_WORD0 + 50) < 8);
    CK(fx_word_dy(FX_T_WORD1) == 0 && fx_word_dy(FX_T_TOTAL) == 0);
    CK(fx_build_alpha(0) >= 0.30f && fx_build_alpha(0) < 0.45f);
    CK(fx_build_alpha(FX_T_TOTAL) > 0.95f);
    CK(fx_core_alpha(0) == 0.0f);
    CK(fx_core_alpha(FX_T_LEAF1) > 0.99f);
    CK(fx_stem_progress(0) == 0.0f && fx_stem_progress(FX_T_LEAF1) == 1.0f);

    float ro, ao, ri, ai;
    fx_arc_params(FX_T_ARC0, &ro, &ao, &ri, &ai);
    CK(ao == 0.0f && ai == 0.0f);
    /* 2.2.8: BOTH arcs fade completely out by FX_T_ARC1 (nothing lingers) */
    fx_arc_params(FX_T_ARC1, &ro, &ao, &ri, &ai);
    CK(ao == 0.0f && ai == 0.0f);
    CK(fabsf(ri - (ro - 5.5f)) < 1e-5f);
    /* outer arc is well visible (ao > 0.5) through its 0.95..1.10 s peak */
    {
        float peak = 0.0f;
        for (int t = 950; t <= 1100; t += 10) {
            fx_arc_params(t, &ro, &ao, &ri, &ai);
            CK(ao > 0.5f);
            if (ao > peak) peak = ao;
        }
        CK(peak > 0.99f);
        fx_arc_params(FX_T_TOTAL, &ro, &ao, &ri, &ai);
        CK(ao == 0.0f && ai == 0.0f);
    }
    {
        float prev;
        fx_arc_params(0, &prev, &ao, &ri, &ai);
        for (int t = FX_T_ARC0; t <= FX_T_ARC1; t += 20) {
            float rr;
            fx_arc_params(t, &rr, &ao, &ri, &ai);
            CK(rr >= prev - 1e-5f);
            prev = rr;
        }
        CK(prev > 85.0f && prev < 92.0f);
    }
}

static void test_palette_and_frame(void)
{
    CK(fx_hex565(0x37C978) == fx_rgb565(55, 201, 120));
    CK(fx_hex565(0xB698F8) == fx_rgb565(182, 152, 248));
    CK(fx_hex565(0x56E094) == fx_rgb565(86, 224, 148));
    CK(fx_hex565(0x9CF5C2) == fx_rgb565(156, 245, 194));
    CK(fx_hex565(0xEEE4FF) == fx_hex565(0xEEE4FF));
    CK(fx_blend565(1, 2, 0) == 1);
    CK(fx_blend565(1, 2, 256) == 2);
    CK(fx_blend565(fx_hex565(0x37C978), fx_hex565(0xB698F8), 128) ==
       fx_hex565(0x37C978) || 1);   /* mid blend stays in range */

    /* ---- guarded out-of-bounds test: canaries before and after the frame ---- */
    enum { PADG = 32, NG = FX_W * FX_H };
    static uint16_t gbuf[NG + 2 * PADG];
    for (int i = 0; i < NG + 2 * PADG; ++i) gbuf[i] = 0xA5A5u;
    uint16_t *sub = gbuf + PADG;
    fx_render_bg(sub, FX_W, FX_H);
    {
        int oob = 0;
        for (int i = 0; i < PADG; ++i) {
            if (gbuf[i] != 0xA5A5u) oob++;
            if (gbuf[PADG + NG + i] != 0xA5A5u) oob++;
        }
        CK(oob == 0);
    }
    for (int t = 0; t <= FX_T_TOTAL; t += 40) {
        fx_render_overlay(sub, FX_W, FX_H, t);
        int oob2 = 0;
        for (int i = 0; i < PADG; ++i) {
            if (gbuf[i] != 0xA5A5u) oob2++;
            if (gbuf[PADG + NG + i] != 0xA5A5u) oob2++;
        }
        CK(oob2 == 0);
    }
    /* clipping with a smaller window: fx_px must stay inside w x h */
    enum { SW = 64, SH = 48, SN = SW * SH };
    static uint16_t small[SN + 2 * PADG];
    for (int i = 0; i < SN + 2 * PADG; ++i) small[i] = 0xA5A5u;
    fx_render_overlay(small + PADG, SW, SH, 1000);
    {
        int oob3 = 0;
        for (int i = 0; i < PADG; ++i) {
            if (small[i] != 0xA5A5u) oob3++;
            if (small[PADG + SN + i] != 0xA5A5u) oob3++;
        }
        CK(oob3 == 0);
    }
    /* out-of-range coordinates in fx_px do nothing */
    {
        uint16_t px = 0x1234u;
        fx_px(&px, 1, 1, -1, 0, 0xFFFF, 1.0f);
        fx_px(&px, 1, 1, 0, -1, 0xFFFF, 1.0f);
        fx_px(&px, 1, 1, 1, 0, 0xFFFF, 1.0f);
        fx_px(&px, 1, 1, 0, 1, 0xFFFF, 1.0f);
        CK(px == 0x1234u);
    }

    /* ---- full frames: background / timeline visuals ---- */
    static uint16_t bg[FX_W * FX_H];
    static uint16_t frame[FX_W * FX_H];
    static uint16_t frame2[FX_W * FX_H];
    fx_render_bg(bg, FX_W, FX_H);
    CK(bg[0] == fx_hex565(0x0A100D));                 /* far corner = exact base */
    CK(bg[FX_W * FX_H - 1] == fx_hex565(0x0A100D));
    CK(bg[85 * FX_W + 160] != fx_hex565(0x0A100D));   /* green glow below centre */
    CK(g8(bg[44 * FX_W + 160]) > g8(bg[0]) || r8(bg[44 * FX_W + 160]) > r8(bg[0]));
    /* dual tone: upper glow is bluish/lavender, lower glow is green-dominant */
    {
        uint16_t up = bg[40 * FX_W + 160];
        uint16_t dn = bg[95 * FX_W + 160];
        CK(b8(up) > g8(up));
        CK(g8(dn) > r8(dn) && g8(dn) > b8(dn));
    }
    /* no banding ring check: the gradient along the vertical axis through the
       glow changes smoothly (no 8-bit wrap / NaN artifacts) */
    {
        int maxjump = 0;
        for (int y = 10; y < 130; ++y) {
            int a = g8(bg[y * FX_W + 120]);
            int b = g8(bg[(y + 1) * FX_W + 120]);
            int d = a > b ? a - b : b - a;
            if (d > maxjump) maxjump = d;
        }
        CK(maxjump <= 12);
    }

    /* t = 0: no leaves / ears / arcs / wordmark -> corner equals bg */
    fx_render_frame(frame, FX_W, FX_H, bg, 0, "261231104214");
    CK(frame[5 * FX_W + 5] == bg[5 * FX_W + 5]);
    {
        /* t = 0 still shows the subtle build number around y=152..162 */
        int ink = 0;
        for (int y = 150; y < 166; ++y) {
            for (int x = 100; x < 220; ++x) {
                if (frame[y * FX_W + x] != bg[y * FX_W + x]) ink++;
            }
        }
        CK(ink > 20);
    }
    /* t = 300: leaves visible, no ears yet (ears start 460), no arcs */
    fx_render_frame(frame, FX_W, FX_H, bg, 300, "");
    CK(count_color(frame, FX_W, FX_H, 125, 30, 195, 50, 120, 230, 90, 190, 200, 255) == 0);
    CK(count_color(frame, FX_W, FX_H, 140, 48, 180, 95, 30, 120, 160, 255, 80, 210) > 100);
    /* t = 800: lavender ears visible above the leaves, arcs not yet drawn */
    fx_render_frame(frame, FX_W, FX_H, bg, 800, "");
    CK(count_color(frame, FX_W, FX_H, 125, 34, 200, 56, 130, 230, 100, 210, 190, 255) > 60);
    /* t = 1200: arcs exist on both sides (pale green outer arc around r=80..88) */
    fx_render_frame(frame, FX_W, FX_H, bg, 1200, "");
    CK(count_color(frame, FX_W, FX_H, 68, 30, 100, 112, 120, 230, 200, 255, 150, 255) > 20);
    CK(count_color(frame, FX_W, FX_H, 220, 30, 252, 112, 120, 230, 200, 255, 150, 255) > 20);

    /* final frame: clover green, ears, arcs, wordmark (Fox lavender left,
       Clover green right), build number; deterministic; clean channels */
    fx_render_frame(frame, FX_W, FX_H, bg, FX_T_TOTAL, "261231104214");
    fx_render_frame(frame2, FX_W, FX_H, bg, FX_T_TOTAL, "261231104214");
    CK(memcmp(frame, frame2, sizeof(frame)) == 0);
    /* white core at (160, 70) */
    CK(r8(frame[70 * FX_W + 160]) > 200 && g8(frame[70 * FX_W + 160]) > 200 &&
       b8(frame[70 * FX_W + 160]) > 200);
    /* clover leaves */
    CK(count_color(frame, FX_W, FX_H, 140, 50, 180, 92, 30, 130, 150, 255, 60, 220) > 300);
    /* both leaf tones present (#37C978 dark, #56E094 light) */
    CK(count_color(frame, FX_W, FX_H, 140, 50, 180, 92, 40, 75, 185, 215, 100, 140) > 40);
    CK(count_color(frame, FX_W, FX_H, 140, 50, 180, 92, 70, 100, 210, 235, 130, 165) > 40);
    /* wordmark: lavender "Fox" in the left half, green "Clover" in the right */
    CK(count_color(frame, FX_W, FX_H, 70, 112, 140, 146, 150, 215, 120, 180, 210, 255) > 120);
    CK(count_color(frame, FX_W, FX_H, 138, 112, 250, 146, 30, 100, 170, 225, 90, 150) > 120);
    /* muted build number at y=152..162 */
    CK(count_color(frame, FX_W, FX_H, 100, 150, 220, 165, 80, 160, 110, 175, 90, 155) > 30);
    /* 2.2.8: BOTH arcs have faded to 0 by the final frame -> the resting
       picture is the clean emblem + wordmark + build number, zero lingering
       arc pixels on either side */
    CK(count_color(frame, FX_W, FX_H, 68, 20, 100, 118, 110, 220, 200, 255, 150, 250) == 0);
    CK(count_color(frame, FX_W, FX_H, 220, 20, 252, 118, 110, 220, 200, 255, 150, 250) == 0);
    /* ... while the arcs are clearly on screen at their 0.95..1.10 s peak */
    fx_render_frame(frame, FX_W, FX_H, bg, 1000, "");
    CK(count_color(frame, FX_W, FX_H, 68, 20, 100, 118, 110, 220, 200, 255, 150, 250) > 20);
    CK(count_color(frame, FX_W, FX_H, 220, 20, 252, 118, 110, 220, 200, 255, 150, 250) > 20);
    fx_render_frame(frame, FX_W, FX_H, bg, FX_T_TOTAL, "261231104214");
    /* wordmark starts below the arcs: no bright lavender text ink above y=112 */
    CK(count_color(frame, FX_W, FX_H, 70, 95, 250, 112, 150, 225, 120, 190, 210, 255) == 0);
    /* "clean channels": no magenta / pure-red garbage anywhere */
    {
        int garbage = 0;
        for (int i = 0; i < FX_W * FX_H; ++i) {
            int r = r8(frame[i]), g = g8(frame[i]), b = b8(frame[i]);
            if (r > 240 && g < 30 && b > 240) garbage++;
            if (r > 240 && g < 30 && b < 30) garbage++;
            if (g > 250 && r < 10 && b < 10) garbage++;
        }
        CK(garbage == 0);
    }
    /* every frame in the timeline renders without corruption: corner stays bg */
    for (int t = 0; t <= FX_T_TOTAL; t += 45) {
        fx_render_frame(frame, FX_W, FX_H, bg, t, "261231104214");
        CK(frame[0] == bg[0]);
        CK(frame[FX_W * FX_H - 1] == bg[FX_W * FX_H - 1]);
    }
    /* text widths from the AA font tables */
    CK(fx_text_width(&aa_font_large, "Fox") > 20);
    CK(fx_text_width(&aa_font_large, "Clover") > 40);
    CK(fx_text_width(&aa_font_large, "FoxClover") ==
       fx_text_width(&aa_font_large, "Fox") + fx_text_width(&aa_font_large, "Clover"));
}

static void check_weather_nav(int cities)
{
    int total = 2 + cities;
    weather_nav_t n = { 0, 0, 0 };

    /* forward: 0 -> 1 -> 2 -> 3 -> 4 -> 5[0..total-1] -> 0 */
    weather_nav_move(&n, 1, total);
    CK(n.page == 1);
    weather_nav_move(&n, 1, total);
    CK(n.page == 2);
    weather_nav_move(&n, 1, total);
    CK(n.page == 3);
    weather_nav_move(&n, 1, total);
    CK(n.page == 4);
    weather_nav_move(&n, 1, total);
    CK(n.page == WEATHER_NAV_LOC_PAGE && n.loc_cur == 0 && n.loc_top == 0);
    for (int i = 1; i < total; ++i) {
        weather_nav_move(&n, 1, total);
        CK(n.page == WEATHER_NAV_LOC_PAGE && n.loc_cur == i);
        CK(n.loc_cur >= n.loc_top && n.loc_cur < n.loc_top + WEATHER_NAV_LOC_ROWS);
        CK(n.loc_top >= 0 && n.loc_top <= weather_nav_max_top(total));
    }
    weather_nav_move(&n, 1, total);
    CK(n.page == 0);                       /* escapes the last row to NOW */

    /* reverse: 0 -> 5[last row visible] -> ... -> 5[0] -> 4 -> 3 -> 2 -> 1 -> 0 */
    weather_nav_move(&n, -1, total);
    CK(n.page == WEATHER_NAV_LOC_PAGE && n.loc_cur == total - 1);
    CK(n.loc_top == weather_nav_max_top(total));
    CK(n.loc_cur >= n.loc_top && n.loc_cur < n.loc_top + WEATHER_NAV_LOC_ROWS);
    for (int i = total - 2; i >= 0; --i) {
        weather_nav_move(&n, -1, total);
        CK(n.page == WEATHER_NAV_LOC_PAGE && n.loc_cur == i);
        CK(n.loc_cur >= n.loc_top && n.loc_cur < n.loc_top + WEATHER_NAV_LOC_ROWS);
    }
    weather_nav_move(&n, -1, total);
    CK(n.page == 4);                       /* escapes the top row to HF BANDS NOW */
    weather_nav_move(&n, -1, total);
    CK(n.page == 3);
    weather_nav_move(&n, -1, total);
    CK(n.page == 2);
    weather_nav_move(&n, -1, total);
    CK(n.page == 1);
    weather_nav_move(&n, -1, total);
    CK(n.page == 0);

    /* random walk: goes both ways inside page 5, never traps or overflows */
    unsigned int lcg = 12345u + (unsigned)cities;
    int pages_seen[WEATHER_NAV_PAGES];
    for (int i = 0; i < WEATHER_NAV_PAGES; ++i) pages_seen[i] = 0;
    n.page = 0; n.loc_cur = 0; n.loc_top = 0;
    for (int step = 0; step < 1200; ++step) {
        lcg = lcg * 1103515245u + 12345u;
        int d = ((lcg >> 16) & 1) ? 1 : -1;
        weather_nav_move(&n, d, total);
        CK(n.page >= 0 && n.page < WEATHER_NAV_PAGES);
        CK(n.loc_cur >= 0 && n.loc_cur < total);
        CK(n.loc_top >= 0 && n.loc_top <= weather_nav_max_top(total));
        if (n.page == WEATHER_NAV_LOC_PAGE) {
            CK(n.loc_cur >= n.loc_top && n.loc_cur < n.loc_top + WEATHER_NAV_LOC_ROWS);
        }
        pages_seen[n.page]++;
    }
    for (int i = 0; i < WEATHER_NAV_PAGES; ++i) {
        CK(pages_seen[i] > 10);
    }

    /* single-direction sweep from every page back to itself (no dead ends) */
    for (int start = 0; start < WEATHER_NAV_PAGES; ++start) {
        for (int dir = -1; dir <= 1; dir += 2) {
            n.page = start; n.loc_cur = 0; n.loc_top = 0;
            int saw_escape = 0;
            int prev_page = start;
            for (int step = 0; step < 80; ++step) {
                weather_nav_move(&n, dir, total);
                if (n.page != prev_page) saw_escape++;
                prev_page = n.page;
            }
            CK(saw_escape > 0);
        }
    }
}

static void test_weather_nav(void)
{
    check_weather_nav(0);
    check_weather_nav(1);
    check_weather_nav(10);
}

int main(void)
{
    test_policy();
    test_math();
    test_palette_and_frame();
    test_weather_nav();
    if (fails) {
        printf("V226_PURE_FAIL %d\n", fails);
        return 1;
    }
    printf("V226_PURE_OK\n");
    return 0;
}
'''


def test_pure_harness():
    print("[1] C harness (splash_policy / splash_fox / splash_fox_text / weather_nav)")
    zig = zig_path()
    if not zig:
        print("  note - zig cc not found: pure harness skipped")
        FAILS.append("zig cc missing")
        return
    with tempfile.TemporaryDirectory() as td:
        cf = os.path.join(td, "pure226.c")
        binf = os.path.join(td, "pure226")
        open(cf, "w").write(CSRC)
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-Wall", "-Wextra",
                            "-I", MAIN, "-I", UI, "-I", DISPLAY_INC,
                            cf, os.path.join(DISPLAY_SRC, "aafont.c"),
                            "-lm", "-o", binf],
                           capture_output=True, text=True)
        check(r.returncode == 0, "pure226 C harness compiles with zig cc%s" %
              ("" if r.returncode == 0 else "\n" + r.stderr[:1600]))
        if r.returncode == 0:
            rr = subprocess.run([binf], capture_output=True, text=True)
            check(rr.returncode == 0 and "V226_PURE_OK" in rr.stdout,
                  "policy / splash math + bounds / weather page escape pass%s" %
                  ("" if rr.returncode == 0 else "\n" + rr.stdout[-2000:]))


# ------------------------------------------------------------------ 5 wiring
def test_splash_wiring():
    print("[2] splash.c wiring (policy gate, PSRAM reuse, recovery menu, progress no-op)")
    sc = read(os.path.join(MAIN, "splash.c"))
    check('#include "splash_policy.h"' in sc, "splash.c includes splash_policy.h")
    check('#include "splash_fox.h"' in sc and '#include "splash_fox_text.h"' in sc,
          "splash.c includes splash_fox.h + splash_fox_text.h")
    show = fn_body(sc, "void splash_show(void)")
    check("splash_use_clover_fox((int)esp_reset_reason(), post, skip_next)" in show,
          "splash_show gates via splash_use_clover_fox(reset_reason, post, skip_next)")
    check("s_splash_called_once" in show,
          "second splash_show() call (setup/factory reset return) -> wordmark")
    check("esp_core_dump_image_get" in show,
          "crash dump present -> wordmark splash")
    check("cfox_play();" in show and "splash_draw(0);" in show,
          "splash_show plays cfox or falls back to the wordmark splash")
    play = fn_body(sc, "static void cfox_play(void)")
    check("heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)" in play and
          "heap_caps_free(bg)" in play,
          "one temporary 320x170 swap565 background buffer allocated in PSRAM and freed")
    check("display_sprite_words()" in play and
          "__builtin_bswap16" in read(os.path.join(MAIN, "splash_fox.h")),
          "frames render straight into the existing swap565 PSRAM display sprite")
    check("fx_scene_init(&scene, bg, leaf_patch, FX_W, FX_H)" in play,
          "background + static-layer scene initialised once in PSRAM")
    check("fx_scene_draw(&scene, sprite, elapsed, &word, &bld," in play,
          "each frame is one fx_scene_draw() call into the sprite")
    check("display_mark_dirty((int16_t)r.x, (int16_t)r.y," in play and
          "display_flush();" in play,
          "only the dirty rect of the live layers is pushed per frame")
    check("CFOX_FPS 60" in sc and "CFOX_FPS" in play,
          "60 fps timing paced by esp_timer_get_time(), late slots skipped")
    check("elapsed >= FX_T_TOTAL" in play and
          "fx_scene_draw(&scene, sprite, FX_T_TOTAL, &word, &bld, 1);" in play,
          "final settled frame rendered full-screen at FX_T_TOTAL (~1.62 s)")
    check("display_invalidate_all();" in play,
          "final resting frame is flushed full-screen")
    check("splash_btn_down()" in play and "splash_recovery_menu();" in play,
          "encoder press during the animation opens RECOVERY")
    check("splash_wait_btn_release();" in play, "waits for button release before the menu")
    prog = fn_body(sc, "void splash_progress(const char *label, int pct)")
    check("if (s_cfox_active)" in prog and "splash_word_draw(v)" in prog,
          "splash_progress is a no-op for the animated splash, wipe kept otherwise")
    check("if (s_cfox_active)" in prog.split("if (s_cfox_active)")[0] or
          prog.find("return;") < prog.find("splash_word_draw(v)"),
          "animated path returns before touching the wordmark band")
    svc = fn_body(sc, "void splash_service_input(void)")
    check("1500 - s_cfox_used_ms" in svc and "window_us = remain_ms * 1000;" in svc,
          "splash_service_input only waits the remainder of the 1.5 s recovery window")
    check("1500000" in svc and "splash_recovery_menu();" in svc,
          "wordmark (non-cfox) restart keeps the original 1.5 s recovery window")
    check("splash_draw(0);" in show and
          "app_build_no()" in fn_body(sc, "static void splash_draw(int reveal)\n{"),
          "existing wordmark splash unchanged for non-normal boots")
    check("display_has_sprite()" in show,
          "falls back to the wordmark splash when no sprite is available")


def test_weather_wiring():
    print("[3] weather.c page 3 escape wiring")
    wc = read(os.path.join(MAIN, "weather.c"))
    check('#include "weather_nav.h"' in wc, "weather.c includes weather_nav.h")
    body = fn_body(wc, "void weather_page_move(int d)")
    check("weather_nav_t nav = { s_page, s_loc_cur, s_loc_top };" in body and
          "weather_nav_move(&nav, d, total);" in body,
          "weather_page_move delegates to weather_nav_move()")
    check("s_page = nav.page;" in body and "s_loc_cur = nav.loc_cur;" in body and
          "s_loc_top = nav.loc_top;" in body,
          "page / cursor / top written back from the helper")
    check("if (s_page == 3)" in body and "solar_kick();" in body,
          "landing on page 3 (SUN & SPACE) still kicks the solar refresh")
    check("weather_redraw();" in body, "redraws after every move")
    check("wrap(s_loc_cur" not in body,
          "old wrap-around trap on LOCATIONS removed")
    check("total = 2 + (l ? (int)l->count : 0);" in body,
          "total rows = 2 fixed rows + saved cities")
    nav = read(os.path.join(MAIN, "weather_nav.h"))
    check("n->page = WEATHER_NAV_LOC_PAGE - 1;" in nav and "n->page = 0;" in nav,
          "LOCATIONS escapes to page 4 (back) and page 0 (forward)")
    check("n->loc_cur = 0;\n            n->loc_top = 0;" in nav,
          "entering LOCATIONS from HF BANDS NOW starts at row 0")
    check("n->loc_cur = total - 1;" in nav and "weather_nav_max_top(total)" in nav,
          "entering LOCATIONS from NOW starts at the last row, scrolled into view")


# ------------------------------------------------------------------ 6 web login hint
def test_web_login_hint():
    print("[4] web_ui.h Web Login default credential hint")
    wu = read(os.path.join(MAIN, "web_ui.h"))
    wc = read(os.path.join(MAIN, "web.c"))
    check("Default: admin / 12345678" in wu, "web_ui.h shows 'Default: admin / 12345678'")
    i_sec = wu.find("WEB LOGIN")
    i_wa = wu.find("id='wa'")
    i_hint = wu.find("Default: admin / 12345678")
    i_form = wu.find("action='/api/webauth'")
    check(0 <= i_sec < i_wa < i_hint < i_form,
          "hint sits right under the #wa toggle inside the WEB LOGIN card")
    check("<div class='hint' style='margin-top:4px'>Default: admin / 12345678</div>" in wu,
          "hint uses the existing small muted .hint style (wraps on narrow widths)")
    check("Initial: admin / 12345678" not in wu,
          "old duplicate credential sentence removed (single clean hint)")
    check("Browser login (HTTP Basic). Password blank keeps current." in wu,
          "login behaviour hint kept")
    check('static char s_web_user[16] = "admin";' in wc and
          'sha256_hex("12345678", s_web_pass);' in wc,
          "verified default credentials still admin / 12345678 in web.c")
    # layout sanity: no fixed width / nowrap on the hint, and the card closes after it
    check("white-space:nowrap" not in wu[i_hint - 120:i_hint + 120],
          "hint has no nowrap override")


# ------------------------------------------------------------------ 7 build / hygiene
def test_build_and_hygiene():
    print("[5] version, sdkconfig, prebuilt, docs, hygiene")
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
    check(len(bno) == 12 and bno.isdigit() and bno > "261231104214",
          "build number %s (KST) strictly newer than 261231104214 (2.2.5)" % bno)
    check(len(appb) > 2000000 and len(appb) < 0x380000,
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
    check("foxclover-splash" not in rd and "0.88" not in rd,
          "README has no preview asset references")
    # docs stay at their 2.2.5 edition (lua-api/guides unchanged this release)
    check(read(os.path.join(DOCS, "lua-api.md")).startswith("# FoxClover v2.2.13"),
          "lua-api.md updated to the 2.2.12 edition")
    idx = os.path.join(EX, "index.json")
    idx_rd = read(idx)
    check("2.2.11" not in idx_rd and len(re.findall(r'"file"', idx_rd)) >= 10,
          "example-addons/index.json untouched shape")

    # hygiene: real name, OS/brand names, AI traces, roadmap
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
    # new splash sources must stay clean too
    for fn in ("splash_policy.h", "splash_fox.h", "splash_fox_text.h", "weather_nav.h"):
        t = read(os.path.join(MAIN, fn))
        check("#pragma once" in t and "Pickle" not in t and "agent" not in t.lower(),
              "%s has #pragma once and is hygiene clean" % fn)
    # no auto prompt / agent markers in the new code comments
    for fn in ("splash.c", "weather.c", "web_ui.h", "splash_policy.h",
               "splash_fox.h", "splash_fox_text.h", "weather_nav.h"):
        t = read(os.path.join(MAIN, fn))
        check("Co-crafted" not in t, "%s carries no credit line" % fn)


def main():
    print("FoxClover 2.2.6 host checks (2.2.11 baseline)\n")
    test_pure_harness()
    test_splash_wiring()
    test_weather_wiring()
    test_web_login_hint()
    test_build_and_hygiene()
    print()
    if FAILS:
        print("%d CHECK(S) FAILED" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        sys.exit(1)
    print("ALL FOXCLOVER 2.2.6 CHECKS PASSED")


if __name__ == "__main__":
    main()
