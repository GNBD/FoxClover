#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.12 (no hardware needed).

Covers the 2.2.12 scope:
  A. `-- @hold` opt-in header + "long" input event
       1. header parse (top comment block only, same rule as -- @wifi) [C harness]
       2. legacy default unchanged: long press still exits
       3. -- @hold: long press does NOT exit, "long" is pushed [C harness]
  B. Lua add-on /addon web page API + sample fox_websdr.lua
       4. addon_web.c buffer caps (64 KiB HTML / 8 KiB JSON), clear, PSRAM,
          lock/unlock balance, no leak [C harness]
       5. /addon + /addon/data handlers: Basic Auth inherited, content types,
          no-store, empty-page message, clear on exit/error
       6. mr.web_html / mr.web_json / mr.web_url registrations + web_url logic
  C. Optional external I2S DAC (default OFF, unverified on hardware)
       7. audio_i2s_config.h pin validation [C harness against board.h pins]
       8. default-OFF zero-init guard (pins -1, no I2S/task/DMA when disabled)
       9. audio_state() API + mr.audio_play true | false, err + mr.audio_vol
      10. stream client buffer_size_tx = 2048 (>= 2048)
      11. /api/settings GET/POST + NVS storage keys
  D. fox_websdr.lua syntax under lua_host + stub runtime + content checks
  E. version 2.2.12, sdkconfig, prebuilt, docs, hygiene

