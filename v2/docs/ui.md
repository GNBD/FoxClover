# miniradio v2 — UI

320x170 panel, encoder + one push button. Everything on screen is a live value
from the radio/board state; there are no placeholder badges or decorative labels.

## Themes (4 dark palettes)

All four are dark, eye-safe palettes selected under Settings > Display > Theme
(stored in NVS; custom `.layout` palettes still override):

| # | Theme | Primary accent | Notes |
|---|---|---|---|
| 0 | `Clover` (default) | `#66C973` grass green | `#0C141F` base, `#152130` cards, `#1C3A30` selected fill, `#E4ECF5` text, `#8A9BB3` muted, `#8FE39B` accent hi, `#BAACF0` secondary accent, `#0C141F` text on accent |
| 1 | `Lavender` | `#BAACF0` soft lavender | deep plum slate |
| 2 | `Blue` | `#5FA8E8` crisp blue | slate navy |
| 3 | `Amber` | `#E8B04C` warm amber | warm charcoal |

Tokens live in `main/ui/ui_tokens.h` (Clover values) and `s_themes[]` in
`main/ui/ui_core.c` (all four).

**Splash wordmark by theme** (`main/splash_brand.h` + `ui_draw_splash_wipe`
since 2.1.0; `ui_draw_splash_brand` draws the same wordmark in full colour):

| Theme | Wordmark | Colour |
|---|---|---|
| `Clover` | `Clover` | clover green `#66C973` |
| `Lavender` | `Fox` | lavender `#BAACF0` |
| `Blue` | two-tone `FoxClover` | Fox `#BAACF0` + Clover `#5FA8E8` |
| `Amber` | two-tone `FoxClover` | Fox `#BAACF0` + Clover `#E8B04C` |
| custom `.layout` | two-tone `FoxClover` | fixed `#BAACF0` + `#66C973` |

## Top bar (always on)

Every screen and every popup draws the same top bar through `ui_topbar_draw()`
using fixed, non-overlapping slots (constants `TB_*` in `ui_int.h`):

| Slot | x | Content |
|---|---|---|
| power mark | 4..11 | power-save mark / accent tick |
| clock | 12..41 | `HH:MM` (left anchor, never moves) |
| notification slot | 44..102 (58 px) | transient chip (e.g. `SAVE`) when one is showing, otherwise the page/context label (`1/2`, `Files`) in lavender or the main-screen message (`SEEK 47%`, `ERR`, `SSB`) |
| centered title | 102..198 (center 150, 96 px max, `..` tail) | screen title (`Settings`, `Pro / RF`, ...) |
| BLE rune | 208..217 | only when BLE is on (green linked / red idle) |
| Wi-Fi | 222..254 | signal bars + `sta`, or `ap` right-aligned (amber) |
| battery % | right edge 284 | `87%` / `4.20V` / `LOW` (amber) |
| battery icon | 290..318 | fixed |

Right cluster order is always `[BLE] → [Wi-Fi] → [battery %] → [battery icon]`;
an empty slot leaves its space empty so nothing shifts horizontally. Separator
line at y 16.

**Notification slot queue** (`ui_notif_push()` / `ui_notif_tick()`): short
top-bar events are queued (4 deep, priority + FIFO within equal priority,
consecutive duplicates are coalesced instead of stacked) and shown one after
another in the same slot; when the queue drains the slot returns to its normal
label. Only the 58x16 slot is redrawn when the queue state changes, so an idle
screen still draws nothing. `SAVE` is pushed for 1.2 s from `save_flush()` when
a save actually happens.

## Main screen (read-only, hybrid calm layout)

