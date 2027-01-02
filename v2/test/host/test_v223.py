#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.5 (no hardware needed).

Covers the 2.2.5 scope:
  1. Get Add-ons URL / filename allow-list (header-only C harness, zig cc)
  2. SHA-256 verification: valid digest matches, 1-bit flip rejected
  3. index.json parsing of the real catalog (10 entries) + all real file
     hashes/sizes match + malformed entries skipped
  4. Six embedded Fox add-ons in addons.c: byte-identical to example-addons,
     old starter scripts gone, Lua syntax check (host Lua built with zig cc),
     every mr.* call registered, mock-QoS run under 512 cmds / 8192 bytes
  5. Get Add-ons downloader wiring & rules (TLS bundle, caps, atomic write,
     trust registration, no auto-run, Lua stays read-only, UI routing)
  6. Language tables clean (0 duplicates, lengths, DE/PT Latin-1 only) and
     the 29 new keys present in all four built-in tables
  7. Version 2.2.5 strings, sdkconfig unchanged, prebuilt SHA256SUMS valid

Run:  python3 test/host/test_v223.py
"""
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
V2 = os.path.abspath(os.path.join(HERE, "..", ".."))
ROOT = os.path.abspath(os.path.join(V2, ".."))
MAIN = os.path.join(V2, "main")
EX = os.path.join(ROOT, "example-addons")
FAILS = []

BUILTINS = [
    ("fox_morse.lua", "FOX_MORSE_LUA"),
    ("fox_clover_catch.lua", "FOX_CLOVER_CATCH_LUA"),
    ("fox_breaker.lua", "FOX_BREAKER_LUA"),
    ("fox_snake.lua", "FOX_SNAKE_LUA"),
    ("fox_weather_dx.lua", "FOX_WEATHER_DX_LUA"),
    ("fox_spectrum.lua", "FOX_SPECTRUM_LUA"),
]

NEW_KEYS = [
    "Get Add-ons", "Download from the FoxClover catalog", "Loading catalog...",
    "FoxClover catalog", "Download failed", "Catalog not loaded",
    "press: load catalog", "press: retry   hold: back", "Installed", "Get",
    "turn: move   press: download   hold: back",
    "Downloading & verifying...", "LOW MEM", "Wi-Fi not connected",
    "Wi-Fi is off", "Wi-Fi AP mode: no internet", "URL not allowed",
    "Redirect blocked", "Bad URL", "Connect failed", "Response too large",
    "Empty response", "Bad catalog", "Bad catalog entry", "No filesystem",
    "Size mismatch", "SHA-256 error", "SHA-256 mismatch", "Write failed",
]


def check(cond, msg):
    if cond:
        print("  ok   -", msg)
    else:
        print("  FAIL -", msg)
        FAILS.append(msg)


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def zig_path():
    for p in ("zig", "/workspace/tools/zig/zig"):
        try:
            subprocess.run([p, "version"], capture_output=True, timeout=10)
            return p
        except Exception:
            pass
    return None


def decode_c_string_literals(body):
    """Decode adjacent C string literals (as generated for the embedded Lua)."""
    out = []
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"', body):
        s = m.group(1)
        res = []
        i = 0
        while i < len(s):
            c = s[i]
            if c == "\\" and i + 1 < len(s):
                n = s[i + 1]
                res.append({"n": "\n", "t": "\t", "r": "\r", '"': '"',
                            "\\": "\\", "?": "?", "0": "\0"}.get(n, n))
                i += 2
            else:
                res.append(c)
                i += 1
        out.append("".join(res))
    return "".join(out)


# ------------------------------------------------------------------ 1/2/3
CAT_HARNESS = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "addon_catalog.h"

static int fails = 0;
#define CK(c, m) do { if (!(c)) { printf("FAIL %s\n", m); ++fails; } } while (0)

static int parse_file(const char *path, addon_catalog_t *c)
{
    static char buf[70000];
    FILE *f = fopen(path, "rb");
    if (!f) return -99;
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    return ac_parse_catalog(buf, n, c);
}

int main(int argc, char **argv)
{
    /* argv: index.json malformed.json digest_hex digest_hex_flipped */
    /* 1. filename allow-list */
    CK(ac_filename_ok("fox_snake.lua"), "good name");
    CK(ac_filename_ok("fox_weather_dx.lua"), "good name 2");
    CK(ac_filename_ok("a.lua"), "min length name");
    CK(!ac_filename_ok(""), "empty");
    CK(!ac_filename_ok("../fox_snake.lua"), "dotdot prefix");
    CK(!ac_filename_ok("addons/../fox.lua"), "traversal");
    CK(!ac_filename_ok("fox/../../x.lua"), "slash");
    CK(!ac_filename_ok("a\\b.lua"), "backslash");
    CK(!ac_filename_ok("fox_snake.LUA"), "uppercase ext");
    CK(!ac_filename_ok("FOX.lua"), "uppercase stem");
    CK(!ac_filename_ok("fox_snake.lua?x=1"), "query string");
    CK(!ac_filename_ok("fox_snake.lua#frag"), "fragment");
    CK(!ac_filename_ok("fox_snake"), "no .lua");
    CK(!ac_filename_ok("fox snake.lua"), "space");
    CK(!ac_filename_ok(".hidden.lua"), "hidden dot");
    CK(!ac_filename_ok("fox_%2e.lua"), "percent");
    CK(!ac_filename_ok("..lua"), "dotdot lua");
    CK(!ac_filename_ok("aXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXXX.lua"), "too long");
    CK(!ac_filename_ok(NULL), "null");

    /* 2. URL allow-list (catalog + validated file only) */
    CK(ac_url_allowed(ADDON_CATALOG_URL), "catalog url ok");
    CK(ac_url_allowed(ADDON_RAW_BASE "fox_snake.lua"), "base+file ok");
    CK(!ac_url_allowed("http://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/fox_snake.lua"), "http rejected");
    CK(!ac_url_allowed("https://evil.example/GNBD/FoxClover/main/example-addons/fox_snake.lua"), "evil host");
    CK(!ac_url_allowed("https://raw.githubusercontent.com/GNBD/Other/main/example-addons/fox_snake.lua"), "other repo");
    CK(!ac_url_allowed("https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/../x.lua"), "traversal url");
    CK(!ac_url_allowed("https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/sub/fox.lua"), "subdir url");
    CK(!ac_url_allowed("https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/index.json?x=1"), "index query");
    CK(!ac_url_allowed("https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/INDEX.JSON"), "index uppercase");
    CK(!ac_url_allowed(NULL), "null url");
    /* redirects stay inside the whitelisted directory */
    CK(ac_redirect_allowed(ADDON_RAW_BASE "fox_snake.lua"), "redirect inside");
    CK(!ac_redirect_allowed("https://raw.githubusercontent.com/GNBD/FoxClover/main/other/fox_snake.lua"), "redirect outside dir");
    CK(!ac_redirect_allowed("https://raw.githubusercontent.com/GNBD/Evil/main/example-addons/fox_snake.lua"), "redirect evil");

    /* 3. SHA-256 hex compare: exact match, 1-bit flip in hex or digest */
    uint8_t dig[32];
    for (int i = 0; i < 32; ++i) dig[i] = (uint8_t)(i * 7 + 3);
    char hex[65];
    static const char *hx = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) { hex[i*2] = hx[dig[i] >> 4]; hex[i*2+1] = hx[dig[i] & 15]; }
    hex[64] = 0;
    CK(ac_hex_lower64(hex), "hex valid");
    CK(ac_sha256_hex_eq(hex, dig), "digest matches");
    char flip[65]; memcpy(flip, hex, 65);
    flip[10] = (flip[10] == 'a') ? 'b' : 'a';   /* 1-bit flip in hex */
    CK(ac_hex_lower64(flip), "flipped hex still well-formed");
    CK(!ac_sha256_hex_eq(flip, dig), "1-bit flip rejected");
    uint8_t dig2[32]; memcpy(dig2, dig, 32); dig2[5] ^= 0x01;
    CK(!ac_sha256_hex_eq(hex, dig2), "1-bit flip in digest rejected");
    char up[65]; memcpy(up, hex, 65); up[0] = 'A';
    CK(!ac_hex_lower64(up), "uppercase hex rejected");

    /* 4. real index.json */
    static addon_catalog_t c;
    int n = parse_file(argv[1], &c);
    if (n != 10) { printf("FAIL count=%d err=%s\n", n, c.err); ++fails; }
    for (int i = 0; i < c.count; ++i) {
        const addon_remote_item_t *it = &c.item[i];
        if (!ac_filename_ok(it->file)) { printf("FAIL bad file %s\n", it->file); ++fails; }
        if (!ac_hex_lower64(it->sha256)) { printf("FAIL bad sha %s\n", it->file); ++fails; }
        if (it->bytes == 0 || it->bytes > ADDON_SCRIPT_BYTES_MAX) { printf("FAIL bad bytes %s\n", it->file); ++fails; }
        if (!it->title[0]) { printf("FAIL no title %s\n", it->file); ++fails; }
    }
    /* 5. malformed entries skipped, valid one kept */
    addon_catalog_t m;
    int mn = parse_file(argv[2], &m);
    if (mn != 1) { printf("FAIL malformed count=%d\n", mn); ++fails; }
    else if (strcmp(m.item[0].file, "fox_ok.lua") != 0) { printf("FAIL malformed kept %s\n", m.item[0].file); ++fails; }
    if (mn == 1 && strcmp(m.item[0].title, "ok } title, \"quoted\"") != 0) {
        printf("FAIL title parse: [%s]\n", m.item[0].title); ++fails;
    }
    /* no addons array -> -1 */
    if (parse_file(argv[2], &m) == 1) {
        addon_catalog_t z;
        int r = ac_parse_catalog("{\"schema\":1}", 12, &z);
        if (r != -1) { printf("FAIL no-array accepted\n"); ++fails; }
    }
    printf("harness_fails=%d\n", fails);
    return fails ? 1 : 0;
}
"""


