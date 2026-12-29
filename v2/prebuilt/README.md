# FoxClover 2.0.1 — prebuilt images

Every file here is built from this folder's sources with ESP-IDF v5.5.2
(`idf.py build`, target `esp32s3`). Nothing else is flashed: no eFuse,
Secure Boot or Flash Encryption settings are involved.

| File | Flash offset | Size (B) | SHA-256 |
|---|---|---|---|
| `miniradio-v2-merged.bin` | `0x0` (one-click) | 2,613,616 | `2716558d3b7afecf0bc42afa678cf98d71363a43405937d9142e6bf419adbff8` |
| `miniradio-v2.bin` | `0x10000` (app0 / ota_0) | 2,548,080 | `1ffcfb8bb3c23952a29cf4004212f1150fd6d45dc04f488dfdd2e19d8a63522b` |
| `bootloader.bin` | `0x0` | 22,496 | `776725963132267e3a13bb1349e5150ff48e87edc2a12b0e4a61c2406972c256` |
| `partition-table.bin` | `0x8000` | 3,072 | `b143c29658b58b6d8681876d40ee89a3914d88aacf7f263151a33c2051f7de1c` |

App version: `2.0.1`. Build number embedded in this image: `261229150040`
(shown on the splash and About pages). CPU default clock: 160 MHz (80 / 160 /
240 selectable). app0 remaining space: 1,121,936 B (`0x111E90`).

## FoxClover 2.0.1 changes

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
  Minimal splash: wordmark + 4 px ease-out bar + build number only.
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
  the map, grey line and cached SFI/Kp.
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
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash 0x0 miniradio-v2-merged.bin
```

By offset (ATS-Mini boot manager keeps the app in `app0`):

```
esptool.py --chip esp32s3 -p <port> -b 460800 write_flash \
  0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 miniradio-v2.bin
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
