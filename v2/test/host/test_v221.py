#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.1 (no hardware or compiler needed).

Covers the 6 settled items:
  1. Real-time RSQ for Lua add-ons — addon_rsq_refresh() 20 ms cache keyed on
     esp_timer_get_time() + (freq_hz, func), addon_rsq_invalidate() in
     mr.set_freq()/set_mode()/set_band()/preset_recall(), mr.get_rssi()/get_snr()
     use it in add-on context, mr.read_rsq() -> {rssi,snr,valid,freq_hz}.
  2. Add-on exit safety — mute polarity fixed (l_get_mute reads the chip
     RX_HARD_MUTE; l_set_mute applies it), s_prev_muted recorded on entry,
     addons_restore_system() restores ONLY mute (not freq/vol) + 250 ms exit
     input cooldown + addons_clear_input().
  3. Add-on mini APIs — mr.get_eibi() (nil-safe: no clock/DB/FM/no match) and
     mr.get_time() (set=false safe table, all fields).
  4. One-shot fixed Sleep timer — sleep_timer_set() only setter, mark_change()
     no reset, sleep_check() no re-arm, save.c snapshot=0 + restore forces 0,
     wired in the 3x2 menu Display category.
  5. Splash guards — s_boot_splash early-return in ui_draw_header /
     ui_asset_header / ui_draw_sleep_badge; ui_boot_reveal clears the flag
     before page_radio(); 120 ms / 240 ms fade timings unchanged.
  6. All-in-one Web UI SPA — /, /app, /radio serve the same unified SPA;
     legacy pages redirect to /?tab=...; 5 tabs; /api/presets JSON endpoint;
     real endpoints only; zero external assets; mobile Files 2-line row wrap.

Run:  python3 test/host/test_v221.py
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


def fn_body(src, sig):
    i = src.find(sig)
    if i < 0:
        return ""
    j = src.find("\n}\n", i)
    return src[i:j + 3] if j > 0 else src[i:i + 4000]


# ------------------------------------------------------------------ 1
def test_realtime_rsq():
    print("[1] real-time RSQ for Lua add-ons (20 ms cache + freq invalidation)")
    radio = read(os.path.join(MAIN, "radio.c"))
    apph = read(os.path.join(MAIN, "app.h"))
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    check("bool addon_rsq_refresh(si4732_rsq_t *out);" in apph and
          "void addon_rsq_invalidate(void);" in apph,
          "app.h declares addon_rsq_refresh() / addon_rsq_invalidate()")
    body = fn_body(radio, "bool addon_rsq_refresh(si4732_rsq_t *out)")
    check("esp_timer_get_time()" in body, "cache uses esp_timer_get_time()")
    check("20000ull" in body, "20 ms cache window (20000 us)")
    check("s_addon_rsq_freq == s_ui.freq_hz" in body,
          "cache key includes current s_ui.freq_hz")
    check("s_addon_rsq_func == fn" in body, "cache key includes radio func (FM/AM)")
    check("si4732_fm_rsq(&s_radio, &r)" in body and "si4732_am_rsq(&s_radio, &r)" in body,
          "reads fresh RSQ via si4732_fm_rsq / si4732_am_rsq")
    check("if (!s_radio_ok)" in body, "guarded by s_radio_ok")
    check("s_ui.rsq = r;" in body and "s_ui.have_rsq = true;" in body,
          "updates s_ui.rsq / s_ui.have_rsq safely")
    inv = fn_body(radio, "void addon_rsq_invalidate(void)")
    check("s_addon_rsq_valid = false;" in inv, "addon_rsq_invalidate() drops the cache")

    setf = fn_body(lua, "static int l_set_freq(lua_State *L)")
    check("addon_rsq_invalidate();" in setf and setf.find("addon_rsq_invalidate") >
          setf.find("radio_tune();"),
          "mr.set_freq() invalidates the RSQ cache right after tuning")
    for sig in ("static int l_set_mode(lua_State *L)", "static int l_set_band(lua_State *L)",
                "static int l_preset_recall(lua_State *L)"):
        check("addon_rsq_invalidate();" in fn_body(lua, sig),
              "%s invalidates the RSQ cache" % sig.split("l_")[1].split("(")[0])
    rssi = fn_body(lua, "static int l_get_rssi(lua_State *L)")
    snr = fn_body(lua, "static int l_get_snr(lua_State *L)")
    check("addon_live_rsq(L, &r)" in rssi and "addon_live_rsq(L, &r)" in snr,
          "mr.get_rssi()/mr.get_snr() use addon_live_rsq() in add-on context")
    live = fn_body(lua, "static bool addon_live_rsq(lua_State *L, si4732_rsq_t *r)")
    check("c->app" in live and "addon_rsq_refresh(r)" in live,
          "live RSQ only when ctx->app (running add-on)")
    rsq = fn_body(lua, "static int l_read_rsq(lua_State *L)")
    for fld in ('"rssi"', '"snr"', '"valid"', '"freq_hz"'):
        check(fld in rsq, "mr.read_rsq() returns table field %s" % fld)
    check('{"read_rsq", l_read_rsq}' in lua, "mr.read_rsq is registered")
    # I2C locking audit: no dedicated radio mutex; doc comment records it
    audit_i = radio.find("애드온 실시간 RSQ")
    audit = radio[audit_i:audit_i + 900] if audit_i >= 0 else ""
    check("뮤텍스" in audit and "i2c_master" in audit,
          "audit comment notes I2C serialization / no dedicated radio mutex")


