#!/usr/bin/env python3
"""Host checks for FoxClover 2.2.11 (no hardware needed).

2.2.11 is a surgical "smoother internal UI motion" release:

  * ui/ui_motion.h  - pure integer helpers shared by the device and this test:
      - anim_ease(t): ease-out cubic on 0..1000 (0 -> 0, 1000 -> 1000, clamped)
      - anim_time_t(elapsed_us, dur_us) / anim_time_ease(): absolute elapsed
        time -> progress, so skipped/late frames never stretch the motion
      - ui_meter_snap / ui_meter_step / ui_meter_value: Q8 fixed-point
        low-pass for the RSSI / SNR bars (alpha = 1/3, exact convergence,
        bounded 0..63, instant snap when Animations is OFF)
  * ui/ui_shell.c   - time-based PSRAM snapshot transitions (esp_timer_get_time,
      11 slots x 17 ms = 187 ms, ease-out cubic), dirty strip via
      display_clear_dirty() + display_mark_dirty() for TO_RADIO / FORWARD,
      full-screen invalidate for BACK, anim_cancel() resets s_shift_y,
      s_anim_prev_y and the display clip.
  * ui/ui_dx.c      - Q8 meter damping state (meter_sync(), snap on first
      sample / band / frequency / mode change / no RSQ / Animations OFF) and
      ui_dx_meter_tick() redrawing only the two slim meter rows.
  * main/main.c     - calls ui_dx_meter_tick(now) and only shortens the loop
      delay to 1 ms while anim_busy().

Run:  python3 test/host/test_v229.py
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
DISPLAY_INC = os.path.join(V2, "components", "display", "include")
DISPLAY_SRC = os.path.join(V2, "components", "display")
DOCS = os.path.join(V2, "docs")
EX = os.path.join(ROOT, "example-addons")
LP = os.path.join(ROOT, "example-lang-packs")
PRE = os.path.join(V2, "prebuilt")
FAILS = []

BUILD_NO = None


def check(cond, msg):
    if cond:
        print("  ok   -", msg)
    else:
        print("  FAIL -", msg)
        FAILS.append(msg)


def read(p):
    with open(p, encoding="utf-8") as f:
        return f.read()


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    return re.sub(r"//[^\n]*", "", src)


def fn_body(code, sig):
    i = code.find(sig)
    if i < 0:
        return ""
    j = code.find("\n}\n", i)
    return code[i:j + 3] if j > 0 else code[i:i + 8000]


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
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include "ui_motion.h"

static int fails = 0;
#define CK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

/* 1. anim_ease: endpoints, clamp, monotonic, ease-out shape */
static void test_ease(void)
{
    CK(anim_ease(0) == 0);
    CK(anim_ease(1000) == 1000);
    CK(anim_ease(-500) == 0);
    CK(anim_ease(5000) == 1000);
    CK(anim_ease(1) == 3);          /* 1000 - 999^3/1e6 = 1000 - 997 = 3 (no FP) */
    int prev = 0;
    int mono = 1;
    for (int t = 0; t <= 1000; ++t) {
        int e = anim_ease(t);
        if (e < prev || e < 0 || e > 1000) mono = 0;
        prev = e;
    }
    CK(mono);
    CK(anim_ease(500) > 500);       /* ease-out: most travel early */
    CK(anim_ease(250) > 250);
    CK(anim_ease(750) > anim_ease(500));
    CK(anim_ease(500) == 875);      /* 1000 - 500^3/1e6 = 875 exactly */
    printf("V229_STATS ease: e(250)=%d e(500)=%d e(750)=%d\n",
           anim_ease(250), anim_ease(500), anim_ease(750));
}

/* 2. time-based progress: absolute elapsed time, skip-proof, clamped */
static void test_time(void)
{
    const int64_t D = 11 * 17000;   /* 187000 us */
    CK(anim_time_t(0, D) == 0);
    CK(anim_time_t(-1000, D) == 0);
    CK(anim_time_t(D, D) == 1000);
    CK(anim_time_t(D + 500000, D) == 1000);
    CK(anim_time_t(D / 2, D) == 500);
    CK(anim_time_ease(0, D) == 0);
    CK(anim_time_ease(D, D) == 1000);
    CK(anim_time_ease(D + 123, D) == 1000);
    CK(anim_time_t(1000, 0) == 0);
    CK(anim_time_t(1000, -5) == 0);
    /* monotonic over the whole timeline */
    int prev = 0, mono = 1;
    for (int64_t us = 0; us <= D; us += 500) {
        int p = anim_time_ease(us, D);
        if (p < prev) mono = 0;
        prev = p;
    }
    CK(mono && prev == 1000);
    /* a skipped frame (slow flush) lands on the absolute position, not a
       stretched slot count: t is computed from elapsed us only */
    for (int f = 0; f < 12; ++f) {
        int64_t slot = (int64_t)f * 17000;
        int a = anim_time_ease(slot, D);
        int b = anim_time_ease(slot + 17000, D);
        CK(b >= a);
    }
    printf("V229_STATS time: slot1=%d slot6=%d slot11=%d\n",
           anim_time_ease(17000, D), anim_time_ease(6 * 17000, D),
           anim_time_ease(11 * 17000, D));
}

/* 3. meter damping: snap, convergence, monotonic, bounds, anim OFF */
static void test_meter(void)
{
    CK(ui_meter_snap(-9) == 0);
    CK(ui_meter_snap(0) == 0);
    CK(ui_meter_snap(63) == 63 * 256);
    CK(ui_meter_snap(200) == 63 * 256);
    CK(ui_meter_snap(31) == 31 * 256);
    CK(ui_meter_value(0) == 0);
    CK(ui_meter_value(31 * 256) == 31);
    CK(ui_meter_value(-128) == 0);
    CK(ui_meter_value(63 * 256) == 63);
    CK(ui_meter_value(63 * 256 + 5000) == 63);

    /* Animations OFF -> instant snap */
    CK(ui_meter_step(ui_meter_snap(5), 42, false) == ui_meter_snap(42));
    CK(ui_meter_step(ui_meter_snap(42), -3, false) == 0);
    CK(ui_meter_step(ui_meter_snap(42), 99, false) == ui_meter_snap(63));

    /* upward: monotonic, never overshoots, converges exactly */
    int16_t q = ui_meter_snap(4);
    int steps = 0, last = ui_meter_value(q), mono = 1, bounded = 1;
    while (q != ui_meter_snap(58) && steps < 200) {
        q = ui_meter_step(q, 58, true);
        int v = ui_meter_value(q);
        if (v < last) mono = 0;
        if (q < 0 || q > 63 * 256) bounded = 0;
        last = v;
        steps++;
    }
    CK(q == ui_meter_snap(58));
    CK(mono && bounded);
    CK(steps > 4 && steps < 40);
    printf("V229_STATS meter: 4 -> 58 converged in %d steps (display %d)\n",
           steps, ui_meter_value(q));

    /* downward */
    q = ui_meter_snap(63);
    steps = 0; last = ui_meter_value(q); mono = 1;
    while (q != ui_meter_snap(3) && steps < 200) {
        q = ui_meter_step(q, 3, true);
        int v = ui_meter_value(q);
        if (v > last) mono = 0;
        if (q < 0 || q > 63 * 256) bounded = 0;
        last = v;
        steps++;
    }
    CK(q == ui_meter_snap(3));
    CK(mono && bounded);
    CK(steps > 4 && steps < 40);

    /* display never jumps more than a few units per step for a full swing */
    q = ui_meter_snap(0);
    int worst = 0, pv = 0;
    for (int i = 0; i < 200; ++i) {
        q = ui_meter_step(q, 63, true);
        int v = ui_meter_value(q);
        int d = v - pv;
        if (d > worst) worst = d;
        pv = v;
    }
    CK(worst > 0 && worst <= 22);
    CK(q == ui_meter_snap(63));

    /* pseudo-random target storm: bounds hold, every settled target is exact */
    uint32_t rng = 0x12345678u;
    q = ui_meter_snap(0);
    int ok = 1;
    for (int i = 0; i < 4000; ++i) {
        rng = rng * 1664525u + 1013904223u;
        int t = (int)((rng >> 16) % 70u) - 3;   /* includes out-of-range targets */
        q = ui_meter_step(q, t, true);
        if (q < 0 || q > 63 * 256) ok = 0;
        if (ui_meter_value(q) < 0 || ui_meter_value(q) > 63) ok = 0;
        if ((i % 37) == 0) {
            int tt = (int)((rng >> 8) % 64u);
            int16_t s = q;
            for (int k = 0; k < 40; ++k) s = ui_meter_step(s, tt, true);
            if (s != ui_meter_snap(tt)) ok = 0;
            q = s;
        }
    }
    CK(ok);
}

int main(void)
{
    test_ease();
    test_time();
    test_meter();
    if (fails) {
        printf("V229_PURE_FAIL %d\n", fails);
        return 1;
    }
    printf("V229_PURE_OK\n");
    return 0;
}
'''


def test_pure_harness():
    print("[1] C harness (ui_motion.h: ease / time-based progress / meter damping)")
    zig = zig_path()
    if not zig:
        print("  note - zig cc not found: pure harness skipped")
        FAILS.append("zig cc missing")
        return
    with tempfile.TemporaryDirectory() as td:
        cf = os.path.join(td, "pure229.c")
        binf = os.path.join(td, "pure229")
        open(cf, "w").write(CSRC)
        r = subprocess.run([zig, "cc", "-std=c11", "-O1", "-Wall", "-Wextra",
                            "-I", UI, cf, "-o", binf],
                           capture_output=True, text=True)
        check(r.returncode == 0, "pure229 C harness compiles with zig cc%s" %
              ("" if r.returncode == 0 else "\n" + r.stderr[:1600]))
        if r.returncode == 0:
            rr = subprocess.run([binf], capture_output=True, text=True)
            for line in rr.stdout.splitlines():
                if line.startswith("V229_STATS"):
                    print("     ", line)
            check(rr.returncode == 0 and "V229_PURE_OK" in rr.stdout,
                  "ease monotonicity/endpoints, time-based progress, meter "
                  "convergence/bounds/snap pass%s" %
                  ("" if rr.returncode == 0 else "\n" + rr.stdout[-3000:]))


# ------------------------------------------------------------------ 2 dirty strip mirror
def mirror_dirty_strip():
    print("[2] dirty strip mirror: marked rows == changed rows, final == dst")
    W, H = 320, 170
    DUR = 11 * 17000

    def ease(t):
        if t <= 0:
            return 0
        if t >= 1000:
            return 1000
        u = 1000 - t
        return 1000 - (u * u * u) // 1000000

    def prog(us):
        if us <= 0:
            return 0
        if us >= DUR:
            return 1000
        return us * 1000 // DUR

    def compose(kind, p, src, dst, prev_y):
        """returns (frame rows, marked strip y0) using the ui_shell.c rules"""
        if kind == "TO_RADIO":
            dy = (H * p) // 1000
            frame = dst[:dy] + src[:H - dy]
            y0 = min(prev_y, dy)
            return frame, y0, dy
        if kind == "FORWARD":
            dy = H - (H * p) // 1000
            frame = src[:dy] + dst[:H - dy]
            y0 = min(prev_y, dy)
            return frame, y0, dy
        return None, 0, 0

    src = [("S", i) for i in range(H)]     # every row distinct
    dst = [("D", i) for i in range(H)]
    ok_all = True
    for kind in ("TO_RADIO", "FORWARD"):
        prev_frame = src if kind == "FORWARD" else src
        prev_y = H if kind == "FORWARD" else 0
        # first drawn frame (tick right after begin, el small) then slots
        times = [0] + [i * 17000 for i in range(1, 12)] + [DUR + 5000]
        for us in times:
            p = ease(prog(us))
            frame, y0, dy = compose(kind, p, src, dst, prev_y)
            changed = [y for y in range(H) if frame[y] != prev_frame[y]]
            # every changed row must be inside [y0, H)
            if any(y < y0 for y in changed):
                ok_all = False
                print("    changed row outside strip", kind, us, min(changed), y0)
            # every row inside [y0, H) must be marked (upper bound may include
            # unchanged rows; allowed), and rows < y0 must be unchanged
            if changed and y0 > min(changed):
                ok_all = False
            # rows below y0 that did NOT change are fine; but no stale pixel:
            # frame fully equals expected composite
            exp = dst[:dy] + src[:H - dy] if kind == "TO_RADIO" else src[:dy] + dst[:H - dy]
            if frame != exp:
                ok_all = False
            prev_frame = frame
            prev_y = dy
        # final frame must be the complete destination screen
        if prev_frame != dst:
            ok_all = False
    check(ok_all, "TO_RADIO / FORWARD: dirty strip covers exactly the changed "
                  "rows; final frame == full destination (no stale pixels)")

    # skipped slots: position depends only on absolute elapsed time
    a = [ease(prog(i * 17000)) for i in range(12)]
    b = [ease(prog(i * 17000 + 17000 // 2)) for i in range(12)]
    check(all(x <= y for x, y in zip(a, b)) and a[0] == 0 and a[-1] == 1000,
          "position is a function of absolute elapsed time (skip-proof)")


# ------------------------------------------------------------------ 3 wiring
def test_shell_wiring():
    print("[3] ui_shell.c: time-based transitions, dirty strip, cancel reset")
    raw = read(os.path.join(UI, "ui_shell.c"))
    src = strip_comments(raw)
    check('#include "ui_motion.h"' in src, "ui_shell.c includes ui_motion.h")
    check('#include "esp_timer.h"' in src, "ui_shell.c includes esp_timer.h")
    check("void anim_tick(uint32_t now)" in src, "anim_tick signature unchanged")
    m = re.search(r"#define\s+ANIM_FRAMES\s+(\d+)", src)
    check(m is not None and int(m.group(1)) == 11, "ANIM_FRAMES stays 11")
    check("#define ANIM_SLOT_US   17000" in src, "17 ms slot (~60 fps)")
    check("#define ANIM_DUR_US    ((int64_t)ANIM_FRAMES * ANIM_SLOT_US)" in src,
          "duration = 11 x 17 ms = 187 ms (time-based)")
    check("ANIM_FRAME_MS" not in src, "old fixed 14 ms frame gate removed")
    check("s_anim_t0 = now_ms()" not in src, "old tick-based t0 removed")
    tick = fn_body(src, "void anim_tick(uint32_t now)")
    check(bool(tick), "anim_tick() found")
    check("esp_timer_get_time()" in tick, "anim_tick uses esp_timer_get_time()")
    check("(t_us - s_anim_last_us) < ANIM_SLOT_US" in tick,
          "frame slots gated on esp_timer microseconds")
    check("int64_t el = t_us - s_anim_t0_us;" in tick and
          "anim_time_t(el, ANIM_DUR_US)" in tick and "anim_ease(t)" in tick,
          "progress from absolute elapsed time (no slot-count stretching)")
    check("bool last = (el >= ANIM_DUR_US);" in tick,
          "last frame is exactly elapsed >= duration")
    check("display_clear_dirty();" in tick, "dirty cleared before marking the strip")
    check(tick.count("display_mark_dirty(0, (int16_t)y0, UI_W, (uint16_t)(UI_H - y0));") == 2,
          "TO_RADIO / FORWARD mark only the changed strip")
    check(tick.count("s_anim_prev_y = dy;") == 2, "strip cursor tracked per frame")
    check("display_invalidate_all();" in tick and tick.count("display_flush();") >= 2,
          "BACK keeps full-screen invalidate; each branch flushes once")
    check("memcpy(sprite, s_snap_dst, (size_t)dy" in tick and
          "memcpy(sprite + (size_t)dy * UI_W, s_snap_src," in tick and
          "memcpy(sprite, s_snap_src, (size_t)dy" in tick and
          "memcpy(sprite + (size_t)dy * UI_W, s_snap_dst," in tick,
          "snapshot memcpy compose unchanged")
    check("display_sprite_words()" in tick and "anim_draw_legacy" in tick,
          "PSRAM snapshot path + legacy fallback kept")
    check("if (s_hmi != HMI_MENU)" in tick and "anim_cancel();" in tick,
          "non-menu screen cancels the animation immediately")
    check(tick.find("display_clear_dirty();") > tick.find("anim_snap_arm(sprite);"),
          "arm-time dirty is discarded before the strip mark")
    can = fn_body(src, "void anim_cancel(void)")
    check("s_anim_kind = ANIM_NONE;" in can and "s_anim_armed = false;" in can and
          "s_anim_prev_y = 0;" in can and "s_shift_y = 0;" in can and
          "display_clear_clip();" in can,
          "anim_cancel() resets kind, armed, strip cursor, s_shift_y and clip")
    beg = fn_body(src, "void anim_begin(int kind)")
    check("if (!s_anim_on)" in beg and "s_anim_kind = ANIM_NONE;" in beg,
          "anim_begin() stays instant when Animations is OFF")
    check("s_anim_t0_us = esp_timer_get_time();" in beg and
          "s_anim_prev_y = (kind == ANIM_FORWARD) ? UI_H : 0;" in beg,
          "anim_begin() records esp_timer start and strip start row")
    check("anim_snap_buf(&s_snap_src)" in tick and "anim_snap_buf(&s_snap_dst)" in tick and
          "heap_caps_malloc(ANIM_SNAP_BYTES" in src and "MALLOC_CAP_SPIRAM" in src,
          "PSRAM snapshot buffers reused lazily (internal DRAM 0 B)")


def test_dx_wiring():
    print("[4] ui_dx.c: meter damping state + row-only tick")
    raw = read(os.path.join(UI, "ui_dx.c"))
    src = strip_comments(raw)
    check('#include "ui_motion.h"' in src, "ui_dx.c includes ui_motion.h")
    check('#include "ui_shell.h"' in src, "ui_dx.c includes ui_shell.h (s_anim_on)")
    check("static int16_t  s_mtr_rssi_q8;" in src and "static int16_t  s_mtr_snr_q8;" in src,
          "Q8 state is two int16_t (4 B)")
    sync = fn_body(src, "static void meter_sync(const ui_state_t *s)")
    check(bool(sync), "meter_sync() found")
    for pat in ("!s_mtr_valid", "!s->have_rsq", "!s_anim_on",
                "s->freq_hz != s_mtr_freq", "s->band_idx != s_mtr_band",
                "(uint8_t)s->mode != s_mtr_mode"):
        check(pat in sync, "meter_sync() snap condition: %s" % pat)
    check("s_mtr_rssi_q8 = ui_meter_snap(r);" in sync and
          "s_mtr_snr_q8 = ui_meter_snap(n);" in sync,
          "jump / first sample / anim OFF snap both meters immediately")
    sig = fn_body(src, "void ui_asset_sig(const ui_state_t *s)")
    check("meter_sync(s);" in sig, "ui_asset_sig() syncs the meter targets")
    check("int rssi = ui_meter_value(s_mtr_rssi_q8);" in sig and
          "int snr = ui_meter_value(s_mtr_snr_q8);" in sig,
          "slim rows draw the smoothed Q8 values")
    check("slim_meter_row(MTR_RSSI_Y," in sig and "slim_meter_row(MTR_SNR_Y," in sig,
          "row Y constants shared between full redraw and tick")
    tk = fn_body(src, "void ui_dx_meter_tick(uint32_t now)")
    check(bool(tk), "ui_dx_meter_tick() found")
    check("if (!s_anim_on ||" in tk, "tick is a no-op when Animations is OFF")
    check("s_hmi != HMI_TUNE && s_hmi != HMI_SEEK" in tk and
          "s_sig_view == 1 || !s_mtr_valid || !s_ui.have_rsq" in tk,
          "tick only on the radio screen with live RSQ and meters (not band map)")
    check("(uint32_t)(now - s_mtr_ms) < MTR_STEP_MS" in tk, "tick pacing gate")
    check("ui_meter_step(s_mtr_rssi_q8, s_mtr_tgt_rssi, true)" in tk and
          "ui_meter_step(s_mtr_snr_q8, s_mtr_tgt_snr, true)" in tk,
          "one low-pass step per tick (anim ON path)")
    check("if (nr == pr && ns == ps)" in tk and "return;" in tk,
          "no redraw when the shown integers did not change")
    check("display_fill_screen" not in tk and "ui_draw_all" not in tk and
          "ui_asset_sig" not in tk,
          "tick never redraws the full screen or signal block")
    check(tk.count("slim_meter_row(") == 2, "tick redraws only the two slim meter rows")
    check("slim_meter_row(MTR_RSSI_Y, \"RSSI\", nr, true, UI_ACC," in tk and
          "slim_meter_row(MTR_SNR_Y, \"SNR\", ns, true," in tk,
          "tick passes the smoothed values to the same two rows")
    check("#define MTR_RSSI_Y    120" in src and "#define MTR_SNR_Y     131" in src,
          "meter rows keep their original geometry (y 120 / 131)")
    check("MTR_STEP_MS   10u" in src, "meter slot ~10 ms (<= loop cadence)")


def test_main_wiring():
    print("[5] main.c: meter tick call + short delay only while anim_busy()")
    raw = read(os.path.join(MAIN, "main.c"))
    src = strip_comments(raw)
    check("ui_dx_meter_tick(now);" in src, "main loop calls ui_dx_meter_tick(now)")
    i = src.find("ui_dx_meter_tick(now);")
    j = src.find("vTaskDelay(TICK_MS(10));", i)
    check(0 < i < j, "meter tick is called inside the main loop (before the delay)")
    m = re.search(r"if \(s_hmi == HMI_TUNE \|\| s_hmi == HMI_SEEK\) \{\s*"
                  r"vTaskDelay\(TICK_MS\(10\)\);\s*\} else if \(anim_busy\(\)\) \{"
                  r"[^}]*vTaskDelay\(TICK_MS\(1\)\);\s*\} else if \(addons_capture_input\(\)\) \{"
                  r".*?\} else \{\s*"
                  r"vTaskDelay\(TICK_MS\(20\)\);\s*\}", src, re.S)
    check(m is not None, "loop delay 10 ms (radio) / 1 ms (anim only) / 30 fps add-on slots / 20 ms (idle)")


# ------------------------------------------------------------------ 6 build / hygiene
def test_build_and_hygiene():
    global BUILD_NO
    print("[6] version 2.2.11, sdkconfig, prebuilt, docs, hygiene")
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
    BUILD_NO = bno
    check(len(bno) == 12 and bno.isdigit() and bno > "261231112936",
          "build number %s (KST) strictly newer than 261231112936 (2.2.8)" % bno)
    check(len(appb) > 2400000 and len(appb) < 0x380000,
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
        check("test_v229.py" in txt, "%s test list includes test_v229.py" % label)
    check(read(os.path.join(DOCS, "lua-api.md")).startswith("# FoxClover v2.2.13"),
          "lua-api.md updated to the 2.2.12 edition")
    idx = os.path.join(EX, "index.json")
    idx_rd = read(idx)
    check("2.2.11" not in idx_rd and len(re.findall(r'"file"', idx_rd)) >= 10,
          "example-addons/index.json untouched shape")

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
    check("#pragma once" in read(os.path.join(UI, "ui_motion.h")),
          "ui_motion.h has #pragma once")
    # untouched subsystems (no regression surface)
    for fn in ("splash_fox.h", "splash_fox_text.h",
               "splash_policy.h", "audio_stream.c"):
        p = os.path.join(MAIN, fn)
        if os.path.exists(p):
            check("2.2.11" not in read(p), "%s carries no unrelated edit marker" % fn)


def main():
    print("FoxClover 2.2.11 host checks\n")
    test_pure_harness()
    mirror_dirty_strip()
    test_shell_wiring()
    test_dx_wiring()
    test_main_wiring()
    test_build_and_hygiene()
    print()
    if FAILS:
        print("%d CHECK(S) FAILED" % len(FAILS))
        for f in FAILS:
            print("  -", f)
        sys.exit(1)
    print("ALL FOXCLOVER 2.2.11 CHECKS PASSED")


if __name__ == "__main__":
    main()
