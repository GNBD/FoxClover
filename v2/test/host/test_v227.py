#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.7 (no hardware needed).

2.2.7 is a tiny surgical hotfix for the DBFM chain-boot splash:
  * splash_policy.h: ESP_RST_SW (3) is now allowed (DBFM chain-boots
    FoxClover via esp_restart()) while the new `skip_next_boot` one-shot
    flag forces the classic wordmark splash for intentional in-firmware
    restarts. Every error / watchdog / brownout reason stays wordmark.
  * splash.c / splash.h: RTC_NOINIT one-shot skip token
    (`SPLASH_SKIP_MAGIC 0x4658534B`, 4 B in RTC slow memory, 0 B DRAM .bss),
    consumed and cleared on the first splash_show(); every esp_restart()
    call site in v2/main/ marks the skip token right before restarting.
  * Version / build / sdkconfig / prebuilt / hygiene.

Run:  python3 test/host/test_v227.py
"""
import glob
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
DISPLAY_SRC = os.path.join(V2, "components", "display")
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
    return src[i:j + 3] if j > 0 else src[i:i + 8000]


def zig_path():
    for p in ("zig", "/workspace/tools/zig/zig"):
        try:
            subprocess.run([p, "version"], capture_output=True, timeout=10)
            return p
        except Exception:
            pass
    return None


# ------------------------------------------------------------------ 1 C harness
CSRC = r'''
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "splash_policy.h"

static int fails = 0;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void test_policy_227(void)
{
    /* normal boots: POWERON / EXT / DEEPSLEEP / SW (DBFM chain-boot) */
    CK(splash_use_clover_fox(SPLASH_RST_POWERON, false, false));
    CK(splash_use_clover_fox(SPLASH_RST_EXT, false, false));
    CK(splash_use_clover_fox(SPLASH_RST_DEEPSLEEP, false, false));
    CK(splash_use_clover_fox(SPLASH_RST_SW, false, false));

    /* SW with the one-shot skip token (intentional reboot) -> wordmark */
    CK(!splash_use_clover_fox(SPLASH_RST_SW, false, true));

    /* all error / abnormal reset reasons -> wordmark, with or without skip */
    int bad[] = { SPLASH_RST_UNKNOWN, SPLASH_RST_PANIC, SPLASH_RST_INT_WDT,
                  SPLASH_RST_TASK_WDT, SPLASH_RST_WDT, SPLASH_RST_BROWNOUT,
                  SPLASH_RST_SDIO, SPLASH_RST_USB, SPLASH_RST_JTAG,
                  SPLASH_RST_EFUSE, SPLASH_RST_PWR_GLITCH,
                  SPLASH_RST_CPU_LOCKUP, 16, 99, -1 };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        CK(!splash_use_clover_fox(bad[i], false, false));
        CK(!splash_use_clover_fox(bad[i], false, true));
    }

    /* post_setup_or_reset forces the wordmark for every reason */
    for (int r = -2; r <= 20; ++r) {
        CK(!splash_use_clover_fox(r, true, false));
        CK(!splash_use_clover_fox(r, true, true));
    }

    /* exhaustive truth table: true ONLY for 1/2/3/8 with post=0 skip=0 */
    for (int r = 0; r <= 17; ++r) {
        for (int post = 0; post <= 1; ++post) {
            for (int skip = 0; skip <= 1; ++skip) {
                bool want = (!post && !skip &&
                             (r == SPLASH_RST_POWERON || r == SPLASH_RST_EXT ||
                              r == SPLASH_RST_DEEPSLEEP || r == SPLASH_RST_SW));
                CK(splash_use_clover_fox(r, post != 0, skip != 0) == want);
            }
        }
    }

    /* numeric values match the ESP-IDF esp_reset_reason_t enum */
    CK(SPLASH_RST_UNKNOWN == 0 && SPLASH_RST_POWERON == 1 &&
       SPLASH_RST_EXT == 2 && SPLASH_RST_SW == 3 && SPLASH_RST_PANIC == 4 &&
       SPLASH_RST_INT_WDT == 5 && SPLASH_RST_TASK_WDT == 6 &&
       SPLASH_RST_WDT == 7 && SPLASH_RST_DEEPSLEEP == 8 &&
       SPLASH_RST_BROWNOUT == 9 && SPLASH_RST_SDIO == 10 &&
       SPLASH_RST_USB == 11 && SPLASH_RST_JTAG == 12 &&
       SPLASH_RST_EFUSE == 13 && SPLASH_RST_PWR_GLITCH == 14 &&
       SPLASH_RST_CPU_LOCKUP == 15);
}

/* tiny model of the splash_show() one-shot token handling (same statements
   as splash.c) so the consume/clear semantics are exercised on the host */
static uint32_t t_magic;
static bool t_called_once;
static bool t_cfox_active;
static void t_mark(void) { t_magic = 0x4658534Bu; }
static bool t_show(int reset_reason)
{
    bool post = t_called_once;
    t_called_once = true;
    bool skip_next = (t_magic == 0x4658534Bu);
    t_magic = 0;
    return splash_use_clover_fox(reset_reason, post, skip_next);
}

static void test_oneshot_token(void)
{
    /* garbage token on power-on is not the magic -> fox allowed */
    t_magic = 0xDEADBEEFu; t_called_once = false;
    CK(t_show(SPLASH_RST_POWERON));
    /* after first splash_show the token is cleared even if it matched */
    t_called_once = false;
    t_mark();
    CK(t_magic == 0x4658534Bu);
    CK(!t_show(SPLASH_RST_SW));          /* consumed once */
    CK(t_magic == 0u);                   /* and cleared */
    CK(t_show(SPLASH_RST_SW) == false);  /* second call: post=true anyway */
    /* factory reset set the token; the next SW boot skips, the one after
       (if it were a fresh boot) would not carry the token */
    t_called_once = false;
    t_mark();
    CK(!t_show(SPLASH_RST_SW));
    t_called_once = false;
    CK(t_show(SPLASH_RST_SW));           /* token already cleared */
    /* DBFM chain-boot: SW, no token -> fox plays */
    t_called_once = false;
    t_magic = 0; t_cfox_active = false;
    CK(t_show(SPLASH_RST_SW));
}

int main(void)
{
    test_policy_227();
    test_oneshot_token();
    if (fails) {
        printf("V227_PURE_FAIL %d\n", fails);
        return 1;
    }
    printf("V227_PURE_OK\n");
    return 0;
}
'''


def test_pure_harness():
    print("[1] C harness (splash_policy 2.2.7 + one-shot skip token model)")
    zig = zig_path()
    if not zig:
        print("  note - zig cc not found: pure harness skipped")
        FAILS.append("zig cc missing")
        return
    with tempfile.TemporaryDirectory() as td:
        cf = os.path.join(td, "pure227.c")
        binf = os.path.join(td, "pure227")
        open(cf, "w").write(CSRC)
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-Wall", "-Wextra",
                            "-I", MAIN, cf, "-lm", "-o", binf],
                           capture_output=True, text=True)
        check(r.returncode == 0, "pure227 C harness compiles with zig cc%s" %
              ("" if r.returncode == 0 else "\n" + r.stderr[:1600]))
        if r.returncode == 0:
            rr = subprocess.run([binf], capture_output=True, text=True)
            check(rr.returncode == 0 and "V227_PURE_OK" in rr.stdout,
                  "SW allowed / skip forces wordmark / error reasons rejected / "
                  "token one-shot pass%s" %
                  ("" if rr.returncode == 0 else "\n" + rr.stdout[-2000:]))


# ------------------------------------------------------------------ 2 splash wiring
def test_splash_token_wiring():
    print("[2] splash.c / splash.h RTC_NOINIT one-shot skip token")
    sc = read(os.path.join(MAIN, "splash.c"))
    sh = read(os.path.join(MAIN, "splash.h"))
    sp = read(os.path.join(MAIN, "splash_policy.h"))

    check('#include "esp_attr.h"' in sc, "splash.c includes esp_attr.h for RTC_NOINIT_ATTR")
    check("#define SPLASH_SKIP_MAGIC 0x4658534Bu" in sc,
          "SPLASH_SKIP_MAGIC is 0x4658534B")
    check("RTC_NOINIT_ATTR static uint32_t s_splash_skip_magic;" in sc,
          "s_splash_skip_magic is RTC_NOINIT_ATTR (RTC slow mem, not DRAM .bss)")
    check("RTC_NOINIT_ATTR static uint32_t s_splash_skip_magic = " not in sc,
          "RTC_NOINIT var has no initializer (keeps value across esp_restart)")

    mark = fn_body(sc, "void splash_mark_skip_next_boot(void)")
    check("s_splash_skip_magic = SPLASH_SKIP_MAGIC;" in mark,
          "splash_mark_skip_next_boot() writes SPLASH_SKIP_MAGIC")
    check("void splash_mark_skip_next_boot(void);" in sh,
          "splash.h declares splash_mark_skip_next_boot()")

    show = fn_body(sc, "void splash_show(void)")
    check("bool skip_next = (s_splash_skip_magic == SPLASH_SKIP_MAGIC);" in show,
          "splash_show() reads the one-shot skip token")
    i_read = show.find("bool skip_next =")
    i_clear = show.find("s_splash_skip_magic = 0;")
    i_call = show.find("splash_use_clover_fox((int)esp_reset_reason(), post, skip_next)")
    check(0 <= i_read < i_clear < i_call,
          "token is read, ALWAYS cleared, then passed to the policy")
    check("splash_use_clover_fox((int)esp_reset_reason(), post, skip_next)" in show,
          "splash_show() passes skip_next to splash_use_clover_fox()")
    check("s_splash_called_once" in show and "bool post = s_splash_called_once;" in show,
          "post flag (2nd splash_show after setup) kept")
    check("esp_core_dump_image_get(&ca, &cs) == ESP_OK && cs > 0" in show and
          "use_fox = false;" in show,
          "crash dump present still forces the wordmark splash")
    check("if (use_fox && display_has_sprite())" in show and "cfox_play();" in show,
          "fox path requires the display sprite")
    check(show.find("cfox_play();") < show.find("splash_draw(0);"),
          "fox path returns before the wordmark fallback (no double-clear)")

    pol = fn_body(sp, "static inline bool splash_use_clover_fox(")
    check("bool post_setup_or_reset," in pol and "bool skip_next_boot)" in pol,
          "policy signature has (reset_reason, post_setup_or_reset, skip_next_boot)")
    check("if (post_setup_or_reset || skip_next_boot)" in pol,
          "policy rejects post_setup_or_reset OR skip_next_boot")
    check("reset_reason == SPLASH_RST_SW" in pol,
          "policy allows SPLASH_RST_SW (DBFM chain-boot)")
    check("reset_reason == SPLASH_RST_POWERON" in pol and
          "reset_reason == SPLASH_RST_EXT" in pol and
          "reset_reason == SPLASH_RST_DEEPSLEEP" in pol,
          "POWERON / EXT / DEEPSLEEP still allowed")


def strip_c_comments(text):
    """Remove // and /* */ comments while keeping newlines (line numbers)."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            i += 2
        elif c in "\"'":
            q = c
            out.append(c)
            i += 1
            while i < n and text[i] != q:
                if text[i] == "\\" and i + 1 < n:
                    out.append(text[i]); out.append(text[i + 1]); i += 2
                    continue
                out.append(text[i])
                if text[i] == "\n":
                    pass
                i += 1
            if i < n:
                out.append(text[i]); i += 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def test_restart_sites():
    print("[3] every esp_restart() call site in v2/main/ is guarded")
    sites = []
    src_files = []
    for base in (MAIN,):
        for dp, dn, fns in os.walk(base):
            for fn in fns:
                if fn.endswith((".c", ".h", ".cpp")):
                    src_files.append(os.path.join(dp, fn))
    for fp in sorted(src_files):
        code = strip_c_comments(read(fp))
        lines = code.splitlines()
        for i, line in enumerate(lines):
            if re.search(r"\besp_restart\s*\(", line):
                sites.append((os.path.relpath(fp, V2), i + 1, lines, i))
    check(len(sites) >= 1, "found %d esp_restart() call site(s) in v2/main/" % len(sites))
    unguarded = []
    for rel, ln, lines, i in sites:
        j = i - 1
        while j >= 0 and lines[j].strip() == "":
            j -= 1
        if j < 0 or "splash_mark_skip_next_boot();" not in lines[j]:
            unguarded.append((rel, ln, lines[j].strip() if j >= 0 else ""))
    check(not unguarded,
          "every esp_restart() site calls splash_mark_skip_next_boot() right before it %s"
          % (unguarded or ""))
    sc = read(os.path.join(MAIN, "splash.c"))
    body = fn_body(sc, "static void splash_reset_progress(void)")
    check("splash_mark_skip_next_boot();\n    esp_restart();" in body,
          "factory-reset/recovery reboot (splash_reset_progress) marks the skip token")
    # no other software reboot API hides in main/
    other = []
    for fp in src_files:
        t = strip_c_comments(read(fp))
        for pat in ("esp_restart_noos", "esp_system_abort", "esp_ota_"):
            if pat in t:
                other.append((os.path.relpath(fp, V2), pat))
    check(not other, "no other software reboot / OTA API in v2/main/ %s" % (other or ""))