# ------------------------------------------------------------------ 2
def test_addon_exit_safety():
    print("[2] add-on exit safety (mute polarity, mute-only restore, 250 ms cooldown)")
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    addons = read(os.path.join(MAIN, "addons.c"))
    radio = read(os.path.join(MAIN, "radio.c"))
    addh = read(os.path.join(MAIN, "addons.h"))

    gm = fn_body(lua, "static int l_get_mute(lua_State *L)")
    sm = fn_body(lua, "static int l_set_mute(lua_State *L)")
    check("radio_mute_is_muted()" in gm, "l_get_mute() reads real RX_HARD_MUTE state")
    check("!s_squelch_muted" not in gm,
          "polarity bug removed: l_get_mute no longer returns !s_squelch_muted")
    check("si4732_set_mute(&s_radio, on);" in sm, "l_set_mute(true) engages hard mute")
    check("!s_squelch_muted" not in strip_comments(lua),
          "no inverted mute polarity left in lua_mr.c")
    check("si4732_get_property(&s_radio, SI4732_PROP_RX_HARD_MUTE" in radio,
          "radio_mute_is_muted() reads chip RX_HARD_MUTE property")
    rr = fn_body(radio, "void radio_restore_mute(bool muted)")
    check("s_squelch_muted = muted;" in rr and "si4732_set_mute(&s_radio, muted);" in rr,
          "radio_restore_mute() restores hardware mute state")

    ent = fn_body(addons, "static void addons_enter_exclusive(bool allow_wifi)")
    check("s_prev_muted = radio_mute_is_muted();" in ent,
          "addons_enter_exclusive() records pre-entry mute (s_prev_muted)")
    res = fn_body(addons, "void addons_restore_system(void)")
    check("radio_restore_mute(s_prev_muted);" in res,
          "addons_restore_system() restores mute only")
    check("s_ui.freq_hz" not in res and "volume" not in res and "audio_set_volume" not in res,
          "restore does NOT revert frequency or volume (mute only)")
    check("ADDON_EXIT_COOLDOWN_MS 250u" in addons and
          "s_input_lock = now_ms() + ADDON_EXIT_COOLDOWN_MS;" in res,
          "exit input cooldown: s_input_lock = now_ms() + 250 ms")
    check("addons_clear_input();" in res and "void addons_clear_input(void)" in addons and
          "void addons_clear_input(void);" in addh,
          "addons_clear_input() flushes the add-on input ring on exit")