Run:  python3 test/host/test_v2212.py
"""
import hashlib
import os
import re
import shutil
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
PRE = os.path.join(V2, "prebuilt")
STORAGE = os.path.join(V2, "components", "storage")
LUA_HOST = "/workspace/scratch/luabuild/lua_host"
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


# --------------------------------------------------------------- A. @hold
HOLD_HARNESS_HEAD = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#define ADDON_IN_LEFT  -1
#define ADDON_IN_RIGHT 1
#define ADDON_IN_CLICK 2
#define ADDON_IN_LONG  3
static volatile bool s_app_exit;
static volatile bool s_app_hold;
static uint32_t s_last_input_ms;
static uint32_t now_ms(void) { return 1234; }
static int g_pushed[8];
static int g_npush;
static void input_push(int code) { if (g_npush < 8) g_pushed[g_npush++] = code; }
'''

HOLD_HARNESS_TAIL = r'''
static int fails;
static void expect(int cond, const char *name)
{
    printf("%s %s\n", name, cond ? "OK" : "FAIL");
    if (!cond) fails++;
}
int main(void)
{
    /* 1. header parse — top comment block only */
    expect(header_wants_hold("-- @hold\nfunction main() end\n", 30),
           "H_TOP");
    expect(header_wants_hold("-- @name X\n-- @wifi\n-- @hold\n-- note\nlocal a = 1\n", 51),
           "H_AFTER_WIFI");
    expect(header_wants_hold("-- @name X\n-- @hold extra\n\nfunction main() end\n", 47),
           "H_TRAILING_TEXT");
    expect(!header_wants_hold("-- @name X\n-- @wifi\nlocal a = 1\n", 32),
           "H_ABSENT");
    expect(!header_wants_hold("-- @name X\nlocal a = 1\n-- @hold\n", 31),
           "H_AFTER_CODE");
    expect(!header_wants_hold("local a = 1\n-- @hold\n", 21),
           "H_NOT_IN_HEADER");
    expect(!header_wants_hold("", 0), "H_EMPTY");

    /* 2. legacy default: long press still exits immediately */
    s_app_hold = false; s_app_exit = false; g_npush = 0;
    addons_input(ADDON_IN_LONG);
    expect(s_app_exit && g_npush == 1 && g_pushed[0] == ADDON_IN_LONG,
           "LEGACY_LONG_EXITS");
    expect(s_last_input_ms == 1234, "LEGACY_STAMP");

    /* legacy click does not exit */
    s_app_exit = false; g_npush = 0;
    addons_input(ADDON_IN_CLICK);
    expect(!s_app_exit && g_npush == 1 && g_pushed[0] == ADDON_IN_CLICK,
           "LEGACY_CLICK");

    /* 3. -- @hold: long press is delivered, no exit */
    s_app_hold = true; s_app_exit = false; g_npush = 0;
    addons_input(ADDON_IN_LONG);
    expect(!s_app_exit && g_npush == 1 && g_pushed[0] == ADDON_IN_LONG,
           "HOLD_LONG_DELIVERED_NO_EXIT");

    /* -- @hold: click still delivered, no exit */
    s_app_exit = false; g_npush = 0;
    addons_input(ADDON_IN_CLICK);
    expect(!s_app_exit && g_npush == 1 && g_pushed[0] == ADDON_IN_CLICK,
           "HOLD_CLICK");
    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


def test_hold_header_and_long_event():
    print("[1] -- @hold header + \"long\" input event")
    ac = read(os.path.join(MAIN, "addons.c"))
    ah = read(os.path.join(MAIN, "addons.h"))
    lm = read(os.path.join(MAIN, "lua_mr.c"))
    doc = read(os.path.join(DOCS, "lua-api.md"))

    check("static bool header_wants_hold(const char *src, size_t len)" in ac,
          "addons.c: header_wants_hold() defined (cloned from header_wants_wifi)")
    hb = fn_body(ac, "static bool header_wants_hold(const char *src, size_t len)")
    check('strncmp(src + i, "-- @hold", 8) == 0' in hb,
          "header_wants_hold matches '-- @hold' at line start in the top comment block")
    check("!(src[i] == '-' && i + 1 < len && src[i + 1] == '-')" in hb and
          "break;" in hb,
          "header scan stops at the first code line (same rule as -- @wifi)")
    check("bool addons_wants_hold(const char *path)" in ac and
          "bool addons_wants_hold(const char *path);" in ah,
          "public addons_wants_hold(path) helper (mirrors addons_wants_wifi)")
    check("static volatile bool s_app_hold;" in ac,
          "addons.c: s_app_hold state flag (default false)")

    inp = fn_body(ac, "void addons_input(int code)")
    check("if (code == ADDON_IN_LONG && !s_app_hold) {" in inp and
          "s_app_exit = true;" in inp,
          "addons_input: long press only sets s_app_exit when s_app_hold is false")
    check("input_push(code);" in inp,
          "addons_input always pushes the event (long reaches the input queue)")

    rp = fn_body(ac, "bool addons_run_path(const char *path)")
    check("bool hold = header_wants_hold(buf, len);" in rp,
          "addons_run_path reads -- @hold from the script header")
    check("s_app_hold = hold;" in rp,
          "addons_run_path stores the -- @hold flag for this run")
    done = fn_body(ac, "static void app_task(void *arg)")
    check("s_app_hold = false;" in done,
          "app_task resets s_app_hold on exit/error")

    check('case ADDON_IN_LONG:  return "long";' in lm,
          "lua_mr.c: poll_input still names ADDON_IN_LONG 'long'")

    check("| `-- @hold` |" in doc and "-- @hold" in doc,
          "lua-api.md documents the -- @hold header")
    check("mr.exit()" in doc and ("직접" in doc and "종료" in doc),
          "lua-api.md warns that -- @hold scripts must implement a manual exit")

    zig = zig_path()
    check(zig is not None, "zig cc available for the @hold harness")
    if zig:
        with tempfile.TemporaryDirectory() as td:
            src = (HOLD_HARNESS_HEAD + hb + "\n" + inp + "\n" + HOLD_HARNESS_TAIL)
            cpath = os.path.join(td, "hold.c")
            open(cpath, "w").write(src)
            exe = os.path.join(td, "hold")
            r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-w", cpath, "-o", exe],
                               capture_output=True, text=True, timeout=120)
            check(r.returncode == 0, "hold harness compiles %s" % r.stderr[:200])
            if r.returncode == 0:
                o = subprocess.run([exe], capture_output=True, text=True, timeout=30)
                lines = o.stdout.splitlines()
                check(o.returncode == 0 and " FAIL" not in o.stdout,
                      "hold harness: 13 behaviour checks pass")
                for tag, label in (
                        ("H_TOP", "header '-- @hold' on the first line recognised"),
                        ("H_AFTER_WIFI", "'-- @hold' after '-- @wifi' recognised"),
                        ("H_TRAILING_TEXT", "'-- @hold extra' recognised (prefix, like @wifi)"),
                        ("H_ABSENT", "header without @hold -> false"),
                        ("H_AFTER_CODE", "code line before -- @hold stops the header scan"),
                        ("H_NOT_IN_HEADER", "@hold after code is not a header"),
                        ("H_EMPTY", "empty source -> false"),
                        ("LEGACY_LONG_EXITS", "legacy default: long press sets s_app_exit"),
                        ("LEGACY_CLICK", "legacy default: click does not exit"),
                        ("HOLD_LONG_DELIVERED_NO_EXIT", "@hold: long press delivered as 3 (no exit)"),
                        ("HOLD_CLICK", "@hold: click delivered as 2 (no exit)")):
                    check(tag + " OK" in lines, label)


# --------------------------------------------------------------- B. addon web
ADDON_WEB_HARNESS_HEAD = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define ADDON_WEB_HTML_MAX (64 * 1024)
#define ADDON_WEB_JSON_MAX (8 * 1024)
#define ADDON_WEB_CMD_MAX 2048
#define ADDON_WEB_CMD_SLOTS 8
typedef int *SemaphoreHandle_t;
#define portMAX_DELAY 0xFFFFFFFFu
static int g_sem = 1;
static int g_takes, g_gives, g_allocs, g_frees, g_bad_cap;
static SemaphoreHandle_t xSemaphoreCreateMutex(void) { g_sem++; return &g_sem; }
static int xSemaphoreTake(SemaphoreHandle_t s, unsigned t) { (void)s; (void)t; g_takes++; return 1; }
static int xSemaphoreGive(SemaphoreHandle_t s) { (void)s; g_gives++; return 1; }
static void *heap_caps_malloc(size_t n, unsigned caps) {
    if (!(caps & MALLOC_CAP_SPIRAM)) g_bad_cap++;
    g_allocs++;
    return malloc(n);
}
static void heap_caps_free(void *p) { if (p) g_frees++; free(p); }
'''

ADDON_WEB_HARNESS_TAIL = r'''
static int fails;
static void expect(int cond, const char *name)
{
    printf("%s %s\n", name, cond ? "OK" : "FAIL");
    if (!cond) fails++;
}
int main(void)
{
    addon_web_init();
    size_t len = 123;
    const char *p = addon_web_html_lock(&len);
    expect(p == NULL && len == 0, "EMPTY_HTML");
    addon_web_unlock();
    p = addon_web_json_lock(&len);
    expect(p == NULL && len == 0, "EMPTY_JSON");
    addon_web_unlock();

    const char *h = "<html><body>hello</body></html>";
    expect(addon_web_set_html(h, strlen(h)), "SET_HTML");
    p = addon_web_html_lock(&len);
    expect(p && len == strlen(h) && strncmp(p, h, len) == 0 && p[len] == 0,
           "GET_HTML");
    addon_web_unlock();

    char *big = malloc(ADDON_WEB_HTML_MAX + 8);
    memset(big, 'x', ADDON_WEB_HTML_MAX + 8);

    /* HTML cap: cap+1 rejected, old page kept */
    expect(!addon_web_set_html(big, ADDON_WEB_HTML_MAX + 1), "HTML_OVER_CAP_REJECTED");
    p = addon_web_html_lock(&len);
    expect(p && len == strlen(h) && strncmp(p, h, len) == 0, "HTML_OLD_KEPT_ON_REJECT");
    addon_web_unlock();

    /* exactly the cap is accepted */
    expect(addon_web_set_html(big, ADDON_WEB_HTML_MAX), "HTML_AT_CAP_OK");
    p = addon_web_html_lock(&len);
    expect(p && len == ADDON_WEB_HTML_MAX && p[ADDON_WEB_HTML_MAX] == 0, "HTML_AT_CAP_LEN");
    addon_web_unlock();

    /* JSON set + cap */
    expect(addon_web_set_json("{\"a\":1}", 7), "SET_JSON");
    expect(!addon_web_set_json(big, ADDON_WEB_JSON_MAX + 1), "JSON_OVER_CAP_REJECTED");
    p = addon_web_json_lock(&len);
    expect(p && len == 7 && strcmp(p, "{\"a\":1}") == 0, "JSON_OLD_KEPT_ON_REJECT");
    addon_web_unlock();
    expect(addon_web_set_json(big, ADDON_WEB_JSON_MAX), "JSON_AT_CAP_OK");
    p = addon_web_json_lock(&len);
    expect(p && len == ADDON_WEB_JSON_MAX, "JSON_AT_CAP_LEN");
    addon_web_unlock();

    /* clear with NULL/0 clears one buffer only, clear() frees both */
    expect(addon_web_set_html(NULL, 0), "CLEAR_HTML_RET");
    p = addon_web_html_lock(&len);
    expect(p == NULL && len == 0, "HTML_CLEARED");
    addon_web_unlock();
    p = addon_web_json_lock(&len);
    expect(p && len == ADDON_WEB_JSON_MAX, "JSON_UNTOUCHED_BY_HTML_CLEAR");
    addon_web_unlock();
    addon_web_clear();
    p = addon_web_json_lock(&len);
    expect(p == NULL && len == 0, "JSON_CLEARED");
    addon_web_unlock();
    /* clear is idempotent */
    addon_web_clear();
    expect(addon_web_set_html("", 0), "EMPTY_STRING_CLEARS");

    free(big);
    expect(g_allocs == g_frees, "NO_LEAK");
    expect(g_takes == g_gives, "LOCK_BALANCED");
    expect(g_bad_cap == 0, "PSRAM_CAPS");
    printf("allocs=%d frees=%d takes=%d gives=%d\n", g_allocs, g_frees, g_takes, g_gives);
    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


def test_addon_web_buffers():
    print("[2] addon_web.c buffers: caps, clear, PSRAM, lock/leak")
    aw = read(os.path.join(MAIN, "addon_web.c"))
    ah = read(os.path.join(MAIN, "addon_web.h"))

    check("#define ADDON_WEB_HTML_MAX (64 * 1024)" in ah,
          "addon_web.h: HTML cap 64 KiB")
    check("#define ADDON_WEB_JSON_MAX (8 * 1024)" in ah,
          "addon_web.h: JSON cap 8 KiB")
    check("MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT" in aw,
          "addon_web.c: buffers allocated in PSRAM (MALLOC_CAP_SPIRAM)")
    check("if (len > cap) {" in aw and "return false;                       /* too large: keep old */" in aw,
          "addon_web.c: len > cap -> rejected, old buffer untouched")
    check("if (!nb) {" in aw and "return false;                       /* out of memory: keep old */" in aw,
          "addon_web.c: allocation failure -> rejected, old buffer untouched")
    check("heap_caps_free(old);" in aw,
          "addon_web.c: replaced/cleared buffer is freed")
    check("xSemaphoreCreateMutex()" in aw and "xSemaphoreTake(s_lock, portMAX_DELAY)" in aw and
          "xSemaphoreGive(s_lock);" in aw,
          "addon_web.c: mutex guards writer (add-on task) vs reader (httpd task)")

    # strip #include lines -> compile the whole buffer logic on the host
    body = "\n".join(l for l in aw.splitlines() if not l.strip().startswith("#include"))
    zig = zig_path()
    check(zig is not None, "zig cc available for the addon_web harness")
    if zig:
        with tempfile.TemporaryDirectory() as td:
            cpath = os.path.join(td, "addon_web_host.c")
            open(cpath, "w").write(ADDON_WEB_HARNESS_HEAD + body + ADDON_WEB_HARNESS_TAIL)
            exe = os.path.join(td, "addon_web_host")
            r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-w", "-I", MAIN,
                                cpath, "-o", exe], capture_output=True, text=True,
                               timeout=120)
            check(r.returncode == 0, "addon_web harness compiles %s" % r.stderr[:200])
            if r.returncode == 0:
                o = subprocess.run([exe], capture_output=True, text=True, timeout=30)
                lines = o.stdout.splitlines()
                check(o.returncode == 0 and " FAIL" not in o.stdout,
                      "addon_web harness: all buffer behaviour checks pass")
                for tag, label in (
                        ("EMPTY_HTML", "no HTML registered -> lock returns NULL, len 0"),
                        ("EMPTY_JSON", "no JSON registered -> lock returns NULL, len 0"),
                        ("SET_HTML", "mr.web_html buffer copy succeeds"),
                        ("GET_HTML", "locked HTML matches the copied text + NUL"),
                        ("HTML_OVER_CAP_REJECTED", "HTML > 64 KiB rejected"),
                        ("HTML_OLD_KEPT_ON_REJECT", "rejected HTML keeps the previous page"),
                        ("HTML_AT_CAP_OK", "HTML of exactly 64 KiB accepted"),
                        ("HTML_AT_CAP_LEN", "64 KiB HTML length + NUL preserved"),
                        ("SET_JSON", "JSON string copy succeeds"),
                        ("JSON_OVER_CAP_REJECTED", "JSON > 8 KiB rejected"),
                        ("JSON_OLD_KEPT_ON_REJECT", "rejected JSON keeps the previous data"),
                        ("JSON_AT_CAP_OK", "JSON of exactly 8 KiB accepted"),
                        ("JSON_AT_CAP_LEN", "8 KiB JSON length preserved"),
                        ("CLEAR_HTML_RET", "nil/empty clears the HTML buffer"),
                        ("HTML_CLEARED", "cleared HTML reads back NULL/0"),
                        ("JSON_UNTOUCHED_BY_HTML_CLEAR", "clearing HTML leaves JSON alone"),
                        ("JSON_CLEARED", "addon_web_clear() frees JSON too"),
                        ("EMPTY_STRING_CLEARS", "empty string clears (mr.web_html(''))"),
                        ("NO_LEAK", "all PSRAM blocks freed on replace/clear (allocs == frees)"),
                        ("LOCK_BALANCED", "every lock is unlocked (takes == gives)"),
                        ("PSRAM_CAPS", "every allocation requested PSRAM caps")):
                    check(tag + " OK" in lines, label)


def test_addon_web_routes_and_lua():
    print("[3] /addon + /addon/data routes, Basic Auth, clear-on-exit, mr.web_*")
    wc = read(os.path.join(MAIN, "web.c"))
    lm = read(os.path.join(MAIN, "lua_mr.c"))
    ac = read(os.path.join(MAIN, "addons.c"))

    # handlers
    hp = fn_body(wc, "static esp_err_t http_addon_page_handler(httpd_req_t *req)")
    hd = fn_body(wc, "static esp_err_t http_addon_data_handler(httpd_req_t *req)")
    check(hp.startswith("static esp_err_t http_addon_page_handler(httpd_req_t *req)\n{\n    if (!web_authorized(req)) {\n        return web_require_auth(req);\n    }"),
          "/addon inherits Basic Auth (web_authorized -> web_require_auth)")
    check(hd.startswith("static esp_err_t http_addon_data_handler(httpd_req_t *req)\n{\n    if (!web_authorized(req)) {\n        return web_require_auth(req);\n    }"),
          "/addon/data inherits Basic Auth")
    check('httpd_resp_set_type(req, "text/html; charset=utf-8");' in hp and
          'httpd_resp_set_hdr(req, "Cache-Control", "no-store");' in hp,
          "/addon: text/html; charset=utf-8 + no-store")
    check('httpd_resp_set_type(req, "application/json");' in hd and
          'httpd_resp_set_hdr(req, "Cache-Control", "no-store");' in hd,
          "/addon/data: application/json + no-store")
    check("addon_web_html_lock(&len)" in hp and "httpd_resp_send(req, html, len)" in hp and
          "addon_web_unlock();" in hp,
          "/addon serves the locked buffer and unlocks after send")
    check("addon_web_json_lock(&len)" in hd and "httpd_resp_send(req, json, len)" in hd and
          "addon_web_unlock();" in hd,
          "/addon/data serves the locked JSON buffer and unlocks after send")
    check("No add-on web page active" in wc and "ADDON_WEB_EMPTY_HTML" in hp,
          "empty /addon returns the dark 'No add-on web page active' status page")
    check("no add-on json" in hd,
          "empty /addon/data returns JSON {\"ok\":false,\"error\":\"no add-on json\"}")

    # routes registered
    check('.uri = "/addon",' in wc and '.uri = "/addon/data",' in wc,
          "web.c registers GET /addon and GET /addon/data")
    check("httpd_register_uri_handler(s_http, &addon_page);" in wc and
          "httpd_register_uri_handler(s_http, &addon_data);" in wc,
          "both add-on routes handed to httpd")

    # lifecycle: cleared on exit/error and before every run
    done = fn_body(ac, "static void app_task(void *arg)")
    check("addon_web_clear();" in done,
          "app_task clears + frees /addon buffers on normal exit and error")
    rp = fn_body(ac, "bool addons_run_path(const char *path)")
    check("addon_web_clear();" in rp,
          "addons_run_path clears stale buffers before starting an add-on")
    check("addon_web_init();" in fn_body(ac, "void addons_init(void)"),
          "addons_init creates the addon_web mutex")
    # clear must come after the Lua VM closed (no task can write any more)
    check(done.find("mr_lua_close(L);") >= 0 and
          done.rfind("addon_web_clear();") > done.find("done:"),
          "addon_web_clear() runs in the done: cleanup path after the Lua VM is closed")
    # task-create failure path
    fail_blk = rp[rp.find("if (rc != pdPASS) {"):rp.find("s_task_ran = true;")]
    check("addon_web_clear();" in fail_blk,
          "task-create failure also clears the web buffers")

    # Lua registrations
    check('{"web_html", l_web_html}, {"web_json", l_web_json},' in lm and
          '{"web_url", l_web_url},' in lm,
          "lua_mr.c registers mr.web_html, mr.web_json, mr.web_url")
    wh = fn_body(lm, "static int l_web_html(lua_State *L)")
    check("lua_isnoneornil(L, 1)" in wh and "addon_web_set_html(NULL, 0);" in wh,
          "mr.web_html(nil) clears the page")
    check("if (len == 0) {" in wh and "addon_web_set_html(NULL, 0);" in wh,
          "mr.web_html('') clears the page")
    check("len > ADDON_WEB_HTML_MAX" in wh and '"html too large (max 65536)"' in wh,
          "mr.web_html enforces the 64 KiB cap -> false, err")
    wj = fn_body(lm, "static int l_web_json(lua_State *L)")
    check("len > ADDON_WEB_JSON_MAX" in wj and '"json too large (max 8192)"' in wj,
          "mr.web_json enforces the 8 KiB cap -> false, err")
    check("type != LUA_TTABLE" in wj and '"expected table or string"' in wj,
          "mr.web_json accepts a table or a string only")
    check("je_table(&e, L, 1)" in lm or "je_val(&e, L, 1);" in wj,
          "mr.web_json(table) serialises through the bounded JSON writer")
    check("e.cyclic" in wj and "e.overflow" in wj,
          "mr.web_json refuses cyclic/too-deep tables and overflow safely")
    wu = fn_body(lm, "static int l_web_url(lua_State *L)")
    check('const char *ip = wifi_ip_str();' in wu and "if (!ip || !ip[0])" in wu and
          "lua_pushnil(L);" in wu,
          "mr.web_url() returns nil when Wi-Fi is down (empty IP)")
    check('snprintf(url, sizeof(url), "http://%s/addon", ip);' in wu,
          "mr.web_url() returns http://<ip>/addon")
    check("deny_root" not in wh and "deny_root" not in wj and "deny_root" not in wu and
          "deny_app" not in wh and "deny_app" not in wj and "deny_app" not in wu,
          "mr.web_* need no Root (same level as mr.toast / mr.http_get)")


# --------------------------------------------------------------- C. I2S DAC
def test_i2s_pin_validation():
    print("[4] I2S pin validation (audio_i2s_config.h, pure header)")
    hdr = read(os.path.join(MAIN, "audio_i2s_config.h"))
    board = read(os.path.join(MAIN, "board.h"))
    pins = [int(m) for m in re.findall(r"#define\s+BOARD_\w+_GPIO\s+(\d+)", board)]
    check(len(pins) >= 20, "board.h exposes %d BOARD_*_GPIO pins" % len(pins))
    check("#include <stdbool.h>" in hdr and "esp_" not in hdr and "driver/" not in hdr,
          "audio_i2s_config.h has no ESP-IDF includes (pure, host-testable)")
    check("#define AUDIO_I2S_PIN_OFF (-1)" in hdr,
          "AUDIO_I2S_PIN_OFF is -1 (disabled default)")
    check("!(pin >= 22 && pin <= 25)" in hdr,
          "ESP32-S3 non-existent GPIO 22..25 rejected")

    zig = zig_path()
    check(zig is not None, "zig cc available for the I2S pin harness")
    if zig:
        board_checks = "\n".join(
            '    expect(audio_i2s_pin_reserved(%d), "BOARD_RESERVED_%d");' % (p, p)
            for p in sorted(set(pins)))
        src = r'''
#include <stdio.h>
#include "audio_i2s_config.h"
static int fails;
static void expect(int cond, const char *name)
{
    printf("%s %s\n", name, cond ? "OK" : "FAIL");
    if (!cond) fails++;
}
int main(void)
{
    char err[96];
    expect(audio_i2s_config_check(-1, -1, -1, err, sizeof(err)), "OFF_OK");
    expect(audio_i2s_config_check(11, 12, 13, err, sizeof(err)), "VALID_OK");
    expect(audio_i2s_config_check(11, 12, 14, err, sizeof(err)), "VALID_2_OK");
    expect(!audio_i2s_config_check(26, 27, 28, err, sizeof(err)), "FLASH_REJECT_26");
    expect(!audio_i2s_config_check(11, 12, 30, err, sizeof(err)), "FLASH_REJECT_30");
    expect(!audio_i2s_config_check(11, 12, 32, err, sizeof(err)), "FLASH_REJECT_32");
    expect(!audio_i2s_config_check(11, -1, 13, err, sizeof(err)), "MIXED_REJECT");
    expect(!audio_i2s_config_check(-1, -1, 13, err, sizeof(err)), "MIXED_REJECT2");
    expect(!audio_i2s_config_check(5, 12, 13, err, sizeof(err)), "LCD_REJECT");
    expect(!audio_i2s_config_check(11, 17, 13, err, sizeof(err)), "I2C_REJECT");
    expect(!audio_i2s_config_check(11, 12, 16, err, sizeof(err)), "SI4732_RST_REJECT");
    expect(!audio_i2s_config_check(11, 12, 21, err, sizeof(err)), "ENC_PUSH_REJECT");
    expect(!audio_i2s_config_check(11, 2, 13, err, sizeof(err)), "ENC_B_REJECT");
    expect(!audio_i2s_config_check(11, 12, 38, err, sizeof(err)), "LCD_BL_REJECT");
    expect(!audio_i2s_config_check(11, 12, 48, err, sizeof(err)), "LCD_D7_REJECT");
    expect(!audio_i2s_config_check(11, 12, 10, err, sizeof(err)), "AMP_EN_REJECT");
    expect(!audio_i2s_config_check(11, 12, 3, err, sizeof(err)), "MUTE_REJECT");
    expect(!audio_i2s_config_check(11, 12, 4, err, sizeof(err)), "VBAT_ADC_REJECT");
    expect(!audio_i2s_config_check(11, 12, 15, err, sizeof(err)), "RADIO_EN_REJECT");
    expect(!audio_i2s_config_check(11, 12, 19, err, sizeof(err)), "USB_REJECT");
    expect(!audio_i2s_config_check(11, 12, 33, err, sizeof(err)), "PSRAM_REJECT");
    expect(!audio_i2s_config_check(11, 12, 43, err, sizeof(err)), "UART0_REJECT");
    expect(!audio_i2s_config_check(11, 12, 0, err, sizeof(err)), "BOOT_REJECT");
    expect(!audio_i2s_config_check(11, 11, 13, err, sizeof(err)), "DUP_REJECT");
    expect(!audio_i2s_config_check(11, 12, 12, err, sizeof(err)), "DUP_REJECT2");
    expect(!audio_i2s_config_check(11, 12, 22, err, sizeof(err)), "NO_GPIO22_REJECT");
    expect(!audio_i2s_config_check(11, 12, 25, err, sizeof(err)), "NO_GPIO25_REJECT");
    expect(!audio_i2s_config_check(11, 12, 49, err, sizeof(err)), "OUT_OF_RANGE_REJECT");
    expect(!audio_i2s_config_check(11, 12, -2, err, sizeof(err)), "NEGATIVE_REJECT");
    expect(err[0] != 0, "ERR_MESSAGE_SET");
    expect(audio_i2s_pins_ready(11, 12, 13), "READY_VALID");
    expect(!audio_i2s_pins_ready(-1, -1, -1), "NOT_READY_DISABLED");
    expect(!audio_i2s_pin_reserved(11) && !audio_i2s_pin_reserved(12) &&
           !audio_i2s_pin_reserved(13) && !audio_i2s_pin_reserved(14) &&
           audio_i2s_pin_reserved(26) && audio_i2s_pin_reserved(30) &&
           audio_i2s_pin_reserved(32),
           "FREE_PINS_NOT_RESERVED");
__BOARD_CHECKS__
    printf("fails=%%d\n", fails);
    return fails ? 1 : 0;
}
'''.replace("__BOARD_CHECKS__", board_checks)
        with tempfile.TemporaryDirectory() as td:
            cpath = os.path.join(td, "i2s_pins.c")
            open(cpath, "w").write(src)
            exe = os.path.join(td, "i2s_pins")
            r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-w", "-I", MAIN,
                                cpath, "-o", exe], capture_output=True, text=True,
                               timeout=120)
            check(r.returncode == 0, "I2S pin harness compiles %s" % r.stderr[:200])
            if r.returncode == 0:
                o = subprocess.run([exe], capture_output=True, text=True, timeout=30)
                lines = o.stdout.splitlines()
                check(o.returncode == 0 and " FAIL" not in o.stdout,
                      "I2S pin harness: all validation checks pass")
                for tag, label in (
                        ("OFF_OK", "(-1,-1,-1) = disabled is a valid configuration"),
                        ("VALID_OK", "(11,12,13) free pins accepted"),
                        ("VALID_2_OK", "(11,12,14) free pins accepted"),
                        ("MIXED_REJECT", "partially -1 pin set rejected"),
                        ("MIXED_REJECT2", "single -1 pin rejected"),
                        ("LCD_REJECT", "LCD RST pin 5 rejected"),
                        ("I2C_REJECT", "I2C SCL pin 17 rejected"),
                        ("SI4732_RST_REJECT", "SI4732 reset pin 16 rejected"),
                        ("ENC_PUSH_REJECT", "encoder push pin 21 rejected"),
                        ("ENC_B_REJECT", "encoder B pin 2 rejected"),
                        ("LCD_BL_REJECT", "LCD backlight pin 38 rejected"),
                        ("LCD_D7_REJECT", "LCD data pin 48 rejected"),
                        ("AMP_EN_REJECT", "amp enable pin 10 rejected"),
                        ("MUTE_REJECT", "audio mute pin 3 rejected"),
                        ("VBAT_ADC_REJECT", "battery ADC pin 4 rejected"),
                        ("RADIO_EN_REJECT", "SI4732 LDO enable pin 15 rejected"),
                        ("USB_REJECT", "USB Serial/JTAG pin 19 rejected"),
                        ("PSRAM_REJECT", "octal PSRAM pin 33 rejected"),
                        ("UART0_REJECT", "UART0 pin 43 rejected"),
                        ("BOOT_REJECT", "boot strap pin 0 rejected"),
                        ("DUP_REJECT", "duplicate pins rejected"),
                        ("DUP_REJECT2", "duplicate pins rejected (dout == lrc)"),
                        ("NO_GPIO22_REJECT", "non-existent GPIO 22 rejected"),
                        ("NO_GPIO25_REJECT", "non-existent GPIO 25 rejected"),
                        ("OUT_OF_RANGE_REJECT", "GPIO 49 rejected"),
                        ("NEGATIVE_REJECT", "negative pin other than -1 rejected"),
                        ("ERR_MESSAGE_SET", "a short error reason is returned"),
                        ("READY_VALID", "pins_ready(11,12,13) = true"),
                        ("NOT_READY_DISABLED", "pins_ready(-1,-1,-1) = false"),
                        ("FREE_PINS_NOT_RESERVED", "pins 11..14 free; flash 26..32 reserved"),
                        ("FLASH_REJECT_26", "internal flash pin 26 rejected (2.2.13)"),
                        ("FLASH_REJECT_30", "internal flash pin 30 rejected (2.2.13)"),
                        ("FLASH_REJECT_32", "internal flash pin 32 rejected (2.2.13)")):
                    check(tag + " OK" in lines, label)
                # every BOARD_*_GPIO from board.h must be reserved
                missing = [p for p in sorted(set(pins)) if ("BOARD_RESERVED_%d OK" % p) not in lines]
                check(not missing, "every board.h BOARD_*_GPIO pin is reserved %s" % (missing or ""))


def test_i2s_default_off_and_state_api():
    print("[5] optional I2S DAC: default OFF guard, audio_state(), TX buffer")
    ac = read(os.path.join(MAIN, "audio_stream.c"))
    ah = read(os.path.join(MAIN, "audio_stream.h"))
    lm = read(os.path.join(MAIN, "lua_mr.c"))
    mc = read(os.path.join(MAIN, "main.c"))

    # default OFF: pins initialised to -1, no I2S init at boot
    check("static int  s_cfg_bclk = AUDIO_I2S_PIN_OFF;" in ac and
          "static int  s_cfg_lrc  = AUDIO_I2S_PIN_OFF;" in ac and
          "static int  s_cfg_dout = AUDIO_I2S_PIN_OFF;" in ac,
          "audio_stream.c: stored pin config starts at -1 (AUDIO_I2S_PIN_OFF)")
    check("static volatile audio_stream_state_t s_state = AUDIO_STREAM_OFF;" in ac,
          "audio_stream.c: state starts at AUDIO_STREAM_OFF")
    check("audio_stream_" not in mc,
          "main.c never calls the audio engine at boot (no I2S init on stock device)")
    callers = []
    for fn in os.listdir(MAIN):
        if fn.endswith(".c") and fn != "audio_stream.c":
            if "audio_stream_setup(" in read(os.path.join(MAIN, fn)):
                callers.append(fn)
    check(callers == ["lua_mr.c"],
          "audio_stream_setup() is only reachable from lua_mr.c (mr.i2s_setup / audio_play), got %s" % callers)
    check(ac.count("i2s_new_channel(") == 1 and ac.count("xTaskCreatePinnedToCore(") == 1 and
          ac.count("i2s_channel_init_std_mode(") == 1,
          "I2S channel + stream task are created in exactly one place each (lazy open)")
    # audio_stream_play must bail out before touching I2S when pins are -1
    pb = fn_body(ac, "esp_err_t audio_stream_play(const char *url)")
    i_ready = pb.find("audio_i2s_pins_ready(s_cfg_bclk, s_cfg_lrc, s_cfg_dout)")
    i_setup = pb.find("audio_stream_setup(s_cfg_bclk")
    check(0 <= i_ready < i_setup,
          "audio_stream_play checks stored pins (not -1) before opening I2S")
    check('"I2S DAC not configured (pins -1)"' in pb and "return ESP_ERR_INVALID_STATE;" in pb,
          "unconfigured play returns ESP_ERR_INVALID_STATE without touching the peripheral")
    check("storage_load_i2s_pins(&b, &l, &d)" in ac,
          "config is loaded lazily from NVS (i2sbclk/i2slrc/i2sdout)")
    rel = fn_body(ac, "void audio_stream_release(void)")
    check("i2s_channel_disable(s_tx);" in rel and "i2s_del_channel(s_tx);" in rel and
          "s_tx = NULL;" in rel and "set_state(AUDIO_STREAM_OFF, NULL);" in rel,
          "add-on exit (audio_stream_release) closes I2S and returns to \"off\"")
    done = fn_body(read(os.path.join(MAIN, "addons.c")), "static void app_task(void *arg)")
    check("audio_stream_release();" in done,
          "app_task releases audio on exit/error")

    # enum + names
    for name in ("AUDIO_STREAM_OFF", "AUDIO_STREAM_IDLE", "AUDIO_STREAM_CONNECTING",
                 "AUDIO_STREAM_PLAYING", "AUDIO_STREAM_ERROR"):
        check(name in ah and name in ac, "audio_stream.h/.c: state %s" % name)
    sn = fn_body(ac, "const char *audio_stream_state_name(void)")
    for s in ('"off"', '"idle"', '"connecting"', '"playing"', '"error"'):
        check(s in sn, "audio_stream_state_name() returns %s" % s)
    check('"connecting"' in ac and "AUDIO_STREAM_CONNECTING" in fn_body(ac, "esp_err_t audio_stream_play(const char *url)"),
          "play sets state connecting before the stream task runs")
    check("set_state(AUDIO_STREAM_PLAYING, NULL);" in ac,
          "stream task sets playing after HTTP open + headers")
    check('set_state(AUDIO_STREAM_ERROR, fail);' in ac,
          "stream task records error + reason on failure")

    # Lua API
    check('{"audio_stop", l_audio_stop}, {"audio_vol", l_audio_volume},' in lm and
          '{"audio_volume", l_audio_volume},' in lm,
          "lua_mr.c registers mr.audio_vol + legacy alias mr.audio_volume")
    check('{"audio_active", l_audio_active}, {"audio_state", l_audio_state},' in lm,
          "lua_mr.c registers mr.audio_state")
    ap = fn_body(lm, "static int l_audio_play(lua_State *L)")
    check("esp_err_t e = audio_stream_play(u);" in ap and "lua_pushboolean(L, true);" in ap and
          "lua_pushstring(L, audio_stream_last_error());" in ap and "return 2;" in ap,
          "mr.audio_play(url) -> true, or false, err")
    st = fn_body(lm, "static int l_audio_state(lua_State *L)")
    check("audio_stream_state_name()" in st and "audio_stream_last_error()" in st and
          "lua_pushnil(L);" in st and "return 2;" in st,
          "mr.audio_state() -> state[, err] (nil when no error)")

    # TX buffer 2048
    m = re.search(r"esp_http_client_config_t cfg = \{(.*?)\};", ac, re.S)
    body = m.group(1) if m else ""
    tx = re.search(r"\.buffer_size_tx\s*=\s*(\d+)", body)
    check(tx is not None and int(tx.group(1)) >= 2048,
          "audio_stream.c stream client buffer_size_tx = %s (>= 2048)" % (tx.group(1) if tx else "missing"))
    check(".crt_bundle_attach = esp_crt_bundle_attach" in body,
          "stream client keeps TLS cert bundle (https streams)")
    check("minimp3.h" in ac and "mp3dec_decode_frame" in ac and "driver/i2s_std.h" in ac,
          "stream task = esp_http_client + minimp3 + driver/i2s_std")


def test_settings_api_and_storage():
    print("[6] /api/settings + NVS i2s pin storage")
    wc = read(os.path.join(MAIN, "web.c"))
    sc = read(os.path.join(STORAGE, "storage.c"))
    sh = read(os.path.join(STORAGE, "include", "storage.h"))

    check('.uri = "/api/settings",\n        .method = HTTP_GET,' in wc and
          '.uri = "/api/settings",\n        .method = HTTP_POST,' in wc,
          "web.c registers GET + POST /api/settings")
    check("httpd_register_uri_handler(s_http, &settings_api_get);" in wc and
          "httpd_register_uri_handler(s_http, &settings_api_post);" in wc,
          "/api/settings handlers registered")
    get = fn_body(wc, "static esp_err_t http_settings_api_get(httpd_req_t *req)")
    post = fn_body(wc, "static esp_err_t http_settings_api_post(httpd_req_t *req)")
    check("web_authorized(req)" in get and "web_require_auth(req)" in get and
          "web_authorized(req)" in post and "web_require_auth(req)" in post,
          "/api/settings inherits Basic Auth")
    check("audio_stream_config_get(&b, &l, &d)" in get and
          r'\"i2s_bclk\":%d' in get and r'\"i2s_lrc\":%d' in get and
          r'\"i2s_dout\":%d' in get and r'\"audio_state\"' in get,
          "GET /api/settings reports i2s_bclk/lrc/dout + audio_state")
    check(r'\"i2s_verified\":false' in get and r'\"i2s_verified\":false' in post,
          "settings JSON marks the I2S DAC unverified on hardware")
    check('form_get(body, "i2s_bclk", vb, sizeof(vb));' in post and
          'form_get(body, "i2s_lrc", vl, sizeof(vl));' in post and
          'form_get(body, "i2s_dout", vd, sizeof(vd));' in post,
          "POST /api/settings reads i2s_bclk / i2s_lrc / i2s_dout form fields")
    check("audio_stream_configure((int)b, (int)l, (int)d, why, sizeof(why))" in post and
          'httpd_resp_set_status(req, "400 Bad Request");' in post,
          "POST /api/settings validates via audio_stream_configure -> 400 on bad pins")
    check("if (req->content_len <= 0 || req->content_len > 127)" in post,
          "POST /api/settings bounds the request body (<=127 B)")

    # NVS functions
    check("esp_err_t storage_load_i2s_pins(int *bclk, int *lrc, int *dout);" in sh and
          "esp_err_t storage_save_i2s_pins(int bclk, int lrc, int dout);" in sh,
          "storage.h declares storage_load_i2s_pins / storage_save_i2s_pins")
    check('#define KEY_I2S_BCLK "i2sbclk"' in sc and '#define KEY_I2S_LRC  "i2slrc"' in sc and
          '#define KEY_I2S_DOUT "i2sdout"' in sc,
          "storage.c keeps pins in NVS keys i2sbclk / i2slrc / i2sdout")
    load = fn_body(sc, "esp_err_t storage_load_i2s_pins(int *bclk, int *lrc, int *dout)")
    check(load.count("*bclk = -1;") >= 1 and "*lrc = -1;" in load and "*dout = -1;" in load,
          "storage_load_i2s_pins defaults to -1 (disabled) when NVS has no entry")
    check("if (e1 != ESP_OK || e2 != ESP_OK || e3 != ESP_OK) {\n        return ESP_ERR_NOT_FOUND;" in load,
          "missing/incomplete NVS keys -> ESP_ERR_NOT_FOUND (keeps -1)")
    save = fn_body(sc, "esp_err_t storage_save_i2s_pins(int bclk, int lrc, int dout)")
    check("nvs_set_i32(handle, KEY_I2S_BCLK, (int32_t)bclk)" in save and
          "nvs_set_i32(handle, KEY_I2S_LRC, (int32_t)lrc)" in save and
          "nvs_set_i32(handle, KEY_I2S_DOUT, (int32_t)dout)" in save and
          "nvs_commit(handle)" in save,
          "storage_save_i2s_pins writes all three i32 keys and commits")
    cfg = fn_body(read(os.path.join(MAIN, "audio_stream.c")),
                  "bool audio_stream_configure(int bclk, int lrc, int dout, char *err, size_t n)")
    check("audio_i2s_config_check(bclk, lrc, dout, err, n)" in cfg and
          "storage_save_i2s_pins(bclk, lrc, dout)" in cfg and
          "if (s_tx) {\n        /* pins changed while the channel was open" in cfg,
          "audio_stream_configure validates, saves to NVS, and drops an open I2S channel")


# --------------------------------------------------------------- D. sample
def test_fox_websdr_sample():
    print("[7] fox_websdr.lua sample (lua_host syntax + stub runtime + content)")
    p = os.path.join(DOCS, "fox_websdr.lua")
    check(os.path.exists(p), "v2/docs/fox_websdr.lua exists")
    if not os.path.exists(p):
        return
    src = read(p)
    head = "\n".join(src.splitlines()[:6])
    check("-- @wifi" in head and "-- @hold" in head and "-- @name" in head,
          "header declares -- @name, -- @wifi and -- @hold")
    check("mr.web_html(" in src and "mr.web_url()" in src and "mr.exit()" in src,
          "uses mr.web_html / mr.web_url and exits manually with mr.exit()")
    check("mr.web_json(" in src and "/addon/data" in src and "WebSDR Closed" in src,
          "2.2.12 update: mr.web_json + /addon/data check + 'WebSDR Closed' overlay")
    check("holds = holds + 1" in src and 'ev == "long"' in src and
          '"HOLD #"' in src,
          "2.2.12 update: long press shows the HOLD counter (-- @hold proof, no exit)")
    check('"REFRESH"' in src and '"EXIT"' in src and "sel == 1" in src,
          "2.2.12 update: knob picks [REFRESH]/[EXIT], click on EXIT calls mr.exit()")
    check("/api/status" in src and "/api/cmd" in src,
          "page uses the existing /api/status and /api/cmd endpoints")
    check("Listen on KiwiSDR" in src and "?f=" in src,
          "has a 'Listen on KiwiSDR' button tuned via ?f=<kHz><mode>")
    check("requestAnimationFrame(frame)" in src and "drawImage(cv,0,0,W,H,-1,0,W,H)" in src,
          "canvas waterfall scrolls every frame via requestAnimationFrame (60 fps)")
    check("<canvas id=\"wf\"" in src and "getContext('2d')" in src,
          "60 fps waterfall drawn on a 2D canvas")
    check("rssi" in src.lower() and "snr" in src.lower() and "$('rssi')" in src and "$('snr')" in src,
          "live RSSI / SNR readouts")
    check("setMode(" in src and "band=" in src and "freq=" in src,
          "frequency / band / mode controls call /api/cmd")
    check("__KIWI_DEFAULT__" in src and "KIWI_HOST" in src and "build_html" in src,
          "KiwiSDR host is a single constant injected into the page")
    check(len(src.encode()) < 64 * 1024,
          "script (and its embedded page) fits the 64 KiB mr.web_html cap (%d B)" % len(src.encode()))

    lh = LUA_HOST if os.path.exists(LUA_HOST) else None
    check(lh is not None, "lua_host available (%s)" % LUA_HOST)
    if lh:
        r = subprocess.run([lh, "-e",
                            "local f,e=loadfile('%s'); print(f and 'LUA SYNTAX OK' or e)" % p],
                           capture_output=True, text=True, timeout=30)
        check(r.returncode == 0 and "LUA SYNTAX OK" in r.stdout,
              "fox_websdr.lua compiles under lua_host (Lua 5.4.7): %s" % (r.stdout.strip() or r.stderr[:120]))
        # stub mr: run main() for 2 frames, long -> HOLD #1, right -> EXIT, click -> mr.exit()
        harness = r'''
mr = {}
local n_sleep, n_text, n_rect, n_json, html = 0, 0, 0, 0, nil
local now_ms = 0
local ev_i = 0
local events = { "long", false, "right", false, "click" }
local texts = {}
mr.rgb = function(r,g,b) return r*65536+g*256+b end
mr.clear = function(c) end
mr.rect = function(x,y,w,h,c,r) n_rect = n_rect + 1 end
mr.text = function(x,y,s,c,sz) n_text = n_text + 1; texts[#texts+1] = tostring(s) end
mr.line = function(x,y,x2,y2,c) end
mr.text_w = function(s,sz) return #tostring(s)*(sz<=8 and 4 or 8) end
mr.flush = function() return true end
mr.toast = function(m) end
mr.millis = function() return now_ms end
mr.sleep = function(ms) n_sleep = n_sleep + 1; now_ms = now_ms + ms end
mr.get_freq = function() return 9750000 end
mr.get_mode = function() return 1, "AM" end
mr.get_band_name = function() return "SW" end
mr.get_rssi = function() return 42 end
mr.get_snr = function() return 18 end
mr.web_html = function(h) html = h; return true end
mr.web_json = function(t) n_json = n_json + 1; return true end
mr.web_url = function() return "http://192.168.4.1/addon" end
mr.poll_input = function()
  ev_i = ev_i + 1
  if events[ev_i] then return events[ev_i], 0 end
  return nil
end
mr.exit = function() error("E_EXIT") end
dofile("__FILE__")
local ok, err = pcall(main)
assert(not ok and tostring(err):find("E_EXIT"), "EXIT button must call mr.exit()")
assert(n_sleep == 2, "two frames before exit, got " .. tostring(n_sleep))
assert(n_json >= 1, "mr.web_json registered")
local hold_seen = false
for _, t in ipairs(texts) do if t:find("HOLD #1", 1, true) then hold_seen = true end end
assert(hold_seen, "long press shows HOLD #1 without exiting")
assert(html and #html < 65536 and #html > 4000, "html size")
assert(html:find("__KIWI_DEFAULT__", 1, true) == nil, "placeholder replaced")
assert(html:find("http://gnss.proxy.kiwisdr.com:8073", 1, true), "KiwiSDR host injected")
assert(html:find("/api/status", 1, true) and html:find("/api/cmd", 1, true), "endpoints in page")
assert(html:find("/addon/data", 1, true) and html:find("WebSDR Closed", 1, true), "closed overlay")
assert(html:find("Listen on KiwiSDR", 1, true), "KiwiSDR button label")
assert(html:find("requestAnimationFrame", 1, true) and html:find("?f=", 1, true), "waterfall + ?f=")
print("STUB OK sleeps=" .. n_sleep .. " texts=" .. n_text .. " rects=" .. n_rect .. " bytes=" .. #html .. " json=" .. n_json)
'''.replace("__FILE__", p)
        with tempfile.TemporaryDirectory() as td:
            hp = os.path.join(td, "stub_websdr.lua")
            open(hp, "w").write(harness)
            r = subprocess.run([lh, hp], capture_output=True, text=True, timeout=30)
            check(r.returncode == 0 and "STUB OK" in r.stdout,
                  "stub mr run: HOLD #1 on long, [EXIT]+click -> mr.exit(), page %s" %
                  (r.stdout.strip() or r.stderr[:200]))
            m = re.search(r"bytes=(\d+)", r.stdout)
            check(m is not None and int(m.group(1)) < 65536,
                  "page size %s B fits 64 KiB cap" % (m.group(1) if m else "?"))

    # embedded JS syntax (node, optional)
    node = shutil.which("node") or "/workspace/tools/node/bin/node"
    if os.path.exists(node):
        js = src[src.index("<script>") + 8:src.index("</script>")]
        js = js.replace("__KIWI_DEFAULT__", "http://example:8073")
        # Lua long string: JS has no escapes that need unescaping here
        with tempfile.TemporaryDirectory() as td:
            jp = os.path.join(td, "page.js")
            open(jp, "w").write(js)
            r = subprocess.run([node, "--check", jp], capture_output=True, text=True, timeout=30)
            check(r.returncode == 0, "embedded page JavaScript passes node --check: %s" % r.stderr[:200])


# ------------------------------------------- D2. I2C serialization hotfix
SI4732_HARNESS_STUBS = {
    "esp_err.h": r'''
#pragma once
#include <stdint.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_INVALID_SIZE 0x104
#define ESP_ERR_NOT_FOUND 0x105
#define ESP_ERR_NOT_SUPPORTED 0x106
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_RESPONSE 0x108
''',
    "esp_check.h": r'''
#pragma once
#include "esp_err.h"
#define ESP_RETURN_ON_FALSE(a, err, tag, fmt, ...) do { if (!(a)) { return (err); } } while (0)
#define ESP_RETURN_ON_ERROR(x, tag, fmt, ...) do { esp_err_t _e = (x); if (_e != ESP_OK) { return _e; } } while (0)
''',
    "esp_log.h": r'''
#pragma once
#define ESP_LOGI(tag, fmt, ...) ((void)0)
#define ESP_LOGW(tag, fmt, ...) ((void)0)
#define ESP_LOGE(tag, fmt, ...) ((void)0)
#define ESP_LOGD(tag, fmt, ...) ((void)0)
''',
    "freertos/FreeRTOS.h": r'''
#pragma once
#include <stdint.h>
#define pdMS_TO_TICKS(x) ((uint32_t)(x))
#define portMAX_DELAY 0xFFFFFFFFu
''',
    "freertos/task.h": r'''
#pragma once
#include <stdint.h>
void vTaskDelay(uint32_t ticks);
''',
    "freertos/semphr.h": r'''
#pragma once
#include <stdint.h>
typedef void *SemaphoreHandle_t;
SemaphoreHandle_t xSemaphoreCreateRecursiveMutex(void);
int xSemaphoreTakeRecursive(SemaphoreHandle_t s, uint32_t ticks);
int xSemaphoreGiveRecursive(SemaphoreHandle_t s);
''',
    "driver/gpio.h": r'''
#pragma once
#include <stdint.h>
typedef int gpio_num_t;
typedef struct {
    uint64_t pin_bit_mask;
    int mode;
    int pull_up_en;
    int pull_down_en;
    int intr_type;
} gpio_config_t;
#define GPIO_MODE_OUTPUT 2
#define GPIO_PULLUP_DISABLE 0
#define GPIO_PULLDOWN_DISABLE 0
#define GPIO_INTR_DISABLE 0
int gpio_config(const gpio_config_t *c);
int gpio_set_level(gpio_num_t g, uint32_t level);
''',
    "driver/i2c_master.h": r'''
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_err.h"
typedef struct i2c_dev_s *i2c_master_dev_handle_t;
typedef struct i2c_bus_s *i2c_master_bus_handle_t;
#define I2C_ADDR_BIT_LEN_7 0
typedef struct {
    int dev_addr_length;
    uint16_t device_address;
    uint32_t scl_speed_hz;
} i2c_device_config_t;
esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus, uint16_t addr, int timeout_ms);
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus,
                                    const i2c_device_config_t *cfg,
                                    i2c_master_dev_handle_t *ret);
esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t dev);
esp_err_t i2c_master_bus_reset(i2c_master_bus_handle_t bus);
esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev, const uint8_t *buf,
                              size_t len, int timeout_ms);
esp_err_t i2c_master_receive(i2c_master_dev_handle_t dev, uint8_t *buf,
                             size_t len, int timeout_ms);
''',
}

SI4732_HARNESS = r'''
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <sched.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "si4732.h"
#include "si4732_cmd.h"

const char *esp_err_to_name(esp_err_t e) { (void)e; return "err"; }
void vTaskDelay(uint32_t ticks) { (void)ticks; }
int gpio_config(const gpio_config_t *c) { (void)c; return 0; }
int gpio_set_level(gpio_num_t g, uint32_t l) { (void)g; (void)l; return 0; }

static int g_takes, g_gives;
#ifdef STUB_NO_LOCK
/* Old behaviour: no serialization at all (the bug). */
SemaphoreHandle_t xSemaphoreCreateRecursiveMutex(void) { static int x; return &x; }
int xSemaphoreTakeRecursive(SemaphoreHandle_t s, uint32_t t) { (void)s; (void)t; g_takes++; return 1; }
int xSemaphoreGiveRecursive(SemaphoreHandle_t s) { (void)s; g_gives++; return 1; }
#else
static pthread_mutex_t g_mtx;
static int g_mtx_ready;
SemaphoreHandle_t xSemaphoreCreateRecursiveMutex(void)
{
    if (!g_mtx_ready) {
        pthread_mutexattr_t a;
        pthread_mutexattr_init(&a);
        pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
        pthread_mutex_init(&g_mtx, &a);
        pthread_mutexattr_destroy(&a);
        g_mtx_ready = 1;
    }
    return &g_mtx;
}
int xSemaphoreTakeRecursive(SemaphoreHandle_t s, uint32_t t)
{
    (void)s; (void)t;
    if (!g_mtx_ready) xSemaphoreCreateRecursiveMutex();
    pthread_mutex_lock(&g_mtx);
    g_takes++;
    return 1;
}
int xSemaphoreGiveRecursive(SemaphoreHandle_t s)
{
    (void)s;
    pthread_mutex_unlock(&g_mtx);
    g_gives++;
    return 1;
}
#endif

/* Fake SI4732: a command that carries a response must be drained before the
   next command is written (AN332 CTS/RESP protocol). Any write while a
   response is pending, or a response read with nothing pending, is a
   protocol violation - exactly what the unlocked driver produced. */
static int g_pending_resp;
static volatile int g_violations;
static int g_tune_ok, g_rsq_ok, g_tune_fail, g_rsq_fail;
struct i2c_dev_s { int addr; };
struct i2c_bus_s { int dummy; };
static struct i2c_dev_s g_dev = { 0 };
static struct i2c_bus_s g_bus = { 0 };

static int cmd_has_response(uint8_t c)
{
    switch (c) {
    case 0x10: case 0x13: case 0x14: case 0x22: case 0x23: case 0x24:
    case 0x27: case 0x42: case 0x43: case 0x47:
        return 1;
    default:
        return 0;
    }
}

esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus, uint16_t addr, int t)
{ (void)bus; (void)addr; (void)t; return ESP_OK; }
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus,
                                    const i2c_device_config_t *cfg,
                                    i2c_master_dev_handle_t *ret)
{ (void)bus; g_dev.addr = cfg->device_address; *ret = &g_dev; return ESP_OK; }
esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t dev) { (void)dev; return ESP_OK; }
esp_err_t i2c_master_bus_reset(i2c_master_bus_handle_t bus) { (void)bus; return ESP_OK; }

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev, const uint8_t *buf,
                              size_t len, int timeout_ms)
{
    (void)dev; (void)timeout_ms;
    sched_yield();
    if (len == 0) return ESP_OK;
    if (g_pending_resp) {
        g_violations++;            /* previous command's response was stolen */
        g_pending_resp = 0;
    }
    g_pending_resp = cmd_has_response(buf[0]);
    return ESP_OK;
}

esp_err_t i2c_master_receive(i2c_master_dev_handle_t dev, uint8_t *buf,
                             size_t len, int timeout_ms)
{
    (void)dev; (void)timeout_ms;
    sched_yield();
    if (len == 1) {
        buf[0] = 0x80;             /* CTS=1 status poll */
        return ESP_OK;
    }
    if (!g_pending_resp) {
        g_violations++;            /* response read with no command pending */
    }
    g_pending_resp = 0;
    memset(buf, 0, len);
    buf[0] = 0x80;                 /* STATUS CTS */
    if (len > 5) {
        buf[1] = 0x01;             /* raw[1] VALID */
        buf[4] = 42;               /* raw[3] RSSI */
        buf[5] = 17;               /* raw[4] SNR */
    }
    return ESP_OK;
}

static si4732_t dev;
static si4732_config_t cfg = SI4732_CONFIG_DEFAULT();

static void *rsq_thread(void *arg)
{
    (void)arg;
    for (int i = 0; i < 400; ++i) {
        si4732_rsq_t r;
        if (si4732_am_rsq(&dev, &r) == ESP_OK && r.rssi == 42 && r.snr == 17) g_rsq_ok++;
        else g_rsq_fail++;
    }
    return NULL;
}

static void *tune_thread(void *arg)
{
    (void)arg;
    for (int i = 0; i < 400; ++i) {
        if (si4732_am_tune(&dev, 7200000u + (uint32_t)i * 1000u, SI4732_SSB_OFF) == ESP_OK) g_tune_ok++;
        else g_tune_fail++;
    }
    return NULL;
}

static int fails;
static void expect(int cond, const char *name)
{
    printf("%s %s\n", name, cond ? "OK" : "FAIL");
    if (!cond) fails++;
}

int main(void)
{
    expect(si4732_init(&dev, &g_bus, &cfg) == ESP_OK, "INIT");
    si4732_rsq_t r;
    expect(si4732_am_tune(&dev, 7200000u, SI4732_SSB_OFF) == ESP_OK, "TUNE_SEQ");
    expect(si4732_am_rsq(&dev, &r) == ESP_OK && r.rssi == 42 && r.snr == 17, "RSQ_SEQ");
    expect(si4732_set_mute(&dev, true) == ESP_OK, "MUTE_SEQ");
    expect(si4732_get_property(&dev, 0x4001, NULL) == ESP_ERR_INVALID_ARG, "NULL_OUT");
    uint16_t v = 0;
    expect(si4732_get_property(&dev, 0x4001, &v) == ESP_OK, "GETPROP_SEQ");
    expect(si4732_bus_reset(&dev) == ESP_OK, "BUSRESET_SEQ");
    expect(si4732_am_tune(&dev, 7100000u, SI4732_SSB_OFF) == ESP_OK, "TUNE_AFTER_RESET");
    expect(g_violations == 0, "SEQ_NO_VIOLATION");

    /* main loop (tune/band via web /api/cmd) vs Lua add-on task (mr.get_rssi) */
    pthread_t a, b;
    pthread_create(&a, NULL, rsq_thread, NULL);
    pthread_create(&b, NULL, tune_thread, NULL);
    pthread_join(a, NULL);
    pthread_join(b, NULL);
#ifdef STUB_NO_LOCK
    expect(g_violations > 0, "UNLOCKED_RACES");
#else
    expect(g_violations == 0, "LOCKED_NO_VIOLATION");
    expect(g_rsq_ok == 400 && g_tune_ok == 400, "LOCKED_ALL_OK");
    expect(g_takes == g_gives && g_takes > 0, "LOCK_BALANCED");
#endif
    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


def test_si4732_bus_serialization():
    print("[9] SI4732 I2C serialization across tasks (recursive bus mutex)")
    sc = read(os.path.join(V2, "components", "si4732", "si4732.c"))
    sp = read(os.path.join(V2, "components", "si4732", "si4732_patch.c"))
    sh = read(os.path.join(V2, "components", "si4732", "include", "si4732.h"))
    sph = read(os.path.join(V2, "components", "si4732", "si4732_priv.h"))

    check("static SemaphoreHandle_t s_bus_lock;" in sc and
          "s_bus_lock = xSemaphoreCreateRecursiveMutex();" in sc and
          "xSemaphoreTakeRecursive(s_bus_lock, portMAX_DELAY)" in sc and
          "xSemaphoreGiveRecursive(s_bus_lock)" in sc,
          "si4732.c: one recursive mutex serializes every bus transaction")
    check("void si4732_bus_lock(void)" in sc and "void si4732_bus_unlock(void)" in sc and
          "void si4732_bus_lock(void);" in sph,
          "si4732_priv.h exposes the internal bus lock to si4732_patch.c")
    check("void si4732_lock(si4732_t *dev);" in sh and "void si4732_unlock(si4732_t *dev);" in sh,
          "si4732.h exposes the recursive lock to callers")

    for sig, label in (
            ("esp_err_t si4732_command(si4732_t *dev, uint8_t cmd, const uint8_t *args, size_t args_len)",
             "si4732_command: wait_cts + write + wait_cts inside one lock"),
            ("esp_err_t si4732_read_response(si4732_t *dev, uint8_t *payload, size_t payload_len)",
             "si4732_read_response: receive inside the lock"),
            ("esp_err_t si4732_command_read(si4732_t *dev, uint8_t cmd,",
             "si4732_command_read: command+response pair is atomic"),
            ("esp_err_t si4732_get_int_status(si4732_t *dev, si4732_int_status_t *out)",
             "si4732_get_int_status: locked"),
            ("esp_err_t si4732_tune_status(si4732_t *dev, bool intack, bool cancel,",
             "si4732_tune_status: command + 8-byte receive locked"),
            ("esp_err_t si4732_fm_tune(si4732_t *dev, uint32_t freq_hz)",
             "si4732_fm_tune: command + dev->func update locked"),
            ("esp_err_t si4732_am_tune(si4732_t *dev, uint32_t freq_hz, si4732_sideband_t sb)",
             "si4732_am_tune: command + dev->func update locked"),
            ("esp_err_t si4732_bus_reset(si4732_t *dev)",
             "si4732_bus_reset: remove/reset/re-add locked (no bit-bang mid-transfer)")):
        i = sc.find(sig)
        j = sc.find("\n}\n", i) if i >= 0 else -1
        body = sc[i:j] if i >= 0 and j > 0 else ""
        check("si4732_bus_lock();" in body and "si4732_bus_unlock();" in body, label)
    for sig, label in (
            ("esp_err_t si4732_load_ssb_patch(si4732_t *dev, const uint8_t *data, size_t size)",
             "patch upload loop locked as one unit"),
            ("esp_err_t si4732_ssb_prepare(si4732_t *dev, si4732_ssb_bandwidth_t bw)",
             "SSB prepare sequence locked as one unit")):
        i = sp.find(sig)
        j = sp.find("\n}\n", i) if i >= 0 else -1
        body = sp[i:j] if i >= 0 and j > 0 else ""
        check("si4732_bus_lock();" in body and "si4732_bus_unlock();" in body, label)
    check("si4732_bus_lock();" in sp and sp.count("si4732_bus_lock();") == 4 and
          sp.count("si4732_bus_unlock();") >= 4,
          "si4732_patch.c: all 4 locked sequences have unlock on every return path")
    check(sc.count("si4732_bus_lock();") >= 14 and
          sc.count("si4732_bus_unlock();") >= 14,
          "si4732.c: lock/unlock pairs present (%d take / %d give sites)" %
          (sc.count("si4732_bus_lock();"), sc.count("si4732_bus_unlock();")))

    # Concurrency proof on the real driver + fake SI4732
    rc = read(os.path.join(MAIN, "radio.c"))
    addons_c = read(os.path.join(MAIN, "addons.c"))
    main_c = read(os.path.join(MAIN, "main.c"))
    check("web_poll();" in main_c and "rsq_poll(now);" in main_c,
          "main loop runs web_poll() (queued /api/cmd) alongside the addon task")
    check("web_cmd_push(&c)" in read(os.path.join(MAIN, "web.c")) and
          "web_poll" in read(os.path.join(MAIN, "webcmd.c")),
          "web.c only queues /api/cmd; webcmd.c executes it from the main loop")
    check("si4732_" not in fn_body(read(os.path.join(MAIN, "web.c")),
                                  "esp_err_t http_status_handler(httpd_req_t *req)"),
          "/api/status handler never touches I2C (reads cached s_ui only)")
    check("s_ui.have_rsq ? s_ui.rsq.rssi : 0" in read(os.path.join(MAIN, "web.c")),
          "/api/status reports the cached s_ui RSQ values")

    zig = zig_path()
    check(zig is not None, "zig cc available for the SI4732 concurrency harness")
    if not zig:
        return
    si = os.path.join(V2, "components", "si4732")
    results = {}
    for mode in ("lock", "nolock"):
        with tempfile.TemporaryDirectory() as td:
            for name, body in SI4732_HARNESS_STUBS.items():
                pp = os.path.join(td, name)
                os.makedirs(os.path.dirname(pp), exist_ok=True)
                open(pp, "w").write(body)
            hp = os.path.join(td, "harness.c")
            open(hp, "w").write(SI4732_HARNESS)
            exe = os.path.join(td, "si4732_host")
            cmd = [zig, "cc", "-D_GNU_SOURCE", "-std=c11", "-O1", "-w", "-pthread",
                   "-I", td, "-I", os.path.join(si, "include"), "-I", si]
            if mode == "nolock":
                cmd.append("-DSTUB_NO_LOCK")
            cmd += [os.path.join(si, "si4732.c"), hp, "-o", exe]
            r = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
            check(r.returncode == 0, "SI4732 %s harness compiles %s" % (mode, r.stderr[:200]))
            if r.returncode != 0:
                continue
            o = subprocess.run([exe], capture_output=True, text=True, timeout=60)
            results[mode] = o
            lines = o.stdout.splitlines()
            if mode == "lock":
                for tag, label in (
                        ("INIT", "si4732_init creates the recursive lock and probes"),
                        ("TUNE_SEQ", "single-thread AM tune ok"),
                        ("RSQ_SEQ", "single-thread AM RSQ read ok (rssi 42 / snr 17)"),
                        ("MUTE_SEQ", "SET_PROPERTY (mute) ok"),
                        ("NULL_OUT", "si4732_get_property(NULL) -> ESP_ERR_INVALID_ARG"),
                        ("GETPROP_SEQ", "GET_PROPERTY command+response pair ok"),
                        ("BUSRESET_SEQ", "si4732_bus_reset ok"),
                        ("TUNE_AFTER_RESET", "tune works after bus reset (device re-added)"),
                        ("SEQ_NO_VIOLATION", "no protocol violation in the sequential run"),
                        ("LOCKED_NO_VIOLATION", "two threads (tune + RSQ) -> ZERO protocol violations"),
                        ("LOCKED_ALL_OK", "every tune and RSQ call returned the right data"),
                        ("LOCK_BALANCED", "recursive lock takes == gives (no leak)")):
                    check(tag + " OK" in lines, "locked: " + label)
            else:
                # sanity that the harness would have caught the old unlocked bug
                check("UNLOCKED_RACES OK" in lines and "LOCKED_NO_VIOLATION" not in lines,
                      "control (mutex stubbed out): the same two threads corrupt the protocol -> "
                      "the harness proves the bug and the fix")


MUTE_HARNESS_HEAD = r'''
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_INVALID_STATE 1
#define ESP_ERR_TIMEOUT 2
static bool s_radio_ok = true;
static bool s_squelch_muted = false;
typedef struct { int dummy; } si4732_t;
static si4732_t s_radio;
#define SI4732_PROP_RX_HARD_MUTE 0x4001
static int g_prop_fail, g_prop_val, g_set_fail, g_set_calls, g_last_set = -1;
static esp_err_t si4732_get_property(si4732_t *d, uint16_t p, uint16_t *v)
{ (void)d; (void)p; if (g_prop_fail) return ESP_ERR_TIMEOUT; *v = (uint16_t)g_prop_val; return ESP_OK; }
static esp_err_t si4732_set_mute(si4732_t *d, bool m)
{ (void)d; g_set_calls++; if (g_set_fail) return ESP_ERR_TIMEOUT;
  g_last_set = m ? 1 : 0; g_prop_val = m ? 3 : 0; return ESP_OK; }
'''

MUTE_HARNESS_TAIL = r'''
static int fails;
static void expect(int cond, const char *name)
{ printf("%s %s\n", name, cond ? "OK" : "FAIL"); if (!cond) fails++; }
int main(void)
{
    s_radio_ok = true; s_squelch_muted = false; g_prop_fail = 0; g_prop_val = 0;
    expect(radio_mute_is_muted() == false, "READ_UNMUTED");
    g_prop_val = 3;
    expect(radio_mute_is_muted() == true, "READ_MUTED");
    /* I2C read fails: must fall back to the last known hw state (true), not squelch(false) */
    g_prop_fail = 1; s_squelch_muted = false;
    expect(radio_mute_is_muted() == true, "FAIL_FALLBACK_LAST_MUTED");
    s_hw_muted = false;
    expect(radio_mute_is_muted() == false, "FAIL_FALLBACK_LAST_UNMUTED");
    /* never known -> squelch state */
    s_hw_mute_known = false; s_squelch_muted = true; g_prop_fail = 1;
    expect(radio_mute_is_muted() == true, "UNKNOWN_SQUELCH_TRUE");
    s_squelch_muted = false;
    expect(radio_mute_is_muted() == false, "UNKNOWN_SQUELCH_FALSE");
    /* radio_set_mute tracks accepted writes */
    g_prop_fail = 0; g_set_calls = 0; g_last_set = -1;
    expect(radio_set_mute(true) == ESP_OK && g_last_set == 1 && g_set_calls == 1, "SET_MUTE_TRUE");
    g_prop_fail = 1; s_squelch_muted = false;
    expect(radio_mute_is_muted() == true, "SET_MUTE_TRACKED");
    g_set_fail = 1;
    expect(radio_set_mute(false) == ESP_ERR_TIMEOUT && g_last_set == 1, "SET_MUTE_FAIL_KEEPS");
    expect(radio_mute_is_muted() == true, "SET_MUTE_FAIL_STILL_MUTED");
    g_set_fail = 0;
    /* restore mute updates squelch mirror and writes the chip */
    g_prop_fail = 0; g_set_calls = 0;
    radio_restore_mute(true);
    expect(g_last_set == 1 && s_squelch_muted == true && g_set_calls == 1, "RESTORE_TRUE");
    radio_restore_mute(false);
    expect(g_last_set == 0 && s_squelch_muted == false && g_set_calls == 2, "RESTORE_FALSE");
    /* radio missing: no chip write, tracked state kept */
    s_radio_ok = false; g_set_calls = 0;
    expect(radio_set_mute(true) == ESP_ERR_INVALID_STATE && g_set_calls == 0, "NO_RADIO_SET");
    s_radio_ok = true;
    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


def test_mute_restore_safety():
    print("[10] mute restore safety (no loud burst when the chip read fails)")
    rc = read(os.path.join(MAIN, "radio.c"))
    lua = read(os.path.join(MAIN, "lua_mr.c"))
    menu = read(os.path.join(MAIN, "menu.c"))
    check("static bool s_hw_muted;" in rc and "static bool s_hw_mute_known;" in rc,
          "radio.c keeps the last accepted hard-mute state (s_hw_muted / s_hw_mute_known)")
    check("esp_err_t radio_set_mute(bool muted)" in rc and
          "esp_err_t radio_set_mute(bool muted);" in read(os.path.join(MAIN, "app.h")),
          "app.h declares the tracked radio_set_mute()")
    check("if (s_hw_mute_known) {\n        return s_hw_muted;\n    }" in rc,
          "radio_mute_is_muted(): I2C failure falls back to the last known state, not false")
    rm = fn_body(rc, "void radio_restore_mute(bool muted)")
    check("s_squelch_muted = muted;" in rm and "radio_set_mute(muted);" in rm,
          "radio_restore_mute() mirrors squelch state and restores the chip mute")
    ra = fn_body(rc, "esp_err_t radio_apply(void)")
    check("radio_set_mute(s_squelch_muted);" in ra,
          "radio_apply() unmute after band/mode change respects an active squelch mute")
    check(rc.count("si4732_set_mute(&s_radio") == 1 and
          "si4732_set_mute(&s_radio" not in lua and "si4732_set_mute(&s_radio" not in menu,
          "only radio_set_mute() calls si4732_set_mute (radio.c/1, lua_mr.c/0, menu.c/0)")

    zig = zig_path()
    check(zig is not None, "zig cc available for the mute harness")
    if not zig:
        return
    i = rc.index("static bool s_hw_muted;")
    j = rc.index("void rds_poll(uint32_t now)")
    block = rc[i:j]
    with tempfile.TemporaryDirectory() as td:
        cp = os.path.join(td, "mute.c")
        open(cp, "w").write(MUTE_HARNESS_HEAD + block + MUTE_HARNESS_TAIL)
        exe = os.path.join(td, "mute")
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-w", cp, "-o", exe],
                           capture_output=True, text=True, timeout=120)
        check(r.returncode == 0, "mute harness compiles %s" % r.stderr[:200])
        if r.returncode == 0:
            o = subprocess.run([exe], capture_output=True, text=True, timeout=30)
            lines = o.stdout.splitlines()
            check(o.returncode == 0 and " FAIL" not in o.stdout,
                  "mute harness: all behaviour checks pass")
            for tag, label in (
                    ("READ_UNMUTED", "chip RX_HARD_MUTE=0 -> not muted"),
                    ("READ_MUTED", "chip RX_HARD_MUTE!=0 -> muted"),
                    ("FAIL_FALLBACK_LAST_MUTED", "I2C read fails while last known muted -> stays muted"),
                    ("FAIL_FALLBACK_LAST_UNMUTED", "I2C read fails while last known unmuted -> unmuted"),
                    ("UNKNOWN_SQUELCH_TRUE", "never known + read fails -> squelch state (true)"),
                    ("UNKNOWN_SQUELCH_FALSE", "never known + read fails -> squelch state (false)"),
                    ("SET_MUTE_TRUE", "radio_set_mute(true) writes the chip and records it"),
                    ("SET_MUTE_TRACKED", "after radio_set_mute(true) a failed read still reports muted"),
                    ("SET_MUTE_FAIL_KEEPS", "failed chip write does not change the recorded state"),
                    ("SET_MUTE_FAIL_STILL_MUTED", "failed write keeps reporting muted"),
                    ("RESTORE_TRUE", "radio_restore_mute(true) mutes the chip + squelch mirror"),
                    ("RESTORE_FALSE", "radio_restore_mute(false) unmutes the chip + squelch mirror"),
                    ("NO_RADIO_SET", "no radio: radio_set_mute returns INVALID_STATE, no I2C")):
                check(tag + " OK" in lines, label)


WIFI_RESTORE_HARNESS = r'''
#include <stdio.h>
#include "wifi_restore_plan.h"
static int fails;
static void expect(int cond, const char *name)
{ printf("%s %s\n", name, cond ? "OK" : "FAIL"); if (!cond) fails++; }
int main(void)
{
    /* the reported bug: -- @wifi add-on already connected STA, prev was STA */
    expect(wifi_restore_plan(2, 2, true, true, true) == WIFI_RESTORE_NOOP,
           "STA_CONNECTED_NOOP");
    expect(wifi_restore_plan(2, 2, true, false, true) == WIFI_RESTORE_STA,
           "STA_NOT_CONNECTED_RECONNECT");
    expect(wifi_restore_plan(2, 2, true, true, false) == WIFI_RESTORE_STA,
           "STA_SSID_CHANGED_RECONNECT");
    expect(wifi_restore_plan(2, 1, true, false, true) == WIFI_RESTORE_STA,
           "ADDON_AP_FALLBACK_RESTORES_STA");
    expect(wifi_restore_plan(2, 0, false, false, true) == WIFI_RESTORE_STA,
           "ADDON_NO_WIFI_RESTORES_STA");
    expect(wifi_restore_plan(2, 3, true, true, true) == WIFI_RESTORE_STA,
           "ADDON_APSTA_RESTORES_STA");
    expect(wifi_restore_plan(3, 3, true, true, true) == WIFI_RESTORE_NOOP,
           "APSTA_CONNECTED_NOOP");
    expect(wifi_restore_plan(3, 2, true, true, true) == WIFI_RESTORE_APSTA,
           "APSTA_ADDON_STA_RESTORES_APSTA");
    expect(wifi_restore_plan(3, 0, false, false, true) == WIFI_RESTORE_APSTA,
           "APSTA_ADDON_OFF_RESTORES_APSTA");
    expect(wifi_restore_plan(3, 3, true, false, true) == WIFI_RESTORE_APSTA,
           "APSTA_DISCONNECTED_RESTARTS");
    expect(wifi_restore_plan(1, 1, true, false, true) == WIFI_RESTORE_NOOP,
           "AP_ALREADY_UP_NOOP");
    expect(wifi_restore_plan(1, 2, true, true, true) == WIFI_RESTORE_AP,
           "AP_ADDON_STA_RESTORES_AP");
    expect(wifi_restore_plan(1, 0, false, false, true) == WIFI_RESTORE_AP,
           "AP_ADDON_OFF_RESTORES_AP");
    expect(wifi_restore_plan(0, 0, false, false, true) == WIFI_RESTORE_NOOP,
           "OFF_STAYS_OFF");
    expect(wifi_restore_plan(0, 2, true, true, true) == WIFI_RESTORE_OFF,
           "OFF_ADDON_STA_TURNS_OFF");
    expect(wifi_restore_plan(0, 1, true, false, true) == WIFI_RESTORE_OFF,
           "OFF_ADDON_AP_TURNS_OFF");
    expect(wifi_restore_plan(0, 2, false, false, true) == WIFI_RESTORE_NOOP,
           "OFF_NOT_STARTED_NOOP");
    expect(wifi_restore_plan(9, 2, true, true, true) == WIFI_RESTORE_NOOP,
           "UNKNOWN_MODE_NOOP");
    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


def test_wifi_restore_plan():
    print("[11] Wi-Fi restore after add-on exit (no double connect when already connected)")
    hdr = read(os.path.join(MAIN, "wifi_restore_plan.h"))
    ac = read(os.path.join(MAIN, "addons.c"))
    check("#include <stdbool.h>" in hdr and 'esp_' not in
          ''.join(l for l in hdr.splitlines() if l.strip().startswith('#')),
          "wifi_restore_plan.h is pure C (no ESP-IDF includes, host-testable)")
    wr = fn_body(ac, "static void wifi_restore_after_addon(void)")
    check("wifi_restore_plan(s_prev_wifi, s_wifi_mode," in wr and
          "s_wifi_started, s_sta_connected," in wr,
          "addons.c decides with the pure wifi_restore_plan() rule")
    check("if (op == WIFI_RESTORE_NOOP) {\n        return;\n    }" in wr and
          wr.find("return;") < wr.find("wifi_sta_connect();"),
          "already-connected STA -> early return before any wifi_*_connect() call")
    check("wifi_start_apsta();" in wr and "wifi_start_ap();" in wr and
          "wifi_off();" in wr,
          "restore covers AP+STA, AP and OFF (add-on Wi-Fi shut down when it was off)")
    check("else if (s_prev_wifi == 2) {\n        wifi_sta_connect();\n    }" not in ac,
          "old unconditional wifi_sta_connect() on exit removed")
    ent = fn_body(ac, "static void addons_enter_exclusive(bool allow_wifi)")
    check("snprintf(s_prev_wifi_ssid, sizeof(s_prev_wifi_ssid), \"%s\", s_wifi_ssid);" in ent and
          "snprintf(s_prev_wifi_pass, sizeof(s_prev_wifi_pass), \"%s\", s_wifi_pass);" in ent,
          "previous STA SSID/password recorded before the add-on can change them")
    res = fn_body(ac, "void addons_restore_system(void)")
    check("wifi_restore_after_addon();" in res,
          "addons_restore_system() uses the guarded restore helper")

    zig = zig_path()
    check(zig is not None, "zig cc available for the Wi-Fi restore harness")
    if not zig:
        return
    with tempfile.TemporaryDirectory() as td:
        cp = os.path.join(td, "wifi_restore.c")
        open(cp, "w").write(WIFI_RESTORE_HARNESS)
        exe = os.path.join(td, "wifi_restore")
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-w", "-I", MAIN,
                            cp, "-o", exe], capture_output=True, text=True, timeout=120)
        check(r.returncode == 0, "wifi_restore_plan harness compiles %s" % r.stderr[:200])
        if r.returncode == 0:
            o = subprocess.run([exe], capture_output=True, text=True, timeout=30)
            lines = o.stdout.splitlines()
            check(o.returncode == 0 and " FAIL" not in o.stdout,
                  "wifi_restore_plan: all 18 decision cases pass")
            for tag, label in (
                    ("STA_CONNECTED_NOOP", "prev STA + add-on connected STA + same SSID -> NOOP (no re-connect)"),
                    ("STA_NOT_CONNECTED_RECONNECT", "prev STA + not connected -> wifi_sta_connect"),
                    ("STA_SSID_CHANGED_RECONNECT", "prev STA + SSID changed -> wifi_sta_connect"),
                    ("ADDON_AP_FALLBACK_RESTORES_STA", "add-on fell back to AP -> restore STA"),
                    ("ADDON_NO_WIFI_RESTORES_STA", "prev STA + add-on left Wi-Fi off -> restore STA"),
                    ("ADDON_APSTA_RESTORES_STA", "prev STA + add-on APSTA -> restore STA"),
                    ("APSTA_CONNECTED_NOOP", "prev APSTA + connected APSTA -> NOOP"),
                    ("APSTA_ADDON_STA_RESTORES_APSTA", "prev APSTA + add-on STA -> restore APSTA"),
                    ("APSTA_ADDON_OFF_RESTORES_APSTA", "prev APSTA + add-on off -> restore APSTA"),
                    ("APSTA_DISCONNECTED_RESTARTS", "prev APSTA + STA down -> restart APSTA"),
                    ("AP_ALREADY_UP_NOOP", "prev AP + AP up -> NOOP"),
                    ("AP_ADDON_STA_RESTORES_AP", "prev AP + add-on STA -> restore AP"),
                    ("AP_ADDON_OFF_RESTORES_AP", "prev AP + add-on off -> restore AP"),
                    ("OFF_STAYS_OFF", "prev off + off -> NOOP"),
                    ("OFF_ADDON_STA_TURNS_OFF", "prev off + add-on STA -> wifi_off"),
                    ("OFF_ADDON_AP_TURNS_OFF", "prev off + add-on AP -> wifi_off"),
                    ("OFF_NOT_STARTED_NOOP", "prev off + driver not started -> NOOP"),
                    ("UNKNOWN_MODE_NOOP", "unknown prev mode -> NOOP")):
                check(tag + " OK" in lines, label)


# --------------------------------------------------------------- E. build
def test_build_docs_hygiene():
    print("[8] version 2.2.12, sdkconfig, prebuilt, docs, hygiene")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.13")' in cm and "project(foxclover VERSION 2.2.13)" in cm,
          "CMakeLists 2.2.12 / foxclover")
    wc = read(os.path.join(MAIN, "web.c"))
    wu = read(os.path.join(MAIN, "web_ui.h"))
    check('#define WEB_UI_VERSION "2.2.13"' in wc and "<span class='fver'>2.2.13</span>" in wu and
          "<span class='v'>2.2.13</span>" in wu, "web UI version 2.2.13")
    h = hashlib.sha256(open(os.path.join(V2, "sdkconfig"), "rb").read()).hexdigest()
    check(h == "bdfe37a0b83d32ce8dbcce968cdf9fc651c07bdda80409f8ea7ddf53eb71f976",
          "sdkconfig sha256 unchanged")
    cfg = read(os.path.join(V2, "sdkconfig"))
    check("CONFIG_SECURE_BOOT=y" not in cfg and
          "# CONFIG_SECURE_BOOT is not set" in cfg and
          "# CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in cfg and
          "CONFIG_SECURE_FLASH_ENCRYPTION_MODE_RELEASE=y" not in cfg,
          "Secure Boot OFF / Flash Encryption OFF")
    check("CONFIG_SPIRAM_MODE_OCT=y" in cfg, "Octal PSRAM 8 MB kept (CONFIG_SPIRAM_MODE_OCT)")
    lua_cm = read(os.path.join(V2, "components", "lua", "CMakeLists.txt"))
    check("LUA_32BITS=1" in lua_cm, "LUA_32BITS=1 kept")

    # docs
    doc = read(os.path.join(DOCS, "lua-api.md"))
    check(doc.startswith("# FoxClover v2.2.13"), "lua-api.md title 2.2.13")
    for token in ("-- @hold", '`"long"`', "mr.web_html(", "mr.web_json(", "mr.web_url()",
                  "mr.audio_play(", "mr.audio_stop()", "mr.audio_vol(", "mr.audio_state()",
                  "EXPERIMENTAL", "UNVERIFIED", "/addon/data", "i2s_bclk"):
        check(token in doc, "lua-api.md documents %s" % token)
    check("GET /addon" in doc and "64 KiB" in doc and "8 KiB" in doc,
          "lua-api.md: /addon caps and endpoint described")
    check("`off`" in doc and "`idle`" in doc and "`connecting`" in doc and
          "`playing`" in doc and "`error`" in doc,
          "lua-api.md lists all five audio_state values")
    check("기본 OFF" in doc or "OFF" in doc, "lua-api.md says the I2S DAC is OFF by default")
    check("검증되지" in doc or "미검증" in doc or "UNVERIFIED" in doc,
          "lua-api.md marks I2S hardware playback unverified")

    # prebuilt
    pb = open(os.path.join(PRE, "foxclover.bin"), "rb").read()
    magic, = struct.unpack_from("<I", pb, 32)
    ver = pb[48:80].split(b"\0")[0].decode()
    proj = pb[80:112].split(b"\0")[0].decode()
    tstr = pb[112:128].split(b"\0")[0].decode()
    dstr = pb[128:144].split(b"\0")[0].decode()
    check(magic == 0xABCD5432 and ver == "2.2.13" and proj == "foxclover",
          "prebuilt foxclover.bin descriptor 2.2.13 / foxclover")
    mon = {"Jan": 1, "Feb": 2, "Mar": 3, "Apr": 4, "May": 5, "Jun": 6, "Jul": 7,
           "Aug": 8, "Sep": 9, "Oct": 10, "Nov": 11, "Dec": 12}
    m = re.match(r"(\w{3})\s+(\d+)\s+(\d{4})", dstr)
    bno = "27%02d%02d%s" % (mon.get(m.group(1), 0) if m else 0,
                            int(m.group(2)) if m else 0, tstr.replace(":", ""))
    check(len(bno) == 12 and bno.isdigit(), "descriptor build number %s" % bno)
    check(len(pb) == 2797888, "prebuilt foxclover.bin size 2,797,888 B (%d)" % len(pb))
    merged = open(os.path.join(PRE, "foxclover-merged.bin"), "rb").read()
    check(len(merged) == 2863424 and len(merged) == 0x10000 + len(pb),
          "prebuilt foxclover-merged.bin size 2,863,424 B = 0x10000 + app")
    bl = open(os.path.join(PRE, "bootloader.bin"), "rb").read()
    pt = open(os.path.join(PRE, "partition-table.bin"), "rb").read()
    check(merged[:len(bl)] == bl and merged[0x8000:0x8000 + len(pt)] == pt and
          merged[0x10000:] == pb,
          "merged = bootloader@0 + partition-table@0x8000 + app@0x10000")
    check(hashlib.sha256(pb).hexdigest() ==
          "4522dbadca0adda78f648bcfd74eaebe3468e6f2bb9afc61cd1c531f6dbb42f7",
          "foxclover.bin sha256 4522dbad…")
    check(hashlib.sha256(merged).hexdigest() ==
          "bdcd906aa42225a692f4c4f59597f8db25db3246c5b7dd73982dcc1f0e7e1e35",
          "foxclover-merged.bin sha256 bdcd906a…")
    sums = {}
    for ln in read(os.path.join(PRE, "SHA256SUMS.txt")).splitlines():
        if ln.strip():
            hh, fn = ln.split()
            sums[fn] = hh
    check(set(sums) == {"foxclover.bin", "foxclover-merged.bin", "bootloader.bin",
                        "partition-table.bin"},
          "SHA256SUMS.txt lists all 4 images")
    ok = all(hashlib.sha256(open(os.path.join(PRE, fn), "rb").read()).hexdigest() == hh
             for fn, hh in sums.items())
    check(ok, "prebuilt binaries match SHA256SUMS.txt")
    pre_rd = read(os.path.join(PRE, "README.md"))
    check("FoxClover 2.2.13 — prebuilt images" in pre_rd and bno in pre_rd and
          sums["foxclover.bin"] in pre_rd and sums["foxclover-merged.bin"] in pre_rd and
          "872,128" in pre_rd and "not been verified" in pre_rd,
          "prebuilt/README.md records 2.2.13, build %s, hashes, app0 free, I2S unverified" % bno)
    check("2.2.12 changes" in pre_rd and "-- @hold" in pre_rd and "mr.web_html" in pre_rd and
          "mr.audio_state" in pre_rd and "UNVERIFIED" in pre_rd,
          "prebuilt/README.md 2.2.12 section covers @hold, /addon, I2S unverified")

    # app0 free space from partition table (3,670,016 - app size)
    check(0x380000 - len(pb) == 872128, "app0 free space 872,128 B (0xD4EC0)")

    # hygiene on the new / changed files
    forbidden = ["배성진", "baeseongjin", "iOS", "One UI", "OpenAI", "Claude", "ChatGPT",
                 "Gemini", "Copilot", "BSOD"]
    files = [os.path.join(MAIN, f) for f in ("addon_web.c", "addon_web.h", "audio_i2s_config.h",
                                             "audio_stream.c", "audio_stream.h", "addons.c",
                                             "addons.h", "lua_mr.c", "web.c", "web_ui.h",
                                             "wifi_restore_plan.h")]
    files += [os.path.join(DOCS, "lua-api.md"), os.path.join(DOCS, "fox_websdr.lua"),
              os.path.join(PRE, "README.md"), os.path.join(V2, "main", "CMakeLists.txt")]
    hits = []
    for fp in files:
        t = read(fp)
        for b in forbidden:
            if b in t:
                hits.append((os.path.basename(fp), b))
    check(not hits, "no real-name / OS-brand leaks in 2.2.12 files %s" % (hits[:4] or ""))
    ai = []
    for fp in files:
        for i, line in enumerate(open(fp, encoding="utf-8", errors="ignore"), 1):
            if re.search(r"\bAI\b|agent|Agent|Pickle|GPT-", line):
                if "FoxClover/2.2" in line:        # HTTP User-Agent header value
                    continue
                ai.append((os.path.basename(fp), i, line.strip()[:50]))
    check(not ai, "no AI/agent traces in 2.2.12 files %s" % (ai[:3] or ""))


def main():
    test_hold_header_and_long_event()
    test_addon_web_buffers()
    test_addon_web_routes_and_lua()
    test_i2s_pin_validation()
    test_i2s_default_off_and_state_api()
    test_settings_api_and_storage()
    test_fox_websdr_sample()
    test_si4732_bus_serialization()
    test_mute_restore_safety()
    test_wifi_restore_plan()
    test_build_docs_hygiene()
    print()
    if FAILS:
        print("FAILED: %d" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        sys.exit(1)
    print("ALL PASS")


if __name__ == "__main__":
    main()