| Area | Content |
|---|---|
| top bar (y 0..16) | clock, seek/error message, sleep timer, battery, Wi-Fi, BLE state |
| status pills (y 20..38) | mode pill (green tint `#1C3A30` + `#8FE39B`), `STEREO`/`MONO` (lavender tint `#26223E` + `#BAACF0`, FM only), bandwidth, step, `VOL nn` — compact, read only |
| hero (y 42..118) | giant HERO frequency (left x 18, one font size for the whole band+format — FM `87.50`..`108.00` all stay HERO, SSB long decimals use LARGE for the whole band), unit `MHz`/`kHz` fixed top-right above the pill, calm AFC pill on the right at fixed 64 px width (dot colour only: green locked / amber tuning / muted no AFC), RDS `PS · RT` or EiBi station line |
| signal (y 118..170) | slim RSSI (dBµV) and SNR (dB) bars, thin frequency ruler with band edge labels + green needle, one-line cue `Press: Menu · Hold: Quick` |

There is no focus cursor on the main screen: turning the encoder always tunes
(hold the shaft while turning = digit place). Short press opens the 3x2
Settings menu; long press opens the vertical Quick List. Tuning redraws only
the hero block (freq/AFC/station) and the signal block; RSSI refreshes redraw
only the signal block; an EiBi station change redraws only the hero block.
No red `UI_RED` is used for normal active settings — amber (`UI_WARN`) marks
"in progress", green marks "locked/active". Expert settings (AGC, AVC,
De-emphasis, Soft mute, Squelch, BFO, Hi-Cut) live in Pro / RF and the Quick
List, not on the main screen.

## Quick List (long press on main)

Vertical rounded popup (x 24..296, y 22..164) over the main screen with the
fixed top bar still drawn above it. Encoder scrolls rows 1:1 (`n/total` in the
header). Active row is filled `#66C973` with dark `UI_ON_ACC` text.
Rows: Volume, Brightness, Band, Mode, Bandwidth, Step, AGC, Squelch, RDS (FM),
De-emphasis (FM). Volume/Brightness: short press enters ADJUST (turn changes
the value, press again to finish). Enum rows open the normal option sheet and
return to the Quick List when it closes. Toggles switch in place. Long press
returns to the main screen.

## Settings (3x2 grid)

Twelve categories, six per page, large rounded tiles with generous padding
(98x62, 6 px gaps, 16 px radius), page dots at the bottom and `page/total` in
the top bar:

| Page | Tiles |
|---|---|
| 1 | Radio, Tune, Audio, Display, Pro/RF, System |
| 2 | Network, Presets, Tools, Clock, Files, Add-ons |

Short press opens a category (ease-out slide), long press returns to the radio.
The Files tile launches the file list directly (no category page). Icons are
the 24x24 Lucide dot-art silhouettes in `main/ui/ui_icons.h` (Lucide ISC
licence notice kept in `licences/`), drawn pixel-exact at 24 px (centered in
each tile at `y+24`, rows at `x0+21`, volume/brightness pill at `x+22`) with
per-icon Slate token colours (`icon_color()`; selected tile/row uses
`#8FE39B`, Pro/RF lavender `#BAACF0`).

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
| Files | (launches the file list directly — see Files below) |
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
(8..104), detail lines (`FEELS`, `HUM`, `WIND` at x 112, 68 px max), HERO
temperature centred at x 254 starting y 32 (line 56, cap 47 → ink rows 34..80;
max 128 px before dropping to LARGE), condition SMALL at y 90. Bottom: six
hourly cards (page 0) or three day cards (page 1), footer hint at y 160. Icon
animation redraws only the icon region (main card or the three small icons),
never the whole screen.

## Files / `.layout` / `.lua`

The Files tile opens the list immediately (no intermediate menu). Rows are
31 px cards: `..` (when inside a folder), folders, files with a size label,
and a trailing `New folder` row that keeps the original keypad flow
(`files_open_keypad(0)` → `files_apply_name` mkdir). `..` navigates up
(long press at the root returns to the 3x2 menu).

Short press on a folder/file opens the compact action sheet (fixed top bar
above it, `turn: select   press: ok   hold: back` at y 160):

| Entry | Actions |
|---|---|
| `.lua` | **Run**, **Language pack**, Rename, Delete, Back |
| `.layout` | **Apply**, Rename, Delete, Back |
| `.txt` | **View**, Rename, Delete, Back |
| folder | **Open**, Rename, Delete, Back |
| other | Rename, Delete, Back |

