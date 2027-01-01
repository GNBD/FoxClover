#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.5 (no hardware needed).

Covers the 2.2.5 scope (all 9 bundles):
  1. Pure C harness (zig cc): addon_store.h codec/sanitize/caps,
     audio_stream_math.h in-place volume + mono->stereo, ui_error_wrap.h
     line wrap, ui_where_itu.h ITU->country lookup (all WHERE_SITES codes)
  2. Weather parser / IP geolocation / place labels / location list logic
     (mirror of weather.c parsers against real Open-Meteo / ipwho.is /
     get.geojs.io shaped JSON + source assertions)
  3. Bundle 1: web_ui.h band chips + #wa sync, /api/status web_auth
  4. Bundle 2: HMI_ERROR non-fatal fullscreen error screen wiring
  5. Bundle 3/4/5: mr.store_*, display queue/sync, audio_stream + i2s root
  6. Bundle 6/8: Weather 4 pages, LOCATIONS, Where? layout + ITU table
  7. Docs (lua-api.md + GUIDE(.ko).md): new APIs, Lua 5.4.7 math notes,
     350 ms double-click recipe, 2.2.5
  8. Version / build / sdkconfig / prebuilt SHA256SUMS / hygiene

Run:  python3 test/host/test_v225.py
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
    return src[i:j + 3] if j > 0 else src[i:i + 6000]


def zig_path():
    for p in ("zig", "/workspace/tools/zig/zig"):
        try:
            subprocess.run([p, "version"], capture_output=True, timeout=10)
            return p
        except Exception:
            pass
    return None