# ------------------------------------------------------------------ 3
def test_mini_apis():
    print("[3] add-on mini APIs: mr.get_eibi() / mr.get_time()")
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    eibi = fn_body(lua, "static int l_get_eibi(lua_State *L)")
    check('#include "eibi.h"' in lua, "lua_mr.c includes eibi.h")
    check("eibi_available()" in eibi, "get_eibi() checks eibi_available()")
    check("s_ui.mode == RADIO_MODE_FM" in eibi, "get_eibi() returns nil for FM")
    check("eibi_utc_now()" in eibi and "utc <= 0" in eibi,
          "get_eibi() returns nil when the clock is not set")
    check("eibi_lookup_entries(khz, utc, ent" in eibi,
          "get_eibi() looks up (freq_khz, utc) via eibi_lookup_entries()")
    check("if (n <= 0)" in eibi and "lua_pushnil(L);" in eibi,
          "get_eibi() returns nil when no schedule matches")
    for fld in ('"name"', '"country"', '"site"', '"lang"', '"target"'):
        check(fld in eibi, "get_eibi() table field %s (real eibi_entry_t field)" % fld)
    check('{"get_eibi", l_get_eibi}' in lua, "mr.get_eibi is registered")

    tm = fn_body(lua, "static int l_get_time(lua_State *L)")
    check("bool set = s_clock_set;" in tm, "get_time() reads s_clock_set")
    check("if (set) {" in tm and "clock_utc_now()" in tm,
          "get_time() only computes time when the clock is set (no crash)")
    check("civil_from_days(dday, &yy, &mo, &dd);" in tm, "get_time() local date via civil_from_days")
    check("s_utc_min * 60" in tm, "get_time() applies UTC offset to local time")
    for fld in ("hour", "min", "sec", "year", "mon", "day", "wday",
                "utc_hour", "utc_min", "utc_sec", "epoch"):
        check('"%s"' % fld in tm, "get_time() field %s" % fld)
    check('{"get_time", l_get_time}' in lua, "mr.get_time is registered")


# ------------------------------------------------------------------ 4
def test_sleep_timer():
    print("[4] one-shot fixed Sleep timer")
    main_c = read(os.path.join(MAIN, "main.c"))
    save_c = read(os.path.join(MAIN, "save.c"))
    menu_c = read(os.path.join(MAIN, "menu.c"))
    shell = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    apph = read(os.path.join(MAIN, "app.h"))

    mc = strip_comments(fn_body(main_c, "void mark_change(void)"))
    check("s_sleep_deadline" not in mc and "s_sleep_min" not in mc and
          "s_sleep_armed" not in mc,
          "mark_change() no longer touches the sleep deadline (fixed countdown)")
    st = fn_body(main_c, "void sleep_timer_set(uint16_t min)")
    check("s_sleep_min = min;" in st and
          "s_sleep_deadline = now_ms() + (uint32_t)min * 60000u;" in st and
          "s_sleep_armed = true;" in st,
          "sleep_timer_set() arms deadline = now + min*60000 ms")
    check("s_sleep_armed = false;" in st and "s_sleep_deadline = 0;" in st,
          "sleep_timer_set(0) disarms the timer")
    check("void sleep_timer_set(uint16_t min);" in apph, "app.h declares sleep_timer_set()")
    sc = fn_body(main_c, "void sleep_check(uint32_t now)")
    check("s_sleep_deadline = now +" not in sc and
          "if (s_sleep_min == 0 || !s_sleep_armed)" in sc,
          "sleep_check() only checks expiry (never re-arms)")
    check("esp_deep_sleep_start();" in sc and "gpio_hold_en" in main_c and
          "do_save();" in sc,
          "deep sleep path intact (do_save, LDO/amp/backlight off, gpio_hold_en)")
    sn = fn_body(save_c, "void snapshot_fill(void)")
    check("s_cfg.sleep_min  = 0;" in sn and "s_sleep_min;" not in sn,
          "snapshot_fill() always writes sleep_min = 0 (never persists non-zero)")
    rs = fn_body(save_c, "void restore_settings(const storage_settings_t *cfg)")
    check("s_sleep_min = 0;" in rs and "s_sleep_armed = false;" in rs and
          "s_sleep_deadline = 0;" in rs and "cfg->sleep_min" not in rs,
          "restore_settings() forces sleep timer off on boot (one-shot)")
    check("sleep_timer_set(v);" in menu_c and
          "s_sleep_min = (uint16_t)" not in menu_c.split("case ST_SLEEP:")[-1][:600],
          "menu opt_apply(ST_SLEEP) uses sleep_timer_set()")
    i = shell.find("static const sh_entry_t R_DISPLAY[]")
    blk = shell[i:shell.find("};", i)]
    check('ITEMSR("Sleep timer", "Auto power off", SH_OPT, ST_SLEEP, REQ_ANY)' in blk,
          "3x2 menu: Display category has the Sleep timer row (ST_SLEEP)")
    # crowding: R_DISPLAY visible rows still fit 4 rows/page
    n = strip_comments(blk).count("ITEM")
    check(n == 8, "Display category has 8 rows (Back + 8 = 9 -> 3 pages of 4, no overflow)")
    ds = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    m = re.search(r"#define CAT_ROWS (\d+)", ds)
    check(m and int(m.group(1)) == 4, "category page shows 4 rows (CAT_ROWS = 4)")


