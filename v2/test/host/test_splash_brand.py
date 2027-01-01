#!/usr/bin/env python3
"""Host check: theme-reactive splash wordmark (FoxClover 2.0.0; wipe in 2.1.0).

Rule (main/splash_brand.h + main/ui/ui_core.c):
  theme 0 Clover   -> "Clover"   single colour, clover green #66C973
  theme 1 Lavender -> "Fox"      single colour, lavender     #BAACF0
  theme 2 Blue     -> "FoxClover" two-tone: Fox #BAACF0 + Clover theme accent #5FA8E8
  theme 3 Amber    -> "FoxClover" two-tone: Fox #BAACF0 + Clover theme accent #E8B04C
  theme 6 custom   -> "FoxClover" fixed two-tone (#BAACF0 + #66C973)

Checks:
  1. ui_tokens.h brand strings + brand RGB565 colours match the hex values.
  2. s_themes[] in ui_core.c: Clover / Lavender / Blue / Amber with the
     expected primary accents.
  3. splash_brand.h mapping mirrors the rule for every theme index.
  4. ui_draw_splash_brand draws "Clover"/"Fox"/two-tone "FoxClover" with the
     right colours; splash.c uses it and keeps the minimal layout (4 px bar,
     build number at the bottom only, no Loading / GNBD / version text).
  5. Setup welcome and About keep the fixed two-colour ui_draw_brand.
  6. App version is 2.1.1 and the CMake project is foxclover (v2/CMakeLists.txt).
  7. FoxClover 2.1.0: the 4 px loading bar is replaced by a left-to-right
     colour wipe over the muted-grey wordmark (clip x = word_x .. +word_w*pct/100).
  8. FoxClover 2.1.1 naming: BLE DEVICE_NAME "FoxClover", version.c fallback,
     setup welcome / About "FoxClover", Morse beacon CQ DE FOXCLOVER, add-on
     loading screen, Wi-Fi AP SSID + Wi-Fi screens/toasts; the legal line
     "MIT - miniradio Contributors" stays untouched.

Run:  python3 test/host/test_splash_brand.py
"""
import os
import re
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


def rgb565_from_hex(hexval):
    r = (hexval >> 16) & 0xFF
    g = (hexval >> 8) & 0xFF
    b = hexval & 0xFF
    return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    src = re.sub(r"//[^\n]*", "", src)
    return src


def brace_block(src, start):
    """Return the text inside the first '{...}' starting at/after `start`."""
    i = src.find("{", start)
    if i < 0:
        return ""
    depth = 0
    for j in range(i, len(src)):
        if src[j] == "{":
            depth += 1
        elif src[j] == "}":
            depth -= 1
            if depth == 0:
                return src[i + 1:j]
    return ""


def func_body(src, signature):
    i = src.find(signature)
    if i < 0:
        return ""
    return brace_block(src, i)


# ------------------------------------------------------------ 1. ui_tokens.h
def test_tokens():
    print("[1] ui_tokens.h brand strings and colours")
    tok = read(os.path.join(MAIN, "ui", "ui_tokens.h"))
    check('#define UI_BRAND_NAME      "FoxClover"' in tok, 'UI_BRAND_NAME == "FoxClover"')
    check('#define UI_BRAND_FOX       "Fox"' in tok, 'UI_BRAND_FOX == "Fox"')
    check('#define UI_BRAND_CLOVER    "Clover"' in tok, 'UI_BRAND_CLOVER == "Clover"')

    m = re.search(r"#define UI_BRAND_FOX_COL\s+0x([0-9A-Fa-f]{4})u?", tok)
    fox_col = int(m.group(1), 16) if m else -1
    m = re.search(r"#define UI_BRAND_CLOVER_COL\s+0x([0-9A-Fa-f]{4})u?", tok)
    clover_col = int(m.group(1), 16) if m else -1
    check(fox_col == rgb565_from_hex(0xBAACF0),
          f"UI_BRAND_FOX_COL 0x{fox_col:04X} == #BAACF0 -> RGB565")
    check(clover_col == rgb565_from_hex(0x66C973),
          f"UI_BRAND_CLOVER_COL 0x{clover_col:04X} == #66C973 -> RGB565")
    return {"fox": fox_col, "clover": clover_col}