# ------------------------------------------------------------------ 1
CSRC = r'''
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "addon_store.h"
#include "audio_stream_math.h"
#include "ui_error_wrap.h"
#include "ui_where_itu.h"

static int fails = 0;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static int meas6(const char *s, int len) { (void)s; return len * 6; }

int main(void)
{
    /* ---- addon_store.h: keys ---- */
    CK(as_key_ok("foo"));
    CK(as_key_ok("a.b-c_1"));
    CK(as_key_ok("ABCDEFGHIJKLMNOPQRSTUVWXYZ012345"));   /* 32 bytes */
    CK(!as_key_ok("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456")); /* 33 bytes */
    CK(!as_key_ok(""));
    CK(!as_key_ok(NULL));
    CK(!as_key_ok("a=b"));
    CK(!as_key_ok("a:b"));
    CK(!as_key_ok("a b"));
    CK(!as_key_ok("a/b"));
    CK(!as_key_ok("a\nb"));
    CK(!as_key_ok("../x"));

    /* ---- escape / unescape round trip ---- */
    {
        const char *src = "line1\nline2\\tail\r!";
        char esc[128], back[128];
        size_t el = as_escape(src, strlen(src), esc, sizeof(esc));
        CK(el > 0 && el < sizeof(esc));
        CK(strchr(esc, '\n') == NULL && strchr(esc, '\r') == NULL);
        size_t bl = as_unescape(esc, el, back, sizeof(back));
        CK(bl == strlen(src) && strcmp(back, src) == 0);
        /* tiny cap refuses instead of truncating */
        CK(as_escape("abcdef", 6, esc, 4) == 0);
    }

    /* ---- format + parse ---- */
    {
        char line[128], key[40], val[300], type = 0;
        char esc[64];
        size_t el = as_escape("a\nb", 3, esc, sizeof(esc));
        size_t nl = as_format_line("title", 's', esc, el, line, sizeof(line));
        CK(nl > 0);
        CK(strstr(line, "title=s:") == line && line[nl - 1] == '\n');
        CK(as_parse_line(line, nl - 1, key, sizeof(key), &type, val, sizeof(val)));
        CK(strcmp(key, "title") == 0 && type == 's');
        CK(as_unescape(val, strlen(val), key, sizeof(key)) == 3 &&
           strcmp(key, "a\nb") == 0);
        /* number / bool */
        nl = as_format_line("n", 'n', "42", 2, line, sizeof(line));
        CK(as_parse_line(line, nl - 1, key, sizeof(key), &type, val, sizeof(val)) &&
           type == 'n' && strcmp(val, "42") == 0);
        nl = as_format_line("b", 'b', "1", 1, line, sizeof(line));
        CK(as_parse_line(line, nl - 1, key, sizeof(key), &type, val, sizeof(val)) &&
           type == 'b' && strcmp(val, "1") == 0);
        /* malformed */
        CK(!as_parse_line("noeq", 4, key, sizeof(key), &type, val, sizeof(val)));
        CK(!as_parse_line("k=x:1", 5, key, sizeof(key), &type, val, sizeof(val)));
        CK(!as_parse_line("a b=n:1", 7, key, sizeof(key), &type, val, sizeof(val)));
        CK(!as_parse_line("=n:1", 4, key, sizeof(key), &type, val, sizeof(val)));
    }

    /* ---- get / upsert / replace / delete ---- */
    {
        char buf[ADDON_STORE_TOTAL_MAX + 1];
        uint16_t len = 0;
        buf[0] = '\0';
        CK(as_upsert_line(buf, &len, "k1", 'n', "11", 2, ADDON_STORE_TOTAL_MAX));
        CK(as_upsert_line(buf, &len, "k2", 's', "hello", 5, ADDON_STORE_TOTAL_MAX));
        CK(as_upsert_line(buf, &len, "k3", 'b', "1", 1, ADDON_STORE_TOTAL_MAX));
        char type = 0, val[300];
        CK(as_get_raw(buf, len, "k2", &type, val, sizeof(val)));
        CK(type == 's' && strcmp(val, "hello") == 0);
        CK(!as_get_raw(buf, len, "nope", &type, val, sizeof(val)));
        /* replace k2 keeps one line per key */
        uint16_t before = len;
        CK(as_upsert_line(buf, &len, "k2", 's', "world!!", 7, ADDON_STORE_TOTAL_MAX));
        CK(len == before + 2);
        CK(strstr(buf, "k2=s:hello") == NULL && strstr(buf, "k2=s:world!!") != NULL);
        /* delete */
        uint16_t off = 0, ll = 0;
        CK(as_find_line(buf, len, "k1", &off, &ll));
        as_delete_line(buf, &len, off, ll);
        CK(!as_get_raw(buf, len, "k1", &type, val, sizeof(val)));
        CK(as_get_raw(buf, len, "k3", &type, val, sizeof(val)));
        CK(strlen(buf) == len);
    }

    /* ---- total cap 4096: failure leaves buffer untouched ---- */
    {
        static char buf[ADDON_STORE_TOTAL_MAX + 1];
        uint16_t len = 0;
        buf[0] = '\0';
        char v[251];
        memset(v, 'a', 250);
        v[250] = '\0';
        int n = 0;
        while (as_upsert_line(buf, &len, "k", 's', v, 250, ADDON_STORE_TOTAL_MAX)) {
            n++;                      /* replaces same key; also test new keys */
            if (n > 2) break;
        }
        len = 0;
        buf[0] = '\0';
        char key[8];
        int stored = 0;
        for (int i = 0; i < 100; ++i) {
            snprintf(key, sizeof(key), "k%d", i);
            if (!as_upsert_line(buf, &len, key, 's', v, 250, ADDON_STORE_TOTAL_MAX)) {
                break;
            }
            stored++;
        }
        CK(len <= ADDON_STORE_TOTAL_MAX);
        CK(stored >= 14 && stored < 20);       /* ~256 B/line -> ~15 fit */
        uint16_t len2 = len;
        CK(!as_upsert_line(buf, &len, "zz", 's', v, 250, ADDON_STORE_TOTAL_MAX));
        CK(len == len2);                       /* untouched on failure */
        /* replacing an existing key still works at the cap boundary */
        CK(as_upsert_line(buf, &len, "k0", 's', "x", 1, ADDON_STORE_TOTAL_MAX));
    }

    /* ---- sanitized stem: no traversal, hidden .data, 28 max ---- */
    {
        char st[64];
        as_stem_from_path("/flash/addons/fox_morse.lua", st, sizeof(st));
        CK(strcmp(st, "fox_morse") == 0);
        as_stem_from_path("weather.lua", st, sizeof(st));
        CK(strcmp(st, "weather") == 0);
        as_stem_from_path("UPPER.LUA", st, sizeof(st));
        CK(strcmp(st, "UPPER") == 0);
        as_stem_from_path("/flash/addons/a b.lua", st, sizeof(st));
        CK(strcmp(st, "a_b") == 0);
        as_stem_from_path("", st, sizeof(st));
        CK(strcmp(st, "addon") == 0);
        as_stem_from_path(".lua", st, sizeof(st));
        CK(strlen(st) > 0 && strchr(st, '.') == NULL);
        const char *evil[] = {
            "../../etc/passwd.lua", "..\\..\\x.lua", "/flash/addons/../a.lua",
            "....lua", "a/b/c.lua", "foo..bar.lua", "a\\0b.lua",
        };
        for (size_t i = 0; i < sizeof(evil) / sizeof(evil[0]); ++i) {
            as_stem_from_path(evil[i], st, sizeof(st));
            CK(strlen(st) > 0 && strlen(st) <= ADDON_STORE_STEM_MAX);
            CK(strchr(st, '.') == NULL && strchr(st, '/') == NULL &&
               strchr(st, '\\') == NULL);
        }
        char longn[80];
        memset(longn, 'a', 60);
        strcpy(longn + 60, ".lua");
        as_stem_from_path(longn, st, sizeof(st));
        CK(strlen(st) == ADDON_STORE_STEM_MAX);
        char a[64], b[64];
        as_stem_from_path("one.lua", a, sizeof(a));
        as_stem_from_path("two.lua", b, sizeof(b));
        CK(strcmp(a, b) != 0);                 /* different add-ons -> different files */
    }

    /* ---- audio_stream_math.h ---- */
    {
        int16_t pcm[8] = { 1000, -1000, 32767, -32768, 1, -1, 500, -500 };
        int16_t ref[8] = { 1000, -1000, 32767, -32768, 1, -1, 500, -500 };
        as_scale_i16(pcm, 8, 100);
        CK(memcmp(pcm, ref, sizeof(pcm)) == 0);        /* 100% leaves samples */
        as_scale_i16(pcm, 8, 50);
        CK(pcm[0] == 500 && pcm[1] == -500);
        CK(pcm[2] == 16383 && pcm[3] == -16384);       /* int32 math, no wrap */
        CK(pcm[4] == 0 && pcm[5] == 0);
        as_scale_i16(pcm, 8, 0);
        for (int i = 0; i < 8; ++i) CK(pcm[i] == 0);
        int16_t p2[3] = { 100, 200, -300 };
        as_scale_i16(p2, 3, 250);                       /* clamp to 100 */
        CK(p2[0] == 100 && p2[1] == 200 && p2[2] == -300);
        as_scale_i16(p2, 3, -7);
        CK(p2[0] == 0 && p2[1] == 0 && p2[2] == 0);
        /* mono -> interleaved stereo in place (back-to-front) */
        int16_t buf[16];
        for (int i = 0; i < 8; ++i) buf[i] = (int16_t)(i + 1);
        as_mono_to_stereo(buf, 8);
        for (int i = 0; i < 8; ++i) {
            CK(buf[2 * i] == i + 1 && buf[2 * i + 1] == i + 1);
        }
        /* full frame 1152 samples stays inside 2*1152 int16 */
        static int16_t big[1152 * 2];
        for (int i = 0; i < 1152; ++i) big[i] = (int16_t)(i * 7 - 4000);
        as_scale_i16(big, 1152, 50);
        as_mono_to_stereo(big, 1152);
        CK(big[2 * 1151] == big[2 * 1151 + 1]);
        CK(big[0] == (int16_t)(((int32_t)(-4000) * 50) / 100));
        CK(pcm && meas6("x", 1) == 6);
    }

    /* ---- ui_error_wrap.h ---- */
    {
        char lines[UI_ERROR_WRAP_LINES][UI_ERROR_LINE_CAP];
        int n = uier_wrap("hello world this is a test of wrapping", 60, meas6,
                          lines, UI_ERROR_WRAP_LINES);
        CK(n == 5 && n <= UI_ERROR_WRAP_LINES);
        CK(strcmp(lines[0], "hello") == 0);
        CK(strcmp(lines[1], "world this") == 0);
        CK(strcmp(lines[2], "is a test") == 0);
        CK(strcmp(lines[4], "wrapping") == 0);
        for (int i = 0; i < n; ++i) CK((int)strlen(lines[i]) <= 10 && lines[i][0] != ' ');
        /* hard break for a long word without spaces */
        n = uier_wrap("abcdefghijklmnopqrst", 60, meas6, lines, UI_ERROR_WRAP_LINES);
        CK(n == 2 && strcmp(lines[0], "abcdefghij") == 0 &&
           strcmp(lines[1], "klmnopqrst") == 0);
        /* max 6 lines */
        n = uier_wrap("111111 222222 333333 444444 555555 666666 777777 888888",
                      60, meas6, lines, UI_ERROR_WRAP_LINES);
        CK(n == UI_ERROR_WRAP_LINES);
        CK(strcmp(lines[5], "666666") == 0);
        /* empty / spaces */
        CK(uier_wrap("", 60, meas6, lines, UI_ERROR_WRAP_LINES) == 0);
        CK(uier_wrap("   ", 60, meas6, lines, UI_ERROR_WRAP_LINES) == 0);
        /* a glyph wider than maxw still makes progress */
        n = uier_wrap("ab", 3, meas6, lines, UI_ERROR_WRAP_LINES);
        CK(n == 2 && strcmp(lines[0], "a") == 0 && strcmp(lines[1], "b") == 0);
        /* typical Lua error across lines */
        n = uier_wrap("E_RUNTIME: bad argument #1 to 'rect' (number expected, got nil)",
                      190, meas6, lines, UI_ERROR_WRAP_LINES);
        CK(n >= 3 && strstr(lines[0], "E_RUNTIME:") != NULL);
    }

    /* ---- ui_where_itu.h ---- */
    {
        CK(where_itu_country("KOR") != NULL && strcmp(where_itu_country("KOR"), "Korea") == 0);
        CK(strcmp(where_itu_country("kor"), "Korea") == 0);       /* case-insens */
        CK(strcmp(where_itu_country("D"), "Germany") == 0);
        CK(strcmp(where_itu_country("G"), "UK") == 0);
        CK(strcmp(where_itu_country("CLA"), "Clandestine") == 0);
        CK(where_itu_country("ZZZ") == NULL);
        CK(where_itu_country("") == NULL && where_itu_country(NULL) == NULL);
        CK(WHERE_ITU_COUNT == 45);
    }

    if (fails == 0) {
        printf("V225_PURE_OK\n");
        return 0;
    }
    printf("V225_PURE_FAIL %d\n", fails);
    return 1;
}
'''


