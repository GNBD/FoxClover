# FoxClover 2.1.1 — prebuilt images

Every file here is built from this folder's sources with ESP-IDF v5.5.2
(`idf.py build`, target `esp32s3`). Nothing else is flashed: no eFuse,
Secure Boot or Flash Encryption settings are involved.

| File | Flash offset | Size (B) | SHA-256 |
|---|---|---|---|
| `foxclover-merged.bin` | `0x0` (one-click) | 2,626,192 | `2712a2b983217d51452c99a66817e185f3231bc2a751e68408ddeb752a476990` |
| `foxclover.bin` | `0x10000` (app0 / ota_0) | 2,560,656 | `7a4d6870f5158b9d21f994218049d5198e4ac826dbefe22148b20463fec8ab7c` |
| `bootloader.bin` | `0x0` | 22,496 | `776725963132267e3a13bb1349e5150ff48e87edc2a12b0e4a61c2406972c256` |
| `partition-table.bin` | `0x8000` | 3,072 | `b143c29658b58b6d8681876d40ee89a3914d88aacf7f263151a33c2051f7de1c` |

App version: `2.1.1` (CMake project `foxclover`; app descriptor
`project_name = "foxclover"`). Build number embedded in this image:
`261229155625` (shown on the splash and About pages). CPU default clock:
160 MHz (80 / 160 / 240 selectable). app0 remaining space: 1,109,360 B
(`0x10ED70`). `sdkconfig` unchanged (`sha256 bdfe37a0…53eb71f976`);
bootloader and partition table binaries unchanged — `foxclover-merged.bin` is
assembled at `0x0` from the unchanged `bootloader.bin`, `partition-table.bin`,
`ota_data_initial.bin` and `foxclover.bin` at `0x10000`. `web.c` /
`web_ui.h` untouched.

> **Filenames changed in 2.1.1**: the older `miniradio-v2.bin` /
> `miniradio-v2-merged.bin` images are now `foxclover.bin` /
> `foxclover-merged.bin`. The BLE advertising name is now `FoxClover`, and the
> Wi-Fi AP SSID is now `FoxClover` (was `MINI-radio`).

## FoxClover 2.1.1 changes

* **Unified naming**: CMake project `foxclover` 2.1.1 (`PROJECT_VER` 2.1.1,
  `project_name = "foxclover"`); `version.c` fallback `FoxClover`; setup
  welcome `FoxClover`; About GitHub page `FoxClover`; Morse beacon
  `CQ DE FOXCLOVER`; add-on loading screen `FoxClover`; BLE `DEVICE_NAME`
  `FoxClover`; Wi-Fi AP SSID + Wi-Fi screens/toasts `FoxClover`. Legal
  attribution (`MIT - miniradio Contributors`, `Copyright (c) miniradio
  Contributors`) untouched.
* **About emblem (Option C "Badge + Wave Arcs")**: `about_mark()` in
  `ui_misc.c` now draws a 34x34 rounded badge (`UI_BG` fill / `UI_LINE`
  outline, r 7) with two radio wave arcs per side (r 12 / 15 cos/sin
  polylines, left `UI_ACCENT_ALT`, right `UI_ACC`), a 2 px fox-ear roofline
  (`UI_ACCENT_ALT`) and a solid-centre 4-leaf clover (`UI_ACC`, 4 overlapping
  r 3 circles + filled r 3 centre + 4 px curved stem). Box y 29..62 clears
  the panel top y 24 and the wordmark y 64.
* **Prebuilt refreshed**: `foxclover.bin` / `foxclover-merged.bin` (old
  `miniradio-v2*.bin` removed); `bootloader.bin` / `partition-table.bin`
  unchanged. Host tests updated (2.1.1 / `project(foxclover ...)` / naming /
  emblem checks); all 6 suites pass (EXIT=0).
* **Not touched**: `web.c` / `web_ui.h`, `ui_editor_assets.c`,
  `ui_boot_reveal()` timing, `sdkconfig`.

## FoxClover 2.1.0 changes

* **Splash colour wipe (NO loading bar)**: the 4 px loading bar is removed
  from `splash.c`. `ui_draw_splash_wipe()` (ui_core.c) paints the full
  wordmark in muted grey (`UI_MUTED`) and then draws the vivid theme wordmark
  on top inside a tight clip rectangle growing left to right with progress:
  `clip x = word_x .. word_x + word_w * pct / 100` (`splash_wipe_clip_w()` in
  `splash_brand.h`). `Fox` (Lavender, `#BAACF0`), `Clover` (Clover,
  `#66C973`) and `FoxClover` (Blue/Amber/custom, two-tone) all wipe cleanly;
  smooth monotonic ease-out steps from `splash_progress()`, only the wordmark
  band redraws (zero extra RAM). Build number stays at the bottom (y 154), no
  LOADING / GNBD text. `ui_boot_reveal()` fade-out 120 ms / atomic flush /
  fade-in 240 ms is unchanged.
