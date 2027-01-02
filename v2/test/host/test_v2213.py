#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.13 (no hardware needed).

Covers the 2.2.13 scope:
  A. /addon command ring (POST /addon/cmd -> mr.web_poll())
       addon_web queue: FIFO, 8-slot overflow, 2 KiB cap, clear, PSRAM-only,
       lock balance, no leak [C harness]
  B. Add-ons prefs pure header (addons_prefs.h) [C harness]
       name rules, rename normalize (.lua forced), .pins parse/add/remove/
       rename/serialize, .autorun parse/rename/delete, boot skip policy
  C. Add-ons UI: 64-entry limit, pin ordering/marker, 6-row action sheet
       layout geometry (320x170 offscreen check), Settings 4 rows,
       Rename/Delete confirm + trust/store/pin/autorun sync [C harness + source]
  D. Files screen cache (ui_files.c): flashfs_info once per reload,
       files_move no reload (scroll window only), change paths reload
  E. RF tone + I2S mic pure headers + RF state machine [C harness with stubs]
       pins 11..14 only, carrier range, duty bits, notes limits, mic level
       scale, audio_i2s_pin_reserved 26..32, cleanup paths
  F. Version 2.2.13, web_ui links, docs tokens, hygiene
Run:  python3 test/host/test_v2213.py
"""
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
V2 = os.path.abspath(os.path.join(HERE, "..", ".."))
MAIN = os.path.join(V2, "main")
UI = os.path.join(MAIN, "ui")
DOCS = os.path.join(V2, "docs")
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


def run_harness(zig, name, src, td, extra_inc=None, timeout=30):
    cpath = os.path.join(td, name + ".c")
    exe = os.path.join(td, name)
    open(cpath, "w").write(src)
    cmd = [zig, "cc", "-std=c11", "-O1", "-w", "-I", MAIN]
    for inc in (extra_inc or []):
        cmd += ["-I", inc]
    cmd += [cpath, "-o", exe]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if r.returncode != 0:
        return None, r.stderr
    o = subprocess.run([exe], capture_output=True, text=True, timeout=timeout)
    return o, ""


# ------------------------------------------------ A. addon_web command ring
WEB_HEAD = r'''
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
static int g_takes, g_gives, g_allocs, g_frees, g_bad_cap, g_live;
static SemaphoreHandle_t xSemaphoreCreateMutex(void) { g_sem++; return &g_sem; }
static int xSemaphoreTake(SemaphoreHandle_t s, unsigned t) { (void)s; (void)t; g_takes++; return 1; }
static int xSemaphoreGive(SemaphoreHandle_t s) { (void)s; g_gives++; return 1; }
static void *heap_caps_malloc(size_t n, unsigned caps) {
    if (!(caps & MALLOC_CAP_SPIRAM)) g_bad_cap++;
    g_allocs++; g_live++;
    return malloc(n);
}
static void heap_caps_free(void *p) { if (p) { g_frees++; g_live--; free(p); } }
'''

WEB_TAIL = r'''
static int fails;
static void expect(int cond, const char *name)
{
    printf("%s %s\n", name, cond ? "OK" : "FAIL");
    if (!cond) fails++;
}
int main(void)
{
    addon_web_init();
    expect(addon_web_cmd_count() == 0, "C_EMPTY_COUNT");
    size_t len = 99;
    char *m = addon_web_cmd_pop(&len);
    expect(m == NULL && len == 0, "C_EMPTY_POP_NULL");

    expect(!addon_web_cmd_push(NULL, 4), "C_NULL_REJECT");
    expect(!addon_web_cmd_push("", 0), "C_ZERO_REJECT");
    char big[ADDON_WEB_CMD_MAX + 8];
    memset(big, 'B', sizeof(big));
    expect(!addon_web_cmd_push(big, ADDON_WEB_CMD_MAX + 1), "C_OVER_CAP_REJECT");
    expect(addon_web_cmd_count() == 0, "C_REJECT_NO_QUEUE");

    expect(addon_web_cmd_push("first", 5), "C_PUSH1");
    expect(addon_web_cmd_push("{\"x\":1}", 7), "C_PUSH2");
    expect(addon_web_cmd_count() == 2, "C_COUNT2");
    m = addon_web_cmd_pop(&len);
    expect(m && len == 5 && strcmp(m, "first") == 0, "C_FIFO1");
    addon_web_cmd_free(m);
    m = addon_web_cmd_pop(&len);
    expect(m && len == 7 && strcmp(m, "{\"x\":1}") == 0, "C_FIFO2");
    addon_web_cmd_free(m);
    expect(addon_web_cmd_count() == 0 && g_live == 0, "C_RING_FREED_WHEN_EMPTY");

    /* exactly the cap is accepted */
    expect(addon_web_cmd_push(big, ADDON_WEB_CMD_MAX), "C_AT_CAP_OK");
    m = addon_web_cmd_pop(&len);
    expect(m && len == ADDON_WEB_CMD_MAX && m[ADDON_WEB_CMD_MAX] == 0, "C_AT_CAP_LEN");
    addon_web_cmd_free(m);

    /* fill all 8 slots, 9th rejected, older kept */
    char tag[8];
    for (int i = 0; i < ADDON_WEB_CMD_SLOTS; ++i) {
        snprintf(tag, sizeof(tag), "m%d", i);
        expect(addon_web_cmd_push(tag, strlen(tag)), "C_FILL_OK");
    }
    expect(addon_web_cmd_count() == ADDON_WEB_CMD_SLOTS, "C_FULL_COUNT8");
    expect(!addon_web_cmd_push("m8", 2), "C_OVERFLOW_REJECT");
    expect(addon_web_cmd_count() == ADDON_WEB_CMD_SLOTS, "C_OVERFLOW_KEEPS_OLD");
    int order_ok = 1;
    for (int i = 0; i < ADDON_WEB_CMD_SLOTS; ++i) {
        m = addon_web_cmd_pop(&len);
        char want[8];
        snprintf(want, sizeof(want), "m%d", i);
        if (!m || strcmp(m, want) != 0) order_ok = 0;
        addon_web_cmd_free(m);
    }
    expect(order_ok, "C_OVERFLOW_ORDER");

    /* addon_web_clear() clears the queue and page buffers together */
    addon_web_set_html("<p>x</p>", 8);
    addon_web_set_json("{}", 2);
    expect(addon_web_cmd_push("z", 1) && addon_web_cmd_push("y", 1), "C_PUSH_PRE_CLEAR");
    addon_web_clear();
    expect(addon_web_cmd_count() == 0, "C_CLEAR_EMPTIES_QUEUE");
    expect(addon_web_cmd_pop(&len) == NULL, "C_CLEAR_POP_NULL");
    expect(addon_web_html_lock(&len) == NULL, "C_CLEAR_HTML");
    addon_web_unlock();
    expect(addon_web_json_lock(&len) == NULL, "C_CLEAR_JSON");
    addon_web_unlock();
    addon_web_cmd_clear();
    expect(g_live == 0, "C_NO_LEAK");
    expect(g_takes == g_gives, "C_LOCK_BALANCED");
    expect(g_bad_cap == 0, "C_PSRAM_CAPS");
    printf("fails=%d allocs=%d frees=%d\n", fails, g_allocs, g_frees);
    return fails ? 1 : 0;
}
'''


def test_addon_web_ring():
    print("[1] /addon command ring (POST /addon/cmd -> mr.web_poll)")
    aw = read(os.path.join(MAIN, "addon_web.c"))
    ah = read(os.path.join(MAIN, "addon_web.h"))
    wc = read(os.path.join(MAIN, "web.c"))
    lm = read(os.path.join(MAIN, "lua_mr.c"))
    check("#define ADDON_WEB_CMD_MAX 2048" in ah and
          "#define ADDON_WEB_CMD_SLOTS 8" in ah,
          "addon_web.h: 8 slots x 2048 B")
    check("MALLOC_CAP_SPIRAM" in aw and "addon_web_cmd_push" in aw and
          "addon_web_cmd_pop" in ah and "addon_web_cmd_clear" in ah,
          "addon_web: PSRAM ring API declared")
    clear_body = fn_body(aw, "void addon_web_clear(void)")
    check("addon_web_cmd_clear();" in clear_body,
          "addon_web_clear() empties the receive queue too")

    body = "\n".join(l for l in aw.splitlines()
                     if not l.strip().startswith("#include"))
    zig = zig_path()
    check(zig is not None, "zig cc available for the addon_web ring harness")
    if zig:
        with tempfile.TemporaryDirectory() as td:
            o, err = run_harness(zig, "ring_host", WEB_HEAD + body + WEB_TAIL, td)
            check(o is not None, "ring harness compiles %s" % err[:200])
            if o:
                lines = o.stdout.splitlines()
                check(o.returncode == 0 and " FAIL" not in o.stdout,
                      "ring harness: all checks pass")
                for tag in ("C_EMPTY_POP_NULL", "C_OVER_CAP_REJECT", "C_PUSH1",
                            "C_PUSH2", "C_FIFO1", "C_FIFO2", "C_COUNT2",
                            "C_RING_FREED_WHEN_EMPTY", "C_AT_CAP_OK",
                            "C_AT_CAP_LEN", "C_FULL_COUNT8", "C_OVERFLOW_REJECT",
                            "C_OVERFLOW_KEEPS_OLD", "C_OVERFLOW_ORDER",
                            "C_CLEAR_EMPTIES_QUEUE", "C_CLEAR_POP_NULL",
                            "C_CLEAR_HTML", "C_CLEAR_JSON", "C_NO_LEAK",
                            "C_LOCK_BALANCED", "C_PSRAM_CAPS"):
                    check(tag + " OK" in lines, "ring: " + tag)

    # web.c route + lua_mr registration
    cb = fn_body(wc, "static esp_err_t http_addon_cmd_handler")
    check(cb and "web_authorized(req)" in cb and "web_require_auth(req)" in cb,
          "POST /addon/cmd handler inherits Basic Auth")
    check('"413 Payload Too Large"' in cb and "ADDON_WEB_CMD_MAX" in cb,
          "addon/cmd: 413 when empty or over 2 KiB")
    check("addon_web_cmd_push(" in cb and '{\\"ok\\":true}' in cb,
          "addon/cmd: pushes into ring and returns {\"ok\":true}")
    check('"503 Service Unavailable"' in cb, "addon/cmd: 503 when the 8-slot ring is full")
    check('.uri = "/addon/cmd"' in wc and ".method = HTTP_POST" in wc and
          "httpd_register_uri_handler(s_http, &addon_cmd);" in wc,
          "web.c registers POST /addon/cmd")
    poll_body = fn_body(lm, "static int l_web_poll(lua_State *L)")
    check("addon_web_cmd_pop(&len)" in poll_body and "lua_pushnil(L)" in poll_body and
          "addon_web_cmd_free(msg)" in poll_body,
          "mr.web_poll(): oldest message string, nil when empty, frees PSRAM copy")
    check('{"web_poll", l_web_poll}' in lm, "mr.web_poll registered")


# --------------------------------------------------- B. addons_prefs pure
PREFS_SRC = r'''
#include <stdio.h>
#include <string.h>
#include "addons_prefs.h"
static int fails;
static void expect(int cond, const char *name)
{
    printf("%s %s\n", name, cond ? "OK" : "FAIL");
    if (!cond) fails++;
}
int main(void)
{
    expect(addons_name_valid("a.lua"), "N_VALID");
    expect(addons_name_is_lua("fox_morse.lua") && !addons_name_is_lua("fox_morse"),
           "N_LUA_SUFFIX");
    expect(!addons_name_valid(".autorun") && !addons_name_valid("a/b.lua") &&
           !addons_name_valid("x.txt") && !addons_name_valid("") &&
           !addons_name_valid("abc.lua/"), "N_INVALID");

    char out[ADDONS_PREFS_NAME_MAX];
    expect(addons_rename_normalize("  my addon  ", out, sizeof(out)) &&
           strcmp(out, "my addon.lua") == 0, "N_RENAME_APPEND_LUA");
    expect(addons_rename_normalize("fox_snake.lua", out, sizeof(out)) &&
           strcmp(out, "fox_snake.lua") == 0, "N_RENAME_KEEP_LUA");
    expect(addons_rename_normalize("name.", out, sizeof(out)) &&
           strcmp(out, "name.lua") == 0, "N_RENAME_TRAILING_DOT");
    expect(!addons_rename_normalize("   ", out, sizeof(out)) &&
           !addons_rename_normalize("a/b", out, sizeof(out)) &&
           !addons_rename_normalize("../x", out, sizeof(out)) &&
           !addons_rename_normalize(".hidden", out, sizeof(out)),
           "N_RENAME_REJECT");
    char longn[128];
    memset(longn, 'a', 120);
    longn[120] = 0;
    expect(addons_rename_normalize(longn, out, sizeof(out)) &&
           strlen(out) < ADDONS_PREFS_NAME_MAX && addons_name_valid(out),
           "N_RENAME_CAP");
    expect(addons_name_cmp("Alpha.lua", "alpha.lua") == 0 &&
           addons_name_cmp("a.lua", "b.lua") < 0, "N_CMP_CASE_INSENSITIVE");

    addons_pins_t p;
    addons_pins_init(&p);
    expect(p.count == 0, "P_INIT");
    expect(addons_pins_add(&p, "b.lua") && addons_pins_add(&p, "a.lua") &&
           !addons_pins_add(&p, "a.lua") && p.count == 2, "P_ADD_DUP");
    expect(addons_pins_contains(&p, "b.lua") && !addons_pins_contains(&p, "c.lua"),
           "P_CONTAINS");
    expect(addons_pins_rename(&p, "b.lua", "z.lua") &&
           addons_pins_contains(&p, "z.lua") && !addons_pins_contains(&p, "b.lua"),
           "P_RENAME");
    expect(addons_pins_remove(&p, "z.lua") && p.count == 1 &&
           !addons_pins_remove(&p, "nope.lua"), "P_REMOVE");

    addons_pins_t q;
    addons_pins_parse(&q, "x.lua\r\nbad.txt\n.hidden\ny.lua\nx.lua\n", 38);
    expect(q.count == 2 && addons_pins_contains(&q, "x.lua") &&
           addons_pins_contains(&q, "y.lua"), "P_PARSE");
    char buf[ADDONS_PINS_MAX * (ADDONS_PREFS_NAME_MAX + 1) + 1];
    int n = addons_pins_serialize(&q, buf, sizeof(buf));
    expect(n > 0 && strstr(buf, "x.lua\ny.lua\n") != NULL, "P_SERIALIZE");
    addons_pins_t r;
    addons_pins_parse(&r, buf, (size_t)n);
    expect(r.count == 2 && addons_pins_contains(&r, "x.lua"), "P_ROUNDTRIP");
    addons_pins_t full;
    addons_pins_init(&full);
    int added = 0;
    char nm[32];
    for (int i = 0; i < ADDONS_PINS_MAX + 5; ++i) {
        snprintf(nm, sizeof(nm), "p%02d.lua", i);
        if (addons_pins_add(&full, nm)) added++;
    }
    expect(added == ADDONS_PINS_MAX && full.count == ADDONS_PINS_MAX, "P_CAP64");
    expect(addons_pins_serialize(&full, buf, 64) == -1, "P_SERIALIZE_SMALLBUF");

    char an[ADDONS_PREFS_NAME_MAX];
    expect(addons_autorun_parse("Weather.lua\n", 12, an, sizeof(an)) &&
           strcmp(an, "Weather.lua") == 0, "A_PARSE");
    expect(addons_autorun_parse("", 0, an, sizeof(an)) == false &&
           addons_autorun_parse("\n\n", 2, an, sizeof(an)) == false &&
           addons_autorun_parse("../evil.lua\n", 14, an, sizeof(an)) == false &&
           addons_autorun_parse("notes.txt\n", 10, an, sizeof(an)) == false,
           "A_PARSE_REJECT");
    strcpy(an, "old.lua");
    expect(addons_autorun_after_rename(an, sizeof(an), "old.lua", "new.lua") &&
           strcmp(an, "new.lua") == 0, "A_RENAME_HIT");
    expect(!addons_autorun_after_rename(an, sizeof(an), "other.lua", "x.lua") &&
           strcmp(an, "new.lua") == 0, "A_RENAME_MISS");
    expect(addons_autorun_after_delete(an, "new.lua") && an[0] == '\0', "A_DELETE");

    expect(addons_autorun_decide(false, false, false, false) == ADDONS_BOOT_SKIP_EMPTY,
           "B_EMPTY");
    expect(addons_autorun_decide(true, true, false, false) == ADDONS_BOOT_RUN, "B_RUN");
    expect(addons_autorun_decide(true, true, true, false) == ADDONS_BOOT_SKIP_RESET,
           "B_SKIP_RESET");
    expect(addons_autorun_decide(true, true, false, true) == ADDONS_BOOT_SKIP_RECOVERY,
           "B_SKIP_RECOVERY");
    expect(addons_autorun_decide(true, false, false, false) == ADDONS_BOOT_SKIP_MISSING,
           "B_SKIP_MISSING");
    expect(addons_autorun_decide(true, true, true, true) == ADDONS_BOOT_SKIP_RESET,
           "B_RESET_FIRST");
    expect(addons_autorun_decide(true, false, false, true) == ADDONS_BOOT_SKIP_RECOVERY,
           "B_RECOVERY_BEFORE_MISSING");

    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


def test_addons_prefs():
    print("[2] addons_prefs.h pure helpers (pins/autorun/boot policy)")
    zig = zig_path()
    if not zig:
        check(False, "zig cc unavailable")
        return
    with tempfile.TemporaryDirectory() as td:
        o, err = run_harness(zig, "prefs", PREFS_SRC, td)
        check(o is not None, "prefs harness compiles %s" % err[:200])
        if o:
            check(o.returncode == 0 and " FAIL" not in o.stdout,
                  "prefs harness: all checks pass")
            if o.returncode != 0:
                print(o.stdout)


# ------------------------------------------ C. Add-ons UI (64, sheet, sync)
SHEET_SRC = r'''
#include <stdio.h>
#include "addons_sheet_layout.h"
static int fails;
static void expect(int cond, const char *name)
{
    printf("%s %s\n", name, cond ? "OK" : "FAIL");
    if (!cond) fails++;
}
int main(void)
{
    expect(ADDONS_SHEET_ROWS == 6, "S_ROWS6");
    expect(addons_sheet_layout_ok(), "S_LAYOUT_OK");
    expect(ADDONS_SHEET_TOP == 18 && ADDONS_SHEET_PANEL_Y >= 18, "S_BELOW_TOPBAR");
    expect(ADDONS_SHEET_PANEL_Y + ADDONS_SHEET_PANEL_H <= ADDONS_HINT_TOP,
           "S_PANEL_ABOVE_HINT");
    expect(ADDONS_HINT_TOP == 156, "S_HINT_TOP_156");
    int prev_bottom = -1;
    int overlap = 0;
    for (int i = 0; i < ADDONS_SHEET_ROWS; ++i) {
        int y = addons_sheet_row_y(i);
        if (y < 18) overlap = 1;
        if (y + ADDONS_SHEET_ROW_H > ADDONS_HINT_TOP) overlap = 1;
        if (prev_bottom >= 0 && y < prev_bottom) overlap = 1;
        if (y + ADDONS_SHEET_ROW_H > ADDONS_SHEET_PANEL_Y + ADDONS_SHEET_PANEL_H) overlap = 1;
        prev_bottom = y + ADDONS_SHEET_ROW_H;
    }
    expect(!overlap, "S_NO_OVERLAP_6_ROWS");
    expect(addons_sheet_row_y(5) + ADDONS_SHEET_ROW_H <= 154, "S_LAST_ROW_FITS");
    expect(ADDONS_SHEET_BTN_X >= ADDONS_SHEET_LEFT &&
           ADDONS_SHEET_BTN_X + ADDONS_SHEET_BTN_W <= ADDONS_SHEET_LEFT + ADDONS_SHEET_PANEL_W,
           "S_BUTTONS_INSIDE_PANEL");
    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


def test_addons_ui():
    print("[3] Add-ons: 64 limit, pins, 6-row action sheet, Settings, sync")
    uah = read(os.path.join(UI, "ui_addons.h"))
    ua = read(os.path.join(UI, "ui_addons.c"))
    sh = read(os.path.join(UI, "ui_shell.c"))
    ad = read(os.path.join(MAIN, "addons.c"))
    adh = read(os.path.join(MAIN, "addons.h"))
    inp = read(os.path.join(MAIN, "input.c"))
    pg = read(os.path.join(MAIN, "pages.c"))
    hm = read(os.path.join(MAIN, "hmi.h"))
    kp = read(os.path.join(MAIN, "keypad.c"))

    check("#define ADDONS_MENU_MAX 64" in uah,
          "ADDONS_MENU_MAX raised 32 -> 64")
    check("char     name[ADDONS_MENU_NAME_MAX];" in ua.replace("char     name", "char     name") or
          "ADDONS_MENU_MAX" in ua, "s_menu uses ADDONS_MENU_MAX")
    scan_blk = fn_body(ua, "int addons_menu_scan(void)")
    check("s_pinned[j + 1] != s_pinned[j]" in scan_blk and
          "menu_name_cmp(" in scan_blk,
          "scan: pinned group first, alphabetical inside each group")
    check("addons_pin_is(nm)" in scan_blk and "s_pinned[" in scan_blk,
          "scan records pinned flags")
    check("bool addons_menu_is_pinned(int idx)" in ua, "addons_menu_is_pinned() implemented")
    check('"* %s"' in sh and "addons_menu_is_pinned((int)e->arg)" in sh,
          "pinned files get a '*' marker in the Add-ons list")
    check("addons_menu_count()" in sh and "uint8_t     arg;" in sh,
          "shell list has no separate 32 cap (arg uint8_t fits 64)")
    check("addons_act_open((int)e->arg)" in sh,
          "SH_ADDON press opens the 6-row action sheet")

    # sheet labels + actions
    check('case AA_RUN:     snprintf(out, n, "Run")' in ua or
          'snprintf(out, n, "Run")' in ua, "sheet row 0 = Run")
    check('"Auto-run OFF"' in ua and '"Auto-run ON"' in ua, "sheet row 1 = Auto-run ON/OFF")
    check('? "Unpin" : "Pin"' in ua or '"Unpin" : "Pin"' in ua, "sheet row 2 = Pin/Unpin")
    check('snprintf(out, n, "Rename")' in ua and 'snprintf(out, n, "Delete")' in ua and
          'snprintf(out, n, "Back")' in ua, "sheet rows 3/4/5 = Rename/Delete/Back")
    check("addons_sheet_row_y(i)" in ua and "ADDONS_SHEET_ROWS" in ua,
          "sheet draw uses addons_sheet_layout.h geometry")
    check("addons_run_path(path)" in ua and "addons_autorun_clear()" in ua and
          "addons_autorun_set(s_aa_name)" in ua and "addons_pin_toggle(s_aa_name)" in ua,
          "sheet actions Run/Auto-run/Pin wired")

    # Rename flow: keypad -> addons_rename_begin -> confirm -> sync
    check("KP_MODE_ADDON_NAME" in kp and "addons_rename_begin(p)" in kp,
          "keypad OK routes KP_MODE_ADDON_NAME to addons_rename_begin")
    check("KP_MODE_ADDON_NAME" in hm, "hmi.h declares KP_MODE_ADDON_NAME")
    rb = fn_body(ua, "void addons_rename_begin(const char *input)")
    check("addons_rename_normalize(input, out, sizeof(out))" in rb and
          '"NAME EXISTS"' in rb and "HMI_ADDON_CONFIRM" in rb,
          "Rename validates name/.lua/duplicates then asks one more confirm")
    check("s_cf_yes = false;" in ua and "ui_draw_confirm(tr(\"Rename\")" in ua and
          "ui_draw_confirm(tr(\"Delete\")" in ua,
          "Rename/Delete confirm screens default to NO")
    cp = fn_body(ua, "void addons_confirm_press(void)")
    check("addons_autorun_after_rename(" in cp and "addons_pins_rename_entry(" in cp and
          "addons_trust_rename(" in cp and "addons_store_rename(" in cp,
          "Rename confirm updates Auto-run/Pin/.trust/.data kv")
    check("addons_autorun_after_delete(" in cp and "addons_pins_remove_entry(" in cp and
          "addons_trust_remove(" in cp and "addons_store_remove(" in cp,
          "Delete confirm clears Auto-run/Pin/.trust/.data kv")
    check("flashfs_rename(from, to)" in cp and "flashfs_remove(path)" in cp,
          "Rename/Delete actually touch /flash/addons files")

    # Settings 4 rows with Auto-run
    sd = fn_body(ua, "void addons_settings_draw(void)")
    check('"Auto-run"' in sd and "addons_autorun_get(auto_name" in sd and
          "i < 4" in sd and 'tr("Back")' in sd,
          "Add-on Settings has 4 rows (Unknown sources/Root/Auto-run/Back)")
    sp = fn_body(ua, "void addons_settings_press(void)")
    check("addons_autorun_clear()" in sp, "Settings Auto-run press clears when set")

    # addons.c file IO + boot
    check("bool addons_autorun_get(" in ad and "bool addons_autorun_set(" in ad and
          "const addons_pins_t *addons_pins_get(void)" in ad,
          "addons.c implements .autorun/.pins file helpers")
    check('"addons/.autorun"' in ad and '"addons/.pins"' in ad,
          "prefs stored at /flash/addons/.autorun and .pins")
    boot = fn_body(ad, "bool addons_boot_autorun(bool abnormal_reset, bool recovery_continue)")
    check("addons_autorun_decide(" in boot and "flashfs_size(path) > 0" in boot and
          "addons_run_path(path)" in boot,
          "boot autorun checks file + policy and runs through addons_run_path")
    check("addons_autorun_clear" not in boot, "skipped boot keeps the saved setting")
    mn = read(os.path.join(MAIN, "main.c"))
    check("addons_boot_autorun(s_reset_bad || boot_core, recovery_continue);" in mn and
          "addons_boot_autorun(" in mn,
          "main.c calls addons_boot_autorun once after setup/radio init")
    check("splash_take_recovery_continue()" in mn, "main.c captures RECOVERY CONTINUE BOOT")
    spc = read(os.path.join(MAIN, "splash.c"))
    check("s_recovery_continue = true;" in spc and "splash_take_recovery_continue" in spc,
          "splash RECOVERY -> CONTINUE BOOT sets the skip flag")
    check("boot_core = core;" in mn, "coredump presence feeds the skip flag")

    # input / pages dispatch
    check("case HMI_ADDON_ACT:" in inp and "addons_act_move(d)" in inp and
          "addons_act_press()" in inp and "addons_act_back()" in inp and
          "addons_confirm_move(d)" in inp and "addons_confirm_press()" in inp,
          "input.c dispatches HMI_ADDON_ACT/CONFIRM turn + press + hold")
    check("case HMI_ADDON_ACT:" in pg and "addons_act_draw();" in pg and
          "case HMI_ADDON_CONFIRM:" in pg and "addons_confirm_draw();" in pg,
          "pages.c redraws HMI_ADDON_ACT/CONFIRM")
    check("HMI_ADDON_ACT, HMI_ADDON_CONFIRM" in read(os.path.join(MAIN, "app.h")),
          "app.h declares HMI_ADDON_ACT / HMI_ADDON_CONFIRM")
    check("addons_trust_rename" in adh and "addons_boot_autorun" in adh and
          "addons_pin_toggle" in adh, "addons.h exposes the 2.2.13 helpers")

    zig = zig_path()
    if zig:
        with tempfile.TemporaryDirectory() as td:
            o, err = run_harness(zig, "sheet", SHEET_SRC, td)
            check(o is not None, "sheet layout harness compiles %s" % err[:200])
            if o:
                check(o.returncode == 0 and " FAIL" not in o.stdout,
                      "sheet layout harness: 6 rows, no overlap, 320x170")
                for tag in ("S_ROWS6", "S_LAYOUT_OK", "S_BELOW_TOPBAR",
                            "S_PANEL_ABOVE_HINT", "S_HINT_TOP_156",
                            "S_NO_OVERLAP_6_ROWS", "S_LAST_ROW_FITS",
                            "S_BUTTONS_INSIDE_PANEL"):
                    check(tag + " OK" in o.stdout.splitlines(), "sheet: " + tag)


# ------------------------------------------------------- D. ui_files cache
def test_files_cache():
    print("[4] Files screen cache (no flash scan per encoder tick)")
    uf = read(os.path.join(UI, "ui_files.c"))
    check("static size_t s_fs_tot;" in uf and "static size_t s_fs_used;" in uf,
          "ui_files.c: s_fs_tot / s_fs_used static cache")
    check(uf.count("flashfs_info(&") == 1 and
          "flashfs_info(&s_fs_tot, &s_fs_used);" in uf,
          "flashfs_info() called exactly once (inside reload())")
    reload_body = fn_body(uf, "static void reload(void)")
    check("flashfs_list(" in reload_body and "flashfs_info(&s_fs_tot, &s_fs_used);" in reload_body,
          "reload(): one flashfs_list + one flashfs_info")
    draw_body = fn_body(uf, "static void files_draw(void)\n{")
    check("flashfs_info(" not in draw_body and "s_fs_used" in draw_body and
          "s_fs_tot" in draw_body, "files_draw() reads cached usage only")
    move_body = fn_body(uf, "void files_move(int d)")
    check("reload()" not in move_body and "files_draw();" in move_body and
          "s_top = s_cur;" in move_body and "s_top = s_cur - FILES_ROWS + 1;" in move_body,
          "files_move(): no reload; scroll window s_cur/s_top only, then draw")
    check("flashfs_list(" not in move_body and "flashfs_info(" not in move_body,
          "files_move(): zero flash calls")
    open_body = fn_body(uf, "void files_open(int mode)")
    check("reload();" in open_body, "files_open() reloads")
    set_dir_body = fn_body(uf, "static void set_dir(const char *d)")
    check("reload();" in set_dir_body, "set_dir() (folder open/up) reloads")
    apply_body = fn_body(uf, "void files_apply_name(const char *name)")
    check(apply_body.count("files_open(0);") >= 2,
          "new folder / rename end in files_open(0) -> reload")
    confirm_body = fn_body(uf, "void files_confirm_ok(void)")
    check("files_open(0);" in confirm_body, "delete confirm returns via files_open(0)")
    act_ok = fn_body(uf, "void files_action_ok(void)")
    check("files_open(0);" in act_ok and "set_dir(s_act_path);" in act_ok,
          "action sheet (run/lang/rename/delete/back) returns via reloading paths")
    back_body = fn_body(uf, "void files_back(void)")
    check("set_dir(up);" in back_body and "shell_return();" in back_body and
          "set_dir_body" not in back_body,
          "files_back(): up goes through set_dir() (reload + redraw)")
    # lane: refresh after delete/rename must reflect new fs usage
    check("reload();" not in fn_body(uf, "void files_redraw(void)"),
          "files_redraw() uses the cache (no flash scan)")


# ---------------------------------------- E. RF tone + mic + I2S pin rules
PURE_RF_MIC = r'''
#include <stdio.h>
#include <stdint.h>
#include "rf_tone.h"
#include "mic_input.h"
static int fails;
static void expect(int cond, const char *name)
{
    printf("%s %s\n", name, cond ? "OK" : "FAIL");
    if (!cond) fails++;
}
int main(void)
{
    expect(rf_tone_pin_allowed(11) && rf_tone_pin_allowed(12) &&
           rf_tone_pin_allowed(13) && rf_tone_pin_allowed(14), "RF_PINS_11_14");
    expect(!rf_tone_pin_allowed(10) && !rf_tone_pin_allowed(15) &&
           !rf_tone_pin_allowed(22) && !rf_tone_pin_allowed(0), "RF_PINS_REJECT");
    expect(rf_tone_carrier_ok(100000) && rf_tone_carrier_ok(200000) &&
           rf_tone_carrier_ok(1000000) && rf_tone_carrier_ok(26100000) &&
           rf_tone_carrier_ok(30000000), "RF_CARRIER_OK");
    expect(!rf_tone_carrier_ok(99999) && !rf_tone_carrier_ok(30000001) &&
           !rf_tone_carrier_ok(0), "RF_CARRIER_REJECT");
    expect(rf_tone_carrier_default(0) == 200000u &&
           rf_tone_carrier_default(1000000) == 1000000u, "RF_CARRIER_DEFAULT_LW200K");
    expect(rf_tone_duty_bits(200000, 80000000) == 8, "RF_BITS_200K_8");
    expect(rf_tone_duty_bits(153000, 80000000) == 9, "RF_BITS_153K_9");
    expect(rf_tone_duty_bits(1000000, 80000000) == 6, "RF_BITS_1M_6");
    expect(rf_tone_duty_bits(10000000, 80000000) == 3, "RF_BITS_10M_3");
    expect(rf_tone_duty_bits(26100000, 80000000) == 1, "RF_BITS_26M1_1");
    expect(rf_tone_duty_bits(50000, 80000000) == 10, "RF_BITS_50K_10");
    expect(rf_tone_duty_bits(40000000, 80000000) == 1, "RF_BITS_40M_1");
    expect(rf_tone_duty_bits(80000000, 80000000) == 0, "RF_BITS_TOO_HIGH");
    expect(rf_note_ok(0, 1) && rf_note_ok(440, 60000) && rf_note_ok(20000, 100),
           "RF_NOTE_OK");
    expect(!rf_note_ok(20001, 100) && !rf_note_ok(440, 0) &&
           !rf_note_ok(440, 60001), "RF_NOTE_REJECT");
    rf_note_t notes[RF_TONE_MAX_NOTES];
    for (int i = 0; i < RF_TONE_MAX_NOTES; ++i) {
        notes[i].hz = 440; notes[i].ms = 1000;
    }
    expect(rf_notes_ok(notes, 1) && rf_notes_ok(notes, RF_TONE_MAX_NOTES),
           "RF_NOTES_OK");
    expect(!rf_notes_ok(notes, 0) && !rf_notes_ok(notes, RF_TONE_MAX_NOTES + 1),
           "RF_NOTES_COUNT");
    for (int i = 0; i < 20; ++i) notes[i].ms = 60000;   /* 1.2M ms > 600k cap */
    expect(!rf_notes_ok(notes, 20), "RF_NOTES_TOTAL_CAP");

    /* OOK (AM) audio pitch gate: half period in microseconds */
    expect(rf_tone_ook_hz(0) == 0 && rf_tone_ook_hz(440) == 440 &&
           rf_tone_ook_hz(880) == 880 && rf_tone_ook_hz(5000) == 5000,
           "RF_OOK_HZ_PASS");
    expect(rf_tone_ook_hz(5) == 20 && rf_tone_ook_hz(20000) == 5000,
           "RF_OOK_HZ_CLAMP");
    expect(rf_tone_ook_half_us(440) == 1136 && rf_tone_ook_half_us(880) == 568 &&
           rf_tone_ook_half_us(440) != rf_tone_ook_half_us(880),
           "RF_OOK_HALF_440_880");
    expect(rf_tone_ook_half_us(100) == 5000 && rf_tone_ook_half_us(5000) == 100 &&
           rf_tone_ook_half_us(20000) == 100 && rf_tone_ook_half_us(5) == 25000 &&
           rf_tone_ook_half_us(0) == 0, "RF_OOK_HALF_CLAMP");

    expect(mic_gpio_allowed(11) && mic_gpio_allowed(14) &&
           !mic_gpio_allowed(10) && !mic_gpio_allowed(15) &&
           !mic_gpio_allowed(26), "MIC_PINS_11_14");
    expect(mic_pins_ok(11, 12, 13) && mic_pins_ok(12, 13, 11), "MIC_PINS_OK");
    expect(!mic_pins_ok(11, 11, 13) && !mic_pins_ok(11, 12, 12) &&
           !mic_pins_ok(10, 12, 13) && !mic_pins_ok(11, 12, 15) &&
           !mic_pins_ok(26, 27, 28), "MIC_PINS_REJECT");
    expect(mic_rate_ok(8000) && mic_rate_ok(16000) && mic_rate_ok(48000) &&
           !mic_rate_ok(7999) && !mic_rate_ok(48001), "MIC_RATE_RANGE");
    expect(mic_level_scale(0) == 0 && mic_level_scale(-5) == 0 &&
           mic_level_scale(32768) == 1000 && mic_level_scale(99999) == 1000 &&
           mic_level_scale(32767) == 999 && mic_level_scale(16384) == 500,
           "MIC_LEVEL_SCALE");

    /* I2S reserved: internal flash 26..32 + PSRAM 33..37 */
    int flash_bad = 0;
    for (int p = 26; p <= 32; ++p) {
        if (!audio_i2s_pin_reserved(p)) flash_bad = 1;
    }
    expect(!flash_bad, "I2S_RESERVED_FLASH_26_32");
    int psram_bad = 0;
    for (int p = 33; p <= 37; ++p) {
        if (!audio_i2s_pin_reserved(p)) psram_bad = 1;
    }
    expect(!psram_bad, "I2S_RESERVED_PSRAM_33_37");
    expect(!audio_i2s_pin_reserved(11) && !audio_i2s_pin_reserved(12) &&
           !audio_i2s_pin_reserved(13) && !audio_i2s_pin_reserved(14),
           "I2S_PINS_11_14_FREE");
    char err[64];
    expect(!audio_i2s_config_check(26, 27, 28, err, sizeof(err)) &&
           !audio_i2s_config_check(11, 12, 32, err, sizeof(err)) &&
           audio_i2s_config_check(11, 12, 13, err, sizeof(err)),
           "I2S_CONFIG_REJECTS_FLASH");
    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


RF_STATE_HEAD = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdarg.h>
#include "rf_tone.h"
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
typedef int *SemaphoreHandle_t;
#define portMAX_DELAY 0xFFFFFFFFu
static int g_sem = 1;
static SemaphoreHandle_t xSemaphoreCreateMutex(void) { return &g_sem; }
static int xSemaphoreTake(SemaphoreHandle_t s, unsigned t) { (void)s; (void)t; return 1; }
static int xSemaphoreGive(SemaphoreHandle_t s) { (void)s; return 1; }

typedef int ledc_mode_t;
typedef int ledc_timer_t;
typedef int ledc_channel_t;
typedef int ledc_timer_bit_t;
typedef int ledc_intr_type_t;
typedef int ledc_sleep_mode_t;
typedef int ledc_clk_cfg_t;
#define LEDC_LOW_SPEED_MODE 0
#define LEDC_TIMER_0 0
#define LEDC_CHANNEL_0 0
#define LEDC_TIMER_1 1
#define LEDC_CHANNEL_1 1
#define LEDC_USE_APB_CLK 0
#define LEDC_INTR_DISABLE 0
#define LEDC_SLEEP_MODE_NO_ALIVE_NO_PD 0
typedef struct {
    ledc_mode_t speed_mode;
    ledc_timer_bit_t duty_resolution;
    ledc_timer_t timer_num;
    unsigned freq_hz;
    ledc_clk_cfg_t clk_cfg;
} ledc_timer_config_t;
typedef struct {
    int gpio_num;
    ledc_mode_t speed_mode;
    ledc_channel_t channel;
    ledc_intr_type_t intr_type;
    ledc_timer_t timer_sel;
    unsigned duty;
    int hpoint;
    ledc_sleep_mode_t sleep_mode;
    struct { unsigned output_invert : 1; } flags;
} ledc_channel_config_t;
typedef int gpio_num_t;
typedef int gpio_mode_t;
typedef int gpio_pullup_t;
typedef int gpio_pulldown_t;
typedef struct {
    uint64_t pin_bit_mask;
    gpio_mode_t mode;
    gpio_pullup_t pull_up_en;
    gpio_pulldown_t pull_down_en;
    ledc_intr_type_t intr_type;
} gpio_config_t;
#define GPIO_MODE_INPUT 1
#define GPIO_PULLUP_DISABLE 0
#define GPIO_PULLDOWN_DISABLE 0
#define GPIO_INTR_DISABLE 0

static int g_timer_freq, g_timer_bits, g_chan_gpio, g_duty, g_duty_updates;
static int g_timer_num, g_chan_ch, g_chan_timer;
static int g_ledc_stop, g_gpio_calls, g_gpio_mode, g_gpio_pin;
static esp_err_t ledc_timer_config(const ledc_timer_config_t *t) {
    g_timer_freq = (int)t->freq_hz; g_timer_bits = (int)t->duty_resolution;
    g_timer_num = (int)t->timer_num; return ESP_OK;
}
static esp_err_t ledc_channel_config(const ledc_channel_config_t *c) {
    g_chan_gpio = c->gpio_num; g_chan_ch = (int)c->channel;
    g_chan_timer = (int)c->timer_sel; return ESP_OK;
}
static esp_err_t ledc_set_duty(ledc_mode_t m, ledc_channel_t ch, unsigned d) {
    (void)m; (void)ch; g_duty = (int)d; return ESP_OK;
}
static esp_err_t ledc_update_duty(ledc_mode_t m, ledc_channel_t ch) {
    (void)m; (void)ch; g_duty_updates++; return ESP_OK;
}
static esp_err_t ledc_stop(ledc_mode_t m, ledc_channel_t ch, unsigned idle) {
    (void)m; (void)ch; (void)idle; g_ledc_stop++; return ESP_OK;
}
static esp_err_t gpio_config(const gpio_config_t *c) {
    g_gpio_calls++;
    g_gpio_mode = c->mode;
    for (int i = 0; i < 64; ++i) if (c->pin_bit_mask & (1ULL << i)) g_gpio_pin = i;
    return ESP_OK;
}

typedef void (*esp_timer_cb_t)(void *);
#define ESP_TIMER_TASK 0
typedef struct TimerS { esp_timer_cb_t cb; void *arg; int live; } *esp_timer_handle_t;
typedef struct { esp_timer_cb_t callback; void *arg; int dispatch_method; const char *name; } esp_timer_create_args_t;
static struct TimerS g_t[4];
static int g_nt;
static unsigned long long g_last_us;
static int g_start_calls, g_stop_calls;
static esp_err_t esp_timer_create(const esp_timer_create_args_t *a, esp_timer_handle_t *h) {
    g_t[g_nt].cb = a->callback; g_t[g_nt].arg = a->arg; g_t[g_nt].live = 1;
    *h = &g_t[g_nt++];
    return ESP_OK;
}
static esp_err_t esp_timer_start_once(esp_timer_handle_t h, uint64_t us) {
    (void)h; g_last_us = us; g_start_calls++; return ESP_OK;
}
static esp_err_t esp_timer_stop(esp_timer_handle_t h) { (void)h; g_stop_calls++; return ESP_OK; }
static esp_err_t esp_timer_delete(esp_timer_handle_t h) { h->live = 0; return ESP_OK; }
#define ESP_LOGI(tag, fmt, ...) do { (void)(tag); } while (0)
#define ESP_LOGW(tag, fmt, ...) do { (void)(tag); } while (0)

static int g_busy_tx = -1, g_busy_mic = -1;
static int audio_stream_pin_busy(int pin) { return pin == g_busy_tx; }
static int mic_input_pin_busy(int pin) { return pin == g_busy_mic; }

/* --- gptimer + gpio_ll stubs (1 MHz OOK audio-pitch gate) --- */
#define IRAM_ATTR
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(m) do { (void)(m); } while (0)
#define portEXIT_CRITICAL(m) do { (void)(m); } while (0)
#define portENTER_CRITICAL_ISR(m) do { (void)(m); } while (0)
#define portEXIT_CRITICAL_ISR(m) do { (void)(m); } while (0)

typedef struct gpio_dev_stub { int dummy; } gpio_dev_t;
static gpio_dev_t g_gpio_hw;
#define GPIO_LL_GET_HW(n) ((gpio_dev_t *)&g_gpio_hw)
static int g_oen_ctrl_calls, g_oen_sel_pin = -1, g_oen_inv = -1, g_oen_by_periph = -1;
static int g_oe = -1, g_oe_pin = -1, g_oe_enables, g_oe_disables;
static void gpio_ll_set_output_enable_ctrl(gpio_dev_t *hw, uint8_t pin,
                                           bool ctrl_by_periph, bool oen_inv)
{
    (void)hw;
    g_oen_ctrl_calls++;
    g_oen_sel_pin = pin;
    g_oen_by_periph = ctrl_by_periph ? 1 : 0;
    g_oen_inv = oen_inv ? 1 : 0;
}
static void gpio_ll_output_enable(gpio_dev_t *hw, uint32_t pin)
{
    (void)hw;
    g_oe = 1;
    g_oe_pin = (int)pin;
    g_oe_enables++;
}
static void gpio_ll_output_disable(gpio_dev_t *hw, uint32_t pin)
{
    (void)hw;
    g_oe = 0;
    g_oe_pin = (int)pin;
    g_oe_disables++;
}

typedef int gptimer_clock_source_t;
typedef int gptimer_count_direction_t;
#define GPTIMER_CLK_SRC_DEFAULT 0
#define GPTIMER_COUNT_UP 0
typedef struct gptimer_stub_s gptimer_t;
typedef gptimer_t *gptimer_handle_t;
typedef struct {
    uint64_t count_value;
    uint64_t alarm_value;
} gptimer_alarm_event_data_t;
typedef bool (*gptimer_alarm_cb_t)(gptimer_handle_t timer,
                                   const gptimer_alarm_event_data_t *edata,
                                   void *user_ctx);
typedef struct {
    gptimer_clock_source_t clk_src;
    gptimer_count_direction_t direction;
    uint32_t resolution_hz;
    int intr_priority;
    struct { uint32_t intr_shared: 1; uint32_t allow_pd: 1; uint32_t backup_before_sleep: 1; } flags;
} gptimer_config_t;
typedef struct {
    gptimer_alarm_cb_t on_alarm;
} gptimer_event_callbacks_t;
typedef struct {
    uint64_t alarm_count;
    uint64_t reload_count;
    struct { uint32_t auto_reload_on_alarm: 1; } flags;
} gptimer_alarm_config_t;
struct gptimer_stub_s {
    int live, enabled, running;
    int resolution;
    uint64_t alarm_count, reload_count, raw_count;
    int auto_reload;
    gptimer_alarm_cb_t cb;
};
static struct gptimer_stub_s g_gt;
static gptimer_handle_t g_gt_h;
static int g_gt_new, g_gt_del, g_gt_enable_calls, g_gt_disable_calls;
static int g_gt_start_calls, g_gt_stop_calls;
static esp_err_t gptimer_new_timer(const gptimer_config_t *c, gptimer_handle_t *ret)
{
    memset(&g_gt, 0, sizeof(g_gt));
    g_gt.live = 1;
    g_gt.resolution = (int)c->resolution_hz;
    g_gt_h = &g_gt;
    *ret = g_gt_h;
    g_gt_new++;
    return ESP_OK;
}
static esp_err_t gptimer_register_event_callbacks(gptimer_handle_t t,
        const gptimer_event_callbacks_t *cbs, void *ud)
{
    (void)ud;
    if (!t || !t->live || t->enabled || t->running) return -1;
    t->cb = cbs->on_alarm;
    return ESP_OK;
}
static esp_err_t gptimer_enable(gptimer_handle_t t)
{
    if (!t || !t->live || t->enabled || t->running) return -1;
    t->enabled = 1;
    g_gt_enable_calls++;
    return ESP_OK;
}
static esp_err_t gptimer_disable(gptimer_handle_t t)
{
    if (!t || !t->live || !t->enabled || t->running) return -1;
    t->enabled = 0;
    g_gt_disable_calls++;
    return ESP_OK;
}
static esp_err_t gptimer_start(gptimer_handle_t t)
{
    if (!t || !t->live || !t->enabled) return -1;
    t->running = 1;
    g_gt_start_calls++;
    return ESP_OK;
}
static esp_err_t gptimer_stop(gptimer_handle_t t)
{
    if (!t || !t->live || !t->enabled) return -1;
    t->running = 0;
    g_gt_stop_calls++;
    return ESP_OK;
}
static esp_err_t gptimer_set_raw_count(gptimer_handle_t t, uint64_t v)
{
    if (!t || !t->live) return -1;
    t->raw_count = v;
    return ESP_OK;
}
static esp_err_t gptimer_set_alarm_action(gptimer_handle_t t,
        const gptimer_alarm_config_t *c)
{
    if (!t || !t->live) return -1;
    if (c && c->flags.auto_reload_on_alarm && c->alarm_count == c->reload_count) return -1;
    t->alarm_count = c ? c->alarm_count : 0;
    t->reload_count = c ? c->reload_count : 0;
    t->auto_reload = c ? (int)c->flags.auto_reload_on_alarm : 0;
    return ESP_OK;
}
static esp_err_t gptimer_del_timer(gptimer_handle_t t)
{
    if (!t || !t->live || t->enabled || t->running) return -1;
    t->live = 0;
    g_gt_del++;
    return ESP_OK;
}
static void fire_ook_alarm(void)
{
    if (g_gt.cb) {
        gptimer_alarm_event_data_t ed;
        memset(&ed, 0, sizeof(ed));
        g_gt.cb(g_gt_h, &ed, NULL);
    }
}
'''

RF_STATE_TAIL = r'''
static int fails;
static void expect(int cond, const char *name)
{
    printf("%s %s\n", name, cond ? "OK" : "FAIL");
    if (!cond) fails++;
}
static void fire_timer(void)
{
    if (g_nt > 0 && g_t[0].cb) g_t[0].cb(g_t[0].arg);
}
int main(void)
{
    char err[64];
    err[0] = 0;
    expect(!rf_tone_active() && rf_tone_active_pin() == -1, "R_OFF_DEFAULT");
    expect(rf_tone_free_pin() == 11, "R_FREE_PIN_11");
    g_busy_tx = 11; g_busy_mic = 12;
    expect(rf_tone_free_pin() == 13, "R_FREE_PIN_SKIPS_BUSY_TX_MIC");
    g_busy_tx = -1; g_busy_mic = -1;

    expect(!rf_tone_tone(440, 100, 15, 200000, err, sizeof(err)) &&
           strstr(err, "pin must be 11..14"), "R_BAD_PIN");
    expect(!rf_tone_tone(440, 100, 10, 200000, err, sizeof(err)), "R_BAD_PIN_10");
    expect(!rf_tone_tone(440, 100, 38, 200000, err, sizeof(err)) &&
           strstr(err, "pin must be 11..14") && g_gpio_calls == 0,
           "R_BL_PIN_38_REJECTED");
    expect(!rf_tone_tone(20001, 100, 11, 200000, err, sizeof(err)), "R_BAD_HZ");
    expect(!rf_tone_tone(440, 0, 11, 200000, err, sizeof(err)), "R_BAD_MS");
    expect(!rf_tone_tone(440, 100, 11, 99999, err, sizeof(err)) &&
           strstr(err, "out of range"), "R_BAD_CARRIER_LOW");
    expect(!rf_tone_tone(440, 100, 11, 30000001, err, sizeof(err)), "R_BAD_CARRIER_HIGH");
    g_busy_tx = 11;
    expect(!rf_tone_tone(440, 100, 11, 200000, err, sizeof(err)) &&
           strstr(err, "I2S TX"), "R_REJECT_TX_PIN");
    g_busy_tx = -1;
    g_busy_mic = 12;
    expect(!rf_tone_tone(440, 100, 12, 200000, err, sizeof(err)) &&
           strstr(err, "I2S mic"), "R_REJECT_MIC_PIN");
    g_busy_mic = -1;
    expect(!rf_tone_active() && g_gt_new == 0, "R_NO_STATE_AFTER_REJECTS");

    /* start: LW 200 kHz on GPIO 11, 440 Hz OOK gate for 100 ms */
    expect(rf_tone_tone(440, 100, 11, 200000, err, sizeof(err)), "R_START_OK");
    expect(rf_tone_active() && rf_tone_active_pin() == 11 &&
           rf_tone_pin_busy(11) && !rf_tone_pin_busy(12), "R_ACTIVE_STATE");
    expect(g_timer_freq == 200000 && g_timer_bits == 8 && g_chan_gpio == 11,
           "R_LEDC_LW200K_8BIT");
    expect(g_timer_num == LEDC_TIMER_1 && g_chan_ch == LEDC_CHANNEL_1 &&
           g_chan_timer == LEDC_TIMER_1, "R_LEDC_TIMER_CH_INDEPENDENT");
    expect(g_duty == 128 && g_start_calls == 1 && g_last_us == 100000ULL,
           "R_FIRST_NOTE_GATED_50PCT_100MS");
    expect(g_gt_new == 1 && g_gt_h && g_gt.resolution == 1000000 &&
           g_gt.enabled == 1 && g_gt.running == 1 &&
           g_gt.alarm_count == 1136 && g_gt.reload_count == 0 &&
           g_gt.auto_reload == 1 && g_gt.cb != NULL,
           "R_OOK_GPTIMER_440HZ_1136US");
    expect(g_oen_ctrl_calls == 1 && g_oen_sel_pin == 11 &&
           g_oen_by_periph == 0 && g_oen_inv == 0,
           "R_OOK_OEN_SEL_GPIO_ENABLE");
    expect(g_oe == 1 && g_oe_pin == 11, "R_OOK_FIRST_HALF_ON");
    /* the alarm fires every half period: pad OE toggles off, then on */
    fire_ook_alarm();
    expect(g_oe == 0, "R_OOK_ALARM_OFF_HALF");
    fire_ook_alarm();
    expect(g_oe == 1, "R_OOK_ALARM_ON_HALF");
    expect(g_gt.alarm_count == 1136 && g_gt.running == 1, "R_OOK_ALARM_PERIOD_KEPT");

    /* another pin while active is refused */
    expect(!rf_tone_tone(440, 100, 13, 200000, err, sizeof(err)) &&
           strstr(err, "busy on GPIO 11"), "R_BUSY_OTHER_PIN");

    /* retune carrier on the same pin: 1 MHz -> 6 bits, 32 duty; 1000 Hz note */
    expect(rf_tone_tone(1000, 50, 11, 1000000, err, sizeof(err)), "R_RETUNE_OK");
    expect(g_timer_freq == 1000000 && g_timer_bits == 6 && g_duty == 32 &&
           g_ledc_stop >= 1, "R_RETUNE_1M_6BIT");
    expect(g_gt.alarm_count == 500 && g_gt.running == 1 && g_oe == 1 &&
           g_oen_ctrl_calls == 2 && g_oen_sel_pin == 11,
           "R_RETUNE_OOK_1000HZ_500US");

    /* timer callback ends the single-note sequence -> auto release */
    fire_timer();
    expect(!rf_tone_active() && rf_tone_active_pin() == -1, "R_AUTO_RELEASE_AFTER_NOTE");
    expect(g_duty == 0 && g_ledc_stop >= 2 && g_gpio_mode == GPIO_MODE_INPUT &&
           g_gpio_pin == 11, "R_RELEASE_LEDC_STOP_AND_GPIO_INPUT");
    expect(g_gt.running == 0 && g_gt.enabled == 0 && g_oe == 0 && g_gt.live == 1,
           "R_RELEASE_OOK_STOP_DISABLE_GATE_OFF");

    /* 3-note melody: on(440), rest, on(880) -> release */
    rf_note_t notes[3] = { {440, 50}, {0, 30}, {880, 40} };
    g_start_calls = 0;
    expect(rf_tone_play(notes, 3, 14, 2000000, err, sizeof(err)), "R_PLAY_OK");
    expect(g_chan_gpio == 14 && g_timer_freq == 2000000 && g_timer_bits == 5 &&
           g_duty == 16, "R_PLAY_FIRST_NOTE");
    expect(g_gt.alarm_count == 1136 && g_gt.running == 1 && g_oe == 1 &&
           g_gt.enabled == 1, "R_PLAY_FIRST_OOK_440HZ");
    fire_timer();       /* -> rest (hz 0) */
    expect(g_duty == 0 && rf_tone_active() && g_gt.running == 0 && g_oe == 0,
           "R_PLAY_REST_GATES_OFF");
    fire_timer();       /* -> third note (880) */
    expect(g_duty == 16 && rf_tone_active(), "R_PLAY_THIRD_ON");
    expect(g_gt.alarm_count == 568 && g_gt.running == 1 && g_oe == 1 &&
           g_gt.alarm_count == rf_tone_ook_half_us(880),
           "R_PLAY_THIRD_OOK_880HZ_568US");
    fire_timer();       /* -> finished, auto release */
    expect(!rf_tone_active() && g_gpio_mode == GPIO_MODE_INPUT &&
           g_gt.running == 0 && g_gt.enabled == 0 && g_oe == 0,
           "R_PLAY_FINISH_RELEASE");

    /* bad melody rejected without touching state */
    rf_note_t bad[2] = { {440, 100}, {30000, 100} };
    expect(!rf_tone_play(bad, 2, 11, 200000, err, sizeof(err)), "R_PLAY_BAD_NOTE");

    /* clamp: pitch above 5 kHz is capped to 5000 Hz; below 20 Hz to 20 Hz */
    expect(rf_tone_tone(20000, 20, 11, 200000, err, sizeof(err)) &&
           g_gt.alarm_count == 100, "R_OOK_CLAMP_HIGH_5000HZ");
    rf_tone_stop();
    expect(rf_tone_tone(5, 20, 11, 200000, err, sizeof(err)) &&
           g_gt.alarm_count == 25000, "R_OOK_CLAMP_LOW_20HZ");
    rf_tone_stop();

    /* manual stop releases the active carrier */
    expect(rf_tone_tone(660, 500, 12, 26100000, err, sizeof(err)), "R_START_26M1_OK");
    expect(g_timer_freq == 26100000 && g_timer_bits == 1, "R_LEDC_26M1_1BIT");
    expect(g_gt.alarm_count == 758 && g_gt.running == 1, "R_OOK_660HZ_758US");
    int stops_before = g_ledc_stop;
    rf_tone_stop();
    expect(!rf_tone_active() && g_ledc_stop == stops_before + 1 &&
           g_gpio_pin == 12 && g_gpio_mode == GPIO_MODE_INPUT, "R_STOP_RELEASES");
    expect(g_gt.running == 0 && g_gt.enabled == 0 && g_oe == 0, "R_STOP_OOK_OFF");
    /* a stale alarm after stop must not re-enable the pad */
    fire_ook_alarm();
    expect(g_oe == 0, "R_OOK_STALE_ALARM_IGNORED");
    rf_tone_stop();
    expect(!rf_tone_active(), "R_STOP_IDEMPOTENT");

    /* cleanup deletes both timers (esp_timer + gptimer) */
    expect(rf_tone_tone(440, 500, 13, 200000, err, sizeof(err)), "R_START_PRE_CLEANUP");
    expect(g_t[0].live == 1 && g_gt.live == 1 && g_gt.enabled == 1, "R_TIMER_LIVE");
    rf_tone_cleanup();
    expect(!rf_tone_active() && g_t[0].live == 0, "R_CLEANUP_DELETES_TIMER");
    expect(g_gt.live == 0 && g_gt_del == 1, "R_CLEANUP_DELETES_GPTIMER");
    rf_tone_cleanup();
    expect(g_t[0].live == 0 && g_gt_del == 1, "R_CLEANUP_IDEMPOTENT");

    printf("fails=%d\n", fails);
    return fails ? 1 : 0;
}
'''


def test_rf_mic():
    print("[5] RF tone + I2S mic: pure rules, RF state machine, cleanup")
    zig = zig_path()
    if not zig:
        check(False, "zig cc unavailable")
        return
    with tempfile.TemporaryDirectory() as td:
        o, err = run_harness(zig, "rfmic", PURE_RF_MIC, td)
        check(o is not None, "rf/mic pure harness compiles %s" % err[:200])
        if o:
            lines = o.stdout.splitlines()
            check(o.returncode == 0 and " FAIL" not in o.stdout,
                  "rf/mic pure harness: all checks pass")
            for tag in ("RF_PINS_11_14", "RF_CARRIER_DEFAULT_LW200K",
                        "RF_BITS_200K_8", "RF_BITS_153K_9", "RF_BITS_1M_6",
                        "RF_BITS_10M_3", "RF_BITS_26M1_1", "RF_BITS_50K_10", "RF_BITS_TOO_HIGH",
                        "RF_NOTES_TOTAL_CAP", "RF_OOK_HZ_PASS", "RF_OOK_HZ_CLAMP",
                        "RF_OOK_HALF_440_880", "RF_OOK_HALF_CLAMP",
                        "MIC_PINS_11_14", "MIC_PINS_OK",
                        "MIC_PINS_REJECT", "MIC_RATE_RANGE", "MIC_LEVEL_SCALE",
                        "I2S_RESERVED_FLASH_26_32", "I2S_RESERVED_PSRAM_33_37",
                        "I2S_PINS_11_14_FREE", "I2S_CONFIG_REJECTS_FLASH"):
                check(tag + " OK" in lines, "rf/mic: " + tag)

        rt = read(os.path.join(MAIN, "rf_tone.c"))
        body = "\n".join(l for l in rt.splitlines()
                         if not l.strip().startswith("#include"))
        o2, err2 = run_harness(zig, "rfstate", RF_STATE_HEAD + body + RF_STATE_TAIL, td)
        check(o2 is not None, "RF state harness compiles %s" % err2[:300])
        if o2:
            lines2 = o2.stdout.splitlines()
            check(o2.returncode == 0 and " FAIL" not in o2.stdout,
                  "RF state harness: all checks pass")
            for tag in ("R_OFF_DEFAULT", "R_FREE_PIN_11", "R_BAD_PIN", "R_BAD_HZ",
                        "R_BAD_MS", "R_BAD_CARRIER_LOW", "R_BAD_CARRIER_HIGH",
                        "R_BL_PIN_38_REJECTED", "R_LEDC_TIMER_CH_INDEPENDENT",
                        "R_REJECT_TX_PIN", "R_REJECT_MIC_PIN", "R_START_OK",
                        "R_ACTIVE_STATE", "R_LEDC_LW200K_8BIT",
                        "R_FIRST_NOTE_GATED_50PCT_100MS", "R_BUSY_OTHER_PIN",
                        "R_RETUNE_1M_6BIT", "R_AUTO_RELEASE_AFTER_NOTE",
                        "R_RELEASE_LEDC_STOP_AND_GPIO_INPUT", "R_PLAY_OK",
                        "R_PLAY_REST_GATES_OFF", "R_PLAY_FINISH_RELEASE",
                        "R_PLAY_BAD_NOTE", "R_START_26M1_OK", "R_LEDC_26M1_1BIT",
                        "R_STOP_RELEASES", "R_STOP_IDEMPOTENT",
                        "R_NO_STATE_AFTER_REJECTS", "R_OOK_GPTIMER_440HZ_1136US",
                        "R_OOK_OEN_SEL_GPIO_ENABLE", "R_OOK_FIRST_HALF_ON",
                        "R_OOK_ALARM_OFF_HALF", "R_OOK_ALARM_ON_HALF",
                        "R_OOK_ALARM_PERIOD_KEPT", "R_RETUNE_OOK_1000HZ_500US",
                        "R_RELEASE_OOK_STOP_DISABLE_GATE_OFF", "R_PLAY_FIRST_OOK_440HZ",
                        "R_PLAY_THIRD_OOK_880HZ_568US", "R_OOK_CLAMP_HIGH_5000HZ",
                        "R_OOK_CLAMP_LOW_20HZ", "R_OOK_660HZ_758US", "R_STOP_OOK_OFF",
                        "R_OOK_STALE_ALARM_IGNORED", "R_CLEANUP_DELETES_GPTIMER",
                        "R_CLEANUP_DELETES_TIMER", "R_CLEANUP_IDEMPOTENT"):
                check(tag + " OK" in lines2, "RF state: " + tag)

    lm = read(os.path.join(MAIN, "lua_mr.c"))
    rf = read(os.path.join(MAIN, "rf_tone.c"))
    mic = read(os.path.join(MAIN, "mic_input.c"))
    ad = read(os.path.join(MAIN, "addons.c"))
    asc = read(os.path.join(MAIN, "audio_stream.c"))
    i2c = read(os.path.join(MAIN, "audio_i2s_config.h"))

    check("static const int s_gpio_allow[] = {11, 12, 13, 14};" in lm and
          "22, 23, 24, 25" not in lm.split("s_gpio_allow")[1][:80],
          "lua_mr: phantom GPIO 22..25 removed from gpio allow list")
    for name in ("rf_tone", "rf_play", "rf_stop", "mic_setup", "mic_level", "mic_stop"):
        check('{"%s", l_%s}' % (name, name) in lm, "mr.%s registered" % name)
    check('deny_root(L, "rf_tone")' in lm and 'deny_root(L, "rf_play")' in lm and
          'deny_root(L, "mic_setup")' in lm and 'deny_root(L, "mic_level")' in lm,
          "rf_tone/rf_play/mic_setup/mic_level are Root-only")
    check("rf_tone_free_pin()" in lm and "non-blocking" in rf.lower() or
          "esp_timer_start_once" in rf, "RF playback is asynchronous (esp_timer one-shot)")
    check("ledc_timer_config" in rf and "ledc_channel_config" in rf and
          "ledc_stop(RF_LEDC_MODE, RF_LEDC_CH, 0)" in rf and
          "GPIO_MODE_INPUT" in rf and "esp_timer_delete" in rf,
          "rf_tone.c: LEDC carrier + stop + GPIO input restore + timer delete")
    # OOK (AM) audio-pitch modulation: 1 MHz gptimer ISR keys the pad OE
    check("gptimer_new_timer" in rf and "gptimer_set_alarm_action" in rf and
          "gptimer_start" in rf and "gptimer_stop" in rf and
          "gptimer_enable" in rf and "gptimer_disable" in rf and
          "gptimer_del_timer" in rf and "gptimer_set_raw_count" in rf and
          "RF_OOK_RES_HZ  1000000u" in rf,
          "rf_tone.c: 1 MHz gptimer OOK gate lifecycle (new/start/stop/disable/del)")
    check("IRAM_ATTR" in rf and "portENTER_CRITICAL_ISR" in rf and
          "gpio_ll_output_enable" in rf and "gpio_ll_output_disable" in rf and
          "gpio_ll_set_output_enable_ctrl" in rf,
          "rf_tone.c: IRAM ISR toggles pad output-enable via gpio_ll (OEN_SEL=1)")
    isr_body = fn_body(rf, "static bool IRAM_ATTR rf_ook_alarm_cb")
    check(bool(isr_body) and "ESP_LOG" not in isr_body and
          "malloc" not in isr_body and "xSemaphore" not in isr_body and
          "ledc_" not in isr_body and "gptimer_stop(" not in isr_body and
          "gptimer_start(" not in isr_body and
          "gptimer_set_alarm_action(" not in isr_body and
          "gpio_ll_output_enable" in isr_body and
          "gpio_ll_output_disable" in isr_body,
          "rf_ook_alarm_cb ISR: register-only, no log/malloc/mutex/LEDC/API calls")
    check("esp_driver_gptimer" in read(os.path.join(MAIN, "CMakeLists.txt")),
          "main/CMakeLists.txt requires esp_driver_gptimer")
    # Regression: RF melody LEDC timer/channel must never match the backlight
    # LEDC timer/channel (display.cpp) — sharing them switched the backlight off.
    disp = read(os.path.join(V2, "components", "display", "display.cpp"))
    bl_t = re.search(r"#define\s+BL_LEDC_TIMER\s+(\w+)", disp)
    bl_c = re.search(r"#define\s+BL_LEDC_CHANNEL\s+(\w+)", disp)
    rf_t = re.search(r"#define\s+RF_LEDC_TIMER\s+(\w+)", rf)
    rf_c = re.search(r"#define\s+RF_LEDC_CH\s+(\w+)", rf)
    check(bool(bl_t and bl_c and rf_t and rf_c),
          "LEDC timer/channel macros found in display.cpp and rf_tone.c")
    if bl_t and bl_c and rf_t and rf_c:
        check(bl_t.group(1) == "LEDC_TIMER_0" and bl_c.group(1) == "LEDC_CHANNEL_0",
              "backlight stays on LEDC timer 0 / channel 0")
        check(rf_t.group(1) != bl_t.group(1) and rf_c.group(1) != bl_c.group(1),
              "rf_tone LEDC timer/channel distinct from backlight (%s / %s)" %
              (rf_t.group(1), rf_c.group(1)))
    rf_code = re.sub(r"/\*.*?\*/", "", rf, flags=re.S)
    rf_code = re.sub(r"//[^\n]*", "", rf_code)
    check("LEDC_TIMER_0" not in rf_code and "LEDC_CHANNEL_0" not in rf_code,
          "rf_tone.c never references backlight LEDC timer 0 / channel 0")
    rel = fn_body(rf_code, "static void rf_hw_release_locked(void)\n{")
    check("rf_tone_pin_allowed(s_pin)" in rel and
          ("38" not in rel and "BOARD_LCD_BL_GPIO" not in rel),
          "rf_hw_release_locked never restores/steers backlight GPIO 38")
    check("RF_TONE_CARRIER_DEFAULT  200000u" in read(os.path.join(MAIN, "rf_tone.h")),
          "RF default carrier is 200 kHz (LW)")
    check("i2s_channel_disable" in mic and "i2s_del_channel" in mic and
          "I2S_STD_SLOT_LEFT" in mic and "I2S_DATA_BIT_WIDTH_32BIT" in mic and
          "mic_input_stop" in mic, "mic_input.c: standalone RX channel + full release")
    check("UNVERIFIED" in mic or "unverified" in mic.lower(),
          "mic_input.c marks hardware-unverified")
    rest = fn_body(ad, "void addons_restore_system(void)")
    check("mic_input_stop();" in rest and "rf_tone_cleanup();" in rest,
          "addons_restore_system(): mic stop + RF cleanup")
    app = ad[ad.find("audio_stream_release();   /* 애드온"):]
    check("mic_input_stop();" in app[:400] and "rf_tone_cleanup();" in app[:400],
          "app_task done: mic/RF cleanup on every add-on exit")
    check("bool audio_stream_pin_busy(int pin)" in asc and
          "s_cfg_bclk >= 0" in asc and "s_tx && (pin == s_open_bclk" in asc,
          "audio_stream_pin_busy: configured or open TX pins block RF/mic")
    check("case 26: case 27: case 28: case 29: case 30: case 31: case 32:" in i2c,
          "audio_i2s_pin_reserved: internal flash GPIO 26..32 reserved")


# ------------------------------------------------ F. version / docs / hygiene
def test_version_docs_hygiene():
    print("[6] version 2.2.13, web UI links, docs, hygiene")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.13")' in cm and
          "project(foxclover VERSION 2.2.13)" in cm, "CMakeLists 2.2.13")
    wc = read(os.path.join(MAIN, "web.c"))
    wu = read(os.path.join(MAIN, "web_ui.h"))
    check('#define WEB_UI_VERSION "2.2.13"' in wc and
          "FoxClover 2.2.13 &middot; Layout Editor" in wc,
          "web.c version 2.2.13 + docs banner")
    check("<span class='fver'>2.2.13</span>" in wu and
          "<span class='k'>Version</span><span class='v'>2.2.13</span>" in wu,
          "web_ui.h shows 2.2.13")

    # links: /addon button in Add-ons tab and System > Links, netlify -> github.io
    check("href='/addon'" in wu and wu.count("href='/addon'") >= 2 and
          "Open /addon page" in wu, "web_ui.h: /addon shortcuts in Add-ons tab and Links")
    check("gnbd.github.io/FoxClover/" in wu and "gnbdatsmini.netlify.app" not in wu,
          "web_ui.h: guides link updated to gnbd.github.io/FoxClover/")
    check("Open /addon page" in wu and wu.find("tab-addons") < wu.find("Open /addon page"),
          "web_ui.h: Add-ons tab opens /addon")

    doc = read(os.path.join(DOCS, "lua-api.md"))
    doc_en = read(os.path.join(DOCS, "lua-api.en.md"))
    check(doc.startswith("# FoxClover v2.2.13") and
          doc_en.startswith("# FoxClover v2.2.13"), "lua-api docs titled v2.2.13")
    for tok in ("mr.web_poll()", "POST /addon/cmd", "2048 B", "8칸",
                "mr.rf_tone(", "mr.rf_play(", "mr.rf_stop()",
                "mr.mic_setup(", "mr.mic_level(", "mr.mic_stop()",
                "OOK", "gptimer", "5000 Hz",
                "실기기 미검증", "EXPERIMENTAL", "외부 안테나", "26~32",
                "ADDONS_MENU_MAX", "64개", "Auto-run", "Pin", ".autorun", ".pins"):
        check(tok in doc, "lua-api.md documents %s" % tok)
    for tok in ("mr.web_poll()", "POST /addon/cmd", "mr.rf_tone(", "mr.rf_play(",
                "mr.rf_stop()", "OOK", "gptimer", "5000 Hz",
                "mr.mic_setup(", "mr.mic_level(", "mr.mic_stop()",
                "UNVERIFIED ON HARDWARE", "26–32", "Auto-run", "Pin"):
        check(tok in doc_en, "lua-api.en.md documents %s" % tok)
    check("mr.gpio_mode(13" in doc and "mr.gpio_mode(22" not in doc,
          "lua-api.md GPIO example uses allowed 11..14 pins")

    cfg = read(os.path.join(V2, "sdkconfig"))
    check("# CONFIG_SECURE_BOOT is not set" in cfg and
          "# CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in cfg and
          "CONFIG_SECURE_BOOT=y" not in cfg,
          "Secure Boot / Flash Encryption OFF")
    check("LUA_32BITS=1" in read(os.path.join(V2, "components", "lua", "CMakeLists.txt")),
          "LUA_32BITS=1 kept")
    check("esp_driver_ledc" in read(os.path.join(MAIN, "CMakeLists.txt")) and
          '"rf_tone.c"' in read(os.path.join(MAIN, "CMakeLists.txt")) and
          '"mic_input.c"' in read(os.path.join(MAIN, "CMakeLists.txt")),
          "main/CMakeLists lists rf_tone.c, mic_input.c and esp_driver_ledc")

    # source hygiene (no real names / OS brands / agent traces)
    forbidden = ["배성진", "baeseongjin", "iOS", "One UI", "OpenAI", "Claude",
                 "ChatGPT", "Gemini", "Copilot", "BSOD"]
    files = [os.path.join(MAIN, f) for f in
             ("addons_prefs.h", "addons_sheet_layout.h", "rf_tone.c", "rf_tone.h",
              "mic_input.c", "mic_input.h", "addon_web.c", "addon_web.h",
              "addons.c", "addons.h", "lua_mr.c", "web.c", "web_ui.h",
              "audio_i2s_config.h", "audio_stream.c", "audio_stream.h",
              "main.c", "splash.c", "splash.h", "pages.c", "input.c", "keypad.c")]
    files += [os.path.join(UI, f) for f in
              ("ui_addons.c", "ui_addons.h", "ui_files.c", "ui_shell.c")]
    files += [os.path.join(DOCS, "lua-api.md"), os.path.join(DOCS, "lua-api.en.md")]
    hits = []
    for fp in files:
        t = read(fp)
        for b in forbidden:
            if b in t:
                hits.append((os.path.basename(fp), b))
    check(not hits, "no real-name / OS-brand leaks %s" % (hits[:4] or ""))
    ai = []
    for fp in files:
        for i, line in enumerate(open(fp, encoding="utf-8", errors="ignore"), 1):
            if re.search(r"\bAI\b|agent|Agent|Pickle|GPT-", line):
                if "FoxClover/2.2" in line or "foxclover/2.2" in line:
                    continue
                ai.append((os.path.basename(fp), i, line.strip()[:60]))
    check(not ai, "no AI/agent traces %s" % (ai[:3] or ""))


def main():
    test_addon_web_ring()
    test_addons_prefs()
    test_addons_ui()
    test_files_cache()
    test_rf_mic()
    test_version_docs_hygiene()
    print()
    if FAILS:
        print("FAILED: %d" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        sys.exit(1)
    print("ALL FOXCLOVER 2.2.13 CHECKS PASSED")


if __name__ == "__main__":
    main()