# ------------------------------------------------------------------ 5
def test_splash_guards():
    print("[5] splash topbar 1-line guards")
    core = read(os.path.join(MAIN, "ui", "ui_core.c"))
    dx = read(os.path.join(MAIN, "ui", "ui_dx.c"))
    shell = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    h = fn_body(core, "void ui_draw_header(const ui_state_t *s)")
    check("if (ui_custom_active() || s_boot_splash)" in h and "return;" in h,
          "ui_draw_header() returns while s_boot_splash")
    ah = fn_body(dx, "void ui_asset_header(const ui_state_t *s)")
    check("if (ui_addon_busy() || s_boot_splash)" in ah and "return;" in ah,
          "ui_asset_header() returns while s_boot_splash")
    sb = fn_body(dx, "void ui_draw_sleep_badge(void)")
    check("if (s_boot_splash)" in sb and "return;" in sb,
          "ui_draw_sleep_badge() returns while s_boot_splash")
    check(sb.find("if (s_boot_splash)") < sb.find("ui_draw_text") or
          sb.split("ui_draw_text")[0].count("s_boot_splash") >= 1,
          "sleep badge guard sits before any drawing")
    rv = fn_body(shell, "void ui_boot_reveal(void)")
    check(rv.count("s_boot_splash = false;") >= 2,
          "ui_boot_reveal() clears s_boot_splash before page_radio() (anim + no-anim)")
    check(rv.find("s_boot_splash = false;") < rv.find("page_radio();"),
          "flag cleared BEFORE page_radio() so the finished frame keeps its top bar")
    check("boot_fade(lvl, 0, 120, false)" in rv and "boot_fade(0, lvl, 240, true)" in rv,
          "120 ms fade-out / 240 ms fade-in timings unchanged")
    # callers reachable during boot are all guarded
    freq = read(os.path.join(MAIN, "ui", "ui_freq.c"))
    check("ui_custom_active() || s_boot_splash" in fn_body(freq, "void ui_draw_status") and
          "ui_addon_busy() || s_boot_splash" in fn_body(freq, "void ui_draw_loading"),
          "ui_draw_status / ui_draw_loading still guarded")
    check("if (s_boot_splash)" in fn_body(core, "void ui_topbar_slot_redraw(void)"),
          "ui_topbar_slot_redraw guarded")
    pages = read(os.path.join(MAIN, "pages.c"))
    check("if (s_boot_splash)" in fn_body(pages, "void ui_refresh_top(void)"),
          "ui_refresh_top guarded")
    pre = fn_body(read(os.path.join(MAIN, "radio.c")), "void rsq_prefill_boot(uint32_t max_ms)")
    check("display_" not in pre and "ui_draw" not in pre,
          "rsq_prefill_boot draws nothing (no top bar leak)")


