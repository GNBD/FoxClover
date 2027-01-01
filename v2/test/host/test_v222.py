#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.2 (no hardware or compiler needed).

Covers the 2.2.2 scope:
  1. weather.c personal-coordinate removal -> neutral Seoul default
  2. add-on SAVE overlay guard + auto-save suppression (explicit saves kept)
  3. lang.c string table in PSRAM, MAX_STR 256 / KEY_LEN 64 / VAL_LEN 96,
     built-in EN/KO/RU/DE/PT (Latin-1 only for DE/PT, no duplicate keys)
  4. display.cpp deferred queue in PSRAM, DISPLAY_CMD_MAX 512 / TEXT 8192,
     mr.scroll_rect() / display_scroll_rect() math (host C harness)
  5. addons.c LOW MEM task reclaim wait (<=400 ms) + error screen button wait
  6. FM Stereo row restored (TG_STEREO, REQ_FM)
  7. PT / BR 24x16 flags
  8. About page 2/4 single credit line (layout fit) + copyright/version 2.2.2
  9. Lua limits (128 KiB / 1 MiB / 64 KiB / 10 s) + 7 new APIs + adc_sample
     theory harness (EXPERIMENTAL / UNVERIFIED on hardware)
 10. docs/lua-api.md, example-lang-packs/ (GUIDE.md, GUIDE.ko.md, ko.lua)

Run:  python3 test/host/test_v222.py
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
V2 = os.path.abspath(os.path.join(HERE, "..", ".."))
ROOT = os.path.abspath(os.path.join(V2, ".."))
MAIN = os.path.join(V2, "main")
FAILS = []

# The single approved About credit line, assembled in pieces so no forbidden
# literal sits in this test source.
CREDIT_LINE = "Co-crafted with " + "Pick" + "le " + "Ag" + "ent"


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


def zig_path():
    for p in ("zig", "/workspace/tools/zig/zig"):
        try:
            subprocess.run([p, "version"], capture_output=True, timeout=10)
            return p
        except Exception:
            pass
    return None


# ------------------------------------------------------------------ 1
def test_weather_coords():
    print("[1] weather.c personal coordinates removed -> neutral Seoul default")
    w = read(os.path.join(MAIN, "weather.c"))
    for bad in ("36." + "0704", "129." + "3348", "POH" + "ANG", "Poh" + "ang"):
        check(bad not in w, "weather.c has no %r" % bad)
    check('s_place[40] = "SEOUL"' in w and "37.5665f" in w and "126.9780f" in w,
          "weather.c neutral default is Seoul (37.5665, 126.9780)")
    check('strcmp(s_weather_location, "SEOUL") == 0' in w,
          "weather_task special-cases SEOUL")
    for rel in ("main.c", "keypad.c"):
        src = read(os.path.join(MAIN, rel))
        check(("POH" + "ANG") not in src, "%s has no old place fallback" % rel)
    # 2.2.5: first run / empty setting defaults to AUTO (background IP detect,
    # weather.c keeps the neutral Seoul fallback literals above).
    check('"AUTO"' in read(os.path.join(MAIN, "main.c")),
          "main.c default weather location is AUTO (2.2.5)")
    # repo-wide (source, docs, examples): personal place/coords must be gone
    bad_hits = []
    for base in (V2, os.path.join(ROOT, "example-addons"),
                 os.path.join(ROOT, "example-lang-packs")):
        for dirpath, dirnames, filenames in os.walk(base):
            dirnames[:] = [d for d in dirnames
                           if d not in ("build", ".git", "managed_components",
                                        "__pycache__")]
            for fn in filenames:
                if not fn.endswith((".c", ".cpp", ".h", ".md", ".py", ".txt", ".json")):
                    continue
                p = os.path.join(dirpath, fn)
                if os.path.abspath(p) == os.path.abspath(__file__):
                    continue
                txt = read(p)
                for bad in ("36." + "0704", "129." + "3348", "POH" + "ANG", "Poh" + "ang", "\ud765\ud574"):
                    if bad in txt:
                        bad_hits.append((os.path.relpath(p, ROOT), bad))
    check(not bad_hits, "no personal coords/place in source, docs, examples (%s)" % bad_hits[:5])


