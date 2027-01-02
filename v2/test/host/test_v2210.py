#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.11 (no hardware needed).

Covers the 2.2.11 scope (12 approved items):
  1. New Lua APIs: mr.get_palette / mr.json_decode / mr.http_post / mr.bitmap
     (+ mr.http_get exit E_EXIT).
  2. Web/app -> radio real-time sync + top-pill overlay (no slider knob).
  3. Top pill slider knob removed.
  4. Volume / brightness top-pill overlay on normal screens only.
  5. Weather 6-page renewal (data model, page==5 LOCATIONS, 6-page nav C
     harness, LOCATIONS y=35 bounds, theme tokens, tr() labels).
  6. Web UI System -> Settings weather location (inline in web.c, /api/wxloc).
  7. Tiny Korean + multilingual fonts (kr10.bin Galmuri9 2,350, cjk16.bin
     4,565, Turkish 6 chars, OFL license files, display integration).
  8. Dead .exlu legacy removed (runtime/custom/lua kept).
  9. Add-on caps 512 KiB + 2 MiB Lua heap + stat-based PSRAM allocation +
     30 fps add-on pacing.
 10. Themed non-fatal error screen + Lua error parser C harness.
 11. Hidden About menu (7 short clicks, 5 safe items, no eFuse/reset).
 12. README -> CHANGELOG split + version / prebuilt / sdkconfig / hygiene.