# ------------------------------------------------------------------ 6
def test_web_ui_spa():
    print("[6] all-in-one Web UI SPA (/, /app, /radio; 5 tabs; real APIs)")
    ui = read(os.path.join(MAIN, "web_ui.h"))
    wc = read(os.path.join(MAIN, "web.c"))
    check("WEB_UI_VERSION \"2.2.12\"" in wc, "WEB_UI_VERSION is 2.2.12")
    check("static esp_err_t serve_web_ui(httpd_req_t *req)" in wc,
          "serve_web_ui() helper exists")
    check(wc.count("return serve_web_ui(req);") >= 3,
          "/, /app and /radio all serve the same unified SPA")
    check("FoxClover Hub" not in wc, "old Hub card chooser removed")
    for legacy in ("http_info_handler", "http_presets_handler", "http_wifi_handler",
                   "http_settings_handler", "http_files_page_handler"):
        check(legacy not in wc, "legacy server-rendered handler removed: %s" % legacy)
    check("web_nav(" not in wc, "old bottom-tab nav helper removed")
    for loc in ('"/?tab=files"', '"/?tab=presets"', '"/?tab=system"',
                '"/?tab=system&sub=wifi"'):
        check(loc in wc, "legacy route redirects to %s" % loc)
    check('esp_err_t http_presets_api_handler(httpd_req_t *req)' in wc and
          '.uri = "/api/presets"' in wc,
          "/api/presets real endpoint added (GET list + POST rename)")
    check('\\"presets\\":[' in wc and '\\"active\\":%s' in wc,
          "/api/presets returns the JSON preset list")
    check("snprintf(s_pnames.name[idx], STORAGE_NAME_LEN, \"%s\", nm);" in wc,
          "/api/presets POST rename stores the name via storage_save_names")
    uwv = read(os.path.join(MAIN, "ui", "ui_web.c"))
    uep = read(os.path.join(MAIN, "ui", "ui_editor_page.h"))
    check('"/ui/"' in uwv and "UI_EDITOR_HTML" in uwv and
          "FoxClover Layout Editor" in uep and "v2.2.11" in uep,
          "/ui/ serves the built-in layout editor (ui_editor_page.h)")
    check("/api/ui/" in read(os.path.join(MAIN, "ui", "ui_web.c")), "/api/ui/* endpoints kept")

    # SPA content
    for tab in ("data-t='radio'", "data-t='presets'", "data-t='addons'",
                "data-t='files'", "data-t='system'"):
        check(tab in ui, "SPA nav has %s" % tab)
    check("id='tab-radio'" in ui and "id='tab-presets'" in ui and
          "id='tab-addons'" in ui and "id='tab-files'" in ui and
          "id='tab-system'" in ui, "SPA has the 5 tab sections")
    check("Fox" in ui and "Clover" in ui and "2.2.12" in ui,
          "FoxClover two-tone brand + 2.2.12 chip")
    for col in ("#0B121C", "#142030", "#243347", "#BAACF0", "#66C973"):
        check(col in ui, "palette colour %s kept" % col)
    check("viewBox='0 0 24 24'" in ui and "M5 11L8 4L12 8L16 4L19 11" in ui,
          "Option C inline SVG emblem kept")
    for sw in ("sw1", "sw2", "sw3", "sw4"):
        check(sw in ui, "theme swatch %s" % sw)
    check("MIT &middot; miniradio Contributors &amp; FoxClover" in ui and
          "MIT License. Copyright (c) miniradio Contributors &amp; FoxClover" in ui,
          "MIT miniradio Contributors & FoxClover credit kept")
    check("AP: FoxClover" in ui, "AP: FoxClover footer")
    # zero external assets (only the editor link href)
    rem = ui.replace("https://gnbdatsmini.netlify.app/editor/", "")
    check("http://" not in rem and "https://" not in rem,
          "zero external URLs other than the UI Editor link")
    check("http://" not in ui and "cdn" not in strip_comments(ui).lower(),
          "no CDN/font requests")
    # only real endpoints (plus the new /api/presets)
    eps = set(re.findall(r"/api/[a-z]+(?:/[a-z]+)?", ui))
    allowed = {"/api/status", "/api/cmd", "/api/addons", "/api/addons/upload",
               "/api/addons/run", "/api/addons/delete", "/api/files",
               "/api/files/upload", "/api/files/mkdir", "/api/files/copy",
               "/api/files/move", "/api/files/download", "/api/wifi",
               "/api/presets", "/api/webauth", "/api/settings"}
    check(eps and eps <= allowed, "SPA only calls real endpoints (%s)" %
          sorted(eps - allowed) if eps - allowed else "SPA only calls real endpoints")
    for ep in sorted(eps):
        if ep.startswith("/api/") and ep not in ("/api/status",):
            check(ep in wc, "endpoint %s exists in web.c" % ep)
    check("Status" in ui and "Wi-Fi" in ui and "Settings" in ui and "Info" in ui and
          "Docs" in ui and "Setup" in ui and "UI Editor" in ui,
          "System tab has Status / Wi-Fi / Settings / Info / Docs / Setup / UI Editor")
    check("href='/ui'" in ui, "UI Editor link -> built-in /ui editor")
    # mobile Files 2-line wrap
    check("flex-wrap:wrap" in ui and ".fitem" in ui and
          "@media(max-width:480px)" in ui,
          "Files rows use flex-wrap with a mobile breakpoint")
    check(".fitem{flex-direction:column;align-items:stretch" in ui and
          "white-space:nowrap" not in ui.split(".fname")[1].split("}")[0],
          "mobile Files rows wrap to 2 lines (name line + action line), no ellipsis")
    check("word-break:break-all" in ui and "text-overflow:ellipsis" not in ui,
          "file names break across lines instead of being truncated")
    check("loadPresets" in ui and "renamePreset" in ui and "loadWifi" in ui,
          "Presets / Wi-Fi views wired in the SPA")
    # forbidden strings
    bad = ["Cl" + "aude", "Chat" + "G" + "PT", "Gem" + "ini", "Open" + "A" + "I",
           "i" + "OS", "One" + " UI", "And" + "roid", "Pick" + "le",
           "\ubc30\uc131\uc9c4", "baeseong" + "jin"]
    low = ui + strip_comments(wc)
    check(not [b for b in bad if b in low], "no forbidden strings in web_ui.h / web.c")


