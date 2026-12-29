#!/usr/bin/env python3
"""Generate the 28x28 two-layer 4bpp anti-aliased menu icons.

Every icon is drawn at 4x from plain geometric shapes and downsampled with
Lanczos into a 4bpp alpha mask (0..15).  Each icon has a main layer
(grass green UI_ACC by default) and a small secondary layer (lavender
UI_ACCENT_ALT), matching the Slate tokens in main/ui/ui_tokens.h.

    python3 tools/gen-icons-aa.py main/ui/ui_icons_aa.h [sheet.png]
"""
import sys

from PIL import Image, ImageDraw

N = 28
SS = 4
S = N * SS


def canvas():
    return Image.new("L", (S, S), 0)


def sc(*v):
    return [int(round(x * SS)) for x in v]


def line(d, p, q, w=2.0):
    d.line(sc(p[0], p[1], q[0], q[1]), fill=255, width=max(1, int(round(w * SS))))
    r = w * SS / 2.0
    for x, y in (p, q):
        d.ellipse([x * SS - r, y * SS - r, x * SS + r, y * SS + r], fill=255)


def ring(d, cx, cy, r, w=2.0):
    d.ellipse(sc(cx - r, cy - r, cx + r, cy + r), outline=255,
              width=max(1, int(round(w * SS))))


def disc(d, cx, cy, r):
    d.ellipse(sc(cx - r, cy - r, cx + r, cy + r), fill=255)


def rrect(d, x, y, w, h, r, fill=True, stroke=0):
    if fill:
        d.rounded_rectangle(sc(x, y, x + w, y + h), radius=int(r * SS), fill=255)
    else:
        d.rounded_rectangle(sc(x, y, x + w, y + h), radius=int(r * SS),
                            outline=255, width=max(1, int(round(stroke * SS))))


def poly(d, pts):
    d.polygon([(int(round(x * SS)), int(round(y * SS))) for x, y in pts], fill=255)


def arc(d, cx, cy, r, start, end, w=2.0):
    d.arc(sc(cx - r, cy - r, cx + r, cy + r), start=start, end=end,
          fill=255, width=max(1, int(round(w * SS))))


def star(cx, cy, r_out, r_in, n=5, rot=-90):
    import math
    pts = []
    for i in range(n * 2):
        r = r_out if i % 2 == 0 else r_in
        a = math.radians(rot + i * 180.0 / n)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def icon(main_fn, acc_fn=None):
    a = canvas()
    d = ImageDraw.Draw(a)
    main_fn(d)
    b = canvas()
    if acc_fn:
        e = ImageDraw.Draw(b)
        acc_fn(e)
    return a, b


def q4(img):
    return [max(0, min(15, int(round(v * 15.0 / 255.0)))) for v in img.resize((N, N), Image.LANCZOS).getdata()]


def pack(nibs):
    out = bytearray()
    rowbytes = (N + 1) // 2
    for y in range(N):
        for bx in range(rowbytes):
            i = y * N + bx * 2
            hi = nibs[i]
            lo = nibs[i + 1] if bx * 2 + 1 < N else 0
            out.append((hi << 4) | lo)
    return out