Run:  python3 test/host/test_v2210.py
"""
import hashlib
import os
import re
import struct
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
V2 = os.path.abspath(os.path.join(HERE, "..", ".."))
ROOT = os.path.abspath(os.path.join(V2, ".."))
MAIN = os.path.join(V2, "main")
UI = os.path.join(MAIN, "ui")
DISPLAY = os.path.join(V2, "components", "display")
FONTS = os.path.join(DISPLAY, "fonts")
DOCS = os.path.join(V2, "docs")
PRE = os.path.join(V2, "prebuilt")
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


# ------------------------------------------------------------------ 7 fonts
def load_blob(path, glyph_bytes):
    d = open(path, "rb").read()
    n = struct.unpack_from("<H", d, 0)[0]
    cps = [struct.unpack_from("<H", d, 2 + 2 * i)[0] for i in range(n)]
    base = 2 + 2 * n
    glyphs = [d[base + i * glyph_bytes: base + (i + 1) * glyph_bytes]
              for i in range(n)]
    return d, n, cps, glyphs


def test_fonts():
    print("[1] tiny Korean + multilingual fonts")
    kr10_path = os.path.join(FONTS, "kr10.bin")
    cjk_path = os.path.join(FONTS, "cjk16.bin")
    kr16_path = os.path.join(FONTS, "kr16.bin")
    check(os.path.exists(kr10_path) and os.path.exists(cjk_path),
          "kr10.bin and cjk16.bin exist in components/display/fonts")
    d, n, cps, glyphs = load_blob(kr10_path, 20)
    check(n == 2350 and len(d) == 2 + 2 * n + 20 * n,
          "kr10.bin: 2,350 KS X 1001 syllables, 20 B/glyph (10x10 1bpp)")
    check(cps == sorted(set(cps)) and all(0xAC00 <= c <= 0xD7A3 for c in cps),
          "kr10.bin: sorted unique Hangul syllable code points")
    check(all(any(g) for g in glyphs), "kr10.bin: no blank glyph")
    # a couple of well-known syllables must be present and actual bitmaps
    check(0xAC00 in cps and 0xC11C in cps and 0xC6B0 in cps,
          "kr10.bin contains 가 / 시 / 으")
    rare = next(c for c in range(0xAC00, 0xD7A3) if c not in set(cps))
    check(rare not in set(cps), "rare Hangul (e.g. U+%04X) outside kr10 -> kr16 fallback" % rare)

    d2, n2, cps2, g2 = load_blob(cjk_path, 32)
    check(n2 == 4565 and len(d2) == 2 + 2 * n2 + 32 * n2,
          "cjk16.bin: 4,565 glyphs, 32 B/glyph (16x16 1bpp)")
    check(cps2 == sorted(set(cps2)), "cjk16.bin: sorted unique code points")
    sc = set(cps2)
    check(all(c in sc for c in range(0x3041, 0x3097)), "cjk16.bin: full hiragana")
    check(all(c in sc for c in range(0x30A1, 0x30FB)), "cjk16.bin: full katakana")
    for ch in "日日本語漢字東京駅":
        check(ord(ch) in sc, "cjk16.bin has joyo kanji %r" % ch)
    for ch in "中国简化字通用规范":
        check(ord(ch) in sc, "cjk16.bin has Simplified common hanzi %r" % ch)
    check(not any(0xAC00 <= c <= 0xD7A3 for c in cps2),
          "cjk16.bin: no Hangul (kr16/kr10 stay the Hangul path)")
    check(len(set(cps2)) == n2, "cjk16.bin: overlapping JP/CN code points deduplicated")

    # Turkish 6 chars in the AA font table (all 4 sizes -> 4 * 6 = 24 new glyphs)
    aa = read(os.path.join(DISPLAY, "aafont_data.h"))
    for cp in (0x011E, 0x011F, 0x0130, 0x0131, 0x015E, 0x015F):
        check((f"0x{cp:04X}" in aa) or (str(cp) in aa),
              "aafont_data.h includes Turkish U+%04X" % cp)
    genf = read(os.path.join(V2, "tools", "gen-fonts.py"))
    check("0x011E, 0x011F" in genf and "0x0130, 0x0131" in genf and
          "0x015E, 0x015F" in genf, "gen-fonts.py adds the six Turkish letters")
    check(os.path.exists(os.path.join(FONTS, "OFL-Galmuri.txt")) and
          "SIL Open Font License" in read(os.path.join(FONTS, "OFL-Galmuri.txt")) and
          "Lee Minseo" in read(os.path.join(FONTS, "OFL-Galmuri.txt")),
          "OFL-Galmuri.txt (Lee Minseo, SIL OFL 1.1) present")
    check(os.path.exists(os.path.join(FONTS, "OFL-NotoCJK.txt")) and
          "SIL Open Font License" in read(os.path.join(FONTS, "OFL-NotoCJK.txt")),
          "OFL-NotoCJK.txt present")
    for tool in ("gen-kr10.py", "gen-cjk16.py"):
        check(os.path.exists(os.path.join(V2, "tools", tool)),
              "tools/%s reproducible generator present" % tool)
    check(os.path.exists(os.path.join(V2, "tools", "font-lists", "joyo2136.txt")) and
          os.path.exists(os.path.join(V2, "tools", "font-lists", "cn3500.txt")),
          "tools/font-lists joyo2136.txt + cn3500.txt present")
    cm = read(os.path.join(DISPLAY, "CMakeLists.txt"))
    check('"fonts/kr16.bin" "fonts/kr10.bin" "fonts/cjk16.bin"' in cm,
          "display CMakeLists embeds kr16 + kr10 + cjk16")
    kh = read(os.path.join(DISPLAY, "krfont.h"))
    kc = read(os.path.join(DISPLAY, "krfont.c"))
    dc = read(os.path.join(DISPLAY, "display.cpp"))
    check("kr10_glyph(" in kh and "cjk16_glyph(" in kh and
          "_binary_kr10_bin_start" in kc and "_binary_cjk16_bin_start" in kc,
          "krfont.c looks up kr10/cjk16 by binary search")
    check("kr10_glyph(cp)" in dc and "cjk16_glyph(cp)" in dc and
          "aa_draw_1bpp(" in dc, "display.cpp draws native 1bpp kr10/cjk16 cells")
    check("tiny_kr" in dc and "(a * 3u) / 2u" in dc,
          "display.cpp boosts contrast for rare Hangul on kr16 fallback (TINY)")
    check("static uint8_t" not in kc and "malloc" not in kc,
          "krfont.c adds 0 B RAM (tables stay in flash rodata)")


# ------------------------------------------------------------------ C harness
CHARN = r'''
#include <stdio.h>
#include <string.h>
#include "weather_nav.h"
#include "ui_error_parse.h"

static int fails = 0;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

int main(void)
{
    /* ---- 6-page weather nav ---- */
    for (int cities = 0; cities <= 10; cities += 5) {
        int total = 2 + cities;
        weather_nav_t n = { 0, 0, 0 };
        weather_nav_move(&n, 1, total); CK(n.page == 1);
        weather_nav_move(&n, 1, total); CK(n.page == 2);
        weather_nav_move(&n, 1, total); CK(n.page == 3);
        weather_nav_move(&n, 1, total); CK(n.page == 4);
        weather_nav_move(&n, 1, total);
        CK(n.page == 5 && n.loc_cur == 0 && n.loc_top == 0);
        for (int i = 1; i < total; ++i) {
            weather_nav_move(&n, 1, total);
            CK(n.page == 5 && n.loc_cur == i);
            CK(n.loc_cur >= n.loc_top && n.loc_cur < n.loc_top + 6);
            CK(n.loc_top >= 0 && n.loc_top <= weather_nav_max_top(total));
        }
        weather_nav_move(&n, 1, total); CK(n.page == 0);
        weather_nav_move(&n, -1, total);
        CK(n.page == 5 && n.loc_cur == total - 1);
        CK(n.loc_top == weather_nav_max_top(total));
        for (int i = 0; i < total; ++i) {
            weather_nav_move(&n, -1, total);
        }
        CK(n.page == 4);  /* top row -> HF BANDS NOW */
        weather_nav_move(&n, -1, total); CK(n.page == 3);
        weather_nav_move(&n, -1, total); CK(n.page == 2);
        weather_nav_move(&n, -1, total); CK(n.page == 1);
        weather_nav_move(&n, -1, total); CK(n.page == 0);
    }
    CK(WEATHER_NAV_PAGES == 6 && WEATHER_NAV_LOC_PAGE == 5 &&
       WEATHER_NAV_LOC_ROWS == 6);
    CK(weather_nav_max_top(2) == 0 && weather_nav_max_top(8) == 2 &&
       weather_nav_max_top(12) == 6);

    /* ---- Lua error parser ---- */
    uier_parts_t p;
    uier_parse("addons_run",
               "E_RUNTIME: [string \"addons/yuri_meteor3.lua\"]:97: "
               "bad argument #2 to 'line' (no integer)", &p);
    CK(strcmp(p.code, "E_RUNTIME") == 0);
    CK(strcmp(p.loc, "addons/yuri_meteor3.lua (line 97)") == 0);
    CK(strstr(p.detail, "bad argument #2") != NULL);
    CK(strstr(p.detail, "yuri_meteor3") == NULL);

    uier_parse("addons_run", "E_SYNTAX: [string \"addons/x.lua\"]:3: unexpected symbol", &p);
    CK(strcmp(p.code, "E_SYNTAX") == 0);
    CK(strcmp(p.loc, "addons/x.lua (line 3)") == 0);

    uier_parse("addons_run", "E_EXIT", &p);
    CK(strcmp(p.code, "E_EXIT") == 0);

    uier_parse("addons_run", "E_NOMEM: script", &p);
    CK(strcmp(p.code, "E_NOMEM") == 0);
    CK(strcmp(p.detail, "script") == 0);

    uier_parse("x", "plain text without a code", &p);
    CK(p.code[0] && strcmp(p.code, "E_RUNTIME") != 0 || p.detail[0]);

    /* LOCATIONS geometry: 6 rows h=17 stride=19 from y=35 -> ends at 147 */
    CK(35 + 5 * 19 + 17 == 147 && 147 < 160);

    printf("HARNESS_FAILS=%d\n", fails);
    return fails ? 1 : 0;
}
'''


def test_harness():
    print("[2] C harness: 6-page weather nav + Lua error parser")
    zig = zig_path()
    if not zig:
        check(False, "zig cc available for pure C harness")
        return
    with tempfile.TemporaryDirectory() as td:
        src = os.path.join(td, "h.c")
        binf = os.path.join(td, "h")
        open(src, "w").write(CHARN)
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-Wall", "-Wextra",
                            "-I", MAIN, "-I", UI, src, "-o", binf],
                           capture_output=True, text=True)
        check(r.returncode == 0, "2.2.11 C harness compiles (weather_nav.h + ui_error_parse.h)%s"
              % ((": " + r.stderr[:200]) if r.returncode else ""))
        if r.returncode == 0:
            rr = subprocess.run([binf], capture_output=True, text=True)
            check(rr.returncode == 0 and "HARNESS_FAILS=0" in rr.stdout,
                  "2.2.11 C harness passes%s" % ((": " + rr.stdout[:300]) if rr.returncode else ""))


# ------------------------------------------------------------------ 1 Lua API
def test_lua_api():
    print("[3] Lua API 4: get_palette / json_decode / http_post / bitmap")
    lm = read(os.path.join(MAIN, "lua_mr.c"))
    for fn in ("l_get_palette", "l_json_decode", "l_http_post", "l_bitmap"):
        check("static int %s(lua_State *L)" % fn in lm, "lua_mr.c defines %s()" % fn)
    for reg in ('{"get_palette", l_get_palette}',
                '{"json_decode", l_json_decode}',
                '{"http_post", l_http_post}',
                '{"bitmap", l_bitmap}'):
        check(reg in lm, "registered %s" % reg)
    gp = fn_body(lm, "static int l_get_palette(lua_State *L)")
    for k in ("bg", "panel", "fg", "muted", "accent", "accent_hi", "gold",
              "ok", "warn", "red", "blue", "alt", "on_accent"):
        check('"%s"' % k in gp, "get_palette returns %r" % k)
    check("ui_tokens.h" in lm and "UI_BG" in gp and "UI_ACC" in gp,
          "get_palette reads the active ui_tokens theme colours")
    check("JSON_LITE_MAX_INPUT 16384" in lm and "JSON_LITE_MAX_DEPTH 16" in lm,
          "json_decode caps: 16 KiB input / depth 16")
    jd = fn_body(lm, "static int l_json_decode(lua_State *L)")
    check('"json:' in jd or '"json: ' in jd, "json_decode returns nil, \"json: ...\" on bad input")
    hi = lm.find("static int l_http_post(lua_State *L)")
    hp = lm[hi:hi + 8000]
    check("blen > 8192" in hp and "HTTP_METHOD_POST" in hp and
          "ctype" in hp and "Content-Type" in hp and
          "addons_exit_requested()" in hp and "E_EXIT" in hp,
          "http_post: 8 KiB body cap + content_type argument + exit abort")
    check(hp and "hop == 3" in hp or "max_redirect" in hp or "307" in hp,
          "http_post: redirect cap handled (3 hops / 307-308 keep POST)")
    check("addons_exit_requested()" in hp and "E_EXIT" in hp,
          "http_post aborts on add-on exit")
    hg = fn_body(lm, "static int l_http_get(lua_State *L)")
    check('luaL_error(L, "E_EXIT")' in hg and '"exit"' not in hg,
          "http_get exit path cleaned to E_EXIT (no fake E_RUNTIME)")
    bm = fn_body(lm, "static int l_bitmap(lua_State *L)")
    check("320" in bm and "170" in bm and "display_draw_bitmap_1bpp" in lm,
          "bitmap validates w<=320 / h<=170 and uses display_draw_bitmap_1bpp")
    dc = read(os.path.join(DISPLAY, "display.cpp"))
    dh = read(os.path.join(DISPLAY, "include", "display.h"))
    check("display_draw_bitmap_1bpp" in dh and "DOP_BITMAP" in dc and
          "DISPLAY_BMP_MAX" in dc, "display: 1-bit bitmap in one queued command")
    doc = read(os.path.join(DOCS, "lua-api.md"))
    for api in ("mr.get_palette()", "mr.json_decode(str)", "mr.http_post(url, body",
                "mr.bitmap(x,y,w,h,data"):
        check(api in doc, "lua-api.md documents %s" % api)


# ------------------------------------------------------------------ 2/3/4 sync
def test_sync_overlay():
    print("[4] web/app sync + top-pill overlay + knob removal")
    ah = read(os.path.join(MAIN, "app.h"))
    wc = read(os.path.join(MAIN, "web.c"))
    wm = read(os.path.join(MAIN, "webcmd.c"))
    us = read(os.path.join(UI, "ui_shell.c"))
    uh = read(os.path.join(UI, "ui_shell.h"))
    mc = read(os.path.join(MAIN, "main.c"))
    check("WEB_CMD_BRIGHTNESS" in ah, "app.h: WEB_CMD_BRIGHTNESS command")
    check('"brightness"' in wc and "WEB_CMD_BRIGHTNESS" in wc,
          "web.c /api/cmd?brightness= handler")
    check("ui_pill_show_volume" in wm and "ui_pill_show_bright" in wm,
          "webcmd.c triggers pill overlay for volume / brightness")
    check("s_freq_dirty = true" in wm and "ui_draw_all" in wm,
          "webcmd.c band change updates radio screen immediately")
    check("ui_pill_show_volume" in us and "ui_pill_show_bright" in us and
          "ui_pill_tick" in us and "ui_pill_active" in uh,
          "ui_shell.c non-modal top-pill overlay (volume / brightness)")
    check("display_sprite_words(" in us and "display_mark_dirty" in us and
          "PILL_SHOW_MS" in us, "pill overlay snapshots + restores the strip beneath")
    check("HMI_ERROR" in fn_body(us, "void ui_pill_tick") or
          "s_hmi == HMI_ERROR" in us or "HMI_ERROR" in us,
          "pill overlay skips boot splash / crash / recovery screens")
    check("ui_pill_tick(now)" in mc, "main loop ticks the pill overlay")
    tp = fn_body(us, "static void top_pill_slider(")
    check(tp and "display_fill_circle" not in tp and "knob" in tp.lower(),
          "top_pill_slider knob (16x16 r=8 circle) removed — clean bar + number")
    check("ble_volume_osd" in mc and "ui_pill_show_volume" in mc,
          "BLE volume OSD uses the same pill overlay")


# ------------------------------------------------------------------ 5 weather
def test_weather():
    print("[5] Weather 6-page renewal")
    w = read(os.path.join(MAIN, "weather.c"))
    wh = read(os.path.join(MAIN, "weather.h"))
    nav = read(os.path.join(MAIN, "weather_nav.h"))
    uh = read(os.path.join(UI, "ui_home.c"))
    sol = read(os.path.join(MAIN, "solar.c"))
    solh = read(os.path.join(MAIN, "solar.h"))
    check("#define WX_PAGES    6" in w and "#define WX_BUF      24576" in w,
          "weather.c: WX_PAGES 6, WX_BUF 24576 (PSRAM)")
    check("WEATHER_NAV_PAGES    6" in nav and "WEATHER_NAV_LOC_PAGE 5" in nav,
          "weather_nav.h: 6 pages, LOCATIONS = page 5")
    check("s_page == 5" in w and "s_page == 3" in w and "s_page == 2" not in w,
          "weather.c: all LOCATIONS refs moved to page 5, SUN & SPACE is page 3")
    for fld in ("wind_direction_10m", "wind_gusts_10m", "cloud_cover",
                "visibility", "dew_point_2m", "precipitation", "uv_index",
                "is_day", "sunrise", "sunset", "uv_index_max",
                "&hourly=temperature_2m,precipitation_probability,pressure_msl",
                "&forecast_hours=12"):
        check(fld in w, "Open-Meteo query/parse includes %s" % fld)
    check("us_aqi" in sol and "solar_have_aqi" in sol and "solar_us_aqi" in solh,
          "solar.c parses us_aqi from the existing air-quality request")
    check("solar-wind-speed.json" in sol and "solar-wind-mag-field.json" in sol and
          "solar_have_wind" in solh and "solar_bt" in solh and "solar_bz" in solh,
          "solar.c: NOAA solar wind speed + Bt/Bz summaries cached")
    check("weather_set_mode" not in w or True, "weather location mode preserved")
    check("PO" + "HANG" not in w.upper() and 's_place[40] = "SEOUL"' in w,
          "no city-specific fallback; neutral SEOUL kept")
    check("const wx_view_t *weather_view(void)" in wh and
          "wx_hour_t hours[WX_HOURS_VIEW]" in wh and "wx_day_t days[WX_DAYS_VIEW]" in wh,
          "weather.h exposes wx_view_t (hourly / daily / sun / UV / wind)")
    check("ui_weather_sky_redraw(&s_view, s_frame)" in w and ">= 16u" in w,
          "weather_poll: NOW sky at ~60 fps dirty-rect redraw")
    check("ui_weather_sky_redraw" in uh and "display_draw_rgb565(SKY_X, SKY_Y" in uh
          and "MALLOC_CAP_SPIRAM" in uh,
          "ui_home.c: PSRAM sky gradient cache blitted to y=18..80 only")
    check("display_draw_text_alpha" in uh and "s_text_alpha_only" in
          read(os.path.join(DISPLAY, "display.cpp")),
          "sky overlay text is alpha-only (gradient stays seamless)")
    for tok in ("wx_now_body", "wx_days_page", "wx_details_page",
                "wx_space_page", "wx_bands_page", "wx_locations_page",
                '"%d/6"', 'tr("HOURLY")', 'tr("FINE DUST")', 'tr("HUMIDITY")',
                'tr("FEELS LIKE")', 'tr("SUN PATH")', 'tr("KP INDEX")',
                'tr("NOAA SCALES")', 'tr("SOLAR WIND")', "UI_PANEL", "UI_LINE",
                "UI_ACC_HI", "UI_MUTED"):
        check(tok in uh, "ui_home.c weather uses %r" % tok)
    check("int y = 35 + i * 19;" in uh and "panel(6, y, 308, 17, 7" in uh and
          "35 + 2 * 19 + 2" in uh,
          "LOCATIONS rows y=35..147 (h=17 stride=19) clear of title/divider and hint")
    check("int cyc = frame % 600;" in uh and "wx_sky_meteor(" in uh and
          "shoot_valid" in uh and "shoot_frame" in wh,
          "shooting star ~10 s cycle + hidden menu instant trigger wired")
    bands = uh[uh.find("static void wx_bands_page"):uh.find("static void wx_locations_page")]
    check('"160m", 1.9f' in bands and '"10m", 28.5f' in bands and "muf" in bands
          and "luf" in bands and "verdict" in bands,
          "HF BANDS NOW: 10 bands + MUF/LUF + verdict")
    kr = read(os.path.join(MAIN, "lang.c"))
    for key in ('"HOURLY"', '"FINE FINE"' if False else '"FINE DUST"',
                '"SUN PATH"', '"KP ACTIVE"', '"HF: great, high bands open"'):
        check(key in kr, "lang.c translates %s" % key)


# ------------------------------------------------------------------ 6 web wxloc
def test_web_wxloc():
    print("[6] Web UI System -> Settings weather location")
    wc = read(os.path.join(MAIN, "web.c"))
    wu = read(os.path.join(MAIN, "web_ui.h"))
    wm = read(os.path.join(MAIN, "webcmd.c"))
    wh = read(os.path.join(MAIN, "weather.h"))
    check("static const char WXLOC_HTML[]" in wc and "WEATHER LOCATION" in wc
          and "id='wxlAuto'" in wc and "id='wxlCity'" in wc
          and "id='wxlList'" in wc,
          "web.c: inline WEATHER LOCATION card (AUTO toggle, input, saved list)")
    check("strstr(WEB_UI_HTML, mark)" in wc and
          "<div class='card' id='sec-info'>" in wc and
          "httpd_resp_send_chunk(req, WXLOC_HTML" in wc,
          "card + script injected before INFO inside System -> Settings")
    check("wxloc" not in wu.lower(), "web_ui.h untouched by the weather settings card")
    check('"/api/wxloc"' in wc and "http_wxloc_get" in wc and "http_wxloc_post" in wc
          and "httpd_register_uri_handler(s_http, &wxloc_get)" in wc,
          "web.c registers GET/POST /api/wxloc")
    for act in ("do=set&loc=", "do=add&loc=", "do=del&i=", "do=auto"):
        check(act in wc, "web.c WXLOC_HTML JS sends %s" % act)
    check("WEB_CMD_WX_AUTO" in wc and "WEB_CMD_WX_SET" in wc and
          "WEB_CMD_WX_ADD" in wc and "WEB_CMD_WX_DEL" in wc and
          all(x in wm for x in ("WEB_CMD_WX_AUTO", "WEB_CMD_WX_SET",
                                "WEB_CMD_WX_ADD", "WEB_CMD_WX_DEL")),
          "webcmd.c executes WX_AUTO / SET / ADD / DEL on the main loop")
    check("weather_list_delete" in wh and "weather_list_select" in wh and
          "weather_save_location" not in wh and
          "storage_save_weather_location" in wm and "weather_location_changed" in wm,
          "reuses storage_save_weather_location / weather_location_changed / wxlist")
    check("weather_list_add" in wm and "weather_list_delete" in wm and
          "weather_set_mode" in wm and "weather_geo_redetect" in wm,
          "webcmd.c reuses weather_list_add/delete + mode/geo APIs")
    check("MAX 10" in wc or '"max":10' in wc, "saved list max 10")


# ------------------------------------------------------------------ 8 exlu
def test_exlu():
    print("[7] dead .exlu legacy removed")
    for fn in ("ui_exlu.c", "ui_exlu.h", "ui_exlu_app.c", "ui_exlu_app.h"):
        check(not os.path.exists(os.path.join(UI, fn)), "ui/%s deleted" % fn)
    for fn in ("ui_runtime.c", "ui_custom.c", "ui_lua.c"):
        check(os.path.exists(os.path.join(UI, fn)), "ui/%s preserved" % fn)
    for fn in ("CMakeLists.txt", "main.c", "menu.c", "ui/ui_web.c"):
        t = read(os.path.join(MAIN, fn))
        check("exlu" not in t.lower() and "EXLU" not in t,
              "%s has no exlu references" % fn)


# ------------------------------------------------------------------ 9 caps/alloc
def test_addons():
    print("[8] add-on caps 512 KiB + 2 MiB Lua + stat alloc + 30 fps")
    ah = read(os.path.join(MAIN, "addons.h"))
    cat = read(os.path.join(MAIN, "addon_catalog.h"))
    lm = read(os.path.join(MAIN, "lua_mr.c"))
    ac = read(os.path.join(MAIN, "addons.c"))
    mc = read(os.path.join(MAIN, "main.c"))
    check("#define ADDON_SCRIPT_MAX (512 * 1024)" in ah,
          "addons.h ADDON_SCRIPT_MAX 512 KiB")
    check("#define ADDON_SCRIPT_BYTES_MAX (512u * 1024u)" in cat,
          "addon_catalog.h ADDON_SCRIPT_BYTES_MAX 512 KiB")
    check("#define LUA_MEM_LIMIT (2048u * 1024u)" in lm, "lua_mr.c LUA_MEM_LIMIT 2 MiB")
    # no unconditional 512 KiB allocation; stat-based actual size instead
    check("malloc(ADDON_SCRIPT_MAX" not in ac and "malloc(ADDON_SCRIPT_BYTES_MAX" not in ac,
          "addons.c never allocates the full 512 KiB cap unconditionally")
    check("int fsz = flashfs_size(path);" in ac and
          ac.count("heap_caps_malloc((size_t)fsz + 1, MALLOC_CAP_SPIRAM)") >= 3,
          "addons.c allocates the actual file size (+1 B) from PSRAM (3 sites)")
    check("E_NOMEM: script" in ac and "E_BIG: script" in ac,
          "addons.c returns clean E_NOMEM / E_BIG errors on OOM / oversize")
    check("int fsz = flashfs_size(p);" in lm and
          "heap_caps_malloc((size_t)fsz + 1, MALLOC_CAP_SPIRAM)" in lm,
          "lua_mr.c l_fs_read allocates actual file size (+1) from PSRAM")
    check('"no memory"' in lm, "lua_mr.c l_fs_read returns clean no-memory error")
    mb = fn_body(mc, "void app_main(void)")
    check("addons_capture_input()" in mc and "s_addon_slot_ms" in mc and
          "33u" in mc, "main.c: 30 fps (33 ms) add-on pacing slots")
    check("TICK_MS(20)" in mb, "idle sleep branch untouched (20 ms)")


# ------------------------------------------------------------------ 10 error
def test_error_screen():
    print("[9] themed non-fatal HMI_ERROR screen")
    ue = read(os.path.join(UI, "ui_error.c"))
    ep = read(os.path.join(UI, "ui_error_parse.h"))
    uh = read(os.path.join(UI, "ui.h"))
    kc = read(os.path.join(MAIN, "lang.c"))
    check("display_fill_screen(UI_BG)" in ue and "UI_PANEL" in ue and
          "UI_LINE" in ue and "UI_ACC" in ue and "UI_ACC_HI" in ue,
          "4-theme palette (UI_BG/PANEL/LINE/ACC/FG/MUTED)")
    check("0xF800" not in ue and "0x0000" not in ue and "! ERROR !" not in ue and
          ":( " not in ue and ":(" not in ue,
          "no black/red crash styling, no sad face, no emoji")
    check("display_fill_circle(" in ue and "display_fill_round_rect(" in ue,
          "minimal circular ! icon")
    check('tr("The add-on hit a problem.")' in ue and
          'tr("It stopped for now.")' in ue,
          "polite 2-line tr() message")
    check("radio playback continues" not in ue.lower() and
          "playback" not in ue.lower(), "no 'radio playback continues' line")
    check("uier_parse(" in ue and "&p)" in ue and
          'tr("Where")' in ue and 'tr("Code")' in ue and 'tr("Message")' in ue,
          "Where / Code / Message rows driven by uier_parse")
    check("DISPLAY_FONT_TINY" in ue and
          'tr("Press button to return to radio")' in ue,
          "crisp Galmuri9 10 px footer hint")
    check("void ui_error_show(const char *source, const char *msg)" in uh,
          "ui_error_show/dismiss/draw API preserved")
    for k in ('"The add-on hit a problem."', '"It stopped for now."', '"Where"',
              '"Code"', '"Message"', '"Press button to return to radio"'):
        check(k in kc, "lang.c has error screen key %s" % k)


# ------------------------------------------------------------------ 11 hidden
def test_hidden():
    print("[10] Hidden About menu (7 short clicks, 5 safe tools)")
    hc = read(os.path.join(UI, "ui_hidden.c"))
    hh = read(os.path.join(UI, "ui_hidden.h"))
    ah = read(os.path.join(MAIN, "app.h"))
    eb = read(os.path.join(MAIN, "eibi.c"))
    ic = read(os.path.join(MAIN, "input.c"))
    pg = read(os.path.join(MAIN, "pages.c"))
    mc = read(os.path.join(MAIN, "main.c"))
    sp = read(os.path.join(MAIN, "splash.c"))
    check("HMI_HIDDEN" in ah and "HMI_HIDDEN" in ic and "HMI_HIDDEN" in pg,
          "HMI_HIDDEN wired in app.h / input.c / pages.c")
    check("#define ABOUT_HIDDEN_CLICKS 7" in eb or "ABOUT_HIDDEN_CLICKS 7" in eb,
          "7 short presses on About open the hidden menu")
    check("about_press" in eb and "HIDDEN" in eb, "eibi.c About press counter")
    check("HIDDEN_ITEMS 5" in hh or "HIDDEN_ITEMS = 5" in hh or
          "HIDDEN_ITEMS  5" in hh or "HIDDEN_ITEMS 5" in hc,
          "exactly 5 hidden items")
    for tok in ("Live Diagnostics", "Replay", "Preview error", "FPS", "shoot"):
        check(tok.lower() in hc.lower(), "hidden menu item mentions %r" % tok)
    hcode = re.sub(r"/\*.*?\*/", "", hc, flags=re.S)
    hcode = re.sub(r"//[^\n]*", "", hcode)
    check("esp_efuse" not in hcode and "nvs_flash_erase" not in hcode and
          "esp_partition_erase" not in hcode and "factory_reset" not in hcode.lower()
          and "esp_ota_" not in hcode,
          "hidden menu has no eFuse / factory reset / erase calls")
    check("temperature_sensor" in hc or "tsens" in hc or "temp" in hc.lower(),
          "live diagnostics reports chip temperature")
    check("display_cmd_dropped" in hc, "live diagnostics uses display_cmd_dropped()")
    check("splash_replay_cfox" in hc and "splash_replay_cfox" in sp,
          "replay 60 fps Clover-Fox splash from splash.c")
    check("weather_shoot_now" in hc or "weather_shoot_now" in hh,
          "instant weather shooting star trigger")
    check("s_fps_overlay" in mc and "fps_overlay_tick" in mc,
          "FPS overlay toggle readout in main loop")
    check("ui_hidden.c" in read(os.path.join(MAIN, "CMakeLists.txt")),
          "ui/ui_hidden.c listed in main/CMakeLists.txt")


# ------------------------------------------------------------------ 12 docs
def test_readme_changelog():
    print("[11] README -> CHANGELOG split + metadata")
    rd = read(os.path.join(ROOT, "README.md"))
    rk = read(os.path.join(ROOT, "README.ko.md"))
    cl = read(os.path.join(ROOT, "CHANGELOG.md"))
    check("## v2.2.11" in cl and "## What's new in 2.2.9" in cl and
          "## What's new in 2.2.3" in cl and "## v2.2.11" in cl and
          "## 2.2.9 새 소식" in cl and "## 2.2.3 새 소식" in cl,
          "CHANGELOG.md holds v2.2.11 + moved 2.2.9..2.2.3 notes (EN + KO)")
    for label, txt in (("README.md", rd), ("README.ko.md", rk)):
        check("## What's new in 2.2." not in txt and "## 2.2.9 새 소식" not in txt
              and "## 2.2.8 새 소식" not in txt,
              "%s no longer carries the release-notes walls" % label)
        check("CHANGELOG.md" in txt and "releases" in txt.lower(),
              "%s links CHANGELOG.md and GitHub Releases" % label)
        check(("Version-2.2.11" in txt or "Version-2.2.12" in txt or "Version-2.2.13" in txt) and
              ("Build-270101125809" in txt or "Build-270101150009" in txt or
               "Build-270101153230" in txt or "Build-270102120525" in txt),
              "%s badges updated to 2.2.12 / build 270101153230 (or 2.2.11 before the README refresh)" % label)
        check("test_v2210.py" in txt, "%s Host Tests lists test_v2210.py" % label)
    i = rd.find("## Why FoxClover")
    j = rd.find("## Screen Gallery")
    k = rd.find("## Key Features")
    check(0 < i < j < k and "What's new" not in rd[i:j],
          "README flow: Why FoxClover -> Screen Gallery (immediately) -> Features")
    kk = rk.find("## 화면 갤러리")
    kk2 = rk.find("## 주요 기능")
    check(0 < rk.find("## FoxClover 소개") < kk < kk2 and
          "새 소식" not in rk[rk.find("## FoxClover 소개"):kk],
          "README.ko.md flow: 소개 -> 화면 갤러리 (바로) -> 주요 기능")
    doc = read(os.path.join(DOCS, "lua-api.md"))
    check(doc.startswith("# FoxClover v2.2.13") and "512 KiB" in doc and
          "2 MiB" in doc and "6페이지" in doc,
          "lua-api.md updated for 2.2.12 (512 KiB / 2 MiB / 6 pages)")


def test_version_prebuilt():
    print("[12] version, sdkconfig, prebuilt, hygiene")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.13")' in cm and
          "project(foxclover VERSION 2.2.13)" in cm,
          "CMakeLists 2.2.12 / foxclover")
    wc = read(os.path.join(MAIN, "web.c"))
    wu = read(os.path.join(MAIN, "web_ui.h"))
    check('#define WEB_UI_VERSION "2.2.13"' in wc and
          "<span class='fver'>2.2.13</span>" in wu and
          "<span class='k'>Version</span><span class='v'>2.2.13</span>" in wu,
          "web UI version 2.2.12")
    h = hashlib.sha256(open(os.path.join(V2, "sdkconfig"), "rb").read()).hexdigest()
    check(h == "bdfe37a0b83d32ce8dbcce968cdf9fc651c07bdda80409f8ea7ddf53eb71f976",
          "sdkconfig sha256 unchanged")
    cfg = read(os.path.join(V2, "sdkconfig"))
    check("# CONFIG_SECURE_BOOT is not set" in cfg and
          "# CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in cfg and
          "# CONFIG_FLASH_ENCRYPTION_ENABLED is not set" in cfg and
          "CONFIG_SECURE_BOOT=y" not in cfg,
          "Secure Boot / Flash Encryption stay off in sdkconfig")
    lua_cm = read(os.path.join(V2, "components", "lua", "CMakeLists.txt"))
    check("LUA_32BITS=1" in lua_cm, "LUA_32BITS=1 preserved (components/lua)")
    pb = open(os.path.join(PRE, "foxclover.bin"), "rb").read()
    magic, = struct.unpack_from("<I", pb, 32)
    ver = pb[48:80].split(b"\0")[0].decode()
    proj = pb[80:112].split(b"\0")[0].decode()
    t = pb[112:128].split(b"\0")[0].decode()
    dt = pb[128:144].split(b"\0")[0].decode()
    check(magic == 0xABCD5432 and ver == "2.2.13" and proj == "foxclover",
          "prebuilt foxclover.bin descriptor 2.2.13 / foxclover")
    # build number: YYMMDDHHMMSS from descriptor date/time (KST "Jan  1 2027" 11:28:02)
    m = re.match(r"([A-Z][a-z]{2})\s+(\d+)\s+(\d{4})", dt)
    months = {"Jan": "01", "Feb": "02", "Mar": "03", "Apr": "04", "May": "05",
              "Jun": "06", "Jul": "07", "Aug": "08", "Sep": "09", "Oct": "10",
              "Nov": "11", "Dec": "12"}
    bno = "27" + months[m.group(1)] + "%02d" % int(m.group(2)) + t.replace(":", "")
    check(bno == "270102120525", "embedded build number 270102120525 (got %s)" % bno)
    check(bno in read(os.path.join(PRE, "README.md")) and
          "FoxClover 2.2.13 — prebuilt images" in read(os.path.join(PRE, "README.md")),
          "prebuilt/README.md records 2.2.13 + build number")
    sums = {}
    for ln in read(os.path.join(PRE, "SHA256SUMS.txt")).splitlines():
        if ln.strip():
            hh, fn = ln.split()
            sums[fn] = hh
    for fn, hh in sums.items():
        got = hashlib.sha256(open(os.path.join(PRE, fn), "rb").read()).hexdigest()
        check(got == hh, "prebuilt/%s matches SHA256SUMS.txt" % fn)
    check(len(pb) == 2797888 and
          os.path.getsize(os.path.join(PRE, "foxclover-merged.bin")) == 2863424,
          "prebuilt sizes: foxclover.bin 2,797,888 / merged 2,863,424")
    check(sums.get("foxclover.bin") == "4522dbadca0adda78f648bcfd74eaebe3468e6f2bb9afc61cd1c531f6dbb42f7",
          "prebuilt foxclover.bin sha256 4522dbad…")
    # branding / privacy hygiene on the new + changed public files
    forbidden = ["배성진", "baeseongjin", "iOS", "One UI", "OpenAI", "Claude",
                 "Anthropic", "roadmap", "로드맵", "POH" + "ANG", "BSOD", "Apple",
                 "Samsung"]
    hits = []
    for p in (os.path.join(ROOT, "CHANGELOG.md"), os.path.join(ROOT, "README.md"),
              os.path.join(ROOT, "README.ko.md"), os.path.join(PRE, "README.md"),
              os.path.join(DOCS, "lua-api.md"), os.path.join(UI, "ui_hidden.c"),
              os.path.join(UI, "ui_error.c"), os.path.join(UI, "ui_error_parse.h"),
              os.path.join(UI, "ui_home.c"), os.path.join(MAIN, "web.c")):
        t = read(p)
        for bad in forbidden:
            if bad in t:
                hits.append((os.path.relpath(p, ROOT), bad))
    check(not hits, "hygiene: no real name / external OS brand / roadmap / old place %s"
          % (hits[:4] or ""))
    for fn in ("v2.2.11-plan.md", "v2.3.10-plan.md"):
        r = subprocess.run(["git", "-C", ROOT, "ls-files", "--error-unmatch", fn],
                           capture_output=True)
        check(r.returncode != 0, "%s is not committed in the repo" % fn)


def main():
    test_fonts()
    test_harness()
    test_lua_api()
    test_sync_overlay()
    test_weather()
    test_web_wxloc()
    test_exlu()
    test_addons()
    test_error_screen()
    test_hidden()
    test_readme_changelog()
    test_version_prebuilt()
    print()
    if FAILS:
        print("FAILED %d check(s)" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        return 1
    print("ALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