* **Extras > Bands — propagation & band condition board** (`HMI_BANDS`,
  `HMI_BANDS_CONFIRM`; pure model in `main/bands_model.h`, screen in
  `main/ui/ui_bands.c`):
  - Summary line `B26 WINTER · SFI 105 · Kp 2 · R0` (season from the device
    date: `Bxx WINTER` from the last Sunday of October, `Axx SUMMER` from
    the last Sunday of March) plus pill badges: `R2!`/`G1!`/`S1!` alert when
    active, `DAY`/`TWILIGHT`/`NIGHT` from the solar elevation at the Weather
    location, and overall `GREAT/GOOD/FAIR/POOR/STORM` (second-best band;
    Kp >= 6 or G >= 2 = `STORM`).
  - `[ BC | HAM ]` toggle is cursor slot 0 (press switches instantly); a
    compact weather line (`5C  CLEAR · PM2.5 12`) sits right-aligned while
    weather.c data is fresh (10 min).
  - 9 band rows fit one screen with zero scrolling (left column 5, right
    column 4; y 58..152): band name + rating badge `BEST` (accent), `GOOD`
    (secondary accent), `FAIR` (FG), `POOR` (gold), `BAD` (red).
  - BC: 60m 4900, 49m 6055, 41m 7405, 31m 9580, 25m 11800, 22m 13700,
    19m 15195, 16m 17800, 13m 21500 kHz — AM. HAM: 80m 3700 LSB, 60m 5357
    USB, 40m 7050 LSB, 30m 10136 USB, 20m 14074 USB, 17m 18100 USB,
    15m 21074 USB, 12m 24915 USB, 10m 28074 USB. All were verified inside
    their meter band and inside the radio's SW (2300–26100 kHz) / amateur
    limits.
  - **Safe jump**: pressing a band row never tunes directly — it opens
    `ui_draw_confirm()` (`Jump to 31m?` / `9580 kHz  AM`) with the default
    button **NO**. Only YES applies (frequency + mode + band sync + save
    pending) and returns to the radio screen (HMI_TUNE); NO or hold returns
    to Bands without touching the radio; hold on Bands returns to Extras.
  - **Data**: `solar.c` additionally fetches
    `https://services.swpc.noaa.gov/products/noaa-scales.json` in the same
    background task (45 min TTL, cached `r= s= g=` in `/flash/prop.txt`,
    failure ignored, only over Wi-Fi STA / BLE bridge). The parser reads the
    current `"0"` object and falls back to forecast objects `"1".."3"` when a
    `Scale` is null (NOAA currently sends `null` for G in `"0"`).
    Unparseable input leaves `--`. Offline the model uses neutral defaults
    (SFI 100, Kp 2, R0, G0) and the screen shows `--` for every missing live
    value — it never fakes SFI/Kp/R.
  - Model: low bands fade in daylight (D-layer absorption) and shine at night
    with quiet Kp; mid bands follow SFI/Kp; high bands need SFI and daylight
    with per-meter opening thresholds (19m ~100 … 10m ~125). Kp 4/6/7 degrades
    progressively, R 2/3/4/5 peels daytime HF (no effect at night), SFI 150+
    lifts high bands to BEST, summer adds the 80m/60m daytime penalty and a
    small high-band lift, winter nudges low/mid up.
  - KO / RU translations added: `Bands`, `WINTER`, `SUMMER`, `BEST`, `GOOD`,
    `FAIR`, `POOR`, `BAD`, `Jump to`, `Refresh` (+ `DAY`/`TWILIGHT`/`NIGHT`,
    `GREAT`/`STORM`).
* **Host tests**: `test/host/test_v210_bands.py` (266 checks; season
  boundaries, model flips/storms/blackouts/SFI/season/offline, real NOAA
  fixture parser, confirm-default-NO, splash wipe, wiring, translations; when
  zig cc is available it also compiles `bands_model.h` into a host harness and
  compares every result with the Python mirror). `test_splash_brand.py`
  updated for 2.1.0 and the wipe.

## FoxClover 2.0.1 changes (previous)

