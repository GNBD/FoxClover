# miniradio v2 — UI

320x170 panel, encoder + one push button. Everything on screen is a live value
from the radio/board state; there are no placeholder badges or decorative labels.

## Theme (single Slate palette)

| Token | Value | Use |
|---|---|---|
| base | `#0C141F` | screen background (low-power eye-safe slate navy) |
| card | `#152130` | cards, tiles, sheets |
| selected fill | `#1C3A30` | focused card/tile (green tinted) |
| text | `#E4ECF5` | primary text (never pure white) |
| muted | `#8A9BB3` | subtitles, labels |
| accent | `#66C973` | selection, active, signals, primary accent |
| accent hi | `#8FE39B` | green text on dark |
| secondary accent | `#BAACF0` | page indicator, Pro/RF icon, About mark (sparingly) |
| text on accent | `#0C141F` | dark text on green fill |

Values live in `main/ui/ui_tokens.h`. There is no theme picker; legacy stored
theme numbers collapse to Slate (custom `.layout` palettes still override).

## Top bar (always on)

Every screen and every popup draws the same top bar through `ui_topbar_draw()`:
power-save mark, clock (x 12), context/page label in lavender (x 46, 50 px max),
centered title (x 150, 124 px max, `..` tail on truncation), `SAVE` mark,
battery % + icon (from x ~290), Wi-Fi bars (battery-green when connected),
Bluetooth rune. Separator line at y 16.

## Main screen

| Area | Content |
|---|---|
| top bar | clock, seek/error message, sleep timer, battery, Wi-Fi, BLE state |
| tile row | `BAND`, `MODE`, `BW`, `STEP`, `VOL` — five live chips (view only) |
| hero card | `STEREO`/`MONO` badge (FM), preset number, mode pill, large centred frequency with its unit, and a 16 px RDS text line (FM) or EiBi station line (AM/SSB/SW) |
| meters | RSSI (dBuV) and SNR (dB) bars |
| dial ruler | band min/max labels, ticks and a needle at the current frequency |
| strip | `AGC`, `SM`, `AVC`, `SQ`, de-emphasis |

Turning the encoder tunes (press-hold the shaft = digit place). A long press
opens the Settings grid. The tiles themselves are a read-only view window.

## Settings (3x2 grid)

Twelve categories, six per page, large rounded tiles with generous padding
(98x62, 6 px gaps, 16 px radius), page dots at the bottom and `page/total` in
the top bar:

| Page | Tiles |
|---|---|
| 1 | Radio, Tune, Audio, Display, Pro/RF, System |
| 2 | Network, Presets, Tools, Clock, Files, Add-ons |

Short press opens a category (ease-out slide), long press returns to the radio.

## Category pages

One card row per setting: icon, label, one-line subtitle, and on the right the
live value, a switch, or `>`. Four rows per page, page dots at the bottom.
Every category starts with a `Back` row (Network has none) and Radio / Tune /
Audio end with `Go to Radio`. Mode-specific rows disappear when they would be
dead controls (BFO only in SSB, AVC/SM/line filter only in AM, ATS/RDS only in
FM).

| Category | Rows |
|---|---|
| Radio | Band, Mode, Step, Bandwidth, BFO (SSB), RDS (FM), De-emphasis (FM), AGC |
| Tune | Seek, Scan, ATS (FM), ATS list > |
| Audio | Volume (slider), AGC, AVC (AM), Soft mute, Line filter (AM), Hi-Cut (FM), Squelch |
| Display | Brightness (slider), Auto brightness, Animations, Screen off, Signal rate |
| Pro / RF | AGC, AVC (AM/SSB), De-emphasis 50/75us (FM), Soft mute (FM 0-31 dB / AM), Squelch, BFO (SSB), Hi-Cut (FM) — expert receiver settings in one screen |
| System | Battery, CPU (80/160/240 MHz, default 160), Time >, UTC offset, Unit, Language >, Power save |
| Network | Wi-Fi >, Bluetooth switch, Paired reset > |
| Presets | Store station, Favorites >, ATS list > |
| Tools | EiBi >, About > |
| Clock | Clock, Weather |
| Files | Browse /flash, New folder, Rename, Delete |
| Add-ons | Add-on Settings (Unknown sources, Root) |

`>` rows open the matching screen (Wi-Fi, time set, favorites, EiBi, splash,
about, clock, weather, Files, Language). Their long press returns to the
category.

## Option sheet

A rounded sheet over the category (never above y 20, so the top bar stays
visible): 16 px title, page counter, and one card row per option. The selected
row is drawn in the accent colour with navy text; the applied value keeps a
small dot. Slider options show a track with min/max labels.

## Sliders

Volume and brightness share one top horizontal pill on the tile row (header and
frequency card stay visible): icon, label, track, knob and live value. Both
change live while turning and close on press (or after the idle timeout).

## Weather

Top bar, city + `CACHED` marker, then a 3-column band: weather icon card
(8..104), detail lines (`FEELS`, `HUM`, `WIND` at x 112, 68 px max), big
temperature (centred at x 254, max 128 px before switching to the smaller
beauty font) with condition below. Bottom: six hourly cards (page 0) or three
day cards (page 1), footer hint at y 160. Icon animation redraws only the icon
region (main card or the three small icons), never the whole screen.

## Files / `.layout` / `.lua`

Full-screen card list with path in the top bar. `.lua` opens the three-way
sheet `Run / Language pack / Back` (three aligned pills). `.layout` applies a
runtime TSV layout: `/flash/ui/<name>.layout` is activated directly, a layout
elsewhere is copied there first; invalid layouts show `LAYOUT ERROR` and leave
the current screen as is. Coordinates in runtime layouts are clamped to the
screen (negative/oversized boxes are trimmed or skipped).

## About

Four pages: GitHub QR, About (version, build, IDF, chip, reset reason) with a
small geometric clover + fox-ear mark, Licenses, live Status. Footer at y 160.

## Language

English default. 5x2 flag picker: built-in English/Korean plus any
`/flash/lang/*.lua` pack. Picking applies at once; a missing/invalid pack falls
back to English instead of persisting a broken code. Missing keys fall back to
the English source string. Truncated labels end with `..` on a UTF-8 boundary.

## Animations

`Display > Animations` (stored in NVS, default on) switches the transitions:
menu slide (11 frames, 14 ms per frame, ease-out) and the boot transition from
the splash to the main screen. Frames are drawn with a clip region, so encoder
input is never held back.

## Boot

Wordmark fades in over three frames, then the progress line follows the real
boot stages (`STORAGE`, `BATTERY`, `RADIO`, `NETWORK`, `UI`), and the main
screen slides in. Holding the button during the splash still opens the
recovery menu.

## Keypad

Unchanged from v1: 4x10 rounded keys plus the `DEL / aA / !@# / SPC / OK` bar,
used for Wi-Fi passwords, splash text and the weather place.

## Noise notes

* The display sprite flushes only the dirty rectangle; nothing is sent when
  nothing changed.
* Main-screen frequency changes redraw only the hero card and signal strip.
* EiBi station text redraws only when the text actually changes.
* Favorites/ATS lists no longer repaint on a timer.
* Weather animation is scoped to the Weather screen and redraws the icon area
  only.
* Wi-Fi and Bluetooth are off by default; default CPU clock is 160 MHz.
* Decoders (CW/RTTY/PSK31/SSTV/FT8/FT4/WSPR/JS8/Olivia) are not built.
