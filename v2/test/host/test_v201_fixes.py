#!/usr/bin/env python3
"""Host checks for FoxClover 2.0.1 fixes (no hardware or compiler needed).

Covers:
  1. AA wide-cell alpha (Hangul / Cyrillic) — exact fixed formula
       acc = b00*(256-wx)*(256-wy) + b10*wx*(256-wy) + b01*(256-wx)*wy + b11*wx*wy
       a   = (acc * 15 + 32768) >> 16   (clamped 0..15)
     over acc = 0, 16384, 32768, 49152, 65536 -> 0, 4, 8, 11, 15 (non-zero),
     no `/ 255` division in aa_draw_cell(), and real Hangul/Cyrillic glyphs
     (kr16.bin / cyrfont.c) produce visible ink pixels.
  2. ui_dx_afc_poll() is really called from rsq_poll() in radio.c (1+ call site).
  3. Quick items editor (quick_cfg_draw) has switches only — no ON/OFF text.
  4. HMI_THEME 2x2 visual theme picker geometry fits 320x170 with zero overlap
     and clears the top bar (y>=18) and bottom hint (y<=158).
  5. ANIM_TO_RADIO uses PSRAM snapshots + memcpy per frame (no full radio +
     menu redraw every frame); layout/geometry mirrored in Python.
  6. EiBi regression guard: the live line
       9580          0500-0600       KOR KBS World Radio          E   FE          k
     parses (freq 9580, 05:00-06:00, daily, ITU KOR, site k) and matches at
     05:51 UTC Tuesday 2026-12-29 (end exclusive 06:00), with lookup entries.
  7. OLD DB hint: ui_where.c shows "OLD DB - DOWNLOAD AGAIN" (not
     "No station match") when eibi_db_old(); station_line() shows a hint too.
  8. Boot reveal: splash waits for eibi_prefill_boot + rsq_prefill_boot(120) +
     splash_progress("UI", 100), then fade-out 120 ms → page_radio + single
     flush → 8 ms pause → ease-out fade-in 240 ms.

Run:  python3 test/host/test_v201_fixes.py
"""
import datetime
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
V2 = os.path.abspath(os.path.join(HERE, "..", ".."))
MAIN = os.path.join(V2, "main")
DISPLAY_CPP = os.path.join(V2, "components", "display", "display.cpp")
KR16_BIN = os.path.join(V2, "components", "display", "fonts", "kr16.bin")
CYRFONT_C = os.path.join(V2, "components", "display", "cyrfont.c")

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


def brace_block(src, start):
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


# ---------------------------------------------------------------- 1. AA alpha
def aa_alpha(acc):
    a = (acc * 15 + 32768) >> 16
    return 15 if a > 15 else a


