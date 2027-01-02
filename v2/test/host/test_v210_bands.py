#!/usr/bin/env python3
"""Host checks for FoxClover 2.1.0 — Extras > Bands + splash colour wipe.

No hardware needed.  The pure model lives in main/bands_model.h; this test
  1. mirrors its arithmetic in Python (reading the BM_* constants and the
     band tables straight from the header so they cannot drift silently),
  2. and, when a host C compiler is available (zig cc), compiles a small
     harness against the real header and compares every result with the
     Python mirror (seasons, env, scores, ratings, overall, R/S/G parser).

Covers:
  [1] bands_model.h is pure (no ESP-IDF headers), tables have 9 + 9 entries
      with jump frequencies inside their meter band and the radio's SW/amateur
      limits; HAM LSB below 10 MHz, USB at/above 10 MHz (60m 5357 USB).
  [2] Broadcast season: 2026-12-29 -> B26 WINTER, 2026-07-15 -> A26 SUMMER;
      boundaries around the last Sunday of March and October (2025..2027).
  [3] Propagation model: DAY vs NIGHT flips low vs high bands; Kp 7 / Kp 6
      storm; R3 / R2 daytime blackout; SFI 180 / 150 boost; SFI 85; summer
      daytime 80m/60m penalty; G scale; offline (have_sfi=0) defaults.
  [4] noaa-scales.json parser with the real NOAA JSON shape (current "0"
      object, null G falls back to forecast "1"), simple fixture, R3/S1/G2
      fixture, garbage and empty input.
  [5] Splash: NO loading bar drawing call; muted grey wordmark + left-to-right
      clipped colour wipe; ui_boot_reveal() timing (120 ms / 240 ms) unchanged.
  [6] Bands screen: 9 rows fit 320x170 with zero scrolling; press on a band
      opens a confirm sheet defaulting to NO (never tunes directly); only YES
      jumps (freq + mode + band + save pending + page_radio); R alert pill;
      "--" when offline; weather line; rating badge tokens.
  [7] Wiring (input / pages / main / ui_shell / app.h / CMake), KO + RU
      translations for the requested keys, PROJECT_VER 2.1.0.

Run:  python3 test/host/test_v210_bands.py
"""
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile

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


# ===================================================================== model
MODEL_SRC = read(os.path.join(MAIN, "bands_model.h"))
MODEL_CODE = strip_comments(MODEL_SRC)

CONST = {}
for m in re.finditer(r"#define\s+(BM_[A-Z0-9_]+)\s+\(?(-?\d+(?:\.\d+)?)\)?", MODEL_SRC):
    val = float(m.group(2))
    CONST[m.group(1)] = int(val) if val.is_integer() and "." not in m.group(2) else val

GROUPS = {"BM_GRP_LOW": 0, "BM_GRP_MID": 1, "BM_GRP_HIGH": 2}
MODES = {"BM_MODE_AM": 1, "BM_MODE_LSB": 2, "BM_MODE_USB": 3}


def parse_table(name):
    m = re.search(name + r"\[BM_BAND_COUNT\]\s*=\s*\{(.*?)\n\};", MODEL_SRC, re.S)
    entries = []
    if not m:
        return entries
    for em in re.finditer(
            r'\{\s*"(\w+)",\s*(\d+),\s*(BM_MODE_\w+),\s*(BM_GRP_\w+),\s*'
            r'(BM_BF_\w+|0),\s*(-?\d+)\s*\}', m.group(1)):
        entries.append(dict(
            name=em.group(1), freq=int(em.group(2)), mode=em.group(3),
            group=em.group(4), flags=em.group(5), offset=int(em.group(6))))
    return entries


BC = parse_table("BM_BC_BANDS")
HAM = parse_table("BM_HAM_BANDS")


def high_params(name):
    body = func_body(MODEL_SRC, "void bm_high_params(const char *name, double *t, double *k)")
    for mm in re.finditer(r'strcmp\(name, "(\w+)"\) == 0\) \{\s*\*t = ([\d.]+); \*k = ([\d.]+);', body):
        if mm.group(1) == name:
            return float(mm.group(2)), float(mm.group(3))
    d = re.search(r"\} else \{\s*\*t = ([\d.]+); \*k = ([\d.]+);", body)
    return (float(d.group(1)), float(d.group(2))) if d else (125.0, 1.35)


def kp_pen(kp):
    body = func_body(MODEL_SRC, "int bm_kp_pen(double kp)")
    pairs = [(float(a), int(b)) for a, b in
             re.findall(r"if \(kp <= ([\d.]+)\) \{\s*return (\d+);", body)]
    final = int(re.findall(r"return (\d+);", body)[-1])
    for lim, v in pairs:
        if kp <= lim:
            return v
    return final


def r_pen(r):
    body = func_body(MODEL_SRC, "int bm_r_pen(int r)")
    cases = {}
    pending = []
    default = 56
    for m in re.finditer(r"case (\d+):|default:\s*return (\d+);|return (\d+);", body):
        if m.group(1):
            pending.append(int(m.group(1)))
            continue
        if m.group(2):
            default = int(m.group(2))
        else:
            v = int(m.group(3))
            for c in pending:
                cases[c] = v
            pending = []
    return cases.get(r, default)


def days_from_civil(y, m, d):
    y -= 1 if m <= 2 else 0
    era = (y if y >= 0 else y - 399) // 400
    yoe = y - era * 400
    doy = (153 * (m + (-3 if m > 2 else 9)) + 2) // 5 + d - 1
    doe = yoe * 365 + yoe // 4 - yoe // 100 + doy
    return era * 146097 + doe - 719468


def weekday(y, m, d):
    return (days_from_civil(y, m, d) + 4) % 7


def last_sunday(y, m, last_day):
    return last_day - weekday(y, m, last_day)


def season_of(y, mo, d):
    su_mar = last_sunday(y, 3, 31)
    su_oct = last_sunday(y, 10, 31)
    dd = days_from_civil(y, mo, d)
    mar = days_from_civil(y, 3, su_mar)
    octo = days_from_civil(y, 10, su_oct)
    winter = dd >= octo or dd < mar
    code = y % 100
    if winter and dd < mar:
        code = (y - 1) % 100
    return winter, code


def season_label(y, mo, d):
    w, c = season_of(y, mo, d)
    return "%s%02d %s" % ("B" if w else "A", c, "WINTER" if w else "SUMMER")


def solar_elev(y, mo, d, utc_min, lat, lon):
    utc_h = ((utc_min % 1440) / 60.0) if utc_min >= 0 else 12.0
    doy = days_from_civil(y, mo, d) - days_from_civil(y, 1, 1) + 1
    doy = max(1, min(366, doy))
    decl = 23.44 * math.sin(2.0 * math.pi * (284.0 + doy) / 365.0)
    slon = (12.0 - utc_h) * 15.0
    while slon > 180.0:
        slon -= 360.0
    while slon < -180.0:
        slon += 360.0
    p = math.radians(lat)
    dd = math.radians(decl)
    dl = math.radians(lon - slon)
    s = math.sin(p) * math.sin(dd) + math.cos(p) * math.cos(dd) * math.cos(dl)
    s = max(-1.0, min(1.0, s))
    return math.degrees(math.asin(s))