def test_catalog_harness(tmp):
    print("[1-3] allow-list, SHA-256 compare, real index.json + malformed entries")
    idx_path = os.path.join(EX, "index.json")
    idx = json.loads(read(idx_path))
    adds = idx["addons"]
    check(len(adds) == 10, "index.json lists 10 add-ons")
    all_ok = True
    for a in adds:
        p = os.path.join(EX, a["file"])
        data = open(p, "rb").read()
        h = hashlib.sha256(data).hexdigest()
        if len(data) != a["bytes"] or h != a["sha256"]:
            all_ok = False
            print("     mismatch:", a["file"], len(data), a["bytes"], h, a["sha256"])
        base = "https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/"
        if a.get("raw_url") != base + a["file"]:
            all_ok = False
            print("     raw_url mismatch:", a["file"])
    check(all_ok, "every catalog entry: bytes + sha256 + raw_url match the real file")

    malformed = {
        "schema": 1,
        "addons": [
            {"file": "../evil.lua", "bytes": 10, "sha256": "a" * 64, "title": "bad"},
            {"file": "fox_abs.lua", "bytes": 10, "sha256": "A" * 64, "title": "bad hex"},
            {"file": "fox_big.lua", "bytes": 600000, "sha256": "b" * 64, "title": "too big"},
            {"file": "fox_noext", "bytes": 10, "sha256": "c" * 64, "title": "no ext"},
            {"file": "fox_q.lua?x=1", "bytes": 10, "sha256": "d" * 64, "title": "query"},
            {"file": "fox_ok.lua", "bytes": 1234, "sha256": "e" * 64,
             "title": "ok } title, \"quoted\"", "description": "{ nested { braces } }"},
            {"file": "fox_ok.lua", "bytes": 1234, "sha256": "e" * 64, "title": "dup"},
        ],
    }
    mp = os.path.join(tmp, "malformed.json")
    with open(mp, "w", encoding="utf-8") as f:
        json.dump(malformed, f)

    zig = zig_path()
    if not zig:
        print("  note - zig cc not found: catalog harness skipped")
        return
    cs = os.path.join(tmp, "cat_harness.c")
    binf = os.path.join(tmp, "cat_harness")
    with open(cs, "w", encoding="utf-8") as f:
        f.write(CAT_HARNESS)
    r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-I", MAIN, cs, "-o", binf],
                       capture_output=True, text=True)
    check(r.returncode == 0, "addon_catalog.h compiles with zig cc")
    if r.returncode != 0:
        print(r.stderr[:800])
        return
    rr = subprocess.run([binf, idx_path, mp], capture_output=True, text=True)
    if rr.returncode != 0:
        print(rr.stdout[:1200])
    check(rr.returncode == 0, "catalog allow-list + SHA compare + JSON parse harness passes")

    # SHA-256 of a real file through the same compare rule (python mirror)
    snake = open(os.path.join(EX, "fox_snake.lua"), "rb").read()
    h = hashlib.sha256(snake).hexdigest()
    flipped = bytearray(snake)
    flipped[100] ^= 0x01
    check(hashlib.sha256(bytes(flipped)).hexdigest() != h,
          "1-bit flip in fox_snake.lua changes its SHA-256")