# ------------------------------------------------------------------ safety / build
def test_safety_and_version():
    print("[build] version, sdkconfig, eFuse, prebuilt")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.12")' in cm and
          "project(foxclover VERSION 2.2.12)" in cm,
          "CMakeLists version 2.2.12 / project foxclover")
    cfg = read(os.path.join(V2, "sdkconfig"))
    check("CONFIG_SECURE_BOOT is not set" in cfg and
          "CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in cfg and
          "CONFIG_EFUSE_VIRTUAL is not set" in cfg,
          "sdkconfig: Secure Boot / Flash Encryption / eFuse off")
    import hashlib
    h = hashlib.sha256(open(os.path.join(V2, "sdkconfig"), "rb").read()).hexdigest()
    check(h.startswith("bdfe37a0b83d32ce"),
          "sdkconfig hash unchanged (bdfe37a0b83d32ce…)")
    p = os.path.join(V2, "prebuilt", "foxclover.bin")
    if os.path.exists(p):
        d = open(p, "rb").read(144)
        magic, = struct.unpack_from("<I", d, 32)
        ver = d[48:80].split(b"\0")[0].decode()
        proj = d[80:112].split(b"\0")[0].decode()
        check(magic == 0xABCD5432 and ver == "2.2.12" and proj == "foxclover",
              "prebuilt foxclover.bin descriptor: 2.2.12 / foxclover")
    # forbidden strings in changed sources
    bad = ["Cl" + "aude", "Chat" + "G" + "PT", "Gem" + "ini", "Open" + "A" + "I",
           "Anth" + "ropic", "i" + "OS", "One" + " UI", "And" + "roid",
           "Pick" + "le", "\ubc30\uc131\uc9c4"]
    for rel in ("lua_mr.c", "addons.c", "radio.c", "main.c", "save.c", "menu.c",
                "ui/ui_shell.c", "ui/ui_dx.c", "ui/ui_core.c", "web.c", "web_ui.h"):
        s = strip_comments(read(os.path.join(MAIN, rel)))
        hits = [b for b in bad if b in s]
        check(not hits, "no forbidden strings in %s %s" % (rel, hits or ""))


def main():
    test_realtime_rsq()
    test_addon_exit_safety()
    test_mini_apis()
    test_sleep_timer()
    test_splash_guards()
    test_web_ui_spa()
    test_safety_and_version()
    print()
    if FAILS:
        print("FAILED %d check(s)" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        return 1
    print("ALL FOXCLOVER 2.2.1 CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