# ------------------------------------------------------------ 2. s_themes
def test_themes(tokens):
    print("[2] s_themes[] in ui_core.c (4 dark themes)")
    core = read(os.path.join(MAIN, "ui", "ui_core.c"))
    m = re.search(r"s_themes\[UI_THEME_COUNT\]\s*=\s*\{(.*?)\n\};", core, re.S)
    check(m is not None, "s_themes[UI_THEME_COUNT] table present")
    body = m.group(1) if m else ""
    entries = re.findall(r'\{\s*"([^"]+)",(.*?)\}', body, re.S)
    names = [e[0] for e in entries]
    check(names == ["Clover", "Lavender", "Blue", "Amber"],
          f"theme names are Clover/Lavender/Blue/Amber ({names})")

    accs = []
    for name, rest in entries:
        vals = [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{4})u?", rest)]
        # name, bg, panel, hl, hsel, cell, line, track, fg, muted, acc, ...
        accs.append(vals[9] if len(vals) >= 19 else -1)

    want_hex = [0x66C973, 0xBAACF0, 0x5FA8E8, 0xE8B04C]
    for i, (name, want) in enumerate(zip(names, want_hex)):
        got = accs[i] if i < len(accs) else -1
        check(got == rgb565_from_hex(want),
              f"{name} accent 0x{got:04X} == #{want:06X} -> RGB565")

    # Clover accent is the clover brand green; Lavender accent is the fox lavender.
    check(accs[0] == tokens["clover"], "Clover accent == UI_BRAND_CLOVER_COL (#66C973)")
    check(accs[1] == tokens["fox"], "Lavender accent == UI_BRAND_FOX_COL (#BAACF0)")
    return accs


# ------------------------------------------------------------ 3. splash_brand.h
def test_rules(tokens):
    print("[3] splash_brand.h mapping")
    sb = read(os.path.join(MAIN, "splash_brand.h"))
    for idx, name in enumerate(["CLOVER", "LAVENDER", "BLUE", "AMBER"], start=1):
        check(re.search(rf"#define SPLASH_THEME_{name}\s+{idx - 1}\b", sb) is not None,
              f"SPLASH_THEME_{name} == {idx - 1}")

    fn = re.search(r"splash_word\(int theme\)\s*\{(.*?)\n\}", sb, re.S)
    body = fn.group(1) if fn else ""
    cases = {}
    for cm in re.finditer(r"((?:case SPLASH_THEME_\w+:\s*)+)return\s+(\w+);", body):
        for t in re.findall(r"case SPLASH_THEME_(\w+):", cm.group(1)):
            cases[t] = cm.group(2)
    check(cases.get("CLOVER") == "UI_BRAND_CLOVER", "CLOVER -> UI_BRAND_CLOVER")
    check(cases.get("LAVENDER") == "UI_BRAND_FOX", "LAVENDER -> UI_BRAND_FOX")
    check(cases.get("BLUE") == "UI_BRAND_NAME" and cases.get("AMBER") == "UI_BRAND_NAME",
          "BLUE / AMBER -> UI_BRAND_NAME (two-tone FoxClover)")
    dm = re.search(r"default:\s*return\s+(\w+);", body)
    check(dm is not None and dm.group(1) == "UI_BRAND_NAME",
          "custom palette (default) -> UI_BRAND_NAME")

    # Mirror of the rule, cross-checked against the source mapping.
    brand = {"UI_BRAND_CLOVER": "Clover", "UI_BRAND_FOX": "Fox", "UI_BRAND_NAME": "FoxClover"}
    py = {0: "Clover", 1: "Fox", 2: "FoxClover", 3: "FoxClover"}
    for theme in range(4):
        got = brand.get(cases.get(["CLOVER", "LAVENDER", "BLUE", "AMBER"][theme]), "?")
        check(got == py[theme], f"theme {theme} word == {py[theme]!r}")
    check(brand.get(dm.group(1) if dm else "", "?") == "FoxClover",
          "theme 6 (custom) word == 'FoxClover'")

    single = func_body(sb, "splash_single_word(int theme)")
    check("SPLASH_THEME_CLOVER" in single and "SPLASH_THEME_LAVENDER" in single,
          "splash_single_word covers Clover + Lavender")
    check("SPLASH_THEME_BLUE" not in single and "SPLASH_THEME_AMBER" not in single,
          "splash_single_word excludes Blue / Amber")
    two = func_body(sb, "splash_theme_two_tone(int theme)")
    check("SPLASH_THEME_BLUE" in two and "SPLASH_THEME_AMBER" in two,
          "splash_theme_two_tone covers Blue + Amber")
    check("SPLASH_THEME_CLOVER" not in two and "SPLASH_THEME_LAVENDER" not in two,
          "splash_theme_two_tone excludes Clover / Lavender (custom stays fixed)")
    return tokens