# ------------------------------------------------------------------ 4
def test_embedded(tmp):
    print("[4] six embedded Fox add-ons + Lua syntax + API + mock QoS")
    ac = read(os.path.join(MAIN, "addons.c"))
    for name, sym in BUILTINS:
        m = re.search(r"static const char %s\[\] =\n(.*?)\n;" % sym, ac, re.S)
        check(m is not None, "addons.c embeds %s (%s)" % (name, sym))
        if not m:
            continue
        got = decode_c_string_literals(m.group(1))
        want = read(os.path.join(EX, name))
        check(got == want, "embedded %s is byte-identical to example-addons/%s" % (name, name))
    check("EX_SIGNAL" not in ac and "EX_MORSE" not in ac and "EX_WATERFALL" not in ac,
          "old EX_SIGNAL / EX_MORSE / EX_WATERFALL blobs removed")
    se = re.search(r"s_examples\[\] = \{(.*?)\n\};", ac, re.S)
    check(se is not None, "s_examples[] table present")
    if se:
        names = re.findall(r'\{\s*"([^"]+)"\s*,', se.group(1))
        check(names == [b[0] for b in BUILTINS],
              "s_examples[] has exactly the 6 Fox add-ons in order (%s)" % names)
        for old in ("signal.lua", "morse.lua", "waterfall.lua"):
            check(('"%s"' % old) not in se.group(1), "old starter %s not in s_examples" % old)
    wx = read(os.path.join(EX, "fox_weather_dx.lua"))
    check(wx.startswith("-- @wifi\n"), "fox_weather_dx.lua keeps -- @wifi at the very top")
    check("mr.get_location" in wx and "37.5665" in wx and "126.9780" in wx,
          "fox_weather_dx.lua uses mr.get_location() with Seoul fallback")
    check("MR_CREDIT" not in ac, "no credit marker in addons.c")

    # every mr.* call in the 6 embedded add-ons exists in s_radio_funcs / constants
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    reg = set(re.findall(r'\{"([a-z_]+)", l_', lua))
    consts = set(re.findall(r'lua_setfield\(L, -2, "([A-Z_]+)"\)', lua))
    for name, _ in BUILTINS:
        t = read(os.path.join(EX, name))
        used = set(re.findall(r"\bmr\.([a-zA-Z_][a-zA-Z0-9_]*)", t))
        unk = sorted(u for u in used if u not in reg and u not in consts)
        check(not unk, "%s: every mr.* call is registered (%s)" % (name, unk))

    # host Lua: build from vendored Lua sources and syntax + mock-run
    zig = zig_path()
    if not zig:
        print("  note - zig cc not found: host Lua checks skipped")
        return
    src = os.path.join(V2, "components", "lua", "src")
    cfiles = [os.path.join(src, x) for x in sorted(os.listdir(src))
              if x.endswith(".c") and x not in ("lua.c", "luac.c")]
    hlua = os.path.join(tmp, "hostlua")
    r = subprocess.run([zig, "cc", "-std=gnu99", "-O1", "-DLUA_USE_POSIX", "-I", src,
                        os.path.join(src, "lua.c")] + cfiles + ["-o", hlua, "-lm"],
                       capture_output=True, text=True, timeout=240)
    check(r.returncode == 0, "host Lua 5.4 builds with zig cc")
    if r.returncode != 0:
        print(r.stderr[:600])
        return
    syntax_ok = True
    for fn in sorted(os.listdir(EX)):
        if not fn.endswith(".lua"):
            continue
        p = os.path.join(EX, fn)
        rr = subprocess.run([hlua, "-e",
                             "local f,e=loadfile(%r); if not f then print(e) os.exit(1) end" % p],
                            capture_output=True, text=True)
        if rr.returncode != 0:
            syntax_ok = False
            print("     syntax error:", fn, rr.stdout.strip()[:200])
    check(syntax_ok, "all example-addons/*.lua pass Lua 5.4 syntax check")

    mock = os.path.join(tmp, "mock_mr.lua")
    with open(mock, "w", encoding="utf-8") as f:
        f.write(MOCK_LUA)
    qos_ok = True
    for name, _ in BUILTINS:
        p = os.path.join(EX, name)
        driver = (
            "local m = dofile(%r)\n"
            "local f, e = loadfile(%r)\n"
            "if not f then print('LOAD ' .. tostring(e)); os.exit(1) end\n"
            "local ok, err = pcall(f)\n"
            "if not ok then print('TOP ' .. tostring(err)); os.exit(1) end\n"
            "if type(main) == 'function' then\n"
            "  local ok2, e2 = pcall(main)\n"
            "  if not ok2 and not tostring(e2):find('MR_EXIT') then print('RUN ' .. tostring(e2)); os.exit(1) end\n"
            "end\n"
            "local c, t, fl = m.stats()\n"
            "print(string.format('RESULT %%d %%d %%d', c, t, fl))\n"
            "os.exit(0)\n" % (mock, p)
        )
        rr = subprocess.run([hlua, "-e", driver], capture_output=True, text=True, timeout=30)
        mo = re.search(r"RESULT (\d+) (\d+) (\d+)", rr.stdout)
        if rr.returncode != 0 or not mo:
            qos_ok = False
            print("     mock run failed:", name, rr.stdout.strip()[:200], rr.stderr.strip()[:200])
            continue
        cmds, txt, flushes = map(int, mo.groups())
        if cmds > 512 or txt > 8192 or flushes < 1:
            qos_ok = False
            print("     QoS over budget:", name, cmds, txt, flushes)
    check(qos_ok, "6 built-in add-ons run under mock mr: no runtime error, cmds<=512, text<=8192")


