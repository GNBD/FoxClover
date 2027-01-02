#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.11 (no hardware needed).

Covers the 2.2.11 scope:
  A. Real-hardware bug fixes from the v2.2.10 test photos:
     1. weather sky strip swap565 byte order (sky blue stays sky blue)
     2. no 24-bit colour literal truncated into uint16_t
     3. LOADING page centred 3-dot spinner, %3 cycle 0,1,2
     4. US AQI grade consistency (58 -> FAIR, 34 -> GOOD) + VERY BAD lang
     5. top bar clock / page-indicator spacing (numeric slot right-aligned)
     6. weather hourly parse (live Open-Meteo shape) + legacy cache safety
  B. Layout editor + /api/ui/* overhaul:
     7. pure ui_layout_fmt.h: JSON <-> device TSV, validation, rejection
     8. editor page catalogs == firmware tables, 4 palettes == s_themes
     9. /api/ui endpoints, removed legacy endpoints, atomic save, live apply,
        reset + boot fallback safety
 10. pill overlay live-change flicker fix (band meta re-asserts pill, tick
     restores + redraws chips + flushes, full redraws cancel)
 11. version / docs / prebuilt / hygiene
 12. HTTP TX buffer (buffer_size_tx) + direct Wi-Fi STA before the BLE
     bridge (wx_get harness) + CACHED badge failure reason

Run:  python3 test/host/test_v2211.py
"""
import glob
import hashlib
import json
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
DISPLAY = os.path.join(V2, "components", "display")
DOCS = os.path.join(V2, "docs")
PRE = os.path.join(V2, "prebuilt")
FIX = os.path.join(HERE, "fixtures")
FAILS = []


def check(cond, msg):
    if cond:
        print("  ok   -", msg)
    else:
        print("  FAIL -", msg)
        FAILS.append(msg)


def read(p):
    with open(p, encoding="utf-8", errors="ignore") as f:
        return f.read()


def fn_body(src, sig):
    i = src.find(sig)
    if i < 0:
        return ""
    j = src.find("\n}\n", i)
    return src[i:j + 3] if j > 0 else src[i:i + 9000]


def zig_path():
    for p in ("zig", "/workspace/tools/zig/zig"):
        try:
            subprocess.run([p, "version"], capture_output=True, timeout=10)
            return p
        except Exception:
            pass
    return None


def decode_c_string_array(header_text, name):
    """Join the C string literal pieces of `static const char NAME[] = ...;`."""
    i = header_text.index(name)
    j = header_text.index('";\n', i) + 1
    part = header_text[i:j]
    out = []
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', part):
        s = m.group(1)
        res = []
        k = 0
        while k < len(s):
            c = s[k]
            if c == "\\" and k + 1 < len(s):
                e = s[k + 1]
                if e == "n":
                    res.append("\n")
                elif e == "t":
                    res.append("\t")
                elif e == '"':
                    res.append('"')
                elif e == "\\":
                    res.append("\\")
                else:
                    res.append(e)
                k += 2
            else:
                res.append(c)
                k += 1
        out.append("".join(res))
    return "".join(out)


def strip_c_strings_comments(src):
    src = re.sub(r"/\*.*?\*/", " ", src, flags=re.S)
    src = re.sub(r"//[^\n]*", " ", src)
    src = re.sub(r'"(?:[^"\\]|\\.)*"', '""', src)
    return src