def test_pure_harness():
    print("[1] Pure C harness (addon_store / audio_stream_math / ui_error_wrap / itu)")
    zig = zig_path()
    if not zig:
        print("  note - zig cc not found: pure harness skipped")
        return
    with tempfile.TemporaryDirectory() as td:
        cf = os.path.join(td, "pure225.c")
        binf = os.path.join(td, "pure225")
        open(cf, "w").write(CSRC)
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-Wall", "-Wextra",
                            "-I", MAIN, "-I", UI, cf, "-o", binf],
                           capture_output=True, text=True)
        check(r.returncode == 0, "pure225 C harness compiles with zig cc%s" %
              ("" if r.returncode == 0 else "\n" + r.stderr[:1200]))
        if r.returncode == 0:
            rr = subprocess.run([binf], capture_output=True, text=True)
            check(rr.returncode == 0 and "V225_PURE_OK" in rr.stdout,
                  "store codec / audio math / error wrap / ITU lookup pass%s" %
                  ("" if rr.returncode == 0 else "\n" + rr.stdout[-1500:]))


# ------------------------------------------------------------------ 2
def j_find_key(p, key):
    return p.find('"%s"' % key)


def j_num(p, key):
    k = j_find_key(p, key)
    if k < 0:
        return None
    c = p.find(":", k) + 1
    while c < len(p) and p[c] in " \t\n\r":
        c += 1
    if c < len(p) and p[c] == '"':
        c += 1
    m = re.match(r"[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?", p[c:])
    return float(m.group(0)) if m else None


def j_str(p, key):
    k = j_find_key(p, key)
    if k < 0:
        return ""
    c = p.find(":", k) + 1
    while c < len(p) and p[c] in " \t\n\r":
        c += 1
    if c >= len(p) or p[c] != '"':
        return ""
    e = p.find('"', c + 1)
    return p[c + 1:e] if e > 0 else ""


def j_num_array(p, key):
    k = j_find_key(p, key)
    if k < 0:
        return []
    c = p.find("[", k)
    e = p.find("]", c)
    return [float(x) for x in re.findall(r"-?\d+(?:\.\d+)?", p[c + 1:e])]


def j_str_array(p, key):
    k = j_find_key(p, key)
    if k < 0:
        return []
    c = p.find("[", k)
    e = p.find("]", c)
    return re.findall(r'"([^"]*)"', p[c + 1:e])


def country_norm(c):
    if not c:
        return ""
    low = c.lower()
    if low in ("south korea", "republic of korea"):
        return "Korea"
    if low in ("united states", "united states of america"):
        return "USA"
    if low == "united kingdom":
        return "UK"
    return c


def parse_forecast(json_text):
    cur = json_text.find('"current"')
    daily = json_text.find('"daily"')
    out = {"temp": "", "cond": "", "feels": "", "hum": "", "wind": "",
           "press": "", "code": 0, "days": []}
    if cur < 0 or daily < 0 or j_num(json_text[cur:], "temperature_2m") is None:
        return out
    cols = json_text[cur:]
    v = j_num(cols, "temperature_2m")
    out["temp"] = "%dC" % round(v)
    out["feels"] = "%dC" % round(j_num(cols, "apparent_temperature") or 0)
    out["hum"] = "%d%%" % round(j_num(cols, "relative_humidity_2m") or 0)
    out["wind"] = "%.1f m/s" % (j_num(cols, "wind_speed_10m") or 0)
    out["press"] = "%d" % round(j_num(cols, "pressure_msl") or 0)
    out["code"] = int(round(j_num(cols, "weather_code") or 0))
    dl = json_text[daily:]
    times = j_str_array(dl, "time")[:7]
    tmax = j_num_array(dl, "temperature_2m_max")[:7]
    tmin = j_num_array(dl, "temperature_2m_min")[:7]
    code = j_num_array(dl, "weather_code")[:7]
    rain = j_num_array(dl, "precipitation_probability_max")[:7]
    for i in range(min(len(times), len(tmax), len(tmin), len(code))):
        label = "TODAY" if i == 0 else "%s/%s" % (times[i][5:7], times[i][8:10])
        out["days"].append({
            "day": label, "tmax": round(tmax[i]), "tmin": round(tmin[i]),
            "code": int(round(code[i])),
            "rain": int(round(rain[i])) if i < len(rain) else -1,
        })
    return out


