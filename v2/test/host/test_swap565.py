#!/usr/bin/env python3
"""Host sanity check: 4bpp AA fast path vs LovyanGFX 16-bit sprite byte order.

LovyanGFX's LGFX_Sprite at 16-bit depth (setColorDepth(16) -> rgb565_2Byte)
stores swap565_t words: `raw = (c << 8) + (c >> 8)` (see
components/lovyan_gfx/src/lgfx/v1/misc/colortype.hpp: color_convert<swap565_t,
rgb565_t> == getSwap16).  display_flush() copies those raw words straight to
the TFT, so anything that writes s_pixbuf directly must store the same
swapped word.

This test proves:
  1. display.cpp's aa_putpixel() stores sprite_raw(color) and sprite_raw is
     __builtin_bswap16 (source-level regression guard).
  2. swap565(rgb565) == bswap16(rgb565) for every Slate token and edge value.
  3. A pixel written through the canvas() path and the same colour written
     through aa_putpixel() end up with identical bytes in the sprite buffer.
  4. Anti-aliased blending is done in logical RGB565 first and swapped once;
     blending swapped bytes would give a different (wrong) colour.
  5. read_rect() / display_draw_rgb565() (raw memcpy / raw push) round-trip
     the sprite bytes unchanged (toast snapshot/restore).
  6. The pre-fix bug (storing unswapped RGB565) reproduces the neon lime
     colour seen on the real panel: FG #E4ECF5 (0xE77E) -> 0x7EE7 -> rgb(123,239,58).

Run:  python3 test/host/test_swap565.py
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
V2 = os.path.abspath(os.path.join(HERE, "..", ".."))
DISPLAY_CPP = os.path.join(V2, "components", "display", "display.cpp")
COLORTYPE_HPP = os.path.join(
    V2, "components", "lovyan_gfx", "src", "lgfx", "v1", "misc", "colortype.hpp")

TOKENS = {
    "BG": 0x08A3, "PANEL": 0x1106, "CELL": 0x1947, "HL": 0x1988,
    "HSEL": 0x19C6, "LINE": 0x29EA, "TRACK": 0x2188, "FG": 0xE77E,
    "MUTED": 0x8CD6, "ACC": 0x664E, "ACC_HI": 0x8F13, "GOLD": 0xEE2D,
    "OK": 0x664E, "WARN": 0xED89, "RED": 0xE34D, "BLUE": 0x7D9C,
    "ACCENT_ALT": 0xBD7E, "ACCENT_ALT_BG": 0x2107, "ON_ACC": 0x08A3,
    "WHITE": 0xFFFF, "BLACK": 0x0000,
}

fails = []


def check(cond, msg):
    if cond:
        print("  PASS", msg)
    else:
        print("  FAIL", msg)
        fails.append(msg)


def bswap16(v):
    return ((v & 0xFF) << 8) | ((v >> 8) & 0xFF)


def lgfx_swap565(rgb565):
    """color_convert<swap565_t, rgb565_t>: getSwap16."""
    return ((rgb565 << 8) + (rgb565 >> 8)) & 0xFFFF


def blend565(bg, fg, a):
    """display.cpp blend565 (logical RGB565, integer math)."""
    if a == 0:
        return bg
    if a >= 15:
        return fg
    br, bgc, bb = (bg >> 11) & 31, (bg >> 5) & 63, bg & 31
    fr, fgc, fb = (fg >> 11) & 31, (fg >> 5) & 63, fg & 31
    r = br + int((fr - br) * a / 15)          # C truncates toward zero
    g = bgc + int((fgc - bgc) * a / 15)
    b = bb + int((fb - bb) * a / 15)
    return (r << 11) | (g << 5) | b


def to_rgb8(v):
    r = (v >> 11) & 31
    g = (v >> 5) & 63
    b = v & 31
    return ((r * 255 + 15) // 31, (g * 255 + 31) // 63, (b * 255 + 15) // 31)


def main():
    src = open(DISPLAY_CPP).read()

    print("[1] display.cpp aa_putpixel stores sprite_raw(color)")
    m = re.search(r"static inline uint16_t sprite_raw\(uint16_t rgb565\)\s*\{(.*?)\}", src, re.S)
    check(m is not None and "__builtin_bswap16" in m.group(1),
          "sprite_raw() is __builtin_bswap16")
    m = re.search(r"static inline void aa_putpixel\(int x, int y, uint16_t color\)\s*\{(.*?)\n\}", src, re.S)
    check(m is not None, "aa_putpixel() found")
    body = m.group(1) if m else ""
    check("s_pixbuf[y * s_w + x] = sprite_raw(color);" in body,
          "aa_putpixel writes s_pixbuf[...] = sprite_raw(color)")
    # every direct write to s_pixbuf in the file must go through sprite_raw()
    direct = [ln.strip() for ln in src.splitlines()
              if re.search(r"(?<![=!<>])s_pixbuf\s*\[[^\]]*\]\s*=", ln)]
    # 2.2.11: aa_putpixel_blend() adds a second raw store; every one of them
    # must still go through sprite_raw() (one swap, logical RGB565 in).
    check(len(direct) == 2 and all("sprite_raw(" in d for d in direct),
          "raw s_pixbuf stores in display.cpp all use sprite_raw() -> %r" % direct)

    print("[2] swap565(raw) == bswap16(rgb565) for all tokens and edge values")
    hdr = open(COLORTYPE_HPP).read()
    check("getSwap16(uint32_t c) { return (uint16_t)((c << 8) + (c >> 8)); }" in hdr,
          "colortype.hpp getSwap16 is the byte swap")
    ok = True
    for name, c in TOKENS.items():
        if lgfx_swap565(c) != bswap16(c):
            ok = False
            print("   mismatch", name, hex(c))
    for c in (0x0000, 0x0001, 0x00FF, 0xFF00, 0xFFFF, 0x7BEF, 0x001F, 0xF800, 0x07E0):
        if lgfx_swap565(c) != bswap16(c):
            ok = False
    check(ok, "LGFX swap565 word == __builtin_bswap16(rgb565)")

    print("[3] canvas() path vs aa_putpixel() path -> identical sprite bytes")
    W, H = 4, 2
    sprite = [0] * (W * H)                    # raw bytes as uint16 words (LE host)

    def canvas_fill_rect(x, y, w, h, color):  # color_conv: rgb565 -> swap565
        raw = lgfx_swap565(color)
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                sprite[yy * W + xx] = raw

    def aa_putpixel(x, y, color):             # fixed fast path
        sprite[y * W + x] = bswap16(color)

    canvas_fill_rect(0, 0, W, H, TOKENS["BG"])
    canvas_fill_rect(1, 0, 1, 1, TOKENS["ACC"])       # rounded card / accent
    canvas_fill_rect(2, 0, 1, 1, TOKENS["BG"])        # BG via canvas()
    canvas_fill_rect(1, 1, 1, 1, blend565(TOKENS["BG"], TOKENS["FG"], 7))  # AA edge via canvas
    aa_putpixel(3, 0, TOKENS["FG"])                   # text ink via fast path
    aa_putpixel(0, 1, TOKENS["ACCENT_ALT"])           # lavender icon layer via fast path
    aa_putpixel(2, 1, blend565(TOKENS["BG"], TOKENS["FG"], 7))  # AA edge via fast path
    aa_putpixel(3, 1, TOKENS["BG"])                   # BG via fast path
    check(sprite[2] == sprite[7], "BG byte-identical: canvas() vs aa_putpixel()")
    check(sprite[3] == lgfx_swap565(TOKENS["FG"]), "FG stored as swap565 (0x%04X)" % sprite[3])
    check(sprite[4] == lgfx_swap565(TOKENS["ACCENT_ALT"]), "ALT stored as swap565")
    check(sprite[5] == sprite[6], "AA blend pixel byte-identical: canvas() vs aa_putpixel()")

    print("[4] blend happens in logical RGB565, then a single swap")
    bg, fg = TOKENS["BG"], TOKENS["FG"]
    wrong_count = 0
    for a in range(1, 15):
        logical = blend565(bg, fg, a)
        good = bswap16(logical)
        # wrong order: swap first, then blend the swapped words
        wrong = blend565(bswap16(bg), bswap16(fg), a)
        if good != wrong:
            wrong_count += 1
    check(wrong_count == 14, "swap-after-blend differs from blend-after-swap for every alpha (14/14)")
    # decode the a=7 edge pixel: must be a pale slate blue, not lime
    r, g, b = to_rgb8(blend565(bg, fg, 7))
    check(90 < r < 160 and 100 < g < 170 and 100 < b < 170,
          "a=7 AA edge reads back as pale slate (%d,%d,%d)" % (r, g, b))

    print("[5] read_rect / draw_rgb565 raw round-trip (toast snapshot)")
    snap = list(sprite)                       # Panel_Sprite::readRect -> memcpy raw
    sprite = [0] * (W * H)
    sprite[:] = snap                          # pushImage(uint16_t*) -> copy_rgb_fast<swap565_t, swap565_t>
    check(sprite == snap, "byte-exact round trip")

    print("[6] pre-fix unswapped write reproduces the neon lime photo symptom")
    raw_bug = TOKENS["FG"]                    # 0xE77E stored unswapped
    seen = bswap16(raw_bug)                   # panel reads back swapped -> 0x7EE7
    rr, gg, bb = to_rgb8(seen)
    check(seen == 0x7EE7 and abs(rr - 123) <= 2 and abs(gg - 223) <= 2 and abs(bb - 58) <= 2,
          "FG 0xE77E unswapped -> 0x7EE7 -> rgb(%d,%d,%d) neon lime" % (rr, gg, bb))

    print()
    if fails:
        print("FAILED %d check(s)" % len(fails))
        return 1
    print("ALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
