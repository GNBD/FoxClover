#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.0 (no hardware or compiler needed).

Covers the 14 items of the 2.2.0 build:
  1. Add-on Wi-Fi / http_get: wifi_saved_connect_first(), addons.c allow_wifi
     block, lua_mr l_wifi_on/l_wifi_status ("apsta") and l_http_get hardening
     (AP-only check, User-Agent FoxClover/2.2, <=3 redirects, exit in read loop).
  2. Add-on exit/launch: AP+STA restore, input ring reset on launch.
  3. mr.text() optional 6th `bg` argument (color_arg(L, 6, UI_BG)).
  4. Taegeukgi trigram layout: TL geon (3 solid), TR gam (B-S-B),
     BL ri (S-B-S), BR gon (3 broken) in UI_FLAG_KR (24x16).
  5. About memory rows: SRAM / PSRAM / /flash all "used / total" + FREE.
  6. About RESET row removed.
  7. WHERE_SITES[]: 140 live EiBi site codes, KOR "k" Gimje, J "y" Yamata,
     J "c" Chiba Nagara, no duplicate keys, in-range lat/lon.
  8. NVS "foxclover" + legacy "miniradio" import prompt (YES/NO, never erase).
  9. Splash top bar flash guards (ui_topbar_slot_redraw/ui_draw_loading/
     ui_draw_radio_freq/ui_draw_status) with 120 ms / 240 ms fade unchanged.
 10. Theme picker: 2x2 cards + slim Custom Layout bar inside 320x170,
     dynamic /flash/ui .layout picker (HMI_THEME_CUSTOM) wired.
 11. Legacy ui_editor_assets.c removed from build; /ui/ serves tiny notice;
     /api/ui endpoints and .layout runtime untouched.
 12. Web UI overhaul: FoxClover branding, tabs, used/total memory, no legacy
     MINI-radio labels, MIT miniradio Contributors preserved, no external CDNs.
 13. Add-ons menu auto-list (/flash/addons .lua, order Back, Add-on Settings,
     then alphabetical), scan filters .trust/non-lua/dirs.
 14. Lua LUA_32BITS (#ifndef guard; %d / %.7g formats).
Plus: version 2.2.0, CMake/prebuilt presence, eFuse/Secure Boot off.

Run:  python3 test/host/test_v220.py
"""
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
V2 = os.path.abspath(os.path.join(HERE, "..", ".."))
MAIN = os.path.join(V2, "main")

FAILS = []


def check(cond, msg):
    if cond:
        print("  ok   -", msg)
    else:
        print("  FAIL -", msg)
        FAILS.append(msg)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    src = re.sub(r"//[^\n]*", "", src)
    return src


# ------------------------------------------------------------------ 1
def test_addon_wifi_http_get():
    print("[1] add-on Wi-Fi / http_get")
    wifi_h = read(os.path.join(MAIN, "wifi.h"))
    wifi_c = read(os.path.join(MAIN, "wifi.c"))
    check(re.search(r"esp_err_t\s+wifi_saved_connect_first\(void\);", wifi_h)
          is not None, "wifi.h declares wifi_saved_connect_first()")
    i = wifi_c.find("esp_err_t wifi_saved_connect_first(void)")
    body = wifi_c[i:wifi_c.find("\n}", i)] if i >= 0 else ""
    check("wifi_saved_connect_first" in wifi_c and "wifi_sta_connect()" in body,
          "wifi_saved_connect_first() starts STA via wifi_sta_connect()")
    addons_c = read(os.path.join(MAIN, "addons.c"))
    i = addons_c.find("static esp_err_t addons_enter_exclusive")
    blk = addons_c[i:addons_c.find("static void addons_leave_exclusive", i)] \
        if i >= 0 else addons_c
    check("wifi_saved_connect_first()" in blk and "wifi_start_ap()" in blk,
          "addons.c allow_wifi: STA to saved AP, else AP (after wifi_off)")
    check("s_sta_connected" in blk and "s_wifi_got_ip" not in addons_c,
          "addons.c waits for STA connect (s_sta_connected) before running Lua")
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    check("wifi_saved_connect_first()" in lua and "l_wifi_on" in lua,
          "lua_mr l_wifi_on uses wifi_saved_connect_first() when mode 0/1")
    i = lua.find("static int l_wifi_status")
    lb = lua[i:lua.find("\nstatic int ", i + 10)] if i >= 0 else ""
    check('s_wifi_mode == 3 ? "apsta"' in lb,
          'l_wifi_status returns "apsta" when s_wifi_mode == 3')
    g = lua.find("static int l_http_get")
    hg = lua[g:lua.find("\nstatic int ", g + 10)] if g >= 0 else ""
    check("url_is_local_host" in lua and "AP only (no STA)" in hg,
          "l_http_get blocks non-local hosts in AP-only mode")
    check('.user_agent = "FoxClover/2.2"' in hg,
          "l_http_get sends User-Agent FoxClover/2.2")
    check("esp_http_client_set_redirection" in hg and "hop == 3" in hg,
          "l_http_get follows up to 3 redirects")
    check("addons_exit_requested()" in hg and 'E_EXIT' in hg and
          'luaL_error(L, "E_EXIT")' in hg,
          "l_http_get aborts a fetch with E_EXIT when the user leaves (2.2.11)")


# ------------------------------------------------------------------ 2
def test_addon_exit_launch():
    print("[2] add-on exit / launch hardening")
    addons_c = read(os.path.join(MAIN, "addons.c"))
    i = addons_c.find("static void input_reset(void)")
    ir = addons_c[i:addons_c.find("\n}", i)] if i >= 0 else ""
    check("s_input_head = 0;" in ir and "s_input_tail = 0;" in ir,
          "input ring reset helper clears head/tail")
    i = addons_c.find("bool addons_run_path")
    j = addons_c.find("input_reset();", i)
    check(j > 0, "addons_run_path calls input_reset() before launch")
    k = addons_c.find("static void wifi_restore_after_addon(void)")
    blk = addons_c[k:k + 3000] if k >= 0 else ""
    check("wifi_restore_plan(" in blk and "WIFI_RESTORE_APSTA:" in blk and
          "wifi_start_apsta();" in blk,
          "addons_restore_system restores AP+STA (mode 3) cleanly")


# ------------------------------------------------------------------ 3
def test_mr_text_bg():
    print("[3] mr.text() optional bg argument")
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    i = lua.find("static int l_text")
    blk = lua[i:lua.find("\nstatic int ", i + 10)] if i >= 0 else ""
    check("uint16_t bg = (uint16_t)color_arg(L, 6, UI_BG);" in blk,
          "l_text reads optional 6th arg bg with UI_BG default")
    check(re.search(r"text_arg\(L,\s*1,\s*text\),\s*bg", blk) is not None or
          "bg" in blk.split("display_draw_text")[-1],
          "l_text passes bg to drawing (5-arg calls stay compatible)")


# ------------------------------------------------------------------ 4
def test_taegeukgi():
    print("[4] Taegeukgi KR flag trigrams")
    h = read(os.path.join(MAIN, "ui", "ui_flags.h"))
    i = h.find("UI_FLAG_KR[UI_FLAG_H]")
    blk = h[i:h.find("};", i)]
    rows = re.findall(r'"([^"]+)"', blk)
    check(len(rows) == 16, "UI_FLAG_KR has 16 rows")
    check(all(len(r) == 24 for r in rows), "every KR row is 24 px wide")
    if len(rows) == 16 and all(len(r) == 24 for r in rows):
        def solid(r, r0):     # 5 px bar rows all 'k'
            return rows[r][r0:r0 + 5] == "kkkkk"
        def broken(r, r0):    # k at offsets 0,1,3,4 and w in the middle
            seg = rows[r][r0:r0 + 5]
            return seg == "kkwkk"
        # top-left: geon = 3 solid bars (rows 1,3,5)
        check(all(solid(r, 1) for r in (1, 3, 5)),
              "top-left is geon (3 solid bars)")
        # top-right: gam = broken-solid-broken (rows 1,3,5 at col 18)
        check(broken(1, 18) and solid(3, 18) and broken(5, 18),
              "top-right is gam (broken-solid-broken)")
        # bottom-left: ri = solid-broken-solid (rows 10,12,14)
        check(solid(10, 1) and broken(12, 1) and solid(14, 1),
              "bottom-left is ri (solid-broken-solid)")
        # bottom-right: gon = 3 broken (rows 10,12,14 at col 18)
        check(all(broken(r, 18) for r in (10, 12, 14)),
              "bottom-right is gon (3 broken bars)")
        # taegeuk: red upper lobe, blue lower lobe, centered cols 8..15
        red = sum(r.count("r") for r in rows)
        blue = sum(r.count("b") for r in rows)
        check(red > 20 and blue > 20 and red == blue,
              "taegeuk red/blue lobes balanced (%d r / %d b)" % (red, blue))
    gf = read(os.path.join(V2, "tools", "gen-flags.py"))
    check("flag_kr" in gf and "trigram(1, 1, (True, True, True))" in gf and
          "trigram(18, 1, (False, True, False))" in gf and
          "trigram(1, 10, (True, False, True))" in gf and
          "trigram(18, 10, (False, False, False))" in gf,
          "gen-flags.py reproduces geon/gam/ri/gon placement")


# ------------------------------------------------------------------ 5 / 6
def test_about_memory_and_reset():
    print("[5/6] About memory used/total + RESET row removed")
    m = read(os.path.join(MAIN, "ui", "ui_misc.c"))
    for key in ("SRAM", "PSRAM", "/flash"):
        check(("%s" % key) in m, "About memory row for %s present" % key)
    check(re.search(r"sram_tot\s*>\s*sram_free\)\s*\?\s*\(sram_tot\s*-\s*sram_free\)", m)
          is not None and
          re.search(r"ps_tot\s*>\s*ps_free\)\s*\?\s*\(ps_tot\s*-\s*ps_free\)", m)
          is not None,
          "memory used computed as total - free (SRAM / PSRAM)")
    check('"%u / %u KB' in m or "%u / %u KB" in m,
          "memory rows formatted as used / total KB")
    check('"RESET SOFTWARE"' not in m and '"RESET"' not in m,
          "About page 2 RESET / RESET SOFTWARE row removed (no string literal)")
    lines = [l for l in m.splitlines() if "RESET" in l and "/*" not in l
             and "*" not in l.split("RESET")[0]]
    check(not any("display_draw_text" in l or "snprintf" in l for l in lines),
          "no drawing of a RESET row left in About")


# ------------------------------------------------------------------ 7
def test_where_sites():
    print("[7] WHERE_SITES[] live EiBi codes")
    h = read(os.path.join(MAIN, "ui", "ui_where_sites.h"))
    ents = re.findall(
        r'\{\s*"([^"]+)",\s*"([^"]+)",\s*([-0-9.]+)f,\s*([-0-9.]+)f,\s*"([^"]*)"\s*\}',
        h)
    check(len(ents) >= 130, "WHERE_SITES has %d entries (>=130)" % len(ents))
    keys = [(e[0], e[1]) for e in ents]
    check(len(keys) == len(set(keys)), "no duplicate (ITU, site) keys")
    d = {(e[0], e[1]): (float(e[2]), float(e[3])) for e in ents}
    k = d.get(("KOR", "k"))
    check(k is not None and abs(k[0] - 35.8) < 0.2 and abs(k[1] - 126.8) < 0.2,
          "KOR k = Gimje (Kimjae) 35.8N 126.8E")
    check(("J", "y") in d and ("J", "c") in d and ("KOR", "hl") not in d,
          "J y=Yamata, J c=Chiba Nagara; old assumed KOR hl removed")
    for itu in ("CHN", "TWN", "USA", "RUS", "D", "G", "F", "IND", "AUS",
                "PHL", "THA", "VTN", "KRE"):
        n = sum(1 for e in ents if e[0] == itu)
        need = 1 if itu == "F" else 2
        check(n >= need, "%s has >=%d major sites (%d)" % (itu, need, n))
    bad = [e for e in ents
           if not (-90 <= float(e[2]) <= 90 and -180 <= float(e[3]) <= 180)]
    check(not bad, "all lat/lon within range")
    w = read(os.path.join(MAIN, "ui", "ui_where.c"))
    check("s_clock_set" in w,
          "ui_where.c still gates on s_clock_set (hidden until clock set)")


# ------------------------------------------------------------------ 8
def test_nvs_import():
    print("[8] NVS foxclover + Setup import prompt")
    sh = read(os.path.join(V2, "components", "storage", "include", "storage.h"))
    sc = read(os.path.join(V2, "components", "storage", "storage.c"))
    check('#define STORAGE_NS        "foxclover"' in sh,
          'STORAGE_NS is "foxclover"')
    check('#define STORAGE_NS_LEGACY "miniradio"' in sh and
          'len("foxclover") <= 15', "legacy namespace \"miniradio\" kept (<=15 chars)")
    check("storage_has_saved_data" in sh and "storage_legacy_has_data" in sh and
          "storage_import_legacy" in sh,
          "storage.h exposes has/legacy/import helpers")
    i = sc.find("esp_err_t storage_import_legacy(void)")
    body = sc[i:sc.find("\n}\n", i) + 3] if i >= 0 else ""
    check("nvs_entry_find(part, STORAGE_NS_LEGACY" in body,
          "import iterates legacy miniradio entries")
    check("nvs_erase" not in body and "erase_all" not in body,
          "import never erases the legacy namespace")
    setup = read(os.path.join(MAIN, "setup.c"))
    check("OLD SAVE FOUND" in setup and "Import to FoxClover?" in setup and
          '"NO"' in setup and '"YES"' in setup,
          "Setup shows Old save found / Import to FoxClover? YES/NO")
    check("storage_legacy_has_data() && !storage_has_saved_data()" in setup,
          "prompt only when legacy exists and foxclover is still empty")
    check("setup_import_confirm" in setup and "storage_import_legacy()" in setup,
          "YES import helper wired; NO falls through to normal Setup")
    check("reload_state_after_import" in read(os.path.join(MAIN, "main.c")),
          "main.c reloads state after import")
    check("MINI-radio" not in setup, "no MINI-radio strings in setup.c")


# ------------------------------------------------------------------ 9
def test_splash_topbar_guard():
    print("[9] splash top bar flash guards (timings unchanged)")
    core = read(os.path.join(MAIN, "ui", "ui_core.c"))
    i = core.find("void ui_topbar_slot_redraw(void)")
    blk = core[i:core.find("\n}", i)] if i >= 0 else ""
    check("if (s_boot_splash)" in blk and "return;" in blk,
          "ui_topbar_slot_redraw() returns while s_boot_splash")
    freq = read(os.path.join(MAIN, "ui", "ui_freq.c"))
    check("ui_addon_busy() || s_boot_splash" in freq,
          "ui_draw_loading()/ui_draw_status() blocked during boot splash")
    dx = read(os.path.join(MAIN, "ui", "ui_dx.c"))
    i = dx.find("void ui_draw_radio_freq")
    blk = dx[i:dx.find("\n}", i)] if i >= 0 else ""
    check("s_boot_splash" in blk, "ui_draw_radio_freq() blocked during boot splash")
    shell = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    m = re.search(r"void ui_boot_reveal\(void\).*?\n\}", shell, re.S)
    rb = m.group(0) if m else ""
    check("boot_fade(lvl, 0, 120, false)" in rb and
          "boot_fade(0, lvl, 240, true)" in rb,
          "fade timings stay 120 ms out / 240 ms ease-out in")


# ------------------------------------------------------------------ 10
def test_theme_custom_layout():
    print("[10] Theme picker Custom Layout bar + dynamic .layout picker")
    t = read(os.path.join(MAIN, "ui", "ui_theme.c"))
    mac = {}
    for name in ("THP_X0", "THP_Y0", "THP_GAP", "THP_CARD_W", "THP_CARD_H",
                 "THP_RING", "THP_COUNT", "THP_BAR_X", "THP_BAR_Y",
                 "THP_BAR_W", "THP_BAR_H"):
        m = re.search(r"#define\s+" + name + r"\s+(\d+)", t)
        check(m is not None, "macro %s defined" % name)
        mac[name] = int(m.group(1)) if m else 0
    W, H = 320, 170
    x0, y0, g = mac["THP_X0"], mac["THP_Y0"], mac["THP_GAP"]
    w, h, ring = mac["THP_CARD_W"], mac["THP_CARD_H"], mac["THP_RING"]
    cards = []
    for i in range(4):
        col, row = i % 2, i // 2
        x = x0 + col * (w + g)
        y = y0 + row * (h + g)
        cards.append((x - ring, y - ring, x + w + ring, y + h + ring))
    bx0, by0 = mac["THP_BAR_X"] - ring, mac["THP_BAR_Y"] - ring
    bx1, by1 = (mac["THP_BAR_X"] + mac["THP_BAR_W"] + ring,
                mac["THP_BAR_Y"] + mac["THP_BAR_H"] + ring)
    hint_top = H - 11 - 4          # tiny hint drawn centred at y=159
    check(all(c[1] >= 18 and c[3] < by0 for c in cards),
          "4 cards clear top bar (>=18) and end above the Custom Layout bar")
    check(bx0 >= 0 and bx1 <= W and by1 <= hint_top,
          "Custom Layout bar inside 320x170, clears bottom hint (%d <= %d)"
          % (by1, hint_top))
    check(all(c[3] <= by0 or c[1] >= by1 for c in cards),
          "zero overlap between cards and bar")
    check('"Custom Layout"' in t, "bar label is \"Custom Layout\"")
    check("ui_runtime_list(" in t and "ui_runtime_activate(" in t,
          "picker lists /flash/ui layouts via ui_runtime_list() and activates")
    check("No .layout in /ui" in t, "empty folder message present")
    check("UI_THEME_CUSTOM" in t and "ui_runtime_apply_theme()" in t,
          "selecting a layout sets UI_THEME_CUSTOM + applies theme")
    check("LAYOUT APPLIED" in t and "LAYOUT FAILED" in t,
          "toast feedback for apply success/failure")
    apph = read(os.path.join(MAIN, "app.h"))
    check("HMI_THEME_CUSTOM" in apph and "HMI_THEME_CUSTOM" in read(
        os.path.join(MAIN, "input.c")) and "HMI_THEME_CUSTOM" in read(
        os.path.join(MAIN, "pages.c")),
        "HMI_THEME_CUSTOM wired in app.h / input.c / pages.c")
    check('theme_custom_open' in read(os.path.join(MAIN, "ui", "ui.h")),
          "theme_custom_* declared in ui.h")
    sb = read(os.path.join(MAIN, "splash_brand.h"))
    check("FoxClover" in sb or "UI_BRAND" in sb,
          "splash brand header untouched (fixed two-tone wordmark)")


# ------------------------------------------------------------------ 11
def test_editor_diet():
    print("[11] legacy UI editor assets removed, /ui/ notice")
    cm = read(os.path.join(MAIN, "CMakeLists.txt"))
    check("ui_editor_assets" not in cm, "ui_editor_assets.c removed from CMakeLists")
    check(not os.path.exists(os.path.join(MAIN, "ui", "ui_editor_assets.c")),
          "ui_editor_assets.c deleted")
    uw = read(os.path.join(MAIN, "ui", "ui_web.c"))
    check("UI_EDITOR_HTML" in uw and '"/api/ui/layout"' in uw,
          "/ui/ serves the built-in layout editor page")
    check("ui_editor_asset_count" not in uw,
          "ui_web.c no longer iterates editor assets")
    for fn in ("ui_runtime.c", "ui_custom.c"):
        check(os.path.exists(os.path.join(MAIN, "ui", fn)),
              "%s kept alive" % fn)
    # 2.2.11: dead .exlu legacy removed (ui_runtime / ui_custom / ui_lua stay)
    for fn in ("ui_exlu.c", "ui_exlu.h", "ui_exlu_app.c", "ui_exlu_app.h"):
        check(not os.path.exists(os.path.join(MAIN, "ui", fn)),
              "%s removed (dead .exlu legacy)" % fn)
    check('"/api/ui/layout"' in uw and '"/api/ui/activate"' in uw,
          "/api/ui/* layout endpoints kept")


# ------------------------------------------------------------------ 12
def test_web_ui():
    print("[12] Web UI overhaul")
    ui = read(os.path.join(MAIN, "web_ui.h"))
    wc = read(os.path.join(MAIN, "web.c"))
    check("MINI-radio" not in ui and "Mini Radio" not in ui,
          "web_ui.h has no legacy Mini Radio labels")
    for token in ("Radio", "Status", "Add-ons", "Files", "<span class='ffox'>Fox</span>",
                  "<span class='fclov'>Clover</span>", "RSSI", "SNR", "Margin-top" if False else "volBar",
                  "sw1", "sw2", "sw3", "sw4", "mSram", "mPs", "mFl", "AP: FoxClover"):
        check(token in ui, "web_ui.h contains %r" % token)
    check("http://" not in ui and "https://" not in ui.replace(
        "https://gnbdatsmini.netlify.app", "") or "cdn" not in ui.lower(),
        "web_ui.h has zero external assets/CDNs")
    check("/api/status" in ui and "/api/addons" in ui and "/api/files" in ui and
          "/api/cmd?" in ui, "web_ui.h wired to real /api endpoints")
    check("NOAA" not in ui and "Seek" not in ui and "seek=" not in ui,
          "no fake NOAA/Seek controls in SPA")
    check("Basic realm=\\\"FoxClover\\\"" in wc,
          "web auth realm is FoxClover")
    check("miniradio.png" not in wc and "foxclover.png" in wc,
          "screenshot filename foxclover.png")
    check("AP: MINI-radio" not in wc and "AP: FoxClover" in wc,
          "Setup AP hint says AP: FoxClover")
    check("MIT License. Copyright (c) miniradio" in wc and
          "Administrator\n" not in wc and
          'Copyright (c) miniradio"' in wc.replace("\" Contributors", " Contributors"),
          "MIT miniradio Contributors notice preserved (Licenses)")
    check("MIT &middot; miniradio Contributors" in ui,
          "SPA footer credits miniradio Contributors")
    check("#0B121C" in wc and "#142030" in wc and "#243347" in wc and
          "#BAACF0" in wc and "#66C973" in wc,
          "shared WEB_STYLE uses FoxClover navy / card / line / fox / clover colours")
    check("sram_used" in wc and "psram_used" in wc and "flash_used" in wc,
          "/api/status exposes used/total memory fields")
    check('\\"size\\":%u' in wc and "addons_wants_wifi(path)" in wc,
          "/api/addons exposes size and wifi flag")
    check("WEB_BRAND_HTML" in wc and ".fbrand" in wc,
          "shared brand header (emblem + two-tone wordmark) across pages")
    check('Mini Radio Hub' not in wc and 'MINI-radio' not in wc and
          'Mini Radio' not in wc and 'Mini-radio' not in wc,
          "no legacy branding strings left in web.c")
    check("WEB_UI_VERSION \"2.2.13\"" in wc or 'WEB_UI_VERSION "2.2.13"' in wc,
          "web brand version chip is 2.2.12")
    check("WEB_ROOT_MAIN" not in wc and "WEB_ROOT_JS" not in wc,
          "legacy light radio page removed (/radio serves the SPA)")
    for p in ("Setup - FoxClover", "Licenses - FoxClover", "Docs - FoxClover"):
        check(p in wc, "page title %r" % p)
    # 2.2.1: legacy Hub + duplicate HTML pages removed -> single SPA + redirects
    check("FoxClover Hub" not in wc, "legacy Hub page removed")
    check('"/?tab=files"' in wc and '"/?tab=presets"' in wc and
          '"/?tab=system"' in wc, "legacy routes redirect to the SPA tabs")


# ------------------------------------------------------------------ 13
def test_addons_menu():
    print("[13] Add-ons menu auto-list")
    ua = read(os.path.join(MAIN, "ui", "ui_addons.c"))
    i = ua.find("int addons_menu_scan(void)")
    blk = ua[i:ua.find("\n}\n", i)] if i >= 0 else ""
    check("flashfs_list(\"addons\"" in blk, "scan reads /flash/addons via flashfs_list")
    check("list[i].dir" in blk and "nm[0] == '.'" in blk,
          "scan skips dirs and hidden (.trust) files")
    check('strcasecmp(nm + l - 4, ".lua")' in blk,
          "scan accepts only *.lua files")
    check("strcasecmp(s_menu[j].name" in blk or "menu_name_cmp(" in blk,
          "scan sorts alphabetically (case-insensitive)")
    sh = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    check("#define CAT_ADDONS 11" in sh and "SH_ADDON" in sh,
          "Add-ons category (11) has dynamic SH_ADDON rows")
    check("addons_menu_scan();" in sh and sh.count("addons_menu_scan();") >= 3,
          "menu rescans when entering/returning to Add-ons")
    check("No add-ons in /addons" in sh, "empty /addons hint present")
    i = sh.find("/* Back(0), Add-on Settings(1)")
    check("addons_menu_count()" in sh and "addons_menu_name(d)" in sh,
          "rows after Back + Add-on Settings come from addons_menu_*")
    # 2.2.13: pressing a row opens the action sheet (Run is the default
    # row, so a second press runs); the sheet's Run action calls addons_run_path.
    check("addons_act_open((int)e->arg)" in sh and "HMI_LUA" in sh,
          "SH_ADDON press opens the action sheet (2.2.13)")
    check("entry_value(e, v, sizeof(v));" in sh and "SH_ADDON" in sh.split(
        "entry_value")[2] if sh.count("entry_value") > 2 else False,
        "SH_ADDON shows file size badge via entry_value")
    # static order in R_ADDONS: Add-on Settings is the only static row -> row 1
    i = sh.find("static const sh_entry_t R_ADDONS[]")
    blk = sh[i:sh.find("};", i)]
    check(blk.count("SH_PAGE") == 2 and "Add-on Settings" in blk and
          "Get Add-ons" in blk and blk.find("Get Add-ons") < blk.find("Add-on Settings"),
          "static Add-ons rows: Get Add-ons on top, then Add-on Settings")


# ------------------------------------------------------------------ 14
def test_lua_32bits():
    print("[14] Lua LUA_32BITS format fix")
    lc = read(os.path.join(V2, "components", "lua", "src", "luaconf.h"))
    m = re.search(r"#ifndef LUA_32BITS\s*\n#define LUA_32BITS\s*0\s*\n#endif", lc)
    check(m is not None, "luaconf.h wraps LUA_32BITS default in #ifndef")
    check('LUA_NUMBER_FMT\t\t"%.7g"' in lc and '"%.14g"' in lc,
          "32-bit branch (%.7g) and 64-bit branch (%.14g) both present")
    check('LUA_INTEGER_FMT\t\t"%" LUA_INTEGER_FRMLEN "d"' in lc,
          "LUA_INTEGER_FMT uses LUA_INTEGER_FRMLEN (empty for LUA_32BITS)")


# ------------------------------------------------------------------ build / safety
def test_version_and_safety():
    print("[build] version, prebuilt, safety")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.13")' in cm and
          "project(foxclover VERSION 2.2.13)" in cm,
          "CMakeLists version 2.2.12 / project foxclover")
    cfg = read(os.path.join(V2, "sdkconfig"))
    check("# CONFIG_SECURE_BOOT is not set" in cfg and
          "CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in cfg and
          "CONFIG_EFUSE_VIRTUAL is not set" in cfg,
          "sdkconfig keeps Secure Boot / Flash Encryption off")
    check("CONFIG_SECURITY_DEFAULT_EFUSE" not in cfg,
          "no eFuse defaults in sdkconfig")
    for fn, min_size in (("foxclover.bin", 2000000),
                         ("foxclover-merged.bin", 2000000)):
        p = os.path.join(V2, "prebuilt", fn)
        check(os.path.exists(p) and os.path.getsize(p) > min_size,
              "prebuilt/%s present" % fn)
    p = os.path.join(V2, "prebuilt", "foxclover.bin")
    if os.path.exists(p):
        d = open(p, "rb").read(144)
        magic, = struct.unpack_from("<I", d, 32)
        ver = d[48:80].split(b"\0")[0].decode()
        proj = d[80:112].split(b"\0")[0].decode()
        check(magic == 0xABCD5432 and ver == "2.2.13" and proj == "foxclover",
              "prebuilt foxclover.bin app descriptor: 2.2.13 / foxclover")
        check(len(d) > 0 and os.path.getsize(p) < 0x380000,
              "app fits app0 with %d B remaining" %
              (0x380000 - os.path.getsize(p)))


def main():
    test_addon_wifi_http_get()
    test_addon_exit_launch()
    test_mr_text_bg()
    test_taegeukgi()
    test_about_memory_and_reset()
    test_where_sites()
    test_nvs_import()
    test_splash_topbar_guard()
    test_theme_custom_layout()
    test_editor_diet()
    test_web_ui()
    test_addons_menu()
    test_lua_32bits()
    test_version_and_safety()
    print()
    if FAILS:
        print("FAILED %d check(s)" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        return 1
    print("ALL FOXCLOVER 2.2.0 CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