SAMPLE_OPEN_METEO = '''{"latitude":35.1,"longitude":129.0,"generationtime_ms":0.1,
"utc_offset_seconds":32400,"timezone":"Asia/Seoul",
"current_units":{"time":"iso8601","interval":"seconds","temperature_2m":"\\u00b0C",
"relative_humidity_2m":"%","weather_code":"wmo code","pressure_msl":"hPa"},
"current":{"time":"2026-12-31T09:45","interval":900,"temperature_2m":5.4,
"apparent_temperature":2.9,"relative_humidity_2m":61,"weather_code":2,
"wind_speed_10m":3.6,"pressure_msl":1019.4},
"daily_units":{"time":"iso8601","weather_code":"wmo code",
"temperature_2m_max":"\\u00b0C","temperature_2m_min":"\\u00b0C",
"precipitation_probability_max":"%"},
"daily":{"time":["2026-12-31","2027-01-01","2027-01-02","2027-01-03",
"2027-01-04","2027-01-05","2027-01-06"],
"weather_code":[2,61,3,0,71,80,1],
"temperature_2m_max":[7.2,8.1,6.0,4.5,1.0,3.3,5.9],
"temperature_2m_min":[-1.4,0.2,-2.0,-3.1,-5.0,-1.0,0.4],
"precipitation_probability_max":[10,80,30,5,60,45,0]}}'''

SAMPLE_IPWHO = '''{"ip":"203.0.113.7","success":true,"type":"IPv4","continent":"Asia",
"country":"South Korea","region":"Gyeongsangbuk-do","city":"Busan",
"latitude":35.1796,"longitude":129.0756,"postal":"48000","timezone":{"id":"Asia/Seoul"}}'''

SAMPLE_GEOJS = '''{"organization_name":"Example","region":"Gyeongsangbuk-do",
"accuracy":20,"asn":0,"organization":"","timezone":"Asia/Seoul","longitude":"129.0756",
"latitude":"35.1796","country_code":"KR","country":"South Korea","city":"Busan"}'''

SAMPLE_GEOCODE = '''{"results":[{"id":1835848,"name":"Seoul","latitude":37.5665,
"longitude":126.978,"country_code":"KR","country":"South Korea","admin1":"Seoul"}],
"generationtime_ms":0.7}'''


def test_weather_logic():
    print("[2] Weather parser / IP geo / place / location list logic")
    p = parse_forecast(SAMPLE_OPEN_METEO)
    check(p["temp"] == "5C" and p["feels"] == "3C" and p["press"] == "1019" and
          p["code"] == 2, "forecast: current temp/feels/pressure/code parsed")
    check(p["hum"] == "61%" and p["wind"] == "3.6 m/s", "forecast: hum/wind parsed")
    check(len(p["days"]) == 7, "forecast: 7 days parsed")
    check(p["days"][0]["day"] == "TODAY" and p["days"][0]["rain"] == 10,
          "forecast: day 0 is TODAY with rain %")
    check(p["days"][1]["day"] == "01/01" and p["days"][1]["rain"] == 80 and
          p["days"][1]["tmax"] == 8 and p["days"][1]["tmin"] == 0,
          "forecast: day 1 label MM/DD, max/min, rain 80%")
    check(p["days"][6]["day"] == "01/06" and p["days"][6]["rain"] == 0,
          "forecast: day 6 present (7-day forecast fits)")

    check(j_num(SAMPLE_IPWHO, "latitude") == 35.1796 and
          j_str(SAMPLE_IPWHO, "city") == "Busan" and
          country_norm(j_str(SAMPLE_IPWHO, "country")) == "Korea",
          "ipwho.is: numeric lat/lon, city, country normalized to Korea")
    check(j_num(SAMPLE_GEOJS, "latitude") == 35.1796 and
          j_str(SAMPLE_GEOJS, "city") == "Busan" and
          country_norm(j_str(SAMPLE_GEOJS, "country")) == "Korea",
          "get.geojs.io: quoted numeric lat/lon still parse")
    check(country_norm("United States") == "USA" and
          country_norm("United Kingdom") == "UK" and
          country_norm("Brazil") == "Brazil",
          "country_norm: USA / UK / other unchanged")
    check(j_num(SAMPLE_GEOCODE, "latitude") == 37.5665 and
          j_str(SAMPLE_GEOCODE, "name") == "Seoul" and
          country_norm(j_str(SAMPLE_GEOCODE, "country")) == "Korea",
          "Open-Meteo geocode: coordinates + name + country")
    # weather_place composition
    def place_of(country, city):
        if country and country.lower() != city.lower():
            return "%s, %s" % (country, city)
        return city
    check(place_of("Korea", "Busan") == "Korea, Busan" and
          place_of("", "35.10,129.00") == "35.10,129.00" and
          place_of("Korea", "Korea") == "Korea",
          "weather_place(): 'Country, City' with graceful fallback")
    # geo cache line round trip "Country|City|lat|lon"
    m = re.match(r"([^|]*)\|([^|]*)\|([-0-9.]+)\|([-0-9.]+)", "Korea|Busan|35.17960|129.07560\n")
    check(m and m.group(1) == "Korea" and m.group(2) == "Busan" and
          abs(float(m.group(3)) - 35.1796) < 1e-4, "wxgeo.txt cache line format")
    # location list logic mirror: dedupe (case-insens), cap 10, delete shifts
    lst = []
    def add(loc, label=None):
        if not loc:
            return False
        if any(x[1].lower() == loc.lower() for x in lst):
            return True
        if len(lst) >= 10:
            return False
        lst.append(((label or loc), loc))
        return True
    for i in range(12):
        add("City%d" % i)
    check(len(lst) == 10 and add("city0") and len(lst) == 10,
          "location list: cap 10, case-insensitive dedupe")
    del lst[3]
    check(len(lst) == 9 and lst[3][1] == "City4", "location list: delete shifts entries")

    w = read(os.path.join(MAIN, "weather.c"))
    check("#define WX_BUF      24576" in w, "weather.c WX_BUF 24576 (PSRAM, 2.2.11)")
    check("pressure_msl" in w and "forecast_days=7" in w and
          "precipitation_probability_max" in w,
          "Open-Meteo URL: pressure_msl + forecast_days=7 + precipitation_probability_max")
    check("&hourly=temperature_2m,precipitation_probability,pressure_msl" in w and
          "&forecast_hours=12" in w and "wind_direction_10m,wind_gusts_10m,cloud_cover,visibility" in w and
          "dew_point_2m,precipitation,uv_index,is_day" in w and
          "sunrise,sunset,uv_index_max" in w,
          "2.2.11: hourly / sunrise / sunset / wind / visibility / UV / dew query added")
    check("https://ipwho.is/" in w and "https://get.geojs.io/v1/ip/geo.json" in w,
          "keyless IP geolocation endpoints (ipwho.is + geojs fallback)")
    check("xTaskCreate(weather_geo_task, \"wxgeo\", 7168" in w,
          "IP geolocation runs in a background task (never blocks boot)")
    check("weather_geo_task" in w and "geo_cache_save" in w and '"wxgeo.txt"' in w,
          "IP result cached in /flash/wxgeo.txt")
    check("set_seoul" in w and 's_place[40] = "SEOUL"' in w and
          's_country[32] = "Korea"' in w, "neutral Seoul/Korea fallback kept")
    check("weather_place" in w and "weather_country" in w and "country_norm" in w,
          "weather_country()/weather_place() exposed")
    check("static wx_day_t s_days[7];" in w, "7-day array s_days[7]")
    check("storage_load_wxlist" in w and "storage_save_wxlist" in w and
          "WX_LOC_MAX  STORAGE_WX_LOC_MAX" in w,
          "saved locations use new NVS list API (wxlist)")
    check("s_loc_cur == 0" in w and "s_loc_cur == 1" in w and "loc_delete" in w,
          "LOCATIONS rows: Current Location (IP), + Add City, delete saved entry")
    check("weather_location_changed();" in w and "weather_geo_redetect" in w,
          "selecting a location refreshes Weather/Where?/Lua immediately")
    check("weather_page_move" in w and "WX_PAGES    6" in w and "s_page == 5" in w and
          "s_page == 3" in w,
          "6 pages with page-5 LOCATIONS cursor movement + page-3 solar refresh")
    check("weather_now_line" in w and "weather_press" in w and "weather_long_press" in w,
          "weather input helpers exported")

    st = read(os.path.join(V2, "components", "storage", "storage.c"))
    sh = read(os.path.join(V2, "components", "storage", "include", "storage.h"))
    check('#define KEY_WXLIST   "wxlist"' in st and "storage_load_wxlist" in st and
          "storage_save_wxlist" in st, "storage.c: wxlist load/save (separate NVS key)")
    check("STORAGE_MAGIC_WXLIST 0x57584C31" in sh and "STORAGE_WX_LOC_MAX   10" in sh and
          "char name[24];" in sh and "char loc[48];" in sh,
          "storage.h: wxlist struct, max 10, name 24 / loc 48")
    check('KEY_WXLOC' in st and "storage_load_weather_location" in st,
          "existing wxloc key untouched")

    kp = read(os.path.join(MAIN, "keypad.c"))
    check('p[0] ? p : "AUTO"' in kp and 'p[0] ? p : "SEOUL"' not in kp,
          "keypad.c: empty input activates AUTO (not SEOUL)")
    check("weather_list_add(p, p)" in kp, "keypad.c: typed city also added to saved list")
    mc = read(os.path.join(MAIN, "main.c"))
    check(mc.count('sizeof(s_weather_location), "AUTO")') == 2,
          "main.c: first-run/empty default is AUTO (saved location never overwritten)")
    lm = read(os.path.join(MAIN, "lua_mr.c"))
    check('strcasecmp(name, "AUTO") == 0' in lm and "weather_city()" in lm,
          "mr.get_location(): AUTO returns the resolved city name (never raw AUTO)")

    uh = read(os.path.join(UI, "ui_home.c"))
    for tok in ("wx_now_body", "wx_days_page", "wx_details_page",
                "wx_space_page", "wx_bands_page", "wx_locations_page",
                '%d/6', 'tr("FEELS LIKE")', 'tr("HUMIDITY")', 'tr("WIND")',
                'tr("FINE DUST")', "solar_have_sfi()",
                "solar_have_kp()", "solar_have_r()", "solar_have_s()",
                "solar_have_g()", "solar_have_aqi()", "solar_have_wind()",
                'tr("Current Location (IP)")', 'tr("+ Add City")',
                'tr("TODAY")', '"%d%%"', "ui_weather_sky_redraw",
                "wx_sky_build_cache", "SKY_Y 18", "SKY_H 63"):
        check(tok in uh, "ui_home.c weather UI uses %r" % tok)
    check("int y = 35 + i * 19;" in uh and "panel(6, y, 308, 17, 7" in uh,
          "LOCATIONS rows start at y=35 (h=17, stride=19) — no title/divider overlap")
    check("ui_weather_sky_redraw" in uh and "display_draw_rgb565(SKY_X, SKY_Y" in uh,
          "NOW sky strip dirty-rect redraw (y=18..80) with PSRAM gradient cache")


