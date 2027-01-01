#!/usr/bin/env python3
"""Build the 10x10 tiny Hangul bitmap font (kr10.bin) from Galmuri9.

FoxClover 2.2.10: the TINY font (`DISPLAY_FONT_TINY`, `mr.text size=8`) uses a
crisp native 10x10 1bpp cell instead of bilinearly shrinking kr16.bin.

Only the 2,350 common Hangul syllables of KS X 1001 (EUC-KR 0xB0A1..0xC8FE)
are included (~52 KB); rare Hangul falls back to the contrast-enhanced kr16.

Binary layout (little endian):
    uint16 count (= 2350)
    uint16 cps[count]          ascending Unicode syllable code points
    uint8  glyphs[count][20]   10 rows x 2 bytes, MSB first (bit 15-x = pixel x)

    python3 tools/gen-kr10.py <Galmuri9.ttf> components/display/fonts/kr10.bin
"""
import sys
import struct

from PIL import Image, ImageDraw, ImageFont

CELL = 10
ROW_BYTES = 2
GLYPH_BYTES = CELL * ROW_BYTES
THRESHOLD = 110


def ks_x_1001_hangul():
    cps = set()
    for hi in range(0xB0, 0xC9):
        for lo in range(0xA1, 0xFF):
            try:
                ch = bytes([hi, lo]).decode("euc_kr")
            except UnicodeDecodeError:
                continue
            if 0xAC00 <= ord(ch) <= 0xD7A3:
                cps.add(ord(ch))
    return sorted(cps)


def render(font, cp):
    img = Image.new("L", (CELL, CELL), 0)
    ImageDraw.Draw(img).text((0, 0), chr(cp), fill=255, font=font)
    px = img.load()
    out = bytearray()
    for y in range(CELL):
        bits = 0
        for x in range(CELL):
            if px[x, y] >= THRESHOLD:
                bits |= 1 << (15 - x)
        out += bits.to_bytes(ROW_BYTES, "big")
    return out


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    font = ImageFont.truetype(sys.argv[1], CELL)
    cps = ks_x_1001_hangul()
    if len(cps) != 2350:
        print(f"unexpected KS X 1001 count {len(cps)}")
        return 1
    out = bytearray(struct.pack("<H", len(cps)))
    for cp in cps:
        out += struct.pack("<H", cp)
    blank = 0
    for cp in cps:
        g = render(font, cp)
        if not any(g):
            blank += 1
        out += g
    with open(sys.argv[2], "wb") as f:
        f.write(out)
    print(f"{sys.argv[2]}: {len(out)} bytes ({len(cps)} glyphs, {blank} blank)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