# ------------------------------------------------------------------ 2
def test_save_guard():
    print("[2] add-on SAVE overlay guard + flash-wear auto-save suppression")
    core = read(os.path.join(MAIN, "ui", "ui_core.c"))
    redraw = fn_body(core, "void ui_topbar_slot_redraw(void)")
    check("if (s_boot_splash)" in redraw and "if (ui_addon_busy())" in redraw,
          "ui_topbar_slot_redraw() returns while an add-on is active")
    push = fn_body(core, "void ui_notif_push(const char *text, uint16_t fg, uint16_t bg, uint16_t ms,")
    check("ui_addon_busy()" in push, "ui_notif_push() ignores notifications during add-on")
    tick = fn_body(core, "bool ui_notif_tick(uint32_t now)")
    check("ui_addon_busy()" in tick, "ui_notif_tick() pauses during add-on")

    mainc = read(os.path.join(MAIN, "main.c"))
    mc = fn_body(mainc, "void mark_change(void)")
    check("if (addons_capture_input() && !s_explicit_save)" in mc,
          "mark_change() suppresses dirty/save while an add-on runs")
    check("s_ui.preset_slot" in mc and "s_ui.ats_slot" in mc,
          "mark_change() still updates preset/ATS slot before the guard")
    force = fn_body(mainc, "void mark_change_force(void)")
    check("s_explicit_save = true;" in force and "mark_change();" in force,
          "mark_change_force() is the explicit-save path")
    apph = read(os.path.join(MAIN, "app.h"))
    check("void mark_change_force(void);" in apph and "extern bool     s_explicit_save;" in apph,
          "app.h declares mark_change_force() / s_explicit_save")
    check("bool s_explicit_save;" in read(os.path.join(MAIN, "app_state.c")),
          "app_state.c defines s_explicit_save")

    save = read(os.path.join(MAIN, "save.c"))
    check('#include "addons.h"' in save, "save.c includes addons.h")
    sf = fn_body(save, "void save_flush(uint32_t now)")
    check("if (addons_capture_input() && !s_explicit_save)" in sf,
          "save_flush() pauses automatic saves during an add-on")
    ds = fn_body(save, "void do_save(void)")
    check("s_explicit_save = false;" in ds, "do_save() clears the explicit-save flag")

    lua = read(os.path.join(MAIN, "lua_mr.c"))
    psave = fn_body(lua, "static int l_preset_save(lua_State *L)")
    check("mark_change_force();" in psave, "mr.preset_save() uses mark_change_force()")
    lsave = fn_body(lua, "static int l_save_settings(lua_State *L)")
    check("mark_change_force();" in lsave, "mr.save_settings() uses mark_change_force()")
    for sig in ("static int l_set_freq(lua_State *L)", "static int l_set_mode(lua_State *L)",
                "static int l_set_vol(lua_State *L)", "static int l_set_step(lua_State *L)",
                "static int l_set_bw(lua_State *L)", "static int l_set_bfo(lua_State *L)",
                "static int l_set_agc(lua_State *L)", "static int l_set_avc(lua_State *L)",
                "static int l_set_softmute(lua_State *L)", "static int l_set_deemph(lua_State *L)",
                "static int l_set_stereo(lua_State *L)", "static int l_preset_recall(lua_State *L)",
                "static int l_set_brightness(lua_State *L)", "static int l_set_theme(lua_State *L)"):
        body = fn_body(lua, sig)
        check("mark_change();" in body and "mark_change_force();" not in body,
              "%s stays transient (mark_change only)" % sig.split("l_")[1].split("(")[0])


# ------------------------------------------------------------------ 3
def kv_arrays():
    src = read(os.path.join(MAIN, "lang.c"))
    out = {}
    for name in ("KR", "RU", "DE", "PT"):
        m = re.search(r"static const kv_t " + name + r"\[\] = \{(.*?)\n\};", src, re.S)
        pairs = re.findall(r'\{"((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)"\}',
                           m.group(1)) if m else []
        out[name] = pairs
    return src, out


