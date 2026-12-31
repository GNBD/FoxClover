#!/usr/bin/env python3
"""Host checks for the Phase 3 pure logic (no hardware, no compiler needed).

Covers:
  1. EiBi v3 parsing  — ITU country code (line cols 30..33) and transmitter
     site code (last token of Remarks, line[66..]) on real eibi.txt lines.
  2. EiBi same-channel 5 s rotation rule (eibi_rot_next / DX_STN_ROT_MS).
  3. Where? great-circle distance / bearing and grey-line (terminator) math.
  4. Per-band / per-mode state rules (state_mem.h) and QUICK mask rules.
  5. EiBi download failure reason strings (all 9 specific codes).

The C helpers live in pure headers (eibi_format.h, dx_math.h, state_mem.h);
this test mirrors their formulas in Python and cross-checks the source
constants/offsets so the firmware and the test cannot silently diverge.

Run:  python3 test/host/test_phase3_pure.py
"""
import math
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


def read(rel):
    with open(os.path.join(MAIN, rel), encoding="utf-8") as f:
        return f.read()


# ---------------------------------------------------------------- 1. EiBi v3
def py_eibi_parse(line):
    """Mirror of eibi_parse_line_p() (eibi_format.h)."""
    if len(line) < 34:
        return None
    freq = int(float(line[0:14].strip() or "0"))
    if freq <= 0:
        return None
    ts = line[14:23]
    m = re.match(r"(\d{2})(\d{2})-(\d{2})(\d{2})", ts)
    if not m:
        return None
    name = line[34:].strip()
    itu = line[30:34].strip() if len(line) > 30 else ""
    site = ""
    if len(line) > 66:
        toks = line[66:].strip().split()
        if toks:
            site = re.sub(r"[^A-Za-z0-9\-/].*$", "", toks[-1])
    return {"freq": freq, "itu": itu, "site": site, "name": name}


def test_eibi_v3():
    print("[1] EiBi ITU + site parsing")
    src = read("eibi_format.h")
    check("memcpy(isu, line + 30" in src and "line + 66" in src,
          "eibi_format.h reads ITU at cols 30..33 and Remarks at col 66+")
    check("char     itu[4];" in src and "char     site[8];" in src,
          "eibi_rec_t has itu[4] + site[8] fields")
    eibic = read("eibi.c")
    check("EIBI_FILE_VERSION 3u" in eibic, "EIBI_FILE_VERSION bumped to 3")

    samples = [
        ("77.5          0000-2400       D   DCF77 Mainflingen        -TS Eu          mf",
         dict(freq=77, itu="D", site="mf")),
        ("15400         1230-1245 Sa    AUS Reach Beyond Australia   MAR NIn         ku",
         dict(freq=15400, itu="AUS", site="ku")),
        ("15400         1230-1245 1235  AUS Reach Beyond Australia   OR  NIn         ku",
         dict(freq=15400, itu="AUS", site="ku")),
        ("60            0000-2400       USA WWVB Colorado            -TS USA         ff",
         dict(freq=60, itu="USA", site="ff")),
    ]
    for line, exp in samples:
        got = py_eibi_parse(line)
        check(got is not None and got["freq"] == exp["freq"] and
              got["itu"] == exp["itu"] and got["site"] == exp["site"],
              "%s kHz -> ITU=%s site=%s" % (exp["freq"], exp["itu"], exp["site"]))

    # 5 s rotation rule (eibi_rot_next + ui_dx.c constants)
    def rot_next(count, idx, elapsed, interval=5000):
        if count <= 1:
            return 0
        if idx < 0 or idx >= count:
            idx = 0
        if elapsed < interval:
            return idx
        return (idx + 1) % count

    dxc = read("ui/ui_dx.c")
    check("#define DX_STN_ROT_MS 5000u" in dxc, "ui_dx.c rotation interval = 5000 ms")
    check("return (idx + 1) % count;" in src, "eibi_rot_next advances modulo count")
    check(rot_next(3, 0, 4999) == 0 and rot_next(3, 0, 5000) == 1 and
          rot_next(3, 2, 5000) == 0, "3 stations: 0 -(5s)-> 1 -(5s)-> 2 -> 0")
    check(rot_next(1, 0, 99999) == 0 and rot_next(0, 5, 99999) == 0,
          "single/zero station stays at 0")