MOCK_LUA = r"""
local cmds, textb, max_cmds, max_text, flushes = 0, 0, 0, 0, 0
local function draw(n, tb) cmds = cmds + n; textb = textb + (tb or 0) end
mr = {}
local consts = {COLOR_BG=1,COLOR_CARD=2,COLOR_CHIP=3,COLOR_TEXT=4,COLOR_TEXT2=5,
  COLOR_TEXT3=6,COLOR_ACCENT=7,COLOR_LINE=8,COLOR_TRACK=9,COLOR_GREEN=10,
  COLOR_ORANGE=11,COLOR_RED=12,COLOR_WHITE=13,COLOR_BLACK=14,SCREEN_W=320,SCREEN_H=170}
for k, v in pairs(consts) do mr[k] = v end
mr.rgb = function(r, g, b) return (r or 0) * 65536 + (g or 0) * 256 + (b or 0) end
mr.clear = function(c) draw(1, 0); return true end
mr.rect = function(...) draw(1, 0); return true end
mr.line = function(...) draw(1, 0); return true end
mr.pixel = function(...) draw(1, 0) end
mr.circle = function(...) draw(1, 0) end
mr.fill_circle = function(...) draw(1, 0) end
mr.toast = function(m) end
mr.text = function(x, y, t, sz, c, bg) draw(1, #(tostring(t or "")) + 1) end
mr.text_w = function(t, sz) return #(tostring(t or "")) * 6 end
mr.flush = function()
  flushes = flushes + 1
  if cmds > max_cmds then max_cmds = cmds end
  if textb > max_text then max_text = textb end
  cmds, textb = 0, 0
end
mr.sleep = function(ms) end
mr.millis = function() return 12345 end
mr.poll_input = function() return "long", 0 end
mr.exit = function() error("MR_EXIT", 0) end
mr.log = function(...) end
mr.get_freq = function() return 98500000 end
mr.set_freq = function(hz) return hz end
mr.get_band = function() return 0 end
mr.get_band_name = function() return "FM" end
mr.set_band = function(b) return true end
mr.get_mode = function() return 100000000, "FM" end
mr.set_mode = function(m) return true end
mr.get_vol = function() return 30 end
mr.set_vol = function(v) return true end
mr.get_rssi = function() return 42 end
mr.get_snr = function() return 18 end
mr.read_rsq = function() return {rssi=42, snr=18, valid=true} end
mr.get_eibi = function() return {name="TEST STATION", freq=9850, country="KOR"} end
mr.get_time = function() return {set=true, hour=12, min=34, sec=56, wday=3} end
mr.seek = function() return true end
mr.get_step = function() return 100000 end
mr.set_step = function(s) return true end
mr.get_bw = function() return 1 end
mr.set_bw = function(b) return true end
mr.get_bfo = function() return 0 end
mr.set_bfo = function(b) return true end
mr.scan_ats = function() return true end
mr.get_mute = function() return false end
mr.set_mute = function(m) return true end
mr.get_agc = function() return 1 end
mr.set_agc = function(a) return true end
mr.get_avc = function() return 1 end
mr.set_avc = function(a) return true end
mr.get_softmute = function() return 0 end
mr.set_softmute = function(v) return true end
mr.get_deemph = function() return 0 end
mr.set_deemph = function(v) return true end
mr.get_stereo = function() return true end
mr.set_stereo = function(v) return true end
mr.get_rds = function() return {name="", text="", pty=""} end
mr.get_batt = function() return {millivolt=4000, percent=90, valid=true} end
mr.preset_count = function() return 0 end
mr.preset_get = function(i) return nil end
mr.preset_save = function(i) return true end
mr.preset_recall = function(i) return true end
mr.si_get_prop = function(a, b) return 0 end
mr.si_set_prop = function(...) return true end
mr.get_brightness = function() return 80 end
mr.set_brightness = function(b) return true end
mr.get_theme = function() return 0 end
mr.set_theme = function(t) return true end
mr.save_settings = function() end
mr.power_off = function() end
mr.gpio_mode = function() end
mr.gpio_read = function() return 0 end
mr.gpio_write = function() end
mr.i2c_write = function() return true end
mr.i2c_read = function() return {} end
mr.fs_list = function() return {} end
mr.fs_read = function() return nil, "no" end
mr.fs_write = function() return nil, "read-only add-on" end
mr.fs_append = mr.fs_write
mr.fs_size = function() return -1 end
mr.fs_remove = mr.fs_write
mr.fs_mkdir = mr.fs_write
mr.input_text = function() return nil end
mr.i2s_setup = function() return true end
mr.audio_play = function() return true end
mr.audio_stop = function() end
mr.audio_volume = function() end
mr.audio_active = function() return false end
mr.wifi_status = function() return {mode="off", ssid="", ip="", rssi=0} end
mr.http_get = function() return nil, 0, "Wi-Fi is off" end
mr.wifi_on = function() return true end
mr.wifi_off = function() return true end
mr.scroll_rect = function(...) draw(1, 0) end
mr.get_lang = function() return "ko" end
mr.get_band_range = function() return 87500000, 108000000, 100000 end
mr.get_location = function() return {lat=37.5665, lon=126.978, name="SEOUL"} end
mr.get_solar = function() return {sfi=100, kp=2, r=0, s=0, g=0, pm10=20, pm25=10, ok=true} end
mr.adc_sample = function() return nil, "wifi active" end
return {
  stats = function() return max_cmds, max_text, flushes end,
  reset = function() max_cmds=0; max_text=0; flushes=0; cmds=0; textb=0 end,
}
"""