Delete always opens the NO / YES confirmation first. Rename reuses the file
name keypad seeded with the current basename. The sheet is a full-screen
clear + draw (`display_fill_screen(UI_BG)`), so returning to the list never
leaves pixels from the previous screen. A `.layout` applies a runtime TSV
layout: `/flash/ui/<name>.layout` is activated directly, a layout elsewhere
is copied there first; files larger than `UI_RUNTIME_MAX_FILE` (16 KiB) are
rejected with `LAYOUT TOO BIG`; invalid layouts show `LAYOUT ERROR` and leave
the current screen as is. Coordinates in runtime layouts are clamped to the
screen (negative/oversized boxes are trimmed or skipped).

## About

Four pages: GitHub QR, About with a small geometric clover + fox-ear mark and
the two-tone **FoxClover** title (SMALL) right under it, then version, build,
IDF, chip, reset reason; Licenses; live Status. Footer at y 160. The setup
welcome keeps the same two-tone `FoxClover`; the splash wordmark follows the
selected theme (see Themes above). Binary names and internal identifiers stay
`miniradio`.

## Language

English default. 5x2 flag picker: built-in English / Korean / Russian plus any
`/flash/lang/*.lua` pack. Picking applies at once; a missing/invalid pack falls
back to English instead of persisting a broken code. Missing keys fall back to
the English source string. Truncated labels end with `..` on a UTF-8 boundary.

## Typography & icons

All text uses 4bpp anti-aliased glyph tables (`components/display/aafont*.{h,c}`,
generated by `tools/gen-fonts.py` from Liberation Sans Bold, SIL OFL 1.1) and
is alpha-blended onto the caller's exact RGB565 background — no halo.

| Font | px | line | ascent | cap | Use |
|---|---|---|---|---|---|
| TINY | 10 | 10 | 8 | 7 | top bar, labels, pills, hints, values |
| SMALL | 16 | 16 | 12 | 12 | titles, menu rows, station line, pills |
| LARGE | 34 | 32 | 24 | 23 | big headings (SETUP/DOWNLOADING), fallback hero |
| HERO | 68 | 56 | 49 | 47 | main frequency, clock, weather temperature |

Every font carries ASCII + Latin-1 (so accented language packs keep the same
metrics instead of falling back to boxes). Code points outside the AA tables
(Hangul, Cyrillic) are drawn from the 16x16 1bpp cells resampled bilinearly
to the font's line box and alpha-blended, sharing the same line top and
optical size — a CJK cell never grows the line or jumps the baseline.
`fit_text` truncates on UTF-8 boundaries and appends ASCII `..`.
Icon masks and font tables together add ~310 KB of flash; the app stays well
inside app0 (0x380000).

## Screen transitions & ghost safety

`ui_invalidate()` (ui_core.c) is the single transition reset: it cancels menu
animations, drops the toast background snapshot, resets digit-select / volume
OSD / hold ring, clears the clip rectangle, fills the whole sprite with
`UI_BG` and flushes. It is called by `page_radio()`, `page_restore()`,
`shell_open()`, `shell_return()` and `app_open_clock()`, so switching language
(`lang_press` → `page_menu`) or leaving any picker/popup (Language, Files,
Wi-Fi, Quick, Pro/RF, About) always starts from a clean full-screen frame.

Toast backgrounds are no longer captured in `toast()` (which used to snapshot
the *old* screen before a transition animation). `toast_redraw()` captures the
background when the toast is actually painted, skips redraws while the pixels
are intact (hash check over the toast box), and re-captures automatically if
the screen changed underneath it. This fixes the language-switch ghost: the
old 200x40 language-picker block is never restored over the new menu.

## Animations

`Display > Animations` (stored in NVS, default on) switches the transitions:
menu slide (11 frames, 14 ms per frame, ease-out) and the boot transition from
the splash to the main screen. Frames are drawn with a clip region, so encoder
input is never held back.