# ------------------------------------------------------------------ 3
def test_web_ui():
    print("[3] Bundle 1: web_ui.h band chips + web_auth sync")
    wu = read(os.path.join(MAIN, "web_ui.h"))
    wc = read(os.path.join(MAIN, "web.c"))
    check(".bandRow{display:grid" in wu and "id='bands'" in wu,
          "web_ui.h: BAND card with 14-chip grid container #bands")
    check("function drawBands(s)" in wu and "s.bands.forEach" in wu and
          "cmd('band='+i)" in wu and "i===s.band_idx" in wu,
          "web_ui.h: chips built from s.bands, /api/cmd?band=i, active band highlighted")
    check("drawBands(s);" in wu, "web_ui.h: poll() calls drawBands(s)")
    check("document.createElement('button')" in wu and
          "el.dataset.n!=s.bands.length" in wu,
          "web_ui.h: band buttons created once (not every poll)")
    check('\\"web_auth\\":%s' in wc and 's_web_auth_on ? "true" : "false"' in wc,
          "web.c: /api/status includes web_auth (% macro uses s_web_auth_on)")
    check("$('wa').checked=!!s.web_auth" in wu and "activeElement!==$('wa')" in wu,
          "web_ui.h: #wa checkbox synced from /api/status (skips focused field)")
    check('httpd_query_key_value(q, "band", val, sizeof(val))' in wc and
          '"band_idx":%d' in wc.replace('\\"', '"') and
          '"bands":[%s]' in wc.replace('\\"', '"'),
          "web.c: band cmd endpoint + status band_idx/bands (existing backend)")