def test_lang():
    print("[3] lang.c PSRAM table + limits + built-in EN/KO/RU/DE/PT")
    src, arrs = kv_arrays()
    check("#define MAX_STR 256" in src and "#define KEY_LEN 64" in src and
          "#define VAL_LEN 96" in src, "MAX_STR 256 / KEY_LEN 64 / VAL_LEN 96")
    check("static lang_str_t *s_str;" in src and "static lang_str_t s_str[" not in src,
          "s_str is a pointer (not an internal static array)")
    alloc = fn_body(src, "static bool lang_alloc_table(void)")
    check("heap_caps_malloc(sizeof(lang_str_t) * MAX_STR" in alloc and
          "MALLOC_CAP_SPIRAM" in alloc and "malloc(sizeof(lang_str_t) * MAX_STR)" in alloc,
          "s_str allocated in PSRAM with internal fallback")
    check("if (!s_str || s_str_n >= MAX_STR" in src, "add_str() null-guards s_str")
    check("lang_alloc_table();" in fn_body(src, "void lang_init(void)") and
          "if (!lang_alloc_table())" in fn_body(src, "bool lang_set(const char *code)"),
          "lang_init()/lang_set() allocate the PSRAM table")
    lookup = fn_body(src, "static const char *builtin_lookup(const char *code, const char *key)")
    for code in ("ko", "ru", "de", "pt"):
        check('strcmp(code, "%s") == 0' % code in lookup,
              "builtin_lookup handles %s" % code)
    bh = fn_body(src, "static bool builtin_has(const char *code)")
    for code in ("en", "ko", "ru", "de", "pt"):
        check('strcmp(code, "%s") == 0' % code in bh, "builtin_has includes %s" % code)
    scan = fn_body(src, "static void scan_packs(void)")
    for name, flag in (("English", "GB"), ("한국어", "KR"), ("Русский", "RU"),
                       ("Deutsch", "DE"), ("Português", "PT")):
        check(('"%s"' % name) in scan and ('"%s"' % flag) in scan,
              "built-in list has %s / %s" % (name, flag))
    check("builtin[5]" in scan and "for (int i = 0; i < 5; ++i)" in scan,
          "scan_packs registers the five built-ins")
    for name in ("KR", "RU", "DE", "PT"):
        pairs = arrs[name]
        keys = [k for k, v in pairs]
        check(len(pairs) > 150 and len(keys) == len(set(keys)),
              "%s: %d entries, 0 duplicate keys" % (name, len(pairs)))
        check(all(len(k.encode()) < 64 for k in keys), "%s keys < 64 bytes" % name)
        check(all(len(v.encode()) < 96 for k, v in pairs), "%s values < 96 bytes" % name)
        check(("FM Stereo") in keys and ("Force mono / stereo") in keys,
              "%s has FM Stereo translations" % name)
    for name in ("DE", "PT"):
        bad = set()
        for k, v in arrs[name]:
            for ch in k + v:
                o = ord(ch)
                if o > 0x7E and not (0xA0 <= o <= 0xFF):
                    bad.add(ch)
        check(not bad, "%s uses only ASCII + Latin-1 chars (%s)" % (name, sorted(bad)))
    de = dict(arrs["DE"])
    pt = dict(arrs["PT"])
    check(de.get("Settings") == "Einstellungen" and de.get("Language") == "Sprache",
          "DE table carries the verified de.lua strings")
    check(pt.get("Settings") == "Configurações" and pt.get("Language") == "Idioma",
          "PT table carries the verified pt.lua strings")
    # every char used by DE/PT exists in the TINY AA font
    af = read(os.path.join(V2, "components", "display", "aafont_data.h"))
    m = re.search(r"static const uint16_t k_cp_tiny\[\] = \{(.*?)\};", af, re.S)
    cps = set(int(x.strip().rstrip("u"), 0) for x in m.group(1).split(",") if x.strip())
    missing = set()
    for name in ("DE", "PT"):
        for k, v in arrs[name]:
            for ch in k + v:
                if ord(ch) > 0x7F and ord(ch) not in cps:
                    missing.add(ch)
    check(not missing, "all DE/PT non-ASCII chars exist in aafont TINY (%s)" % sorted(missing))