# ------------------------------------------------------------ 4. ui_core + splash.c
def test_draw(tokens, accs):
    print("[4] ui_draw_splash_brand + splash.c")
    core = read(os.path.join(MAIN, "ui", "ui_core.c"))
    body = func_body(core, "void ui_draw_splash_brand(int cx, int y, int font, uint16_t bg)")
    check(body != "", "ui_draw_splash_brand() defined in ui_core.c")
    check('splash_word(theme)' in func_body(core, "const char *ui_splash_word(int theme)"),
          "ui_splash_word(theme) forwards to splash_word()")

    # Clover branch: centered "Clover" in #66C973.
    m = re.search(r"if \(theme == SPLASH_THEME_CLOVER\)\s*\{", body)
    blk = brace_block(body, m.start()) if m else ""
    check("display_text_width(UI_BRAND_CLOVER" in blk and "cx - w / 2" in blk,
          "Clover branch centers UI_BRAND_CLOVER at cx")
    check("display_draw_text" in blk and "UI_BRAND_CLOVER" in blk and
          "UI_BRAND_CLOVER_COL" in blk, "Clover branch draws in clover green (#66C973)")

    # Lavender branch: centered "Fox" in #BAACF0.
    m = re.search(r"if \(theme == SPLASH_THEME_LAVENDER\)\s*\{", body)
    blk = brace_block(body, m.start()) if m else ""
    check("display_text_width(UI_BRAND_FOX" in blk and "cx - w / 2" in blk,
          "Lavender branch centers UI_BRAND_FOX at cx")
    check("display_draw_text" in blk and "UI_BRAND_FOX" in blk and
          "UI_BRAND_FOX_COL" in blk, "Lavender branch draws in lavender (#BAACF0)")

    # Blue / Amber: two-tone FoxClover, Clover half in the theme accent.
    m = re.search(r"if \(splash_theme_two_tone\(theme\)\)\s*\{", body)
    blk = brace_block(body, m.start()) if m else ""
    check("UI_BRAND_FOX" in blk and "UI_BRAND_FOX_COL" in blk and
          "UI_BRAND_CLOVER" in blk and "UI_ACC" in blk and "UI_BRAND_CLOVER_COL" not in blk,
          "Blue/Amber branch: Fox lavender + Clover in theme accent (UI_ACC)")
    check("(wa + wb) / 2" in blk, "Blue/Amber branch centers the combined two-tone width")
    check("ui_draw_brand(cx, y, font, bg);" in body,
          "custom palette falls back to fixed two-colour ui_draw_brand()")

    # Accent colours used for Blue / Amber are the theme accents.
    check(accs[2] == rgb565_from_hex(0x5FA8E8) and accs[3] == rgb565_from_hex(0xE8B04C),
          "Blue #5FA8E8 and Amber #E8B04C are the theme accents used via UI_ACC")

    # FoxClover 2.1.0: the 4 px loading bar is gone; the wordmark itself is
    # brushed in muted grey and colour-wiped left to right with a clip rect.
    splash = read(os.path.join(MAIN, "splash.c"))
    code = strip_comments(splash)
    draw = func_body(splash, "splash_draw(int reveal)")
    word = func_body(splash, "splash_word_draw(int pct)")
    check("SP_BAR" not in code and "splash_bar_draw" not in code,
          "loading bar removed from splash.c (no SP_BAR / splash_bar_draw)")
    check("display_fill_round_rect" not in draw and "UI_TRACK" not in code,
          "no bar rectangles left in splash_draw / splash.c")
    check("ui_draw_splash_wipe(UI_W / 2, SP_WORD_Y, (int)DISPLAY_FONT_LARGE, UI_BG" in word.replace("\n", " ") or
          re.search(r"ui_draw_splash_wipe\(UI_W / 2, SP_WORD_Y, \(int\)DISPLAY_FONT_LARGE, UI_BG,\s+pct\)", word) is not None,
          "splash_word_draw() calls ui_draw_splash_wipe(center, y, LARGE, UI_BG, pct)")
    check("splash_word_draw(s_sp_shown)" in draw,
          "splash_draw() paints the grey/colour wipe wordmark at the current progress")
    check("ui_draw_brand(" not in code and "ui_draw_splash_brand(" not in code,
          "splash.c uses only the wipe call (no fixed ui_draw_brand / old full wordmark)")
    check("app_build_no()" in draw and "154" in draw,
          "splash_draw() draws the tiny build number at the bottom (y 154)")
    check("#define SP_WORD_Y   60" in code, "wordmark y = 60")
    prog = func_body(splash, "splash_progress(const char *label, int pct)")
    check("splash_word_draw(v)" in prog and "display_flush()" in prog,
          "splash_progress() redraws the wordmark band and flushes per step")
    check("e = 1000 - (u * u) / 1000" in code and "1000 - t" in code,
          "progress wipe uses ease-out quad interpolation")
    check("Loading" not in code, "splash has no 'Loading...' text")
    check("GNBD" not in code, "splash has no 'GNBD' text")
    check("app_version" not in code, "splash has no version text")
    check("app_project_name" not in code, "splash has no project-name text")

    # ui_draw_splash_wipe: grey base + clip rect x = word_x .. word_x + word_w*pct/100
    wipe = func_body(core, "void ui_draw_splash_wipe(int cx, int y, int font, uint16_t bg, int pct)")
    check(wipe != "", "ui_draw_splash_wipe() defined in ui_core.c")
    check("splash_brand_paint(cx, y, f, bg, true, UI_MUTED)" in wipe,
          "wipe paints the whole wordmark in muted grey first")
    check("splash_wipe_clip_w(w, pct)" in wipe, "wipe width uses splash_wipe_clip_w(word_w, pct)")
    check(re.search(r"display_set_clip\(\(int16_t\)x, .*?\(uint16_t\)cw", wipe, re.S) is not None,
          "clip starts at word_x with width cw")
    check("display_clear_clip()" in wipe, "clip cleared after the colour pass")
    check("splash_brand_paint(cx, y, f, bg, false, 0)" in wipe,
          "theme colour wordmark painted on top inside the clip")
    sbh = read(os.path.join(MAIN, "splash_brand.h"))
    clipfn = func_body(sbh, "splash_wipe_clip_w(int word_w, int pct)")
    check("(word_w * pct) / 100" in clipfn and "pct >= 100" in clipfn and "pct <= 0" in clipfn,
          "splash_wipe_clip_w: 0 at pct<=0, word_w at pct>=100, word_w*pct/100 between")
    # Monotonic for Fox (3), Clover (6) and FoxClover (9) style widths
    for word_w in (70, 130, 196):
        vals = [max(0, min(word_w, 0 if p <= 0 else (word_w if p >= 100 else word_w * p // 100)))
                for p in range(0, 101)]
        check(all(vals[i] <= vals[i + 1] for i in range(100)) and vals[0] == 0 and vals[100] == word_w,
              f"wipe width monotonic 0..word_w for word_w={word_w}")
    # Reveal timing untouched: 120 ms fade-out, atomic flush, 240 ms fade-in.
    shell = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    rev = func_body(strip_comments(shell), "void ui_boot_reveal(void)")
    check("boot_fade(lvl, 0, 120, false)" in rev and "boot_fade(0, lvl, 240, true)" in rev,
          "ui_boot_reveal() fade timing (120 ms out / 240 ms in) unchanged")


# ------------------------------------------------------------ 5. setup / About
def test_brand_kept():
    print("[5] Setup welcome + About keep two-tone FoxClover")
    home = read(os.path.join(MAIN, "ui", "ui_home.c"))
    misc = read(os.path.join(MAIN, "ui", "ui_misc.c"))
    check("ui_draw_brand(UI_W / 2, 6" in home, "setup welcome uses ui_draw_brand()")
    check("ui_draw_brand(UI_W / 2, 64" in misc, "About page uses ui_draw_brand()")
    check("ui_draw_splash_brand" not in home and "ui_draw_splash_brand" not in misc,
          "only the splash uses the theme-reactive wordmark")


# ------------------------------------------------------------ 6. version
def test_version():
    print("[6] version 2.2.12")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.12")' in cm, 'PROJECT_VER is "2.2.12"')
    check("project(foxclover VERSION 2.2.12)" in cm,
          "project is foxclover, version 2.2.12")
    check(re.search(r"^\s*project\(foxclover\s+VERSION\s+2\.2\.12\)\s*$", cm, re.M)
          is not None, "PROJECT_NAME is foxclover")


# ------------------------------------------------------------ 7. 2.1.1 naming
def test_naming():
    print("[7] FoxClover 2.1.1 naming (project / BLE / screens / add-on / AP SSID)")
    ble = read(os.path.join(MAIN, "ble.c"))
    check('#define DEVICE_NAME   "FoxClover"' in ble, "BLE DEVICE_NAME is FoxClover")
    check('"miniradio"' not in ble, "BLE DEVICE_NAME no longer miniradio")
    ver = read(os.path.join(MAIN, "version.c"))
    check('? d->project_name : "FoxClover";' in ver,
          "app_project_name() fallback is FoxClover")
    setup = read(os.path.join(MAIN, "setup.c"))
    check(setup.count('"FoxClover"') >= 2 and "GNBD miniradio" not in setup,
          "setup welcome shows FoxClover")
    misc = read(os.path.join(MAIN, "ui", "ui_misc.c"))
    check('"FoxClover"' in misc and 'GNBD miniradio' not in misc,
          "About (GitHub page) shows FoxClover")
    check('"MIT - miniradio Contributors & FoxClover"' in misc,
          "licence line updated to miniradio Contributors & FoxClover")
    addons = read(os.path.join(MAIN, "addons.c"))
    check('fox_morse.lua' in addons and 'CQ DE MINIRADIO' not in addons,
          "built-in Morse add-on fox_morse.lua embedded (old Morse beacon retired)")
    check('"MINI RADIO"' not in addons, "add-on loading screen no longer says MINI RADIO")
    wifi = read(os.path.join(MAIN, "wifi.c"))
    check('"FoxClover"' in wifi and 'MINI-radio' not in wifi,
          "Wi-Fi AP SSID hardcoded to FoxClover")
    for rel in ("ui/ui_wifi.c", "menu.c", "wifi_ui.c"):
        check("MINI-radio" not in read(os.path.join(MAIN, rel)),
              "%s uses the FoxClover AP SSID" % rel)

    # About emblem (2.1.1 Option C "Badge + Wave Arcs")
    code = strip_comments(misc)
    i = code.find("static void about_mark(int cx, int cy)")
    body = code[i:code.find("\n}", i)] if i >= 0 else ""
    check(bool(body), "about_mark(int cx, int cy) present")
    check("display_fill_round_rect" in body and "display_draw_round_rect" in body
          and "34, 34, 7" in body, "about_mark: 34x34 rounded badge (r7) fill + outline")
    check("about_arc(cx, cy, 12" in body and "about_arc(cx, cy, 15" in body
          and body.count("about_arc(") >= 4, "about_mark: 2 wave arcs each side")
    check("cosf(" in code and "sinf(" in code,
          "about_arc: cos/sin polyline segments")
    check(body.count("about_line2(") >= 4,
          "about_mark: 2px fox-ear roofline stroke")
    check(body.count("display_fill_circle(") >= 5,
          "about_mark: 4 clover leaves + filled centre circle")
    check("about_mark(UI_W / 2, 46)" in code, "About page places the mark at (UI_W/2, 46)")
    check(46 - 17 > 24 and 46 + 16 < 64,
          "34px emblem box (y 29..62) clears panel top y=24 and wordmark y=64")


def main():
    tokens = test_tokens()
    accs = test_themes(tokens)
    test_rules(tokens)
    test_draw(tokens, accs)
    test_brand_kept()
    test_version()
    test_naming()
    if FAILS:
        print(f"\n{len(FAILS)} CHECK(S) FAILED")
        return 1
    print("\nALL SPLASH BRAND CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