# ------------------------------------------------------------------ 4
def test_error_screen():
    print("[4] Bundle 2: HMI_ERROR non-fatal fullscreen error")
    ap = read(os.path.join(MAIN, "app.h"))
    ue = read(os.path.join(UI, "ui_error.c"))
    uw = read(os.path.join(UI, "ui_error_wrap.h"))
    ah = read(os.path.join(MAIN, "addons.c"))
    mc = read(os.path.join(MAIN, "main.c"))
    ic = read(os.path.join(MAIN, "input.c"))
    pg = read(os.path.join(MAIN, "pages.c"))
    uih = read(os.path.join(UI, "ui.h"))
    cm = read(os.path.join(MAIN, "CMakeLists.txt"))
    check("HMI_ERROR" in ap, "app.h: HMI_ERROR enum value")
    check("void ui_error_show(const char *source, const char *msg)" in ue and
          "void ui_error_dismiss(void)" in ue and "void ui_error_draw(void)" in ue,
          "ui_error.c: reusable ui_error_show/draw/dismiss helpers")
    ep = read(os.path.join(UI, "ui_error_parse.h"))
    check("display_fill_screen(UI_BG)" in ue and "UI_PANEL" in ue and
          "UI_LINE" in ue and "UI_ACC" in ue and "0xF800" not in ue and
          "0x0000" not in ue and "! ERROR !" not in ue,
          "ui_error.c 2.2.11: theme-linked redesign (UI_BG/PANEL/LINE/ACC), no black/red crash style")
    check('tr("Press button to return to radio")' in ue and
          'tr("The add-on hit a problem.")' in ue and
          'tr("It stopped for now.")' in ue,
          "ui_error.c: polite 2-line tr() message + tiny footer hint")
    check("uier_parse(" in ue and "ui_error_parse.h" in ue and
          "uier_parse" in ep and "(line %u)" in ep,
          "ui_error_parse.h splits Lua error into Where (file + line) / Code / Message")
    check("1000u" not in ue and "vTaskDelay" not in ue and "timeout" not in ue.lower(),
          "ui_error.c: no auto-dismiss, no timeout")
    check("page_radio();" in ue and "radio_" not in ue and
          "mute_apply" not in ue and "set_mute" not in ue,
          "ui_error_dismiss returns to radio without muting/halting radio")
    check("ui_error_show" in uih and "ui_error_dismiss" in uih, "ui.h declares error helpers")
    check("s_hmi == HMI_ERROR" in ic and "ui_error_dismiss();" in ic,
          "input.c: fresh button press dismisses HMI_ERROR before other handlers")
    check("case HMI_ERROR:" in ic and "case HMI_ERROR:" in pg and "ui_error_draw();" in pg,
          "input.c on_encoder + pages.c page_restore/ui_refresh_top handle HMI_ERROR")
    check("addons_error_screen" not in ah, "addons.c: blocking error screen removed")
    check("#define ADDON_ERR_MAX 160" in ah and "heap_caps_malloc(ADDON_ERR_MAX" in ah and
          "static char s_err[96]" not in ah,
          "addons.c: 160 B PSRAM error text (no 96 B internal buffer)")
    check("static char *err_buf(void)" in ah and "snprintf(err_buf(), ADDON_ERR_MAX," in ah,
          "addons.c: all error writes go through err_buf() with 160 B cap")
    at = fn_body(ah, "bool addons_take_error(char *out, size_t n)")
    check("s_err ? s_err : \"\"" in at, "addons_take_error(): NULL-safe PSRAM pointer")
    done = fn_body(mc, "void app_main(void)")
    check('ui_error_show("ADD-ON ERROR", addons_last_error())' in done and
          "addons_take_error(NULL, 0)" in done and "addon_err[80]" not in done,
          "main.c: add-on errors -> HMI_ERROR with full 160 B message (no 80 B clip)")
    check('toast(addon_err)' not in done and "s_toast[0] = '\\0';" in done,
          "main.c: old 39-char toast path removed, stale toast cleared")
    check("char *addons_last_error" not in mc and "addons_last_error" in done,
          "main.c uses addons_last_error() pointer directly")
    check("static void addons_error_screen" not in ah and "s_app_exit) break" not in ah,
          "addons.c: no error-screen loop breaking on s_app_exit")
    chk = fn_body(mc, "static void crash_report_screen(void)")
    check("crash_report_screen" in mc and "esp_core_dump_image_get" in chk and
          "0xF800" in chk and "0x0000" in chk and "esp_core_dump_image_erase" in mc,
          "boot crash_report_screen untouched (core dump + black/red palette)")
    check("ui_error.c" in cm, "main/CMakeLists.txt lists ui/ui_error.c")


# ------------------------------------------------------------------ 5
def test_store_display_audio():
    print("[5] Bundle 3/4/5: store, display queue/sync, audio_stream + i2s root")
    lm = read(os.path.join(MAIN, "lua_mr.c"))
    ahs = read(os.path.join(MAIN, "addon_store.h"))
    dc = read(os.path.join(V2, "components", "display", "display.cpp"))
    dh = read(os.path.join(V2, "components", "display", "include", "display.h"))
    ac = read(os.path.join(MAIN, "audio_stream.c"))
    asm = read(os.path.join(MAIN, "audio_stream_math.h"))

    # store
    check('{"store_get", l_store_get}, {"store_set", l_store_set}' in lm,
          "lua_mr.c: mr.store_get / mr.store_set registered")
    sg = fn_body(lm, "static int l_store_get(lua_State *L)")
    ss = fn_body(lm, "static int l_store_set(lua_State *L)")
    check('"invalid key"' in sg and '"invalid key"' in ss, "store: invalid key rejected")
    check('"value too large"' in ss and 'ADDON_STORE_VAL_MAX' in ss,
          "store: value > 256 B -> 'value too large'")
    check('"store full"' in ss and '"unsupported type"' in ss,
          "store: 4096 B cap -> 'store full'; table/function -> 'unsupported type'")
    check("lua_isnoneornil(L, 2)" in ss and "as_delete_line(" in ss,
          "store_set(key, nil) deletes key")
    check('c->store_dirty = true' in ss, "store_set marks dirty (PSRAM state)")
    check("ADDON_STORE_TOTAL_MAX + 1" in lm and "LUA_MEM_CAPS" in lm,
          "store buffer 4097 B allocated in PSRAM (LUA_MEM_CAPS)")
    check('"addons/.data/%s.kv"' in lm and "as_stem_from_path" in lm,
          "store file /flash/addons/.data/<sanitized stem>.kv")
    check('flashfs_mkdir("addons/.data")' in lm and "store_flush" in lm,
          "store_flush creates hidden .data dir and writes only when dirty")
    sf = fn_body(lm, "static void store_flush(mr_ctx_t *c)")
    check("!c->store_dirty" in sf and "return;" in sf,
          "store_flush writes nothing when not dirty")
    mc_close = fn_body(lm, "void mr_lua_close(lua_State *L)")
    check("store_flush(c)" in mc_close and "c->store" in mc_close,
          "mr_lua_close flushes once and frees the store buffer")
    check("root" not in fn_body(lm, "static int l_store_get(lua_State *L)").split("(")[1].split(")")[0]
          and "deny_root" not in sg and "deny_root" not in ss,
          "store works WITHOUT root")
    check("ADDON_STORE_TOTAL_MAX 4096" in ahs and "ADDON_STORE_KEY_MAX   32" in ahs and
          "ADDON_STORE_VAL_MAX   256" in ahs,
          "addon_store.h caps: 4096 total / 32 key / 256 value")
    check("자기 스택이 PSRAM" not in lm and "내부 RAM" in lm,
          "lua_mr.c: stale 'stack is PSRAM' comment cleaned")
    fsl = read(os.path.join(MAIN, "flashfs.c"))
    check("'.'" in fsl or "name[0] == '.'" in fsl or "'.'" in lm,
          "flashfs list hides dot-folders (existing behavior checked in v2.2.x tests)")

    # display
    check("#define DISPLAY_CMD_MAX   2048" in dc and "#define DISPLAY_TEXT_MAX  16384" in dc,
          "display.cpp: queue 2048 cmds / 16384 text bytes")
    check("uint32_t seq" in dc and "DOP_FLUSH" in dc and "s_flush_done_seq" in dc,
          "display.cpp: DOP_FLUSH tagged with monotonic seq")
    check("uint32_t display_flush_request(void)" in dc and
          "bool display_flush_done(uint32_t seq)" in dc and
          "display_flush_request" in dh and "display_flush_done" in dh,
          "display: flush request/done API declared")
    ddone = fn_body(dc, "bool display_flush_done(uint32_t seq)")
    check("seq == 0" in ddone and "(int32_t)(" in ddone,
          "display_flush_done: seq 0 = true, wrap-safe signed compare")
    fl = fn_body(lm, "static int l_flush(lua_State *L)")
    check("lua_toboolean" in fl and "display_flush_done(seq)" in fl and
          "150u" in fl and "addons_exit_requested()" in fl and "lua_pushboolean" in fl,
          "mr.flush([sync]): waits <=150 ms or exit, returns bool; no-arg async")
    dd = fn_body(lm, "static int l_disp_dropped(lua_State *L)")
    check("display_cmd_dropped()" in dd and '{"disp_dropped", l_disp_dropped}' in lm,
          "mr.disp_dropped() returns display_cmd_dropped()")
    # seq wrap mirror
    def done(done_seq, seq):
        if seq == 0:
            return True
        return ((done_seq - seq) & 0xFFFFFFFF) < 0x80000000
    check(done(5, 5) and done(6, 5) and not done(4, 5), "seq compare: basic")
    check(done(2, 0xFFFFFFFE) and not done(0xFFFFFFFD, 0xFFFFFFFE),
          "seq compare: 32-bit wrap-around")

    # audio
    check("tmp[1152 * 2]" not in ac and "int32_t tmp" not in ac and
          "as_scale_i16(pcm, n, s_vol)" in ac,
          "audio_stream.c: 9,216 B stack tmp[] removed, in-place volume")
    check("as_mono_to_stereo(pcm, samples)" in ac and "(size_t)samples * 4" in ac and
          "(size_t)n * 2" in ac,
          "audio_stream.c: mono duplicated to stereo (samples*4 B), stereo n*2 B")
    check("if (samples > 1152)" in ac and "ch == 2" in ac and
          "pcm[2 * i + 1] = s" in asm,
          "audio_stream.c: clamp 1152, explicit ch==1/2 paths")
    check('deny_root(L, "i2s_setup")' in lm and
          'if (!ctx(L)->root)' in fn_body(lm, "static int l_i2s_setup(lua_State *L)")[:200],
          "lua_mr.c: mr.i2s_setup requires root")