# ------------------------------------------------------------------ 4
def test_display():
    print("[4] display.cpp PSRAM queue + 512/8192 limits + scroll_rect")
    d = read(os.path.join(V2, "components", "display", "display.cpp"))
    check("#define DISPLAY_CMD_MAX   2048" in d and "#define DISPLAY_TEXT_MAX  16384" in d,
          "DISPLAY_CMD_MAX 2048 / DISPLAY_TEXT_MAX 16384 (2.2.5)")
    check("static display_cmd_t     *s_cmd;" in d and "static char              *s_text;" in d,
          "s_cmd / s_text are pointers, not internal static arrays")
    check("static display_cmd_t s_cmd[" not in d and "static char s_text[" not in d,
          "no internal fixed cmd/text arrays remain")
    init = fn_body(d, "esp_err_t display_init(const display_config_t *cfg)")
    check("MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT" in init and
          "sizeof(display_cmd_t) * DISPLAY_CMD_MAX" in init and
          "DISPLAY_TEXT_MAX" in init and "malloc(" in init,
          "display_init allocates cmd/text in PSRAM with internal fallback")
    check("!s_cmd || !s_text" in fn_body(d, "static void defer_op(uint8_t op, int16_t x, int16_t y, uint16_t w, uint16_t h,"),
          "defer_op null-guards the PSRAM queue")
    check("DOP_SCROLL_RECT" in d and "display_scroll_rect(c.x, c.y, c.w, c.h, (int16_t)c.c2," in d,
          "scroll_rect is one deferred command (c2=dx, aux=dy, c1=fill)")
    sr = fn_body(d, "esp_err_t display_scroll_rect(int16_t x, int16_t y, uint16_t w, uint16_t h,")
    check("defer_op(DOP_SCROLL_RECT" in sr and "scroll_rect_clamp(" in sr and
          "scroll_rect_apply(" in sr and "display_mark_dirty(" in sr,
          "display_scroll_rect defers for other tasks and applies the pure math")
    dh = read(os.path.join(V2, "components", "display", "include", "display.h"))
    check("display_scroll_rect(" in dh and "display_text_width_raw(" in dh,
          "display.h declares scroll_rect + text_width_raw")
    check("display_text_width_raw(const char *text, display_font_t font)" in d and
          "aa_text_width(aa_font_of(font), text)" in d,
          "display_text_width_raw uses AA metrics without the shared width cache")
    # Lua side
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    lsc = fn_body(lua, "static int l_scroll_rect(lua_State *L)")
    check("display_scroll_rect((int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h," in lsc and
          "if (w > 4096) { w = 4096; }" in lsc and "if (x < -32768)" in lsc,
          "mr.scroll_rect clamps bounds before display_scroll_rect")
    ltw = fn_body(lua, "static int l_text_w(lua_State *L)")
    check("display_text_width_raw(s, f)" in ltw and "sz <= 8" in ltw and "sz >= 26" in ltw,
          "mr.text_w matches l_text font tiers via display_text_width_raw")

    # C harness: compile the exact pure header and test bounds/shift math
    zig = zig_path()
    if not zig:
        print("  note - zig cc not found: scroll_rect math harness skipped")
        return
    hdr = os.path.join(V2, "components", "display", "scroll_rect_math.h")
    csrc = r'''
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "scroll_rect_math.h"
#define SW 320
#define SH 170
static uint16_t a[SW * SH], b[SW * SH], orig[SW * SH];
static void init(void) { for (int y = 0; y < SH; ++y) for (int x = 0; x < SW; ++x) orig[y*SW+x] = (uint16_t)(x * 3 + y * 7 + 11); }
static void ref_scroll(int16_t x, int16_t y, uint16_t w, uint16_t h, int16_t dx, int16_t dy, uint16_t fill) {
    int x0=x, y0=y, x1=x+(int)w, y1=y+(int)h;
    if (x0<0) x0=0; if (y0<0) y0=0; if (x1>SW) x1=SW; if (y1>SH) y1=SH;
    memcpy(b, orig, sizeof(orig));
    if (w==0 || h==0 || x0>=x1 || y0>=y1) return;
    for (int yy=y0; yy<y1; ++yy) for (int xx=x0; xx<x1; ++xx) {
        int sx = xx - dx, sy = yy - dy;
        if (sx>=x0 && sx<x1 && sy>=y0 && sy<y1) b[yy*SW+xx] = orig[sy*SW+sx];
        else b[yy*SW+xx] = fill;
    }
}
static int one(int16_t x, int16_t y, uint16_t w, uint16_t h, int16_t dx, int16_t dy, uint16_t fill) {
    init(); memcpy(a, orig, sizeof(orig));
    scroll_rect_apply(a, SW, SW, SH, x, y, w, h, dx, dy, fill);
    ref_scroll(x,y,w,h,dx,dy,fill);
    return memcmp(a, b, sizeof(a)) == 0;
}
int main(void) {
    int ok = 1;
    ok &= one(10,10,20,10, 0,-1, 0xFFFF);
    ok &= one(10,10,20,10, 0, 1, 0xAAAA);
    ok &= one(10,10,20,10, 2, 0, 0x1234);
    ok &= one(10,10,20,10, -3, 0, 0x5678);
    ok &= one(10,10,20,10, 2, 3, 0x9ABC);
    ok &= one(10,10,20,10, -2, -3, 0xDEF0);
    ok &= one(10,10,20,10, 20, 0, 0x7777);
    ok &= one(10,10,20,10, 0, -10, 0x8888);
    ok &= one(10,10,20,10, 32767, -32768, 0x9999);
    ok &= one(-5,-5,10,10, 1, 1, 0x4444);
    ok &= one(400,200,10,10, 1, 1, 0x5555);
    ok &= one(315,165,20,20, -1, -1, 0x6666);
    ok &= one(0,0,0,10, 1, 1, 0x3333);
    scroll_rect_t r;
    ok &= !scroll_rect_clamp(400,200,10,10,SW,SH,&r);
    ok &= scroll_rect_clamp(-5,-5,10,10,SW,SH,&r) && r.x0==0 && r.y0==0 && r.x1==5 && r.y1==5;
    printf(ok ? "SCROLL_MATH_OK\n" : "SCROLL_MATH_FAIL\n");
    return ok ? 0 : 1;
}
'''
    with tempfile.TemporaryDirectory() as td:
        cf = os.path.join(td, "scroll.c")
        binf = os.path.join(td, "scroll")
        open(cf, "w").write(csrc)
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-I",
                            os.path.dirname(hdr), cf, "-o", binf],
                           capture_output=True, text=True)
        check(r.returncode == 0, "scroll_rect_math.h compiles with zig cc")
        if r.returncode == 0:
            rr = subprocess.run([binf], capture_output=True, text=True)
            check(rr.returncode == 0 and "SCROLL_MATH_OK" in rr.stdout,
                  "scroll_rect clamp/shift/fill buffers match reference")