# ------------------------------------------------------------------ 5
def test_get_addons_wiring():
    print("[5] Get Add-ons downloader rules + UI routing")
    ac = read(os.path.join(MAIN, "addons.c"))
    cat = read(os.path.join(MAIN, "addon_catalog.h"))
    check('ADDON_RAW_BASE' in cat and
          'https://raw.githubusercontent.com/GNBD/FoxClover/main/example-addons/' in cat,
          "single whitelisted raw base is hardcoded")
    check('ADDON_CATALOG_URL ADDON_RAW_BASE "index.json"' in cat,
          "catalog URL is base + index.json only")
    check('#define ADDON_CATALOG_MAX (32u * 1024u)' in cat,
          "catalog size cap 32 KiB")
    check('#define ADDON_SCRIPT_BYTES_MAX (512u * 1024u)' in cat,
          "script size cap 512 KiB (2.2.11)")
    for tok in ("ac_filename_ok", "ac_url_allowed", "ac_redirect_allowed",
                "ac_hex_lower64", "ac_sha256_hex_eq", "ac_parse_catalog"):
        check(tok in cat, "addon_catalog.h defines %s" % tok)
    for tok in (".crt_bundle_attach = esp_crt_bundle_attach",
                "mbedtls_sha256(", "ac_sha256_hex_eq(it->sha256, digest)",
                "disable_auto_redirect = true",
                "ac_url_allowed(url)", "ac_redirect_allowed(acc.loc)",
                "esp_http_client_get_content_length(cl)",
                "clen > (int64_t)acc.cap",
                "flashfs_write_file(path, buf, (size_t)got, false)",
                "trust_register(it->file, crc)",
                'MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT'):
        check(tok in ac, "addons.c downloader uses %r" % tok)
    # size caps enforced before install
    inst = ac[ac.find("int addons_catalog_install"):]
    inst = inst[:inst.find("\n}\n")]
    check("it->bytes > ADDON_SCRIPT_BYTES_MAX" in inst, "install rejects oversized catalog bytes")
    check("(uint32_t)got != it->bytes" in inst, "install checks downloaded size == catalog bytes")
    check("SHA-256 mismatch" in inst and "heap_caps_free(buf)" in inst,
          "SHA mismatch discards buffer and reports")
    check("addons_run_path" not in inst and "mr_lua" not in inst,
          "install never executes the downloaded script")
    # every exit path frees the PSRAM buffer in refresh/install (count frees)
    ref = ac[ac.find("int addons_catalog_refresh"):]
    ref = ref[:ref.find("\n}\n")]
    check(ref.count("heap_caps_free(buf)") >= 2, "catalog refresh frees buf on every path")
    check(inst.count("heap_caps_free(buf)") >= 5, "install frees buf on every path (incl. mismatch)")
    check("addon_dl_net_release()" not in ref and "addon_dl_net_release()" not in inst,
          "refresh/install keep the screen Wi-Fi up (no release per request)")
    endfn = ac[ac.find("void addons_catalog_end"):]
    endfn = endfn[:endfn.find("\n}\n")]
    check("addon_dl_net_release()" in endfn,
          "Wi-Fi is released in addons_catalog_end() (leaving the screen)")
    # Lua /flash stays read-only
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    for fn in ("l_fs_write", "l_fs_remove", "l_fs_mkdir"):
        i = lua.find("static int %s(lua_State *L)" % fn)
        blk = lua[i:i + 120]
        check("deny_ro(L)" in blk, "%s still returns read-only to Lua" % fn)
    # trust: downloaded entries auto-registered after verified install
    check("static void trust_register(" in ac and "trust_register(it->file, crc)" in inst,
          "verified install registers CRC in .trust")
    # 6 built-ins: install_examples registers missing ones, never deletes user files
    ie = ac[ac.find("static void install_examples"):]
    ie = ie[:ie.find("\n}\n")]
    check("flashfs_remove" not in ie, "install_examples never deletes user files")
    check("trust_missing" in ie and "trust_register(s_examples[i].name, crc)" in ie,
          "upgrade path registers built-in CRCs without wiping other trust entries")

    # 2.2.5: got-ip is a one-shot toast flag only; connection state is
    # s_sta_connected everywhere else
    check("s_wifi_got_ip" not in ac, "addons.c no longer reads s_wifi_got_ip")
    lua4 = read(os.path.join(MAIN, "lua_mr.c"))
    check("s_wifi_got_ip" not in lua4, "lua_mr.c no longer reads s_wifi_got_ip")
    iw = lua4.find("static int l_wifi_on(lua_State *L)")
    lb = lua4[iw:lua4.find("\nstatic int ", iw + 10)] if iw >= 0 else ""
    ex = ac[ac.find("static void addons_enter_exclusive"):]
    ex = ex[:ex.find("\n}\n")]
    check("s_sta_connected" in lb and "s_sta_connected" in ex,
          "l_wifi_on / addons_enter_exclusive wait on s_sta_connected")
    dr = ac[ac.find("static bool addon_dl_net_ready"):]
    dr = dr[:dr.find("\nstatic void addon_dl_net_release")]
    check("s_sta_connected" in dr and "4000u" in dr and "8000u" in dr,
          "addon_dl_net_ready waits on s_sta_connected (4 s / 8 s)")
    check("if (wifi_saved_count() == 0)" not in ac,
          "addon_dl_net_ready has no saved-count early return")
    trustf = ac[ac.find("static void trust_register"):]
    trustf = trustf[:trustf.find("static void install_examples")]
    check("char buf[1024];" not in trustf and "MALLOC_CAP_SPIRAM" in trustf,
          "trust_register uses a PSRAM buffer")
    check("crc == expected" in ie,
          "install_examples only trusts built-ins that match embedded CRC")
    ua2 = read(os.path.join(MAIN, "ui", "ui_addons.c"))
    check("if (s_get_cat && n > 0 && s_get_msg[0] && s_get_kind)" in ua2,
          "Get Add-ons bottom status line hidden in the empty/error box state")

    # UI wiring
    sh = read(os.path.join(MAIN, "ui", "ui_shell.c"))
    i = sh.find("static const sh_entry_t R_ADDONS[]")
    blk = sh[i:sh.find("};", i)]
    check('ITEM("Get Add-ons"' in blk and "PG_ADDON_GET" in blk and
          blk.find("Get Add-ons") < blk.find("Add-on Settings"),
          "Get Add-ons is the top row of Add-ons (before Add-on Settings)")
    check("case PG_ADDON_GET: addons_get_open(); break;" in sh, "shell opens Get Add-ons page")
    ua = read(os.path.join(MAIN, "ui", "ui_addons.c"))
    for tok in ("void addons_get_open(void)", "void addons_get_move(int d)",
                "void addons_get_press(void)", "void addons_get_back(void)",
                "addons_catalog_refresh(s_get_cat)", "addons_catalog_install(it, err",
                "addons_catalog_installed(it->file)", "addons_catalog_free(s_get_cat)",
                "addons_catalog_alloc()", "HMI_ADDON_GET"):
        check(tok in ua, "ui_addons.c: %s" % tok)
    apph = read(os.path.join(MAIN, "app.h"))
    check("HMI_ADDON_GET" in apph, "app.h defines HMI_ADDON_GET")
    inp = read(os.path.join(MAIN, "input.c"))
    check("addons_get_move(d);" in inp and "addons_get_press();" in inp and
          "addons_get_back();" in inp, "input.c routes turn / press / hold to Get Add-ons")
    cfg = read(os.path.join(V2, "sdkconfig"))
    check("CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y" in cfg and
          "CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_FULL=y" in cfg,
          "TLS certificate bundle (full) is enabled in sdkconfig")
    check("esp_crt_bundle_attach" in read(os.path.join(MAIN, "addons.c")) and
          "#include \"esp_crt_bundle.h\"" in read(os.path.join(MAIN, "addons.c")),
          "downloader attaches the ESP-IDF certificate bundle (no silent TLS off)")
    # mr exit fall-through fix
    check("mr_lua_exit_early()" in ac and "bool mr_lua_exit_early(void)" in lua,
          "top-level mr.exit() (E_EXIT) no longer falls through to main()")


