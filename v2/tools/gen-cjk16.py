#!/usr/bin/env python3
"""Build the 16x16 Japanese / Simplified-Chinese bitmap table (cjk16.bin).

FoxClover 2.2.10: kana + the 2,136 joyo kanji + the 3,500 level-1 common hanzi
of the General Standard Chinese Characters table, deduplicated into one sorted
16x16 1bpp table rendered from Noto Sans CJK KR Regular (SIL OFL 1.1).

Coverage: CJK Symbols/Punctuation + Hiragana + Katakana (U+3000..U+30FF), the
joyo kanji list (tools/font-lists/joyo2136.txt) and the 3,500 common hanzi list
(tools/font-lists/cn3500.txt). Overlapping characters appear once.

Binary layout (little endian):
    uint16 count
    uint16 cps[count]          ascending code points
    uint8  glyphs[count][32]   16 rows x 2 bytes, MSB first (bit 15-x = pixel x)

    python3 tools/gen-cjk16.py <NotoSansCJKkr-Regular.ttf> \
        tools/font-lists components/display/fonts/cjk16.bin
"""
import os
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

CELL = 16
ROW_BYTES = 2
GLYPH_BYTES = CELL * ROW_BYTES
PX = 15
OY = 1
THRESHOLD = 96


def load_chars(path):
    with open(path, encoding="utf-8") as f:
        return [ch for ch in f.read() if not ch.isspace()]


def codepoints(list_dir):
    cps = set(range(0x3000, 0x3100))        # CJK punct + hiragana + katakana
    for name in ("joyo2136.txt", "cn3500.txt"):
        for ch in load_chars(os.path.join(list_dir, name)):
            cps.add(ord(ch))
    return sorted(c for c in cps if c <= 0xFFFF)


def render(font, cp):
    img = Image.new("L", (CELL, CELL), 0)
    ImageDraw.Draw(img).text((0, OY), chr(cp), fill=255, font=font)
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
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    ttf, list_dir, out_path = sys.argv[1], sys.argv[2], sys.argv[3]
    font = ImageFont.truetype(ttf, PX)
    cps = codepoints(list_dir)
    out = bytearray(struct.pack("<H", len(cps)))
    for cp in cps:
        out += struct.pack("<H", cp)
    blank = []
    for cp in cps:
        g = render(font, cp)
        if not any(g):
            blank.append(cp)
        out += g
    with open(out_path, "wb") as f:
        f.write(out)
    print(f"{out_path}: {len(out)} bytes ({len(cps)} glyphs, "
          f"{len(blank)} blank: {[hex(c) for c in blank[:8]]})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