# ------------------------------------------------------------------ 5
def test_addons():
    print("[5] addons.c LOW MEM reclaim wait + error screen button wait")
    ah = read(os.path.join(MAIN, "addons.h"))
    check("#define ADDON_SCRIPT_MAX (512 * 1024)" in ah, "ADDON_SCRIPT_MAX is 512 KiB (2.2.11)")
    ac = read(os.path.join(MAIN, "addons.c"))
    check("#define ADDON_RECLAIM_WAIT_MS 400u" in ac,
          "ADDON_RECLAIM_WAIT_MS 400")
    run = fn_body(ac, "bool addons_run_path(const char *path)")
    check("if (s_task_ran)" in run and "!s_task_live" in run and
          "heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL |" in run and
          "ADDON_RECLAIM_WAIT_MS" in run,
          "addons_run_path waits <=400 ms for the previous task + >=16 KB block")
    check("ADDON_STACK_BYTES" in run and "ADDON_STACK_FALLBACK" in run and
          "ADDON_STACK_MIN" in run, "16 -> 12 -> 10 KB stack ladder kept")
    check("LOW MEM: task (16K need, free %u, blk %u)" in run,
          "honest LOW MEM message reports free + largest block")
    check("s_task_live = false;" in fn_body(ac, "static void app_task(void *arg)"),
          "app_task marks s_task_live false before vTaskDelete(NULL)")
    # 2.2.5: the blocking add-on error card (which broke on s_app_exit and
    # vanished in 0 ms) is gone; errors go to the non-fatal HMI_ERROR screen.
    check("addons_error_screen" not in ac,
          "2.2.5: blocking addons_error_screen removed (no s_app_exit discard)")
    check("s_app_error = true;" in fn_body(ac, "static void app_task(void *arg)"),
          "app_task records s_app_error and finishes for the main loop")
    check("#define ADDON_ERR_MAX 160" in ac and "heap_caps_malloc(ADDON_ERR_MAX" in ac,
          "addons.c error text is a 160 B PSRAM buffer (no internal .bss)")
    ue = read(os.path.join(MAIN, "ui", "ui_error.c"))
    check("void ui_error_show(const char *source, const char *msg)" in ue and
          "s_hmi = HMI_ERROR;" in ue, "ui_error.c exposes ui_error_show -> HMI_ERROR")
    check('tr("Press button to return to radio")' in ue, "error screen hint tells user to press (2.2.11)")
    check("1800u" not in ue and "150000u" not in ue and "vTaskDelay" not in ue and
          "toast(" not in ue,
          "error screen has no auto-dismiss / timeout (button press only)")
    check("void ui_error_dismiss(void)" in ue and "page_radio();" in ue,
          "ui_error_dismiss returns to the radio screen (audio keeps playing)")
    mc = read(os.path.join(MAIN, "main.c"))
    done = fn_body(mc, "void app_main(void)")
    check("ui_error_show(\"ADD-ON ERROR\", addons_last_error())" in done and
          "addon_err[80]" not in done,
          "main.c shows add-on errors on HMI_ERROR without 80 B truncation")
    check("crash_report_screen" in mc, "boot crash_report_screen stays untouched")
    ic = read(os.path.join(MAIN, "input.c"))
    check("if (s_hmi == HMI_ERROR)" in ic and "ui_error_dismiss();" in ic,
          "input.c: fresh button press dismisses HMI_ERROR")
    ah = read(os.path.join(MAIN, "app.h"))
    check("HMI_ERROR" in ah, "app.h defines HMI_ERROR")


# ------------------------------------------------------------------ 6
def test_fm_stereo():
    print("[6] FM Stereo row restored")
    sh = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    radio = re.search(r"static const sh_entry_t R_RADIO\[\] = \{(.*?)\};", sh, re.S).group(1)
    check('ITEMR("FM Stereo", "Force mono / stereo", SH_TGL, TG_STEREO, REQ_FM)' in radio,
          "R_RADIO has FM Stereo toggle (TG_STEREO, REQ_FM)")
    check("case TG_STEREO:" in sh and "entry_toggle_on" in sh,
          "TG_STEREO read/toggle wiring present")


# ------------------------------------------------------------------ 7
def test_flags():
    print("[7] PT / BR flags")
    f = read(os.path.join(MAIN, "ui", "ui_flags.h"))
    for code in ("PT", "BR"):
        m = re.search(r"static const char \*const UI_FLAG_" + code +
                      r"\[UI_FLAG_H\] = \{(.*?)\};", f, re.S)
        check(m is not None, "UI_FLAG_%s defined" % code)
        if m:
            rows = re.findall(r'"([^"]*)"', m.group(1))
            check(len(rows) == 16 and all(len(r) == 24 for r in rows),
                  "UI_FLAG_%s is 16 rows x 24 columns" % code)
            check(all(set(r) <= set("wkrnbgy.") for r in rows),
                  "UI_FLAG_%s uses palette chars only" % code)
        check('{ "%s", UI_FLAG_%s }' % (code, code) in f,
              "UI_FLAGS lookup includes %s" % code)
    check(f.count('{ "') >= 12, "UI_FLAGS has 12 flags (10 + PT + BR)")
    gen = read(os.path.join(V2, "tools", "gen-flags.py"))
    check("def flag_pt()" in gen and "def flag_br()" in gen and
          "('PT', flag_pt)" in gen and "('BR', flag_br)" in gen,
          "tools/gen-flags.py updated for PT/BR")