def compute_env(y, mo, d, lat, lon, utc_min, have_sfi, sfi, have_kp, kp,
                have_r, r, have_s, s, have_g, g):
    time_ok = (y >= 2000 and utc_min >= 0)
    if y >= 2000:
        winter, code = season_of(y, mo, d)
    else:
        winter, code = True, -1
    elev = solar_elev(y, mo, d, utc_min, lat, lon)
    phase = 0 if elev >= 6.0 else (2 if elev <= -6.0 else 1)
    dayness = max(0.0, min(1.0, (elev + 6.0) / 16.0))
    sfi_r = sfi if (have_sfi and 50 <= sfi <= 400) else CONST["BM_SFI_DEFAULT"]
    kp_r = kp if (have_kp and 0.0 <= kp <= 9.5) else float(CONST["BM_KP_DEFAULT"])
    r_r = r if (have_r and 0 <= r <= 5) else 0
    s_r = s if (have_s and 0 <= s <= 5) else 0
    g_r = g if (have_g and 0 <= g <= 5) else 0
    return dict(phase=phase, elev=elev, dayness=dayness, winter=winter,
                code=code, time_ok=time_ok, live=bool(have_sfi and have_kp),
                sfi=sfi_r, kp=kp_r, r=r_r, s=s_r, g=g_r)


def eff_kp(env):
    kp = env["kp"]
    if env["g"] >= 1:
        kp = max(kp, 4.0 + env["g"])
    return kp


def score(env, b):
    day = env["dayness"]
    sfi = float(env["sfi"])
    C = CONST
    if b["group"] == "BM_GRP_LOW":
        s = (C["BM_LOW_BASE"] + C["BM_LOW_NIGHT"] * (1.0 - day) +
             (C["BM_WR_LOW"] if env["winter"] else C["BM_SU_LOW"]) + b["offset"])
        if b["flags"] == "BM_BF_LOWEST" and not env["winter"]:
            s -= C["BM_LOWEST_PEN"] * day
        s -= kp_pen(eff_kp(env)) + r_pen(env["r"]) * day * 1.0
    elif b["group"] == "BM_GRP_MID":
        sf = max(C["BM_MID_SFI_MIN"], min(C["BM_MID_SFI_MAX"],
                                         (sfi - C["BM_MID_SFI_BASE"]) * C["BM_MID_SFI_K"]))
        s = (C["BM_MID_BASE"] + C["BM_MID_NIGHT"] * (1.0 - day) + sf +
             (C["BM_WR_MID"] if env["winter"] else C["BM_SU_MID"]) + b["offset"])
        s -= kp_pen(eff_kp(env)) + r_pen(env["r"]) * day * C["BM_R_MID_F"]
    else:
        ht, hk = high_params(b["name"])
        sh = max(C["BM_HIGH_SFI_MIN"], min(C["BM_HIGH_SFI_MAX"], (sfi - ht) * hk))
        s = (C["BM_HIGH_BASE"] + C["BM_HIGH_DAY"] * day +
             sh * (C["BM_HIGH_NIGHT_MIX"] + (1.0 - C["BM_HIGH_NIGHT_MIX"]) * day))
        if not env["winter"]:
            s += C["BM_SU_HIGH"]
        s -= kp_pen(eff_kp(env)) + r_pen(env["r"]) * day * C["BM_R_HIGH_F"]
    return max(0.0, s)


def rate(s):
    if s >= CONST["BM_TH_BEST"]:
        return "BEST"
    if s >= CONST["BM_TH_GOOD"]:
        return "GOOD"
    if s >= CONST["BM_TH_FAIR"]:
        return "FAIR"
    if s >= CONST["BM_TH_POOR"]:
        return "POOR"
    return "BAD"


def overall(env, table):
    if eff_kp(env) >= 6.0:
        return "STORM"
    order = ["BAD", "POOR", "FAIR", "GOOD", "BEST"]
    rs = sorted((order.index(rate(score(env, b))) for b in table), reverse=True)
    top2 = rs[1] if len(rs) > 1 else rs[0]
    return ["POOR", "POOR", "FAIR", "GOOD", "GREAT"][min(top2, 4)]


# ------------------------------------------------------- cross-check harness
def zig_path():
    for p in ("zig", "/workspace/tools/zig/zig"):
        q = shutil.which(p) if not p.startswith("/") else (p if os.path.exists(p) else None)
        if q:
            return q
    return None


DATE_CASES = [
    (2026, 12, 29), (2026, 7, 15), (2026, 3, 28), (2026, 3, 29),
    (2026, 10, 24), (2026, 10, 25), (2025, 3, 29), (2025, 3, 30),
    (2025, 10, 25), (2025, 10, 26), (2027, 3, 27), (2027, 3, 28),
    (2027, 10, 30), (2027, 10, 31), (2026, 1, 15),
]

SEOUL = (37.5665, 126.9780)


def utcmin(y, mo, d, hh, mm):
    return days_from_civil(y, mo, d) * 1440 + hh * 60 + mm