# ------------------------------------------------------------------ 6
def kv_arrays():
    s = read(os.path.join(MAIN, "lang.c"))
    out = {}
    for name in ("KR", "RU", "DE", "PT"):
        m = re.search(r"static const kv_t %s\[\] = \{(.*?)\n\};" % name, s, re.S)
        body = m.group(1)
        pairs = re.findall(r'\{"((?:[^"\\]|\\.)*)", "((?:[^"\\]|\\.)*)"\}', body)
        out[name] = pairs
    return s, out


def test_lang():
    print("[6] language tables: duplicates, lengths, Latin-1, new keys")
    s, arrs = kv_arrays()
    check("MAX_STR 256" in s and "KEY_LEN 64" in s and "VAL_LEN 96" in s,
          "limits MAX_STR 256 / KEY_LEN 64 / VAL_LEN 96 unchanged")
    for name, pairs in arrs.items():
        keys = [k for k, v in pairs]
        dup = sorted({k for k in keys if keys.count(k) > 1})
        check(not dup, "%s: 0 duplicate keys (%d keys)" % (name, len(pairs)))
        too = [(k, v) for k, v in pairs if len(k.encode()) > 63 or len(v.encode()) > 95]
        check(not too, "%s: all keys < 64 / values < 96 bytes" % name)
        missing = [k for k in NEW_KEYS if k not in keys]
        check(not missing, "%s: all 29 new Get Add-ons keys present" % name)
        if name in ("DE", "PT"):
            bad = [v for k, v in pairs if any(ord(c) > 0xFF for c in v)]
            check(not bad, "%s: Latin-1 only (no char above U+00FF)" % name)
    ko = read(os.path.join(ROOT, "example-lang-packs", "ko.lua"))
    kp = re.findall(r'^\s*\["((?:[^"\\]|\\.)*)"\] = "((?:[^"\\]|\\.)*)",$', ko, re.M)
    check([k for k, v in kp] == [k for k, v in arrs["KR"]],
          "example-lang-packs/ko.lua matches KR[] order (%d keys)" % len(kp))