# ------------------------------------------------------------------ 8
def test_about_and_version():
    print("[8] About page 2/4 credit line + copyright + version 2.2.11")
    misc = read(os.path.join(MAIN, "ui", "ui_misc.c"))
    p1 = misc[misc.find("} else if (page == 1) {"):misc.find("} else if (page == 3) {")]
    check(CREDIT_LINE in p1, "About page 2/4 (page==1) has the approved credit line")
    check("DISPLAY_FONT_TINY, UI_ACC_HI, UI_PANEL" in p1, "credit line drawn TINY on panel")
    # layout fit: TINY glyph advance from aafont_data.h
    af = read(os.path.join(V2, "components", "display", "aafont_data.h"))
    cps = re.search(r"static const uint16_t k_cp_tiny\[\] = \{(.*?)\};", af, re.S).group(1)
    gl = re.search(r"static const aaglyph_t k_glyph_tiny\[\] = \{(.*?)\};", af, re.S).group(1)
    cp_list = [int(x.strip().rstrip("u"), 0) for x in cps.split(",") if x.strip()]
    glyphs = re.findall(r"\{(\d+)u,\s*(\d+),\s*(\d+),\s*(-?\d+),\s*(-?\d+),\s*(\d+)\}", gl)
    adv = {cp: int(g[5]) for cp, g in zip(cp_list, glyphs)}
    width = sum(adv.get(ord(ch), 16) for ch in CREDIT_LINE)
    check(width <= 300, "credit line width %d px fits inside 308 px panel" % width)
    check(width <= 308, "credit line centered with margin")
    check("140, \"Co-crafted" in p1 or ("140" in p1 and CREDIT_LINE in p1),
          "credit line at y=140 (TINY 10 px ends y=150 <= panel bottom 152)")

    check('"MIT - miniradio Contributors & FoxClover"' in misc,
          "About Licenses page credits miniradio Contributors & FoxClover")
    webui = read(os.path.join(MAIN, "web_ui.h"))
    webc = read(os.path.join(MAIN, "web.c"))
    webu = read(os.path.join(MAIN, "ui", "ui_web.c"))
    for label, src in (("web_ui.h", webui), ("web.c", webc), ("ui_web.c", webu)):
        check("miniradio Contributors &amp; FoxClover" in src,
              "%s user-facing copyright is miniradio Contributors & FoxClover" % label)
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.11")' in cm and "project(foxclover VERSION 2.2.11)" in cm,
          "CMake version 2.2.11")
    check('#define WEB_UI_VERSION "2.2.11"' in webc, "WEB_UI_VERSION 2.2.11")
    check("<span class='fver'>2.2.11</span>" in webui and
          "<span class='v'>2.2.11</span>" in webui, "web_ui.h shows 2.2.11")
    check("#include \"ui_editor_page.h\"" in webu, "ui_web.c serves the built-in editor (ui_editor_page.h)")
    # single exception audit in firmware/docs/examples
    hits = []
    for base in (MAIN, os.path.join(V2, "docs"), ROOT, os.path.join(ROOT, "example-addons"),
                 os.path.join(ROOT, "example-lang-packs")):
        if base == ROOT:
            files = [os.path.join(ROOT, "README.md"), os.path.join(ROOT, "README.ko.md")]
        else:
            files = []
            for dp, dn, fn in os.walk(base):
                dn[:] = [d for d in dn if d not in ("build", "test", "managed_components", "__pycache__")]
                files += [os.path.join(dp, f) for f in fn
                          if f.endswith((".c", ".cpp", ".h", ".md"))]
        for p in files:
            if os.path.abspath(p) == os.path.abspath(__file__):
                continue
            txt = read(p)
            if CREDIT_LINE in txt:
                hits.append(os.path.relpath(p, ROOT))
    check(hits == [os.path.join("v2", "main", "ui", "ui_misc.c")],
          "credit line exists ONLY in ui_misc.c About page (%s)" % hits)
    bad_words = ["Pick" + "le", "Cl" + "aude", "Chat" + "G" + "PT", "Open" + "A" + "I",
                 "\ubc30\uc131\uc9c4", "i" + "OS", "One" + " UI"]
    bad_hits = []
    for base in (MAIN, os.path.join(V2, "docs"), os.path.join(ROOT, "example-addons"),
                 os.path.join(ROOT, "example-lang-packs")):
        for dp, dn, fn in os.walk(base):
            dn[:] = [d for d in dn if d not in ("build", "__pycache__")]
            for f in fn:
                if not f.endswith((".c", ".cpp", ".h", ".md")):
                    continue
                p = os.path.join(dp, f)
                txt = read(p)
                if CREDIT_LINE in txt:
                    txt = txt.replace(CREDIT_LINE, "")
                for w in bad_words:
                    if w in txt:
                        bad_hits.append((os.path.relpath(p, ROOT), w))
    for rel in ("README.md", "README.ko.md"):
        txt = read(os.path.join(ROOT, rel))
        for w in bad_words:
            if w in txt:
                bad_hits.append((rel, w))
    check(not bad_hits, "no forbidden vendor/name/OS words outside the About line (%s)" % bad_hits[:4])