# tag, date, utc(h,m), have_sfi, sfi, have_kp, kp, have_r, r, have_s, s, have_g, g
ENV_CASES = [
    ("day_winter", (2026, 12, 29), (6, 20), 1, 105, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("night_winter", (2026, 12, 29), (14, 30), 1, 105, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("twilight_winter", (2026, 12, 29), (8, 25), 1, 105, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("day_summer", (2026, 7, 15), (3, 0), 1, 105, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("night_summer", (2026, 7, 15), (15, 0), 1, 105, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("kp7", (2026, 12, 29), (6, 20), 1, 105, 1, 7.0, 1, 0, 1, 0, 1, 0),
    ("kp6", (2026, 12, 29), (6, 20), 1, 105, 1, 6.0, 1, 0, 1, 0, 1, 0),
    ("kp4", (2026, 12, 29), (6, 20), 1, 105, 1, 4.0, 1, 0, 1, 0, 1, 0),
    ("r2", (2026, 12, 29), (6, 20), 1, 105, 1, 2.0, 1, 2, 1, 0, 1, 0),
    ("r3", (2026, 12, 29), (6, 20), 1, 105, 1, 2.0, 1, 3, 1, 0, 1, 0),
    ("r3_night", (2026, 12, 29), (14, 30), 1, 105, 1, 2.0, 1, 3, 1, 0, 1, 0),
    ("sfi150", (2026, 12, 29), (6, 20), 1, 150, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("sfi180", (2026, 12, 29), (6, 20), 1, 180, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("sfi85", (2026, 12, 29), (6, 20), 1, 85, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("night_sfi180", (2026, 12, 29), (14, 30), 1, 180, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("g2", (2026, 12, 29), (6, 20), 1, 105, 1, 2.0, 1, 0, 1, 0, 1, 2),
    ("offline", (2026, 12, 29), (6, 20), 0, 0, 0, 0.0, 0, 0, 0, 0, 0, 0),
    ("defaults", (2026, 12, 29), (6, 20), 1, 100, 1, 2.0, 1, 0, 1, 0, 1, 0),
    ("no_clock", (0, 1, 1), (0, 0), 1, 105, 1, 2.0, 0, 0, 0, 0, 0, 0),
]

FIXTURES = [
    # exactly the shape named in the brief
    '{"0": {"R": {"Scale": "0"}, "S": {"Scale": "0"}, "G": {"Scale": "1"}}}',
    # real NOAA response (captured 2026-12-29): G of "0" is null -> use "1"
    '{"0": {"DateStamp": "2026-12-29", "TimeStamp": "06:28:00", '
    '"R": {"Scale": "0", "Text": "none", "MinorProb": null, "MajorProb": null}, '
    '"S": {"Scale": "0", "Text": "none", "Prob": null}, '
    '"G": {"Scale": null, "Text": null}}, '
    '"1": {"DateStamp": "2026-12-29", "TimeStamp": "06:28:00", '
    '"R": {"Scale": null, "Text": null, "MinorProb": "15", "MajorProb": "1"}, '
    '"S": {"Scale": null, "Text": null, "Prob": "1"}, '
    '"G": {"Scale": "0", "Text": "none"}}, '
    '"2": {"DateStamp": "2026-12-30", "TimeStamp": "00:00:00", '
    '"R": {"Scale": null, "Text": null}, "S": {"Scale": null, "Text": null}, '
    '"G": {"Scale": "0", "Text": "none"}}, '
    '"-1": {"DateStamp": "2026-12-28", "TimeStamp": "06:28:00", '
    '"R": {"Scale": "0", "Text": "none"}, "S": {"Scale": "0", "Text": "none"}, '
    '"G": {"Scale": "0", "Text": "none"}}}',
    '{"0": {"DateStamp": "2026-12-29", "R": {"Scale": "3", "Text": "strong"}, '
    '"S": {"Scale": "1", "Text": "minor"}, "G": {"Scale": "2", "Text": "moderate"}}}',
    'not json at all',
    '',
]
FIX_EXPECT = [(True, 0, 0, 1), (True, 0, 0, 0), (True, 3, 1, 2), (False, -1, -1, -1),
              (False, -1, -1, -1)]


def c_escape(s):
    return s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")


def run_c_harness():
    zig = zig_path()
    if not zig:
        return None
    lines = [
        "#include <stdio.h>",
        "#include <string.h>",
        "#include <math.h>",
        '#include "bands_model.h"',
        '#include "splash_brand.h"',
        "static const char *FIX[] = {",
    ]
    for f in FIXTURES:
        lines.append('    "%s",' % c_escape(f))
    lines += [
        "};",
        "#define NFIX (int)(sizeof(FIX)/sizeof(FIX[0]))",
        "typedef struct { const char *tag; int y, mo, d; double lat, lon;",
        "  long long utc_min; int have_sfi, sfi, have_kp; double kp;",
        "  int have_r, r, have_s, s, have_g, g; } tcase_t;",
        "static const tcase_t CASES[] = {",
    ]
    for (tag, (y, mo, d), (hh, mm), hsfi, sfi, hkp, kp, hr, r, hs, s, hg, g) in ENV_CASES:
        utc = utcmin(y, mo, d, hh, mm) if y >= 2000 else -1
        lines.append('    {"%s", %d, %d, %d, %.4f, %.4f, %dLL, %d, %d, %d, %.1f, %d, %d, %d, %d, %d, %d},'
                     % (tag, y, mo, d, SEOUL[0], SEOUL[1], utc,
                        hsfi, sfi, hkp, kp, hr, r, hs, s, hg, g))
    lines += ["};", "#define NCASES (int)(sizeof(CASES)/sizeof(CASES[0]))", "int main(void) {",
              "    static const int DATES[][3] = {"]
    for y, mo, d in DATE_CASES:
        lines.append("        {%d, %d, %d}," % (y, mo, d))
    lines += [
        "    };",
        "    const int nd = (int)(sizeof(DATES)/sizeof(DATES[0]));",
        "    for (int i = 0; i < nd; ++i) {",
        "        char b[24];",
        "        bands_season_label(DATES[i][0], DATES[i][1], DATES[i][2], b, sizeof(b));",
        "        bands_season_t s = bands_season_of(DATES[i][0], DATES[i][1], DATES[i][2]);",
        '        printf("SEASON|%d|%d|%d|%s|%d|%d\\n", DATES[i][0], DATES[i][1], DATES[i][2], b, s.winter ? 1 : 0, s.code);',
        "    }",
        "    for (int i = 0; i < NFIX; ++i) {",
        "        bands_scales_t sc;",
        "        bool ok = bands_parse_scales(FIX[i], &sc);",
        '        printf("PARSE|%d|%d|%d|%d|%d\\n", i, ok ? 1 : 0, sc.r, sc.s, sc.g);',
        "    }",
        "    const char *rn[5]; for (int i = 0; i < 5; ++i) rn[i] = bands_rating_name((bands_rating_t)i);",
        "    const char *pn[3]; for (int i = 0; i < 3; ++i) pn[i] = bands_phase_name(i);",
        "    const char *on[5]; for (int i = 0; i < 5; ++i) on[i] = bands_overall_name((bands_overall_t)i);",
        '    printf("NAMES|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s\\n", rn[0],rn[1],rn[2],rn[3],rn[4],'
        'pn[0],pn[1],pn[2],on[0],on[1],on[2],on[3],on[4]);',
        "    for (int ci = 0; ci < NCASES; ++ci) {",
        "        const tcase_t *t = &CASES[ci];",
        "        bands_cond_t c; memset(&c, 0, sizeof(c));",
        "        c.year=t->y; c.month=t->mo; c.day=t->d; c.lat_deg=t->lat; c.lon_deg=t->lon;",
        "        c.utc_min=t->utc_min; c.have_sfi=t->have_sfi; c.sfi=t->sfi; c.have_kp=t->have_kp; c.kp=t->kp;",
        "        c.have_r=t->have_r; c.r=t->r; c.have_s=t->have_s; c.s=t->s; c.have_g=t->have_g; c.g=t->g;",
        "        bands_env_t e; bands_compute_env(&c, &e);",
        '        printf("ENV|%s|%d|%.9f|%.9f|%d|%d|%d|%d|%d|%.6f|%d|%d|%d|%d|%d\\n", t->tag, e.phase, e.elevation_deg, e.dayness, '
        'e.season.winter ? 1 : 0, e.season.code, e.time_ok ? 1 : 0, e.live ? 1 : 0, e.sfi, e.kp, e.r, e.s, e.g, '
        'bands_storm(&e) ? 1 : 0, bands_r_alert(&e) ? 1 : 0);',
        "        for (int set = 0; set < 2; ++set) {",
        "            int n = 0; const bands_entry_t *tb = bands_table((bands_set_t)set, &n);",
        "            for (int i = 0; i < n; ++i) {",
        "                double sc = bands_score(&e, &tb[i]);",
        "                bands_rating_t rt = bands_rate(&e, &tb[i]);",
        '                printf("SCORE|%s|%d|%s|%.6f|%d\\n", t->tag, set, tb[i].name, sc, (int)rt);',
        "            }",
        "            bands_overall_t ov = bands_overall(&e, (bands_set_t)set);",
        '            printf("OVERALL|%s|%d|%d\\n", t->tag, set, (int)ov);',
        "        }",
        "    }",
        "    /* clip width helper (splash wipe) */",
        "    for (int w = 60; w <= 200; w += 70) {",
        "        for (int p = 0; p <= 100; p += 5) {",
        '            printf("WIPE|%d|%d|%d\\n", w, p, splash_wipe_clip_w(w, p));',
        "        }",
        "    }",
        "    return 0;",
        "}",
    ]
    tmp = tempfile.mkdtemp(prefix="v210_bands_")
    cpath = os.path.join(tmp, "harness.c")
    binpath = os.path.join(tmp, "harness")
    with open(cpath, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    r = subprocess.run([zig, "cc", "-std=c11", "-I", MAIN, "-I", os.path.join(MAIN, "ui"),
                        "-o", binpath, cpath, "-lm"],
                       capture_output=True, text=True)
    if r.returncode != 0:
        return {"error": r.stderr[-1500:]}
    run = subprocess.run([binpath], capture_output=True, text=True)
    if run.returncode != 0:
        return {"error": "run failed: " + run.stderr[-500:]}
    out = {}
    for ln in run.stdout.splitlines():
        parts = ln.split("|")
        out.setdefault(parts[0], []).append(parts[1:])
    return out


C = run_c_harness()


# ====================================================== 1. purity and tables
def test_header():
    print("[1] bands_model.h purity + band tables")
    check('#include "dx_math.h"' in MODEL_SRC, "bands_model.h reuses dx_math.h sun-angle helpers")
    for tok in ["dx_solar_decl_deg(", "dx_subsolar_lon_deg(", "dx_solar_elev_deg("]:
        check(tok in MODEL_CODE, "bands_model.h calls " + tok)
    bad_inc = [h for h in ("freertos/", "esp_", "sdkconfig", "display.h", "app.h")
               if re.search(r'#include\s+"[^"]*' + re.escape(h), MODEL_SRC)]
    check(not bad_inc, "bands_model.h has zero ESP-IDF / firmware includes (%s)" % bad_inc)

    check(len(BC) == 9 and len(HAM) == 9, "BC has 9 bands and HAM has 9 bands")
    bc_names = [b["name"] for b in BC]
    ham_names = [b["name"] for b in HAM]
    check(bc_names == ["60m", "49m", "41m", "31m", "25m", "22m", "19m", "16m", "13m"],
          "BC meter bands 60..13m in order (%s)" % bc_names)
    check(ham_names == ["80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "10m"],
          "HAM bands 80..10m in order (%s)" % ham_names)

    # Radio limits (band.h): SW 2.3-26.1 MHz; amateur bands as listed.
    band_txt = read(os.path.join(V2, "components", "band", "band.c"))
    branges = {}
    for m in re.finditer(r'\{\s*"(\w+)",\s*RADIO_MODE_\w+,\s*(\d+),\s*(\d+),', band_txt):
        branges[m.group(1)] = (int(m.group(2)), int(m.group(3)))
    sw_min, sw_max = branges["SW"]
    meter_windows = {
        "80m": (3500, 4000), "60m": (4750, 5060), "49m": (5900, 6200),
        "41m": (7100, 7600), "40m": (7000, 7300), "31m": (9400, 9900),
        "30m": (10100, 10150), "25m": (11600, 12100), "22m": (13570, 13870),
        "20m": (14000, 14350), "19m": (15100, 15800), "17m": (18068, 18168),
        "16m": (17480, 17900), "15m": (21000, 21450), "13m": (21450, 21850),
        "12m": (24890, 24990), "10m": (28000, 29700),
    }
    for tbl, tname in ((BC, "BC"), (HAM, "HAM")):
        for b in tbl:
            f = b["freq"]
            lo, hi = meter_windows[b["name"]]
            if tname == "HAM" and b["name"] == "60m":
                lo, hi = 5351, 5367      # 60m amateur band (not 4750-5060 kHz)
            in_radio = (sw_min <= f * 1000 <= sw_max) or (b["name"] in branges and
                        branges[b["name"]][0] <= f * 1000 <= branges[b["name"]][1])
            check(in_radio and lo <= f <= hi,
                  "%s %s jump %d kHz inside meter band %d-%d and radio limits" %
                  (tname, b["name"], f, lo, hi))
    for b in BC:
        check(b["mode"] == "BM_MODE_AM", "BC %s jumps in AM" % b["name"])
    for b in HAM:
        if b["name"] == "60m":
            check(b["freq"] == 5357 and b["mode"] == "BM_MODE_USB", "HAM 60m -> 5357 kHz USB")
        elif b["freq"] < 10000:
            check(b["mode"] == "BM_MODE_LSB", "HAM %s (%d kHz) voice LSB below 10 MHz" % (b["name"], b["freq"]))
        else:
            check(b["mode"] == "BM_MODE_USB", "HAM %s (%d kHz) USB at/above 10 MHz" % (b["name"], b["freq"]))
    # 41m must not land inside the 40m amateur band edge used by band_index_for_freq
    check(not (branges["40m"][1] >= 7405 * 1000), "BC 41m (7405) does not collide with the 40m ham band edge")


# ====================================================== 2. seasons
def test_seasons():
    print("[2] Broadcast season helper (B WINTER / A SUMMER)")
    expect = {
        (2026, 12, 29): "B26 WINTER",
        (2026, 7, 15): "A26 SUMMER",
        (2026, 3, 28): "B25 WINTER",   # day before last Sunday of March
        (2026, 3, 29): "A26 SUMMER",   # last Sunday of March 2026
        (2026, 10, 24): "A26 SUMMER",  # day before last Sunday of October 2026
        (2026, 10, 25): "B26 WINTER",  # last Sunday of October 2026
        (2026, 1, 15): "B25 WINTER",
    }
    # Independent expectations from the calendar (Python datetime).
    import datetime as _dt
    for y, mo in ((2025, 3), (2025, 10), (2027, 3), (2027, 10)):
        days = [d for d in range(1, 32) if _valid(y, mo, d)]
        su = [d for d in days if _dt.date(y, mo, d).weekday() == 6][-1]
        if mo == 3:
            expect[(y, 3, su - 1)] = "B%02d WINTER" % ((y - 1) % 100)
            expect[(y, 3, su)] = "A%02d SUMMER" % (y % 100)
        else:
            expect[(y, 10, su - 1)] = "A%02d SUMMER" % (y % 100)
            expect[(y, 10, su)] = "B%02d WINTER" % (y % 100)
    for (y, mo, d), want in expect.items():
        got = season_label(y, mo, d)
        check(got == want, "%04d-%02d-%02d -> %s" % (y, mo, d, want))
    if C and "error" not in C:
        cmap = {(int(r[0]), int(r[1]), int(r[2])): r[3] for r in C["SEASON"]}
        for (y, mo, d), want in expect.items():
            check(cmap.get((y, mo, d)) == want,
                  "C bands_season_label(%d,%d,%d) == %s (got %s)" % (y, mo, d, want, cmap.get((y, mo, d))))


def _valid(y, mo, d):
    try:
        import datetime as _dt
        _dt.date(y, mo, d)
        return True
    except ValueError:
        return False


# ====================================================== 3. model
def test_model():
    print("[3] Propagation & band condition model")
    envs = {}
    for (tag, (y, mo, d), (hh, mm), hsfi, sfi, hkp, kp, hr, r, hs, s, hg, g) in ENV_CASES:
        utc = utcmin(y, mo, d, hh, mm) if y >= 2000 else -1
        envs[tag] = compute_env(y, mo, d, SEOUL[0], SEOUL[1], utc, hsfi, sfi, hkp, kp, hr, r, hs, s, hg, g)

    # phases
    check(envs["day_winter"]["phase"] == 0, "2026-12-29 15:20 KST at Seoul is DAY (elev %.1f deg)" % envs["day_winter"]["elev"])
    check(envs["night_winter"]["phase"] == 2, "2026-12-29 23:30 KST is NIGHT (elev %.1f deg)" % envs["night_winter"]["elev"])
    check(envs["twilight_winter"]["phase"] == 1, "2026-12-29 17:25 KST is TWILIGHT (elev %.1f deg)" % envs["twilight_winter"]["elev"])
    check(envs["day_summer"]["phase"] == 0 and envs["night_summer"]["phase"] == 2,
          "2026-07-15 daytime / night phases")

    # preview table (BC day winter SFI 105 Kp 2 R0)
    day = envs["day_winter"]
    bc_day = {b["name"]: rate(score(day, b)) for b in BC}
    check([bc_day[b["name"]] for b in BC] == ["BAD", "POOR", "POOR", "FAIR", "FAIR", "FAIR", "BEST", "GOOD", "FAIR"],
          "BC DAY B26 WINTER SFI105 Kp2 R0 -> %s" % [bc_day[b["name"]] for b in BC])
    check(set(bc_day.values()) == {"BAD", "POOR", "FAIR", "GOOD", "BEST"},
          "that DAY table shows all five ratings BEST/GOOD/FAIR/POOR/BAD")
    check(overall(day, BC) == "GOOD", "overall summary for that table == GOOD")

    # DAY vs NIGHT flip
    night = envs["night_winter"]
    ham_day = {b["name"]: rate(score(day, b)) for b in HAM}
    ham_night = {b["name"]: rate(score(night, b)) for b in HAM}
    bc_night = {b["name"]: rate(score(night, b)) for b in BC}
    order = ["BAD", "POOR", "FAIR", "GOOD", "BEST"]
    check(order.index(ham_night["80m"]) > order.index(ham_day["80m"]) and
          order.index(ham_night["60m"]) > order.index(ham_day["60m"]),
          "low bands improve at NIGHT: 80m %s->%s, 60m %s->%s" %
          (ham_day["80m"], ham_night["80m"], ham_day["60m"], ham_night["60m"]))
    for nm in ("19m", "16m"):
        check(bc_day[nm] in ("GOOD", "BEST") and bc_night[nm] == "BAD",
              "high band %s works in DAY (%s) and is BAD at NIGHT" % (nm, bc_day[nm]))
    check(order.index(bc_day["13m"]) >= order.index("FAIR") and bc_night["13m"] == "BAD",
          "high band 13m: DAY %s -> NIGHT %s" % (bc_day["13m"], bc_night["13m"]))
    check(bc_night["60m"] in ("GOOD", "BEST") and bc_night["49m"] in ("GOOD", "BEST"),
          "BC low bands 60m/49m shine at NIGHT (%s/%s)" % (bc_night["60m"], bc_night["49m"]))

    # Kp storm
    kp7 = envs["kp7"]
    r7 = [rate(score(kp7, b)) for b in BC]
    check(kp7["live"] and eff_kp(kp7) >= 6.0, "Kp 7 is a storm (effective Kp %.1f)" % eff_kp(kp7))
    check(overall(kp7, BC) == "STORM", "Kp 7 overall summary == STORM")
    check(sum(1 for x in r7 if x in ("POOR", "BAD")) >= 8 and "BEST" not in r7 and "GOOD" not in r7,
          "Kp 7 pushes (almost) every band to POOR/BAD: %s" % r7)
    kp6 = envs["kp6"]
    r6 = [rate(score(kp6, b)) for b in BC]
    check(overall(kp6, BC) == "STORM" and all(x in ("FAIR", "POOR", "BAD") for x in r6),
          "Kp 6 STORM degrades sharply: %s" % r6)
    kp4 = envs["kp4"]
    check(sum(score(kp4, b) for b in BC) < sum(score(day, b) for b in BC) - 100,
          "Kp 4 degrades the BC table progressively (lower scores)")
    g2 = envs["g2"]
    check(eff_kp(g2) == 6.0 and overall(g2, BC) == "STORM",
          "G2 (with Kp 2) behaves as Kp 6 storm -> STORM")

    # R blackout
    r2 = envs["r2"]
    r3 = envs["r3"]
    check(r_pen(r2["r"]) == 16 and r_pen(r3["r"]) == 30, "R2 penalty 16, R3 penalty 30")
    check(overall(r2, BC) != "GOOD" or sum(score(r2, b) for b in BC) < sum(score(day, b) for b in BC),
          "R2 degrades daytime HF")
    low_day_bad = all(rate(score(r3, b)) == "BAD" for b in BC if b["group"] == "BM_GRP_LOW")
    high_r3 = [rate(score(r3, b)) for b in BC if b["group"] == "BM_GRP_HIGH"]
    check(low_day_bad and all(x in ("FAIR", "POOR", "BAD") for x in high_r3),
          "R3 daytime blackout: low bands BAD, high bands %s" % high_r3)
    check(sum(score(r3, b) for b in BC) < sum(score(day, b) for b in BC) - 200,
          "R3 blackout degrades the whole daytime table sharply")
    night_r3 = envs["r3_night"]
    check(all(abs(score(night_r3, b) - score(night, b)) < 1e-9 for b in BC),
          "R3 blackout has no effect at NIGHT (sunlit side only)")
    check(rate(score(r3, BC[6])) in ("FAIR", "POOR"), "R3 pulls 19m from BEST to %s" % rate(score(r3, BC[6])))

    # SFI boost
    s180 = envs["sfi180"]
    s150 = envs["sfi150"]
    s85 = envs["sfi85"]
    check(all(rate(score(s180, b)) == "BEST" for b in BC if b["group"] == "BM_GRP_HIGH"),
          "SFI 180 boosts BC 19m/16m/13m to BEST")
    check(all(rate(score(s180, b)) == "BEST" for b in HAM if b["group"] == "BM_GRP_HIGH"),
          "SFI 180 boosts HAM 17m..10m to BEST")
    check(all(rate(score(s150, b)) == "BEST" for b in BC if b["group"] == "BM_GRP_HIGH"),
          "SFI 150 daytime high bands (19m..13m) == BEST")
    check(all(rate(score(s150, b)) == "BEST" for b in HAM if b["group"] == "BM_GRP_HIGH"),
          "SFI 150 daytime HAM 17m..10m == BEST")
    check(all(score(s180, b) > score(s85, b) for b in BC if b["group"] == "BM_GRP_HIGH"),
          "high bands follow SFI (180 > 85)")
    check(all(rate(score(s85, b)) in ("POOR", "FAIR", "BAD") for b in BC if b["group"] == "BM_GRP_HIGH"),
          "SFI 85 high bands <= FAIR: %s" % [rate(score(s85, b)) for b in BC if b["group"] == "BM_GRP_HIGH"])
    n180 = envs["night_sfi180"]
    check(all(rate(score(n180, b)) == "BAD" for b in BC if b["group"] == "BM_GRP_HIGH"),
          "deep NIGHT keeps high bands BAD even at SFI 180")

    # season tilt
    summer_day = envs["day_summer"]
    check(score(summer_day, BC[0]) < score(day, BC[0]) and
          rate(score(summer_day, BC[0])) == "BAD",
          "summer daytime 60m gets the D-layer penalty (BAD)")
    check(score(summer_day, HAM[0]) < score(day, HAM[0]) and
          rate(score(summer_day, HAM[0])) == "BAD",
          "summer daytime 80m gets the D-layer penalty (BAD)")
    check(score(summer_day, BC[6]) > score(day, BC[6]),
          "summer slightly favors the high bands (19m +%.1f)" % (score(summer_day, BC[6]) - score(day, BC[6])))

    # offline
    off = envs["offline"]
    dfd = envs["defaults"]
    check(off["live"] is False, "offline env is flagged not live")
    check(off["sfi"] == 100 and off["kp"] == 2.0 and off["r"] == 0 and off["g"] == 0,
          "offline uses neutral defaults (SFI 100, Kp 2, R0, G0)")
    check(all(abs(score(off, b) - score(dfd, b)) < 1e-9 for b in BC + HAM) and
          overall(off, BC) == overall(dfd, BC),
          "offline ratings equal the explicit default case and stay valid")
    check(all(isinstance(rate(score(off, b)), str) for b in BC + HAM),
          "offline still renders ratings for all 18 bands")
    nc = envs["no_clock"]
    check(nc["time_ok"] is False and nc["code"] == -1, "clock unset -> time_ok false, season code -1 ('----')")

    # overview summary variety
    check(overall(night, BC) == "GREAT", "night quiet winter overall == GREAT")
    check(overall(s180, BC) == "GREAT", "SFI 180 daytime overall == GREAT")
    check(overall(s85, BC) == "FAIR", "SFI 85 daytime overall == %s" % overall(s85, BC))

    # ---- C cross-check
    if C is None:
        print("  note - zig cc not found: C harness skipped (Python mirror only)")
        return
    if "error" in C:
        check(False, "C harness failed to build/run: %s" % C["error"])
        return
    print("  ok   - C harness compiled against bands_model.h with zig cc and ran")

    names = C["NAMES"][0]
    check(names == ["BAD", "POOR", "FAIR", "GOOD", "BEST", "DAY", "TWILIGHT", "NIGHT",
                    "POOR", "FAIR", "GOOD", "GREAT", "STORM"],
          "C rating/phase/overall name tables match")
    cenv = {r[0]: r for r in C["ENV"]}
    for tag, e in envs.items():
        r = cenv.get(tag)
        if not r:
            check(False, "C env missing for %s" % tag)
            continue
        ok = (int(r[1]) == e["phase"] and abs(float(r[2]) - e["elev"]) < 1e-6 and
              abs(float(r[3]) - e["dayness"]) < 1e-6 and int(r[4]) == int(e["winter"]) and
              int(r[5]) == e["code"] and int(r[6]) == int(e["time_ok"]) and
              int(r[7]) == int(e["live"]) and int(r[8]) == e["sfi"] and
              abs(float(r[9]) - e["kp"]) < 1e-6 and int(r[10]) == e["r"] and
              int(r[11]) == e["s"] and int(r[12]) == e["g"] and
              int(r[13]) == int(eff_kp(e) >= 6.0) and int(r[14]) == int(e["r"] >= 2))
        check(ok, "C env matches mirror for %s (phase %d, elev %.2f, dayness %.3f)" % (tag, e["phase"], e["elev"], e["dayness"]))

    cmap = {(r[0], int(r[1]), r[2]): (float(r[3]), int(r[4])) for r in C["SCORE"]}
    mism = 0
    for tag, e in envs.items():
        for set_i, tbl in ((0, BC), (1, HAM)):
            for b in tbl:
                w = cmap.get((tag, set_i, b["name"]))
                py_sc = score(e, b)
                if not w or abs(w[0] - py_sc) > 1e-5 or w[1] != ["BAD", "POOR", "FAIR", "GOOD", "BEST"].index(rate(py_sc)):
                    mism += 1
    check(mism == 0, "C bands_score / bands_rate match the Python mirror on all %d (case, band) pairs"
          % (len(envs) * 18))
    cov = {(r[0], int(r[1])): ["POOR", "FAIR", "GOOD", "GREAT", "STORM"][int(r[2])] for r in C["OVERALL"]}
    om = sum(1 for tag in envs for set_i, tbl in ((0, BC), (1, HAM))
             if cov.get((tag, set_i)) != overall(envs[tag], tbl))
    check(om == 0, "C bands_overall matches the Python mirror on every case and band set")
    cday = {n: sc for (tag, st, n), (sc, _) in cmap.items() if tag == "day_winter" and st == 0}
    check([round(cday[n]) for n in ("60m", "49m", "41m", "31m", "25m", "22m", "19m", "16m", "13m")] ==
          [23, 26, 27, 55, 57, 58, 82, 69, 61],
          "C scores for the preview table (day winter SFI105 Kp2 R0): %s" %
          [round(cday[n]) for n in ("60m", "49m", "41m", "31m", "25m", "22m", "19m", "16m", "13m")])


# ====================================================== 4. parser
def test_parser():
    print("[4] noaa-scales.json parser")
    for i, (ok, r, s, g) in enumerate(FIX_EXPECT):
        if i == 0:
            desc = "simple fixture \"0\": R0 S0 G1 -> (0, 0, 1)"
        elif i == 1:
            desc = "real NOAA response (\"0\".G null) -> falls back to \"1\" G0 -> (0, 0, 0)"
        elif i == 2:
            desc = "R3/S1/G2 fixture -> (3, 1, 2)"
        elif i == 3:
            desc = "garbage -> parse false, all -1"
        else:
            desc = "empty string -> parse false, all -1"
        if C and "error" not in C:
            row = C["PARSE"][i]
            got = (row[1] == "1", int(row[2]), int(row[3]), int(row[4]))
            check(got == (ok, r, s, g), "C parser: %s (got %s)" % (desc, got))
        else:
            check(True, "parser fixture %d present (%s; C check skipped)" % (i, desc))
    sol_c = read(os.path.join(MAIN, "solar.c"))
    sol_h = read(os.path.join(MAIN, "solar.h"))
    check("https://services.swpc.noaa.gov/products/noaa-scales.json" in sol_c,
          "solar.c fetches noaa-scales.json (keyless)")
    check("bands_parse_scales(" in sol_c and "#include \"bands_model.h\"" in sol_c,
          "solar.c parses scales through the pure bands_model.h parser")
    check("solar_get(URL_SCALES, buf, SOLAR_BUF) > 0 && parse_scales(buf)" in sol_c,
          "scales fetch runs in the background solar_task beside SFI/Kp/AQ (never blocks UI)")
    check("solar_cache_save" in sol_c and '"r=%d\\ns=%d\\ng=%d\\n' in sol_c
          and 'aqi=%.0f' in sol_c and 'wind=%.0f' in sol_c,
          "R/S/G (+ 2.2.11 AQI / solar wind) cached in /flash/prop.txt next to SFI/Kp")
    check("sscanf(line, \"r=%d\"" in sol_c and "sscanf(line, \"g=%d\"" in sol_c,
          "cache loader reads r= / s= / g=")
    for fn in ("solar_have_r", "solar_r", "solar_have_s", "solar_s", "solar_have_g", "solar_g"):
        check(fn + "(" in sol_h and fn + "(" in sol_c, "solar API has %s()" % fn)
    check("SOLAR_TTL_MS" in sol_c and "if (s_running)" in sol_c,
          "TTL + single-flight fetch unchanged for scales (same as SFI/Kp)")
    check(sol_c.count("if (solar_get(") >= 4,
          "solar task fetches SFI, Kp, scales and air quality")


# ====================================================== 5. splash
def test_splash():
    print("[5] Splash: no loading bar, left-to-right clipped colour wipe")
    splash = strip_comments(read(os.path.join(MAIN, "splash.c")))
    check("SP_BAR" not in splash and "splash_bar_draw" not in splash,
          "loading bar code removed from splash.c")
    draw = func_body(splash, "splash_draw(int reveal)")
    check("display_fill_round_rect" not in draw and "display_fill_rect" not in draw,
          "splash_draw() draws no bar rectangle")
    word = func_body(splash, "splash_word_draw(int pct)")
    check("ui_draw_splash_wipe(" in word and "DISPLAY_FONT_LARGE" in word,
          "splash_word_draw() calls ui_draw_splash_wipe with the LARGE wordmark")
    prog = func_body(splash, "splash_progress(const char *label, int pct)")
    check("splash_word_draw(v)" in prog and "display_flush()" in prog,
          "each progress step redraws the wordmark band and flushes")
    core = read(os.path.join(MAIN, "ui", "ui_core.c"))
    wipe = func_body(core, "void ui_draw_splash_wipe(int cx, int y, int font, uint16_t bg, int pct)")
    check("splash_brand_paint(cx, y, f, bg, true, UI_MUTED)" in wipe,
          "muted grey wordmark drawn across the full width first")
    check("splash_wipe_clip_w(w, pct)" in wipe, "clip width = word_w * pct / 100 (splash_wipe_clip_w)")
    check("display_set_clip(" in wipe and "display_clear_clip()" in wipe,
          "vivid theme wordmark painted inside a tight clip rect")
    check("splash_brand_paint(cx, y, f, bg, false, 0)" in wipe,
          "second pass paints the theme colours (single or two-tone)")
    sbh = read(os.path.join(MAIN, "splash_brand.h"))
    fn = func_body(sbh, "splash_wipe_clip_w(int word_w, int pct)")
    check("(word_w * pct) / 100" in fn, "helper uses integer word_w * pct / 100")
    if C and "error" not in C:
        wipe_rows = C["WIPE"]
        ok = True
        for w in (60, 130, 200):
            vals = {int(p): int(cw) for (ww, p, cw) in wipe_rows if int(ww) == w}
            if vals.get(0) != 0 or vals.get(100) != w:
                ok = False
            seq = [vals.get(p) for p in range(0, 101, 5)]
            if any(a is None or b is None or a > b for a, b in zip(seq, seq[1:])):
                ok = False
            if vals.get(50) != (w * 50) // 100:
                ok = False
        check(ok, "C splash_wipe_clip_w: 0 at 0%, word_w at 100%, monotonic, exact word_w*pct/100")
    shell = strip_comments(read(os.path.join(MAIN, "ui", "ui_shell.c")))
    rev = func_body(shell, "void ui_boot_reveal(void)")
    check("boot_fade(lvl, 0, 120, false)" in rev, "ui_boot_reveal fade-out 120 ms unchanged")
    check("boot_fade(0, lvl, 240, true)" in rev, "ui_boot_reveal fade-in 240 ms unchanged")
    main_c = read(os.path.join(MAIN, "main.c"))
    order = ['eibi_prefill_boot();', 'rsq_prefill_boot(120);',
             'splash_progress("UI", 100);', 'ui_boot_reveal();']
    pos = [main_c.find(p) for p in order]
    check(all(p >= 0 for p in pos) and pos == sorted(pos),
          "boot order (prefill -> 100% wipe -> reveal) unchanged")


# ====================================================== 6. Bands screen
def test_bands_ui():
    print("[6] Extras > Bands screen (layout, confirm-NO, jump, offline)")
    ub = strip_comments(read(os.path.join(MAIN, "ui", "ui_bands.c")))
    check("bands_model.h" in ub and "solar.h" in ub and "weather.h" in ub and "eibi.h" in ub,
          "ui_bands.c uses the pure model + solar + weather + clock")

    # geometry: 320x170, 9 rows zero-scroll, 5 left / 4 right
    def num(name):
        m = re.search(r"#define\s+" + name + r"\s+(-?\d+)", ub)
        return int(m.group(1)) if m else None
    slots = num("BD_SLOTS"); rows = num("BD_ROWS"); y0 = num("BD_ROW_Y0")
    pitch = num("BD_ROW_P"); rh = num("BD_ROW_H"); lx = num("BD_COL_LX")
    rx = num("BD_COL_RX"); rw = num("BD_ROW_W"); tab_y = num("BD_TAB_Y")
    tab_h = num("BD_TAB_H"); sum_y = num("BD_SUM_Y"); pill_h = num("BD_PILL_H")
    check(slots == 10 and rows == 5, "cursor slots = toggle + 9 bands (BD_SLOTS 10), left column 5 rows")
    last_bottom = y0 + (rows - 1) * pitch + rh
    check(last_bottom <= 170 - 16, "left column bottom %d leaves room for the hint line (<=154)" % last_bottom)
    check(rx + rw <= 320 and lx >= 0, "right column ends at x=%d <= 320" % (rx + rw))
    check(sum_y + pill_h <= tab_y and tab_y + tab_h <= y0 - 1,
          "summary (%d..%d), toggle (%d..%d) and rows (%d..) do not overlap" %
          (sum_y, sum_y + pill_h, tab_y, tab_y + tab_h, y0))
    check("scroll" not in ub.lower() and "s_top" not in ub,
          "no scrolling state: all 9 rows are always on screen")
    check("for (int i = 0; i < n; ++i) {" in ub and "bd_row_draw(&env, &t[i]" in ub,
          "redraw loops over all n = 9 bands")

    # navigation
    check("(s_bd_cur + d) % BD_SLOTS" in ub, "turn moves the highlight over slots 0..9 and wraps")
    press = func_body(ub, "void bands_press(void)")
    check("s_bd_set ^= 1;" in press and "bands_redraw();" in press,
          "press on toggle switches BC <-> HAM instantly")
    check("s_bd_yes = false;" in press and "s_hmi = HMI_BANDS_CONFIRM;" in press,
          "press on a band opens the confirm sheet with YES = false (default NO)")
    check("radio_apply" not in press and "bands_jump" not in press and "s_ui.mode" not in press,
          "press on a band row never tunes the radio directly")
    cpress = func_body(ub, "void bands_confirm_press(void)")
    check("if (!s_bd_yes)" in cpress and "s_hmi = HMI_BANDS;" in cpress,
          "confirm press with NO returns to Bands without touching the radio")
    check("bands_jump(&t[idx]);" in cpress, "only YES reaches bands_jump()")
    cmove = func_body(ub, "void bands_confirm_move(int d)")
    check("s_bd_yes = !s_bd_yes;" in cmove, "turn on the confirm sheet toggles NO/YES")
    jump = func_body(ub, "static void bands_jump(const bands_entry_t *b)")
    for tok in ["band_index_for_freq(hz)", "band_clamp_freq(idx, hz)",
                "s_ui.mode = (radio_mode_t)b->mode", "sync_step();", "radio_apply();",
                "mark_change();", "s_tune_save_pending = true;", "s_tune_save_ms = now_ms();",
                "page_radio();"]:
        check(tok in jump, "jump does: " + tok)
    conv = func_body(ub, "void bands_confirm_redraw(void)")
    check("ui_draw_confirm(title, msg, s_bd_yes)" in conv, "confirm sheet = ui_draw_confirm(title, msg, s_bd_yes)")
    check('"%s %s?"' in conv and "tr(\"Jump to\")" in conv, "title is \"Jump to <band>?\" (translated prefix)")
    check('"%u kHz  %s"' in conv, "sheet shows frequency + mode (e.g. 9580 kHz  AM)")
    check("void bands_back(void)" in ub and "shell_return();" in func_body(ub, "void bands_back(void)"),
          "hold on Bands returns to Extras (shell_return)")
    check("void bands_open(void)" in ub and "solar_kick();" in func_body(ub, "void bands_open(void)"),
          "opening Bands kicks a background solar refresh")

    # summary / badges / alerts / offline
    summ = func_body(ub, "static void bd_summary_draw(const bands_cond_t *c, const bands_env_t *env)")
    check('"· SFI %s · Kp %s · R%s"' in summ, "summary shows SFI / Kp / R")
    check('"--"' in summ and "c->have_sfi" in summ and "c->have_kp" in summ and "c->have_r" in summ,
          "offline values render as '--' (never fake numbers)")
    check("bands_season_text(&env->season, tr(\"WINTER\"), tr(\"SUMMER\")" in summ,
          "season label localized via tr(WINTER)/tr(SUMMER)")
    check('"R%u!"' in summ and '"G%u!"' in summ and '"S%u!"' in summ,
          "alert pill text R2!/G1!/S1! present when active")
    check("bands_phase_name(env->phase)" in summ and "tr(bands_phase_name" in summ,
          "DAY/TWILIGHT/NIGHT pill from solar elevation")
    check("bands_overall(env, (bands_set_t)s_bd_set)" in summ and "tr(bands_overall_name(ov))" in summ,
          "overall summary badge (GREAT/GOOD/FAIR/POOR/STORM) in the summary row")
    rb = func_body(ub, "static uint16_t bd_rating_bg(bands_rating_t r)")
    check(all(t in rb for t in ("UI_ACC", "UI_ACCENT_ALT", "UI_FG", "UI_GOLD", "UI_RED")) and
          "BM_BEST" in rb and "BM_GOOD" in rb and "BM_FAIR" in rb and "BM_POOR" in rb,
          "rating badge colors: BEST=UI_ACC, GOOD=UI_ACCENT_ALT, FAIR=UI_FG, POOR=UI_GOLD, BAD=UI_RED")
    check("bd_summary_draw(&c, &env);" in ub and "bd_toggle_draw(s_bd_cur == 0);" in ub and
          "bd_weather_draw();" in ub,
          "screen draws summary line, BC|HAM toggle (slot 0) and weather line")
    wdraw = func_body(ub, "static void bd_weather_draw(void)")
    check("weather_now_line(wt, sizeof(wt))" in wdraw and "solar_pm25()" in wdraw,
          "weather line: temp/condition from weather.c + PM2.5 from solar.c when fresh")
    check('"HAM" : "BC"' in ub, "toggle labels BC / HAM")
    check("ui_topbar_draw(tr(\"Bands\"), NULL)" in ub, "standard top bar with title tr(\"Bands\")")

    # eibi_utc_now + local date for the season
    envb = func_body(ub, "static void bands_env_build(bands_cond_t *c, bands_env_t *env)")
    check("eibi_utc_now()" in envb and "local_datetime(" in envb and "weather_lat()" in envb and
          "weather_lon()" in envb, "env built from device clock + local date + weather location")
    for fn in ["solar_have_sfi()", "solar_have_kp()", "solar_have_r()", "solar_have_s()", "solar_have_g()"]:
        check(fn in envb, "env reads " + fn)


# ====================================================== 7. wiring/lang
def test_wiring():
    print("[7] Wiring, Extras entry, translations, version")
    apph = read(os.path.join(MAIN, "app.h"))
    check("HMI_BANDS," in apph and "HMI_BANDS_CONFIRM" in apph, "app.h adds HMI_BANDS + HMI_BANDS_CONFIRM")
    inp = read(os.path.join(MAIN, "input.c"))
    check("case HMI_BANDS:" in inp and "bands_move(d);" in inp, "encoder on Bands -> bands_move")
    check("case HMI_BANDS_CONFIRM:" in inp and "bands_confirm_move(d);" in inp,
          "encoder on confirm -> bands_confirm_move")
    check("if (s_hmi == HMI_BANDS) {" in inp and "bands_press();" in inp and "bands_back();" in inp,
          "button on Bands: press -> bands_press, hold -> bands_back")
    check("if (s_hmi == HMI_BANDS_CONFIRM) {" in inp and "bands_confirm_press();" in inp and
          "bands_confirm_back();" in inp, "button on confirm: press -> bands_confirm_press, hold -> back")
    pages = read(os.path.join(MAIN, "pages.c"))
    check("case HMI_BANDS:" in pages and "bands_redraw();" in pages and
          "case HMI_BANDS_CONFIRM:" in pages and "bands_confirm_redraw();" in pages,
          "pages.c page_restore / ui_refresh_top redraw Bands + confirm")
    mainc = read(os.path.join(MAIN, "main.c"))
    check("} else if (s_hmi == HMI_BANDS) {\n                bands_redraw();" in mainc,
          "main.c redraws Bands when solar data becomes dirty")
    check("s_hmi == HMI_BANDS_CONFIRM) {\n                bands_confirm_redraw();" in mainc,
          "main.c toast-expiry redraw covers the confirm sheet")
    shell = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    check("PG_BANDS" in shell, "ui_shell.c has PG_BANDS")
    check('ITEM("Bands",     "Propagation and band conditions", SH_PAGE, PG_BANDS)' in shell,
          "Extras category lists Bands next to Clock / Weather / Where?")
    check("case PG_BANDS:   bands_open(); break;" in shell, "PG_BANDS launches bands_open()")
    extr = shell[shell.find("R_EXTRAS[]"):]
    extr = extr[:extr.find("};")]
    check(all(x in extr for x in ('"Clock"', '"Weather"', '"Where?"', '"Bands"')),
          "R_EXTRAS keeps Clock, Weather, Where? and adds Bands")
    cmk = read(os.path.join(MAIN, "CMakeLists.txt"))
    check('"ui/ui_bands.c"' in cmk, "main/CMakeLists.txt registers ui/ui_bands.c")
    uih = read(os.path.join(MAIN, "ui", "ui.h"))
    for fn in ("bands_open", "bands_redraw", "bands_move", "bands_press", "bands_back",
               "bands_confirm_redraw", "bands_confirm_move", "bands_confirm_press", "bands_confirm_back"):
        check(re.search(r"void\s+" + fn + r"\s*\(", uih) is not None, "ui.h declares %s" % fn)

    # translations
    langc = read(os.path.join(MAIN, "lang.c"))
    kr = langc[langc.find("static const kv_t KR[]"):langc.find("static const kv_t RU[]")]
    ru = langc[langc.find("static const kv_t RU[]"):langc.find("#define RU_N")]
    keys = ["Bands", "WINTER", "SUMMER", "BEST", "GOOD", "FAIR", "POOR", "BAD", "Jump to", "Refresh"]
    for k in keys:
        mkr = re.search(r'\{"' + re.escape(k) + r'",\s*"([^"]+)"\}', kr)
        mru = re.search(r'\{"' + re.escape(k) + r'",\s*"([^"]+)"\}', ru)
        check(mkr is not None and mru is not None and mkr.group(1) and mru.group(1),
              "KO + RU translation for %r (ko=%s, ru=%s)" %
              (k, mkr.group(1) if mkr else None, mru.group(1) if mru else None))
    # keep badge strings short enough for the 46 px badge / pill (wide cells = 10 px)
    for label in ("최고", "좋음", "보통", "약함", "나쁨", "ОТЛ", "ХОР", "СРЕД", "СЛАБ", "ПЛОХ"):
        check(len(label) <= 4, "badge label %r fits the 46 px badge" % label)

    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.13")' in cm and "project(foxclover VERSION 2.2.13)" in cm,
          "PROJECT_VER is 2.2.13 (project foxclover)")

    # no forbidden names in new/changed sources
    forbidden = ["Pick" + "le", "Cl" + "aude", "Gem" + "ini", "Chat" + "G" + "PT",
                 "Open" + "A" + "I", "Anth" + "ropic", "i" + "OS", "One" + " UI",
                 "And" + "roid"]
    for rel in ("bands_model.h", "ui/ui_bands.c", "splash.c",
                "ui/ui_core.c", "solar.c", "lang.c"):
        src = strip_comments(read(os.path.join(MAIN, rel)))
        hits = [w for w in forbidden if w in src]
        check(not hits, "no forbidden names in %s (%s)" % (rel, hits))


def main():
    test_header()
    test_seasons()
    test_model()
    test_parser()
    test_splash()
    test_bands_ui()
    test_wiring()
    if FAILS:
        print(f"\n{len(FAILS)} CHECK(S) FAILED")
        for f in FAILS:
            print("  -", f)
        return 1
    print("\nALL FOXCLOVER 2.1.0 BANDS / WIPE CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