* **Hangul / Cyrillic AA text fixed**: `aa_draw_cell()` computed
  `a = (v * 15 + 127) / 255` after `v = acc >> 16` (v ∈ {0,1}), which was 0
  for every pixel, so Korean and Russian glyphs were drawn as background.
  Now `a = (acc * 15 + 32768) >> 16` (0..15, `acc` 0..65536) with shift-only
  math; `a == 0`/`15` skip blending. EN / 한국어 / Русский are all visible.
* **AFC pill live update**: `ui_dx_afc_poll()` is now called from
  `rsq_poll()` (Main / HMI_TUNE only), so the AFC dot switches green (locked)
  ↔ amber (rail/pulling) during periodic RSQ refresh.
* **Quick items editor**: toggle switches only — the redundant `ON`/`OFF`
  text is gone; the switch sits right-aligned with a wider label box.
* **2×2 visual Theme Picker** (Settings > Display > Theme, `HMI_THEME`):
  four cards (`Clover`, `Lavender`, `Blue`, `Amber`), each painted in its own
  palette — rounded panel + border, cursor accent ring, mini two-tone
  `FoxClover` wordmark, mini `AFC` pill, theme name and 4 swatches
  (`accent`, `alt`, `fg`, `muted`). Turn moves (wraps, redraws 2 cards),
  press applies live (`ui_theme_set` + `mark_change`) with a short toast,
  hold returns to Display. Custom `.layout` index 6 is preserved until a
  card is chosen.
* **Boot splash → Main**: the splash stays until load is 100% done (radio
  init/tune, first battery poll, initial RSQ sample ≤ 120 ms, initial EiBi
  station lookup, progress bar 100%), then backlight fade-out (120 ms) →
  finished `page_radio()` frame in one atomic flush while dark → 8 ms latch
  pause → ease-out backlight fade-in (240 ms). Animations OFF = instant
  single-flush swap.
* **Transition lag root-cause fix (no frames cut)**: `ANIM_TO_RADIO` used to
  redraw BOTH full screens + a 108 KB flush every frame. Now the source and
  destination frames are rendered once at transition start into two PSRAM
  snapshots (108,800 B each); each frame only `memcpy`s two horizontal slices
  into the sprite and flushes once. `ANIM_FORWARD` / `ANIM_BACK` use the same
  snapshot compose path (legacy redraw only as a fallback when no sprite).
* **EiBi**: live-line regression test added
  (`9580 kHz 0500-0600 KOR KBS World Radio` @ 05:51 UTC Tue → matched);
  name field zero-padded; when an old-format DB is on `/flash`, `Where?`
  shows `OLD DB - DOWNLOAD AGAIN` instead of `No station match`, and the
  Main station line shows the same hint instead of staying silent.

## FoxClover 2.0.0 changes (previous)

* **Language switching fixed**: English / 한국어 / Русский are compiled in
  (fast lookup, no `/flash/lang/*.lua` needed); other languages stay loadable
  as `.lua` packs from `/flash/lang`. Opening Language rescans packs.
* **4 dark themes** (Clover / Lavender / Blue / Amber) in Settings > Display >
  Theme — 2×2 visual card picker (2.0.1), each card drawn in its own palette
  with wordmark, AFC pill, name and swatches. Clover is the default (`#66C973` + lavender `#BAACF0`).