# ------------------------------------------------------------------ 9
def test_lua_apis():
    print("[9] Lua limits + new mr.* APIs + adc_sample theory harness")
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    check("#define LUA_MEM_LIMIT (2048u * 1024u)" in lua, "LUA_MEM_LIMIT 2 MiB (2.2.11)")
    check("if (cap > 65536) { cap = 65536; }" in lua, "mr.http_get max 65536")
    check(".timeout_ms = 10000," in lua, "mr.http_get timeout 10000 ms")
    hg = fn_body(lua, "static int l_http_get(lua_State *L)")
    check("heap_caps_malloc((size_t)cap + 1, MALLOC_CAP_SPIRAM)" in hg and
          hg.count("heap_caps_free(buf)") >= 3, "http_get body allocated in PSRAM and freed on every path")
    regs = {
        "scroll_rect": "l_scroll_rect", "text_w": "l_text_w",
        "get_lang": "l_get_lang", "get_band_range": "l_get_band_range",
        "get_location": "l_get_location", "get_solar": "l_get_solar",
        "adc_sample": "l_adc_sample",
    }
    for api, fn in regs.items():
        check('{"%s", %s}' % (api, fn) in lua, "mr.%s registered -> %s" % (api, fn))
    gl = fn_body(lua, "static int l_get_lang(lua_State *L)")
    check("lang_code()" in gl, "mr.get_lang returns lang_code()")
    gb = fn_body(lua, "static int l_get_band_range(lua_State *L)")
    check("band_table[idx].min_hz" in gb and "band_table[idx].max_hz" in gb and
          "band_table[idx].step_hz" in gb, "mr.get_band_range returns min/max/step Hz")
    gloc = fn_body(lua, "static int l_get_location(lua_State *L)")
    check("weather_lat()" in gloc and "weather_lon()" in gloc and "s_weather_location" in gloc and
          '"lat"' in gloc and '"lon"' in gloc and '"name"' in gloc,
          "mr.get_location returns {lat,lon,name} from weather location")
    gs = fn_body(lua, "static int l_get_solar(lua_State *L)")
    for fld in ('"sfi"', '"kp"', '"r"', '"s"', '"g"', '"pm10"', '"pm25"', '"ok"'):
        check(fld in gs, "mr.get_solar field %s" % fld)
    check("wifi_on" not in gs and "solar_kick" not in gs and "solar_poll" not in gs,
          "mr.get_solar never turns on Wi-Fi or fetches")
    adc = fn_body(lua, "static int l_adc_sample(lua_State *L)")
    check("EXPERIMENTAL / UNVERIFIED on hardware" in lua, "adc_sample marked EXPERIMENTAL / UNVERIFIED")
    check("if (!ctx(L)->root)" in adc and "deny_root(L, \"adc_sample\")" in adc,
          "mr.adc_sample is Root-only")
    check("adc_sample_plan(pin, count, rate," in adc and "s_wifi_mode != 0" in adc,
          "mr.adc_sample rejects Wi-Fi conflict via adc_sample_plan")
    check("MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT" in adc and "heap_caps_free(buf)" in adc,
          "adc_sample buffer is PSRAM-bounded and freed")
    check("taskYIELD();" in adc and "addons_exit_requested()" in adc,
          "adc_sample yields and honours add-on exit")

    zig = zig_path()
    if not zig:
        print("  note - zig cc not found: adc theory harness skipped")
        return
    csrc = r'''
#include <stdio.h>
#include <string.h>
#include "adc_theory.h"
int main(void) {
    int ok = 1;
    adc_sample_plan_t p;
    p = adc_sample_plan(11, 256, 8000, true);
    ok &= !p.ok && p.err && strstr(p.err, "wifi active");
    ok &= !adc_sample_plan(10, 256, 8000, false).ok;
    ok &= !adc_sample_plan(15, 256, 8000, false).ok;
    ok &= !adc_sample_plan(22, 256, 8000, false).ok;
    ok &= adc_sample_plan(11, 256, 8000, false).ok;
    ok &= adc_sample_plan(14, 256, 8000, false).ok;
    p = adc_sample_plan(11, 1, 10, false);
    ok &= p.ok && p.count == 16 && p.rate_hz == 100 && p.bytes == 32;
    p = adc_sample_plan(11, 5000, 99999, false);
    ok &= p.ok && p.count == 1024 && p.rate_hz == 20000 && p.bytes == 2048;
    p = adc_sample_plan(11, 1024, 100, false);
    ok &= p.ok && p.count == 100 && p.rate_hz == 100 && p.bytes == 200;
    p = adc_sample_plan(11, 256, 8000, false);
    ok &= p.ok && p.count == 256 && p.bytes == 512;
    ok &= adc_sample_plan(11, 1000, 1000, false).count == 1000;
    printf(ok ? "ADC_THEORY_OK\n" : "ADC_THEORY_FAIL\n");
    return ok ? 0 : 1;
}
'''
    with tempfile.TemporaryDirectory() as td:
        cf = os.path.join(td, "adc.c")
        binf = os.path.join(td, "adc")
        open(cf, "w").write(csrc)
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-I", MAIN, cf, "-o", binf],
                           capture_output=True, text=True)
        check(r.returncode == 0, "adc_theory.h compiles with zig cc")
        if r.returncode == 0:
            rr = subprocess.run([binf], capture_output=True, text=True)
            check(rr.returncode == 0 and "ADC_THEORY_OK" in rr.stdout,
                  "adc_sample clamp/wifi-reject/bounds harness passes")