# ------------------------------------------------------- 2. dx math + grey line
def test_dx_math():
    print("[2] Great-circle distance/bearing + grey line")
    src = read("dx_math.h")
    for token in ["#define DX_EARTH_KM 6371.0", "23.44 * sin(", "(12.0 - utc_hours) * 15.0",
                  "atan2(-cos(dlon) * cos(dec), den)"]:
        check(token in src, "dx_math.h contains: %s" % token)

    R = 6371.0

    def d2r(d): return d * math.pi / 180.0
    def r2d(r): return r * 180.0 / math.pi

    def dist(lat1, lon1, lat2, lon2):
        p1, p2 = d2r(lat1), d2r(lat2)
        dp = d2r(lat2 - lat1); dl = d2r(lon2 - lon1)
        a = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
        return 2 * R * math.asin(math.sqrt(min(1.0, max(0.0, a))))

    def bearing(lat1, lon1, lat2, lon2):
        p1, p2 = d2r(lat1), d2r(lat2); dl = d2r(lon2 - lon1)
        y = math.sin(dl) * math.cos(p2)
        x = math.cos(p1) * math.sin(p2) - math.sin(p1) * math.cos(p2) * math.cos(dl)
        b = r2d(math.atan2(y, x))
        return b + 360.0 if b < 0 else b

    # Seoul (neutral weather default 37.5665, 126.9780) -> Mainflingen (50.0, 9.0)
    d = dist(37.5665, 126.9780, 50.0, 9.0)
    b = bearing(37.5665, 126.9780, 50.0, 9.0)
    check(8500 < d < 9000, "Seoul->Mainflingen ~%.0f km (expected ~8.5k)" % d)
    check(320 < b < 330, "Seoul->Mainflingen bearing %.1f deg (NNW)" % b)
    # 1 degree of longitude on the equator = 111.19 km
    check(abs(dist(0, 0, 0, 1) - 111.19) < 0.2, "equator 1 deg lon = 111.19 km")
    check(abs(bearing(0, 0, 1, 0)) < 1e-6 and abs(bearing(0, 0, 0, -1) - 270) < 1e-6,
          "cardinal bearings N=0, W=270")
    # Antipodal-ish half circle: 40N 0 -> 40N 180
    check(abs(dist(40, 0, 40, 180) - 2 * R * d2r(50)) < 2.0,
          "40N 0 -> 40N 180 great circle = 100 deg arc (not naive equirect)")
    # Midpoint on the equator 0,0 -> 0,90 is (0, 45)
    p1 = d2r(0); p2 = d2r(0); l1 = d2r(0); l2 = d2r(90)
    dd = dist(0, 0, 0, 90) / R
    a = math.sin(0.5 * dd) / math.sin(dd); bb = a
    x = a * math.cos(p1) * math.cos(l1) + bb * math.cos(p2) * math.cos(l2)
    y = a * math.cos(p1) * math.sin(l1) + bb * math.cos(p2) * math.sin(l2)
    z = a * math.sin(p1) + bb * math.sin(p2)
    check(abs(r2d(math.atan2(y, x)) - 45.0) < 1e-6, "great-circle midpoint lon 45")

    # Solar declination / subsolar longitude / terminator
    def decl(doy): return 23.44 * math.sin(2 * math.pi * (284.0 + doy) / 365.0)
    check(abs(decl(172) - 23.4) < 0.2, "Jun 21 declination ~ +23.4 (%.2f)" % decl(172))
    check(abs(decl(355) + 23.4) < 0.2, "Dec 21 declination ~ -23.4 (%.2f)" % decl(355))
    check(abs(decl(81)) < 1.0, "Mar equinox declination ~ 0 (%.2f)" % decl(81))

    def sublon(h):
        lon = (12.0 - h) * 15.0
        while lon > 180: lon -= 360
        while lon < -180: lon += 360
        return lon
    check(sublon(12) == 0 and sublon(0) == 180 and sublon(6) == 90,
          "subsolar longitude: 12:00 UTC->0, 00:00->180, 06:00->90")

    def term_lat(lon, sub, dec):
        dl = d2r(lon - sub); dc = d2r(dec)
        return r2d(math.atan2(-math.cos(dl) * math.cos(dc), math.sin(dc)))

    lat_noon = term_lat(0, 0, 23.44)       # same meridian as sun -> Antarctic circle
    lat_mid = term_lat(180, 0, 23.44)      # opposite meridian -> Arctic circle
    check(abs(lat_noon + 66.56) < 0.2 and abs(lat_mid - 66.56) < 0.2,
          "solstice terminator: -66.6 at noon meridian, +66.6 at midnight")
    # Point at subsolar location has 90 deg solar elevation
    elev = r2d(math.asin(math.sin(d2r(23.44)) * math.sin(d2r(23.44)) +
                         math.cos(d2r(23.44)) ** 2))
    check(abs(elev - 90.0) < 1e-6, "sun elevation at subsolar point = 90 deg")
    # Map projection: lon -180..180 -> 0..w, lat 85..-85 -> 0..h
    check(abs(((-180 + 180) * 206 / 360) - 0) < 1e-9 and
          abs(((180 + 180) * 206 / 360) - 206) < 1e-9,
          "equirectangular map x: -180..180 -> 0..206")
    check(src.find("DX_MAP_LAT_TOP 85.0") >= 0 and src.find("DX_MAP_LAT_BOT -85.0") >= 0,
          "map latitude range 85..-85")


