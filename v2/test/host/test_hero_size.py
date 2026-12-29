#!/usr/bin/env python3
"""Host check: the main-screen hero frequency keeps ONE font size per band+format.

Rule implemented in v2/main/ui/ui_dx.c (ui_asset_freq):
  pill_x  = 320 - 14 - hero_afc_pill_w()  = 320 - 14 - 64 = 242   (fixed width)
  worst   = max width at HERO of the formatted frequency at band min_hz and max_hz
  nf      = HERO  if 18 + worst <= pill_x - 8   else LARGE (whole band)
  unit    = fixed corner (right-aligned x 306, y 52), does not take number width

So crossing 99.90 -> 100.00 MHz (5 -> 6 characters) can never change the size.

Run:  python3 test/host/test_hero_size.py
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
V2 = os.path.abspath(os.path.join(HERE, "..", ".."))
FONT_DATA = os.path.join(V2, "components", "display", "aafont_data.h")
BAND_C = os.path.join(V2, "components", "band", "band.c")

UI_W = 320
FX = 18


def parse_font(name):
    src = open(FONT_DATA).read()
    m = re.search(r"k_cp_" + name + r"\[\] = \{(.*?)\};", src, re.S)
    cps = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{4})", m.group(1))]
    m = re.search(r"k_glyph_" + name + r"\[\] = \{(.*?)\};", src, re.S)
    adv = []
    for gm in re.finditer(r"\{(\d+)u, (\d+), (\d+), (-?\d+), (-?\d+), (\d+)\}", m.group(1)):
        adv.append(int(gm.group(6)))
    m = re.search(r"k_font_" + name + r" = \{(.*?)\};", src, re.S)
    meta = re.search(r",\s*(\d+), (\d+), (\d+)\s*\n", m.group(1))
    return {c: a for c, a in zip(cps, adv)}, int(meta.group(1))


TINY, TINY_LINE = parse_font("tiny")
SMALL, SMALL_LINE = parse_font("small")
HERO, HERO_LINE = parse_font("hero")
LARGE, LARGE_LINE = parse_font("large")


def width(text, table, line_h):
    return sum(table.get(ord(ch), line_h) for ch in text)


def fmt_freq(hz, mode, unit_mode):
    """Mirror of ui_fmt_freq() in main/ui/ui_core.c."""
    fm = mode == "FM"
    ssb = mode in ("LSB", "USB")
    if fm:
        return "%d.%02d" % (hz // 1000000, (hz // 10000) % 100)
    if unit_mode == 1:
        if ssb:
            return "%d.%02d" % (hz // 1000, (hz % 1000) // 10)
        return "%d" % (hz // 1000)
    if ssb:
        return "%d.%05d" % (hz // 1000000, (hz // 10) % 100000)
    return "%d.%03d" % (hz // 1000000, (hz // 1000) % 1000)


def bands():
    src = open(BAND_C).read()
    out = []
    for m in re.finditer(r'\{\s*"([^"]+)",\s*RADIO_MODE_(FM|AM|LSB|USB),\s*(\d+),\s*(\d+)', src):
        out.append((m.group(1), m.group(2), int(m.group(3)), int(m.group(4))))
    return out


AFC_W = 12 + width("AFC", SMALL, SMALL_LINE) + 18
PILL_X = UI_W - 14 - AFC_W


def choose_font(mode, lo, hi, unit_mode):
    worst = max(width(fmt_freq(f, mode, unit_mode), HERO, HERO_LINE) for f in (lo, hi))
    return ("HERO" if FX + worst <= PILL_X - 8 else "LARGE"), worst


def main():
    fails = []
    print("AFC pill width = %d, pill_x = %d, number limit = %d (fx=%d, gap 8)"
          % (AFC_W, PILL_X, PILL_X - 8, FX))
    assert AFC_W == 64

    print("\n[1] FM band: 87.50 / 99.90 / 100.00 / 108.00 -> same font size")
    nf, worst = choose_font("FM", 87500000, 108000000, 0)
    widths = {s: width(s, HERO, HERO_LINE) for s in ("87.50", "99.90", "100.00", "108.00")}
    print("    font=%s worst=%d widths=%s" % (nf, worst, widths))
    if nf != "HERO" or FX + worst > PILL_X - 8:
        fails.append("FM not HERO")
    for s in ("87.50", "99.90", "100.00", "108.00"):
        if FX + widths[s] > PILL_X - 8:
            fails.append("FM %s clips at HERO" % s)

    print("\n[2] all bands / modes / unit modes: one font per band, never clips")
    print("    %-5s %-4s %-4s %-5s %-5s %-6s %s" % ("band", "mode", "unit", "lo", "hi", "font", "worst"))
    for name, mode, lo, hi in bands():
        for um in (0, 1):
            nf, worst = choose_font(mode, lo, hi, um)
            tbl, lh = (HERO, HERO_LINE) if nf == "HERO" else (LARGE, LARGE_LINE)
            # every probe value at the chosen font must fit the same limit
            probes = [lo, hi, (lo + hi) // 2, lo + (hi - lo) // 3, hi - (hi - lo) // 3]
            for f in probes:
                w = width(fmt_freq(f, mode, um), tbl, lh)
                if FX + w > PILL_X - 8:
                    fails.append("%s/%s/um%d %d clips at %s" % (name, mode, um, f, nf))
            # uniformity: the decision must not depend on the value
            print("    %-5s %-4s %-4s %-5s %-5s %-6s %d" % (
                name, mode, "kHz" if um else "MHz",
                fmt_freq(lo, mode, um), fmt_freq(hi, mode, um), nf, worst))

    print("\n[3] specific user values")
    # explicit band lookup for the values above
    bmap = {b[0]: b for b in bands()}
    for band, mode, um, hz, want in (("VHF", "FM", 0, 99900000, "HERO"),
                                     ("VHF", "FM", 0, 100000000, "HERO"),
                                     ("MW", "AM", 1, 1620000, "HERO"),
                                     ("SW", "AM", 1, 27500000, "HERO"),
                                     ("SW", "AM", 0, 27500000, "HERO"),
                                     ("20m", "USB", 0, 14074000, "LARGE")):
        _, _, lo, hi = bmap[band]
        nf, _ = choose_font(mode, lo, hi, um)
        print("    %-4s %-3s %-3s %-9s -> %s (want %s)" % (band, mode, "kHz" if um else "MHz",
                                                           fmt_freq(hz, mode, um), nf, want))
        if nf != want:
            fails.append("%s %d expected %s got %s" % (band, hz, want, nf))

    print()
    if fails:
        print("FAILED:", fails)
        return 1
    print("ALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