# ------------------------------------------------------------------ 10
def test_docs():
    print("[10] docs/lua-api.md + example-lang-packs + example-addons guides")
    doc = read(os.path.join(V2, "docs", "lua-api.md"))
    check(doc.startswith("# FoxClover v2.2.11"), "lua-api.md title is FoxClover v2.2.11")
    for token in ("128 KiB", "1 MiB", "65536", "10초", "512개 / 8,192자",
                  "16 KiB, 실패 시 12 KiB → 10 KiB", "example-lang-packs/GUIDE.ko.md"):
        check(token in doc, "lua-api.md mentions %r" % token)
    for api in ("mr.scroll_rect", "mr.text_w", "mr.get_lang", "mr.get_band_range",
                "mr.get_location", "mr.get_solar", "mr.adc_sample"):
        check(api in doc, "lua-api.md documents %s" % api)
    check("EXPERIMENTAL / UNVERIFIED on hardware (theory test only)" in doc,
          "lua-api.md labels adc_sample unverified")
    check("EN · KO · RU · DE · PT" in doc or "`en` · `ko` · `ru` · `de` · `pt`" in doc,
          "lua-api.md lists five built-in languages")

    lp = os.path.join(ROOT, "example-lang-packs")
    for fn in ("GUIDE.md", "GUIDE.ko.md", "ko.lua"):
        check(os.path.exists(os.path.join(lp, fn)), "example-lang-packs/%s exists" % fn)
    g = read(os.path.join(lp, "GUIDE.ko.md"))
    for token in ("MAX_STR", "256", "KEY_LEN", "64", "VAL_LEN", "96",
                  "KR", "GB", "US", "JP", "CN", "DE", "FR", "IT", "ES", "RU", "PT", "BR",
                  "라틴-1", "키릴", "16×16"):
        check(token in g, "GUIDE.ko.md mentions %s" % token)
    check("일본어 가나·한자" in g and "빈 네모" in g,
          "GUIDE.ko.md explains missing Japanese/Chinese glyphs")
    ge = read(os.path.join(lp, "GUIDE.md"))
    check("Not built in" in ge and "Latin-1" in ge and "256" in ge,
          "GUIDE.md covers limits and character sets")
    ko = read(os.path.join(lp, "ko.lua"))
    check(ko.startswith("-- @lang ko\n-- @name 한국어\n-- @flag KR"),
          "ko.lua has the -- @lang/-- @name/-- @flag header")
    ko_pairs = re.findall(r'^\s*\["((?:[^"\\]|\\.)*)"\] = "((?:[^"\\]|\\.)*)",$', ko, re.M)
    _, arrs = kv_arrays()
    kr_keys = [k for k, v in arrs["KR"]]
    check(len(ko_pairs) == len(kr_keys) and [k for k, v in ko_pairs] == kr_keys,
          "ko.lua keys match the built-in KR[] keys in order (%d)" % len(ko_pairs))

    # example-addons guides: third-party test findings folded in, 2.2.2 limits
    for fn, needles in (
        ("GUIDE.ko.md", ["valid", "전체 화면", "mr.flush()", "512", "8,192",
                         "128 KiB", "1 MiB", "64 KiB", "10초", "192"]),
        ("GUIDE.md", ["valid", "whole screen", "mr.flush()", "512", "8,192",
                      "128 KiB", "1 MiB", "64 KiB", "10 s", "192"]),
    ):
        txt = read(os.path.join(ROOT, "example-addons", fn))
        for n in needles:
            check(n in txt, "example-addons/%s mentions %r" % (fn, n))
        check(("2.2." + "3") not in txt and "road" + "map" not in txt.lower(),
              "example-addons/%s has no future-plan or next-version talk" % fn)
        for w in ("Pick" + "le", "Cl" + "aude", "Open" + "A" + "I", "\ubc30\uc131\uc9c4"):
            check(w not in txt, "example-addons/%s has no forbidden word %r" % (fn, w))


def main():
    test_weather_coords()
    test_save_guard()
    test_lang()
    test_display()
    test_addons()
    test_fm_stereo()
    test_flags()
    test_about_and_version()
    test_lua_apis()
    test_docs()
    if FAILS:
        print("\nFAILED %d check(s)" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        return 1
    print("\nALL FOXCLOVER 2.2.2 CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