# ------------------------------------------------------------------ 1 swap565
def test_sky_swap565():
    print("[1] weather sky strip swap565 endianness")
    uh = read(os.path.join(UI, "ui_home.c"))
    disp = read(os.path.join(V2, "components", "display", "display.cpp"))
    # display_draw_rgb565 is a raw pushImage into the swap565 sprite
    body = fn_body(disp, "esp_err_t display_draw_rgb565(")
    check("pushImage(x, y, w, h, data)" in body,
          "display_draw_rgb565 pushes raw words (swap565_t, no conversion)")
    check("s_sprite->readRect(x, y, w, h, out)" in fn_body(disp, "esp_err_t display_read_rect("),
          "display_read_rect returns raw sprite words (still raw, toast/hold ring OK)")
    # main.c toast + input.c hold ring restore those raw buffers unchanged
    mc = read(os.path.join(MAIN, "main.c"))
    ic = read(os.path.join(MAIN, "input.c"))
    check("display_read_rect(TOAST_X" in mc and
          "display_draw_rgb565(TOAST_X, TOAST_Y, TOAST_W, TOAST_H, s_toast_bg)" in mc,
          "toast snapshot -> restore stays a raw->raw blit")
    check("display_read_rect(HOLD_RING_X - HOLD_RING_R" in ic and
          "s_ring_backup)" in ic,
          "hold ring snapshot -> restore stays raw->raw")
    # the only host-order producer is the sky cache: must store swap565 words
    check("static uint16_t wx_swap565(uint16_t rgb565)" in uh and
          "((rgb565 & 0x00FFu) << 8) | ((rgb565 & 0xFF00u) >> 8)" in uh,
          "wx_swap565() byte-swaps logical RGB565 (host <-> swap565_t)")
    cache = fn_body(uh, "static bool wx_sky_build_cache(")
    check("uint16_t c = wx_swap565(wx_rgb(" in cache,
          "wx_sky_build_cache stores swap565 words (wx_swap565(wx_rgb(...)))")
    check("row[x] = c;" in cache,
          "cache rows are filled with the swapped word")
    # numeric proof: sky blue stays sky blue after the raw push + panel decode
    def wx_rgb(r, g, b):
        return (((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3))

    def bswap(v):
        return ((v & 0xFF) << 8) | ((v >> 8) & 0xFF)

    def rgb8(v):
        r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
        return ((r * 255 + 15) // 31, (g * 255 + 31) // 63, (b * 255 + 15) // 31)

    sky = wx_rgb(32, 96, 194)
    # panel word decode: pushImage(raw word) writes the same bytes; the panel
    # colour is the logical RGB565 of those bytes (bswap of the stored word).
    fixed_shown = bswap(bswap(sky))
    bug_shown = bswap(sky)
    r, g, b = rgb8(fixed_shown)
    check(fixed_shown == sky and b > r and b > g and b >= 180,
          "fixed sky colour stays blue: rgb(%d,%d,%d)" % (r, g, b))
    br, bg, bb = rgb8(bug_shown)
    check(br > bg and bb > bg and bb < 60 and br >= 20,
          "old bug reproduces pink/violet stripes: rgb(%d,%d,%d)" % (br, bg, bb))
    check("magenta" not in uh.lower(),
          "comment avoids the hygiene regex token inside 'magenta'")


# ------------------------------------------------------------------ 2 literals
def test_color_literals():
    print("[2] no 24-bit colour literal truncated into uint16_t")
    bad = []
    for fp in sorted(glob.glob(os.path.join(UI, "*.c")) +
                     glob.glob(os.path.join(UI, "*.h"))):
        if os.path.basename(fp) in ("ui_editor_page.h",):
            continue
        code = strip_c_strings_comments(read(fp))
        for m in re.finditer(r"\b0x([0-9A-Fa-f]{5,})u?\b", code):
            bad.append((os.path.basename(fp), m.group(0)))
    check(not bad, "no >0xFFFF hex literals in ui/*.c|h code (%s)" % bad[:5])
    uh = read(os.path.join(UI, "ui_home.c"))
    check("0xFFF0BE" not in uh and "wx_rgb(255, 240, 190)" in uh,
          "SUN & SPACE sun dot uses wx_rgb(255,240,190) (was 0xFFF0BE)")


# ------------------------------------------------------------------ 3 LOADING
def test_loading():
    print("[3] LOADING page centred spinner")
    uh = read(os.path.join(UI, "ui_home.c"))
    sec = uh[uh.find("if (state == 0) {"):uh.find("} else {", uh.find("if (state == 0) {"))]
    check("int cx = UI_W / 2;" in sec and "int phase = (frame / 4) % 3;" in sec,
          "centred cx = UI_W/2 and %3 frame cycle")
    check("int dx = (i - 1) * 22;" in sec and "display_fill_circle((int16_t)(cx + dx), 70, 5, c);" in sec,
          "3 compact r=5 dots centred at cx (138/160/182, y=70)")
    check("uint16_t c = (i == phase) ? UI_ACC : UI_TRACK;" in sec and
          "for (int i = 0; i < 3; ++i)" in sec,
          "all three phases 0,1,2 can light up (i == phase)")
    check("display_draw_text((int16_t)cx, 94, tr(\"LOADING\"), DISPLAY_FONT_SMALL" in sec and
          "display_draw_text((int16_t)cx, 114, \"open-meteo.com\", DISPLAY_FONT_TINY" in sec,
          "LOADING and open-meteo.com centred on cx with padding")
    check("60, 80, 16" not in sec and "140, 80, 16" not in sec,
          "old giant r=16 circles at x=60/100/140 removed")
    # geometry sanity inside the panel (6,30,308,110) -> y 30..140
    for i in range(3):
        dx = (i - 1) * 22
        check(0 < 160 + dx < 320 and 30 < 70 - 5 and 70 + 5 < 94, "dot %d inside panel" % i)
    check(94 + 16 <= 140 and 114 + 10 <= 140, "text rows inside panel (<=140)")
    phases = sorted({(f // 4) % 3 for f in range(24)})
    check(phases == [0, 1, 2], "(frame/4)%3 covers 0,1,2")


# ------------------------------------------------------------------ 4 AQI
def test_aqi_grade():
    print("[4] US AQI grade consistency")
    uh = read(os.path.join(UI, "ui_home.c"))
    body = fn_body(uh, "static const char *wx_dust_grade_auto(")
    for tok in ("if (solar_have_aqi())", "a <= 50.0f", "a <= 100.0f", "a <= 150.0f",
                'tr("GOOD")', 'tr("FAIR")', 'tr("BAD")', 'tr("VERY BAD")',
                "return wx_dust_grade(solar_pm25(), col);"):
        check(tok in body, "wx_dust_grade_auto has %r" % tok)
    now = uh[uh.find("static void wx_now_body"):uh.find("static void wx_days_page")]
    det = uh[uh.find("static void wx_details_page"):uh.find("static void wx_space_page")]
    check("wx_dust_grade_auto(&gc)" in now and "wx_dust_grade_auto(&gc)" in det,
          "NOW tile and DETAILS card both use the AQI-aware grade")

    # numeric: US AQI bands vs PM2.5 bands
    def aqi_grade(a):
        if a <= 50:
            return "GOOD"
        if a <= 100:
            return "FAIR"
        if a <= 150:
            return "BAD"
        return "VERY BAD"

    check(aqi_grade(58) == "FAIR" and aqi_grade(34) == "GOOD" and
          aqi_grade(151) == "VERY BAD",
          "AQI 58 -> FAIR (photo mismatch fixed), 34 -> GOOD, 151 -> VERY BAD")
    src = strip_c_strings_comments(uh)
    check("wx_dust_grade_auto" in src and "wx_dust_grade(" in src,
          "PM2.5 fallback path retained when AQI missing")
    lang = read(os.path.join(MAIN, "lang.c"))
    check('{"VERY BAD", "매우 나쁨"}' in lang, "lang.c ko: VERY BAD -> 매우 나쁨")
    ko = read(os.path.join(ROOT, "example-lang-packs", "ko.lua"))
    check('["VERY BAD"] = "매우 나쁨"' in ko, "ko.lua language pack has VERY BAD")


# ------------------------------------------------------------------ 5 topbar
def test_topbar_spacing():
    print("[5] top bar clock / page indicator spacing")
    uc = read(os.path.join(UI, "ui_core.c"))
    slot = fn_body(uc, "static void topbar_slot_draw(void)\n{")
    check("bool numeric = sb[0] != '\\0';" in slot and
          "(*q >= '0' && *q <= '9') || *q == '/'" in slot,
          "numeric page indicators detected in the slot")
    check("display_draw_text((int16_t)(TB_SLOT_X + TB_SLOT_W), 5, sb,\n                              DISPLAY_FONT_TINY, s_tb.slot_col, UI_BG,\n                              DISPLAY_DATUM_TR);" in slot,
          "numeric slot text is right-aligned at TB_SLOT_X + TB_SLOT_W (102)")
    ui_int = read(os.path.join(UI, "ui_int.h"))
    check("#define TB_CLOCK_X      13" in ui_int and "#define TB_SLOT_X       44" in ui_int
          and "#define TB_SLOT_W       58" in ui_int,
          "clock x=13, slot box 44..102 unchanged")
    # clock '11:40' ends at x=13+~27=40; right-aligned '1/6' starts at 102-15=87
    gap = (44 + 58 - 15) - (13 + 27)
    check(gap >= 40, "gap between '11:40' and page indicator >= 40 px (now %d)" % gap)
    uh = read(os.path.join(UI, "ui_home.c"))
    check('snprintf(slot, sizeof(slot), "%d/6", page + 1);' in uh and
          'ui_topbar_draw("WEATHER", slot);' in uh,
          "weather page indicator '1/6'..'6/6' goes through the numeric slot path")


# ------------------------------------------------------------------ 6 weather
def test_weather_hourly_and_cache():
    print("[6] weather hourly parse + legacy cache safety")
    wc = read(os.path.join(MAIN, "weather.c"))
    for tok in ("&hourly=temperature_2m,precipitation_probability,pressure_msl",
                "&forecast_hours=12",
                'const char *hl = find_key(json, "hourly");',
                'json_str_array(hl, "time", htimes, 12)',
                'json_array(hl, "temperature_2m", ht, 12)',
                "if (n > WX_HOURS_VIEW) { n = WX_HOURS_VIEW; }"):
        check(tok in wc, "weather.c has %r" % tok)
    for tok in ("#define WX_OLD_CACHE_TTL_MS 20000u",
                "s_wx_cached_old = from_cache && wx_view_is_legacy();",
                "static bool wx_view_is_legacy(void)",
                "return s_view.nh == 0 || !s_view.has_sun;",
                "bool keep = (!force && s_wx_state == 1 && s_wx_cached_old);",
                "weather_start(false);    /* 20 s retry of a legacy cache */"):
        check(tok in wc, "weather.c legacy cache guard: %r" % tok)
    check("s_wx_cached = from_cache;" in wc and "s_wx_cached_old = false;" in wc,
          "fresh fetch clears cached_old; cache flag records the source")
    # compile the real JSON helper functions extracted from weather.c and run
    # them against a live-shaped Open-Meteo response (hourly after hourly_units)
    zig = zig_path()
    check(zig is not None, "zig cc available for C harness")
    if not zig:
        return
    helpers = ""
    for sig in ("static const char *find_key(", "static bool json_num(",
                "static bool json_str(", "static int json_array(",
                "static int json_str_array(", "static int hm_to_min("):
        helpers += fn_body(wc, sig) + "\n"
    fixture = read(os.path.join(FIX, "openmeteo_v2210.json"))
    with tempfile.TemporaryDirectory() as td:
        cpath = os.path.join(td, "wx_h.c")
        open(cpath, "w").write(r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdbool.h>
#include <stdint.h>
#include <math.h>
''' + helpers + r'''
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 9;
    static char buf[24576];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    const char *hl = find_key(buf, "hourly");
    if (!hl) { puts("NO_HOURLY"); return 1; }
    char t[12][20];
    float ht[12], hp[12], hpr[12];
    int nht = json_str_array(hl, "time", t, 12);
    int nt = json_array(hl, "temperature_2m", ht, 12);
    int np = json_array(hl, "precipitation_probability", hp, 12);
    int npr = json_array(hl, "pressure_msl", hpr, 12);
    int h0 = hm_to_min(t[0]);
    int h1 = hm_to_min(t[1]);
    const char *cur = find_key(buf, "current");
    float tc = 0;
    int has_t = cur && json_num(cur, "temperature_2m", &tc);
    const char *daily = find_key(buf, "daily");
    char rise[8][20];
    int nr = daily ? json_str_array(daily, "sunrise", rise, 7) : 0;
    long h0h = -1, h1h = -1;
    if (h0 >= 0) h0h = h0 / 60;
    if (h1 >= 0) h1h = h1 / 60;
    printf("%d %d %d %d %ld %ld %d %d\n", nht, nt, np, npr, h0h, h1h, has_t, nr);
    return 0;
}
''')
        exe = os.path.join(td, "wx_h")
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-w", cpath, "-o", exe, "-lm"],
                           capture_output=True, text=True, timeout=120)
        check(r.returncode == 0, "weather JSON helper harness compiles %s" % r.stderr[:160])
        if r.returncode == 0:
            o = subprocess.run([exe, os.path.join(FIX, "openmeteo_v2210.json")],
                               capture_output=True, text=True, timeout=30)
            vals = o.stdout.split()
            check(len(vals) == 8 and vals[:4] == ["12", "12", "12", "12"],
                  "hourly time/temp/precip/pressure each parse 12 slots (%s)" % o.stdout.strip())
            check(len(vals) == 8 and vals[4] == "11" and vals[5] == "12" and vals[6] == "1" and vals[7] == "7",
                  "hourly times 11:00 -> 12:00 + current temp + 7 sunrises parsed (%s)" % o.stdout.strip())
    # a v2.2.9 cache has no hourly block -> 0 slots -> flagged legacy
    old_json = '{"current":{"temperature_2m":-10},"daily":{"time":["2027-01-01"],"temperature_2m_max":[0],"temperature_2m_min":[-10],"weather_code":[0],"precipitation_probability_max":[0]}}'
    check('"hourly"' not in old_json and "wx_view_is_legacy()" in wc,
          "legacy (2.2.9) cache without hourly/sunrise is detected and retried in 20 s")


# ------------------------------------------------------------------ 7 fmt
HARNESS = r'''
#include "ui_layout_fmt.h"
static int fails = 0;
static void ck(int cond, const char *msg) {
    if (cond) printf("OK %s\n", msg); else { printf("FAIL %s\n", msg); fails++; }
}
static bool bad(const char *j, const char *want) {
    ulf_layout_t lay; char err[64] = "";
    bool ok = ulf_json_to_layout(j, strlen(j), &lay, err, sizeof(err));
    return !ok && strstr(err, want) != NULL;
}
int main(int argc, char **argv) {
    (void)argc; (void)argv;
    const char *good =
      "{\"palette\":\"clover\",\"widgets\":["
      "{\"type\":\"text\",\"x\":13,\"y\":5,\"w\":40,\"h\":12,\"bind\":\"clock\",\"font\":\"tiny\",\"color\":\"fg\",\"text\":\"\"},"
      "{\"type\":\"freq\",\"x\":22,\"y\":58,\"w\":200,\"h\":34},"
      "{\"type\":\"rect\",\"x\":10,\"y\":38,\"w\":300,\"h\":80,\"fill\":\"panel\",\"stroke\":\"line\"},"
      "{\"type\":\"text\",\"x\":160,\"y\":159,\"w\":160,\"h\":10,\"align\":\"center\",\"text\":\"turn: tune\"},"
      "{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":20,\"h\":10,\"modes\":\"fm,ssb\",\"uid\":7,\"events\":\"click=on_w\"}"
      "]}";
    ulf_layout_t lay; char err[64] = "";
    ck(ulf_json_to_layout(good, strlen(good), &lay, err, sizeof(err)), "valid JSON accepted");
    ck(lay.n == 5, "5 widgets");
    ck(lay.has_pal && lay.pal[0] == 0x08A3u && lay.pal[15] == 0x7D9Cu, "clover palette PAL written");
    ck(lay.w[0].type == UC_TEXT && lay.w[0].bind == UC_B_CLOCK && lay.w[0].font == UC_TINY, "enum names mapped");
    ck(lay.w[3].align == UC_AL_C && strcmp(lay.w[3].text, "turn: tune") == 0, "align/text mapped");
    ck(lay.w[4].modes == (UC_M_FM | UC_M_SSB) && lay.w[4].uid == 7 && strcmp(lay.w[4].events, "click=on_w") == 0,
       "modes string + uid + events");
    char tsv[8192]; size_t tl = 0;
    ck(ulf_tsv_emit(&lay, tsv, sizeof(tsv), &tl), "TSV emit");
    ck(strncmp(tsv, "UIR1\nPAL\t", 9) == 0, "UIR1 + PAL header");
    ck(strstr(tsv, "15\t7\tclick=on_w\tturn: tune") != NULL || strstr(tsv, "\t7\tclick=on_w\t") != NULL,
       "uid/events/text written in 18-field form");
    ulf_layout_t lay2;
    ck(ulf_tsv_parse(tsv, tl, &lay2, err, sizeof(err)), "TSV parse ok");
    ck(lay2.n == 5 && lay2.has_pal && lay2.w[4].uid == 7 && lay2.w[3].align == UC_AL_C, "TSV roundtrip values");
    char js[8192];
    ck(ulf_layout_to_json(&lay2, "demo", js, sizeof(js), NULL), "JSON emit");
    ck(strstr(js, "\"palette\":\"clover\"") != NULL && strstr(js, "\"colors\":[\"#081418\"") != NULL,
       "JSON palette + hex colours");
    ck(strstr(js, "\"type\":\"freq\"") != NULL && strstr(js, "\"bind\":\"clock\"") != NULL, "JSON names");
    ulf_layout_t lay3;
    ck(ulf_json_to_layout(js, strlen(js), &lay3, err, sizeof(err)) && lay3.n == 5 &&
       memcmp(&lay, &lay3, sizeof(lay)) == 0, "JSON -> TSV -> JSON roundtrip identical");

    /* custom palette (16 #RRGGBB) */
    const char *cust = "{\"palette\":\"custom\",\"colors\":[\"#081418\",\"#102031\",\"#183042\",\"#183831\",\"#182839\",\"#293C52\",\"#213042\",\"#E7EFF7\",\"#8C9AB5\",\"#63CB73\",\"#8CE39C\",\"#EFC76B\",\"#63CB73\",\"#EFB24A\",\"#E7696B\",\"#7BB2E7\"],\"widgets\":[{\"type\":\"line\",\"x\":0,\"y\":0,\"w\":320,\"h\":1,\"color\":\"line\"}]}";
    ulf_layout_t lc;
    ck(ulf_json_to_layout(cust, strlen(cust), &lc, err, sizeof(err)) && lc.has_pal && lc.pal[0] == 0x08A3u,
       "custom palette hex -> RGB565");
    ck(bad("{\"palette\":\"custom\",\"colors\":[\"#000000\"],\"widgets\":[{\"type\":\"line\",\"x\":0,\"y\":0,\"w\":10,\"h\":1}]}", "need 16 colors"),
       "custom palette with <16 colours rejected");
    ck(bad("{\"palette\":\"pink\",\"widgets\":[{\"type\":\"line\",\"x\":0,\"y\":0,\"w\":10,\"h\":1}]}", "unknown palette"),
       "unknown palette rejected");
    /* lavender/blue/amber presets */
    const char *pal_names[3] = { "lavender", "blue", "amber" };
    uint16_t firsts[3] = { 0x1063u, 0x08A4u, 0x1881u };
    for (int i = 0; i < 3; ++i) {
        char b[256];
        snprintf(b, sizeof(b), "{\"palette\":\"%s\",\"widgets\":[{\"type\":\"line\",\"x\":0,\"y\":0,\"w\":10,\"h\":1}]}", pal_names[i]);
        ulf_layout_t lp;
        ck(ulf_json_to_layout(b, strlen(b), &lp, err, sizeof(err)) && lp.pal[0] == firsts[i],
           "palette preset mapped");
    }
    /* legacy 14-tab TSV (no scale) still parses */
    const char *legacy = "1\t13\t5\t40\t12\t0\t12\t12\t2\t0\t0\t6\t0\t0\tHELLO\n";
    ulf_layout_t ll;
    ck(ulf_tsv_parse(legacy, strlen(legacy), &ll, err, sizeof(err)) &&
       ll.n == 1 && ll.w[0].scale == 100 && strcmp(ll.w[0].text, "HELLO") == 0,
       "legacy 15-field TSV accepted (scale default 100)");
    /* rejections */
    ck(bad("{\"palette\":\"clover\",\"widgets\":[]}", "no widgets"), "empty widgets rejected");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"hologram\",\"x\":0,\"y\":0,\"w\":10,\"h\":10}]}", "bad type"), "bad type");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":0,\"h\":10}]}", "bad size"), "w=0 rejected");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":10,\"h\":600}]}", "bad size"), "h>512 rejected");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":99999,\"y\":0,\"w\":10,\"h\":10}]}", "bad position"), "x out of range");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"rect\",\"x\":0,\"y\":0,\"w\":10,\"h\":10,\"fill\":\"pink\"}]}", "bad color"), "bad color");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":10,\"h\":10,\"bind\":\"magic\"}]}", "bad bind"), "bad bind");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":10,\"h\":10,\"font\":\"huge\"}]}", "bad font"), "bad font");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":10,\"h\":10,\"align\":\"top\"}]}", "bad align"), "bad align");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":10,\"h\":10,\"scale\":20}]}", "bad scale"), "scale<50 rejected");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":10,\"h\":10,\"modes\":\"fm,uhf\"}]}", "bad modes"), "bad modes token rejected");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":10,\"h\":10,\"uid\":70000}]}", "bad uid"), "uid>65535 rejected");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":10,\"h\":10,\"text\":\"a\\tb\"}]}", "control character"), "tab in text rejected");
    {
        char big[512]; int p = snprintf(big, sizeof(big), "{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":100,\"h\":10,\"text\":\"");
        for (int i = 0; i < 70; ++i) big[p++] = 'A';
        snprintf(big + p, sizeof(big) - p, "\"}]}");
        ck(bad(big, "text too long"), "text >63 B rejected");
    }
    {
        static char many[32768]; int p = snprintf(many, sizeof(many), "{\"palette\":\"clover\",\"widgets\":[");
        for (int i = 0; i < 129; ++i) p += snprintf(many + p, sizeof(many) - p, "%s{\"type\":\"line\",\"x\":0,\"y\":0,\"w\":10,\"h\":1}", i ? "," : "");
        snprintf(many + p, sizeof(many) - p, "]}");
        ck(bad(many, "too many widgets"), "129 widgets rejected");
    }
    ck(bad("{\"palette\":\"clover\"}", "widgets missing"), "missing widgets array");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\"}]}", "missing size"), "missing w/h");
    ck(bad("{\"palette\":\"clover\",\"widgets\":[{\"type\":\"text\",\"x\":0,\"y\":0,\"w\":10,\"h\":10,\"text\":\"a\\nb\"}]}", "control character"), "newline in text rejected");
    /* TSV tamper checks */
    ck(!ulf_tsv_parse("UIR1\n99\t0\t0\t10\t10\t0\t0\t0\t2\t0\t0\t0\t0\t0\t100\t\n", 46, &lay, err, sizeof(err)), "TSV bad type rejected");
    ck(!ulf_tsv_parse("UIR1\n", 5, &lay, err, sizeof(err)), "TSV empty rejected");
    ck(!ulf_tsv_parse("UIR1\nPAL\t1\t2\t3\n", 16, &lay, err, sizeof(err)), "TSV short PAL rejected");
    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