## Boot

The splash (FoxClover 2.1.0) shows the theme-reactive wordmark with a
left-to-right colour wipe and the tiny build number at the bottom — there is
no loading bar. The wordmark is first painted in muted grey (`UI_MUTED`), then
the vivid theme wordmark is drawn on top inside a clip rectangle whose width
grows with progress: `clip x = word_x .. word_x + word_w * pct / 100`
(`splash_wipe_clip_w()` in `splash_brand.h`, `ui_draw_splash_wipe()` in
`ui_core.c`). Progress follows the real boot stages (`STORAGE`, `BATTERY`,
`RADIO`, `NETWORK`, `UI`) in 6 ease-out steps per call; only the wordmark band
is redrawn. Leaving the splash: backlight fade-out 120 ms → one atomic frame
→ 8 ms → ease-out fade-in 240 ms (Animations OFF = instant single flush).
Holding the button during the splash still opens the recovery menu.

## Extras > Bands (2.1.0)

`Extras` lists Clock, Weather, Where? and Bands. `Bands` (`ui/ui_bands.c`,
pure model `bands_model.h`) is a propagation & band condition board:

  y 19..33  `B26 WINTER · SFI 105 · Kp 2 · R0` + pills [R2!/G1!/S1!] [DAY/
            TWILIGHT/NIGHT] [GOOD/GREAT/FAIR/POOR/STORM]
  y 36..55  `[ BC | HAM ]` toggle (cursor slot 0) + weather line
            `5C  CLEAR · PM2.5 12` when weather.c data is fresh (10 min)
  y 58..152 9 band rows, zero scrolling: left column 5 (x 6), right column 4
            (x 163), w 151 h 18 — band name + 46x14 rating badge
            (BEST accent, GOOD alt accent, FAIR FG, POOR gold, BAD red)
  turn: toggle -> rows (wrap) · press: toggle switches BC/HAM; band row opens
  the confirm sheet `Jump to 31m?` / `9580 kHz  AM` with default **NO** ·
  hold: back to Extras. Only YES tunes (freq + mode + band + save pending)
  and returns to the radio screen; NO returns to Bands untouched.

Season: `Bxx WINTER` from the last Sunday of October, `Axx SUMMER` from the
last Sunday of March. Phase from the solar elevation at the Weather location
(DAY >= 6°, NIGHT <= -6°). Ratings: low bands fade in daylight and shine at
night; mid bands follow SFI/Kp; high bands need SFI + daylight (opening
threshold 19m ~100 … 10m ~125). Kp >= 6 or G >= 2 = STORM; R >= 2 peels
daytime HF and shows `R2!`. Offline inputs use neutral defaults (SFI 100,
Kp 2, R0, G0) and show `--`. SFI/Kp/R/S/G come from `solar.c`
(`noaa-scales.json` added to the same background fetch and `/flash/prop.txt`
cache).

## Keypad

Unchanged from v1: 4x10 rounded keys plus the `DEL / aA / !@# / SPC / OK` bar,
used for Wi-Fi passwords, splash text and the weather place.

## Noise notes

* The display sprite flushes only the dirty rectangle; nothing is sent when
  nothing changed.
* Main-screen frequency changes redraw only the hero block (42..118) and the
  signal block (118..170); no full-screen redraw.
* EiBi station text redraws only when it changes, and only the hero block.
* Toast is drawn once and not re-sent every loop while its pixels are intact.
* The 4bpp AA glyphs are written directly into the PSRAM sprite buffer with
  exact RGB565 blending; icon masks use the same fast path.
* Favorites/ATS lists no longer repaint on a timer.
* Weather animation is scoped to the Weather screen and redraws the icon area
  only.
* Wi-Fi and Bluetooth are off by default; default CPU clock is 160 MHz.
* Decoders (CW/RTTY/PSK31/SSTV/FT8/FT4/WSPR/JS8/Olivia) are not built.