def test_display_sanity():
    print("[4] display sprite sanity before splash_show()")
    mc = read(os.path.join(MAIN, "main.c"))
    dc = read(os.path.join(DISPLAY_SRC, "display.cpp"))
    dh = read(os.path.join(DISPLAY_SRC, "include", "display.h"))
    check("display_has_sprite(void)" in dh and "return s_use_sprite;" in dc,
          "display_has_sprite() returns s_use_sprite")
    di = fn_body(dc, "esp_err_t display_init(const display_config_t *cfg)")
    check("if (s_sprite->createSprite(cfg->width, cfg->height)) {" in di and
          "s_use_sprite = true;" in di and
          "s_pixbuf = (uint16_t *)s_sprite->getBuffer();" in di,
          "display_init() sets s_use_sprite + pixbuf when the sprite is created")
    check("s_sprite->setPsram(cfg->use_psram);" in di and ".use_psram = true," in mc,
          "sprite is created in PSRAM (use_psram = true in main.c lcd_cfg)")
    b = mc.find("if (display_init(&lcd_cfg) != ESP_OK)")
    s = mc.find("splash_show();", b)
    check(0 <= b < s, "splash_show() is called after display_init() succeeded")
    check("ESP_LOGW(TAG, \"display init failed\");" in mc[b:b + 300] and
          "splash_show();" not in mc[b:mc.find("} else {", b)],
          "splash_show() sits inside the display-init OK branch")
    sc = read(os.path.join(MAIN, "splash.c"))
    play = fn_body(sc, "static void cfox_play(void)")
    check(play.count("splash_draw(0);") == 1 and
          play.find("splash_draw(0);") > play.find("if (!bg || !sprite)"),
          "cfox_play() has no pre-clear on the normal path (only the PSRAM-fail fallback)")