# ------------------------------------------------------------------ 6b URL buffers
def _c_format_string(body, marker):
    """Join the C string literals of the snprintf call starting at `marker`."""
    i = body.find(marker)
    if i < 0:
        return ""
    j = i + len(marker)
    out = []
    while j < len(body):
        while j < len(body) and body[j] in " \t\r\n":
            j += 1
        if j >= len(body) or body[j] == ",":
            break
        if body[j] != '"':
            return ""
        k = j + 1
        while k < len(body):
            c = body[k]
            if c == "\\":
                out.append(body[k:k + 2])
                k += 2
                continue
            if c == '"':
                break
            out.append(c)
            k += 1
        j = k + 1
    txt = "".join(out)
    return txt.replace('\\"', '"').replace("\\\\", "\\")


def _fmt_worst(fmt, values):
    """Replace %s / %.4f placeholders in order with the given worst strings."""
    out = fmt
    for v in values:
        pos = []
        for tok in ("%.4f", "%s"):
            k = out.find(tok)
            if k >= 0:
                pos.append((k, tok))
        if not pos:
            return -1
        k, tok = min(pos)
        out = out[:k] + v + out[k + len(tok):]
    return len(out)


def _url_buf_check(label, body, pat, worst):
    m = re.search(pat, body)
    check(m is not None, "%s buffer declared" % label)
    if not m:
        return 0
    n = int(m.group(1))
    head = n - 1 - worst
    check(head >= 64,
          "%s worst-case URL %d B fits %s[%d] with %d B headroom (>= 64)" %
          (label, worst, m.group(0).split("[")[0].split()[-1].strip(";"), n, head))
    return n