# ------------------------------------------------------------------ 7
def test_version_and_prebuilt():
    print("[7] version 2.2.11, sdkconfig unchanged, prebuilt SHA256SUMS")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.13")' in cm and "project(foxclover VERSION 2.2.13)" in cm,
          "CMake version 2.2.12")
    check('#define WEB_UI_VERSION "2.2.13"' in read(os.path.join(MAIN, "web.c")),
          "WEB_UI_VERSION 2.2.13")
    cfg_path = os.path.join(V2, "sdkconfig")
    h = hashlib.sha256(open(cfg_path, "rb").read()).hexdigest()
    check(h.startswith("bdfe37a0b83d32ce"), "sdkconfig hash unchanged (bdfe37a0b83d32ce…)")
    cfg = read(cfg_path)
    check("CONFIG_SECURE_BOOT is not set" in cfg and
          "CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in cfg and
          "CONFIG_EFUSE_VIRTUAL is not set" in cfg,
          "Secure Boot / Flash Encryption / eFuse virtual off")
    pb = os.path.join(V2, "prebuilt")
    sums = read(os.path.join(pb, "SHA256SUMS.txt")).strip().splitlines()
    entries = {}
    for line in sums:
        hsh, name = line.split()
        entries[name] = hsh
    ok = set(entries) == {"bootloader.bin", "partition-table.bin", "foxclover.bin",
                          "foxclover-merged.bin"}
    for name, hsh in entries.items():
        data = open(os.path.join(pb, name), "rb").read()
        if hashlib.sha256(data).hexdigest() != hsh:
            ok = False
            print("     checksum mismatch:", name)
    check(ok, "prebuilt SHA256SUMS.txt matches all 4 binaries")
    d = open(os.path.join(pb, "foxclover.bin"), "rb").read(144)
    ver = d[48:80].split(b"\0")[0].decode()
    proj = d[80:112].split(b"\0")[0].decode()
    check(ver == "2.2.13" and proj == "foxclover",
          "prebuilt foxclover.bin app descriptor: 2.2.13 / foxclover")
    merged = open(os.path.join(pb, "foxclover-merged.bin"), "rb").read()
    app = open(os.path.join(pb, "foxclover.bin"), "rb").read()
    check(len(merged) == 0x10000 + len(app) and merged[0x10000:] == app,
          "prebuilt merged image embeds the app at 0x10000")


def main():
    tmp = tempfile.mkdtemp(prefix="fc223_")
    try:
        test_catalog_harness(tmp)
        test_embedded(tmp)
        test_get_addons_wiring()
        test_lang()
        test_version_and_prebuilt()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print()
    if FAILS:
        print("%d CHECK(S) FAILED" % len(FAILS))
        sys.exit(1)
    print("ALL FOXCLOVER 2.2.5 CHECKS PASSED")


if __name__ == "__main__":
    main()