* **Theme-reactive splash wordmark** — Clover → “Clover” (#66C973),
  Lavender → “Fox” (#BAACF0), Blue / Amber → two-tone “FoxClover” (Fox
  lavender + theme accent for Clover); custom `.layout` palettes use the
  fixed two-tone. Setup welcome and About keep the two-tone FoxClover.
  Minimal splash: wordmark + build number only (2.1.0: left-to-right colour
  wipe over the grey wordmark; the old 4 px bar is gone).
* **Setup wizard runs without reboot** — Wi-Fi / language / time zone /
  theme / battery view apply live and boot continues straight to the radio.
* **Add-on hardening**: 16 KB → 12 KB → 10 KB stack fallback, on-screen
  ADD-ON ERROR card (~1.8 s, hold to return) instead of crash/hang, stack
  high-water logged, VM closed on every path, deferred display text copied
  safely, input/ring/redraws paused while an add-on owns the screen.
* **Top bar**: power mark moved off the left edge (x 5), clock x 13, BLE rune
  centred, fixed slots unchanged. Battery icon colour logic untouched; when
  ≤ 3.70 V the battery **text** alternates LOW ↔ voltage every 2 s.
* **Main**: AFC pill updates during periodic RSQ refresh and its colour is
  corrected (green = locked/OK, amber = tuning/rail); SNR row moved up 2 px
  for more gap to the scale labels; EiBi station line rotates same-channel
  matches every 5 s with `1/N` (`NHK World 1/3 → CRI 2/3`), redrawing only
  the station-line rect.
* **Menu → Main**: no blank intermediate flush; Animations ON slides the menu
  down revealing Main (OFF = instant single-flush swap). Splash → Main:
  backlight fade-out → one atomic frame → fade-in.
* **Weather**: 3-DAY FORECAST uses compact 24x16 icons clipped to each cell;
  current-weather panel height 88 px (no overlap with the forecast row); PM10 /
  PM2.5 lines added (Open-Meteo air quality, cached 45 min).
* **Extras** category: Clock, Weather, **Where?** — offline world map outline,
  day/night grey line, great-circle arc to the matched EiBi transmitter
  (built-in ~110 site table keyed by ITU + site code), distance (km) and
  bearing, and a NOAA SFI / Kp strip. Without a match/number it still draws
  the map, grey line and cached SFI/Kp. 2.1.0 adds **Bands** (propagation &
  band condition board: BC / HAM bands rated BEST..BAD, NOAA R/S/G, season
  B/A, safe jump confirmation defaulting to NO).
* **EiBi**: direct Wi-Fi STA download preferred, works in AP+STA
  (`s_wifi_mode == 3`), retries, 30 s timeout; errors are specific (`NO NET`,
  `LOW MEM`, `TASK ERR`, `FS ERR`, `HTTP xxx`, `TIMEOUT`, `WRITE ERR`,
  `PARSE 0`, `RENAME ERR`); database v3 stores ITU + site code. An old v2 DB
  shows `OLD DB - DOWNLOAD AGAIN` instead of garbage.
* **Per-band / per-mode memory**: each band remembers its last frequency,
  mode and step; each mode (FM / AM / LSB / USB) remembers BW, AGC, RF gain,
  SoftMute, AVC, Squelch, BFO and Hi-Cut. New NVS keys (`bandmem`, `modemem`)
  with magics; existing settings/presets/Wi-Fi are migrated in place.
* **Quick**: `Hi-Cut` item added; Settings > Display > Quick items uses toggle
  switches only (2.0.1; saved in NVS; the last remaining item cannot be turned off).
* **About > Status**: `INT free / largest block` line
  (`heap_caps_get_free_size/largest_free_block(MALLOC_CAP_INTERNAL)`).

## Flashing

One file (bootloader + partition table + OTA data + app):

```
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x0 foxclover-merged.bin
```

By offset (ATS-Mini boot manager keeps the app in `app0`):

```
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash \
  0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 foxclover.bin
```

16 MB flash, QIO, 80 MHz. Partition table (`../partitions.csv`):

```
nvs 0x9000 20K | otadata 0xE000 8K | app0 0x10000 3.5M | app1 0x390000 3.5M
ffat 0x710000 1.3M | recovery 0x860000 1.6M | littlefs 0xA00000 5.6M
rec_settings 0xF95000 32K | settings 0xF9D000 128K | coredump 0xFDF000 128K
```

Always keep a 16 MB full-flash backup before writing `0x0`.

## What is in this image

* **4 dark themes** (Clover default: `#0C141F` base, `#152130` cards,
  `#E4ECF5` text, `#66C973` primary accent, `#BAACF0` secondary accent;
  Lavender / Blue / Amber variants; tokens in `../main/ui/ui_tokens.h`).
* **Always-on top bar** on every screen and popup with fixed, non-overlapping
  slots: clock (x 12) | notification slot (x 44..102: transient chip such as
  `SAVE` from a small FIFO queue, else page/context label or main-screen
  message) | centred title | BLE (x 208) | Wi-Fi (x 222) | battery % (right
  284) | battery icon (x 290). Right cluster order is always BLE → Wi-Fi →
  battery; empty slots leave their space empty so nothing shifts. Only the
  58x16 notification slot is redrawn when a chip starts or expires.
* **3x2 Settings grid** (two pages of six large tiles) with card category
  pages, option sheets and sliders; **Pro / RF** screen gathers AGC, AVC,
  De-emphasis, Soft mute, Squelch, BFO, Hi-Cut.
* Main screen (read-only, hybrid calm layout): fixed top bar, compact status
  pills (mode green tint / STEREO lavender tint / bandwidth / step / volume),
  giant HERO frequency with unit, calm AFC pill, RDS/EiBi station line, slim
  RSSI/SNR bars, thin frequency ruler with a green needle and the cue
  `Press: Menu · Hold: Quick`. Short press opens the 3x2 menu, long press opens
  the vertical Quick List (1:1 encoder scroll; Volume/Brightness turn-editable,
  enums open their option sheet). Tuning redraws only hero/signal regions.
* 4bpp anti-aliased fonts (Liberation Sans Bold, SIL OFL 1.1; TINY/SMALL/
  LARGE/HERO with matched ascent, cap height and baseline; Latin-1 accents;
  CJK/Cyrillic cells resampled to the same line box). AA pixels are blended in
  logical RGB565 and stored as `swap565` (byte-swapped) words, identical to
  LovyanGFX sprite writes (fixed: raw fast-path wrote host-order RGB565 and
  rendered lime-yellow on the panel).
* 24x24 Lucide dot-art menu icons (`main/ui/ui_icons.h`, Lucide ISC notice in
  `licenses/`), crisp 1-px pixels, per-icon Slate token colours.
* Main-screen hero frequency uses ONE font size per band+format (band
  worst-case width at HERO: FM 87.50–108.00, MW, SW all stay HERO; SSB bands
  use LARGE for the whole band) — `99.90 ↔ 100.00` no longer changes size. The
  unit (`MHz`/`kHz`) sits in a fixed corner above the fixed-width 64 px AFC
  pill (dot colour only: green locked / amber tuning / muted none).
* `/flash` file manager (Files): the Files tile opens the list immediately.
  Clicking an entry opens a context sheet — `.lua` Run / Language pack,
  `.layout` Apply, `.txt` View, folder Open — plus Rename, Delete (with NO/YES
  confirm) and Back. `..` navigates up; the trailing `New folder` row keeps the
  old keypad flow. A `.layout` applies a runtime TSV layout (copied into
  `/flash/ui/` if elsewhere, coordinates clamped, >16 KiB rejected). Text
  files open the paged viewer.
* Lua 5.4.7 add-on engine: execution-only apps (`-- @name`, optional
  `-- @wifi`), exclusive mode (BLE, Wi-Fi and stream audio stopped; Wi-Fi only
  when declared). Lua heap in PSRAM only (512 KiB cap, no internal-RAM
  fallback), script buffer in PSRAM, 12 KiB task stack in internal RAM
  (16 KiB → 12 KiB → 10 KiB fallback), 8M-instruction hook budget and `pcall` error return to
  the radio with a visible reason. Idle memory = 0.
* Languages: English / 한국어 / Русский compiled in, plus `.lua` language
  packs in `/flash/lang` with a 5x2 flag picker, English fallback for missing
  keys, UTF-8 safe `..` truncation.
* Wi-Fi screen (`OFF AP STA SAVED SCAN`), 15 s background rescan, saved-SSID
  auto connect in NVS, 6/16 RX buffers + BA window 6 + `TCP_OOSEQ_MAX_PBUFS=4`
  so web pages answer in AP and STA; 8 KB httpd stack.
* Weather (Open-Meteo): current, hourly, 3-day page, cached last answer,
  `http://` retry and on-screen reason (`Wi-Fi off`, `tls/conn`, `http <code>`,
  `bad json`); animation redraws the icon region only.
* Screen transitions and language changes call `ui_invalidate()`: cancel
  animation/toast snapshot, clear clip, fill the whole sprite and flush, then
  the target screen redraws fully — no ghost pixels after a language switch or
  popup exit. Toast backgrounds are captured when the toast is actually drawn
  and re-captured automatically if the screen changed under it.
* Settings: CPU 80/160/240 MHz (default 160; legacy/unset values sanitize to
  160), AGC default AUTO, De-emphasis
  50/75us, FM Soft mute 0-31 dB, ATS up to 99, FM Hi-Cut, round switches,
  6-step first-boot wizard (welcome, language, time zone, Wi-Fi, unit,
  battery).
* About pages: GitHub QR, About (with a small clover + fox-ear mark),
  Licenses, live Status (1 s refresh). Reset reason is logged on boot.
* **No built-in OTA** (no firmware update endpoint or background check).
* Digital text decoders (CW/RTTY/PSK31/SSTV/FT8/FT4/WSPR/JS8/Olivia) are not
  part of this build.

Details: `../docs/ui.md`, `../docs/known-issues.md`, `../docs/lua-api.md`.