def build():
    icons = []

    # 0 Radio: rounded body outline + dial ring + antenna
    def m0(d):
        rrect(d, 3, 8, 22, 16, 4, fill=False, stroke=2.0)
        ring(d, 9.5, 16, 3.3, 1.8)
        line(d, (15.5, 14), (22, 14), 1.8)
        line(d, (15.5, 18.5), (22, 18.5), 1.8)
        line(d, (20.5, 8), (24.5, 3.5), 1.8)

    def a0(d):
        disc(d, 9.5, 16, 1.7)
        disc(d, 24.3, 3.2, 1.5)

    icons.append(icon(m0, a0))

    # 1 Tune: dial ring + ticks + needle
    def m1(d):
        ring(d, 14, 15, 10, 2.0)
        for ang in (-90, -45, 0, 45, 90, 135, 180, 225):
            import math
            a = math.radians(ang)
            line(d, (14 + 8.0 * math.cos(a), 15 + 8.0 * math.sin(a)),
                 (14 + 9.4 * math.cos(a), 15 + 9.4 * math.sin(a)), 1.3)
        line(d, (14, 15), (19.5, 8.5), 2.0)
        line(d, (9, 25.5), (19, 25.5), 2.0)

    def a1(d):
        disc(d, 14, 15, 2.2)
        disc(d, 19.5, 8.5, 1.4)

    icons.append(icon(m1, a1))

    # 2 Audio: speaker + waves
    def m2(d):
        poly(d, [(3, 11), (8, 11), (14, 6), (14, 22), (8, 17), (3, 17)])
        rrect(d, 2.5, 11, 6, 6, 1.5, fill=True)

    def a2(d):
        arc(d, 14, 14, 6.5, -55, 55, 2.0)
        arc(d, 14, 14, 11.0, -50, 50, 2.0)

    icons.append(icon(m2, a2))

    # 3 Display: screen outline + sun (brightness)
    def m3(d):
        rrect(d, 2.5, 5, 23, 15, 3.5, fill=False, stroke=2.0)
        line(d, (14, 20), (14, 24.5), 2.0)
        line(d, (9, 24.5), (19, 24.5), 2.0)

    def a3(d):
        disc(d, 14, 12.5, 3.0)

    icons.append(icon(m3, a3))

    # 4 Network: Wi-Fi arcs + dot
    def m4(d):
        arc(d, 14, 23, 15.5, 215, 325, 2.2)
        arc(d, 14, 23, 10.0, 215, 325, 2.2)
        arc(d, 14, 23, 4.8, 215, 325, 2.2)

    def a4(d):
        disc(d, 14, 21.5, 2.2)

    icons.append(icon(m4, a4))

    # 5 Bluetooth rune
    def m5(d):
        line(d, (14, 3), (14, 25), 2.0)
        line(d, (14, 3), (21, 9), 2.0)
        line(d, (21, 9), (8, 20), 2.0)
        line(d, (8, 8), (21, 19), 2.0)
        line(d, (21, 19), (14, 25), 2.0)

    def a5(d):
        disc(d, 14, 14, 1.4)

    icons.append(icon(m5, a5))

    # 6 Presets: star + centre dot
    def m6(d):
        poly(d, star(14, 14.5, 11.5, 5.0))

    def a6(d):
        disc(d, 14, 14.8, 1.8)

    icons.append(icon(m6, a6))

    # 7 Tools: gear (ring + teeth) + hub
    def m7(d):
        import math
        ring(d, 14, 14, 6.3, 2.2)
        for i in range(8):
            a = math.radians(i * 45)
            line(d, (14 + 7.6 * math.cos(a), 14 + 7.6 * math.sin(a)),
                 (14 + 11.0 * math.cos(a), 14 + 11.0 * math.sin(a)), 3.2)

    def a7(d):
        disc(d, 14, 14, 2.2)

    icons.append(icon(m7, a7))

    # 8 System: slider lines + knobs
    def m8(d):
        for y in (6.5, 14, 21.5):
            line(d, (4, y), (24, y), 1.8)

    def a8(d):
        disc(d, 10, 6.5, 2.8)
        disc(d, 19, 14, 2.8)
        disc(d, 8.5, 21.5, 2.8)

    icons.append(icon(m8, a8))

    # 9 Decode: waveform bars (kept for API compatibility)
    def m9(d):
        for i, h in enumerate((6, 12, 18, 10, 15, 7)):
            x = 4.5 + i * 3.8
            line(d, (x, 14 - h / 2), (x, 14 + h / 2), 2.0)

    def a9(d):
        disc(d, 14, 14, 1.5)

    icons.append(icon(m9, a9))

    # 10 Clock: ring + hands
    def m10(d):
        ring(d, 14, 14, 10.2, 2.2)

    def a10(d):
        line(d, (14, 14), (14, 8.0), 2.0)
        line(d, (14, 14), (19, 16.5), 2.0)
        disc(d, 14, 14, 1.7)

    icons.append(icon(m10, a10))

    # 11 Weather: sun + cloud
    def m11(d):
        disc(d, 9.5, 9.5, 4.2)
        for i in range(8):
            import math
            a = math.radians(i * 45)
            line(d, (9.5 + 5.8 * math.cos(a), 9.5 + 5.8 * math.sin(a)),
                 (9.5 + 7.6 * math.cos(a), 9.5 + 7.6 * math.sin(a)), 1.5)
        rrect(d, 7, 15, 17, 7.5, 3.7, fill=True)

    def a11(d):
        disc(d, 22.5, 13.5, 2.6)

    icons.append(icon(m11, a11))

    # 12 Power: classic power symbol
    def m12(d):
        arc(d, 14, 15, 9.5, -55, 235, 2.2)

    def a12(d):
        line(d, (14, 3.5), (14, 13), 2.4)

    icons.append(icon(m12, a12))

    # 13 Pro / RF: antenna mast + signal arcs
    def m13(d):
        line(d, (14, 8), (14, 25), 2.2)
        line(d, (8, 25), (20, 25), 2.0)
        line(d, (10, 21), (18, 21), 1.6)

    def a13(d):
        arc(d, 14, 8, 4.6, 200, 340, 1.8)
        arc(d, 14, 8, 8.2, 205, 335, 1.8)
        arc(d, 14, 8, 11.8, 210, 330, 1.8)

    icons.append(icon(m13, a13))

    # 14 Files: folder outline + inner line
    def m14(d):
        rrect(d, 3, 7, 22, 16, 3.5, fill=False, stroke=2.0)
        rrect(d, 3, 5.5, 11, 5, 2, fill=True)

    def a14(d):
        line(d, (8, 16.5), (20, 16.5), 1.8)

    icons.append(icon(m14, a14))

    # 15 Add-ons: 2x2 rounded tiles (last tile highlighted)
    def m15(d):
        rrect(d, 4, 4, 8.5, 8.5, 2.2, fill=True)
        rrect(d, 15.5, 4, 8.5, 8.5, 2.2, fill=True)
        rrect(d, 4, 15.5, 8.5, 8.5, 2.2, fill=True)

    def a15(d):
        rrect(d, 15.5, 15.5, 8.5, 8.5, 2.2, fill=True)

    icons.append(icon(m15, a15))

    return icons