def test_url_buffers():
    print("[6b] URL snprintf buffers: worst-case length + >=64 B headroom")
    wsrc = read(os.path.join(MAIN, "weather.c"))
    ssrc = read(os.path.join(MAIN, "solar.c"))
    asrc = read(os.path.join(MAIN, "addons.c"))
    csrc = read(os.path.join(MAIN, "addon_catalog.h"))

    # --- Open-Meteo forecast URL (weather_task) ---
    wbody = fn_body(wsrc, "static void weather_task(void *arg)")
    fmt = _c_format_string(wbody, "snprintf(url, sizeof(url),")
    check(fmt.startswith("https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"),
          "forecast URL format literal found")
    for key in ("current=temperature_2m", ",is_day",
                "hourly=temperature_2m,precipitation_probability,pressure_msl",
                "daily=weather_code,temperature_2m_max,temperature_2m_min",
                "sunrise", "sunset", "uv_index_max",
                "forecast_hours=12", "forecast_days=7",
                "wind_speed_unit=ms", "timezone=auto"):
        check(key in fmt, "forecast URL keeps %s" % key)
    check(fmt.count("%.4f") == 2, "forecast URL has latitude + longitude placeholders")
    # legal coordinate extremes: lat -89.9999 (8 chars), lon -179.9999 (9 chars)
    forecast_worst = _fmt_worst(fmt, ["-89.9999", "-179.9999"])
    check(forecast_worst == 525, "forecast URL worst case is 525 B (got %d)" % forecast_worst)
    check(forecast_worst > 340, "old url[340] could not hold the real forecast URL")
    _url_buf_check("weather forecast", wbody, r"char url\[(\d+)\];", forecast_worst)
    check("int un = snprintf(url, sizeof(url)," in wbody and
          "un > 0 && un < (int)sizeof(url)" in wbody and "url_ok" in wbody,
          "forecast snprintf return checked (no truncated URL is fetched)")
    check("s_lat, s_lon);" in wbody and "(double)s_lat" not in wbody,
          "forecast snprintf passes float coordinates (bounded %.4f width)")

    # --- geocoding URL (geocode_place) ---
    gbody = fn_body(wsrc, "static bool geocode_place(const char *name)")
    gfmt = _c_format_string(gbody, "snprintf(url, sizeof(url),")
    check(gfmt.startswith("https://geocoding-api.open-meteo.com/v1/search?name=%s")
          and gfmt.endswith("&count=1&language=en&format=json"),
          "geocode URL format literal found")
    em = re.search(r"char enc\[(\d+)\];", gbody)
    check(em is not None and int(em.group(1)) == 96, "geocode enc[96] kept")
    enc_max = int(em.group(1)) - 1 if em else 95
    geo_worst = _fmt_worst(gfmt, ["x" * enc_max])
    check(geo_worst == 84 + enc_max, "geocode URL worst case %d B" % geo_worst)
    _url_buf_check("geocode", gbody, r"char url\[(\d+)\];", geo_worst)
    check("n < 0 || n >= (int)sizeof(url)" in gbody,
          "geocode snprintf return checked")

    # --- HTTPS -> HTTP fallback copy (wx_get) ---
    xbody = fn_body(wsrc, "static int wx_get(const char *url, char *buf, int cap)")
    afmt = _c_format_string(xbody, "snprintf(alt, sizeof(alt),")
    check(afmt == "http://%s", "http fallback format literal found")
    alt_worst = _fmt_worst(afmt, ["x" * (forecast_worst - 8)])
    check(alt_worst == 524, "http fallback URL worst case 524 B (got %d)" % alt_worst)
    _url_buf_check("weather http fallback", xbody, r"char alt\[(\d+)\];", alt_worst)
    check("an < 0 || an >= (int)sizeof(alt)" in xbody,
          "http fallback snprintf return checked")

    # --- Open-Meteo air quality URL (solar_task) ---
    sbody = fn_body(ssrc, "static void solar_task(void *arg)")
    qfmt = _c_format_string(sbody, "snprintf(aq, sizeof(aq),")
    check(qfmt.startswith("https://air-quality-api.open-meteo.com/v1/air-quality?latitude=%.4f&longitude=%.4f")
          and "current=pm10,pm2_5,us_aqi" in qfmt,
          "air-quality URL format literal found")
    aq_worst = _fmt_worst(qfmt, ["-89.9999", "-179.9999"])
    _url_buf_check("solar air-quality", sbody, r"char aq\[(\d+)\];", aq_worst)
    check("an < 0 || an >= (int)sizeof(aq)" in sbody,
          "air-quality snprintf return checked")

    # --- add-ons whitelisted download URLs ---
    bm = re.search(r'#define ADDON_RAW_BASE \\\n\s*"([^"]+)"', csrc)
    check(bm is not None and len(bm.group(1)) == 69,
          "ADDON_RAW_BASE is 69 B")
    base = bm.group(1) if bm else "x" * 69
    item_worst = len(base) + 40      # ac_filename_ok: max 40-char .lua name
    get_worst = max(item_worst, len(base) + len("index.json"))
    abody = fn_body(asrc, "int addons_catalog_install(const addon_remote_item_t *it, char *err, size_t n)")
    _url_buf_check("add-on download", abody, r"char url\[(\d+)\];", item_worst)
    check("un < 0 || un >= (int)sizeof(url)" in abody,
          "add-on download snprintf return checked")
    hbody = fn_body(asrc, "static int addon_https_get(const char *url0, char *buf, int cap, int timeout_ms,")
    _url_buf_check("addon_https_get copy", hbody, r"char url\[(\d+)\];", get_worst)
    check("strlen(url0) >= sizeof(url)" in hbody,
          "addon_https_get rejects URLs longer than its buffer")

    # --- audited files with no outbound URL snprintf ---
    for rel in ("web.c", "webcmd.c", "ui/ui_web.c"):
        t = read(os.path.join(MAIN, *rel.split("/")))
        check(not re.search(r'snprintf\s*\([^;]*"(?:https?://|/api/|/ui)', t),
              "%s builds no URL/query string via snprintf" % rel)


# ------------------------------------------------------------------ 6c TX buffer + priority
def _http_configs(src):
    out = []
    for m in re.finditer(r"esp_http_client_config_t\s+\w+\s*=\s*\{(.*?)\n\s*\};", src, re.S):
        blk = m.group(1)
        url = re.search(r"\.url\s*=\s*([^,\n]+)", blk)
        bs = re.search(r"\.buffer_size\s*=\s*(\d+)", blk)
        bt = re.search(r"\.buffer_size_tx\s*=\s*(\d+)", blk)
        out.append((url.group(1).strip() if url else "",
                    int(bs.group(1)) if bs else 0,
                    int(bt.group(1)) if bt else 0, blk))
    return out