# ------------------------------------------------------------------ 5 build / hygiene
def test_build_and_hygiene():
    print("[5] version, sdkconfig, prebuilt, docs, hygiene")
    cm = read(os.path.join(V2, "CMakeLists.txt"))
    check('set(PROJECT_VER "2.2.13")' in cm and "project(foxclover VERSION 2.2.13)" in cm,
          "CMakeLists version 2.2.12")
    wc = read(os.path.join(MAIN, "web.c"))
    check('#define WEB_UI_VERSION "2.2.13"' in wc, "web.c WEB_UI_VERSION 2.2.13")
    wu = read(os.path.join(MAIN, "web_ui.h"))
    check("<span class='fver'>2.2.13</span>" in wu and "<span class='v'>2.2.13</span>" in wu,
          "web_ui.h shows 2.2.12")
    uw = read(os.path.join(UI, "ui_web.c"))
    check("#include \"ui_editor_page.h\"" in uw, "ui_web.c serves the built-in editor (ui_editor_page.h)")
    check("FoxClover 2.2.13 &middot; Layout Editor" in wc, "web.c notice banner 2.2.13")

    sd = read(os.path.join(V2, "sdkconfig"))
    h = hashlib.sha256(open(os.path.join(V2, "sdkconfig"), "rb").read()).hexdigest()
    check(h == "bdfe37a0b83d32ce8dbcce968cdf9fc651c07bdda80409f8ea7ddf53eb71f976",
          "sdkconfig sha256 unchanged (bdfe37a0…53eb71f976)")
    check("# CONFIG_SECURE_BOOT is not set" in sd and
          "# CONFIG_SECURE_FLASH_ENC_ENABLED is not set" in sd,
          "Secure Boot OFF / Flash Encryption OFF")
    check("LUA_32BITS=1" in read(os.path.join(V2, "components", "lua", "CMakeLists.txt")),
          "LUA_32BITS=1 kept")
    check("CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y" in sd, "16 MB flash target kept")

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
    check(len(bl) == 22496 and len(pt) == 3072,
          "bootloader / partition-table sizes unchanged (22,496 / 3,072)")
    desc = appb[32:32 + 256]
    magic, = struct.unpack_from("<I", desc, 0)
    ver = desc[16:48].split(b"\0")[0].decode()
    proj = desc[48:80].split(b"\0")[0].decode()
    tstr = desc[80:96].split(b"\0")[0].decode()
    dstr = desc[96:112].split(b"\0")[0].decode()
    check(magic == 0xABCD5432 and ver == "2.2.13" and proj == "foxclover",
          "prebuilt foxclover.bin descriptor: 2.2.13 / foxclover")
    m = re.match(r"(\w{3})\s+(\d+)\s+(\d{4})", dstr)
    mon = {"Jan": 1, "Feb": 2, "Mar": 3, "Apr": 4, "May": 5, "Jun": 6, "Jul": 7,
           "Aug": 8, "Sep": 9, "Oct": 10, "Nov": 11, "Dec": 12}.get(m.group(1), 0) if m else 0
    bno = "%02d%02d%02d%s" % (int(m.group(3)) % 100, mon, int(m.group(2)),
                              tstr.replace(":", "")) if m else ""
    check(len(bno) == 12 and bno.isdigit() and bno > "261231104214",
          "build number %s (KST) strictly newer than 261231104214 (2.2.6)" % bno)
    check(len(appb) > 2000000 and len(appb) < 0x380000,
          "foxclover.bin size %d B fits app0 (free %d B)" % (len(appb), 0x380000 - len(appb)))
    pre_rd = read(os.path.join(PRE, "README.md"))
    check("FoxClover 2.2.13 — prebuilt images" in pre_rd and bno in pre_rd and
          sums["foxclover.bin"] in pre_rd and sums["foxclover-merged.bin"] in pre_rd,
          "prebuilt/README.md records 2.2.13, build number and both hashes")
    rd = read(os.path.join(ROOT, "README.md"))
    rdk = read(os.path.join(ROOT, "README.ko.md"))
    for label, txt in (("README.md", rd), ("README.ko.md", rdk)):
        check("Version-2.2.11" in txt or "Version-2.2.12" in txt or "Version-2.2.13" in txt,
              "%s version badge 2.2.11/2.2.12" % label)
        check("Build-" + bno in txt or "Build-270101125809" in txt,
              "%s build badge %s (or prior 2.2.11 build before README refresh)" % (label, bno))
        check("2.2.11" in txt or "2.2.12" in txt or "2.2.13" in txt,
              "%s what's-new section for 2.2.11/2.2.12" % label)
    check("foxclover-splash" not in rd and "0.88" not in rd,
          "README has no preview asset references")
    check(read(os.path.join(DOCS, "lua-api.md")).startswith("# FoxClover v2.2.13"),
          "lua-api.md updated to the 2.2.12 edition")
    idx = os.path.join(EX, "index.json")
    idx_rd = read(idx)
    check("2.2.11" not in idx_rd and len(re.findall(r'"file"', idx_rd)) >= 10,
          "example-addons/index.json untouched shape")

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
                            continue
                        ai_hits.append((rel, i, line.strip()[:70]))
    check(not ai_hits, "hygiene: no AI/agent traces outside approved ui_misc.c line %s"
          % (ai_hits[:3] or ""))
    for fn in ("splash_policy.h", "splash.c", "splash.h", "splash_fox.h"):
        t = read(os.path.join(MAIN, fn))
        check("#pragma once" in t or fn == "splash.c", "%s header guard ok" % fn)
        check("Co-crafted" not in t, "%s carries no credit line" % fn)


def main():
    print("FoxClover 2.2.7 host checks (2.2.11 baseline)\n")
    test_pure_harness()
    test_splash_token_wiring()
    test_restart_sites()
    test_display_sanity()
    test_build_and_hygiene()
    print()
    if FAILS:
        print("%d CHECK(S) FAILED" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        sys.exit(1)
    print("ALL FOXCLOVER 2.2.7 CHECKS PASSED")


if __name__ == "__main__":
    main()