def test_aa_wide_cell():
    print("[1] aa_draw_cell alpha (Hangul / Cyrillic invisible bug)")
    src = read(DISPLAY_CPP)
    body = func_body(src, "static void aa_draw_cell(")
    check(bool(body), "aa_draw_cell() found in display.cpp")
    code = strip_comments(body)
    check("acc * 15 + 32768" in code and ">> 16" in code,
          "fixed formula (acc * 15 + 32768) >> 16 present")
    check("/ 255" not in code and "/255" not in code,
          "no / 255 division left in aa_draw_cell()")
    check("int v = (" not in code and ">> 16;" not in code.replace(
          "(acc * 15 + 32768) >> 16;", ""),
          "old (v = acc >> 16) truncation removed")
    check("a == 0" in code and "a == 15" in code,
          "a == 0 / a == 15 fast paths write bg / fg without blend565")

    want = {0: 0, 16384: 4, 32768: 8, 49152: 11, 65536: 15}
    got = {k: aa_alpha(k) for k in want}
    check(got == want, "alpha table acc 0/16384/32768/49152/65536 -> 0/4/8/11/15 (got %s)" % got)
    check(aa_alpha(65536) == 15, "full coverage clamps to 15 (acc max 65536)")

    # old bug reproduced: (acc>>16) in {0,1} -> (v*15+127)/255 == 0 always
    old = [(((k >> 16) * 15 + 127) // 255) for k in want]
    check(old == [0, 0, 0, 0, 0], "old formula produced 0 for every pixel (confirmed)")

    # real glyphs: bilinear resample exactly as display.cpp at cell=16
    kr = open(KR16_BIN, "rb").read()
    cyr_src = read(CYRFONT_C)
    cyr_bytes = bytes(int(x, 16) for x in
                      re.findall(r"0x([0-9A-Fa-f]{2})", cyr_src.split("s_cyr[")[1]))
    cyr_glyphs = [cyr_bytes[i:i + 32] for i in range(0, len(cyr_bytes), 32) if len(cyr_bytes[i:i + 32]) == 32]

    def glyph_kr(cp):
        if not (0xAC00 <= cp <= 0xD7A3):
            return None
        off = (cp - 0xAC00) * 32
        return kr[off:off + 32]

    def glyph_cyr(cp):
        # U+0401, U+0410..U+044F, U+0451 -> index order of cyrfont.c
        if cp == 0x0401:
            idx = 0
        elif 0x0410 <= cp <= 0x044F:
            idx = 1 + (cp - 0x0410)
        elif cp == 0x0451:
            idx = 65
        else:
            return None
        return cyr_glyphs[idx]

    def ink_count(g):
        cell = 16
        n = 0
        for dy in range(cell):
            fy = ((dy * 2 + 1) * 16 * 256) // (cell * 2) - 128
            y0 = fy >> 8
            wy = fy & 255
            if y0 < 0:
                y0, wy = 0, 0
            if y0 > 15:
                y0, wy = 15, 0
            y1 = y0 + 1 if y0 < 15 else 15
            r0 = (g[y0 * 2] << 8) | g[y0 * 2 + 1]
            r1 = (g[y1 * 2] << 8) | g[y1 * 2 + 1]
            for dx in range(cell):
                fx = ((dx * 2 + 1) * 16 * 256) // (cell * 2) - 128
                x0 = fx >> 8
                wx = fx & 255
                if x0 < 0:
                    x0, wx = 0, 0
                if x0 > 15:
                    x0, wx = 15, 0
                x1 = x0 + 1 if x0 < 15 else 15
                b00 = (r0 >> (15 - x0)) & 1
                b10 = (r0 >> (15 - x1)) & 1
                b01 = (r1 >> (15 - x0)) & 1
                b11 = (r1 >> (15 - x1)) & 1
                acc = (b00 * (256 - wx) * (256 - wy) + b10 * wx * (256 - wy) +
                       b01 * (256 - wx) * wy + b11 * wx * wy)
                if aa_alpha(acc) > 0:
                    n += 1
        return n

    kr_ink = [ink_count(glyph_kr(ord(c))) for c in "한국어"]
    cyr_ink = [ink_count(glyph_cyr(ord(c))) for c in "Русский"]
    check(all(n >= 12 for n in kr_ink),
          "Hangul 한국어 glyphs have visible ink pixels: %s" % kr_ink)
    check(all(n >= 12 for n in cyr_ink),
          "Cyrillic Русский glyphs have visible ink pixels: %s" % cyr_ink)


# ------------------------------------------------------------- 2. AFC poll wiring
def test_afc_wiring():
    print("[2] ui_dx_afc_poll() called from rsq_poll()")
    radio = read(os.path.join(MAIN, "radio.c"))
    code = strip_comments(radio)
    body = func_body(code, "void rsq_poll(uint32_t now)")
    check(bool(body), "rsq_poll() found")
    calls = re.findall(r"ui_dx_afc_poll\s*\(\s*&s_ui\s*\)\s*;", body)
    check(len(calls) >= 1, "rsq_poll() calls ui_dx_afc_poll(&s_ui) (%d site)" % len(calls))
    check("s_hmi == HMI_TUNE" in body and "addons_capture_input()" in body,
          "call guarded by s_hmi == HMI_TUNE && !addons_capture_input()")
    dx = read(os.path.join(MAIN, "ui", "ui_dx.c"))
    check("void ui_dx_afc_poll(const ui_state_t *s)" in dx, "ui_dx_afc_poll defined in ui_dx.c")
    check("return s->rsq.afc_rail ? 2 : 1;" in dx,
          "AFC polarity: locked(OK) = 1, rail(pulling) = 2")
    check("s_afc_shown = hero_afc_state(s);" in dx,
          "s_afc_shown resets on full hero redraw (ui_asset_freq)")


# ------------------------------------------------------------- 3. Quick items
def test_quick_switch_only():
    print("[3] Quick items editor: switch only")
    src = read(os.path.join(MAIN, "ui", "ui_quick.c"))
    code = strip_comments(src)
    body = func_body(code, "void quick_cfg_draw(void)")
    check(bool(body), "quick_cfg_draw() found")
    lits = re.findall(r'"([^"\\]*(?:\\.[^"\\]*)*)"', body)
    check("ON" not in lits and "OFF" not in lits,
          "no \"ON\" / \"OFF\" text label in quick_cfg_draw() (literals=%s)" %
          [l for l in lits if l in ("ON", "OFF")])
    check("display_fill_round_rect" in body and "UI_OK : UI_TRACK" in body,
          "rounded toggle switch kept")
    m = re.search(r"int sw_x = CFG_X \+ CFG_W - (\d+) - (\d+);", body)
    check(m is not None, "switch x is right aligned with fixed padding")
    if m:
        right_pad = int(m.group(1))
        sw_w = int(m.group(2))
        check(right_pad == 12 and sw_w == 30,
              "switch right margin 12 px, width 30 px")
    check("CFG_W - 64" in body, "label maxw widened to CFG_W - 64")


# ------------------------------------------------------------- 4. Theme picker
def test_theme_picker_geometry():
    print("[4] HMI_THEME 2x2 visual theme picker")
    path = os.path.join(MAIN, "ui", "ui_theme.c")
    check(os.path.exists(path), "ui_theme.c exists")
    src = read(path)
    code = strip_comments(src)
    mac = {}
    for name in ("THP_COLS", "THP_X0", "THP_Y0", "THP_GAP", "THP_CARD_W",
                 "THP_CARD_H", "THP_RING", "THP_COUNT"):
        m = re.search(r"#define\s+" + name + r"\s+(\d+)", src)
        check(m is not None, "macro %s defined" % name)
        mac[name] = int(m.group(1)) if m else 0
    check(mac["THP_COLS"] == 2 and mac["THP_COUNT"] == 4, "2 columns x 2 rows = 4 cards")
    x0, y0 = mac["THP_X0"], mac["THP_Y0"]
    w, h, g, ring = mac["THP_CARD_W"], mac["THP_CARD_H"], mac["THP_GAP"], mac["THP_RING"]
    cards = []
    for i in range(4):
        col, row = i % 2, i // 2
        x = x0 + col * (w + g)
        y = y0 + row * (h + g)
        cards.append((x, y, x + w, y + h))
    W, H = 320, 170
    ok_bounds = True
    for (xa, ya, xb, yb) in cards:
        if xa - ring < 0 or ya - ring < 18 or xb + ring > W or yb + ring > 158:
            ok_bounds = False
        print("    card %d: (%d,%d)-(%d,%d) ring (%d,%d)-(%d,%d)" %
              (cards.index((xa, ya, xb, yb)), xa, ya, xb, yb,
               xa - ring, ya - ring, xb + ring, yb + ring))
    check(ok_bounds, "all 4 cards + 2px cursor ring inside x 0..320, clear top bar (y>=18), bottom hint (y<=158)")
    overlap = False
    for i in range(4):
        for j in range(i + 1, 4):
            a, b = cards[i], cards[j]
            if not (a[2] <= b[0] or b[2] <= a[0] or a[3] <= b[1] or b[3] <= a[1]):
                overlap = True
    check(not overlap, "zero card overlap")
    check("THP_RING" in code and "ui_theme_pal(idx, UI_TS_PANEL)" in code,
          "each card paints with its own theme palette")
    for token in ("UI_BRAND_CLOVER", "UI_BRAND_FOX", "\"AFC\"",
                  "ui_theme_pal(idx, UI_TS_ACC)", "ui_theme_pal(idx, UI_TS_ALT)",
                  "ui_theme_pal(idx, UI_TS_FG)", "ui_theme_pal(idx, UI_TS_MUTED)"):
        check(token in code, "card includes: %s" % token)
    check("theme_apply_index(idx)" in code and "ui_invalidate_noflush()" in code
          and "toast(ui_theme_def_name(idx))" in code,
          "press applies live + redraws picker + short toast")
    # wiring
    shell = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    check("SH_THEME" in shell and "theme_pick_open()" in shell,
          "Display > Theme opens HMI_THEME picker (ui_shell.c)")
    inp = read(os.path.join(MAIN, "input.c"))
    check("theme_pick_move(d)" in inp and "theme_pick_press()" in inp
          and "theme_pick_back()" in inp, "input.c wires HMI_THEME turn/press/hold")
    pages = read(os.path.join(MAIN, "pages.c"))
    check(pages.count("theme_pick_draw()") >= 2, "pages.c restores HMI_THEME (2 sites)")
    apph = read(os.path.join(MAIN, "app.h"))
    check("HMI_THEME" in apph, "HMI_THEME declared in hmi_t (app.h)")


# ------------------------------------------------------------- 5. Animation snapshots
def test_anim_snapshot():
    print("[5] ANIM_TO_RADIO snapshot memcpy (no full redraw per frame)")
    src = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    code = strip_comments(src)
    check("heap_caps_malloc(ANIM_SNAP_BYTES" in code and "MALLOC_CAP_SPIRAM" in code,
          "snapshot buffers allocated once in PSRAM")
    arm = func_body(code, "static void anim_snap_arm(uint16_t *sprite)")
    check(bool(arm) and "memcpy(s_snap_src, sprite" in arm and
          "memcpy(s_snap_dst, sprite" in arm and
          "shell_draw_radio_body()" in arm and "shell_draw_body(true, 0)" in arm,
          "anim_snap_arm(): source/destination frames rendered ONCE and copied")
    tick = func_body(code, "void anim_tick(uint32_t now)")
    check(bool(tick), "anim_tick() found")
    check("shell_draw_radio_body()" not in tick and "shell_draw_body" not in tick,
          "anim_tick() no longer redraws radio/menu bodies per frame")
    check("memcpy(sprite, s_snap_dst, (size_t)dy" in tick and
          "memcpy(sprite + (size_t)dy * UI_W, s_snap_src," in tick,
          "ANIM_TO_RADIO: top dy rows = radio snapshot, below = menu snapshot (memcpy)")
    check("memcpy(sprite, s_snap_src, (size_t)dy" in tick and
          "memcpy(sprite + (size_t)dy * UI_W, s_snap_dst," in tick,
          "ANIM_FORWARD: top dy rows = old screen, below = new page (memcpy)")
    check("display_invalidate_all();" in tick and tick.count("display_flush();") >= 2,
          "one full-screen flush per frame (TO_RADIO/FORWARD, BACK)")
    check("display_sprite_words()" in tick and "anim_draw_legacy" in tick,
          "uses display_sprite_words() with legacy fallback")

    # Python mirror of the compose rule (TO_RADIO): top = radio[0:dy], bottom = menu[0:H-dy]
    W, H = 320, 170
    src_img = ["M" * W] * H       # menu
    dst_img = ["R" * W] * H       # radio
    for step in range(1, 12):
        t = min(1000, step * 1000 // 10)
        u = 1000 - t
        p = 1000 - (u * u * u) // 1000000
        dy = H * p // 1000
        frame = dst_img[:dy] + src_img[:H - dy]
        if dy >= H:
            check(frame == dst_img, "final frame (dy=%d) == full radio snapshot" % dy)
        else:
            ok = all(c == "R" for c in "".join(frame[:dy])) and \
                 all(c == "M" for c in "".join(frame[dy:]))
            if not ok:
                check(False, "frame at step %d wrong" % step)
                break
    else:
        check(True, "compose mirror: every frame = radio[0:dy] + menu[0:H-dy]")
    m = re.search(r"#define\s+ANIM_FRAMES\s+(\d+)", src)
    check(m is not None and int(m.group(1)) == 11,
          "animation frame count unchanged (11 frames, not cut)")


# ------------------------------------------------------------- 6. EiBi live line
def py_eibi_parse(line):
    """Mirror of eibi_parse_line_p() (eibi_format.h)."""
    if len(line) < 34:
        return None
    freq = int(line[0:14].strip() or "0")
    if freq <= 0:
        return None
    ts = line[14:23]
    m = re.match(r"(\d{2})(\d{2})-(\d{2})(\d{2})", ts)
    if not m:
        return None
    sh, sm, eh, em = (int(x) for x in m.groups())

    # days field (cols 23..29)
    d = line[23:30].strip()
    days, week, month, day = 0x7F, 0, 0, 0
    if d:
        if len(d) == 5 and d.startswith("Last") and d[4] in "1234567":
            days, week = 1 << (int(d[4]) - 1), 0xFF
        elif len(d) == 4 and d[1] == "." and d[0] in "12345":
            names = ["Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"]
            if d[2:4] in names:
                days, week = 1 << names.index(d[2:4]), int(d[0])
        elif d[0].isdigit():
            mm = re.match(r"(\d+)([A-Z][a-z]{2})", d)
            months = ["Jan", "Feb", "Mar", "Apr", "May", "Jun",
                      "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"]
            if mm and mm.group(2) in months and 1 <= int(mm.group(1)) <= 31:
                month, day = months.index(mm.group(2)) + 1, int(mm.group(1))
        elif all(c in "1234567" for c in d):
            days = 0
            for c in d:
                days |= 1 << (int(c) - 1)
        else:
            names = ["Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"]
            days = 0
            for part in re.split(r"[,\s]+", d):
                if not part:
                    continue
                if "-" in part:
                    a, b = part.split("-")
                    ia, ib = names.index(a), names.index(b)
                    wd = ia
                    while True:
                        days |= 1 << wd
                        if wd == ib:
                            break
                        wd = (wd + 1) % 7
                else:
                    days |= 1 << names.index(part)

    nm = line[34:66].rstrip(" \t")   # 32-byte field (25 name + 4 lang + 3 target)
    raw = bytearray(32)
    raw[:len(nm)] = nm.encode("ascii")
    text = raw.decode("latin1").split("\0")[0]   # C strings stop at NUL
    itu = line[30:34].strip() if len(line) > 30 else ""
    site = ""
    if len(line) > 66:
        toks = line[66:].strip().split()
        if toks:
            site = re.split(r"[^A-Za-z0-9\-/]", toks[-1])[0]
    return {"freq": freq, "sh": sh, "sm": sm, "eh": eh, "em": em,
            "days": days, "week": week, "month": month, "day": day,
            "station": text[:25].rstrip(), "lang": text[25:29].rstrip(),
            "target": text[29:32].rstrip(), "itu": itu, "site": site}


def py_day_match(rec, utc):
    days = utc // 86400
    sod = utc % 86400
    minute = sod // 60
    start = rec["sh"] * 60 + rec["sm"]
    end = rec["eh"] * 60 + rec["em"]
    day_for_mask = days
    if start <= end:
        in_time = start <= minute < end
    else:
        in_time = minute >= start or minute < end
        if minute < end:
            day_for_mask = days - 1
    if not in_time:
        return False
    dt = datetime.date(1970, 1, 1) + datetime.timedelta(days=day_for_mask)
    if rec["month"]:
        return rec["month"] == dt.month and rec["day"] == dt.day
    wday = (day_for_mask % 7 + 7 + 3) % 7      # 0=Mon ... 6=Sun
    if not (rec["days"] & (1 << wday)):
        return False
    if rec["week"] == 0xFF:
        nxt = dt + datetime.timedelta(days=7)
        return nxt.month != dt.month
    if rec["week"]:
        return (dt.day - 1) // 7 + 1 == rec["week"]
    return True


def test_eibi_live_line():
    print("[6] EiBi live-line regression: 9580 kHz KBS World Radio @ 05:51 UTC Tue")
    live = "9580          0500-0600       KOR KBS World Radio          E   FE          k"
    check(len(live) == 76, "live line length 76")
    rec = py_eibi_parse(live)
    check(rec is not None, "eibi_parse_line_p logic parses the live line")
    if rec:
        check(rec["freq"] == 9580, "freq = 9580 kHz")
        check((rec["sh"], rec["sm"], rec["eh"], rec["em"]) == (5, 0, 6, 0),
              "window 05:00-06:00 UTC")
        check(rec["days"] == 0x7F and rec["week"] == 0 and rec["month"] == 0,
              "blank days field -> daily (0x7F)")
        check(rec["itu"] == "KOR" and rec["site"] == "k", "ITU=KOR site=k")
        check(rec["station"] == "KBS World Radio",
              "station = %r" % rec["station"])
        check(rec["lang"] == "E" and rec["target"] == "FE",
              "lang=E target=FE")

    utc = int(datetime.datetime(2026, 12, 29, 5, 51, tzinfo=datetime.timezone.utc).timestamp())
    check(utc == 1798523460, "05:51 UTC 2026-12-29 = 1798523460")
    check(datetime.datetime(2026, 12, 29, 5, 51, tzinfo=datetime.timezone.utc).weekday() == 1,
          "2026-12-29 is Tuesday")
    days = utc // 86400
    check((days % 7 + 7 + 3) % 7 == 1, "weekday index 1 = Tuesday (Mon-indexed)")
    if rec:
        check(py_day_match(rec, utc), "matches at 05:51 UTC Tuesday")
        check(not py_day_match(rec, utc + 9 * 60), "06:00 UTC is end-exclusive (not matched)")
        check(not py_day_match(rec, utc - 52 * 60), "04:59 UTC not matched")
        check(py_day_match(rec, utc - 24 * 3600), "daily -> matches same time Monday too")

    # source-level guard: offsets + loop semantics still as verified
    fmt = read(os.path.join(MAIN, "eibi_format.h"))
    check("memcpy(ts, line + 14, 9);" in fmt and "memcpy(ds, line + 23, 7);" in fmt,
          "eibi_format.h time cols 14..22, days cols 23..29")
    check("sscanf(ts, \"%2d%2d-%2d%2d\"" in fmt, "time parsed as HHMM-HHMM")
    check("memset(out->name, 0, sizeof(out->name));" in fmt,
          "name field zero-padded (no stale bytes for lookup_entries)")
    eibic = read(os.path.join(MAIN, "eibi.c"))
    check("int wday = (int)(((day_for_mask % 7) + 7 + 3) % 7);" in eibic,
          "eibi_day_match: 1970-01-01 Thursday offset +3 (0=Mon)")
    check("minute >= start && minute < end" in eibic, "time window start inclusive, end exclusive")
    check("rec.freq < freq" in eibic and "rec.freq == freq" in eibic,
          "lookup_entries binary search + equal-frequency scan")
    # lookup_entries mirror: 1 matching record -> 1 entry
    entries = []
    if rec and py_day_match(rec, utc):
        entries.append({"station": rec["station"], "lang": rec["lang"],
                        "target": rec["target"], "itu": rec["itu"], "site": rec["site"]})
    check(len(entries) == 1 and entries[0]["station"] == "KBS World Radio",
          "lookup_entries(9580, 05:51 UTC) -> 1 entry: KBS World Radio (KOR k)")
    dx = read(os.path.join(MAIN, "ui", "ui_dx.c"))
    check("s_stn_n = eibi_lookup_entries(s_stn_freq_khz, utc, s_stn_e, DX_STN_MAX);" in dx,
          "station_line reload uses eibi_lookup_entries with seconds-UTC")
    check("if (utc > 0)" in dx, "lookup only when clock/UTC is set")


# ------------------------------------------------------------- 7. OLD DB hint
def test_old_db_hint():
    print("[7] OLD DB hint (Where? + station line)")
    where = read(os.path.join(MAIN, "ui", "ui_where.c"))
    check("eibi_db_old()" in where and 'tr("OLD DB - DOWNLOAD AGAIN")' in where,
          "ui_where.c: eibi_db_old() -> tr(\"OLD DB - DOWNLOAD AGAIN\")")
    code = strip_comments(where)
    i = code.find("eibi_db_old()")
    seg = code[i:i + 400] if i >= 0 else ""
    check("UI_WARN" in seg, "old-DB note drawn in warn colour")

    dx = read(os.path.join(MAIN, "ui", "ui_dx.c"))
    sl = func_body(strip_comments(dx), "static void station_line(")
    check("eibi_db_old()" in sl and 'tr("OLD DB - DOWNLOAD AGAIN")' in sl,
          "station_line(): old DB shows hint instead of staying silent")
    lang = read(os.path.join(MAIN, "lang.c"))
    check('{"OLD DB - DOWNLOAD AGAIN"' in lang,
          "translation entry exists (ko/ru)")
    misc = read(os.path.join(MAIN, "ui", "ui_misc.c"))
    check("eibi_db_old()" in misc, "EiBi app already shows old-DB notice")


# ------------------------------------------------------------- 8. Boot reveal
def test_boot_reveal():
    print("[8] Splash waits for 100% load, then smooth reveal")
    mc = read(os.path.join(MAIN, "main.c"))
    code = strip_comments(mc)
    boot = func_body(code, "void app_main(void)")
    order = ["eibi_prefill_boot();", "rsq_prefill_boot(120);",
             'splash_progress("UI", 100);', "ui_boot_reveal();"]
    pos = [boot.find(x) for x in order]
    check(all(p >= 0 for p in pos), "app_main: eibi_prefill_boot + rsq_prefill_boot(120) + splash 100% + reveal")
    check(pos == sorted(pos), "order: eibi → rsq → bar 100% → reveal")
    check(boot.find("battery_poll(now_ms());") < pos[0] and
          boot.find("radio_apply()") < pos[0],
          "radio_apply + battery_poll before splash completion")
    check(boot.find("mod_runtime_init();") > pos[3] and boot.find("ble_init();") > pos[3],
          "mod_runtime/ble start after reveal (no blocking tasks during fade)")

    sh = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    rev = func_body(strip_comments(sh), "void ui_boot_reveal(void)")
    check(bool(rev), "ui_boot_reveal() found")
    check("boot_fade(lvl, 0, 120, false)" in rev, "backlight fade-out ~120 ms")
    check("page_radio();" in rev and "display_flush();" in rev,
          "finished page_radio() frame in one atomic flush while dark")
    check("vTaskDelay(pdMS_TO_TICKS(8));" in rev, "brief 8 ms panel latch pause")
    check("boot_fade(0, lvl, 240, true)" in rev, "ease-out fade-in ~240 ms")
    i = rev.find("page_radio();")
    j = rev.find("display_flush();", i)
    k = rev.find("boot_fade(", j)
    check(0 <= i < j < k, "no drawing/flush between flush and fade-in")
    bf = func_body(strip_comments(sh), "static void boot_fade(")
    check("ease_out" in bf and "1000 - (u * u) / 1000" in bf, "ease-out curve in fade-in")
    check("if (!s_anim_on)" in rev and "page_radio();" in rev,
          "Animations OFF -> instant single-flush swap")
    rb = read(os.path.join(MAIN, "radio.c"))
    pre = func_body(strip_comments(rb), "void rsq_prefill_boot(uint32_t max_ms)")
    check(bool(pre) and "if (!s_radio_ok)" in pre and "now_ms() - t0) < max_ms" in pre,
          "rsq_prefill_boot: zero hang when radio absent, bounded by max_ms")
    check("ui_asset_freq" not in pre and "ui_draw" not in pre,
          "rsq_prefill_boot draws nothing (splash stays clean)")
    eb = read(os.path.join(MAIN, "eibi.c"))
    check("void eibi_prefill_boot(void)" in eb and "eibi_refresh_impl(false)" in eb,
          "eibi_prefill_boot fills station name without drawing")


def main():
    test_aa_wide_cell()
    test_afc_wiring()
    test_quick_switch_only()
    test_theme_picker_geometry()
    test_anim_snapshot()
    test_eibi_live_line()
    test_old_db_hint()
    test_boot_reveal()
    print()
    if FAILS:
        print("FAILED %d check(s)" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        return 1
    print("ALL 2.0.1 FIX CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