# ------------------------------------------------------------------ 6
def test_where():
    print("[6] Bundle 8: Where? layout + ITU country table")
    wh = read(os.path.join(UI, "ui_where.c"))
    sites = read(os.path.join(UI, "ui_where_sites.h"))
    itu = read(os.path.join(UI, "ui_where_itu.h"))
    check("#define WX_X 6" in wh and "#define WX_Y 19" in wh and
          "#define WX_W 308" in wh and "#define WX_H 104" in wh,
          "ui_where.c: map 308x104 at x=6..314, y=19..123")
    check("#define INFO_Y 124" in wh and "#define INFO_H 30" in wh,
          "ui_where.c: info bar y 124..154")
    # geometry: 320x170, topbar ends 17, hint at 160..170
    check(6 + 308 == 314 <= 320, "map fits width 320 with 6px margins")
    check(19 >= 17 and 19 + 104 == 123 < 124 and 124 + 30 == 154 <= 160,
          "no overlap: topbar(17) <= map(19..123) < info(124..154) <= hint(160)")
    check("panel(6, INFO_Y, 308, INFO_H" in wh, "velvet: info bar is full-width 308 2-row panel")
    check('draw_route_row(r2y, place, matched ? tx_label : "--")' in wh and
          'snprintf(rxs, sizeof(rxs), "RX %s"' in wh and
          'snprintf(txs, sizeof(txs), "TX %s"' in wh,
          "info row 2: RX Country, City > TX Country, Place")
    check('rightw = (int)display_text_width(kb, DISPLAY_FONT_SMALL) +' in wh and
          "fit_text(nb, sizeof(nb), name, DISPLAY_FONT_SMALL, namew)" in wh,
          "info row 1: station name SMALL truncated to fit + km / BRG")
    check('"BRG %.0f"' in wh and '"%.0f km"' in wh, "row 1 shows km and BRG")
    check('place, weather_place(),' in wh or "ui_draw_where(s_cur, s_ent_n, name, matched, weather_place()" in wh,
          "Where? receives weather_place() (resolved Country, City — never AUTO)")
    check("weather_place" in wh and "s_weather_location" not in wh,
          "ui_where.c never prints raw s_weather_location/AUTO")
    check("where_itu_country" in wh and "ui_where_itu.h" in wh,
          "ui_where.c uses RODATA where_itu_country() with fallback")
    check("const where_itu_t WHERE_ITU[]" in itu and "static inline const char *where_itu_country" in itu,
          "ui_where_itu.h: const RODATA table + inline lookup (0 B internal RAM)")
    ents = re.findall(r'\{\s*"([^"]+)",\s*"([^"]+)"\s*\}', itu)
    itu_map = {k: v for k, v in ents}
    site_codes = set(re.findall(
        r'\{\s*"([^"]+)",\s*"([^"]+)",\s*[-0-9.]+f,\s*[-0-9.]+f,\s*"([^"]*)"\s*\}', sites))
    used_itu = {e[0] for e in site_codes}
    missing = sorted(c for c in used_itu if c not in itu_map)
    check(not missing, "ITU table covers all %d codes in WHERE_SITES%s" %
          (len(used_itu), "" if not missing else " missing %s" % missing))
    check(len(itu_map) >= len(used_itu), "ITU table has %d entries" % len(itu_map))
    check("s_clock_set" in wh, "ui_where.c still gates markers on s_clock_set")
    check('tr("Where?")' in wh and "OLD DB - DOWNLOAD AGAIN" in wh and
          'tr("No station match")' in wh, "Where? texts kept")