def main() -> int:
    out = sys.argv[1] if len(sys.argv) > 1 else "ui_icons_aa.h"
    sheet = sys.argv[2] if len(sys.argv) > 2 else None
    icons = build()
    rb = (N + 1) // 2
    total = rb * N
    lines = [
        "/* Generated by tools/gen-icons-aa.py — do not edit by hand. */",
        "#pragma once",
        "#include <stdint.h>",
        "",
        f"#define UI_ICON_AA_SIZE {N}",
        f"#define UI_ICON_AA_BYTES {total}",
        "",
    ]
    mains = []
    accs = []
    for i, (m, a) in enumerate(icons):
        mn = q4(m)
        an = q4(a)
        mains.append(pack(mn))
        accs.append(pack(an))
        if sheet:
            pass
    lines.append(f"static const uint8_t UI_ICON_AA_MAIN[{len(icons)}][{total}] = {{")
    for b in mains:
        lines.append("    {")
        for i in range(0, len(b), 16):
            lines.append("        " + ", ".join(f"0x{x:02X}" for x in b[i:i + 16]) + ",")
        lines.append("    },")
    lines.append("};")
    lines.append(f"static const uint8_t UI_ICON_AA_ACC[{len(icons)}][{total}] = {{")
    for b in accs:
        lines.append("    {")
        for i in range(0, len(b), 16):
            lines.append("        " + ", ".join(f"0x{x:02X}" for x in b[i:i + 16]) + ",")
        lines.append("    },")
    lines.append("};")
    with open(out, "w") as f:
        f.write("\n".join(lines) + "\n")
    print(f"{out}: {len(icons)} icons, {total} bytes per layer")
    if sheet:
        cols = 8
        rows = (len(icons) + cols - 1) // cols
        im = Image.new("RGB", (cols * (N * 4 + 8) + 8, rows * (N * 4 + 8) + 8), (12, 20, 31))
        for i, (m, a) in enumerate(icons):
            tile = Image.new("RGBA", (N, N), (21, 33, 48, 255))
            ma = m.resize((N, N), Image.LANCZOS).point(lambda v: int(v * 15 / 255))
            aa = a.resize((N, N), Image.LANCZOS).point(lambda v: int(v * 15 / 255))
            px = tile.load()
            mp, ap = ma.load(), aa.load()
            for y in range(N):
                for x in range(N):
                    r, g, b, _ = px[x, y]
                    am = mp[x, y] / 15.0
                    if am > 0:
                        r = int(r + (0x66 - r) * am); g = int(g + (0xC9 - g) * am); b = int(b + (0x73 - b) * am)
                    ax = ap[x, y] / 15.0
                    if ax > 0:
                        r = int(r + (0xBA - r) * ax); g = int(g + (0xAC - g) * ax); b = int(b + (0xF0 - b) * ax)
                    px[x, y] = (r, g, b, 255)
            big = tile.resize((N * 4, N * 4), Image.NEAREST)
            ox = 8 + (i % cols) * (N * 4 + 8)
            oy = 8 + (i // cols) * (N * 4 + 8)
            im.paste(big, (ox, oy))
        im.save(sheet)
        print("sheet:", sheet)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