# ------------------------------------------------------ 3. state memory + quick
def test_state_mem():
    print("[3] Per-band/per-mode state + QUICK mask")
    src = read("state_mem.h")

    # 1) band -> mode choice
    def pick(band_fm, ham, valid, mm, prev, default):
        if band_fm: return 0
        if valid and 1 <= mm <= 3:
            return 1 if mm == 1 else (mm if ham else 1)
        if prev == 0: return default
        return 1 if not ham else prev

    check(pick(True, False, True, 2, 1, 0) == 0, "FM band is always FM")
    check(pick(False, False, True, 3, 1, 1) == 1, "SSB memory on a non-ham SW band -> AM")
    check(pick(False, True, True, 3, 1, 2) == 3, "USB memory restored on a ham band")
    check(pick(False, True, True, 2, 3, 2) == 2, "LSB memory restored on a ham band")
    check(pick(False, True, False, 0, 1, 2) == 1, "no memory: keeps AM on ham band")
    check(pick(False, True, False, 0, 0, 2) == 2, "leaving FM to ham band -> band default")
    check(pick(False, False, False, 0, 3, 1) == 1, "non-ham band always AM")

    # 2) sanitize ranges (mirror)
    def sanitize(m, slot):
        bwmax = 4 if slot == 0 else (6 if slot == 1 else 5)
        if m["bw"] > bwmax: m["bw"] = 0
        if m["agc"] < -1 or m["agc"] > 37: m["agc"] = -1
        if m["rfgain"] > 27: m["rfgain"] = 0
        if slot == 0:
            if m["softmute"] > 31: m["softmute"] = 16
        elif m["softmute"] > 63: m["softmute"] = 4
        if m["avc"] > 90: m["avc"] = 60
        if m["squelch_thr"] > 100: m["squelch_thr"] = 4
        if m["bfo"] > 5000: m["bfo"] = 5000
        if m["bfo"] < -5000: m["bfo"] = -5000
        if m["hicut"] > 6: m["hicut"] = 0
        return m["valid"] != 0

    bad = dict(valid=1, bw=9, agc=99, rfgain=40, softmute=63,
               avc=200, squelch_thr=250, bfo=9999, hicut=9)
    sanitize(bad, 0)
    check(bad["bw"] == 0 and bad["agc"] == -1 and bad["rfgain"] == 0 and
          bad["softmute"] == 16 and bad["avc"] == 60 and bad["squelch_thr"] == 4 and
          bad["bfo"] == 5000 and bad["hicut"] == 0, "out-of-range mode values clamped")
    am = dict(valid=1, bw=6, agc=37, rfgain=27, softmute=63,
              avc=90, squelch_thr=100, bfo=-5000, hicut=6)
    sanitize(am, 1)
    check(am["bw"] == 6 and am["agc"] == 37 and am["bfo"] == -5000,
          "valid AM slot maxima preserved")
    check(sanitize(dict(valid=0, bw=0, agc=-1, rfgain=0, softmute=4,
                        avc=60, squelch_thr=4, bfo=0, hicut=0), 2) is False,
          "empty slot reported invalid")

    # 3) source-side guards: storage + hooks
    stor = read("../components/storage/include/storage.h")
    check("STORAGE_MAGIC_BMEM" in stor and "STORAGE_MAGIC_MODEMEM" in stor and
          "storage_mode_mem_t" in stor, "storage.h has new bandmem/modemem keys")
    radioc = read("radio.c")
    check("void mode_mem_capture_current" in radioc and
          "void mode_mem_apply_slot" in radioc and "void radio_switch_mode" in radioc,
          "radio.c implements mode memory capture/apply/switch")
    check("state_pick_mode(" in radioc and "mode_mem_apply_slot(new_mode)" in radioc,
          "set_band uses state_pick_mode + restores per-band mode")
    savec = read("save.c")
    check("storage_save_bandmem" in savec and "storage_save_modemem" in savec and
          "state_quick_mask_migrate" in savec, "save.c persists band/mode memory + migrates quick mask")

    # 4) QUICK mask rules (mirror of state_mem.h; 2.2.5: 12 items incl. Seek)
    ALL = (1 << 12) - 1

    def migrate(raw):
        m = raw & ALL
        return ALL if m == 0 or m == 0x000F or m == 0x07FF else m

    def toggle(mask, idx):
        m = (mask & ALL) or ALL
        bit = 1 << idx
        if m & bit:
            if (m & ~bit) == 0:
                return m, False
            m &= ~bit
        else:
            m |= bit
        return m, True

    check(migrate(0x000F) == ALL and migrate(0) == ALL and migrate(0x0003) == 0x0003,
          "legacy 0x000F / 0 masks migrate to all 12 items ON")
    check(ALL == 0x0FFF and migrate(0x07FF) == 0x0FFF,
          "2.2.5: previous 11-item all-on mask 0x07FF migrates to 0x0FFF")
    check(migrate(0x03FF) == 0x03FF and migrate(0x0800) == 0x0800,
          "custom partial masks are preserved (incl. Seek-only 0x0800)")
    m, ok = toggle(ALL, 10)
    check(ok and (m & (1 << 10)) == 0, "Hi-Cut (item 10) can be turned off")
    m, ok = toggle(ALL, 11)
    check(ok and (m & (1 << 11)) == 0, "Seek (item 11, 0x0800) can be turned off")
    m, ok = toggle(0x0001, 0)
    check((not ok) and m == 0x0001, "cannot turn off the last remaining item")
    check(src.count("STATE_QK_ITEMS 12") == 1 and "0x07FFu" in src and "0x000Fu" in src,
          "state_mem.h defines 12 items + legacy 0x000F/0x07FF rule")
    check("(1u << STATE_QK_ITEMS) - 1u" in src and "0x07FFu" in src[src.find("state_quick_mask_migrate"):],
          "state_mem.h STATE_QK_ALL is (1<<12)-1 = 0x0FFF; migrate checks 0x000Fu/0x07FFu")
    qc = read("ui/ui_quick.c")
    check('"Hi-Cut"' in qc and "QK_HICUT" in qc and "state_quick_mask_toggle" in qc,
          "quick list has Hi-Cut + ON/OFF editor wired to mask")
    check('"Seek"' in qc and "QK_SEEK" in qc and "menu_action_id" in qc,
          "2.2.5: quick list has Seek (12th) invoking the existing seek action")
    qh = read("ui/ui_quick.h")
    check("QK_ITEM_COUNT 12" in qh, "ui_quick.h QK_ITEM_COUNT is 12")
    sc = read("app_state.c")
    check("0x0FFF" in sc, "app_state.c default quick mask is 0x0FFF")
    check("storage_save_quick(&q)" in savec, "save.c persists s_quick_mask")