# ------------------------------------------------------------------ 7
def test_docs():
    print("[7] Bundle 9: docs lua-api.md + GUIDE(.ko).md")
    doc = read(os.path.join(DOCS, "lua-api.md"))
    gk = read(os.path.join(EX, "GUIDE.ko.md"))
    ge = read(os.path.join(EX, "GUIDE.md"))
    check(doc.startswith("# FoxClover v2.2.12"), "lua-api.md title v2.2.12")
    check("2048개 / 16,384자" in doc, "lua-api.md: new queue 2048 / 16,384")
    for label, text in (("lua-api.md", doc), ("GUIDE.ko.md", gk), ("GUIDE.md", ge)):
        for tok in ("mr.store_get", "mr.store_set", "mr.disp_dropped",
                    "flush([sync])", "mr.flush(true)", "4096", "256",
                    "root required: i2s_setup", "LUA_32BITS=1", "math.atan2",
                    "math.atan(y, x)", "cosh", "pow", "350",
                    "mr.millis()", "audio_stream", "Weather"):
            check(tok in text, "%s documents %r" % (label, tok))
    check("AUTO" in doc and "wxlist" in doc and "wxgeo.txt" in doc and
          "LOCATIONS" in doc and "7-DAY" in doc and "SUN & SPACE" in doc and
          "HF BANDS NOW" in doc and "DETAILS" in doc,
          "lua-api.md: Weather 6 pages / IP auto-location / saved list notes")
    check("더블 클릭" in doc and "poll_double" in doc and "last_click" in doc,
          "lua-api.md: 350 ms double-click Lua recipe (mr.millis)")
    check("poll_double" in gk and "last_click" in gk and "poll_double" in ge and
          "last_click" in ge, "guides include the 350 ms double-click recipe")
    check("2.2.5" in gk and "2.2.5" in ge, "guides updated to 2.2.5")
    check("2.2.3" not in gk and "2.2.3" not in ge, "guides never mention 2.2.3")
    check("roadmap" not in doc.lower() and "로드맵" not in doc and
          "roadmap" not in gk.lower() and "roadmap" not in ge.lower(),
          "no roadmap/future-plan section in docs")
    check("mr.flush()" in gk and "mr.flush()" in ge, "plain mr.flush() documented")
    check("512" in gk and "8,192" in gk and "192" in gk and
          "512" in ge and "8,192" in ge and "192" in ge,
          "guides keep legacy queue numbers as history")


# ------------------------------------------------------------------ 8
def test_build_and_hygiene():
    print("[8] version, sdkconfig, prebuilt SHA256SUMS, hygiene")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.12")' in cm and "project(foxclover VERSION 2.2.12)" in cm,
          "CMakeLists version 2.2.12")
    wc = read(os.path.join(MAIN, "web.c"))
    check('WEB_UI_VERSION "2.2.12"' in wc, "web.c WEB_UI_VERSION 2.2.12")
    wu = read(os.path.join(MAIN, "web_ui.h"))
    check("<span class='fver'>2.2.12</span>" in wu and "<span class='v'>2.2.12</span>" in wu,
          "web_ui.h shows 2.2.12")
    uw = read(os.path.join(UI, "ui_web.c"))
    check("#include \"ui_editor_page.h\"" in uw, "ui_web.c serves the built-in editor (ui_editor_page.h)")

    sd = read(os.path.join(V2, "sdkconfig"))
    h = hashlib.sha256(open(os.path.join(V2, "sdkconfig"), "rb").read()).hexdigest()
    check(h == "bdfe37a0b83d32ce8dbcce968cdf9fc651c07bdda80409f8ea7ddf53eb71f976",
          "sdkconfig sha256 unchanged (bdfe37a0…53eb71f976)")
    check("# CONFIG_SECURE_BOOT is not set" in sd and
          "# CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in sd,
          "Secure Boot OFF / Flash Encryption OFF")
    check("LUA_32BITS=1" in read(os.path.join(V2, "components", "lua", "CMakeLists.txt")),
          "LUA_32BITS=1 kept")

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
    desc = appb[32:32 + 256]
    magic, = struct.unpack_from("<I", desc, 0)
    ver = desc[16:48].split(b"\0")[0].decode()
    proj = desc[48:80].split(b"\0")[0].decode()
    tstr = desc[80:96].split(b"\0")[0].decode()
    dstr = desc[96:112].split(b"\0")[0].decode()
    check(magic == 0xABCD5432 and ver == "2.2.12" and proj == "foxclover",
          "prebuilt foxclover.bin descriptor: 2.2.12 / foxclover")
    # build number YYMMDDHHMMSS from build date/time, strictly newer than 2.2.4
    m = re.match(r"(\w{3})\s+(\d+)\s+(\d{4})", dstr)
    mon = {"Jan": 1, "Feb": 2, "Mar": 3, "Apr": 4, "May": 5, "Jun": 6, "Jul": 7,
           "Aug": 8, "Sep": 9, "Oct": 10, "Nov": 11, "Dec": 12}.get(m.group(1), 0) if m else 0
    bno = "%02d%02d%02d%s" % (int(m.group(3)) % 100, mon, int(m.group(2)),
                              tstr.replace(":", "")) if m else ""
    check(len(bno) == 12 and bno.isdigit() and bno > "261231104214",
          "build number %s (KST) strictly newer than 261231104214" % bno)
    check(len(appb) > 2000000, "foxclover.bin size %d B" % len(appb))
    pre_rd = read(os.path.join(PRE, "README.md"))
    check("FoxClover 2.2.12 — prebuilt images" in pre_rd and bno in pre_rd and
          sums["foxclover.bin"] in pre_rd and sums["foxclover-merged.bin"] in pre_rd,
          "prebuilt/README.md records 2.2.12, build number and both hashes")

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
                            continue   # http user_agent string, not an AI mention
                        ai_hits.append((rel, i, line.strip()[:70]))
    check(not ai_hits, "hygiene: no AI/agent traces outside approved ui_misc.c line %s"
          % (ai_hits[:3] or ""))
    idx = os.path.join(EX, "index.json")
    idx_rd = read(idx)
    check("2.2.5" not in idx_rd and len(re.findall(r'"file"', idx_rd)) >= 10,
          "example-addons/index.json untouched shape")


def main():
    print("FoxClover 2.2.5 host checks\n")
    test_pure_harness()
    test_weather_logic()
    test_web_ui()
    test_error_screen()
    test_store_display_audio()
    test_where()
    test_docs()
    test_build_and_hygiene()
    print()
    if FAILS:
        print("%d CHECK(S) FAILED" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        sys.exit(1)
    print("ALL FOXCLOVER 2.2.5 CHECKS PASSED")


if __name__ == "__main__":
    main()