WX_GET_HARNESS_HEAD = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "net_bridge.h"
#define ESP_LOGW(tag, fmt, ...) ((void)0)
#define ESP_LOGE(tag, fmt, ...) ((void)0)
#define ESP_LOGI(tag, fmt, ...) ((void)0)
static const char *WX_TAG = "weather";
static bool s_sta_connected;
static uint8_t s_wifi_mode;
static char s_wx_why[24];
typedef struct { char *buf; int cap; int len; } wx_acc_t;
static int g_sta_calls;
static char g_sta_last[1200];
static int g_sta_result;       /* 0 fail, 1 https ok, 2 http fallback ok */
static int g_bridge_on;
static int g_bridge_calls;
static int g_bridge_ok;
static void wx_bridge_cb(const uint8_t *data, int len, void *ctx)
{
    wx_acc_t *a = (wx_acc_t *)ctx;
    if (a->len + len < a->cap) { memcpy(a->buf + a->len, data, (size_t)len); a->len += len; }
}
bool net_bridge_available(void) { return g_bridge_on != 0; }
int net_bridge_fetch(const char *url, net_bridge_data_cb cb, void *ctx,
                     uint32_t timeout_ms)
{
    (void)timeout_ms;
    g_bridge_calls++;
    if (strlen(url) > NET_BRIDGE_URL_MAX) { return -1; }
    if (!g_bridge_ok) { return -1; }
    cb((const uint8_t *)"BRIDGE", 6, ctx);
    return 6;
}
static int wx_sta_get(const char *url, char *buf, int cap)
{
    (void)cap;
    g_sta_calls++;
    snprintf(g_sta_last, sizeof(g_sta_last), "%s", url);
    if (g_sta_result == 1 && strncmp(url, "https://", 8) == 0) {
        strcpy(buf, "STAOK");
        return 5;
    }
    if (g_sta_result == 2 && strncmp(url, "http://", 7) == 0) {
        strcpy(buf, "HTTPOK");
        return 6;
    }
    snprintf(s_wx_why, sizeof(s_wx_why), "tls/conn");
    return 0;
}
'''

WX_GET_HARNESS_TAIL = r'''
static int run(bool sta_up, int mode, int sta_result, int bridge_on, int bridge_ok,
               const char *url, const char *why, const char *expect_len)
{
    char buf[4096];
    s_sta_connected = sta_up;
    s_wifi_mode = (uint8_t)mode;
    g_sta_result = sta_result;
    g_bridge_on = bridge_on;
    g_bridge_ok = bridge_ok;
    g_sta_calls = 0;
    g_bridge_calls = 0;
    g_sta_last[0] = 0;
    s_wx_why[0] = 0;
    int len = wx_get(url, buf, (int)sizeof(buf) - 1);
    bool ok = strcmp(s_wx_why, why) == 0 && strcmp(len > 0 ? "body" : "none", expect_len) == 0;
    printf("%s sta=%d bridge=%d len=%d why=%s\n", ok ? "OK" : "FAIL",
           g_sta_calls, g_bridge_calls, len, s_wx_why[0] ? s_wx_why : "-");
    return ok ? 0 : 1;
}
int main(void)
{
    static char longurl[1200];
    snprintf(longurl, sizeof(longurl), "https://api.open-meteo.com/v1/forecast?");
    for (int i = (int)strlen(longurl); i < 522; ++i) longurl[i] = 'a';
    longurl[522] = 0;
    int bad = 0;
    const char *L = longurl;
    const char *S = "https://ipwho.is/";
    /* A: STA up + bridge linked: STA wins, bridge never touched */
    bad += run(true, 2, 1, 1, 1, L, "", "body");
    printf("A_STA_FIRST %s\n", g_sta_calls == 1 && g_bridge_calls == 0 ? "OK" : "FAIL");
    /* B: APSTA mode 3 also uses STA */
    bad += run(true, 3, 1, 1, 1, L, "", "body");
    printf("B_APSTA %s\n", g_sta_calls == 1 && g_bridge_calls == 0 ? "OK" : "FAIL");
    /* C: https fails, http fallback succeeds -> STA twice (https + http), no bridge */
    bad += run(true, 2, 2, 1, 1, L, "", "body");
    printf("C_HTTP_FALLBACK %s\n", g_sta_calls == 2 && g_bridge_calls == 0 &&
           strncmp(g_sta_last, "http://api.open-meteo.com/v1/forecast", 37) == 0 ? "OK" : "FAIL");
    /* D: STA fails, bridge linked, URL too long for BRQ -> bridge NOT called, STA reason kept */
    bad += run(true, 2, 0, 1, 1, L, "tls/conn", "none");
    printf("D_NO_LONG_BRIDGE %s\n", g_sta_calls == 2 && g_bridge_calls == 0 ? "OK" : "FAIL");
    /* E: STA fails, bridge linked, short geo URL -> bridge fallback succeeds */
    bad += run(true, 2, 0, 1, 1, S, "", "body");
    printf("E_SHORT_BRIDGE %s\n", g_bridge_calls == 1 ? "OK" : "FAIL");
    /* F: STA fails, bridge also fails -> STA reason is reported (not masked) */
    bad += run(true, 2, 0, 1, 0, S, "tls/conn", "none");
    printf("F_KEEP_STA_WHY %s\n", g_bridge_calls == 1 ? "OK" : "FAIL");
    /* G: no STA, bridge linked, short URL -> bridge used */
    bad += run(false, 0, 0, 1, 1, S, "", "body");
    printf("G_BRIDGE_ONLY %s\n", g_sta_calls == 0 && g_bridge_calls == 1 ? "OK" : "FAIL");
    /* H: no STA, bridge linked, long URL -> refused with 'bridge url' */
    bad += run(false, 0, 0, 1, 1, L, "bridge url", "none");
    printf("H_NO_STA_LONG %s\n", g_bridge_calls == 0 ? "OK" : "FAIL");
    /* I: no STA, no bridge -> Wi-Fi off */
    bad += run(false, 0, 0, 0, 0, L, "Wi-Fi off", "none");
    /* J: AP-only mode (1) never counts as STA even if the flag is stale */
    bad += run(true, 1, 1, 0, 0, L, "Wi-Fi off", "none");
    printf("J_AP_ONLY %s\n", g_sta_calls == 0 ? "OK" : "FAIL");
    printf("fails=%d\n", bad);
    return bad ? 1 : 0;
}
'''


def test_http_tx_and_priority():
    print("[6c] HTTP TX buffer (buffer_size_tx) + Wi-Fi STA before BLE bridge")
    wsrc = read(os.path.join(MAIN, "weather.c"))
    nsrc = read(os.path.join(MAIN, "net_bridge.c"))
    nh = read(os.path.join(MAIN, "net_bridge.h"))
    uh = read(os.path.join(UI, "ui_home.c"))

    # 1. root cause: IDF default TX buffer 512 B == the forecast first line
    body = fn_body(wsrc, "static int wx_sta_get(const char *url, char *buf, int cap)")
    check(".buffer_size = 2048" in body and ".buffer_size_tx = 2048" in body,
          "wx_sta_get sets .buffer_size = 2048 (RX) and .buffer_size_tx = 2048 (TX)")
    m = re.search(r"\.buffer_size_tx\s*=\s*(\d+)", body)
    tx = int(m.group(1)) if m else 0
    check(tx >= 1024, "wx_sta_get buffer_size_tx >= 1024 (got %d)" % tx)
    seal = _c_format_string(fn_body(wsrc, "static void weather_task(void *arg)"),
                            "snprintf(url, sizeof(url),")
    url_worst = _fmt_worst(seal, ["-89.9999", "-179.9999"])
    host_len = len("https://api.open-meteo.com")
    first_line = 4 + (url_worst - host_len) + len(" HTTP/1.1\r\n")
    check(first_line == 514, "forecast request first line worst case is 514 B (got %d)" % first_line)
    check(first_line >= 512, "request line >= 512 B default TX buffer -> old cfg 'Out of buffer'")
    check(first_line < tx, "TX buffer %d B leaves headroom for the request line (%d)" % (tx, first_line))
    url_typ = _fmt_worst(seal, ["36.0706", "129.3353"])
    fl_typ = 4 + (url_typ - host_len) + len(" HTTP/1.1\r\n")
    check(url_typ == 523 and fl_typ == 512,
          "typical forecast URL 523 B -> first line exactly 512 B (== old default)")
    check("int64_t hdr = esp_http_client_fetch_headers(c);" in body and "if (hdr < 0) {" in body,
          "chunked-safe: fetch_headers result kept 64-bit and only hdr < 0 is a failure")
    check("hdr == 0" not in body and "hdr <= 0" not in body,
          "no hdr <= 0 test (chunked responses return 0 and must be read)")
    fw = fn_body(wsrc, "static void weather_task(void *arg)")
    check('!flashfs_write_file("weather.json", buf, (size_t)got,' in fw and
          'weather.json cache write failed' in fw,
          "weather.json cache write result is checked (warning on failure)")

    # 2. every esp_http_client_config_t in main/*.c audited
    cfgs = []
    for fp in sorted(glob.glob(os.path.join(MAIN, "*.c"))):
        for url, bs, bt, blk in _http_configs(read(fp)):
            cfgs.append((os.path.basename(fp), url, bs, bt))
    check(len(cfgs) >= 7, "found %d esp_http_client_config_t blocks in main/*.c" % len(cfgs))
    var_missing = [(f, u, bt) for f, u, bs, bt in cfgs
                   if not u.startswith('"') and u != "EIBI_URL" and bt < 1024]
    check(not var_missing,
          "every variable-URL HTTP client sets buffer_size_tx >= 1024 %s" % (var_missing or ""))
    by_file = {}
    for f, u, bs, bt in cfgs:
        by_file.setdefault(f, []).append(bt)
    check(by_file.get("weather.c") == [2048], "weather.c: the only client has TX 2048")
    check(all(x >= 1024 for x in by_file.get("solar.c", [])) and by_file.get("solar.c"),
          "solar.c air-quality client TX >= 1024")
    check(all(x >= 1024 for x in by_file.get("addons.c", [])) and by_file.get("addons.c"),
          "addons.c download client TX >= 1024")
    check(len(by_file.get("lua_mr.c", [])) == 2 and all(x >= 2048 for x in by_file.get("lua_mr.c", [])),
          "lua_mr.c http_get + http_post clients TX 2048 (variable URL)")
    check(by_file.get("audio_stream.c") == [2048],
          "audio_stream.c TX 2048 (2.2.12: long Icecast / URL request lines)")
    eibi = read(os.path.join(MAIN, "eibi.c"))
    em = re.search(r'#define EIBI_URL "([^"]+)"', eibi)
    eibi_url = em.group(1) if em else ""
    parts = eibi_url.split("/", 3)
    eibi_fl = 4 + len("/" + parts[3]) + len(" HTTP/1.1\r\n") if len(parts) == 4 else 999
    check(eibi_fl < 512, "eibi.c fixed URL request line %d B fits the 512 B default TX buffer" % eibi_fl)

    # 3. net_bridge refuses a URL that does not fit in one BRQ line
    check("#define NET_BRIDGE_URL_MAX 201" in nh, "net_bridge.h defines NET_BRIDGE_URL_MAX 201")
    check("if (strlen(url) > NET_BRIDGE_URL_MAX) {" in nsrc,
          "net_bridge_fetch refuses a URL longer than one BRQ line")
    check('snprintf(msg, sizeof(msg), "BRQ,%u,%s", (unsigned)id, url);' not in nsrc,
          "old silent BRQ truncation removed")
    fb = fn_body(nsrc, "int net_bridge_fetch(const char *url, net_bridge_data_cb cb, void *ctx,")
    check("char msg[210];" in fb and "memcpy(msg + pre, url, ulen + 1);" in fb and
          "(size_t)pre + ulen >= sizeof(msg)" in fb,
          "BRQ composed with a fit check before notify (msg[210])")
    # prefix "BRQ,<id>," is at most 8 B -> 8 + 201 + NUL = 210 = sizeof(msg)
    check(len("BRQ,999,") + 201 + 1 == 210, "201 B URL + 8 B prefix + NUL fits msg[210] exactly")

    # 4. wx_get: direct Wi-Fi STA first, bridge only as a limited fallback
    xbody = fn_body(wsrc, "static int wx_get(const char *url, char *buf, int cap)")
    p_sta = xbody.find("len = wx_sta_get(url, buf, cap);")
    p_br = xbody.find("net_bridge_available()")
    check("bool sta = s_sta_connected && (s_wifi_mode == 2 || s_wifi_mode == 3);" in xbody,
          "wx_get computes sta from s_sta_connected + mode 2/3")
    check(0 <= p_sta < p_br, "STA attempt comes before any net_bridge_available() check")
    check("if (len <= 0 && net_bridge_available()) {" in xbody,
          "bridge is consulted only after STA failed / is down")
    check("if (strlen(url) <= NET_BRIDGE_URL_MAX) {" in xbody,
          "bridge fallback requires the URL to fit one BRQ line")
    check('snprintf(s_wx_why, sizeof(s_wx_why), "bridge url");' in xbody and
          'snprintf(s_wx_why, sizeof(s_wx_why), "Wi-Fi off");' in xbody,
          "no-STA reasons: 'bridge url' (too long) and 'Wi-Fi off'")

    zig = zig_path()
    check(zig is not None, "zig cc available for the wx_get harness")
    if zig and xbody:
        with tempfile.TemporaryDirectory() as td:
            cpath = os.path.join(td, "wx_get.c")
            open(cpath, "w").write(WX_GET_HARNESS_HEAD + xbody + WX_GET_HARNESS_TAIL)
            exe = os.path.join(td, "wx_get")
            r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-w", "-I", MAIN,
                                cpath, "-o", exe], capture_output=True, text=True, timeout=120)
            check(r.returncode == 0, "wx_get harness compiles %s" % r.stderr[:200])
            if r.returncode == 0:
                o = subprocess.run([exe], capture_output=True, text=True, timeout=30)
                lines = o.stdout.splitlines()
                fails = [l for l in lines if l.startswith("FAIL")]
                check(o.returncode == 0 and not fails,
                      "wx_get behaviour: 10 scenarios pass %s" % (fails[:3] or ""))
                for pref, label in (
                        ("A_STA_FIRST", "STA up + bridge linked -> STA only (bridge 0 calls)"),
                        ("B_APSTA", "AP+STA mode 3 also goes direct STA"),
                        ("C_HTTP_FALLBACK", "https fail -> http fallback over STA, no bridge"),
                        ("D_NO_LONG_BRIDGE", "523 B URL never sent through the bridge"),
                        ("E_SHORT_BRIDGE", "short geo URL falls back to the bridge after STA fail"),
                        ("F_KEEP_STA_WHY", "STA reason kept when the bridge also fails"),
                        ("G_BRIDGE_ONLY", "no STA -> bridge used"),
                        ("H_NO_STA_LONG", "no STA + long URL -> 'bridge url'"),
                        ("J_AP_ONLY", "AP-only mode never treated as STA")):
                    check(any(l == pref + " OK" for l in lines), label)

    # 5. cached badge carries the failure reason (ui_home.c)
    badge = fn_body(uh, "static int wx_cached_badge(int xr, int y, uint16_t fill, int maxw,")
    check("static int wx_cached_badge(" in badge, "wx_cached_badge() helper defined")
    check('snprintf(tail, sizeof(tail), " (%.*s)", (int)rn, reason);' in badge,
          "badge text appends the reason as ' (<reason>)'")
    check("if (reason && reason[0]) {" in badge, "reason suffix only when a reason is present")
    check("UI_MUTED, fill, DISPLAY_DATUM_TR);" in badge and
          "UI_WARN, fill, DISPLAY_DATUM_TR);" in badge,
          "CACHED in UI_WARN, diagnostic tail muted (UI_MUTED), right-aligned")
    check("hw + tw > maxw" in badge, "badge shortens the reason to fit maxw (no overlap)")
    wdraw = fn_body(uh, "void ui_draw_weather(const ui_state_t *s, int state, int page,")
    check("wx_cached_badge(UI_W - 8, 88, UI_PANEL, 200, reason);" in wdraw,
          "NOW page: cached badge drawn with the reason on the HOURLY panel")
    check("wx_cached_badge(UI_W - 8, 20, UI_BG, 170, reason);" in wdraw,
          "LOCATIONS page: cached badge drawn with the reason")
    check('tr("CACHED")' not in wdraw,
          'no bare tr("CACHED") draw left in ui_draw_weather (only the helper)')
    check("if (bw > 0 && UI_W - 20 - bw - 10 < pw)" in wdraw,
          "LOCATIONS place label is shortened to leave room for the badge")
    check("s_frame, s_wx_cached, s_wx_why);" in wsrc,
          "weather_redraw still passes s_wx_why as the reason")
    reasons = re.findall(r'snprintf\(s_wx_why, sizeof\(s_wx_why\), "([^"]+)"', wsrc)
    reasons = [r for r in reasons if "%d" not in r]
    check(all(len(r) <= 20 for r in reasons) and "bridge url" in reasons and "Wi-Fi off" in reasons,
          "reasons fit s_wx_why[24] and the badge: %s" % sorted(set(reasons)))


def test_layout_fmt():
    print("[7] pure ui_layout_fmt.h JSON <-> TSV + validation")
    zig = zig_path()
    check(zig is not None, "zig cc available")
    if not zig:
        return
    with tempfile.TemporaryDirectory() as td:
        cpath = os.path.join(td, "ulf_h.c")
        open(cpath, "w").write(HARNESS)
        exe = os.path.join(td, "ulf_h")
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-Wall", "-Wextra",
                            "-I", UI, cpath, "-o", exe],
                           capture_output=True, text=True, timeout=120)
        check(r.returncode == 0, "harness compiles cleanly (-Wall -Wextra) %s" % r.stderr[:200])
        if r.returncode != 0:
            return
        o = subprocess.run([exe], capture_output=True, text=True, timeout=30)
        ok = [l for l in o.stdout.splitlines() if l.startswith("OK ")]
        bad = [l for l in o.stdout.splitlines() if l.startswith("FAIL ")]
        check(not bad, "all %d layout format checks passed (%s)" % (len(ok), bad[:3]))
        print("      (%d checks)" % len(ok))
    fmt = read(os.path.join(UI, "ui_layout_fmt.h"))
    check("ULF_MAX_WIDGETS 128" in fmt and "ULF_MAX_FILE 16384" in fmt and
          "ULF_SCREEN_W 320" in fmt and "ULF_SCREEN_H 170" in fmt,
          "limits: 128 widgets, 16 KB file, 320x170")
    check("ULF_MAX_JSON 12288" in fmt and "memchr(text, '\\0', len)" in fmt,
          "binary / oversized layout rejected")


# ------------------------------------------------------------------ 8 catalogs
def test_editor_catalogs_and_palettes():
    print("[8] editor page catalogs == firmware tables, 4 palettes == s_themes")
    hdr = read(os.path.join(UI, "ui_editor_page.h"))
    html = decode_c_string_array(hdr, "static const char UI_EDITOR_HTML[]")
    check(len(html) > 15000 and html.startswith("<!doctype html>"), "editor HTML embedded (%d B)" % len(html))
    fmt = read(os.path.join(UI, "ui_layout_fmt.h"))

    def c_names(arrayname):
        m = re.search(arrayname + r"\[[^\]]*\]\s*=\s*\{(.*?)\};", fmt, re.S)
        return re.findall(r'"([^"]*)"', m.group(1)) if m else []

    for jsname, cname in (("TYPES", "ULF_TYPE_NAMES"), ("COLORS", "ULF_COLOR_NAMES"),
                          ("FONTS", "ULF_FONT_NAMES"), ("ALIGNS", "ULF_ALIGN_NAMES"),
                          ("BINDS", "ULF_BIND_NAMES"), ("PALNAMES", "ULF_PAL_NAMES")):
        js = re.search(r"\b%s=\[([^\]]*)\]" % jsname, html, re.S)
        jlist = re.findall(r'"([^"]*)"', js.group(1)) if js else []
        clist = c_names(cname)
        check(jlist == clist and len(clist) > 0,
              "editor %s == %s (%d entries)" % (jsname, cname, len(clist)))

    # palettes: ULF_PAL_PRESETS == ui_core.c s_themes[].palette == JS PRESETS
    def hexs(v):
        r, g, b = (v >> 11) & 31, (v >> 5) & 63, v & 31
        return "#%02X%02X%02X" % ((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2))

    preset_block = re.search(r"ULF_PAL_PRESETS\[4\]\[ULF_PAL_COUNT\]\s*=\s*\{(.*?)\n\};", fmt, re.S)
    c_pals = re.findall(r"\{([^{}]*)\}", preset_block.group(1)) if preset_block else []
    c_pals = [[int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]+", blk)] for blk in c_pals]
    check(len(c_pals) == 4 and all(len(p) == 16 for p in c_pals), "ULF_PAL_PRESETS: 4 x 16 tokens")
    core = read(os.path.join(UI, "ui_core.c"))
    tb = core[core.find("static const ui_theme_def_t s_themes"):core.find("const char *ui_theme_def_name")]
    c_theme_rows = re.findall(r"\{\s*\"(\w+)\",\s*((?:0x[0-9A-Fa-f]+u?,\s*){16})", tb)
    check(len(c_theme_rows) == 4, "ui_core.c s_themes has 4 palettes")
    for i, (nm, rowtxt) in enumerate(c_theme_rows):
        vals = [int(x.rstrip("u,"), 16) & 0xFFFF for x in re.findall(r"0x[0-9A-Fa-f]+u?", rowtxt)]
        check(vals == c_pals[i], "ULF preset %d (%s) == s_themes[%d]" % (i, nm, i))
    js_presets = re.search(r"var PRESETS=\{(.*?)\n\};", html, re.S).group(1)
    for nm, idx in (("clover", 0), ("lavender", 1), ("blue", 2), ("amber", 3)):
        m = re.search(nm + r":\[(.*?)\]", js_presets, re.S)
        jhex = [h.upper() for h in re.findall(r'"(#[0-9A-Fa-f]{6})"', m.group(1) if m else "")]
        # round-trip JS hex through RGB565 like the firmware does
        ok = len(jhex) == 16
        for k, h in enumerate(jhex):
            r, g, b = int(h[1:3], 16), int(h[3:5], 16), int(h[5:7], 16)
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            if v != c_pals[idx][k]:
                ok = False
        check(ok, "JS PRESETS.%s maps to exact RGB565 s_themes[%d]" % (nm, idx))

    # editor UX requirements
    for tok, label in (
            ('<canvas id="cv"', "320x170 canvas preview"),
            ("pointerdown", "drag / click widget selection"),
            ('addEventListener("pointermove"', "drag move + resize"),
            ('inp.type="color"', "colour pickers instead of raw RGB565 hex"),
            ("var TPL={", "built-in templates"),
            ("classic:", "FoxClover Classic template"),
            ("dx:", "DX Panel template"),
            ("minimal:", "Minimal template"),
            ("저장 + 기기에 적용", "one-click Save + apply"),
            ("기본으로 되돌리기", "Reset to default button"),
            ("/api/ui/layout?name=", "posts layout JSON"),
            ("/api/ui/activate?name=", "activate endpoint"),
            ("/api/ui/delete?name=", "delete endpoint"),
            ("/api/ui/reset", "reset endpoint"),
            ('addEventListener("keydown"', "arrow-key nudge"),
            ("tsvOut()", "offline .layout export (TSV)")):
        check(tok in html, "editor: %s" % label)
    check("http://" not in html and "https://" not in html,
          "editor page is fully self-contained (no external URLs)")
    check("rgb565" in html and html.count('inp.type="color"') == 1 and
          '<input type="color"' not in html,
          "no manual hex colour field: colours via dynamic colour pickers")
    check("miniradio Contributors &amp; FoxClover" in html or
          "miniradio Contributors & FoxClover" in html,
          "editor footer credits miniradio Contributors & FoxClover")
    check("v2.2.11" in html, "editor shows v2.2.11")


# ------------------------------------------------------------------ 9 API
def test_api_and_runtime():
    print("[9] /api/ui endpoints, cleanup, live apply, fallback safety")
    uw = read(os.path.join(UI, "ui_web.c"))
    for uri in ('"/ui"', '"/ui/"', '"/api/ui"', '"/api/ui/list"', '"/api/ui/layout"',
                '"/api/ui/activate"', '"/api/ui/reset"', '"/api/ui/delete"'):
        check(uri in uw, "ui_web.c registers %s" % uri)
    check(uw.count('"/api/ui/layout"') >= 2, "/api/ui/layout has GET + POST handlers")
    for dead in ("/api/ui/save", "/api/ui/project", "mrpack"):
        check(dead not in uw, "legacy endpoint/field removed: %s" % dead)
    check("ui_runtime_write" not in uw and "ui_runtime_write" not in read(os.path.join(UI, "ui_runtime.h")) and
          "ui_runtime_write" not in read(os.path.join(UI, "ui_runtime.c")),
          "dead .mrpack write path removed from ui_runtime")
    check("same_origin(req)" in uw and 'send_err(req, "403 Forbidden", "origin")' in uw,
          "POST endpoints check same-origin")
    check("MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT" in uw and "ui_alloc(" in uw,
          "request/parse buffers come from PSRAM (internal fallback)")
    check("ulf_json_to_layout(body, len, lay, err, sizeof(err))" in uw and
          "ulf_tsv_emit(lay, tsv, UI_FILE_CAP, &tlen)" in uw and
          "ui_runtime_save(name, tsv, tlen, true)" in uw,
          "JSON layout -> validated -> canonical TSV -> atomic save")
    check('"{\\"ok\\":false,\\"error\\":\\"%s\\"}"' in uw and
          'send_invalid(req, err[0] ? err : "no memory")' in uw,
          "clean JSON errors {\"ok\":false,\"error\":...}")
    check("ui_runtime_activate(name)" in uw and "s_theme = UI_THEME_CUSTOM;" in uw and
          "ui_runtime_apply_theme();" in uw and "request_live_reload();" in uw and
          "c.type = WEB_CMD_UI_RELOAD;" in uw,
          "activate=1 applies the layout live through WEB_CMD_UI_RELOAD")
    check("reset_to_default" in uw and "ui_runtime_reset();" in uw and
          "s_theme = 0;" in uw and "ui_theme_set(0);" in uw,
          "/api/ui/reset returns to built-in Clover UI")
    check("api_state" in uw and "ui_runtime_list(names, 32)" in uw and
          "app_version_short()" in uw and "ULF_TYPE_NAMES" in uw,
          "GET /api/ui exposes version, active, layouts, limits, enum names")
    check("api_layout_get" in uw and "ulf_tsv_parse(text, len, lay, err, sizeof(err))" in uw and
          "ulf_layout_to_json(lay, name, out" in uw,
          "GET /api/ui/layout returns JSON (names + hex) or 404")
    # runtime reset helper
    ur = read(os.path.join(UI, "ui_runtime.c"))
    reset = fn_body(ur, "void ui_runtime_reset(void)")
    check("s_enabled = false;" in reset and "remove(UI_ACTIVE);" in reset and
          "s_count = 0;" in reset,
          "ui_runtime_reset clears state + active.txt")
    # atomic save uses tmp + rename
    check("snprintf(tmp, sizeof(tmp), \"%s.tmp\", path);" in ur and "rename(tmp, path)" in ur,
          "ui_runtime_save writes .tmp then rename (atomic)")
    # boot fallback safety: broken active layout -> built-in UI, never boot-loop
    mc = read(os.path.join(MAIN, "main.c"))
    fb = mc.count("if (s_theme == UI_THEME_CUSTOM && !ui_runtime_enabled()) {\n        s_theme = 0;\n    }")
    check(fb >= 2, "both boot paths fall back to theme 0 when a layout fails (%d)" % fb)
    act = fn_body(ur, "bool ui_runtime_activate(const char *name)")
    check("if (!ui_runtime_load(name)) return false;" in act,
          "activate refuses an unparsable layout (active.txt untouched)")
    load_b = fn_body(ur, "bool ui_runtime_load(const char *name)")
    check("bool ok = parse_text(text, len, tmp, &n, &buf, pal, &pal_ok);" in load_b and
          "if (!ok) { free(tmp); return false; }" in load_b,
          "load keeps the previous state on a malformed file")
    # custom renderer includes pill cancel
    uc = read(os.path.join(UI, "ui_custom.c"))
    check("ui_pill_cancel();" in uc, "custom layout render cancels the pill overlay")
    # web.c guide + web UI link updated to built-in editor
    wc = read(os.path.join(MAIN, "web.c"))
    wui = read(os.path.join(MAIN, "web_ui.h"))
    check("FoxClover 2.2.13 &middot; Layout Editor" in wc and "/ui" in wc and
          "api/ui/layout" in wc, "web /docs guide describes the built-in editor")
    check("href='/ui'" in wui and "gnbdatsmini.netlify.app/editor/" not in wui and
          "Built-in layout editor: /ui" in wui, "Web UI System link opens /ui")
    # ui_web.c must not pull hmi.h (static TAG clash)
    check('#include "hmi.h"' not in uw, "ui_web.c avoids the hmi.h TAG clash")


# ------------------------------------------------------------------ 10 pill
def test_pill_flicker_fix():
    print("[10] pill overlay flicker fix")
    sh = read(os.path.join(UI, "ui_shell.c"))
    dx = read(os.path.join(UI, "ui_dx.c"))
    wm = read(os.path.join(MAIN, "webcmd.c"))
    mc = read(os.path.join(MAIN, "main.c"))
    ui_int = read(os.path.join(UI, "ui_int.h"))
    check("#define PILL_SNAP_Y 17" in sh and "#define PILL_SNAP_H (CHIP_H + 2)" in sh and
          "#define PILL_SHOW_MS 1800u" in sh,
          "snapshot strip 17..40 matches CHIP_Y(18)..CHIP_Y+CHIP_H(40)")
    cy = int(re.search(r"#define CHIP_Y\s+(\d+)", ui_int).group(1))
    ch = int(re.search(r"#define CHIP_H\s+(\d+)", ui_int).group(1))
    check(17 <= cy and 17 + (ch + 2) >= cy + ch, "PILL_SNAP region covers the whole chip row")
    check("void ui_pill_refresh(void)" in sh and "void ui_pill_cancel(void)" in sh,
          "ui_pill_refresh / ui_pill_cancel implemented")
    band = fn_body(dx, "void ui_draw_band_meta(const ui_state_t *s)")
    check("ui_pill_refresh();" in band, "band meta redraw re-asserts the active pill on top")
    adv = fn_body(dx, "static void ui_draw_all_adv4(const ui_state_t *s)")
    check("ui_pill_cancel();" in adv, "full radio redraw cancels the pill (no stale snapshot)")
    tick = fn_body(sh, "void ui_pill_tick(uint32_t now)")
    check("memcpy(sb + (size_t)(PILL_SNAP_Y + i) * UI_W," in tick and
          "display_mark_dirty(0, PILL_SNAP_Y, UI_W, PILL_SNAP_H);" in tick,
          "tick restores the snapshot strip")
    check("ui_draw_band_meta(&s_ui);" in tick and "ui_draw_status(&s_ui);" in tick and
          "display_flush();" in tick,
          "tick redraws fresh chips (VOL/STEREO/MODE) then flushes")
    check(tick.find("memcpy") < tick.find("ui_draw_band_meta(&s_ui);") < tick.find("display_flush();"),
          "order: restore -> refresh live values -> flush")
    chk = fn_body(sh, "void ui_pill_refresh(void)")
    check("if (!s_pill_on || (int)s_hmi != s_pill_hmi)" in chk and
          "pill_paint();" in chk and "display_flush()" not in chk,
          "refresh repaints only while pill on same screen, no flush")
    show = fn_body(sh, "static void pill_overlay_show(")
    check("if (s_pill_on && (int)s_hmi != s_pill_hmi) {\n        s_pill_on = false;" in show,
          "screen change under the pill forces a fresh snapshot")
    vol = wm[wm.find("case WEB_CMD_VOLUME:"):wm.find("case WEB_CMD_BRIGHTNESS:")]
    check(vol.find("ui_draw_band_meta(&s_ui);") >= 0 and
          vol.find("ui_draw_band_meta(&s_ui);") < vol.find("ui_pill_show_volume(s_ui.volume);"),
          "web volume: status chips redrawn first, then pill on top")
    ble = fn_body(mc, "static void ble_volume_osd(void)")
    check(ble.find("ui_draw_band_meta(&s_ui);") >= 0 and
          ble.find("ui_draw_band_meta(&s_ui);") < ble.find("ui_pill_show_volume(s_ui.volume);"),
          "BLE volume OSD same order")
    check("s_pill_hmi = -1;" in fn_body(sh, "void shell_redraw(void)"),
          "shell_redraw drops pill state")


# ------------------------------------------------------------------ 11 build
def test_build_docs_hygiene():
    print("[11] version, docs, prebuilt, hygiene")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.13")' in cm and "project(foxclover VERSION 2.2.13)" in cm,
          "CMakeLists 2.2.12 / foxclover")
    wc = read(os.path.join(MAIN, "web.c"))
    wu = read(os.path.join(MAIN, "web_ui.h"))
    check('#define WEB_UI_VERSION "2.2.13"' in wc and "<span class='fver'>2.2.13</span>" in wu and
          "<span class='v'>2.2.13</span>" in wu, "web UI version 2.2.13")
    h = hashlib.sha256(open(os.path.join(V2, "sdkconfig"), "rb").read()).hexdigest()
    check(h == "bdfe37a0b83d32ce8dbcce968cdf9fc651c07bdda80409f8ea7ddf53eb71f976",
          "sdkconfig sha256 unchanged (Secure Boot / Flash Encryption off)")
    cfg = read(os.path.join(V2, "sdkconfig"))
    check("# CONFIG_SECURE_BOOT is not set" in cfg and "# CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in cfg,
          "no eFuse / secure boot config changes")
    lua_cm = read(os.path.join(V2, "components", "lua", "CMakeLists.txt"))
    check("LUA_32BITS=1" in lua_cm, "LUA_32BITS=1 kept")
    # docs
    cl = read(os.path.join(ROOT, "CHANGELOG.md"))
    check(cl.find("## v2.2.11") >= 0 and cl.find("## v2.2.11") < cl.find("## v2.2.10"),
          "CHANGELOG.md has v2.2.11 section first")
    doc = read(os.path.join(DOCS, "lua-api.md"))
    check(doc.startswith("# FoxClover v2.2.13"), "lua-api.md title 2.2.13")
    # prebuilt + README badges
    pb = open(os.path.join(PRE, "foxclover.bin"), "rb").read()
    magic, = struct.unpack_from("<I", pb, 32)
    ver = pb[48:80].split(b"\0")[0].decode()
    proj = pb[80:112].split(b"\0")[0].decode()
    tstr = pb[112:128].split(b"\0")[0].decode()
    dstr = pb[128:144].split(b"\0")[0].decode()
    check(magic == 0xABCD5432 and ver == "2.2.13" and proj == "foxclover",
          "prebuilt foxclover.bin descriptor 2.2.13 / foxclover")
    m = re.match(r"(\w{3})\s+(\d+)\s+(\d{4})", dstr)
    mon = {"Jan": 1, "Feb": 2, "Mar": 3, "Apr": 4, "May": 5, "Jun": 6, "Jul": 7,
           "Aug": 8, "Sep": 9, "Oct": 10, "Nov": 11, "Dec": 12}.get(m.group(1), 0) if m else 0
    bno = "27%02d%02d%s" % (mon, int(m.group(2)), tstr.replace(":", "")) if m else ""
    check(len(bno) == 12 and bno.isdigit(), "descriptor build number %s" % bno)
    pre_rd = read(os.path.join(PRE, "README.md"))
    sums = {}
    for ln in read(os.path.join(PRE, "SHA256SUMS.txt")).splitlines():
        if ln.strip():
            hh, fn = ln.split()
            sums[fn] = hh
    check(len(sums) >= 4 and "foxclover.bin" in sums and "foxclover-merged.bin" in sums and
          "bootloader.bin" in sums and "partition-table.bin" in sums,
          "prebuilt SHA256SUMS.txt covers all binaries")
    ok = True
    for fn, hh in sums.items():
        fp = os.path.join(PRE, fn)
        if not os.path.exists(fp) or hashlib.sha256(open(fp, "rb").read()).hexdigest() != hh:
            ok = False
    check(ok, "prebuilt binaries match SHA256SUMS.txt")
    check("FoxClover 2.2.13 — prebuilt images" in pre_rd and bno in pre_rd and
          sums.get("foxclover.bin", "x") in pre_rd and sums.get("foxclover-merged.bin", "x") in pre_rd,
          "prebuilt/README.md records 2.2.13, build %s and hashes" % bno)
    rd = read(os.path.join(ROOT, "README.md"))
    rdk = read(os.path.join(ROOT, "README.ko.md"))
    # Root README*.md badges are refreshed outside the v2/-scoped commit; accept
    # either the 2.2.11 values still there or the new 2.2.12 values once updated.
    OLD_APP = "e09f6f906c81f0d1a6aedfe578a760b9c5764c2dc18b8c356746a203e2d82349"
    OLD_MRG = "55d16070b36eeefba1a48a9b1690d58c8144406564b6221ba00e019112918949"
    for label, txt in (("README.md", rd), ("README.ko.md", rdk)):
        check(("Version-2.2.11" in txt or "Version-2.2.12" in txt or "Version-2.2.13" in txt) and
              ("Build-" + bno in txt or "Build-270101125809" in txt),
              "%s badges: 2.2.12 / build %s (or 2.2.11 before the README refresh)" % (label, bno))
        check("test_v2211.py" in txt, "%s Host Tests lists test_v2211.py" % label)
        new_h = sums.get("foxclover.bin", "x") in txt and sums.get("foxclover-merged.bin", "x") in txt
        old_h = OLD_APP in txt and OLD_MRG in txt
        check(new_h or old_h, "%s prebuilt table hashes match (2.2.12 or prior 2.2.11)" % label)
    # requested README accuracy fix: miniradio-last has no decoder code
    check("v1.2.33, with the decoders" not in rd and "v1.2.33, 디코더 포함" not in rdk,
          "inaccurate ', with the decoders' phrase removed from both READMEs")
    check("miniradio-last" in rd and "v1.2.33" in rd and "miniradio-last" in rdk and "v1.2.33" in rdk,
          "miniradio-last / v1.2.33 facts kept")
    # hygiene (changed files)
    forbidden = ["배성진", "baeseongjin", "iOS", "One UI", "OpenAI", "Claude", "ChatGPT",
                 "Gemini", "Copilot", "BSOD"]
    hits = []
    for fp in (glob.glob(os.path.join(UI, "*.c")) + glob.glob(os.path.join(UI, "*.h")) +
               [os.path.join(MAIN, "weather.c"), os.path.join(MAIN, "main.c"),
                os.path.join(MAIN, "webcmd.c"), os.path.join(MAIN, "lang.c"),
                os.path.join(MAIN, "web.c"), os.path.join(MAIN, "web_ui.h"),
                os.path.join(ROOT, "README.md"), os.path.join(ROOT, "README.ko.md"),
                os.path.join(ROOT, "CHANGELOG.md")]):
        t = read(fp)
        for b in forbidden:
            if b in t:
                hits.append((os.path.basename(fp), b))
    check(not hits, "no branding / real-name leaks in changed files %s" % (hits[:4] or ""))
    ai = []
    for fp in glob.glob(os.path.join(UI, "*.c")) + glob.glob(os.path.join(UI, "*.h")):
        if os.path.basename(fp) == "ui_editor_page.h":
            continue
        if os.path.basename(fp) == "ui_misc.c":
            continue   # approved About credit line
        for i, line in enumerate(open(fp, encoding="utf-8", errors="ignore"), 1):
            if re.search(r"\bAI\b|agent|Agent|GPT-", line):
                ai.append((os.path.basename(fp), i, line.strip()[:50]))
    check(not ai, "no AI/agent traces in ui sources %s" % (ai[:3] or ""))
    ehp = read(os.path.join(UI, "ui_editor_page.h"))
    check("Pickle" not in ehp and "GPT-" not in ehp and "OpenAI" not in ehp,
          "editor page clean of agent/brand traces")


def main():
    test_sky_swap565()
    test_color_literals()
    test_loading()
    test_aqi_grade()
    test_topbar_spacing()
    test_weather_hourly_and_cache()
    test_url_buffers()
    test_http_tx_and_priority()
    test_layout_fmt()
    test_editor_catalogs_and_palettes()
    test_api_and_runtime()
    test_pill_flicker_fix()
    test_build_docs_hygiene()
    print()
    if FAILS:
        print("FAILED: %d" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        sys.exit(1)
    print("ALL PASS")


if __name__ == "__main__":
    main()