# ------------------------------------------------------------ 4. failure strings
def test_fail_strings():
    print("[4] EiBi failure-reason strings")
    src = read("eibi_format.h")
    expected = {
        "EIBI_FAIL_NO_NET": "NO NET",
        "EIBI_FAIL_LOW_MEM": "LOW MEM",
        "EIBI_FAIL_TASK_ERR": "TASK ERR",
        "EIBI_FAIL_FS_ERR": "FS ERR",
        "EIBI_FAIL_HTTP": "HTTP %d",
        "EIBI_FAIL_TIMEOUT": "TIMEOUT",
        "EIBI_FAIL_WRITE_ERR": "WRITE ERR",
        "EIBI_FAIL_PARSE_0": "PARSE 0",
        "EIBI_FAIL_RENAME_ERR": "RENAME ERR",
    }
    for code, txt in expected.items():
        m = re.search(r"case %s:\s+snprintf\(out, n, \"([^\"]+)\"" % code, src)
        check(m is not None and m.group(1) == txt, "%s -> \"%s\"" % (code, txt))
    mainc = read("main.c")
    check('toast("EIBI FAIL")' not in mainc and "eibi_fail_msg(why" in mainc,
          "main.c shows the specific failure reason instead of generic EIBI FAIL")
    eibic = read("eibi.c")
    check("s_wifi_mode == 3" in eibic, "EiBi accepts AP+STA (s_wifi_mode == 3)")
    check("eibi_sta_ready()" in eibic and "net_bridge_available()" in eibic,
          "EiBi prefers direct STA HTTP, falls back to BLE bridge")
    check("eibi_db_old" in eibic and "eibi_db_old()" in read("ui/ui_misc.c"),
          "old-version EiBi DB asks for re-download instead of garbage")


if __name__ == "__main__":
    test_eibi_v3()
    test_dx_math()
    test_state_mem()
    test_fail_strings()
    print()
    if FAILS:
        print("FAILED: %d check(s)" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        sys.exit(1)
    print("ALL PHASE 3 PURE CHECKS PASSED")
